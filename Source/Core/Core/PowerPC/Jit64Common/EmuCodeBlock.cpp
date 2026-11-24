// Copyright 2016 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "Core/PowerPC/Jit64Common/EmuCodeBlock.h"

#include <cstddef>
#include <functional>
#include <optional>

#include "Common/Assert.h"
#include "Common/CPUDetect.h"
#include "Common/FloatUtils.h"
#include "Common/Intrinsics.h"
#include "Common/Swap.h"
#include "Core/HW/MMIO.h"
#include "Core/HW/Memmap.h"
#include "Core/PowerPC/Gekko.h"
#include "Core/PowerPC/Jit64/Jit.h"
#include "Core/PowerPC/Jit64Common/Jit64Constants.h"
#include "Core/PowerPC/Jit64Common/Jit64PowerPCState.h"
#include "Core/PowerPC/MMU.h"
#include "Core/PowerPC/PowerPC.h"
#include "Core/Rollback/DirtyBitmap.h"
#include "Core/Rollback/DirtyPages.h"
#include "Core/System.h"

using namespace Gen;

namespace
{
OpArg SwapImmediate(int access_size, const OpArg& reg_value)
{
  if (access_size == 32)
    return Imm32(Common::swap32(reg_value.Imm32()));

  if (access_size == 16)
    return Imm16(Common::swap16(reg_value.Imm16()));

  return Imm8(reg_value.Imm8());
}

OpArg FixImmediate(int access_size, OpArg arg)
{
  if (arg.IsImm())
  {
    arg = access_size == 8 ? arg.AsImm8() : access_size == 16 ? arg.AsImm16() : arg.AsImm32();
  }
  return arg;
}
}  // Anonymous namespace

void EmuCodeBlock::MemoryExceptionCheck()
{
  // TODO: We really should untangle the trampolines, exception handlers and
  // memory checks.

  // If we are currently generating a trampoline for a failed fastmem
  // load/store, the trampoline generator will have stashed the exception
  // handler (that we previously generated after the fastmem instruction) in
  // trampolineExceptionHandler.
  auto& js = m_jit.js;
  if (js.generatingTrampoline)
  {
    if (js.trampolineExceptionHandler)
    {
      TEST(32, PPCSTATE(Exceptions), Gen::Imm32(EXCEPTION_DSI));
      J_CC(CC_NZ, js.trampolineExceptionHandler);
    }
    return;
  }

  // If memcheck (ie: MMU) mode is enabled and we haven't generated an
  // exception handler for this instruction yet, we will generate an
  // exception check.
  if (m_jit.jo.memcheck && !js.fastmemLoadStore && !js.fixupExceptionHandler)
  {
    TEST(32, PPCSTATE(Exceptions), Gen::Imm32(EXCEPTION_DSI));
    js.exceptionHandler = J_CC(Gen::CC_NZ, Jump::Near);
    js.fixupExceptionHandler = true;
  }
}

void EmuCodeBlock::SwitchToFarCode()
{
  m_near_code = GetWritableCodePtr();
  m_near_code_end = GetWritableCodeEnd();
  m_near_code_write_failed = HasWriteFailed();
  SetCodePtr(m_far_code.GetWritableCodePtr(), m_far_code.GetWritableCodeEnd(),
             m_far_code.HasWriteFailed());
}

void EmuCodeBlock::SwitchToNearCode()
{
  m_far_code.SetCodePtr(GetWritableCodePtr(), GetWritableCodeEnd(), HasWriteFailed());
  SetCodePtr(m_near_code, m_near_code_end, m_near_code_write_failed);
}

void EmuCodeBlock::FlushPCBeforeSlowAccess()
{
  // PC is used by memory watchpoints (if enabled), profiling where to insert gather pipe
  // interrupt checks, and printing accurate PC locations in debug logs.
  MOV(32, PPCSTATE(pc), Imm32(m_jit.js.compilerPC));
}

FixupBranch EmuCodeBlock::BATAddressLookup(X64Reg addr, X64Reg tmp, const void* bat_table)
{
  MOV(64, R(tmp), ImmPtr(bat_table));
  SHR(32, R(addr), Imm8(PowerPC::BAT_INDEX_SHIFT));
  MOV(32, R(addr), MComplex(tmp, addr, SCALE_4, 0));
  BT(32, R(addr), Imm8(MathUtil::IntLog2(PowerPC::BAT_MAPPED_BIT)));

  return J_CC(CC_NC, m_far_code.Enabled() ? Jump::Near : Jump::Short);
}

FixupBranch EmuCodeBlock::CheckIfSafeAddress(const OpArg& reg_value, X64Reg reg_addr,
                                             BitSet32 registers_in_use)
{
  registers_in_use[reg_addr] = true;
  if (reg_value.IsSimpleReg())
    registers_in_use[reg_value.GetSimpleReg()] = true;

  // Get ourselves two free registers
  if (registers_in_use[RSCRATCH])
    PUSH(RSCRATCH);
  if (registers_in_use[RSCRATCH_EXTRA])
    PUSH(RSCRATCH_EXTRA);

  if (reg_addr != RSCRATCH_EXTRA)
    MOV(32, R(RSCRATCH_EXTRA), R(reg_addr));

  // Perform lookup to see if we can use fast path.
  MOV(64, R(RSCRATCH), ImmPtr(m_jit.m_mmu.GetDBATTable().data()));
  SHR(32, R(RSCRATCH_EXTRA), Imm8(PowerPC::BAT_INDEX_SHIFT));
  TEST(32, MComplex(RSCRATCH, RSCRATCH_EXTRA, SCALE_4, 0), Imm32(PowerPC::BAT_PHYSICAL_BIT));

  if (registers_in_use[RSCRATCH_EXTRA])
    POP(RSCRATCH_EXTRA);
  if (registers_in_use[RSCRATCH])
    POP(RSCRATCH);

  // Rollback dirty-page instrumentation is emitted in the fast store path before this branch is
  // resolved. That path can exceed the signed 8-bit displacement used by Jump::Short, depending
  // on the guest instruction and register-preservation requirements.
  return J_CC(CC_Z, Jump::Near);
}

