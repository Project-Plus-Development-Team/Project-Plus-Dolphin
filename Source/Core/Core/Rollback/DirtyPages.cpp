// Copyright 2026 YouGame
// SPDX-License-Identifier: GPL-2.0-or-later

#include "Core/Rollback/DirtyPages.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <string_view>
#include <thread>

#if defined(_M_X86_64) || defined(__x86_64__)
#include <emmintrin.h>
#endif

#include "Common/Buffer.h"
#include "Common/Logging/Log.h"
#include "Core/HW/DSP.h"
#include "Core/HW/Memmap.h"
#include "Core/PowerPC/JitInterface.h"
#include "Core/Rollback/DirtyBitmap.h"
#include "Core/Rollback/Job.h"
#include "Core/Rollback/UndoLog.h"
#include "Core/System.h"

namespace Rollback::DirtyPages
{
namespace
{
constexpr std::size_t PAGE = DIRTY_PAGE_SIZE;
constexpr std::size_t JIT_CACHE_LINE = 32;
constexpr u32 MEM2_PHYSICAL = 0x10000000u;
// Spare page buffers kept ready at each snapshot.
constexpr std::size_t RESERVE_PAGES = 2048;
constexpr std::size_t SAVE_WORK_CHUNKS = 4;
constexpr std::size_t SAVE_HELPER_THREADS = SAVE_WORK_CHUNKS - 1;

struct DirtyCandidate
{
  std::size_t global_page;
  u32 physical_address;
  u8* live;
  u8* mirror;
};

// The JIT's inline bitmap stores exist only in the x86-64 backend. Other hosts keep full copies.
#if defined(_M_X86_64) || defined(__x86_64__)
constexpr bool JIT_STORES_TRACKED = true;
#else
constexpr bool JIT_STORES_TRACKED = false;
#endif

struct Tracker
{
  std::mutex lock;
  const void* owner = nullptr;
  Core::System* system = nullptr;
  std::vector<Area> areas;
  std::vector<std::size_t> area_first_page;  // global index of each area's first page
  std::size_t page_count = 0;
  // RAM as it was at the newest snapshot, per area. Pages the bitmap marks are compared with it.
  std::vector<Common::UniqueBuffer<u8>> mirrors;
  std::unique_ptr<UndoLog> log;
  // Generation marks replace a freshly allocated and zeroed page array on every restore.
  std::vector<u32> restore_marks;
  u32 restore_mark = 0;
  bool force_full_scan = false;
  bool audit_untracked_writes = false;
  std::vector<u8> audit_reported_pages;
  bool profile_commit = false;
  CommitTimings last_commit_timings;
  bool parallel_compare = false;
  job::JobSysCtx save_job_context;
  job::JobTaskThread* save_dispatch_thread = nullptr;
  std::vector<std::thread> save_worker_threads;
  std::vector<DirtyCandidate> dirty_candidates;
  std::vector<u8> changed_candidates;
  std::vector<u8*> undo_buffers;
  Counters counters;
  // Ids stay unique across arms, so a stale id never names another ring's snapshot.
  u64 next_id = 1;
};

void EnsureSaveWorkers(Tracker& t)
{
  if (t.save_dispatch_thread)
    return;

  t.save_job_context.activate();
  t.save_dispatch_thread = t.save_job_context.initialize_worker(0, nullptr);
  for (std::size_t i = 1; i <= SAVE_HELPER_THREADS; ++i)
  {
    job::JobTaskThread* const worker =
        t.save_job_context.initialize_worker(static_cast<s64>(i) * 0x9e3779b97f4a7c15LL, nullptr);
    t.save_worker_threads.emplace_back([worker] { worker->wait_for_termination(); });
  }
}

// Never destroyed: a static destructor may still use it at exit.
Tracker& T()
{
  static Tracker* const tracker = new Tracker;
  return *tracker;
}

// The area that holds global page `page`.
std::size_t AreaOf(const Tracker& t, std::size_t page)
{
  return static_cast<std::size_t>(
      std::upper_bound(t.area_first_page.begin(), t.area_first_page.end(), page) -
      t.area_first_page.begin() - 1);
}

u32 PhysicalOf(const Area& area, std::size_t page_in_area)
{
  return area.physical_address + static_cast<u32>(page_in_area * PAGE);
}

bool PagesDiffer(const u8* live, const u8* mirror)
{
#if defined(_M_X86_64) || defined(__x86_64__)
  static_assert(PAGE % 64 == 0);
  const __m128i zero = _mm_setzero_si128();
  for (std::size_t off = 0; off < PAGE; off += 64)
  {
    const __m128i d0 = _mm_xor_si128(
        _mm_loadu_si128(reinterpret_cast<const __m128i*>(live + off)),
        _mm_loadu_si128(reinterpret_cast<const __m128i*>(mirror + off)));
    const __m128i d1 = _mm_xor_si128(
        _mm_loadu_si128(reinterpret_cast<const __m128i*>(live + off + 16)),
        _mm_loadu_si128(reinterpret_cast<const __m128i*>(mirror + off + 16)));
    const __m128i d2 = _mm_xor_si128(
        _mm_loadu_si128(reinterpret_cast<const __m128i*>(live + off + 32)),
        _mm_loadu_si128(reinterpret_cast<const __m128i*>(mirror + off + 32)));
    const __m128i d3 = _mm_xor_si128(
        _mm_loadu_si128(reinterpret_cast<const __m128i*>(live + off + 48)),
        _mm_loadu_si128(reinterpret_cast<const __m128i*>(mirror + off + 48)));
    const __m128i any = _mm_or_si128(_mm_or_si128(d0, d1), _mm_or_si128(d2, d3));
    if (_mm_movemask_epi8(_mm_cmpeq_epi8(any, zero)) != 0xFFFF)
      return true;
  }
  return false;
#else
  return std::memcmp(live, mirror, PAGE) != 0;
#endif
}

template <typename Fn>
void ForEachMarkedPage(JITDirtyBitmap& bitmap, std::size_t first_bitmap_page, std::size_t pages,
                       bool clear_marked, Fn&& fn)
{
  u8* const base = bitmap.entries + first_bitmap_page;
  std::size_t i = 0;
#if defined(_M_X86_64) || defined(__x86_64__)
  const __m128i zero = _mm_setzero_si128();
  for (; i + 16 <= pages; i += 16)
  {
    const __m128i chunk = _mm_loadu_si128(reinterpret_cast<const __m128i*>(base + i));
    unsigned int mask =
        static_cast<unsigned int>(~_mm_movemask_epi8(_mm_cmpeq_epi8(chunk, zero))) & 0xFFFFu;
    if (mask == 0)
      continue;
    while (mask != 0)
    {
      const unsigned int bit = static_cast<unsigned int>(std::countr_zero(mask));
      mask &= mask - 1;
      if (clear_marked)
        std::atomic_ref<u8>(base[i + bit]).store(0, std::memory_order_relaxed);
      fn(i + bit);
    }
  }
#endif
  for (; i < pages; ++i)
  {
    if (base[i] == 0)
      continue;
    if (clear_marked)
      std::atomic_ref<u8>(base[i]).store(0, std::memory_order_relaxed);
    fn(i);
  }
}

bool CacheLineDiffers(const u8* live, const u8* contents)
{
#if defined(_M_X86_64) || defined(__x86_64__)
  // x86-64 guarantees SSE2. Compare the complete 32-byte guest cache line inline instead of
  // calling memcmp once for the page and then calling it again for every line in a changed page.
  const __m128i live0 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(live));
  const __m128i live1 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(live + 16));
  const __m128i saved0 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(contents));
  const __m128i saved1 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(contents + 16));
  const int equal0 = _mm_movemask_epi8(_mm_cmpeq_epi8(live0, saved0));
  const int equal1 = _mm_movemask_epi8(_mm_cmpeq_epi8(live1, saved1));
  return equal0 != 0xffff || equal1 != 0xffff;
