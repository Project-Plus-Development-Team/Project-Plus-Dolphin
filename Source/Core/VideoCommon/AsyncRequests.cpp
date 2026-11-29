// Copyright 2015 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "VideoCommon/AsyncRequests.h"

#include "Core/Rollback/Rollback.h"
#include "Core/System.h"

#include "VideoCommon/Fifo.h"
#include "VideoCommon/VertexManagerBase.h"
#include "VideoCommon/VideoBackendBase.h"
#include "VideoCommon/VideoEvents.h"

AsyncRequests AsyncRequests::s_singleton;

AsyncRequests::AsyncRequests() = default;

void AsyncRequests::PullEvents()
{
  if (m_queue.Empty())
    return;

  // This is only called if the queue isn't empty.
  // So just flush the pipeline to get accurate results.
  g_vertex_manager->Flush();

  while (!m_queue.Empty())
  {
    std::invoke(std::move(m_queue.Front()));
    m_queue.Pop();
  }
}

void AsyncRequests::QueueEvent(Event&& event, bool blocking)
{
  m_queue.Push(std::move(event));

  auto& system = Core::System::GetInstance();
  // Do not call RunGpu() while a whole-machine snapshot is being saved or loaded, or in
  // deterministic GPU thread mode: in deterministic GPU thread mode RunGpu() does not wake the GPU
  // thread (WakeGpuThread() does below) and only mutates m_syncing_suspended / schedules
  // SyncGPUCallback in CoreTiming. Calling it from host/rollback AsyncRequests (such as
  // EndRollbackBatchExecution's BPReload) injects a phantom SyncGPUCallback on only the peer that
  // rolled back, diverging CoreTiming and guest TB/RAM.
  if (!blocking && !Rollback::InSnapshotDoState() && !system.GetFifo().UseDeterministicGPUThread())
    system.GetFifo().RunGpu();
  system.GetFifo().WakeGpuThread();
}

void AsyncRequests::WaitForEmptyQueue()
{
  m_queue.WaitForEmpty();
}

void AsyncRequests::SetPassthrough(bool enable)
{
  m_passthrough = enable;
}