void EmuCodeBlock::EmitJITDirtyBitmapUpdate(X64Reg reg_addr, s32 offset, u32 size,
                                            BitSet32 registers_to_preserve)
{
  ASSERT(size != 0);
  auto& bitmap = Rollback::JITDirtyBitmap::Get();
  // Full-scan benchmark mode makes snapshot boundaries find changes without JIT instrumentation.
  if (!bitmap.ShouldEmitUpdates())
    return;

  // RSCRATCH and RSCRATCH2 are normally dead here. Preserve them only when they carry the store's
  // address/value; preserve allocatable RSCRATCH_EXTRA only when the register cache says it is live.
  registers_to_preserve |= BitSet32{static_cast<int>(reg_addr)};
  const bool tracking_active = bitmap.IsEnabled();
  const bool have_fake_vmem = m_jit.m_system.GetMemory().GetFakeVMEM() != nullptr;

  // Compact active Wii fast path: addresses rollback_dirty_entries directly via RPPCSTATE (RBP),
  // avoiding RSCRATCH2/RSCRATCH_EXTRA spills and 10-byte movabs immediates, and moves the rare
  // unaligned 16-bit mark to far_code to keep the near L1 I-cache footprint minimal.
  if (tracking_active && !have_fake_vmem && size <= 8)
  {
    const bool use_ppcstate_rel =
        bitmap.entries == m_jit.m_ppc_state.rollback_dirty_entries.data();
    const s32 entries_disp = PPCSTATE_OFF(rollback_dirty_entries);
    const bool preserve_scratch = registers_to_preserve[RSCRATCH];
    const bool preserve_scratch2 = !use_ppcstate_rel && registers_to_preserve[RSCRATCH2];
    if (preserve_scratch)
      PUSH(RSCRATCH);
    if (preserve_scratch2)
      PUSH(RSCRATCH2);

    if (offset != 0)
      LEA(32, RSCRATCH, MDisp(reg_addr, offset));
    else if (reg_addr != RSCRATCH)
      MOV(32, R(RSCRATCH), R(reg_addr));

    AND(32, R(RSCRATCH), Imm32(0x1FFFFFFFu));
    if (!use_ppcstate_rel)
      MOV(64, R(RSCRATCH2), Imm64(reinterpret_cast<u64>(bitmap.entries)));
    const auto dirty_byte_op = [&] {
      return use_ppcstate_rel ? MComplex(RPPCSTATE, RSCRATCH, SCALE_1, entries_disp) :
                                MRegSum(RSCRATCH2, RSCRATCH);
    };

    if (size == 1)
    {
      SHR(32, R(RSCRATCH), Imm8(Rollback::DIRTY_PAGE_SHIFT));
      MOV(8, dirty_byte_op(), Imm8(1));
    }
    else if (m_far_code.Enabled())
    {
      TEST(8, R(RSCRATCH), Imm8(static_cast<u8>(size - 1)));
      FixupBranch unaligned = J_CC(CC_NZ, Jump::Near);
      SHR(32, R(RSCRATCH), Imm8(Rollback::DIRTY_PAGE_SHIFT));
      MOV(8, dirty_byte_op(), Imm8(1));
      SwitchToFarCode();
      SetJumpTarget(unaligned);
      SHR(32, R(RSCRATCH), Imm8(Rollback::DIRTY_PAGE_SHIFT));
      MOV(16, dirty_byte_op(), Imm16(0x0101));
      FixupBranch done = J(Jump::Near);
      SwitchToNearCode();
      SetJumpTarget(done);
    }
    else
    {
      TEST(8, R(RSCRATCH), Imm8(static_cast<u8>(size - 1)));
      FixupBranch unaligned = J_CC(CC_NZ, Jump::Short);
      SHR(32, R(RSCRATCH), Imm8(Rollback::DIRTY_PAGE_SHIFT));
      MOV(8, dirty_byte_op(), Imm8(1));
      FixupBranch done = J(Jump::Short);
      SetJumpTarget(unaligned);
      SHR(32, R(RSCRATCH), Imm8(Rollback::DIRTY_PAGE_SHIFT));
      MOV(16, dirty_byte_op(), Imm16(0x0101));
      SetJumpTarget(done);
    }

    if (preserve_scratch2)
      POP(RSCRATCH2);
    if (preserve_scratch)
      POP(RSCRATCH);
    return;
  }

  const bool preserve_scratch = registers_to_preserve[RSCRATCH];
  const bool preserve_scratch2 = registers_to_preserve[RSCRATCH2];
  const bool preserve_extra = size > 1 && registers_to_preserve[RSCRATCH_EXTRA];
  if (preserve_scratch)
    PUSH(RSCRATCH);
  if (preserve_scratch2)
    PUSH(RSCRATCH2);
  if (preserve_extra)
    PUSH(RSCRATCH_EXTRA);

  if (reg_addr != RSCRATCH)
    MOV(32, R(RSCRATCH), R(reg_addr));
  if (offset != 0)
    ADD(32, R(RSCRATCH), Imm32(static_cast<u32>(offset)));
  if (size > 1)
    MOV(32, R(RSCRATCH_EXTRA), R(RSCRATCH));

  const bool optimized_gc_path = tracking_active && have_fake_vmem;
  constexpr X64Reg bitmap_base = RSCRATCH2;
  if (!optimized_gc_path)
    MOV(64, R(bitmap_base), Imm64(reinterpret_cast<u64>(&bitmap)));
  // DirtyPages clears the JIT block lookup cache whenever tracking changes. Blocks compiled while
  // tracking is active can therefore omit this test. A block that is executing when tracking is
  // armed was compiled with the guarded path and observes the atomic flag immediately, so stores
  // later in that same block are still captured.
  std::optional<FixupBranch> tracking_disabled;
  if (!tracking_active)
  {
    CMP(8,
        MDisp(bitmap_base,
              static_cast<s32>(offsetof(Rollback::JITDirtyBitmap, tracking_enabled))),
        Imm8(0));
    tracking_disabled = J_CC(CC_E, Jump::Near);
  }

  const u32 fake_vmem_mask = m_jit.m_system.GetMemory().GetFakeVMemMask();
  const auto canonicalize = [&](X64Reg address) {
    if (!have_fake_vmem)
      return;

    // Dolphin's fake-MMU BATs mirror FakeVMEM through 0x4xxxxxxx and 0x7xxxxxxx. Active rollback
    // blocks can use RDX as temporary storage until the bitmap base is materialized, so classify by
    // top nibble instead of running four full-address range comparisons on every GC store.
    if (!tracking_active)
    {
      CMP(32, R(address), Imm32(0x40000000u));
      const FixupBranch below_first = J_CC(CC_B, Jump::Near);
      CMP(32, R(address), Imm32(0x50000000u));
      const FixupBranch first_alias = J_CC(CC_B, Jump::Near);
      CMP(32, R(address), Imm32(0x70000000u));
      const FixupBranch between_aliases = J_CC(CC_B, Jump::Near);
      CMP(32, R(address), Imm32(0x80000000u));
      const FixupBranch above_aliases = J_CC(CC_AE, Jump::Near);
      SetJumpTarget(first_alias);
      AND(32, R(address), Imm32(fake_vmem_mask));
      OR(32, R(address), Imm32(Rollback::DirtyPages::GC_FAKE_VMEM_PHYSICAL));
      const FixupBranch canonicalized = J(Jump::Near);
      SetJumpTarget(below_first);
      SetJumpTarget(between_aliases);
      SetJumpTarget(above_aliases);
      SetJumpTarget(canonicalized);
      return;
    }

    MOV(32, R(RSCRATCH2), R(address));
    SHR(32, R(RSCRATCH2), Imm8(28));
    CMP(32, R(RSCRATCH2), Imm8(4));
    const FixupBranch first_alias = J_CC(CC_E, Jump::Near);
    CMP(32, R(RSCRATCH2), Imm8(7));
    const FixupBranch not_alias = J_CC(CC_NE, Jump::Near);
    SetJumpTarget(first_alias);
    AND(32, R(address), Imm32(fake_vmem_mask));
    OR(32, R(address), Imm32(Rollback::DirtyPages::GC_FAKE_VMEM_PHYSICAL));
    SetJumpTarget(not_alias);
  };

  canonicalize(RSCRATCH);
  AND(32, R(RSCRATCH), Imm32(0x1FFFFFFFu));
  SHR(32, R(RSCRATCH), Imm8(Rollback::DIRTY_PAGE_SHIFT));

  // Keep Wii and guarded pre-session blocks byte-for-byte in their original order. In
  // particular, issue the first bitmap mark before calculating a possible second page so its
  // store can overlap that address work. Only the active GC FakeVMEM path needs RDX temporarily.
  if (!optimized_gc_path)
  {
    MOV(64, R(bitmap_base), Imm64(reinterpret_cast<u64>(bitmap.entries)));
    MOV(8, MRegSum(bitmap_base, RSCRATCH), Imm8(1));
  }

  if (size > 1)
  {
    ADD(32, R(RSCRATCH_EXTRA), Imm32(size - 1));
    canonicalize(RSCRATCH_EXTRA);
    AND(32, R(RSCRATCH_EXTRA), Imm32(0x1FFFFFFFu));
    SHR(32, R(RSCRATCH_EXTRA), Imm8(Rollback::DIRTY_PAGE_SHIFT));
  }

  if (optimized_gc_path)
  {
    MOV(64, R(bitmap_base), Imm64(reinterpret_cast<u64>(bitmap.entries)));
    MOV(8, MRegSum(bitmap_base, RSCRATCH), Imm8(1));
  }

  if (size > 1)
  {
    CMP(32, R(RSCRATCH_EXTRA), R(RSCRATCH));
    const FixupBranch same_page = J_CC(CC_E, Jump::Near);
    MOV(8, MRegSum(bitmap_base, RSCRATCH_EXTRA), Imm8(1));
    SetJumpTarget(same_page);
  }

  if (tracking_disabled)
    SetJumpTarget(*tracking_disabled);

  if (preserve_extra)
    POP(RSCRATCH_EXTRA);
  if (preserve_scratch2)
    POP(RSCRATCH2);
  if (preserve_scratch)
    POP(RSCRATCH);
}

