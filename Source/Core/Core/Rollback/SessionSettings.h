// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

namespace NetPlay
{
struct NetSettings;
}

namespace Rollback
{
// Sets the emulation settings every rollback session runs with: Dolphin's deterministic dual-core
// CPU/GPU execution model with full GPU-to-RAM isolation. Nothing the host GPU computes may reach
// guest RAM or CPU registers, and Immediate XFB avoids per-frame SyncGPU stalls on live frames.
void ApplySessionEmulationSettings(NetPlay::NetSettings* settings);

// Sets the same values for this run of Dolphin. Netplay Replay playback boots without a NetPlay
// config layer and must run with the settings of the recorded session: dual core alone changes
// the emulated timing of the GPU FIFO, and with it what the game does.
void ApplySessionEmulationSettingsToCurrentRun();
}  // namespace Rollback