#else
  return std::memcmp(live, contents, JIT_CACHE_LINE) != 0;
#endif
}

// Copies `contents` over the live page at `live` if they differ. Report exact changed guest cache
// line runs so the caller does not invalidate JIT code merely because unrelated data shares its
// 4 KiB restore block. This deliberately makes one comparison pass: the old path first compared
// the whole page and then compared every cache line in a changed page a second time.
void ReplacePage(u8* live, const u8* contents, u32 physical,
                 const std::function<void(u32, u32)>& changed)
{
  bool page_differs = false;
  bool run_open = false;
  std::size_t run_start = 0;
  for (std::size_t offset = 0; offset < PAGE; offset += JIT_CACHE_LINE)
  {
    if (CacheLineDiffers(live + offset, contents + offset))
    {
      page_differs = true;
      if (!run_open)
      {
        run_open = true;
        run_start = offset;
      }
    }
    else if (run_open)
    {
      changed(physical + static_cast<u32>(run_start), static_cast<u32>(offset - run_start));
      run_open = false;
    }
  }

  if (!page_differs)
    return;
  if (run_open)
    changed(physical + static_cast<u32>(run_start), static_cast<u32>(PAGE - run_start));
  std::memcpy(live, contents, PAGE);
}

// Settles the pages written since the newest snapshot. A page whose bytes changed keeps its old
// bytes (the mirror's) in the newest log, and then the mirror takes the live bytes. With no
// snapshot there is no log to keep them in, so only the mirror moves.
void AuditUntrackedPages(Tracker& t, std::string_view context, s64 frame)
{
  if (!t.audit_untracked_writes || t.force_full_scan)
    return;

  auto& bitmap = JITDirtyBitmap::Get();
  for (std::size_t a = 0; a < t.areas.size(); ++a)
  {
    const Area& area = t.areas[a];
    const std::size_t pages = area.size / PAGE;
    const std::size_t first_bitmap_page = area.physical_address / PAGE;
    for (std::size_t i = 0; i < pages; ++i)
    {
      const std::size_t global_page = t.area_first_page[a] + i;
      if (bitmap.Load(first_bitmap_page + i) || t.audit_reported_pages[global_page])
        continue;
      const u8* const live = area.alias + i * PAGE;
      const u8* const mirror = t.mirrors[a].data() + i * PAGE;
      if (std::memcmp(live, mirror, PAGE) == 0)
        continue;

      std::size_t first = 0;
      std::size_t changed = 0;
      while (first < PAGE && live[first] == mirror[first])
        ++first;
      for (std::size_t offset = first; offset < PAGE; ++offset)
        changed += live[offset] != mirror[offset];
      t.audit_reported_pages[global_page] = 1;
      ERROR_LOG_FMT(CORE,
                    "Rollback dirty audit: UNTRACKED RAM write before {} frame {} "
                    "physical=0x{:08x} first=0x{:03x} changed_bytes={} mirror=0x{:02x} "
                    "live=0x{:02x}",
                    context, frame, PhysicalOf(area, i), first, changed, mirror[first], live[first]);
    }
  }
}