void EmuCodeBlock::EmitJITDirtyBitmapSpan(X64Reg reg_addr, s32 span_lo, s32 span_hi,
                                          BitSet32 registers_to_preserve)
{
  ASSERT(span_hi >= span_lo && (span_hi - span_lo) < static_cast<s32>(Rollback::DIRTY_PAGE_SIZE));
  auto& bitmap = Rollback::JITDirtyBitmap::Get();
  if (!bitmap.ShouldEmitUpdates())
    return;

  if (!bitmap.IsEnabled() || m_jit.m_system.GetMemory().GetFakeVMEM() != nullptr)
  {
    EmitJITDirtyBitmapUpdate(reg_addr, span_lo, static_cast<u32>(span_hi - span_lo + 1),
                             registers_to_preserve);
    return;
  }

  const bool use_ppcstate_rel =
      bitmap.entries == m_jit.m_ppc_state.rollback_dirty_entries.data();
  const s32 entries_disp = PPCSTATE_OFF(rollback_dirty_entries);
  const X64Reg tmp = (reg_addr == RSCRATCH) ? RSCRATCH2 : RSCRATCH;
  const X64Reg base_reg = (tmp == RSCRATCH) ? RSCRATCH2 : RSCRATCH;
  const bool preserve_tmp = registers_to_preserve[tmp];
  const bool preserve_base = !use_ppcstate_rel && registers_to_preserve[base_reg];
  if (preserve_tmp)
    PUSH(tmp);
  if (preserve_base)
    PUSH(base_reg);

  if (!use_ppcstate_rel)
    MOV(64, R(base_reg), Imm64(reinterpret_cast<u64>(bitmap.entries)));
  const auto emit_point = [&](s32 off) {
    if (off != 0)
      LEA(32, tmp, MDisp(reg_addr, off));
    else
      MOV(32, R(tmp), R(reg_addr));
    AND(32, R(tmp), Imm32(0x1FFFFFFFu));
    SHR(32, R(tmp), Imm8(Rollback::DIRTY_PAGE_SHIFT));
    MOV(8,
        use_ppcstate_rel ? MComplex(RPPCSTATE, tmp, SCALE_1, entries_disp) :
                           MRegSum(base_reg, tmp),
        Imm8(1));
  };

  emit_point(span_lo);
  if (span_hi != span_lo)
    emit_point(span_hi);

  if (preserve_base)
    POP(base_reg);
  if (preserve_tmp)
    POP(tmp);
}

void EmuCodeBlock::EmitJITDirtyBitmapUpdate(u32 address, u32 size, X64Reg value_reg)
{
  ASSERT(size != 0);
  auto& bitmap = Rollback::JITDirtyBitmap::Get();
  if (!bitmap.ShouldEmitUpdates())
    return;

  const auto canonicalize = [this](u32 value) {
    auto& memory = m_jit.m_system.GetMemory();
    const u32 top_nibble = value >> 28;
    if (memory.GetFakeVMEM() && (top_nibble == 0x4 || top_nibble == 0x7))
    {
      return Rollback::DirtyPages::GC_FAKE_VMEM_PHYSICAL |
             (value & memory.GetFakeVMemMask());
    }
    return value & 0x1fffffffu;
  };
  const u32 first_page = canonicalize(address) / Rollback::DIRTY_PAGE_SIZE;
  const u32 last_page =
      canonicalize(address + size - 1) / Rollback::DIRTY_PAGE_SIZE;

  if (bitmap.IsEnabled() && bitmap.entries == m_jit.m_ppc_state.rollback_dirty_entries.data())
  {
    const s32 entries_disp = PPCSTATE_OFF(rollback_dirty_entries);
    MOV(8, MDisp(RPPCSTATE, entries_disp + static_cast<s32>(first_page)), Imm8(1));
    if (last_page != first_page)
      MOV(8, MDisp(RPPCSTATE, entries_disp + static_cast<s32>(last_page)), Imm8(1));
    return;
  }

  // Pick the always-scratch register that does not contain the value being stored.
  const X64Reg scratch = value_reg == RSCRATCH ? RSCRATCH2 : RSCRATCH;
  std::optional<FixupBranch> tracking_disabled;
  if (!bitmap.IsEnabled())
  {
    MOV(64, R(scratch), Imm64(reinterpret_cast<u64>(&bitmap)));
    CMP(8, MDisp(scratch, static_cast<s32>(offsetof(Rollback::JITDirtyBitmap, tracking_enabled))),
        Imm8(0));
    tracking_disabled = J_CC(CC_E, Jump::Near);
  }

  MOV(64, R(scratch), Imm64(reinterpret_cast<u64>(bitmap.entries)));
  MOV(8, MDisp(scratch, static_cast<s32>(first_page)), Imm8(1));
  if (last_page != first_page)
    MOV(8, MDisp(scratch, static_cast<s32>(last_page)), Imm8(1));

  if (tracking_disabled)
    SetJumpTarget(*tracking_disabled);
}

void EmuCodeBlock::UnsafeWriteRegToReg(OpArg reg_value, X64Reg reg_addr, int accessSize, s32 offset,
                                       bool swap, MovInfo* info, BitSet32 registers_in_use,
                                       bool skip_dirty_mark)
{
  // Before info is taken, so the bitmap update stays inside the backpatched region. The slow path
  // that a fault backpatches to marks the page itself.
  if (!skip_dirty_mark)
  {
    if (reg_value.IsSimpleReg())
      registers_in_use |= BitSet32{static_cast<int>(reg_value.GetSimpleReg())};
    EmitJITDirtyBitmapUpdate(reg_addr, offset, static_cast<u32>(accessSize >> 3), registers_in_use);
  }

  if (info)
  {
    info->address = GetWritableCodePtr();
    info->nonAtomicSwapStore = false;
  }

  OpArg dest = MComplex(RMEM, reg_addr, SCALE_1, offset);
  if (reg_value.IsImm())
  {
    if (swap)
      reg_value = SwapImmediate(accessSize, reg_value);
    MOV(accessSize, dest, reg_value);
  }
  else if (swap)
  {
    SwapAndStore(accessSize, dest, reg_value.GetSimpleReg(), info);
  }
  else
  {
    MOV(accessSize, dest, reg_value);
  }
}

void EmuCodeBlock::UnsafeWriteRegToReg(Gen::X64Reg reg_value, Gen::X64Reg reg_addr, int accessSize,
                                       s32 offset, bool swap, Gen::MovInfo* info,
                                       BitSet32 registers_in_use, bool skip_dirty_mark)
{
  UnsafeWriteRegToReg(R(reg_value), reg_addr, accessSize, offset, swap, info, registers_in_use,
                      skip_dirty_mark);
}

