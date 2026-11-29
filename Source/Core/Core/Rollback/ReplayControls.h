// Copyright 2026 Brawlback Team
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <optional>
#include <span>

namespace ReplayControls
{
bool IsReplayPlaying();

std::span<const float> SpeedSteps();

// 0 means unlimited.
float GetSpeed();

std::optional<float> NextSpeed(float current, int direction);
bool CanStepSpeed(int direction);
void StepSpeed(int direction);

// Puts back the speed from before the first StepSpeed since the last restore.
void RestoreSpeed();
}  // namespace ReplayControls
