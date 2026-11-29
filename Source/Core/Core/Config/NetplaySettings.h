// Copyright 2017 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <string>

#include "Common/CommonTypes.h"
#include "Common/Config/Config.h"

namespace Config
{
// Configuration Information

// Main.NetPlay

extern const Info<std::string> NETPLAY_TRAVERSAL_SERVER;
extern const Info<u16> NETPLAY_TRAVERSAL_PORT;
extern const Info<u16> NETPLAY_TRAVERSAL_PORT_ALT;
extern const Info<std::string> NETPLAY_TRAVERSAL_CHOICE;
extern const Info<std::string> NETPLAY_HOST_CODE;
extern const Info<std::string> NETPLAY_INDEX_URL;

extern const Info<u16> NETPLAY_HOST_PORT;
extern const Info<std::string> NETPLAY_ADDRESS;
extern const Info<u16> NETPLAY_CONNECT_PORT;
extern const Info<u16> NETPLAY_LISTEN_PORT;

extern const Info<std::string> NETPLAY_NICKNAME;
extern const Info<bool> NETPLAY_USE_UPNP;

extern const Info<bool> NETPLAY_ENABLE_QOS;

extern const Info<bool> NETPLAY_USE_INDEX;
extern const Info<std::string> NETPLAY_INDEX_REGION;
extern const Info<std::string> NETPLAY_INDEX_NAME;
extern const Info<std::string> NETPLAY_INDEX_PASSWORD;

extern const Info<bool> NETPLAY_ENABLE_CHUNKED_UPLOAD_LIMIT;
extern const Info<u32> NETPLAY_CHUNKED_UPLOAD_LIMIT;

extern const Info<u32> NETPLAY_MINIMUM_BUFFER_SIZE;
extern const Info<u32> NETPLAY_PLAYER_BUFFER_SIZE;
extern const Info<u32> NETPLAY_CLIENT_BUFFER_SIZE;
extern const Info<u32> NETPLAY_ROLLBACK_FRAMES;
extern const Info<u32> NETPLAY_ROLLBACK_INPUT_DELAY;
extern const Info<u32> NETPLAY_ROLLBACK_FRAME_BOUNDARY;

extern const Info<bool> NETPLAY_ENABLE_INGAME_CHAT;
extern const Info<bool> NETPLAY_BRAWL_MUSIC_OFF;
extern const Info<bool> NETPLAY_SPECTATOR_MODE;
extern const Info<bool> NETPLAY_ROLLBACK_DEBUG_P2_CSTICK;
extern const Info<bool> NETPLAY_ROLLBACK_SIMULATE_REMOTE_P2;
extern const Info<bool> NETPLAY_ROLLBACK_STRESS_TEST;
extern const Info<bool> NETPLAY_ROLLBACK_NATIVE_STRESS;
extern const Info<u32> NETPLAY_ROLLBACK_STRESS_INTERVAL;
extern const Info<bool> NETPLAY_ROLLBACK_TRACKED_BITMAP_CLEAR;
extern const Info<bool> NETPLAY_ROLLBACK_FULL_SCAN_BENCHMARK;
extern const Info<bool> NETPLAY_ROLLBACK_FULL_SCAN_KEEP_TRACKING;
extern const Info<bool> NETPLAY_ROLLBACK_COMPARE_CONFIRMED_RAM;
extern const Info<bool> NETPLAY_ROLLBACK_REALTIME_DESYNC_CHECK;
extern const Info<bool> NETPLAY_ROLLBACK_COMPARE_CONFIRMED_VIDEO;
extern const Info<bool> NETPLAY_ROLLBACK_STOP_RAM_COMPARE_ON_MISMATCH;
extern const Info<bool> NETPLAY_ROLLBACK_DEEP_LOGGING;
extern const Info<bool> NETPLAY_ROLLBACK_COARSE_FIFO_TIMING;
extern const Info<bool> NETPLAY_ROLLBACK_LATE_VI_GUARD;

extern const Info<bool> NETPLAY_SAVEDATA_LOAD;
extern const Info<bool> NETPLAY_SAVEDATA_WRITE;
extern const Info<bool> NETPLAY_SAVEDATA_SYNC_ALL_WII;
extern const Info<bool> NETPLAY_SYNC_CODES;
extern const Info<bool> NETPLAY_RECORD_INPUTS;
extern const Info<bool> NETPLAY_STRICT_SETTINGS_SYNC;
extern const Info<std::string> NETPLAY_NETWORK_MODE;
extern const Info<bool> NETPLAY_GOLF_MODE_OVERLAY;
extern const Info<bool> NETPLAY_HIDE_REMOTE_GBAS;

}  // namespace Config
