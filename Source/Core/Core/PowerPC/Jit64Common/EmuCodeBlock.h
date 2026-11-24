// Copyright 2016 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <unordered_map>

#include "Common/BitSet.h"
#include "Common/CommonTypes.h"
#include "Common/x64Emitter.h"

#include "Core/PowerPC/Jit64Common/ConstantPool.h"
#include "Core/PowerPC/Jit64Common/FarCodeCache.h"
#include "Core/PowerPC/Jit64Common/TrampolineInfo.h"

namespace MMIO
{
class Mapping;
}

class Jit64;

// Like XCodeBlock but has some utilities for memory access.
class EmuCodeBlock : public Gen::X64CodeBlock
{
public:
  explicit EmuCodeBlock(Jit64& jit) : m_jit{jit} {}
  void MemoryExceptionCheck();

  // Simple functions to switch between near and far code emitting
  void SwitchToFarCode();
  void SwitchToNearCode();

  template <typename T>
  const void* GetConstantFromPool(const T& value)
  {
    return m_const_pool.GetConstant(&value, sizeof(T), 1, 0);
  }

  template <typename T>
  Gen::OpArg MConst(const T& value)
  {
    return Gen::M(GetConstantFromPool(value));
  }

  template <typename T, size_t N>
  Gen::OpArg MConst(const T (&value)[N], size_t index = 0)
  {
    return Gen::M(m_const_pool.GetConstant(&value, sizeof(T), N, index));
  }

  void FlushPCBeforeSlowAccess();

  // Writes upper 15 bits of physical address to addr and clobbers the lower 17 bits of addr.
  // Jumps to the returned FixupBranch if lookup fails.
  Gen::FixupBranch BATAddressLookup(Gen::X64Reg addr, Gen::X64Reg tmp, const void* bat_table);

  Gen::FixupBranch CheckIfSafeAddress(const Gen::OpArg& reg_value, Gen::X64Reg reg_addr,
                                      BitSet32 registers_in_use);
  enum class DirtyMarkAction : u8
  {
    Normal,
    Skip,
    Span,
  };

  struct DirtyMarkPlan
  {
    DirtyMarkAction action = DirtyMarkAction::Normal;
    s32 span_lo = 0;
    s32 span_hi = 0;
  };

  void ResetDirtyMarkBlockState()
  {
    m_pending_dirty_mark_plan = {};
    m_pending_dirty_mark_gpr = -1;
    m_dirty_epoch_emitted = {};
  }
  void ClearPendingDirtyMarkPlan()
  {
    m_pending_dirty_mark_plan = {};
    m_pending_dirty_mark_gpr = -1;
  }
  void SetPendingDirtyMarkPlan(int gpr_base, DirtyMarkPlan plan)
  {
    m_pending_dirty_mark_gpr = gpr_base;
    m_pending_dirty_mark_plan = plan;
  }
  void ClearDirtyEpochEmitted(int gpr_base)
  {
    if (gpr_base >= 0 && gpr_base < 32)
      m_dirty_epoch_emitted[gpr_base] = false;
  }
  void ClearAllDirtyEpochsEmitted() { m_dirty_epoch_emitted = {}; }

  // Marks the guest page of reg_addr + offset dirty for rollback (Core/Rollback/DirtyBitmap.h).
  // Every guest RAM store the JIT emits must call this.
  void EmitJITDirtyBitmapUpdate(Gen::X64Reg reg_addr, s32 offset, u32 size = 1,
                                BitSet32 registers_to_preserve = {});
  // Marks the endpoint pages of [reg_addr + span_lo, reg_addr + span_hi] (0 <= span_hi - span_lo < 512).
  void EmitJITDirtyBitmapSpan(Gen::X64Reg reg_addr, s32 span_lo, s32 span_hi,
                              BitSet32 registers_to_preserve = {});
  // Constant addresses need no runtime page calculation or register save/restore.
  void EmitJITDirtyBitmapUpdate(u32 address, u32 size, Gen::X64Reg value_reg);
  // these return the address of the MOV, for backpatching
  void UnsafeWriteRegToReg(Gen::OpArg reg_value, Gen::X64Reg reg_addr, int accessSize,
                           s32 offset = 0, bool swap = true, Gen::MovInfo* info = nullptr,
                           BitSet32 registers_in_use = {}, bool skip_dirty_mark = false);
  void UnsafeWriteRegToReg(Gen::X64Reg reg_value, Gen::X64Reg reg_addr, int accessSize,
                           s32 offset = 0, bool swap = true, Gen::MovInfo* info = nullptr,
                           BitSet32 registers_in_use = {}, bool skip_dirty_mark = false);

  bool UnsafeLoadToReg(Gen::X64Reg reg_value, Gen::OpArg opAddress, int accessSize, s32 offset,
                       bool signExtend, Gen::MovInfo* info = nullptr);