bool EmuCodeBlock::UnsafeLoadToReg(X64Reg reg_value, OpArg opAddress, int accessSize, s32 offset,
                                   bool signExtend, MovInfo* info)
{
  bool offsetAddedToAddress = false;
  OpArg memOperand;
  if (opAddress.IsSimpleReg())
  {
    // Deal with potential wraparound.  (This is just a heuristic, and it would
    // be more correct to actually mirror the first page at the end, but the
    // only case where it probably actually matters is JitIL turning adds into
    // offsets with the wrong sign, so whatever.  Since the original code
    // *could* try to wrap an address around, however, this is the correct
    // place to address the issue.)
    if ((u32)offset >= 0x1000)
    {
      // This method can potentially clobber the address if it shares a register
      // with the load target. In this case we can just subtract offset from the
      // register (see Jit64 for this implementation).
      offsetAddedToAddress = (reg_value == opAddress.GetSimpleReg());

      LEA(32, reg_value, MDisp(opAddress.GetSimpleReg(), offset));
      opAddress = R(reg_value);
      offset = 0;
    }
    memOperand = MComplex(RMEM, opAddress.GetSimpleReg(), SCALE_1, offset);
  }
  else if (opAddress.IsImm())
  {
    MOV(32, R(reg_value), Imm32((u32)(opAddress.Imm32() + offset)));
    memOperand = MRegSum(RMEM, reg_value);
  }
  else
  {
    MOV(32, R(reg_value), opAddress);
    memOperand = MComplex(RMEM, reg_value, SCALE_1, offset);
  }

  LoadAndSwap(accessSize, reg_value, memOperand, signExtend, info);
  return offsetAddedToAddress;
}

// Visitor that generates code to read a MMIO value.
template <typename T>
class MMIOReadCodeGenerator : public MMIO::ReadHandlingMethodVisitor<T>
{
public:
  MMIOReadCodeGenerator(Core::System* system, Gen::X64CodeBlock* code, BitSet32 registers_in_use,
                        Gen::X64Reg dst_reg, u32 address, bool sign_extend)
      : m_system(system), m_code(code), m_registers_in_use(registers_in_use), m_dst_reg(dst_reg),
        m_address(address), m_sign_extend(sign_extend)
  {
  }

  void VisitConstant(T value) override { LoadConstantToReg(8 * sizeof(T), value); }
  void VisitDirect(const T* addr, u32 mask) override
  {
    LoadAddrMaskToReg(8 * sizeof(T), addr, mask);
  }
  void VisitComplex(const std::function<T(Core::System&, u32)>* lambda) override
  {
    CallLambda(8 * sizeof(T), lambda);
  }

private:
  // Generates code to load a constant to the destination register. In
  // practice it would be better to avoid using a register for this, but it
  // would require refactoring a lot of JIT code.
  void LoadConstantToReg(int sbits, u32 value)
  {
    if (m_sign_extend)
    {
      u32 sign = !!(value & (1 << (sbits - 1)));
      value |= sign * ((0xFFFFFFFF >> sbits) << sbits);
    }
    m_code->MOV(32, R(m_dst_reg), Gen::Imm32(value));
  }

  // Generate the proper MOV instruction depending on whether the read should
  // be sign extended or zero extended.
  void MoveOpArgToReg(int sbits, const Gen::OpArg& arg)
  {
    if (m_sign_extend)
      m_code->MOVSX(32, sbits, m_dst_reg, arg);
    else
      m_code->MOVZX(32, sbits, m_dst_reg, arg);
  }

  void LoadAddrMaskToReg(int sbits, const void* ptr, u32 mask)
  {
    m_code->MOV(64, R(RSCRATCH), ImmPtr(ptr));
    // If we do not need to mask, we can do the sign extend while loading
    // from memory. If masking is required, we have to first zero extend,
    // then mask, then sign extend if needed (1 instr vs. 2/3).
    u32 all_ones = (1ULL << sbits) - 1;
    if ((all_ones & mask) == all_ones)
    {
      MoveOpArgToReg(sbits, MatR(RSCRATCH));
    }
    else
    {
      m_code->MOVZX(32, sbits, m_dst_reg, MatR(RSCRATCH));
      m_code->AND(32, R(m_dst_reg), Imm32(mask));
      if (m_sign_extend)
        m_code->MOVSX(32, sbits, m_dst_reg, R(m_dst_reg));
    }
  }

  void CallLambda(int sbits, const std::function<T(Core::System&, u32)>* lambda)
  {
    m_code->ABI_PushRegistersAndAdjustStack(m_registers_in_use, 0);
    m_code->ABI_CallLambdaPC(lambda, m_system, m_address);
    m_code->ABI_PopRegistersAndAdjustStack(m_registers_in_use, 0);
    MoveOpArgToReg(sbits, R(ABI_RETURN));
  }

  Core::System* m_system;
  Gen::X64CodeBlock* m_code;
  BitSet32 m_registers_in_use;
  Gen::X64Reg m_dst_reg;
  u32 m_address;
  bool m_sign_extend;
};

void EmuCodeBlock::MMIOLoadToReg(MMIO::Mapping* mmio, Gen::X64Reg reg_value,
                                 BitSet32 registers_in_use, u32 address, int access_size,
                                 bool sign_extend)
{
  switch (access_size)
  {
  case 8:
  {
    MMIOReadCodeGenerator<u8> gen(&m_jit.m_system, this, registers_in_use, reg_value, address,
                                  sign_extend);
    mmio->GetHandlerForRead<u8>(address).Visit(gen);
    break;
  }
  case 16:
  {
    MMIOReadCodeGenerator<u16> gen(&m_jit.m_system, this, registers_in_use, reg_value, address,
                                   sign_extend);
    mmio->GetHandlerForRead<u16>(address).Visit(gen);
    break;
  }
  case 32:
  {
    MMIOReadCodeGenerator<u32> gen(&m_jit.m_system, this, registers_in_use, reg_value, address,
                                   sign_extend);
    mmio->GetHandlerForRead<u32>(address).Visit(gen);
    break;
  }
  }
}

