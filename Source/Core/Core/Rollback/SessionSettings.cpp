// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "Core/Rollback/SessionSettings.h"

#include "Core/Config/GraphicsSettings.h"
#include "Core/Config/MainSettings.h"
#include "Core/NetPlayProto.h"

namespace Rollback
{
void ApplySessionEmulationSettings(NetPlay::NetSettings* settings)
{
  settings->cpu_thread = true;
  settings->efb_access_enable = false;
  settings->bbox_enable = false;
  settings->perf_queries_enable = false;
  settings->efb_to_texture_enable = true;
  settings->xfb_to_texture_enable = true;
  settings->disable_copy_to_vram = false;
  settings->defer_efb_copies = true;
  settings->efb_emulate_format_changes = false;
  settings->immediate_xfb_enable = true;
}

void ApplySessionEmulationSettingsToCurrentRun()
{
  NetPlay::NetSettings settings;
  ApplySessionEmulationSettings(&settings);

  // The same config values the NetPlay config layer sets from these fields.
  Config::SetCurrent(Config::MAIN_CPU_THREAD, settings.cpu_thread);
  Config::SetCurrent(Config::GFX_HACK_EFB_ACCESS_ENABLE, settings.efb_access_enable);
  Config::SetCurrent(Config::GFX_HACK_BBOX_ENABLE, settings.bbox_enable);
  Config::SetCurrent(Config::GFX_PERF_QUERIES_ENABLE, settings.perf_queries_enable);
  Config::SetCurrent(Config::GFX_HACK_SKIP_EFB_COPY_TO_RAM, settings.efb_to_texture_enable);
  Config::SetCurrent(Config::GFX_HACK_SKIP_XFB_COPY_TO_RAM, settings.xfb_to_texture_enable);
  Config::SetCurrent(Config::GFX_HACK_DISABLE_COPY_TO_VRAM, settings.disable_copy_to_vram);
  Config::SetCurrent(Config::GFX_HACK_DEFER_EFB_COPIES, settings.defer_efb_copies);
  Config::SetCurrent(Config::GFX_HACK_EFB_EMULATE_FORMAT_CHANGES,
                     settings.efb_emulate_format_changes);
  Config::SetCurrent(Config::GFX_HACK_IMMEDIATE_XFB, settings.immediate_xfb_enable);
}
}  // namespace Rollback