void InvalidateModifiedJitCode(Tracker& t, u32 physical_address, const u8* live, const u8* mirror)
{
  if (!t.system)
    return;
  if (physical_address >= GC_ARAM_PHYSICAL &&
      physical_address < GC_ARAM_PHYSICAL + DSP::ARAM_SIZE)
  {
    return;
  }
  const auto& memory = t.system->GetMemory();
  u32 jit_physical = physical_address;
  if (physical_address >= GC_FAKE_VMEM_PHYSICAL &&
      physical_address < GC_FAKE_VMEM_PHYSICAL + memory.GetFakeVMemSize())
  {
    jit_physical = physical_address | 0x60000000u;
  }
  t.system->GetJitInterface().EraseBlocksForModifiedRange(jit_physical, live, mirror,
                                                          static_cast<u32>(PAGE));
}

void CommitDirtyPages(Tracker& t, s64 frame)
{
  t.last_commit_timings = {};
  const bool profile = t.profile_commit;
  const auto commit_start = profile ? std::chrono::steady_clock::now() :
                                      std::chrono::steady_clock::time_point{};
  AuditUntrackedPages(t, "save", frame);
  auto& bitmap = JITDirtyBitmap::Get();

  if (t.parallel_compare && !t.force_full_scan)
  {
    std::atomic_thread_fence(std::memory_order_acquire);
    t.dirty_candidates.clear();
    for (std::size_t a = 0; a < t.areas.size(); ++a)
    {
      const Area& area = t.areas[a];
      const std::size_t pages = area.size / PAGE;
      const std::size_t first_bitmap_page = area.physical_address / PAGE;
      const std::size_t area_base_page = t.area_first_page[a];
      u8* const mirror_base = t.mirrors[a].data();
      ForEachMarkedPage(bitmap, first_bitmap_page, pages, /*clear_marked=*/true,
                        [&](std::size_t i) {
                          ++t.counters.dirty_pages;
                          ++t.last_commit_timings.marked_pages;
                          t.dirty_candidates.push_back({area_base_page + i, PhysicalOf(area, i),
                                                        area.alias + i * PAGE,
                                                        mirror_base + i * PAGE});
                        });
    }
    std::atomic_thread_fence(std::memory_order_release);

    const auto compare_start = profile ? std::chrono::steady_clock::now() :
                                         std::chrono::steady_clock::time_point{};
    t.changed_candidates.resize(t.dirty_candidates.size());
    const std::size_t total = t.dirty_candidates.size();
    if (total != 0)
    {
      job::Job* const root = job::KickRootJob(
          t.save_dispatch_thread, [&t, total](job::JobTaskThread& worker, job::Job& parent) {
            const std::size_t chunk = (total + SAVE_WORK_CHUNKS - 1) / SAVE_WORK_CHUNKS;
            std::vector<job::Job*> jobs;
            jobs.reserve(SAVE_WORK_CHUNKS);
            for (std::size_t begin = 0; begin < total; begin += chunk)
            {
              const std::size_t end = std::min(total, begin + chunk);
              jobs.push_back(worker.create_job_as_child(
                  parent, [&t, begin, end](job::JobTaskThread&, job::Job&) {
                    for (std::size_t i = begin; i < end; ++i)
                    {
                      const DirtyCandidate& candidate = t.dirty_candidates[i];
                      t.changed_candidates[i] = PagesDiffer(candidate.live, candidate.mirror);
                    }
                  }));
            }
            worker.do_work_and_kick_jobs(jobs.data(), static_cast<u16>(jobs.size()));
          });
      job::DrainJobsUntilComplete(t.save_dispatch_thread, root);
    }
    if (profile)
    {
      t.last_commit_timings.compare_ms =
          std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() -
                                                     compare_start)
              .count();
    }

    const auto record_start = profile ? std::chrono::steady_clock::now() :
                                        std::chrono::steady_clock::time_point{};
    t.undo_buffers.assign(total, nullptr);
    for (std::size_t i = 0; i < t.dirty_candidates.size(); ++i)
    {
      if (!t.changed_candidates[i])
        continue;
      ++t.last_commit_timings.changed_pages;
      const DirtyCandidate& candidate = t.dirty_candidates[i];
      InvalidateModifiedJitCode(t, candidate.physical_address, candidate.live, candidate.mirror);
      if (u8* const undo = t.log->PrepareRecord(candidate.global_page))
      {
        t.undo_buffers[i] = undo;
        ++t.counters.pages_recorded;
      }
    }
    if (profile)
    {
      t.last_commit_timings.undo_log_ms =
          std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - record_start)
              .count();
    }

    const auto mirror_start = profile ? std::chrono::steady_clock::now() :
                                        std::chrono::steady_clock::time_point{};
    if (total != 0)
    {
      job::Job* const root = job::KickRootJob(
          t.save_dispatch_thread, [&t, total](job::JobTaskThread& worker, job::Job& parent) {
            const std::size_t chunk = (total + SAVE_WORK_CHUNKS - 1) / SAVE_WORK_CHUNKS;
            std::vector<job::Job*> jobs;
            jobs.reserve(SAVE_WORK_CHUNKS);
            for (std::size_t begin = 0; begin < total; begin += chunk)
            {
              const std::size_t end = std::min(total, begin + chunk);
              jobs.push_back(worker.create_job_as_child(
                  parent, [&t, begin, end](job::JobTaskThread&, job::Job&) {
                    for (std::size_t i = begin; i < end; ++i)
                    {
                      if (!t.changed_candidates[i])
                        continue;
                      const DirtyCandidate& candidate = t.dirty_candidates[i];
                      if (u8* const undo = t.undo_buffers[i])
                        std::memcpy(undo, candidate.mirror, PAGE);
                      std::memcpy(candidate.mirror, candidate.live, PAGE);
                    }
                  }));
            }
            worker.do_work_and_kick_jobs(jobs.data(), static_cast<u16>(jobs.size()));
          });
      job::DrainJobsUntilComplete(t.save_dispatch_thread, root);
    }
    if (profile)
    {
      t.last_commit_timings.mirror_copy_ms =
          std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - mirror_start)
              .count();
      const double total_ms =
          std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - commit_start)
              .count();
      t.last_commit_timings.bitmap_scan_ms =
          std::max(0.0, total_ms - t.last_commit_timings.compare_ms -
                            t.last_commit_timings.undo_log_ms -
                            t.last_commit_timings.mirror_copy_ms);
    }
    return;
  }

  const auto process_dirty_page = [&](std::size_t a, const Area& area, std::size_t i) {
    ++t.counters.dirty_pages;
    ++t.last_commit_timings.marked_pages;
    u8* const live = area.alias + i * PAGE;
    u8* const mirror = t.mirrors[a].data() + i * PAGE;
    const auto compare_start =
        profile ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    const bool differs = PagesDiffer(live, mirror);
    if (profile)
    {
      t.last_commit_timings.compare_ms +=
          std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() -
                                                     compare_start)
              .count();
    }
    if (!differs)
      return;
    ++t.last_commit_timings.changed_pages;
    InvalidateModifiedJitCode(t, PhysicalOf(area, i), live, mirror);
    const auto record_start =
        profile ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    if (t.log->Record(t.area_first_page[a] + i, mirror))
      ++t.counters.pages_recorded;
    if (profile)
    {
      t.last_commit_timings.undo_log_ms +=
          std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - record_start)
              .count();
    }
    const auto mirror_start =
        profile ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    std::memcpy(mirror, live, PAGE);
    if (profile)
    {
      t.last_commit_timings.mirror_copy_ms +=
          std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - mirror_start)
              .count();
    }
  };

  if (t.force_full_scan)
  {
    for (std::size_t a = 0; a < t.areas.size(); ++a)
    {
      const Area& area = t.areas[a];
      const std::size_t pages = area.size / PAGE;
      for (std::size_t i = 0; i < pages; ++i)
        process_dirty_page(a, area, i);
    }
  }
  else
  {
    std::atomic_thread_fence(std::memory_order_acquire);
    for (std::size_t a = 0; a < t.areas.size(); ++a)
    {
      const Area& area = t.areas[a];
      const std::size_t pages = area.size / PAGE;
      const std::size_t first_bitmap_page = area.physical_address / PAGE;
      ForEachMarkedPage(bitmap, first_bitmap_page, pages, /*clear_marked=*/true,
                        [&](std::size_t i) { process_dirty_page(a, area, i); });
    }
    std::atomic_thread_fence(std::memory_order_release);
  }
  if (profile)
  {
    const double total_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - commit_start)
            .count();
    t.last_commit_timings.bitmap_scan_ms =
        std::max(0.0, total_ms - t.last_commit_timings.compare_ms -
                          t.last_commit_timings.undo_log_ms -
                          t.last_commit_timings.mirror_copy_ms);
  }
}