void EmuCodeBlock::SafeLoadToReg(X64Reg reg_value, const Gen::OpArg& opAddress, int accessSize,
                                 s32 offset, BitSet32 registersInUse, bool signExtend, int flags)
{
  bool force_slow_access = (flags & SAFE_LOADSTORE_FORCE_SLOW_ACCESS) != 0;

  auto& js = m_jit.js;
  registersInUse[reg_value] = false;
  if (m_jit.jo.fastmem && !(flags & (SAFE_LOADSTORE_NO_FASTMEM | SAFE_LOADSTORE_NO_UPDATE_PC)) &&
      !force_slow_access)
  {
    u8* backpatchStart = GetWritableCodePtr();
    MovInfo mov;
    bool offsetAddedToAddress =
        UnsafeLoadToReg(reg_value, opAddress, accessSize, offset, signExtend, &mov);
    TrampolineInfo& info = m_back_patch_info[mov.address];
    info.pc = js.compilerPC;
    info.nonAtomicSwapStoreSrc = mov.nonAtomicSwapStore ? mov.nonAtomicSwapStoreSrc : INVALID_REG;
    info.start = backpatchStart;
    info.read = true;
    info.op_reg = reg_value;
    info.op_arg = opAddress;
    info.offsetAddedToAddress = offsetAddedToAddress;
    info.accessSize = accessSize >> 3;
    info.offset = offset;
    info.registersInUse = registersInUse;
    info.flags = flags;
    info.signExtend = signExtend;
    ptrdiff_t padding = BACKPATCH_SIZE - (GetCodePtr() - backpatchStart);
    if (padding > 0)
    {
      NOP(padding);
    }
    info.len = static_cast<u16>(GetCodePtr() - info.start);

    js.fastmemLoadStore = mov.address;
    return;
  }

  if (opAddress.IsImm())
  {
    u32 address = opAddress.Imm32() + offset;
    SafeLoadToRegImmediate(reg_value, address, accessSize, registersInUse, signExtend,
                           force_slow_access);
    return;
  }

  ASSERT_MSG(DYNA_REC, opAddress.IsSimpleReg(),
             "Incorrect use of SafeLoadToReg (address isn't register or immediate)");
  X64Reg reg_addr = opAddress.GetSimpleReg();
  if (offset)
  {
    reg_addr = RSCRATCH;
    LEA(32, RSCRATCH, MDisp(opAddress.GetSimpleReg(), offset));
  }

  FixupBranch exit;
  const bool dr_set =
      (flags & SAFE_LOADSTORE_DR_ON) || (m_jit.m_ppc_state.feature_flags & FEATURE_FLAG_MSR_DR);
  const bool fast_check_address =
      !force_slow_access && dr_set && m_jit.jo.fastmem_arena && !m_jit.m_ppc_state.m_enable_dcache;
  if (fast_check_address)
  {
    FixupBranch slow = CheckIfSafeAddress(R(reg_value), reg_addr, registersInUse);
    UnsafeLoadToReg(reg_value, R(reg_addr), accessSize, 0, signExtend);
    if (m_far_code.Enabled())
      SwitchToFarCode();
    else
      exit = J(Jump::Near);
    SetJumpTarget(slow);
  }

  // In the case of Jit64AsmCommon routines, the state we want to store here isn't known
  // when compiling the routine, so the caller has to store it themselves.
  if (!(flags & SAFE_LOADSTORE_NO_UPDATE_PC))
  {
    FlushPCBeforeSlowAccess();
  }

  size_t rsp_alignment = (flags & SAFE_LOADSTORE_NO_PROLOG) ? 8 : 0;
  ABI_PushRegistersAndAdjustStack(registersInUse, rsp_alignment);
  switch (accessSize)
  {
  case 64:
    ABI_CallFunctionPR(PowerPC::ReadFromJit<u64>, &m_jit.m_mmu, reg_addr);
    break;
  case 32:
    ABI_CallFunctionPR(PowerPC::ReadFromJit<u32>, &m_jit.m_mmu, reg_addr);
    break;
  case 16:
    ABI_CallFunctionPR(PowerPC::ReadFromJit<u16>, &m_jit.m_mmu, reg_addr);
    break;
  case 8:
    ABI_CallFunctionPR(PowerPC::ReadFromJit<u8>, &m_jit.m_mmu, reg_addr);
    break;
  }
  ABI_PopRegistersAndAdjustStack(registersInUse, rsp_alignment);

  MemoryExceptionCheck();
  if (signExtend && accessSize < 32)
  {
    // Need to sign extend values coming from the Read_U* functions.
    MOVSX(32, accessSize, reg_value, R(ABI_RETURN));
  }
  else if (reg_value != ABI_RETURN)
  {
    MOVZX(64, accessSize, reg_value, R(ABI_RETURN));
  }

  if (fast_check_address)
  {
    if (m_far_code.Enabled())
    {
      exit = J(Jump::Near);
      SwitchToNearCode();
    }
    SetJumpTarget(exit);
  }
}

void EmuCodeBlock::SafeLoadToRegImmediate(X64Reg reg_value, u32 address, int accessSize,
                                          BitSet32 registersInUse, bool signExtend,
                                          bool force_slow_access)
{
  // If the address is known to be RAM, just load it directly.
  if (!force_slow_access && m_jit.jo.fastmem_arena &&
      m_jit.m_mmu.IsOptimizableRAMAddress(address, accessSize))
  {
    UnsafeLoadToReg(reg_value, Imm32(address), accessSize, 0, signExtend);
    return;
  }

  // If the address maps to an MMIO register, inline MMIO read code.
  u32 mmioAddress = force_slow_access ? 0 : m_jit.m_mmu.IsOptimizableMMIOAccess(address, accessSize);
  if (accessSize != 64 && mmioAddress)
  {
    auto& memory = m_jit.m_system.GetMemory();
    MMIOLoadToReg(memory.GetMMIOMapping(), reg_value, registersInUse, mmioAddress, accessSize,
                  signExtend);
    return;
  }

  FlushPCBeforeSlowAccess();

  // Fall back to general-case code.
  ABI_PushRegistersAndAdjustStack(registersInUse, 0);
  switch (accessSize)
  {
  case 64:
    ABI_CallFunctionPC(PowerPC::ReadFromJit<u64>, &m_jit.m_mmu, address);
    break;
  case 32:
    ABI_CallFunctionPC(PowerPC::ReadFromJit<u32>, &m_jit.m_mmu, address);
    break;
  case 16:
    ABI_CallFunctionPC(PowerPC::ReadFromJit<u16>, &m_jit.m_mmu, address);
    break;
  case 8:
    ABI_CallFunctionPC(PowerPC::ReadFromJit<u8>, &m_jit.m_mmu, address);
    break;
  }
  ABI_PopRegistersAndAdjustStack(registersInUse, 0);

  MemoryExceptionCheck();
  if (signExtend && accessSize < 32)
  {
    // Need to sign extend values coming from the Read_U* functions.
    MOVSX(32, accessSize, reg_value, R(ABI_RETURN));
  }
  else if (reg_value != ABI_RETURN)
  {
    MOVZX(64, accessSize, reg_value, R(ABI_RETURN));
  }
}

