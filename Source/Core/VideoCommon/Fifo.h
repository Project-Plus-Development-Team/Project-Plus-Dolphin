// Copyright 2008 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <deque>
#include <mutex>
#include <optional>
#include <vector>

#include "Common/BlockingLoop.h"
#include "Common/CommonTypes.h"
#include "Common/Config/Config.h"
#include "Common/Event.h"
#include "Common/Flag.h"
#include "Common/Functional.h"

class PointerWrap;

namespace Core
{
class System;
}
namespace CoreTiming
{
struct EventType;
}

namespace Fifo
{
// Used for diagnostics.
enum class SyncGPUReason
{
  Other,
  Wraparound,
  EFBPoke,
  PerfQuery,
  BBox,
  Swap,
  AuxSpace,
};

class FifoManager final
{
public:
  explicit FifoManager(Core::System& system);
  FifoManager(const FifoManager& other) = delete;
  FifoManager(FifoManager&& other) = delete;
  FifoManager& operator=(const FifoManager& other) = delete;
  FifoManager& operator=(FifoManager&& other) = delete;
  ~FifoManager();

  void Init();
  void Shutdown();
  void Prepare();  // Must be called from the CPU thread.
  void DoState(PointerWrap& f);
  void DoStateRollbackCPU(PointerWrap& f);
  void ApplyRollbackFifoState(bool on_gpu_thread = true);
  void PauseAndLock();
  void RestoreState(bool was_running);
  void UpdateWantDeterminism(bool want);
  bool UseDeterministicGPUThread() const { return m_use_deterministic_gpu_thread; }
  bool UseDeterministicGPUThreadForDecoding() const
  {
    return m_use_deterministic_gpu_thread &&
           !m_rollback_batch_cpu_execution.load(std::memory_order_acquire);
  }
  bool UseSyncGPU() const { return m_config_sync_gpu; }

  // In deterministic GPU thread mode this waits for the GPU to be done with pending work.
  void SyncGPU(SyncGPUReason reason, bool may_move_read_ptr = true);

  // In single core mode, this runs the GPU for a single slice.
  // In dual core mode, this synchronizes with the GPU thread.
  void SyncGPUForRegisterAccess();

  void PushFifoAuxBuffer(const void* ptr, size_t size);
  void* PopFifoAuxBuffer(size_t size);

  void FlushGpu();
  void RunGpu();
  void WakeGpuThread();
  // Deterministic dual core, CPU thread: runs `capture(true)` on the video thread once it has
  // executed every command the CPU has preprocessed so far, without waiting for it. If the
  // capture is dropped instead (shutdown, normal savestate load, rollback load), it is called
  // with false.
  void QueueRollbackVideoCapture(Common::MoveOnlyFunction<void(bool)> capture);
  // Deterministic dual core, CPU thread: switches the video thread's vertex-skip disposition at
  // the current preprocessing command position, without stalling the CPU thread.
  void QueueRollbackSkipRender(bool skip_render);
  // Waits until the video thread is idle: every queued command and capture has run (unless
  // emulation is paused, when the video thread does nothing).
  void WaitForGpuThreadIdle();
  // Drops captures that have not run yet, calling each with false.
  void CancelRollbackVideoCaptures();
  // A rollback correction batch runs skipped replay frames in a single pass on the CPU thread
  // (no aux-buffer display-list copies, no double FIFO decode, no GPU thread contention).
  // When `allow_abort` is true (target slot's video snapshot is already Ready), interrupts any
  // discarded in-flight live frame at chunk boundaries and marks EFB for a clean clear on exit.
  bool BeginRollbackBatchExecution(bool allow_fast_drain = false);
  void EndRollbackBatchExecution();
  void NotePreprocessedXfbClear();
  bool NoteExecutedXfbClear();
  bool IsRollbackBatchExecutionActive() const
  {
    return m_rollback_batch_cpu_execution.load(std::memory_order_acquire);
  }
  void GpuMaySleep();
  void RunGpuLoop();
  void ExitGpuLoop();
  void EmulatorState(bool running);
  void ResetVideoBuffer();

private:
  struct RollbackVideoCapture
  {
    u8* position = nullptr;
    std::optional<bool> set_skip_render;
    Common::MoveOnlyFunction<void(bool)> capture;
  };