void ResetLocked(Tracker& t)
{
  auto& bitmap = JITDirtyBitmap::Get();
  bitmap.SetEnabled(false);
  bitmap.SetEmitUpdates(true);
  // Active-session blocks omit the per-store enabled test. Stop dispatching them before the
  // tracker is used again in its guarded state. ClearSafe is valid from inside a JIT block.
  if (t.system)
    t.system->GetJitInterface().ClearSafe();
  if (t.log)
    t.next_id = t.log->NextId();
  t.owner = nullptr;
  t.system = nullptr;
  t.areas.clear();
  t.area_first_page.clear();
  t.page_count = 0;
  t.mirrors.clear();
  t.restore_marks.clear();
  t.restore_mark = 0;
  t.force_full_scan = false;
  t.audit_untracked_writes = false;
  t.audit_reported_pages.clear();
  t.log.reset();
}
}  // namespace

bool Arm(const void* owner, const std::vector<Area>& areas, bool force_full_scan,
         bool keep_jit_tracking, bool audit_untracked_writes)
{
  Tracker& t = T();
  std::lock_guard lock(t.lock);
  if (t.owner)
    return t.owner == owner;
  if (!JIT_STORES_TRACKED || areas.empty())
    return false;

  t.areas = areas;
  t.area_first_page.clear();
  t.page_count = 0;
  for (const Area& area : areas)
  {
    if (!area.alias || area.size % PAGE != 0 || area.physical_address % PAGE != 0)
    {
      ResetLocked(t);
      return false;
    }
    t.area_first_page.push_back(t.page_count);
    t.page_count += area.size / PAGE;
  }
  if (t.parallel_compare)
  {
    t.dirty_candidates.reserve(t.page_count);
    t.changed_candidates.reserve(t.page_count);
  }
  t.mirrors.clear();
  for (const Area& area : areas)
  {
    t.mirrors.emplace_back();
    t.mirrors.back().reset(area.size);
    std::memcpy(t.mirrors.back().data(), area.alias, area.size);
  }
  t.log = std::make_unique<UndoLog>(PAGE, t.page_count, t.next_id);
  t.restore_marks.assign(t.page_count, 0);
  t.restore_mark = 0;
  t.force_full_scan = force_full_scan;
  t.audit_untracked_writes = audit_untracked_writes;
  t.audit_reported_pages.assign(t.page_count, 0);
  t.log->Reserve(RESERVE_PAGES);
  t.owner = owner;
  // Everything written before this point is already in the mirror.
  auto& bitmap = JITDirtyBitmap::Get();
  bitmap.SetEmitUpdates(!force_full_scan || keep_jit_tracking);
  bitmap.Clear();
  bitmap.SetEnabled(!force_full_scan || keep_jit_tracking);
  NOTICE_LOG_FMT(CORE,
                 "Rollback: dirty-page snapshots over {} KB of guest RAM (full_scan={}, "
                 "jit_tracking={})",
                 t.page_count * PAGE / 1024, force_full_scan,
                 !force_full_scan || keep_jit_tracking);
  return true;
}