void EmuCodeBlock::SafeWriteRegToReg(OpArg reg_value, X64Reg reg_addr, int accessSize, s32 offset,
                                     BitSet32 registersInUse, int flags)
{
  bool swap = !(flags & SAFE_LOADSTORE_NO_SWAP);
  bool force_slow_access = (flags & SAFE_LOADSTORE_FORCE_SLOW_ACCESS) != 0;

  // set the correct immediate format
  reg_value = FixImmediate(accessSize, reg_value);

  const DirtyMarkPlan dirty_plan = m_pending_dirty_mark_plan;
  const int dirty_gpr = m_pending_dirty_mark_gpr;
  ClearPendingDirtyMarkPlan();

  auto& js = m_jit.js;
  if (m_jit.jo.fastmem && !(flags & (SAFE_LOADSTORE_NO_FASTMEM | SAFE_LOADSTORE_NO_UPDATE_PC)) &&
      !force_slow_access)
  {
    bool skip_dirty_mark = false;
    if (dirty_gpr >= 0 && dirty_gpr < 32)
    {
      if (dirty_plan.action == DirtyMarkAction::Span)
      {
        // Emit the coalesced span mark BEFORE backpatchStart so even if this first store is later
        // backpatched, the span mark still executes and covers all subsequent coalesced stores.
        BitSet32 preserve = registersInUse;
        preserve |= BitSet32{static_cast<int>(reg_addr)};
        if (reg_value.IsSimpleReg())
          preserve |= BitSet32{static_cast<int>(reg_value.GetSimpleReg())};
        EmitJITDirtyBitmapSpan(reg_addr, dirty_plan.span_lo, dirty_plan.span_hi, preserve);
        m_dirty_epoch_emitted[dirty_gpr] = true;
        skip_dirty_mark = true;
      }
      else if (dirty_plan.action == DirtyMarkAction::Skip && m_dirty_epoch_emitted[dirty_gpr])
      {
        skip_dirty_mark = true;
      }
    }

    u8* backpatchStart = GetWritableCodePtr();
    MovInfo mov;
    UnsafeWriteRegToReg(reg_value, reg_addr, accessSize, offset, swap, &mov, registersInUse,
                        skip_dirty_mark);
    TrampolineInfo& info = m_back_patch_info[mov.address];
    info.pc = js.compilerPC;
    info.nonAtomicSwapStoreSrc = mov.nonAtomicSwapStore ? mov.nonAtomicSwapStoreSrc : INVALID_REG;
    info.start = backpatchStart;
    info.read = false;
    info.op_arg = reg_value;
    info.op_reg = reg_addr;
    info.offsetAddedToAddress = false;
    info.accessSize = accessSize >> 3;
    info.offset = offset;
    info.registersInUse = registersInUse;
    info.flags = flags;
    ptrdiff_t padding = BACKPATCH_SIZE - (GetCodePtr() - backpatchStart);
    if (padding > 0)
    {
      NOP(padding);
    }
    info.len = static_cast<u16>(GetCodePtr() - info.start);

    js.fastmemLoadStore = mov.address;

    return;
  }

  if (offset)
  {
    if (flags & SAFE_LOADSTORE_CLOBBER_RSCRATCH_INSTEAD_OF_ADDR)
    {
      LEA(32, RSCRATCH, MDisp(reg_addr, (u32)offset));
      reg_addr = RSCRATCH;
    }
    else
    {
      ADD(32, R(reg_addr), Imm32((u32)offset));
    }
  }

  FixupBranch exit;
  const bool dr_set =
      (flags & SAFE_LOADSTORE_DR_ON) || (m_jit.m_ppc_state.feature_flags & FEATURE_FLAG_MSR_DR);
  const bool fast_check_address =
      !force_slow_access && dr_set && m_jit.jo.fastmem_arena && !m_jit.m_ppc_state.m_enable_dcache;
  if (fast_check_address)
  {
    FixupBranch slow = CheckIfSafeAddress(reg_value, reg_addr, registersInUse);
    UnsafeWriteRegToReg(reg_value, reg_addr, accessSize, 0, swap, nullptr, registersInUse);
    if (m_far_code.Enabled())
      SwitchToFarCode();
    else
      exit = J(Jump::Near);
    SetJumpTarget(slow);
  }

  // In the case of Jit64AsmCommon routines, the state we want to store here isn't known
  // when compiling the routine, so the caller has to store it themselves.
  if (!(flags & SAFE_LOADSTORE_NO_UPDATE_PC))
  {
    FlushPCBeforeSlowAccess();
  }

  size_t rsp_alignment = (flags & SAFE_LOADSTORE_NO_PROLOG) ? 8 : 0;
  ABI_PushRegistersAndAdjustStack(registersInUse, rsp_alignment);

  // If the input is an immediate, we need to put it in a register.
  X64Reg reg;
  if (reg_value.IsImm())
  {
    reg = reg_addr == ABI_PARAM1 ? RSCRATCH : ABI_PARAM1;
    MOV(accessSize, R(reg), reg_value);
  }
  else
  {
    reg = reg_value.GetSimpleReg();
  }

  switch (accessSize)
  {
  case 64:
    ABI_CallFunctionPRR(swap ? PowerPC::WriteFromJit<u64> : PowerPC::WriteU64SwapFromJit,
                        &m_jit.m_mmu, reg, reg_addr);
    break;
  case 32:
    ABI_CallFunctionPRR(swap ? PowerPC::WriteFromJit<u32> : PowerPC::WriteU32SwapFromJit,
                        &m_jit.m_mmu, reg, reg_addr);
    break;
  case 16:
    ABI_CallFunctionPRR(swap ? PowerPC::WriteFromJit<u16> : PowerPC::WriteU16SwapFromJit,
                        &m_jit.m_mmu, reg, reg_addr);
    break;
  case 8:
    ABI_CallFunctionPRR(PowerPC::WriteFromJit<u8>, &m_jit.m_mmu, reg, reg_addr);
    break;
  }
  ABI_PopRegistersAndAdjustStack(registersInUse, rsp_alignment);

  MemoryExceptionCheck();

  if (fast_check_address)
  {
    if (m_far_code.Enabled())
    {
      exit = J(Jump::Near);
      SwitchToNearCode();
    }
    SetJumpTarget(exit);
  }
}

void EmuCodeBlock::SafeWriteRegToReg(Gen::X64Reg reg_value, Gen::X64Reg reg_addr, int accessSize,
                                     s32 offset, BitSet32 registersInUse, int flags)
{
  SafeWriteRegToReg(R(reg_value), reg_addr, accessSize, offset, registersInUse, flags);
}

bool EmuCodeBlock::WriteClobbersRegValue(int accessSize, bool swap)
{
  return swap && !cpu_info.bMOVBE && accessSize > 8;
}

bool EmuCodeBlock::WriteToConstAddress(int accessSize, OpArg arg, u32 address,
                                       BitSet32 registersInUse)
{
  arg = FixImmediate(accessSize, arg);

  // If we already know the address through constant folding, we can do some
  // fun tricks...
  if (m_jit.jo.optimizeGatherPipe && m_jit.m_mmu.IsOptimizableGatherPipeWrite(address))
  {
    X64Reg arg_reg = RSCRATCH;

    // With movbe, we can store inplace without temporary register
    if (arg.IsSimpleReg() && cpu_info.bMOVBE)
      arg_reg = arg.GetSimpleReg();

    if (!arg.IsSimpleReg(arg_reg))
      MOV(accessSize, R(arg_reg), arg);

    // And store it in the gather pipe
    MOV(64, R(RSCRATCH2), PPCSTATE(gather_pipe_ptr));
    SwapAndStore(accessSize, MatR(RSCRATCH2), arg_reg);
    ADD(64, R(RSCRATCH2), Imm8(accessSize >> 3));
    MOV(64, PPCSTATE(gather_pipe_ptr), R(RSCRATCH2));

    m_jit.js.fifoBytesSinceCheck += accessSize >> 3;
    return false;
  }
  else if (m_jit.jo.fastmem_arena && m_jit.m_mmu.IsOptimizableRAMAddress(address, accessSize))
  {
    WriteToConstRamAddress(accessSize, arg, address);
    return false;
  }
  else
  {
    FlushPCBeforeSlowAccess();

    ABI_PushRegistersAndAdjustStack(registersInUse, 0);
    switch (accessSize)
    {
    case 64:
      ABI_CallFunctionPAC(64, PowerPC::WriteFromJit<u64>, &m_jit.m_mmu, arg, address);
      break;
    case 32:
      ABI_CallFunctionPAC(32, PowerPC::WriteFromJit<u32>, &m_jit.m_mmu, arg, address);
      break;
    case 16:
      ABI_CallFunctionPAC(16, PowerPC::WriteFromJit<u16>, &m_jit.m_mmu, arg, address);
      break;
    case 8:
      ABI_CallFunctionPAC(8, PowerPC::WriteFromJit<u8>, &m_jit.m_mmu, arg, address);
      break;
    }
    ABI_PopRegistersAndAdjustStack(registersInUse, 0);
    return true;
  }
}

void EmuCodeBlock::WriteToConstRamAddress(int accessSize, OpArg arg, u32 address, bool swap)
{
  X64Reg reg;
  if (arg.IsImm())
  {
    arg = SwapImmediate(accessSize, arg);
    EmitJITDirtyBitmapUpdate(address, static_cast<u32>(accessSize >> 3), INVALID_REG);
    MOV(32, R(RSCRATCH), Imm32(address));
    MOV(accessSize, MRegSum(RMEM, RSCRATCH), arg);
    return;
  }

  if (!arg.IsSimpleReg() || (!cpu_info.bMOVBE && swap && arg.GetSimpleReg() != RSCRATCH))
  {
    MOV(accessSize, R(RSCRATCH), arg);
    reg = RSCRATCH;
  }
  else
  {
    reg = arg.GetSimpleReg();
  }

  EmitJITDirtyBitmapUpdate(address, static_cast<u32>(accessSize >> 3), reg);
  MOV(32, R(RSCRATCH2), Imm32(address));
  if (swap)
    SwapAndStore(accessSize, MRegSum(RMEM, RSCRATCH2), reg);
  else
    MOV(accessSize, MRegSum(RMEM, RSCRATCH2), R(reg));
}