  bool DecodeFifoChunked(u8* end_ptr);
  void ProcessRollbackVideoCaptures(const u8* write_ptr);
  void RefreshConfig();
  void ReadDataFromFifo(u32 read_ptr, u32 bytes);
  void ReadDataFromFifoOnCPU(u32 read_ptr, u32 bytes);
  int RunGpuOnCpu(int ticks);
  int WaitForGpuThread(int ticks);
  static void SyncGPUCallback(Core::System& system, u64 ticks, s64 cyclesLate);

  static constexpr u32 FIFO_SIZE = 2 * 1024 * 1024;
  // Deterministic dual core copies display lists and indexed XF loads into this auxiliary buffer
  // for the GPU thread. At 2 MB, Brawl overflows it roughly every 4th frame and stalls the CPU on
  // a full SyncGPU(AuxSpace) backlog drain; 8 MB avoids those periodic stalls (not in savestates).
  static constexpr u32 AUX_FIFO_SIZE = 8 * 1024 * 1024;

  Common::BlockingLoop m_gpu_mainloop;

  Common::Flag m_emu_running_state;
  std::mutex m_rollback_video_capture_mutex;
  std::mutex m_rollback_video_capture_run_mutex;
  std::deque<RollbackVideoCapture> m_rollback_video_captures;
  std::atomic<bool> m_rollback_video_captures_pending{false};
  std::atomic<bool> m_rollback_abort_decode{false};
  std::atomic<bool> m_rollback_batch_cpu_execution{false};
  std::atomic<bool> m_rollback_gpu_reload_pending{false};
  std::atomic<u64> m_pp_xfb_clear_count{0};
  std::atomic<u64> m_gpu_xfb_clear_count{0};
  std::atomic<u64> m_rollback_drain_target_xfb_clear{0};
  bool m_rollback_aborted_live_frame = false;
  std::vector<u8> m_rollback_fifo_tail;
  bool m_rollback_fifo_restore_pending = false;

  // Most of this array is unlikely to be faulted in...
  u8 m_fifo_aux_data[AUX_FIFO_SIZE]{};
  u8* m_fifo_aux_write_ptr = nullptr;
  u8* m_fifo_aux_read_ptr = nullptr;

  // This could be in SConfig, but it depends on multiple settings
  // and can change at runtime.
  bool m_use_deterministic_gpu_thread = false;

  CoreTiming::EventType* m_event_sync_gpu = nullptr;

  // STATE_TO_SAVE
  u8* m_video_buffer = nullptr;
  u8* m_video_buffer_read_ptr = nullptr;
  std::atomic<u8*> m_video_buffer_write_ptr = nullptr;
  std::atomic<u8*> m_video_buffer_seen_ptr = nullptr;
  u8* m_video_buffer_pp_read_ptr = nullptr;
  // The read_ptr is always owned by the GPU thread.  In normal mode, so is the
  // write_ptr, despite it being atomic.  In deterministic GPU thread mode,
  // things get a bit more complicated:
  // - The seen_ptr is written by the GPU thread, and points to what it's already
  // processed as much of as possible - in the case of a partial command which
  // caused it to stop, not the same as the read ptr.  It's written by the GPU,
  // under the lock, and updating the cond.
  // - The write_ptr is written by the CPU thread after it copies data from the
  // FIFO.  Maybe someday it will be under the lock.  For now, because RunGpuLoop
  // polls, it's just atomic.
  // - The pp_read_ptr is the CPU preprocessing version of the read_ptr.

  std::atomic<int> m_sync_ticks = 0;
  bool m_syncing_suspended = false;
  Common::Event m_sync_wakeup_event;

  std::optional<Config::ConfigChangedCallbackID> m_config_callback_id = std::nullopt;
  bool m_config_sync_gpu = false;
  int m_config_sync_gpu_max_distance = 0;
  int m_config_sync_gpu_min_distance = 0;
  float m_config_sync_gpu_overclock = 0.0f;

  Core::System& m_system;
};

bool AtBreakpoint(Core::System& system);
}  // namespace Fifo