bool ArmForSystem(Core::System& system, const void* owner, bool force_full_scan,
                  bool keep_jit_tracking, bool audit_untracked_writes)
{
  if (!JIT_STORES_TRACKED)
    return false;
  auto& memory = system.GetMemory();
  // Page-table mappings reach RAM at addresses the bitmap does not index by physical page.
  if (memory.HasNonCanonicalMappingsForRollback())
  {
    NOTICE_LOG_FMT(CORE, "Rollback: dirty-page tracking off (noncanonical RAM mapping); using "
                         "full-copy snapshots");
    return false;
  }
  std::vector<Area> areas;
  u8* const alias = memory.GetRollbackAlias(false);
  if (!alias)
  {
    NOTICE_LOG_FMT(CORE, "Rollback: dirty-page tracking off (no RAM alias); using full copies");
    return false;
  }
  areas.push_back(Area{alias, 0, memory.GetRamSize()});
  if (memory.GetEXRAM())
  {
    u8* const exram_alias = memory.GetRollbackAlias(true);
    if (!exram_alias)
    {
      NOTICE_LOG_FMT(CORE, "Rollback: dirty-page tracking off (no MEM2 alias); using full copies");
      return false;
    }
    areas.push_back(Area{exram_alias, MEM2_PHYSICAL, memory.GetExRamSize()});
  }
  else if (!system.IsWii())
  {
    auto& dsp = system.GetDSP();
    areas.push_back(Area{dsp.GetARAMPtr(), GC_ARAM_PHYSICAL, dsp.GetARAMSize()});
    if (memory.GetFakeVMEM())
    {
      areas.push_back(Area{memory.GetFakeVMEM(), GC_FAKE_VMEM_PHYSICAL,
                           memory.GetFakeVMemSize()});
    }
  }
  if (!Arm(owner, areas, force_full_scan, keep_jit_tracking, audit_untracked_writes))
    return false;

  Tracker& t = T();
  std::lock_guard lock(t.lock);
  t.system = &system;
  // Existing blocks retain the guarded bitmap update and are safe for the remainder of the block
  // that armed tracking. Newly dispatched blocks are recompiled with the active-session fast path.
  system.GetJitInterface().ClearSafe();
  return true;
}