  // Generate a load/write from the MMIO handler for a given address. Only
  // call for known addresses in MMIO range (MMIO::IsMMIOAddress).
  void MMIOLoadToReg(MMIO::Mapping* mmio, Gen::X64Reg reg_value, BitSet32 registers_in_use,
                     u32 address, int access_size, bool sign_extend);

  enum SafeLoadStoreFlags
  {
    SAFE_LOADSTORE_NO_SWAP = 1,
    SAFE_LOADSTORE_NO_PROLOG = 2,
    // This indicates that the write being generated cannot be patched (and thus can't use fastmem)
    SAFE_LOADSTORE_NO_FASTMEM = 4,
    SAFE_LOADSTORE_CLOBBER_RSCRATCH_INSTEAD_OF_ADDR = 8,
    // Always call into C++ (used when generating fallbacks in trampolines)
    SAFE_LOADSTORE_FORCE_SLOW_ACCESS = 16,
    SAFE_LOADSTORE_DR_ON = 32,
    // Generated from a context that doesn't have the PC of the instruction that caused it
    SAFE_LOADSTORE_NO_UPDATE_PC = 64,
  };

  void SafeLoadToReg(Gen::X64Reg reg_value, const Gen::OpArg& opAddress, int accessSize, s32 offset,
                     BitSet32 registersInUse, bool signExtend, int flags = 0);
  void SafeLoadToRegImmediate(Gen::X64Reg reg_value, u32 address, int accessSize,
                              BitSet32 registersInUse, bool signExtend,
                              bool force_slow_access = false);

  // Clobbers RSCRATCH or reg_addr depending on the relevant flag.  Preserves
  // reg_value if the load fails and js.memcheck is enabled.
  // Works with immediate inputs and simple registers only.
  void SafeWriteRegToReg(Gen::OpArg reg_value, Gen::X64Reg reg_addr, int accessSize, s32 offset,
                         BitSet32 registersInUse, int flags = 0);
  void SafeWriteRegToReg(Gen::X64Reg reg_value, Gen::X64Reg reg_addr, int accessSize, s32 offset,
                         BitSet32 registersInUse, int flags = 0);

  // applies to safe and unsafe WriteRegToReg
  bool WriteClobbersRegValue(int accessSize, bool swap);

  // returns true if an exception could have been caused
  bool WriteToConstAddress(int accessSize, Gen::OpArg arg, u32 address, BitSet32 registersInUse);
  void WriteToConstRamAddress(int accessSize, Gen::OpArg arg, u32 address, bool swap = true);

  void JitGetAndClearCAOV(bool oe);
  void JitSetCA();
  void JitSetCAIf(Gen::CCFlags conditionCode);
  void JitClearCA();

  void avx_op(void (Gen::XEmitter::*avxOp)(Gen::X64Reg, Gen::X64Reg, const Gen::OpArg&),
              void (Gen::XEmitter::*sseOp)(Gen::X64Reg, const Gen::OpArg&), Gen::X64Reg regOp,
              const Gen::OpArg& arg1, const Gen::OpArg& arg2, bool packed = true,
              bool reversible = false, Gen::X64Reg scratch = Gen::XMM0);
  void avx_op(void (Gen::XEmitter::*avxOp)(Gen::X64Reg, Gen::X64Reg, const Gen::OpArg&, u8),
              void (Gen::XEmitter::*sseOp)(Gen::X64Reg, const Gen::OpArg&, u8), Gen::X64Reg regOp,
              const Gen::OpArg& arg1, const Gen::OpArg& arg2, u8 imm,
              Gen::X64Reg scratch = Gen::XMM0);
  void avx_op(void (Gen::XEmitter::*avxOp)(Gen::X64Reg, Gen::X64Reg, u8),
              void (Gen::XEmitter::*sseOp)(Gen::X64Reg, u8), Gen::X64Reg regOp1, Gen::X64Reg regOp2,
              u8 imm);

  void Force25BitPrecision(Gen::X64Reg output, const Gen::OpArg& input, Gen::X64Reg tmp);

  // RSCRATCH might get trashed
  void ConvertSingleToDouble(Gen::X64Reg dst, Gen::X64Reg src, bool src_is_gpr = false);
  void ConvertDoubleToSingle(Gen::X64Reg dst, Gen::X64Reg src);
  void SetFPRF(Gen::X64Reg xmm, bool single);
  void Clear();

protected:
  Jit64& m_jit;
  ConstantPool m_const_pool;
  FarCodeCache m_far_code;

  // Backed up when we switch to far code.
  u8* m_near_code = nullptr;
  u8* m_near_code_end = nullptr;
  bool m_near_code_write_failed = false;

  std::unordered_map<u8*, TrampolineInfo> m_back_patch_info;
  std::unordered_map<u8*, u8*> m_exception_handler_at_loc;

  DirtyMarkPlan m_pending_dirty_mark_plan{};
  int m_pending_dirty_mark_gpr = -1;
  BitSet32 m_dirty_epoch_emitted{};
};
