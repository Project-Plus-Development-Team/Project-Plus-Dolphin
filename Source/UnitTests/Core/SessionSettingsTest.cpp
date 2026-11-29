// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <gtest/gtest.h>

#include "Common/Config/Config.h"
#include "Core/Config/GraphicsSettings.h"
#include "Core/Config/MainSettings.h"
#include "Core/NetPlayProto.h"
#include "Core/Rollback/SessionSettings.h"

TEST(SessionSettings, SessionRunsDualCore)
{
  NetPlay::NetSettings settings;
  Rollback::ApplySessionEmulationSettings(&settings);

  EXPECT_TRUE(settings.cpu_thread);
  EXPECT_FALSE(settings.efb_access_enable);
  EXPECT_TRUE(settings.immediate_xfb_enable);
}

// A replay only plays back like its session when playback runs with the session's values.
TEST(SessionSettings, CurrentRunGetsTheSessionValues)
{
  Config::Init();
  // The opposite of every session value, so a value that is not applied fails the test.
  Config::SetCurrent(Config::MAIN_CPU_THREAD, false);
  Config::SetCurrent(Config::GFX_HACK_EFB_ACCESS_ENABLE, true);
  Config::SetCurrent(Config::GFX_HACK_BBOX_ENABLE, true);
  Config::SetCurrent(Config::GFX_PERF_QUERIES_ENABLE, true);
  Config::SetCurrent(Config::GFX_HACK_SKIP_EFB_COPY_TO_RAM, false);
  Config::SetCurrent(Config::GFX_HACK_SKIP_XFB_COPY_TO_RAM, false);
  Config::SetCurrent(Config::GFX_HACK_DISABLE_COPY_TO_VRAM, true);
  Config::SetCurrent(Config::GFX_HACK_DEFER_EFB_COPIES, false);
  Config::SetCurrent(Config::GFX_HACK_EFB_EMULATE_FORMAT_CHANGES, true);
  Config::SetCurrent(Config::GFX_HACK_IMMEDIATE_XFB, false);

  Rollback::ApplySessionEmulationSettingsToCurrentRun();

  NetPlay::NetSettings session;
  Rollback::ApplySessionEmulationSettings(&session);
  EXPECT_EQ(Config::Get(Config::MAIN_CPU_THREAD), session.cpu_thread);
  EXPECT_EQ(Config::Get(Config::GFX_HACK_EFB_ACCESS_ENABLE), session.efb_access_enable);
  EXPECT_EQ(Config::Get(Config::GFX_HACK_BBOX_ENABLE), session.bbox_enable);
  EXPECT_EQ(Config::Get(Config::GFX_PERF_QUERIES_ENABLE), session.perf_queries_enable);
  EXPECT_EQ(Config::Get(Config::GFX_HACK_SKIP_EFB_COPY_TO_RAM), session.efb_to_texture_enable);
  EXPECT_EQ(Config::Get(Config::GFX_HACK_SKIP_XFB_COPY_TO_RAM), session.xfb_to_texture_enable);
  EXPECT_EQ(Config::Get(Config::GFX_HACK_DISABLE_COPY_TO_VRAM), session.disable_copy_to_vram);
  EXPECT_EQ(Config::Get(Config::GFX_HACK_DEFER_EFB_COPIES), session.defer_efb_copies);
  EXPECT_EQ(Config::Get(Config::GFX_HACK_EFB_EMULATE_FORMAT_CHANGES),
            session.efb_emulate_format_changes);
  EXPECT_EQ(Config::Get(Config::GFX_HACK_IMMEDIATE_XFB), session.immediate_xfb_enable);
  Config::Shutdown();
}