void Disarm(const void* owner)
{
  Tracker& t = T();
  std::lock_guard lock(t.lock);
  if (!t.owner || t.owner != owner)
    return;
  ResetLocked(t);
}

bool IsArmedFor(const void* owner)
{
  Tracker& t = T();
  std::lock_guard lock(t.lock);
  return t.owner && t.owner == owner;
}

bool IsTrackingArea(const u8* alias, u32 physical_address, u32 size)
{
  Tracker& t = T();
  std::lock_guard lock(t.lock);
  return t.owner && std::any_of(t.areas.begin(), t.areas.end(), [&](const Area& area) {
           return area.alias == alias && area.physical_address == physical_address &&
                  area.size == size;
         });
}

u64 Snapshot(s64 frame)
{
  Tracker& t = T();
  std::lock_guard lock(t.lock);
  if (!t.log)
    return 0;
  t.log->Reserve(RESERVE_PAGES);
  // The pages written since the previous snapshot belong to that snapshot's log, so commit them
  // before the new log opens.
  CommitDirtyPages(t, frame);
  return t.log->Open();
}

bool Has(u64 id)
{
  Tracker& t = T();
  std::lock_guard lock(t.lock);
  return t.log && t.log->Has(id);
}

bool Restore(u64 id, const std::function<void(u32 physical_address, u32 length)>& changed,
             bool tracked_bitmap_clear, s64 frame)
{
  Tracker& t = T();
  std::lock_guard lock(t.lock);
  if (!t.log || !t.log->Has(id))
    return false;
  // With inline tracking disabled, first settle every write made since the newest snapshot.
  if (t.force_full_scan)
    CommitDirtyPages(t, frame);
  else
    AuditUntrackedPages(t, "load", frame);
  // Pages with a pre-image in the logs from `id` on hold their bytes at `id` there.
  if (++t.restore_mark == 0)
  {
    std::fill(t.restore_marks.begin(), t.restore_marks.end(), 0);
    t.restore_mark = 1;
  }
  const u32 restore_mark = t.restore_mark;
  t.log->ForEachPreImage(id, [&](std::size_t page, const u8* pre_image) {
    t.restore_marks[page] = restore_mark;
    const std::size_t a = AreaOf(t, page);
    const Area& area = t.areas[a];
    const std::size_t i = page - t.area_first_page[a];
    ReplacePage(area.alias + i * PAGE, pre_image, PhysicalOf(area, i), changed);
    std::memcpy(t.mirrors[a].data() + i * PAGE, pre_image, PAGE);
  });
  // A page without a pre-image has not changed since the newest snapshot, so the mirror holds its
  // bytes at `id`. That includes pages written since then, which are still only in the bitmap.
  auto& bitmap = JITDirtyBitmap::Get();
  std::atomic_thread_fence(std::memory_order_acquire);
  for (std::size_t a = 0; a < t.areas.size(); ++a)
  {
    const Area& area = t.areas[a];
    const std::size_t pages = area.size / PAGE;
    const std::size_t first_bitmap_page = area.physical_address / PAGE;
    const std::size_t area_base_page = t.area_first_page[a];
    const u8* const mirror_base = t.mirrors[a].data();
    ForEachMarkedPage(bitmap, first_bitmap_page, pages, /*clear_marked=*/false,
                      [&](std::size_t i) {
                        if (t.restore_marks[area_base_page + i] == restore_mark)
                          return;
                        ReplacePage(area.alias + i * PAGE, mirror_base + i * PAGE,
                                    PhysicalOf(area, i), changed);
                      });
  }
  // Live RAM now matches the mirror again, so nothing is dirty. The benchmark path clears only
  // MEM1/MEM2 instead of all 512 MB represented by the address-indexed bitmap.
  if (t.force_full_scan)
  {
    // The bitmap is disabled and remained clear.
  }
  else if (tracked_bitmap_clear)
  {
    for (const Area& area : t.areas)
      bitmap.ClearRange(area.physical_address / PAGE, area.size / PAGE);
  }
  else
  {
    bitmap.Clear();
  }
  t.log->RewindTo(id);
  return true;
}