void EmuCodeBlock::JitGetAndClearCAOV(bool oe)
{
  if (oe)
    AND(8, PPCSTATE(xer_so_ov), Imm8(~XER_OV_MASK));  // XER.OV = 0
  SHR(8, PPCSTATE(xer_ca), Imm8(1));                  // carry = XER.CA, XER.CA = 0
}

void EmuCodeBlock::JitSetCA()
{
  MOV(8, PPCSTATE(xer_ca), Imm8(1));  // XER.CA = 1
}

// Some testing shows CA is set roughly ~1/3 of the time (relative to clears), so
// branchless calculation of CA is probably faster in general.
void EmuCodeBlock::JitSetCAIf(CCFlags conditionCode)
{
  SETcc(conditionCode, PPCSTATE(xer_ca));
}

void EmuCodeBlock::JitClearCA()
{
  MOV(8, PPCSTATE(xer_ca), Imm8(0));
}

// Abstract between AVX and SSE: automatically handle 3-operand instructions
void EmuCodeBlock::avx_op(void (XEmitter::*avxOp)(X64Reg, X64Reg, const OpArg&),
                          void (XEmitter::*sseOp)(X64Reg, const OpArg&), X64Reg regOp,
                          const OpArg& arg1, const OpArg& arg2, bool packed, bool reversible,
                          X64Reg scratch)
{
  if (arg1.IsSimpleReg(regOp))
  {
    (this->*sseOp)(regOp, arg2);
  }
  else if (reversible && arg2.IsSimpleReg(regOp))
  {
    (this->*sseOp)(regOp, arg1);
  }
  else if (cpu_info.bAVX && arg1.IsSimpleReg())
  {
    (this->*avxOp)(regOp, arg1.GetSimpleReg(), arg2);
  }
  else if (cpu_info.bAVX && reversible && arg2.IsSimpleReg())
  {
    (this->*avxOp)(regOp, arg2.GetSimpleReg(), arg1);
  }
  else if (!arg2.IsSimpleReg(regOp))
  {
    if (packed)
      MOVAPD(regOp, arg1);
    else
      MOVSD(regOp, arg1);
    (this->*sseOp)(regOp, arg1 == arg2 ? R(regOp) : arg2);
  }
  else if (reversible && !arg1.IsSimpleReg(regOp))
  {
    if (packed)
      MOVAPD(regOp, arg2);
    else
      MOVSD(regOp, arg2);
    (this->*sseOp)(regOp, arg1 == arg2 ? R(regOp) : arg1);
  }
  else
  {
    // The ugly case: Not reversible, and we have regOp == arg2 without AVX or with arg1 == memory
    if (!arg1.IsSimpleReg(scratch))
      MOVAPD(scratch, arg1);
    if (cpu_info.bAVX)
    {
      (this->*avxOp)(regOp, scratch, arg2);
    }
    else
    {
      (this->*sseOp)(scratch, arg2);
      if (packed)
        MOVAPD(regOp, R(scratch));
      else
        MOVSD(regOp, R(scratch));
    }
  }
}

// Abstract between AVX and SSE: automatically handle 3-operand instructions
void EmuCodeBlock::avx_op(void (XEmitter::*avxOp)(X64Reg, X64Reg, const OpArg&, u8),
                          void (XEmitter::*sseOp)(X64Reg, const OpArg&, u8), X64Reg regOp,
                          const OpArg& arg1, const OpArg& arg2, u8 imm, X64Reg scratch)
{
  if (arg1.IsSimpleReg(regOp))
  {
    (this->*sseOp)(regOp, arg2, imm);
  }
  else if (cpu_info.bAVX && arg1.IsSimpleReg())
  {
    (this->*avxOp)(regOp, arg1.GetSimpleReg(), arg2, imm);
  }
  else if (!arg2.IsSimpleReg(regOp))
  {
    MOVAPD(regOp, arg1);
    (this->*sseOp)(regOp, arg1 == arg2 ? R(regOp) : arg2, imm);
  }
  else
  {
    // The ugly case: regOp == arg2 without AVX, or with arg1 == memory
    if (!arg1.IsSimpleReg(scratch))
      MOVAPD(scratch, arg1);
    if (cpu_info.bAVX)
    {
      (this->*avxOp)(regOp, scratch, arg2, imm);
    }
    else
    {
      (this->*sseOp)(scratch, arg2, imm);
      if (regOp != scratch)
        MOVAPD(regOp, R(scratch));
    }
  }
}

// Abstract between AVX and SSE: automatically handle 3-operand instructions
void EmuCodeBlock::avx_op(void (XEmitter::*avxOp)(X64Reg, X64Reg, u8),
                          void (XEmitter::*sseOp)(X64Reg, u8), X64Reg regOp1, X64Reg regOp2, u8 imm)
{
  if (regOp1 == regOp2)
  {
    (this->*sseOp)(regOp1, imm);
  }
  else if (cpu_info.bAVX)
  {
    (this->*avxOp)(regOp1, regOp2, imm);
  }
  else
  {
    MOVAPD(regOp1, R(regOp2));
    (this->*sseOp)(regOp1, imm);
  }
}

alignas(16) static const u64 psMantissaTruncate[2] = {0xFFFFFFFFF8000000ULL, 0xFFFFFFFFF8000000ULL};
alignas(16) static const u64 psRoundBit[2] = {0x8000000, 0x8000000};

// Emulate the odd truncation/rounding that the PowerPC does on the RHS operand before
// a single precision multiply. To be precise, it drops the low 28 bits of the mantissa,
// rounding to nearest as it does.
// It needs a temp, so let the caller pass that in.
void EmuCodeBlock::Force25BitPrecision(X64Reg output, const OpArg& input, X64Reg tmp)
{
  if (m_jit.jo.accurateSinglePrecision)
  {
    DEBUG_ASSERT(output != tmp);
    // mantissa = (mantissa & ~0xFFFFFFF) + ((mantissa & (1ULL << 27)) << 1);
    if (input.IsSimpleReg() && !input.IsSimpleReg(tmp) && cpu_info.bAVX)
    {
      VPAND(tmp, input.GetSimpleReg(), MConst(psRoundBit));
      VPAND(output, input.GetSimpleReg(), MConst(psMantissaTruncate));
      PADDQ(output, R(tmp));
    }
    else
    {
      if (!input.IsSimpleReg(output))
        MOVAPD(output, input);
      avx_op(&XEmitter::VPAND, &XEmitter::PAND, tmp, R(output), MConst(psRoundBit), true, true);
      PAND(output, MConst(psMantissaTruncate));
      PADDQ(output, R(tmp));
    }
  }
  else if (!input.IsSimpleReg(output))
  {
    MOVAPD(output, input);
  }
}

alignas(16) static const __m128i double_qnan_bit = _mm_set_epi64x(0xffffffffffffffff,
                                                                  0xfff7ffffffffffff);

