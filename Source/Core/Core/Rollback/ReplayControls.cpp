// Copyright 2026 Brawlback Team
// SPDX-License-Identifier: GPL-2.0-or-later

#include "Core/Rollback/ReplayControls.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <mutex>
#include <ranges>
#include <utility>

#include <fmt/format.h>

#include "Common/Config/Config.h"
#include "Core/Config/MainSettings.h"
#include "Core/Rollback/GekkoRollback.h"
#include "VideoCommon/OnScreenDisplay.h"

namespace ReplayControls
{
namespace
{
constexpr std::array<float, 6> SPEED_STEPS{0.25f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f};
constexpr float SPEED_EPSILON = 0.01f;

std::mutex s_speed_mutex;
std::optional<float> s_speed_before_replay;
}  // namespace

bool IsReplayPlaying()
{
  return Rollback::IsNetplayReplayPlaying() ||
         !Config::Get(Config::MAIN_REPLAY_PLAYBACK_FILE).empty();
}

std::span<const float> SpeedSteps()
{
  return SPEED_STEPS;
}

float GetSpeed()
{
  return Config::Get(Config::MAIN_EMULATION_SPEED);
}

std::optional<float> NextSpeed(float current, int direction)
{
  if (current <= 0.0f)
    current = std::numeric_limits<float>::max();

  if (direction > 0)
  {
    const auto it = std::ranges::find_if(
        SPEED_STEPS, [current](float step) { return step > current + SPEED_EPSILON; });
    if (it != SPEED_STEPS.end())
      return *it;
  }
  else if (direction < 0)
  {
    const auto slower_first = SPEED_STEPS | std::views::reverse;
    const auto it = std::ranges::find_if(
        slower_first, [current](float step) { return step < current - SPEED_EPSILON; });
    if (it != slower_first.end())
      return *it;
  }
  return std::nullopt;
}

bool CanStepSpeed(int direction)
{
  return NextSpeed(GetSpeed(), direction).has_value();
}

void StepSpeed(int direction)
{
  const float current = GetSpeed();
  const std::optional<float> next = NextSpeed(current, direction);
  if (!next)
    return;

  {
    std::lock_guard lock(s_speed_mutex);
    if (!s_speed_before_replay)
      s_speed_before_replay = current;
  }
  Config::SetCurrent(Config::MAIN_EMULATION_SPEED, *next);
  OSD::AddMessage(fmt::format("Replay speed: {}%", std::lround(*next * 100.0f)));
}

void RestoreSpeed()
{
  std::optional<float> speed;
  {
    std::lock_guard lock(s_speed_mutex);
    speed = std::exchange(s_speed_before_replay, std::nullopt);
  }
  if (speed)
    Config::SetCurrent(Config::MAIN_EMULATION_SPEED, *speed);
}
}  // namespace ReplayControls