void Drop(u64 id)
{
  Tracker& t = T();
  std::lock_guard lock(t.lock);
  if (t.log)
    t.log->Drop(id);
}

void OnMappingsChanged(Core::System& system)
{
  Tracker& t = T();
  std::lock_guard lock(t.lock);
  if (!t.log)
    return;
  if (system.GetMemory().HasNonCanonicalMappingsForRollback())
  {
    // The JIT bitmap indexes a masked effective address. Arbitrary BAT or page-table mappings do
    // not preserve that relationship, so no tracked snapshot can still be trusted.
    ERROR_LOG_FMT(CORE, "Rollback: guest RAM gained a noncanonical mapping; every dirty-page "
                        "snapshot is dropped");
    ResetLocked(t);
  }
}

void StopTracking()
{
  Tracker& t = T();
  std::lock_guard lock(t.lock);
  ResetLocked(t);
}

Counters GetCounters()
{
  Tracker& t = T();
  std::lock_guard lock(t.lock);
  return t.counters;
}

void SetCommitProfilingEnabled(bool enabled)
{
  Tracker& t = T();
  std::lock_guard lock(t.lock);
  t.profile_commit = enabled;
  if (!enabled)
    t.last_commit_timings = {};
}

CommitTimings GetLastCommitTimings()
{
  Tracker& t = T();
  std::lock_guard lock(t.lock);
  return t.last_commit_timings;
}

void SetParallelCompareEnabled(bool enabled)
{
  Tracker& t = T();
  std::lock_guard lock(t.lock);
  if (enabled == t.parallel_compare)
    return;
  t.parallel_compare = enabled;
  if (enabled)
  {
    t.dirty_candidates.reserve(t.page_count != 0 ? t.page_count : RESERVE_PAGES);
    t.changed_candidates.reserve(t.page_count != 0 ? t.page_count : RESERVE_PAGES);
    t.undo_buffers.reserve(t.page_count != 0 ? t.page_count : RESERVE_PAGES);
    EnsureSaveWorkers(t);
  }
  else
  {
    t.dirty_candidates.clear();
    t.changed_candidates.clear();
    t.undo_buffers.clear();
  }
}
}  // namespace Rollback::DirtyPages