// Converting single->double is a bit easier because all single denormals are double normals.
void EmuCodeBlock::ConvertSingleToDouble(X64Reg dst, X64Reg src, bool src_is_gpr)
{
  X64Reg gprsrc = src_is_gpr ? src : RSCRATCH;
  if (src_is_gpr)
  {
    MOVD_xmm(dst, R(src));
  }
  else
  {
    if (dst != src)
      MOVAPS(dst, R(src));
    MOVD_xmm(R(RSCRATCH), src);
  }

  UCOMISS(dst, R(dst));
  CVTSS2SD(dst, R(dst));
  FixupBranch nanConversion = J_CC(CC_P, Jump::Near);

  SwitchToFarCode();
  SetJumpTarget(nanConversion);
  TEST(32, R(gprsrc), Imm32(0x00400000));
  FixupBranch continue1 = J_CC(CC_NZ, Jump::Near);
  ANDPD(dst, MConst(double_qnan_bit));
  FixupBranch continue2 = J(Jump::Near);
  SwitchToNearCode();

  SetJumpTarget(continue1);
  SetJumpTarget(continue2);
  MOVDDUP(dst, R(dst));
}

alignas(16) static const u64 psDoubleExp[2] = {Common::DOUBLE_EXP, 0};
alignas(16) static const u64 psDoubleFrac[2] = {Common::DOUBLE_FRAC, 0};
alignas(16) static const u64 psDoubleNoSign[2] = {~Common::DOUBLE_SIGN, 0};

alignas(16) static const u32 psFloatExp[4] = {Common::FLOAT_EXP, 0, 0, 0};
alignas(16) static const u32 psFloatFrac[4] = {Common::FLOAT_FRAC, 0, 0, 0};
alignas(16) static const u32 psFloatNoSign[4] = {~Common::FLOAT_SIGN, 0, 0, 0};

// TODO: it might be faster to handle FPRF in the same way as CR is currently handled for integer,
// storing the result of each floating point op and calculating it when needed. This is trickier
// than for integers though, because there's 32 possible FPRF bit combinations but only 9 categories
// of floating point values. Fortunately, PPCAnalyzer can optimize out a large portion of FPRF
// calculations, so maybe this isn't quite that necessary.
void EmuCodeBlock::SetFPRF(Gen::X64Reg xmm, bool single)
{
  const int input_size = single ? 32 : 64;

  AND(32, PPCSTATE(fpscr), Imm32(~FPRF_MASK));

  FixupBranch continue1, continue2, continue3, continue4;
  if (cpu_info.bSSE4_1)
  {
    MOVQ_xmm(R(RSCRATCH), xmm);
    // Get the sign bit; almost all the branches need it.
    SHR(input_size, R(RSCRATCH), Imm8(input_size - 1));
    if (single)
      PTEST(xmm, MConst(psFloatExp));
    else
      PTEST(xmm, MConst(psDoubleExp));
    FixupBranch maxExponent = J_CC(CC_C);
    FixupBranch zeroExponent = J_CC(CC_Z);

    // Nice normalized number: sign ? PPC_FPCLASS_NN : PPC_FPCLASS_PN;
    LEA(32, RSCRATCH,
        MScaled(RSCRATCH, Common::PPC_FPCLASS_NN - Common::PPC_FPCLASS_PN, Common::PPC_FPCLASS_PN));
    continue1 = J();

    SetJumpTarget(maxExponent);
    if (single)
      PTEST(xmm, MConst(psFloatFrac));
    else
      PTEST(xmm, MConst(psDoubleFrac));
    FixupBranch notNAN = J_CC(CC_Z);

    // Max exponent + mantissa: PPC_FPCLASS_QNAN
    MOV(32, R(RSCRATCH), Imm32(Common::PPC_FPCLASS_QNAN));
    continue2 = J();

    // Max exponent + no mantissa: sign ? PPC_FPCLASS_NINF : PPC_FPCLASS_PINF;
    SetJumpTarget(notNAN);
    LEA(32, RSCRATCH,
        MScaled(RSCRATCH, Common::PPC_FPCLASS_NINF - Common::PPC_FPCLASS_PINF,
                Common::PPC_FPCLASS_PINF));
    continue3 = J();

    SetJumpTarget(zeroExponent);
    if (single)
      PTEST(xmm, MConst(psFloatNoSign));
    else
      PTEST(xmm, MConst(psDoubleNoSign));
    FixupBranch zero = J_CC(CC_Z);

    // No exponent + mantissa: sign ? PPC_FPCLASS_ND : PPC_FPCLASS_PD;
    LEA(32, RSCRATCH,
        MScaled(RSCRATCH, Common::PPC_FPCLASS_ND - Common::PPC_FPCLASS_PD, Common::PPC_FPCLASS_PD));
    continue4 = J();

    // Zero: sign ? PPC_FPCLASS_NZ : PPC_FPCLASS_PZ;
    SetJumpTarget(zero);
    SHL(32, R(RSCRATCH), Imm8(4));
    ADD(32, R(RSCRATCH), Imm8(Common::PPC_FPCLASS_PZ));
  }
  else
  {
    MOVQ_xmm(R(RSCRATCH), xmm);
    if (single)
      TEST(32, R(RSCRATCH), Imm32(Common::FLOAT_EXP));
    else
      TEST(64, R(RSCRATCH), MConst(psDoubleExp));
    FixupBranch zeroExponent = J_CC(CC_Z);

    if (single)
    {
      AND(32, R(RSCRATCH), Imm32(~Common::FLOAT_SIGN));
      CMP(32, R(RSCRATCH), Imm32(Common::FLOAT_EXP));
    }
    else
    {
      AND(64, R(RSCRATCH), MConst(psDoubleNoSign));
      CMP(64, R(RSCRATCH), MConst(psDoubleExp));
    }
    FixupBranch nan =
        J_CC(CC_G);  // This works because if the sign bit is set, RSCRATCH is negative
    FixupBranch infinity = J_CC(CC_E);

    MOVQ_xmm(R(RSCRATCH), xmm);
    SHR(input_size, R(RSCRATCH), Imm8(input_size - 1));
    LEA(32, RSCRATCH,
        MScaled(RSCRATCH, Common::PPC_FPCLASS_NN - Common::PPC_FPCLASS_PN, Common::PPC_FPCLASS_PN));
    continue1 = J();

    SetJumpTarget(nan);
    MOV(32, R(RSCRATCH), Imm32(Common::PPC_FPCLASS_QNAN));
    continue2 = J();

    SetJumpTarget(infinity);
    MOVQ_xmm(R(RSCRATCH), xmm);
    SHR(input_size, R(RSCRATCH), Imm8(input_size - 1));
    LEA(32, RSCRATCH,
        MScaled(RSCRATCH, Common::PPC_FPCLASS_NINF - Common::PPC_FPCLASS_PINF,
                Common::PPC_FPCLASS_PINF));
    continue3 = J();

    SetJumpTarget(zeroExponent);
    if (single)
      TEST(input_size, R(RSCRATCH), Imm32(~Common::FLOAT_SIGN));
    else
      TEST(input_size, R(RSCRATCH), MConst(psDoubleNoSign));
    FixupBranch zero = J_CC(CC_Z);

    SHR(input_size, R(RSCRATCH), Imm8(input_size - 1));
    LEA(32, RSCRATCH,
        MScaled(RSCRATCH, Common::PPC_FPCLASS_ND - Common::PPC_FPCLASS_PD, Common::PPC_FPCLASS_PD));
    continue4 = J();

    SetJumpTarget(zero);
    SHR(input_size, R(RSCRATCH), Imm8(input_size - 1));
    SHL(32, R(RSCRATCH), Imm8(4));
    ADD(32, R(RSCRATCH), Imm8(Common::PPC_FPCLASS_PZ));
  }

  SetJumpTarget(continue1);
  SetJumpTarget(continue2);
  SetJumpTarget(continue3);
  SetJumpTarget(continue4);
  SHL(32, R(RSCRATCH), Imm8(FPRF_SHIFT));
  OR(32, PPCSTATE(fpscr), R(RSCRATCH));
}

void EmuCodeBlock::Clear()
{
  m_back_patch_info.clear();
  m_exception_handler_at_loc.clear();
}
