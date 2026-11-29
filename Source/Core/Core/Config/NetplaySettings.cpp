// Copyright 2017 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "Core/Config/NetplaySettings.h"

namespace Config
{
static constexpr u16 DEFAULT_LISTEN_PORT = 2626;

// Configuration Information

// Main.NetPlay

const Info<std::string> NETPLAY_TRAVERSAL_SERVER{{System::Main, "NetPlay", "TraversalServer"},
                                                 "stun.dolphin-emu.org"};
const Info<u16> NETPLAY_TRAVERSAL_PORT{{System::Main, "NetPlay", "TraversalPort"}, 6262};
const Info<u16> NETPLAY_TRAVERSAL_PORT_ALT{{System::Main, "NetPlay", "TraversalPortAlt"}, 6226};
const Info<std::string> NETPLAY_TRAVERSAL_CHOICE{{System::Main, "NetPlay", "TraversalChoice"},
                                                 "traversal"};
const Info<std::string> NETPLAY_INDEX_URL{{System::Main, "NetPlay", "IndexServer"},
                                          "https://lobby.dolphin-emu.org"};

const Info<bool> NETPLAY_USE_INDEX{{System::Main, "NetPlay", "UseIndex"}, false};
const Info<std::string> NETPLAY_INDEX_NAME{{System::Main, "NetPlay", "IndexName"}, ""};
const Info<std::string> NETPLAY_INDEX_REGION{{System::Main, "NetPlay", "IndexRegion"}, ""};
const Info<std::string> NETPLAY_INDEX_PASSWORD{{System::Main, "NetPlay", "IndexPassword"}, ""};

const Info<std::string> NETPLAY_HOST_CODE{{System::Main, "NetPlay", "HostCode"}, "00000000"};

const Info<u16> NETPLAY_HOST_PORT{{System::Main, "NetPlay", "HostPort"}, DEFAULT_LISTEN_PORT};
const Info<std::string> NETPLAY_ADDRESS{{System::Main, "NetPlay", "Address"}, "127.0.0.1"};
const Info<u16> NETPLAY_CONNECT_PORT{{System::Main, "NetPlay", "ConnectPort"}, DEFAULT_LISTEN_PORT};
const Info<u16> NETPLAY_LISTEN_PORT{{System::Main, "NetPlay", "ListenPort"}, DEFAULT_LISTEN_PORT};

const Info<std::string> NETPLAY_NICKNAME{{System::Main, "NetPlay", "Nickname"}, "ComboModer"};
const Info<bool> NETPLAY_USE_UPNP{{System::Main, "NetPlay", "UseUPNP"}, true};

const Info<bool> NETPLAY_ENABLE_QOS{{System::Main, "NetPlay", "EnableQoS"}, true};

const Info<bool> NETPLAY_ENABLE_CHUNKED_UPLOAD_LIMIT{
    {System::Main, "NetPlay", "EnableChunkedUploadLimit"}, false};
const Info<u32> NETPLAY_CHUNKED_UPLOAD_LIMIT{{System::Main, "NetPlay", "ChunkedUploadLimit"}, 3000};

const Info<u32> NETPLAY_MINIMUM_BUFFER_SIZE{{System::Main, "NetPlay", "MinimumBufferSize"}, 3};
const Info<u32> NETPLAY_PLAYER_BUFFER_SIZE{{System::Main, "NetPlay", "PlayerBufferSize"}, 3};
const Info<u32> NETPLAY_CLIENT_BUFFER_SIZE{{System::Main, "NetPlay", "BufferSizeClient"}, 1};
const Info<u32> NETPLAY_ROLLBACK_FRAMES{{System::Main, "NetPlay", "RollbackFrames"}, 5};
const Info<u32> NETPLAY_ROLLBACK_INPUT_DELAY{{System::Main, "NetPlay", "RollbackInputDelay"}, 1};
const Info<u32> NETPLAY_ROLLBACK_FRAME_BOUNDARY{
    {System::Main, "NetPlay", "RollbackFrameBoundary"}, 5};

const Info<bool> NETPLAY_ENABLE_INGAME_CHAT{{System::Main, "NetPlay", "EnableInGameChat"}, true};
const Info<bool> NETPLAY_BRAWL_MUSIC_OFF{{System::Main, "NetPlay", "BrawlMusicOff"}, false};
const Info<bool> NETPLAY_SPECTATOR_MODE{{System::Main, "NetPlay", "IsSpectator"}, false};
const Info<bool> NETPLAY_ROLLBACK_DEBUG_P2_CSTICK{
    {System::Main, "NetPlay", "RollbackDebugP2CStick"}, false};
const Info<bool> NETPLAY_ROLLBACK_SIMULATE_REMOTE_P2{
    {System::Main, "NetPlay", "RollbackSimulateRemoteP2"}, false};
const Info<bool> NETPLAY_ROLLBACK_STRESS_TEST{
    {System::Main, "NetPlay", "RollbackStressTest7F3F"}, false};
const Info<bool> NETPLAY_ROLLBACK_NATIVE_STRESS{
    {System::Main, "NetPlay", "RollbackNativeStress"}, false};
const Info<u32> NETPLAY_ROLLBACK_STRESS_INTERVAL{
    {System::Main, "NetPlay", "RollbackStressInterval"}, 1};
const Info<bool> NETPLAY_ROLLBACK_TRACKED_BITMAP_CLEAR{
    {System::Main, "NetPlay", "RollbackTrackedBitmapClear"}, true};
const Info<bool> NETPLAY_ROLLBACK_FULL_SCAN_BENCHMARK{
    {System::Main, "NetPlay", "RollbackFullScanBenchmark"}, false};
const Info<bool> NETPLAY_ROLLBACK_FULL_SCAN_KEEP_TRACKING{
    {System::Main, "NetPlay", "RollbackFullScanKeepTracking"}, false};
const Info<bool> NETPLAY_ROLLBACK_COMPARE_CONFIRMED_RAM{
    {System::Main, "NetPlay", "RollbackCompareConfirmedRAM"}, false};
const Info<bool> NETPLAY_ROLLBACK_REALTIME_DESYNC_CHECK{
    {System::Main, "NetPlay", "RollbackRealtimeDesyncCheck"}, false};
const Info<bool> NETPLAY_ROLLBACK_COMPARE_CONFIRMED_VIDEO{
    {System::Main, "NetPlay", "RollbackCompareConfirmedVideo"}, false};
const Info<bool> NETPLAY_ROLLBACK_STOP_RAM_COMPARE_ON_MISMATCH{
    {System::Main, "NetPlay", "RollbackStopRAMCompareOnMismatch"}, false};
const Info<bool> NETPLAY_ROLLBACK_DEEP_LOGGING{
    {System::Main, "NetPlay", "RollbackDeepLogging"}, false};
const Info<bool> NETPLAY_ROLLBACK_COARSE_FIFO_TIMING{
    {System::Main, "NetPlay", "RollbackCoarseFifoTiming"}, false};
const Info<bool> NETPLAY_ROLLBACK_LATE_VI_GUARD{
    {System::Main, "NetPlay", "RollbackLateVIGuard"}, true};

const Info<bool> NETPLAY_SAVEDATA_LOAD{{System::Main, "NetPlay", "SyncSaves"}, true};
const Info<bool> NETPLAY_SAVEDATA_WRITE{{System::Main, "NetPlay", "WriteSaveData"}, false};
const Info<bool> NETPLAY_SAVEDATA_SYNC_ALL_WII{{System::Main, "NetPlay", "SyncAllWiiSaves"}, false};
const Info<bool> NETPLAY_SYNC_CODES{{System::Main, "NetPlay", "SyncCodes"}, false};
const Info<bool> NETPLAY_RECORD_INPUTS{{System::Main, "NetPlay", "RecordInputs"}, false};
const Info<bool> NETPLAY_STRICT_SETTINGS_SYNC{{System::Main, "NetPlay", "StrictSettingsSync"},
                                              false};
const Info<std::string> NETPLAY_NETWORK_MODE{{System::Main, "NetPlay", "NetworkMode"},
                                             "fixeddelay"};
const Info<bool> NETPLAY_GOLF_MODE_OVERLAY{{System::Main, "NetPlay", "GolfModeOverlay"}, true};
const Info<bool> NETPLAY_HIDE_REMOTE_GBAS{{System::Main, "NetPlay", "HideRemoteGBAs"}, false};

}  // namespace Config
