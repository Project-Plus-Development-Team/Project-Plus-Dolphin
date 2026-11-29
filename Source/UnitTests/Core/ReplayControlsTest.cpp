// Copyright 2026 Brawlback Team
// SPDX-License-Identifier: GPL-2.0-or-later

#include <optional>

#include <gtest/gtest.h>

#include "Common/Config/Config.h"
#include "Core/Config/MainSettings.h"
#include "Core/Rollback/ReplayControls.h"

namespace ReplayControls
{
TEST(ReplayControls, StepsToNeighbouringSpeed)
{
  EXPECT_EQ(NextSpeed(1.0f, 1), 1.5f);
  EXPECT_EQ(NextSpeed(1.0f, -1), 0.75f);
}

TEST(ReplayControls, StopsAtTheEnds)
{
  EXPECT_EQ(NextSpeed(2.0f, 1), std::nullopt);
  EXPECT_EQ(NextSpeed(0.25f, -1), std::nullopt);
}

TEST(ReplayControls, SpeedBetweenStepsMovesToTheNearestStep)
{
  EXPECT_EQ(NextSpeed(1.2f, 1), 1.5f);
  EXPECT_EQ(NextSpeed(1.2f, -1), 1.0f);
}

TEST(ReplayControls, SpeedOutsideTheStepsMovesTowardThem)
{
  EXPECT_EQ(NextSpeed(0.1f, 1), 0.25f);
  EXPECT_EQ(NextSpeed(0.1f, -1), std::nullopt);
  EXPECT_EQ(NextSpeed(3.0f, -1), 2.0f);
  EXPECT_EQ(NextSpeed(3.0f, 1), std::nullopt);
}

TEST(ReplayControls, UnlimitedSpeedCanOnlySlowDown)
{
  EXPECT_EQ(NextSpeed(0.0f, 1), std::nullopt);
  EXPECT_EQ(NextSpeed(0.0f, -1), 2.0f);
}

TEST(ReplayControls, NoDirectionKeepsTheSpeed)
{
  EXPECT_EQ(NextSpeed(1.0f, 0), std::nullopt);
}

// The game's own replays are played from the file the launch names; nothing else marks them.
TEST(ReplayControls, GameReplayFileCountsAsReplayPlaying)
{
  Config::Init();
  EXPECT_FALSE(IsReplayPlaying());

  Config::SetCurrent(Config::MAIN_REPLAY_PLAYBACK_FILE, "rp_261108_1134_05.bin");
  EXPECT_TRUE(IsReplayPlaying());

  Config::SetCurrent(Config::MAIN_REPLAY_PLAYBACK_FILE, "");
  EXPECT_FALSE(IsReplayPlaying());
  Config::Shutdown();
}
}  // namespace ReplayControls
