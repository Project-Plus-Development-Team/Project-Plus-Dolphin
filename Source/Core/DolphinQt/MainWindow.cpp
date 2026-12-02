// Copyright 2015 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "DolphinQt/MainWindow.h"

#include <QApplication>
#include <QByteArray>
#include <QCloseEvent>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QStackedWidget>
#include <QStyleHints>
#include <QTimer>
#include <QVBoxLayout>
#include <QWindow>
#include <QByteArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QVersionNumber>

#include <fmt/format.h>
#include <picojson.h>

#include <future>
#include <optional>
#include <utility>
#include <variant>

#if defined(__unix__) || defined(__unix) || defined(__APPLE__)
#include <signal.h>

#include "QtUtils/SignalDaemon.h"
#endif

#ifndef _WIN32
#include <qpa/qplatformnativeinterface.h>
#endif

#include "Common/CommonPaths.h"
#include "Common/Config/Config.h"
#include "Common/FileUtil.h"
#include "Common/HttpRequest.h"
#include "Common/IniFile.h"
#include "Common/JsonUtil.h"
#include "Common/Logging/Log.h"
#include "Common/ScopeGuard.h"
#include "Common/StringUtil.h"
#include "Common/Version.h"
#include "Common/WindowSystemInfo.h"
#include "Common/scmrev.h"

#include "Core/AchievementManager.h"
#include "Core/Boot/Boot.h"
#include "Core/BootManager.h"
#include "Core/CommonTitles.h"
#include "Core/Config/AchievementSettings.h"
#include "Core/Config/GraphicsSettings.h"
#include "Core/Config/MainSettings.h"
#include "Core/Config/NetplaySettings.h"
#include "Core/Config/SessionSettings.h"
#include "Core/Config/UISettings.h"
#include "Core/Config/WiimoteSettings.h"
#include "Core/Core.h"
#include "Core/FreeLookManager.h"
#include "Core/GeckoCode.h"
#include "Core/GeckoCodeConfig.h"
#include "Core/HW/DVD/DVDInterface.h"
#include "Core/HW/GBAPad.h"
#include "Core/HW/GCKeyboard.h"
#include "Core/HW/GCPad.h"
#include "Core/HW/ProcessorInterface.h"
#include "Core/HW/SI/SI.h"
#include "Core/HW/SI/SI_Device.h"
#include "Core/HW/WiiSave.h"
#include "Core/HW/Wiimote.h"
#include "Core/HotkeyManager.h"
#include "Core/IOS/FS/FileSystem.h"
#include "Core/IOS/USB/Bluetooth/BTEmu.h"
#include "Core/ManagedLaunch/ManagedLaunchSchema.h"
#include "Core/Movie.h"
#include "Core/NetPlayClient.h"
#include "Core/NetPlayProto.h"
#include "Core/NetPlayServer.h"
#include "Core/Rollback/GekkoRollback.h"
#include "Core/Rollback/ReplayControls.h"
#include "Core/Rollback/SessionSettings.h"
#include "Core/State.h"
#include "Core/System.h"
#include "Core/WiiUtils.h"

#include "DiscIO/DirectoryBlob.h"
#include "DiscIO/NANDImporter.h"
#include "DiscIO/RiivolutionPatcher.h"

#include "DolphinQt/AboutDialog.h"
#include "DolphinQt/Achievements/AchievementsWindow.h"
#include "DolphinQt/CheatsManager.h"
#include "DolphinQt/Config/FreeLookWindow.h"
#include "DolphinQt/Config/LogConfigWidget.h"
#include "DolphinQt/Config/LogWidget.h"
#include "DolphinQt/Config/Mapping/MappingWindow.h"
#include "DolphinQt/Config/SettingsWindow.h"
#include "DolphinQt/Debugger/AssemblerWidget.h"
#include "DolphinQt/Debugger/BreakpointWidget.h"
#include "DolphinQt/Debugger/CodeViewWidget.h"
#include "DolphinQt/Debugger/CodeWidget.h"
#include "DolphinQt/Debugger/JITWidget.h"
#include "DolphinQt/Debugger/MemoryWidget.h"
#include "DolphinQt/Debugger/NetworkWidget.h"
#include "DolphinQt/Debugger/RegisterWidget.h"
#include "DolphinQt/Debugger/ThreadWidget.h"
#include "DolphinQt/Debugger/WatchWidget.h"
#include "DolphinQt/DiscordHandler.h"
#include "DolphinQt/EmulatedUSB/LogitechMicWindow.h"
#include "DolphinQt/EmulatedUSB/WiiSpeakWindow.h"
#include "DolphinQt/FIFO/FIFOPlayerWindow.h"
#include "DolphinQt/GCMemcardManager.h"
#include "DolphinQt/GameCount.h"
#include "DolphinQt/GameList/GameList.h"
#include "DolphinQt/Host.h"
#include "DolphinQt/HotkeyScheduler.h"
#include "DolphinQt/InfinityBase/InfinityBaseWindow.h"
#include "DolphinQt/MenuBar.h"
#include "DolphinQt/NKitWarningDialog.h"
#include "DolphinQt/NetPlay/NetPlayBrowser.h"
#include "DolphinQt/NetPlay/NetPlayDialog.h"
#include "DolphinQt/NetPlay/NetPlaySetupDialog.h"
#include "DolphinQt/QtUtils/DolphinFileDialog.h"
#include "DolphinQt/QtUtils/FileOpenEventFilter.h"
#include "DolphinQt/QtUtils/ModalMessageBox.h"
#include "DolphinQt/QtUtils/ParallelProgressDialog.h"
#include "DolphinQt/QtUtils/QueueOnObject.h"
#include "DolphinQt/QtUtils/RunOnObject.h"
#include "DolphinQt/QtUtils/WindowActivationEventFilter.h"
#include "DolphinQt/RenderWidget.h"
#include "DolphinQt/ReplayControlBar.h"
#include "DolphinQt/ResourcePackManager.h"
#include "DolphinQt/Resources.h"
#include "DolphinQt/RiivolutionBootWidget.h"
#include "DolphinQt/SearchBar.h"
#include "DolphinQt/Settings.h"
#include "DolphinQt/SkylanderPortal/SkylanderPortalWindow.h"
#include "DolphinQt/ProjectPlus/InstallUpdateDialog.h"
#include "DolphinQt/ProjectPlus/UpdateDialog.h"
#include "DolphinQt/TAS/GBATASInputWindow.h"
#include "DolphinQt/TAS/GCTASInputWindow.h"
#include "DolphinQt/TAS/WiiTASInputWindow.h"
#include "DolphinQt/ToolBar.h"
#include "DolphinQt/Updater.h"
#include "DolphinQt/WiiUpdate.h"

#include "UICommon/DiscordPresence.h"
#include "UICommon/GameFile.h"
#include "UICommon/ResourcePack/Manager.h"
#include "UICommon/ResourcePack/ResourcePack.h"

#include "UICommon/UICommon.h"

#include "VideoCommon/NetPlayChatUI.h"

#ifdef HAVE_XRANDR
#include "UICommon/X11Utils.h"
// This #define within X11/X.h conflicts with our WiimoteSource enum.
#undef None
#endif

#if defined(__unix__) || defined(__unix) || defined(__APPLE__)
void MainWindow::OnSignal()
{
  close();
}

static void InstallSignalHandler()
{
  struct sigaction sa;
  sa.sa_handler = &SignalDaemon::HandleInterrupt;
  sigemptyset(&sa.sa_mask);
  sa.sa_flags = SA_RESTART | SA_RESETHAND;
  sigaction(SIGINT, &sa, nullptr);
  sigaction(SIGTERM, &sa, nullptr);
}
#endif

static void SetManagedDefaultIso(const std::string& path)
{
  Config::SetBase(Config::MAIN_DEFAULT_ISO, path);
  Config::SetCurrent(Config::MAIN_DEFAULT_ISO, path);
  Config::Save();
}

static bool LoadManagedGeckoCodes(const std::string& path)
{
  if (path.empty())
    return true;

  Common::IniFile local_ini;
  if (!local_ini.Load(path))
  {
    ERROR_LOG_FMT(NETPLAY, "Could not load managed Gecko code file: {}", path);
    return false;
  }

  Common::IniFile global_ini;
  std::vector<Gecko::GeckoCode> codes = Gecko::LoadCodes(global_ini, local_ini);
  for (Gecko::GeckoCode& code : codes)
    code.enabled = true;

  Config::SetCurrent(Config::MAIN_ENABLE_CHEATS, true);
  const std::vector<Gecko::GeckoCode> active_codes = Gecko::SetAndReturnActiveCodes(codes);
  Gecko::UpdateSyncedCodes(active_codes);
  Config::SetCurrent(Config::SESSION_CODE_SYNC_OVERRIDE, true);
  NOTICE_LOG_FMT(NETPLAY, "Managed launch: loaded {} Gecko code(s) from '{}'", active_codes.size(),
                 path);
  return true;
}

static WindowSystemType GetWindowSystemType()
{
  // Determine WSI type based on Qt platform.
  QString platform_name = QGuiApplication::platformName();
  if (platform_name == QStringLiteral("windows"))
    return WindowSystemType::Windows;
  else if (platform_name == QStringLiteral("cocoa"))
    return WindowSystemType::MacOS;
  else if (platform_name == QStringLiteral("xcb"))
    return WindowSystemType::X11;
  else if (platform_name == QStringLiteral("wayland"))
    return WindowSystemType::Wayland;
  else if (platform_name == QStringLiteral("haiku"))
    return WindowSystemType::Haiku;

  ModalMessageBox::critical(
      nullptr, QStringLiteral("Error"),
      QString::asprintf("Unknown Qt platform: %s", platform_name.toStdString().c_str()));
  return WindowSystemType::Headless;
}

static WindowSystemInfo GetWindowSystemInfo(QWindow* window)
{
  WindowSystemInfo wsi;
  wsi.type = GetWindowSystemType();

  // Our Win32 Qt external doesn't have the private API.
#if defined(WIN32) || defined(__APPLE__) || defined(__HAIKU__)
  wsi.render_window = window ? reinterpret_cast<void*>(window->winId()) : nullptr;
  wsi.render_surface = wsi.render_window;
#else
  QPlatformNativeInterface* pni = QGuiApplication::platformNativeInterface();
  wsi.display_connection = pni->nativeResourceForWindow("display", window);
  if (wsi.type == WindowSystemType::Wayland)
    wsi.render_window = window ? pni->nativeResourceForWindow("surface", window) : nullptr;
  else
    wsi.render_window = window ? reinterpret_cast<void*>(window->winId()) : nullptr;
  wsi.render_surface = wsi.render_window;
#endif
  wsi.render_surface_scale = window ? static_cast<float>(window->devicePixelRatio()) : 1.0f;

  return wsi;
}

static std::vector<std::string> StringListToStdVector(const QStringList& list)
{
  std::vector<std::string> result;
  result.reserve(list.size());

  for (const QString& s : list)
    result.push_back(s.toStdString());

  return result;
}

MainWindow::MainWindow(Core::System& system, std::unique_ptr<BootParameters> boot_parameters,
                       const std::string& movie_path, const std::string& brawlback_ticket_path)
    : QMainWindow(nullptr), m_system(system)
{
  setWindowTitle(QString::fromStdString(Common::GetScmRevStr()));
  setWindowIcon(Resources::GetAppIcon());
  setUnifiedTitleAndToolBarOnMac(true);
  setAcceptDrops(true);
  setAttribute(Qt::WA_NativeWindow);

  CreateComponents();

  ConnectGameList();
  ConnectHost();
  ConnectToolBar();
  ConnectRenderWidget();
  ConnectStack();
  ConnectMenuBar();

  QSettings& settings = Settings::GetQSettings();
  restoreState(settings.value(QStringLiteral("mainwindow/state")).toByteArray());
  restoreGeometry(settings.value(QStringLiteral("mainwindow/geometry")).toByteArray());
  if (!Settings::Instance().IsBatchModeEnabled())
  {
    show();
  }

  InitControllers();
  ConnectHotkeys();

#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
  connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this,
          [this](Qt::ColorScheme colorScheme) {
            Settings::Instance().ApplyStyle();
            if (m_skylander_window)
              m_skylander_window->RefreshList();
          });
#endif

#ifdef USE_RETRO_ACHIEVEMENTS
  connect(m_game_list, &GameList::OpenAchievementSettings, this,
          &MainWindow::ShowAchievementSettings);
#endif  // USE_RETRO_ACHIEVEMENTS

  InitCoreCallbacks();

  NetPlayInit();

#ifdef SHOW_UPDATER
  CheckForUpdatesAuto();
  CheckForModUpdate();
#endif  // SHOW_UPDATER
  if (!brawlback_ticket_path.empty())
  {
    NOTICE_LOG_FMT(NETPLAY, "Managed launch requested: ticket='{}'", brawlback_ticket_path);
    m_managed_session.emplace();
    m_managed_session->ticket_path = brawlback_ticket_path;
    QTimer::singleShot(0, this, &MainWindow::StartManagedNetPlay);
  }

#ifdef USE_RETRO_ACHIEVEMENTS
  AchievementManager::GetInstance().Init(reinterpret_cast<void*>(winId()));
  if (AchievementManager::GetInstance().IsHardcoreModeActive())
    Settings::Instance().SetDebugModeEnabled(false);
  // This needs to trigger on both RA_HARDCORE_ENABLED and RA_ENABLED
  m_config_changed_callback_id = Config::AddConfigChangedCallback(
      [this] { QueueOnObject(this, [this] { this->OnHardcoreChanged(); }); });
  // If hardcore is enabled when the emulator starts, make sure it turns off what it needs to
  if (Config::Get(Config::RA_HARDCORE_ENABLED))
    OnHardcoreChanged();
#endif  // USE_RETRO_ACHIEVEMENTS

#if defined(__unix__) || defined(__unix) || defined(__APPLE__)
  auto* daemon = new SignalDaemon(this);

  connect(daemon, &SignalDaemon::InterruptReceived, this, &MainWindow::OnSignal);

  InstallSignalHandler();
#endif

  if (boot_parameters)
  {
    m_pending_boot = std::move(boot_parameters);

    if (!movie_path.empty())
    {
      std::optional<std::string> savestate_path;
      if (m_system.GetMovie().PlayInput(movie_path, &savestate_path))
      {
        m_pending_boot->boot_session_data.SetSavestateData(std::move(savestate_path),
                                                           DeleteSavestateAfterBoot::No);
        emit RecordingStatusChanged(true);
      }
    }
  }

  m_state_slot =
      std::clamp(Settings::Instance().GetStateSlot(), 1, static_cast<int>(State::NUM_STATES));

  m_render_widget_geometry = settings.value(QStringLiteral("renderwidget/geometry")).toByteArray();

  // Restoring of window states can sometimes go wrong, resulting in widgets being visible when they
  // shouldn't be so we have to reapply all our rules afterwards.
  Settings::Instance().RefreshWidgetVisibility();

  if (!ResourcePack::Init())
  {
    ModalMessageBox::critical(this, tr("Error"),
                              tr("Error occurred while loading some texture packs"));
  }

  for (auto& pack : ResourcePack::GetPacks())
  {
    if (!pack.IsValid())
    {
      ModalMessageBox::critical(this, tr("Error"),
                                tr("Invalid Pack %1 provided: %2")
                                    .arg(QString::fromStdString(pack.GetPath()))
                                    .arg(QString::fromStdString(pack.GetError())));
      return;
    }
  }

  Host::GetInstance()->SetMainWindowHandle(reinterpret_cast<void*>(winId()));

  if (m_pending_boot != nullptr)
  {
    StartGame(std::move(m_pending_boot));
    m_pending_boot.reset();
  }
}

MainWindow::~MainWindow()
{
  // Shut down NetPlay first to avoid race condition segfault
  Settings::Instance().ResetNetPlayClient();
  Settings::Instance().ResetNetPlayServer();

#ifdef USE_RETRO_ACHIEVEMENTS
  Config::RemoveConfigChangedCallback(m_config_changed_callback_id);
  AchievementManager::GetInstance().Shutdown();
#endif  // USE_RETRO_ACHIEVEMENTS

  delete m_replay_control_bar;
  delete m_render_widget;
  delete m_netplay_dialog;

  for (int i = 0; i < 4; i++)
  {
    delete m_gc_tas_input_windows[i];
    delete m_gba_tas_input_windows[i];
    delete m_wii_tas_input_windows[i];
  }

  ShutdownControllers();

  QSettings& settings = Settings::GetQSettings();

  if (!Settings::Instance().IsBatchModeEnabled())
  {
    settings.setValue(QStringLiteral("mainwindow/state"), saveState());
    settings.setValue(QStringLiteral("mainwindow/geometry"), saveGeometry());
  }

  settings.setValue(QStringLiteral("renderwidget/geometry"), m_render_widget_geometry);

  Config::SetCurrent(Config::MAIN_REPLAY_PLAYBACK_FILE, "");
  Config::SetCurrent(Config::MAIN_REPLAY_PLAYBACK_PROJECT_PLUS, false);
  Config::Save();
}

WindowSystemInfo MainWindow::GetWindowSystemInfo() const
{
  return ::GetWindowSystemInfo(m_render_widget->windowHandle());
}

void MainWindow::InitControllers()
{
  if (g_controller_interface.IsInit())
    return;

  UICommon::InitControllers(::GetWindowSystemInfo(windowHandle()));

  m_hotkey_scheduler = new HotkeyScheduler();
  m_hotkey_scheduler->Start();

  // Defaults won't work reliably without loading and saving the config first

  Wiimote::LoadConfig();
  Wiimote::GetConfig()->SaveConfig();

  Pad::LoadConfig();
  Pad::GetConfig()->SaveConfig();

  Pad::LoadGBAConfig();
  Pad::GetGBAConfig()->SaveConfig();

  Keyboard::LoadConfig();
  Keyboard::GetConfig()->SaveConfig();

  FreeLook::LoadInputConfig();
  FreeLook::GetInputConfig()->SaveConfig();
}

void MainWindow::ShutdownControllers()
{
  m_hotkey_scheduler->Stop();

  Settings::Instance().UnregisterDevicesChangedCallback();

  UICommon::ShutdownControllers();

  m_hotkey_scheduler->deleteLater();
}

void MainWindow::InitCoreCallbacks()
{
  connect(&Settings::Instance(), &Settings::EmulationStateChanged, this, [this](Core::State state) {
    if (state == Core::State::Uninitialized)
      OnStopComplete();

    if (state == Core::State::Running && m_managed_session && !m_managed_session->started_reported)
    {
      m_managed_session->started_reported = true;
      ReportManagedStatus("started");
    }

    if (state == Core::State::Running && m_managed_session &&
        m_managed_session->enable_netplay_replays &&
        !m_managed_session->netplay_replay_recording_started)
    {
      QTimer::singleShot(0, this, &MainWindow::TryStartManagedNetplayReplay);
    }
  });
  installEventFilter(this);
  m_render_widget->installEventFilter(this);

  // Handle file open events
  auto* filter = new FileOpenEventFilter(QGuiApplication::instance());
  connect(filter, &FileOpenEventFilter::fileOpened, this, [this](const QString& file_name) {
    StartGame(BootParameters::GenerateFromFile(file_name.toStdString()));
  });
}

static void InstallHotkeyFilter(QWidget* dialog)
{
  auto* filter = new WindowActivationEventFilter(dialog);
  dialog->installEventFilter(filter);

  filter->connect(filter, &WindowActivationEventFilter::windowDeactivated,
                  [] { HotkeyManagerEmu::Enable(true); });
  filter->connect(filter, &WindowActivationEventFilter::windowActivated,
                  [] { HotkeyManagerEmu::Enable(false); });
}

void MainWindow::CreateComponents()
{
  m_menu_bar = new MenuBar(this);
  m_tool_bar = new ToolBar(this);
  m_search_bar = new SearchBar(this);
  m_game_count = new GameCount(this);
  m_game_list = new GameList(this);
  m_render_widget = new RenderWidget;
  m_replay_control_bar = new ReplayControlBar(m_system);
  connect(m_replay_control_bar, &ReplayControlBar::TogglePauseRequested, this,
          &MainWindow::TogglePause);
  m_stack = new QStackedWidget(this);

  for (int i = 0; i < 4; i++)
  {
    m_gc_tas_input_windows[i] = new GCTASInputWindow(nullptr, i);
    m_gba_tas_input_windows[i] = new GBATASInputWindow(nullptr, i);
    m_wii_tas_input_windows[i] = new WiiTASInputWindow(nullptr, i);
  }

  m_jit_widget = new JITWidget(m_system, this);
  m_log_widget = new LogWidget(this);
  m_log_config_widget = new LogConfigWidget(this);
  m_memory_widget = new MemoryWidget(m_system, this);
  m_network_widget = new NetworkWidget(this);
  m_register_widget = new RegisterWidget(this);
  m_thread_widget = new ThreadWidget(this);
  m_watch_widget = new WatchWidget(this);
  m_breakpoint_widget = new BreakpointWidget(this);
  m_code_widget = new CodeWidget(this);
  m_assembler_widget = new AssemblerWidget(this);

  const auto request_watch = [this](const QString& name, u32 addr) {
    m_watch_widget->AddWatch(name, addr);
  };
  const auto request_breakpoint = [this](u32 addr) { m_breakpoint_widget->AddBP(addr); };
  const auto request_memory_breakpoint = [this](u32 addr) {
    m_breakpoint_widget->AddAddressMBP(addr);
  };
  const auto request_view_in_memory = [this](u32 addr) { m_memory_widget->SetAddress(addr); };
  const auto request_view_in_code = [this](u32 addr) {
    m_code_widget->SetAddress(addr, CodeViewWidget::SetAddressUpdate::WithDetailedUpdate);
  };

  connect(m_jit_widget, &JITWidget::SetCodeAddress, m_code_widget, &CodeWidget::OnSetCodeAddress);
  connect(m_watch_widget, &WatchWidget::RequestMemoryBreakpoint, request_memory_breakpoint);
  connect(m_watch_widget, &WatchWidget::ShowMemory, m_memory_widget, &MemoryWidget::SetAddress);
  connect(m_register_widget, &RegisterWidget::RequestMemoryBreakpoint, request_memory_breakpoint);
  connect(m_register_widget, &RegisterWidget::RequestWatch, request_watch);
  connect(m_register_widget, &RegisterWidget::RequestViewInMemory, request_view_in_memory);
  connect(m_register_widget, &RegisterWidget::RequestViewInCode, request_view_in_code);
  connect(m_thread_widget, &ThreadWidget::RequestBreakpoint, request_breakpoint);
  connect(m_thread_widget, &ThreadWidget::RequestMemoryBreakpoint, request_memory_breakpoint);
  connect(m_thread_widget, &ThreadWidget::RequestWatch, request_watch);
  connect(m_thread_widget, &ThreadWidget::RequestViewInMemory, request_view_in_memory);
  connect(m_thread_widget, &ThreadWidget::RequestViewInCode, request_view_in_code);

  connect(m_code_widget, &CodeWidget::RequestPPCComparison, m_jit_widget,
          &JITWidget::OnRequestPPCComparison);
  connect(m_code_widget, &CodeWidget::ShowMemory, m_memory_widget, &MemoryWidget::SetAddress);
  connect(m_memory_widget, &MemoryWidget::ShowCode, m_code_widget, [this](u32 address) {
    m_code_widget->SetAddress(address, CodeViewWidget::SetAddressUpdate::WithDetailedUpdate);
  });
  connect(m_memory_widget, &MemoryWidget::RequestWatch, request_watch);

  connect(m_breakpoint_widget, &BreakpointWidget::ShowCode, [this](u32 address) {
    if (Core::GetState(m_system) == Core::State::Paused)
      m_code_widget->SetAddress(address, CodeViewWidget::SetAddressUpdate::WithDetailedUpdate);
  });
  connect(m_breakpoint_widget, &BreakpointWidget::ShowMemory, m_memory_widget,
          &MemoryWidget::SetAddress);
}

void MainWindow::ConnectMenuBar()
{
  setMenuBar(m_menu_bar);
  // File
  connect(m_menu_bar, &MenuBar::Open, this, &MainWindow::Open);
  connect(m_menu_bar, &MenuBar::Exit, this, &MainWindow::close);
  connect(m_menu_bar, &MenuBar::EjectDisc, this, &MainWindow::EjectDisc);
  connect(m_menu_bar, &MenuBar::ChangeDisc, this, &MainWindow::ChangeDisc);
  connect(m_menu_bar, &MenuBar::OpenUserFolder, this, &MainWindow::OpenUserFolder);
  connect(m_menu_bar, &MenuBar::OpenConfigFolder, this, &MainWindow::OpenConfigFolder);
  connect(m_menu_bar, &MenuBar::OpenCacheFolder, this, &MainWindow::OpenCacheFolder);

  // Emulation
  connect(m_menu_bar, &MenuBar::Pause, this, &MainWindow::Pause);
  connect(m_menu_bar, &MenuBar::Play, this, [this] { Play(); });
  connect(m_menu_bar, &MenuBar::Stop, this, &MainWindow::RequestStop);
  connect(m_menu_bar, &MenuBar::Reset, this, &MainWindow::Reset);
  connect(m_menu_bar, &MenuBar::Fullscreen, this, &MainWindow::FullScreen);
  connect(m_menu_bar, &MenuBar::FrameAdvance, this, &MainWindow::FrameAdvance);
  connect(m_menu_bar, &MenuBar::Screenshot, this, &MainWindow::ScreenShot);
  connect(m_menu_bar, &MenuBar::StateLoad, this, &MainWindow::StateLoad);
  connect(m_menu_bar, &MenuBar::StateSave, this, &MainWindow::StateSave);
  connect(m_menu_bar, &MenuBar::StateLoadSlot, this, &MainWindow::StateLoadSlot);
  connect(m_menu_bar, &MenuBar::StateSaveSlot, this, &MainWindow::StateSaveSlot);
  connect(m_menu_bar, &MenuBar::StateLoadSlotAt, this, &MainWindow::StateLoadSlotAt);
  connect(m_menu_bar, &MenuBar::StateSaveSlotAt, this, &MainWindow::StateSaveSlotAt);
  connect(m_menu_bar, &MenuBar::StateLoadUndo, this, &MainWindow::StateLoadUndo);
  connect(m_menu_bar, &MenuBar::StateSaveUndo, this, &MainWindow::StateSaveUndo);
  connect(m_menu_bar, &MenuBar::StateSaveOldest, this, &MainWindow::StateSaveOldest);
  connect(m_menu_bar, &MenuBar::SetStateSlot, this, &MainWindow::SetStateSlot);

  // Options
  connect(m_menu_bar, &MenuBar::Configure, this, &MainWindow::ShowSettingsWindow);
  connect(m_menu_bar, &MenuBar::ConfigureGraphics, this, &MainWindow::ShowGraphicsWindow);
  connect(m_menu_bar, &MenuBar::ConfigureAudio, this, &MainWindow::ShowAudioWindow);
  connect(m_menu_bar, &MenuBar::ConfigureControllers, this, &MainWindow::ShowControllersWindow);
  connect(m_menu_bar, &MenuBar::ConfigureHotkeys, this, &MainWindow::ShowHotkeyDialog);
  connect(m_menu_bar, &MenuBar::ConfigureFreelook, this, &MainWindow::ShowFreeLookWindow);

  // Tools
  connect(m_menu_bar, &MenuBar::ShowMemcardManager, this, &MainWindow::ShowMemcardManager);
  connect(m_menu_bar, &MenuBar::ShowResourcePackManager, this,
          &MainWindow::ShowResourcePackManager);
  connect(m_menu_bar, &MenuBar::ShowCheatsManager, this, &MainWindow::ShowCheatsManager);
  connect(m_menu_bar, &MenuBar::BootGameCubeIPL, this, &MainWindow::OnBootGameCubeIPL);
  connect(m_menu_bar, &MenuBar::ImportNANDBackup, this, &MainWindow::OnImportNANDBackup);
  connect(m_menu_bar, &MenuBar::PerformOnlineUpdate, this, &MainWindow::PerformOnlineUpdate);
  connect(m_menu_bar, &MenuBar::BootWiiSystemMenu, this, &MainWindow::BootWiiSystemMenu);
  connect(m_menu_bar, &MenuBar::StartNetPlay, this, &MainWindow::ShowNetPlaySetupDialog);
  connect(m_menu_bar, &MenuBar::BrowseNetPlay, this, &MainWindow::ShowNetPlayBrowser);
  connect(m_menu_bar, &MenuBar::ShowFIFOPlayer, this, &MainWindow::ShowFIFOPlayer);
  connect(m_menu_bar, &MenuBar::ShowSkylanderPortal, this, &MainWindow::ShowSkylanderPortal);
  connect(m_menu_bar, &MenuBar::ShowInfinityBase, this, &MainWindow::ShowInfinityBase);
  connect(m_menu_bar, &MenuBar::ShowWiiSpeakWindow, this, &MainWindow::ShowWiiSpeakWindow);
  connect(m_menu_bar, &MenuBar::ShowLogitechMicWindow, this, &MainWindow::ShowLogitechMicWindow);
  connect(m_menu_bar, &MenuBar::ConnectWiiRemote, this, &MainWindow::OnConnectWiiRemote);

#ifdef USE_RETRO_ACHIEVEMENTS
  connect(m_menu_bar, &MenuBar::ShowAchievementsWindow, this, &MainWindow::ShowAchievementsWindow);
#endif  // USE_RETRO_ACHIEVEMENTS

  // Movie
  connect(m_menu_bar, &MenuBar::PlayRecording, this, &MainWindow::OnPlayRecording);
  connect(m_menu_bar, &MenuBar::StartRecording, this, &MainWindow::OnStartRecording);
  connect(m_menu_bar, &MenuBar::StopRecording, this, &MainWindow::OnStopRecording);
  connect(m_menu_bar, &MenuBar::ExportRecording, this, &MainWindow::OnExportRecording);
  connect(m_menu_bar, &MenuBar::ShowTASInput, this, &MainWindow::ShowTASInput);
  connect(m_menu_bar, &MenuBar::ConfigureOSD, this, &MainWindow::ShowOSDWindow);

  // View
  connect(m_menu_bar, &MenuBar::ShowList, m_game_list, &GameList::SetListView);
  connect(m_menu_bar, &MenuBar::ShowGrid, m_game_list, &GameList::SetGridView);
  connect(m_menu_bar, &MenuBar::PurgeGameListCache, m_game_list, &GameList::PurgeCache);
  connect(m_menu_bar, &MenuBar::ShowSearch, m_search_bar, &SearchBar::Show);

  connect(m_menu_bar, &MenuBar::ColumnVisibilityToggled, m_game_list,
          &GameList::OnColumnVisibilityToggled);

  connect(m_menu_bar, &MenuBar::GameListPlatformVisibilityToggled, m_game_list,
          &GameList::OnGameListVisibilityChanged);
  connect(m_menu_bar, &MenuBar::GameListRegionVisibilityToggled, m_game_list,
          &GameList::OnGameListVisibilityChanged);

  connect(m_menu_bar, &MenuBar::ShowAboutDialog, this, &MainWindow::ShowAboutDialog);
#ifdef SHOW_UPDATER
  connect(m_menu_bar, &MenuBar::ShowUpdateDialog, this, &MainWindow::ShowUpdateDialog);
#endif  // SHOW_UPDATER

  connect(m_game_list, &GameList::SelectionChanged, m_menu_bar, &MenuBar::SelectionChanged);
  connect(this, &MainWindow::ReadOnlyModeChanged, m_menu_bar, &MenuBar::ReadOnlyModeChanged);
  connect(this, &MainWindow::RecordingStatusChanged, m_menu_bar, &MenuBar::RecordingStatusChanged);
}

void MainWindow::ConnectHotkeys()
{
  connect(m_hotkey_scheduler, &HotkeyScheduler::Open, this, &MainWindow::Open);
  connect(m_hotkey_scheduler, &HotkeyScheduler::ChangeDisc, this, &MainWindow::ChangeDisc);
  connect(m_hotkey_scheduler, &HotkeyScheduler::EjectDisc, this, &MainWindow::EjectDisc);
  connect(m_hotkey_scheduler, &HotkeyScheduler::ExitHotkey, this, &MainWindow::close);
  connect(m_hotkey_scheduler, &HotkeyScheduler::UnlockCursor, this, &MainWindow::UnlockCursor);
  connect(m_hotkey_scheduler, &HotkeyScheduler::TogglePauseHotkey, this, &MainWindow::TogglePause);
  connect(m_hotkey_scheduler, &HotkeyScheduler::ActivateChat, this, &MainWindow::OnActivateChat);
  connect(m_hotkey_scheduler, &HotkeyScheduler::CollapseChat, this, &MainWindow::OnCollapseChat);
  connect(m_hotkey_scheduler, &HotkeyScheduler::ExpandChat, this, &MainWindow::OnExpandChat);
  connect(m_hotkey_scheduler, &HotkeyScheduler::RequestGolfControl, this,
          &MainWindow::OnRequestGolfControl);
  connect(m_hotkey_scheduler, &HotkeyScheduler::RefreshGameListHotkey, this,
          &MainWindow::RefreshGameList);
  connect(m_hotkey_scheduler, &HotkeyScheduler::StopHotkey, this, [this] {
    if (m_managed_session)
      ForceManagedProcessExit(true);
    else
      RequestStop();
  });
  connect(m_hotkey_scheduler, &HotkeyScheduler::ResetHotkey, this, &MainWindow::Reset);
  connect(m_hotkey_scheduler, &HotkeyScheduler::ScreenShotHotkey, this, &MainWindow::ScreenShot);
  connect(m_hotkey_scheduler, &HotkeyScheduler::FullScreenHotkey, this, &MainWindow::FullScreen);

  connect(m_hotkey_scheduler, &HotkeyScheduler::StateLoadSlot, this, &MainWindow::StateLoadSlotAt);
  connect(m_hotkey_scheduler, &HotkeyScheduler::StateSaveSlot, this, &MainWindow::StateSaveSlotAt);
  connect(m_hotkey_scheduler, &HotkeyScheduler::StateLoadLastSaved, this,
          &MainWindow::StateLoadLastSavedAt);
  connect(m_hotkey_scheduler, &HotkeyScheduler::StateLoadUndo, this, &MainWindow::StateLoadUndo);
  connect(m_hotkey_scheduler, &HotkeyScheduler::StateSaveUndo, this, &MainWindow::StateSaveUndo);
  connect(m_hotkey_scheduler, &HotkeyScheduler::StateSaveOldest, this,
          &MainWindow::StateSaveOldest);
  connect(m_hotkey_scheduler, &HotkeyScheduler::StateSaveFile, this, &MainWindow::StateSave);
  connect(m_hotkey_scheduler, &HotkeyScheduler::StateLoadFile, this, &MainWindow::StateLoad);

  connect(m_hotkey_scheduler, &HotkeyScheduler::StateLoadSlotHotkey, this,
          &MainWindow::StateLoadSlot);
  connect(m_hotkey_scheduler, &HotkeyScheduler::StateSaveSlotHotkey, this,
          &MainWindow::StateSaveSlot);
  connect(m_hotkey_scheduler, &HotkeyScheduler::SetStateSlotHotkey, this,
          &MainWindow::SetStateSlot);
  connect(m_hotkey_scheduler, &HotkeyScheduler::IncrementSelectedStateSlotHotkey, this,
          &MainWindow::IncrementSelectedStateSlot);
  connect(m_hotkey_scheduler, &HotkeyScheduler::DecrementSelectedStateSlotHotkey, this,
          &MainWindow::DecrementSelectedStateSlot);
  connect(m_hotkey_scheduler, &HotkeyScheduler::StartRecording, this,
          &MainWindow::OnStartRecording);
  connect(m_hotkey_scheduler, &HotkeyScheduler::PlayRecording, this, &MainWindow::OnPlayRecording);
  connect(m_hotkey_scheduler, &HotkeyScheduler::ExportRecording, this,
          &MainWindow::OnExportRecording);
  connect(m_hotkey_scheduler, &HotkeyScheduler::ConnectWiiRemote, this,
          &MainWindow::OnConnectWiiRemote);
  connect(m_hotkey_scheduler, &HotkeyScheduler::ToggleReadOnlyMode, [this] {
    auto& movie = m_system.GetMovie();
    bool read_only = !movie.IsReadOnly();
    movie.SetReadOnly(read_only);
    emit ReadOnlyModeChanged(read_only);
  });
#ifdef USE_RETRO_ACHIEVEMENTS
  connect(m_hotkey_scheduler, &HotkeyScheduler::OpenAchievements, this,
          &MainWindow::ShowAchievementsWindow, Qt::QueuedConnection);
#endif  // USE_RETRO_ACHIEVEMENTS

  connect(m_hotkey_scheduler, &HotkeyScheduler::Step, m_code_widget, &CodeWidget::Step);
  connect(m_hotkey_scheduler, &HotkeyScheduler::StepOver, m_code_widget, &CodeWidget::StepOver);
  connect(m_hotkey_scheduler, &HotkeyScheduler::StepOut, m_code_widget, &CodeWidget::StepOut);
  connect(m_hotkey_scheduler, &HotkeyScheduler::Skip, m_code_widget, &CodeWidget::Skip);

  connect(m_hotkey_scheduler, &HotkeyScheduler::ShowPC, m_code_widget, &CodeWidget::ShowPC);
  connect(m_hotkey_scheduler, &HotkeyScheduler::SetPC, m_code_widget, &CodeWidget::SetPC);

  connect(m_hotkey_scheduler, &HotkeyScheduler::ToggleBreakpoint, m_code_widget,
          &CodeWidget::ToggleBreakpoint);
  connect(m_hotkey_scheduler, &HotkeyScheduler::AddBreakpoint, m_code_widget,
          &CodeWidget::AddBreakpoint);

  connect(m_hotkey_scheduler, &HotkeyScheduler::SkylandersPortalHotkey, this,
          &MainWindow::ShowSkylanderPortal);
  connect(m_hotkey_scheduler, &HotkeyScheduler::InfinityBaseHotkey, this,
          &MainWindow::ShowInfinityBase);
}

void MainWindow::ConnectToolBar()
{
  addToolBar(m_tool_bar);

  connect(m_tool_bar, &ToolBar::OpenPressed, this, &MainWindow::Open);
  connect(m_tool_bar, &ToolBar::RefreshPressed, this, &MainWindow::RefreshGameList);

  connect(m_tool_bar, &ToolBar::PlayPressed, this, [this] { Play(); });
  connect(m_tool_bar, &ToolBar::PausePressed, this, &MainWindow::Pause);
  connect(m_tool_bar, &ToolBar::StopPressed, this, &MainWindow::RequestStop);
  connect(m_tool_bar, &ToolBar::FullScreenPressed, this, &MainWindow::FullScreen);
  connect(m_tool_bar, &ToolBar::ScreenShotPressed, this, &MainWindow::ScreenShot);
  connect(m_tool_bar, &ToolBar::NetPlaySetupDialogPressed, this,
          &MainWindow::ShowNetPlaySetupDialog);
  connect(m_tool_bar, &ToolBar::SettingsPressed, this, &MainWindow::ShowSettingsWindow);
  connect(m_tool_bar, &ToolBar::ControllersPressed, this, &MainWindow::ShowControllersWindow);
  connect(m_tool_bar, &ToolBar::GraphicsPressed, this, &MainWindow::ShowGraphicsWindow);
#ifdef SHOW_UPDATER
  connect(m_tool_bar, &ToolBar::InstallUpdateManuallyPressed, this, &MainWindow::ShowUpdateDialog);
#endif  // SHOW_UPDATER

  connect(m_tool_bar, &ToolBar::StepPressed, m_code_widget, &CodeWidget::Step);
  connect(m_tool_bar, &ToolBar::StepOverPressed, m_code_widget, &CodeWidget::StepOver);
  connect(m_tool_bar, &ToolBar::StepOutPressed, m_code_widget, &CodeWidget::StepOut);
  connect(m_tool_bar, &ToolBar::SkipPressed, m_code_widget, &CodeWidget::Skip);
  connect(m_tool_bar, &ToolBar::ShowPCPressed, m_code_widget, &CodeWidget::ShowPC);
  connect(m_tool_bar, &ToolBar::SetPCPressed, m_code_widget, &CodeWidget::SetPC);
}

void MainWindow::ConnectGameList()
{
  connect(m_game_list, &GameList::GameSelected, this, [this] { Play(); });
  connect(m_game_list, &GameList::NetPlayHost, this, &MainWindow::NetPlayHost);
  connect(m_game_list, &GameList::OnStartWithRiivolution, this,
          &MainWindow::ShowRiivolutionBootWidget);

  connect(m_game_list, &GameList::OpenGeneralSettings, this, &MainWindow::ShowGeneralWindow);
  connect(m_game_list, &GameList::OpenGraphicsSettings, this, &MainWindow::ShowGraphicsWindow);
}

void MainWindow::ConnectRenderWidget()
{
  m_rendering_to_main = false;
  m_render_widget->hide();
  connect(m_render_widget, &RenderWidget::Closed, this, &MainWindow::ForceStop);
  connect(m_render_widget, &RenderWidget::FocusChanged, this, [this](bool focus) {
    if (m_render_widget->isFullScreen())
      SetFullScreenResolution(focus);
  });
  ConnectFullscreenBootSignals();
}

void MainWindow::ConnectFullscreenBootSignals()
{
  connect(m_render_widget, &RenderWidget::StateChanged, this,
          &MainWindow::OnFullscreenBootStateChanged);
  connect(m_render_widget, &RenderWidget::SizeChanged, this,
          &MainWindow::OnFullscreenBootSizeChanged);
}

void MainWindow::OnFullscreenBootStateChanged(bool fullscreen)
{
  if (!m_pending_fullscreen_boot)
    return;

  INFO_LOG_FMT(VIDEO, "Fullscreen boot: Qt state changed (fullscreen={}, widget={}x{}, dpr={:.3f})",
               fullscreen, m_render_widget->width(), m_render_widget->height(),
               m_render_widget->devicePixelRatioF());
  m_fullscreen_boot_state_observed = fullscreen;
  TryCompleteFullscreenBoot();
}

void MainWindow::OnFullscreenBootSizeChanged(int width, int height)
{
  if (!m_pending_fullscreen_boot)
    return;

  INFO_LOG_FMT(VIDEO, "Fullscreen boot: Qt surface size changed to {}x{}", width, height);
  if (width <= 0 || height <= 0)
  {
    INFO_LOG_FMT(VIDEO,
                 "Fullscreen boot: ignoring transient zero-sized surface; last valid size={}x{}",
                 m_fullscreen_boot_width, m_fullscreen_boot_height);
    return;
  }

  m_fullscreen_boot_width = width;
  m_fullscreen_boot_height = height;
  m_fullscreen_boot_size_observed = true;
  TryCompleteFullscreenBoot();
}

void MainWindow::ReconcileFullscreenBootState(bool allow_windowed_fallback)
{
  if (!m_pending_fullscreen_boot)
    return;

  // Some Linux window managers apply showFullScreen() without delivering a WindowStateChange or
  // Resize event to the render widget. Inspect the resulting widget state after returning to the
  // event loop so managed --batch launches cannot wait forever for notifications that never come.
  const bool fullscreen = m_render_widget->isFullScreen();
  const qreal dpr = m_render_widget->devicePixelRatioF();
  const int width = qRound(m_render_widget->width() * dpr);
  const int height = qRound(m_render_widget->height() * dpr);

  if (fullscreen)
    m_fullscreen_boot_state_observed = true;
  // On the immediate reconciliation, retain the original requirement that Qt report a resize.
  // Only infer the final size after the window manager has had a full second to settle.
  if (allow_windowed_fallback && width > 0 && height > 0)
  {
    m_fullscreen_boot_width = width;
    m_fullscreen_boot_height = height;
    m_fullscreen_boot_size_observed = true;
  }

  INFO_LOG_FMT(VIDEO,
               "Fullscreen boot: reconciled Qt state (fullscreen={}, surface={}x{}, "
               "state_seen={}, size_seen={}, fallback={})",
               fullscreen, width, height, m_fullscreen_boot_state_observed,
               m_fullscreen_boot_size_observed, allow_windowed_fallback);
  TryCompleteFullscreenBoot();

  if (!m_pending_fullscreen_boot || !allow_windowed_fallback)
    return;
  if (m_fullscreen_boot_state_observed && m_fullscreen_boot_size_observed)
    return;

  // A broken or non-compliant window manager must not prevent the game from starting. Cancel the
  // unfinished transition and boot in a normal visible window; fullscreen can still be requested
  // after the graphics backend is initialized.
  WARN_LOG_FMT(VIDEO,
               "Fullscreen boot: window manager did not provide a usable fullscreen surface; "
               "starting in a normal window instead");
  auto parameters = std::move(m_pending_fullscreen_boot);
  m_fullscreen_boot_state_observed = false;
  m_fullscreen_boot_size_observed = false;
  m_fullscreen_boot_completion_scheduled = false;
  m_render_widget->showNormal();
  BootGame(std::move(parameters));
}

void MainWindow::TryCompleteFullscreenBoot()
{
  if (!m_pending_fullscreen_boot || !m_fullscreen_boot_state_observed ||
      !m_fullscreen_boot_size_observed || m_fullscreen_boot_completion_scheduled)
  {
    return;
  }

  // WindowStateChange and Resize are delivered separately. Defer the boot by one event-loop turn
  // after observing both so the native window handle exposes the final fullscreen geometry before
  // the graphics backend creates its surface and swap chain.
  m_fullscreen_boot_completion_scheduled = true;
  QTimer::singleShot(0, this, [this] {
    m_fullscreen_boot_completion_scheduled = false;
    if (!m_pending_fullscreen_boot)
      return;

    if (!m_render_widget->isFullScreen() || !m_fullscreen_boot_state_observed ||
        !m_fullscreen_boot_size_observed)
    {
      INFO_LOG_FMT(VIDEO,
                   "Fullscreen boot: waiting for stable state (fullscreen={}, state_seen={}, "
                   "size_seen={})",
                   m_render_widget->isFullScreen(), m_fullscreen_boot_state_observed,
                   m_fullscreen_boot_size_observed);
      return;
    }

    const qreal dpr = m_render_widget->devicePixelRatioF();
    const int current_width = qRound(m_render_widget->width() * dpr);
    const int current_height = qRound(m_render_widget->height() * dpr);
    INFO_LOG_FMT(VIDEO,
                 "Fullscreen boot: window settled at {}x{} (observed surface {}x{}, dpr={:.3f}); "
                 "initializing backend {}",
                 current_width, current_height, m_fullscreen_boot_width, m_fullscreen_boot_height,
                 dpr, Config::Get(Config::MAIN_GFX_BACKEND));

    auto parameters = std::move(m_pending_fullscreen_boot);
    m_fullscreen_boot_state_observed = false;
    m_fullscreen_boot_size_observed = false;
    BootGame(std::move(parameters));
  });
}

void MainWindow::ConnectHost()
{
  connect(Host::GetInstance(), &Host::RequestStop, this, &MainWindow::RequestStop);
}

void MainWindow::ConnectStack()
{
  auto* widget = new QWidget;
  auto* layout = new QVBoxLayout;
  widget->setLayout(layout);

  layout->addWidget(m_game_list);
  layout->addWidget(m_search_bar);
  layout->addWidget(m_game_count);
  layout->setSpacing(0);
  layout->setContentsMargins(0, 0, 0, 0);

  connect(m_search_bar, &SearchBar::Search, m_game_list, &GameList::SetSearchTerm);
  connect(m_game_list, &GameList::GameCountUpdated, m_game_count, &GameCount::OnGameCountUpdated);

  m_game_list->UpdateGameCount();

  const auto update_spacing = [this](const bool game_count_is_visible) {
    // The bottom margin of the search bar and the top margin of the game count are both suitable
    // when the other widget is hidden, but when both are visible the gap created by the combination
    // is too large. To fix this we set the bottom margin of the search bar to 0 when the game count
    // is visible and set it to the top margin when the game count is hidden.
    m_game_count->setVisible(game_count_is_visible);
    auto* const search_layout = m_search_bar->layout();
    QMargins search_margins = search_layout->contentsMargins();
    const int new_bottom_margin = game_count_is_visible ? 0 : search_margins.top();
    search_margins.setBottom(new_bottom_margin);
    search_layout->setContentsMargins(search_margins);
  };
  update_spacing(Settings::Instance().IsGameCountVisible());

  connect(&Settings::Instance(), &Settings::GameCountVisibilityChanged, update_spacing);

  m_stack->addWidget(widget);

  setCentralWidget(m_stack);

  setDockOptions(DockOption::AllowNestedDocks | DockOption::AllowTabbedDocks);
  setTabPosition(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea, QTabWidget::North);
  addDockWidget(Qt::LeftDockWidgetArea, m_log_widget);
  addDockWidget(Qt::LeftDockWidgetArea, m_log_config_widget);
  addDockWidget(Qt::LeftDockWidgetArea, m_code_widget);
  addDockWidget(Qt::LeftDockWidgetArea, m_register_widget);
  addDockWidget(Qt::LeftDockWidgetArea, m_thread_widget);
  addDockWidget(Qt::LeftDockWidgetArea, m_watch_widget);
  addDockWidget(Qt::LeftDockWidgetArea, m_breakpoint_widget);
  addDockWidget(Qt::LeftDockWidgetArea, m_memory_widget);
  addDockWidget(Qt::LeftDockWidgetArea, m_network_widget);
  addDockWidget(Qt::LeftDockWidgetArea, m_jit_widget);
  addDockWidget(Qt::LeftDockWidgetArea, m_assembler_widget);

  tabifyDockWidget(m_log_widget, m_log_config_widget);
  tabifyDockWidget(m_log_widget, m_code_widget);
  tabifyDockWidget(m_log_widget, m_register_widget);
  tabifyDockWidget(m_log_widget, m_thread_widget);
  tabifyDockWidget(m_log_widget, m_watch_widget);
  tabifyDockWidget(m_log_widget, m_breakpoint_widget);
  tabifyDockWidget(m_log_widget, m_memory_widget);
  tabifyDockWidget(m_log_widget, m_network_widget);
  tabifyDockWidget(m_log_widget, m_jit_widget);
  tabifyDockWidget(m_log_widget, m_assembler_widget);
}

void MainWindow::RefreshGameList()
{
  Settings::Instance().ReloadTitleDB();
  Settings::Instance().RefreshGameList();
}

QStringList MainWindow::PromptFileNames()
{
  auto& settings = Settings::Instance().GetQSettings();
  QStringList paths = DolphinFileDialog::getOpenFileNames(
      this, tr("Select a File"),
      settings.value(QStringLiteral("mainwindow/lastdir"), QString{}).toString(),
      QStringLiteral("%1 (*.elf *.dol *.gcm *.bin *.iso *.tgc *.wbfs *.ciso *.gcz *.wia *.rvz "
                     "hif_000000.nfs *.wad *.dff *.m3u *.json);;%2 (*)")
          .arg(tr("All GC/Wii files"))
          .arg(tr("All Files")));

  if (!paths.isEmpty())
  {
    settings.setValue(QStringLiteral("mainwindow/lastdir"),
                      QFileInfo(paths.front()).absoluteDir().absolutePath());
  }

  return paths;
}

void MainWindow::ChangeDisc()
{
  std::vector<std::string> paths = StringListToStdVector(PromptFileNames());

  if (paths.empty())
    return;

  m_system.GetDVDInterface().ChangeDisc(Core::CPUThreadGuard{m_system}, paths);
}

void MainWindow::EjectDisc()
{
  m_system.GetDVDInterface().EjectDisc(Core::CPUThreadGuard{m_system}, DVD::EjectCause::User);
}

void MainWindow::OpenUserFolder()
{
  std::string path = File::GetUserPath(D_USER_IDX);

  QUrl url = QUrl::fromLocalFile(QString::fromStdString(path));
  QDesktopServices::openUrl(url);
}

void MainWindow::OpenConfigFolder()
{
  std::string path = File::GetUserPath(D_CONFIG_IDX);

  QUrl url = QUrl::fromLocalFile(QString::fromStdString(path));
  QDesktopServices::openUrl(url);
}

void MainWindow::OpenCacheFolder()
{
  std::string path = File::GetUserPath(D_CACHE_IDX);

  QUrl url = QUrl::fromLocalFile(QString::fromStdString(path));
  QDesktopServices::openUrl(url);
}

void MainWindow::Open()
{
  QStringList files = PromptFileNames();
  if (!files.isEmpty())
    StartGame(StringListToStdVector(files));
}

void MainWindow::Play(const std::optional<std::string>& savestate_path)
{
  // If we're in a paused game, start it up again.
  // Otherwise, play the selected game, if there is one.
  // Otherwise, play the default game.
  // Otherwise, play the last played game, if there is one.
  // Otherwise, prompt for a new game.
  if (Core::GetState(m_system) == Core::State::Paused)
  {
    Core::SetState(m_system, Core::State::Running);
  }
  else
  {
    std::shared_ptr<const UICommon::GameFile> selection = m_game_list->GetSelectedGame();
    if (selection)
    {
      StartGame(selection->GetFilePath(), ScanForSecondDisc::Yes,
                std::make_unique<BootSessionData>(savestate_path, DeleteSavestateAfterBoot::No));
    }
    else
    {
      const QString default_path = QString::fromStdString(Config::Get(Config::MAIN_DEFAULT_ISO));
      if (!default_path.isEmpty() && QFile::exists(default_path))
      {
        StartGame(default_path, ScanForSecondDisc::Yes,
                  std::make_unique<BootSessionData>(savestate_path, DeleteSavestateAfterBoot::No));
      }
      else
      {
        Open();
      }
    }
  }
}

void MainWindow::Pause()
{
  Core::SetState(m_system, Core::State::Paused);
}

void MainWindow::TogglePause()
{
  if (Core::GetState(m_system) == Core::State::Paused)
  {
    Play();
  }
  else
  {
    Pause();
  }
}

void MainWindow::OnStopComplete()
{
  NOTICE_LOG_FMT(CORE,
                 "Shutdown lifecycle: Qt observed Core::State::Uninitialized "
                 "(stop_requested={}, exit_requested={}, managed={})",
                 m_stop_requested, m_exit_requested, m_managed_session.has_value());
  m_stop_requested = false;
  ReplayControls::RestoreSpeed();
  HideRenderWidget(!m_exit_requested, m_exit_requested);
#ifdef USE_DISCORD_PRESENCE
  if (!m_netplay_dialog->isVisible())
    Discord::UpdateDiscordPresence();
#endif

  SetFullScreenResolution(false);

  if (m_exit_requested || Settings::Instance().IsBatchModeEnabled())
  {
    if (m_assembler_widget->ApplicationCloseRequest())
    {
      QGuiApplication::exit(0);
    }
    else
    {
      m_exit_requested = false;
    }
  }

  // If the current emulation prevented the booting of another, do that now
  if (m_pending_boot != nullptr)
  {
    StartGame(std::move(m_pending_boot));
    m_pending_boot.reset();
  }
}

bool MainWindow::RequestStop()
{
  NOTICE_LOG_FMT(
      CORE,
      "Shutdown lifecycle: MainWindow::RequestStop entered "
      "(core_state={}, stop_requested={}, netplay={}, gekko={}, managed={}, fullscreen={})",
      static_cast<int>(Core::GetState(m_system)), m_stop_requested, NetPlay::IsNetPlayRunning(),
      Rollback::IsGekkoSessionActive(), m_managed_session.has_value(),
      m_render_widget->isFullScreen());
  if (Core::IsUninitialized(m_system))
  {
    NOTICE_LOG_FMT(CORE, "Shutdown lifecycle: core already uninitialized; queueing Qt completion");
    Core::QueueHostJob([this](Core::System&) { OnStopComplete(); }, true);
    return true;
  }

  // A single close action can produce close requests for both the render widget and the main
  // window.  Do not reinterpret that duplicate as an immediate force-stop while the guest is
  // still flushing its Wii save data.  The first request installs a bounded fallback below.
  if (m_stop_requested)
  {
    NOTICE_LOG_FMT(CORE,
                   "Shutdown lifecycle: duplicate RequestStop ignored while graceful shutdown is "
                   "pending");
    return true;
  }

  const bool rendered_widget_was_active =
      Settings::Instance().IsKeepWindowOnTopEnabled() ||
      (m_render_widget->isActiveWindow() && !m_render_widget->isFullScreen());
  QWidget* confirm_parent = (!m_rendering_to_main && rendered_widget_was_active) ?
                                m_render_widget :
                                static_cast<QWidget*>(this);
  const bool was_cursor_locked = m_render_widget->IsCursorLocked();

  if (!m_render_widget->isFullScreen())
    m_render_widget_geometry = m_render_widget->saveGeometry();
  else
    FullScreen();

  bool confirm_on_stop = Config::Get(Config::MAIN_CONFIRM_ON_STOP);
#ifdef RC_CLIENT_SUPPORTS_RAINTEGRATION
  confirm_on_stop = confirm_on_stop || AchievementManager::GetInstance().CheckForModifications();
#endif  // RC_CLIENT_SUPPORTS_RAINTEGRATION
  if (confirm_on_stop)
  {
    if (std::exchange(m_stop_confirm_showing, true))
      return true;

    Common::ScopeGuard confirm_lock([this] { m_stop_confirm_showing = false; });

    const Core::State state = Core::GetState(m_system);

    // Only pause the game, if NetPlay is not running
    bool pause = !Settings::Instance().GetNetPlayClient();

    if (pause)
      Core::SetState(m_system, Core::State::Paused);

    if (rendered_widget_was_active)
    {
      // We have to do this before creating the message box, otherwise we might receive the window
      // activation event before we know we need to lock the cursor again.
      m_render_widget->SetCursorLockedOnNextActivation(was_cursor_locked);
    }

    // This is to avoid any "race conditions" between the "Window Activate" message and the
    // message box returning, which could break cursor locking depending on the order
    m_render_widget->SetWaitingForMessageBox(true);
    QString message;
    if (m_stop_requested)
    {
      message = tr("A shutdown is already in progress. Unsaved data "
                   "may be lost if you stop the current emulation "
                   "before it completes. Force stop?");
    }
#ifdef RC_CLIENT_SUPPORTS_RAINTEGRATION
    else if (AchievementManager::GetInstance().CheckForModifications())
    {
      message = tr(
          "Do you want to stop the current emulation? Unsaved achievement modifications detected.");
    }
#endif  // RC_CLIENT_SUPPORTS_RAINTEGRATION
    else
    {
      message = tr("Do you want to stop the current emulation?");
    }
    auto confirm = ModalMessageBox::question(confirm_parent, tr("Confirm"), message,
                                             QMessageBox::Yes | QMessageBox::No,
                                             QMessageBox::NoButton, Qt::ApplicationModal);

    // If a user confirmed stopping the emulation, we do not capture the cursor again,
    // even if the render widget will stay alive for a while.
    // If a used rejected stopping the emulation, we instead capture the cursor again,
    // and let them continue playing as if nothing had happened
    // (assuming cursor locking is on).
    if (confirm != QMessageBox::Yes)
    {
      m_render_widget->SetWaitingForMessageBox(false);

      if (pause)
        Core::SetState(m_system, state);

      return false;
    }
    else
    {
      m_render_widget->SetCursorLockedOnNextActivation(false);
      // This needs to be after SetCursorLockedOnNextActivation(false) as it depends on it
      m_render_widget->SetWaitingForMessageBox(false);
    }
  }

  NOTICE_LOG_FMT(CORE, "Shutdown lifecycle: stopping replay/movie recording");
  OnStopRecording();
  NOTICE_LOG_FMT(CORE, "Shutdown lifecycle: replay/movie recording stopped");
  // TODO: Add Debugger shutdown

  const bool may_request_graceful_shutdown = !m_stop_requested;
  const bool stm_power_event_sent =
      may_request_graceful_shutdown && UICommon::TriggerSTMPowerEvent();
  NOTICE_LOG_FMT(CORE,
                 "Shutdown lifecycle: graceful Wii shutdown decision "
                 "(eligible={}, stm_event_sent={})",
                 may_request_graceful_shutdown, stm_power_event_sent);
  if (stm_power_event_sent)
  {
    m_stop_requested = true;

    QTimer::singleShot(10000, this, [this] {
      if (!m_stop_requested || Core::IsUninitialized(m_system))
        return;

      WARN_LOG_FMT(CORE, "Shutdown lifecycle: guest STM shutdown did not finish within 10 seconds; "
                         "using safe forced-stop fallback");
      ForceStop();
    });

    // Unpause because gracefully shutting down needs the game to actually request a shutdown.
    // TODO: Do not unpause in debug mode to allow debugging until the complete shutdown.
    if (Core::GetState(m_system) == Core::State::Paused)
      Core::SetState(m_system, Core::State::Running);

    // Tell NetPlay about the power event
    if (NetPlay::IsNetPlayRunning())
    {
      NOTICE_LOG_FMT(CORE, "Shutdown lifecycle: broadcasting NetPlay power-button event");
      NetPlay::SendPowerButtonEvent();
    }

    NOTICE_LOG_FMT(CORE, "Shutdown lifecycle: waiting for guest STM shutdown request");
    return true;
  }

  NOTICE_LOG_FMT(CORE,
                 "Shutdown lifecycle: graceful path unavailable/already pending; forcing stop");
  ForceStop();
#ifdef Q_OS_WIN
  // Allow windows to idle or turn off display again
  SetThreadExecutionState(ES_CONTINUOUS);
#endif
  return true;
}

void MainWindow::ForceStop()
{
  NOTICE_LOG_FMT(CORE,
                 "Shutdown lifecycle: MainWindow::ForceStop calling Core::Stop "
                 "(core_state={}, netplay={}, gekko={})",
                 static_cast<int>(Core::GetState(m_system)), NetPlay::IsNetPlayRunning(),
                 Rollback::IsGekkoSessionActive());
  Core::Stop(m_system);
}

void MainWindow::ForceManagedProcessExit(bool notify_peers)
{
  if (m_exit_requested)
    return;

  NOTICE_LOG_FMT(CORE, "Shutdown lifecycle: forcing managed process exit (notify_peers={})",
                 notify_peers);
  m_exit_requested = true;
  m_stop_requested = true;

  if (m_managed_session && !m_managed_session->failure_reported)
    ReportManagedStatus("stopped");

  if (notify_peers && NetPlay::IsNetPlayRunning())
    NetPlay::SendPowerButtonEvent();

  OnStopRecording();
  ForceStop();
}

void MainWindow::Reset()
{
  auto& movie = m_system.GetMovie();
  if (movie.IsRecordingInput())
    movie.SetReset(true);
  m_system.GetProcessorInterface().ResetButton_Tap();
}

void MainWindow::FrameAdvance()
{
  Core::DoFrameStep(m_system);
}

void MainWindow::FullScreen()
{
  // If the render widget is fullscreen we want to reset it to whatever is in
  // settings. If it's set to be fullscreen then it just remakes the window,
  // which probably isn't ideal.
  bool was_fullscreen = m_render_widget->isFullScreen();

  if (!was_fullscreen)
    m_render_widget_geometry = m_render_widget->saveGeometry();

  HideRenderWidget(false);
  SetFullScreenResolution(!was_fullscreen);

  if (was_fullscreen)
  {
    ShowRenderWidget();
  }
  else
  {
    m_render_widget->showFullScreen();
    m_replay_control_bar->Attach(m_render_widget);
  }
}

void MainWindow::UnlockCursor()
{
  if (!m_render_widget->isFullScreen())
    m_render_widget->SetCursorLocked(false);
}

void MainWindow::ScreenShot()
{
  Core::SaveScreenShot();
}

void MainWindow::ScanForSecondDiscAndStartGame(const UICommon::GameFile& game,
                                               std::unique_ptr<BootSessionData> boot_session_data)
{
  auto second_game = m_game_list->FindSecondDisc(game);

  std::vector<std::string> paths = {game.GetFilePath()};
  if (second_game != nullptr)
    paths.push_back(second_game->GetFilePath());

  StartGame(paths, std::move(boot_session_data));
}

void MainWindow::StartGame(const QString& path, ScanForSecondDisc scan,
                           std::unique_ptr<BootSessionData> boot_session_data)
{
  StartGame(path.toStdString(), scan, std::move(boot_session_data));
}

void MainWindow::StartGame(const std::string& path, ScanForSecondDisc scan,
                           std::unique_ptr<BootSessionData> boot_session_data)
{
  if (scan == ScanForSecondDisc::Yes)
  {
    std::shared_ptr<const UICommon::GameFile> game = m_game_list->FindGame(path);
    if (game != nullptr)
    {
      ScanForSecondDiscAndStartGame(*game, std::move(boot_session_data));
      return;
    }
  }

  StartGame(BootParameters::GenerateFromFile(
      path, boot_session_data ? std::move(*boot_session_data) : BootSessionData()));
}

void MainWindow::StartGame(const std::vector<std::string>& paths,
                           std::unique_ptr<BootSessionData> boot_session_data)
{
  StartGame(BootParameters::GenerateFromFile(
      paths, boot_session_data ? std::move(*boot_session_data) : BootSessionData()));
}

void MainWindow::StartGame(std::unique_ptr<BootParameters>&& parameters)
{
  if (parameters && std::holds_alternative<BootParameters::Disc>(parameters->parameters))
  {
    if (std::get<BootParameters::Disc>(parameters->parameters).volume->IsNKit())
    {
      if (!NKitWarningDialog::ShowUnlessDisabled())
        return;
    }

    const auto volume_type =
        std::get<BootParameters::Disc>(parameters->parameters).volume->GetVolumeType();
    if (volume_type != DiscIO::Platform::Triforce)
    {
      const bool triforce_hardware_sp1 =
          Config::Get(Config::MAIN_SERIAL_PORT_1) == ExpansionInterface::EXIDeviceType::Baseboard;
      const bool triforce_hardware_port_1 = Config::Get(Config::GetInfoForSIDevice(0)) ==
                                            SerialInterface::SIDevices::SIDEVICE_AM_BASEBOARD;

      // Some Triforce tools don't include a boot.id file, but they can still be launched.
      if (triforce_hardware_sp1)
      {
        ModalMessageBox::warning(this, tr("Warning"),
                                 tr("Non-Triforce games cannot be booted with Triforce hardware "
                                    "attached.\nPlease remove the Triforce Baseboard from SP1."),
                                 QMessageBox::Ok);
      }
      if (triforce_hardware_port_1)
      {
        ModalMessageBox::warning(this, tr("Warning"),
                                 tr("Non-Triforce games cannot be booted with Triforce hardware "
                                    "attached.\nPlease remove the Triforce Baseboard from Port 1."),
                                 QMessageBox::Ok);
      }
    }
  }

  // If we're running, only start a new game once we've stopped the last.
  if (!Core::IsUninitialized(m_system))
  {
    if (!RequestStop())
      return;

    // As long as the shutdown isn't complete, we can't boot, so let's boot later
    m_pending_boot = std::move(parameters);
    return;
  }

  // We need the render widget before booting.
  ShowRenderWidget();

  // Qt applies fullscreen and its native-window resize asynchronously. Do not create a graphics
  // surface against the intermediate geometry: wait for both state and size notifications first.
  if (Config::Get(Config::MAIN_FULLSCREEN) && !m_render_widget->isFullScreen())
  {
    INFO_LOG_FMT(VIDEO,
                 "Fullscreen boot: requesting fullscreen before backend {} initialization "
                 "(widget={}x{}, dpr={:.3f})",
                 Config::Get(Config::MAIN_GFX_BACKEND), m_render_widget->width(),
                 m_render_widget->height(), m_render_widget->devicePixelRatioF());
    m_pending_fullscreen_boot = std::move(parameters);
    m_fullscreen_boot_state_observed = false;
    m_fullscreen_boot_size_observed = false;
    m_fullscreen_boot_completion_scheduled = false;
    FullScreen();
    QTimer::singleShot(0, this, [this] { ReconcileFullscreenBootState(false); });
    QTimer::singleShot(1000, this, [this] { ReconcileFullscreenBootState(true); });
    return;
  }

  BootGame(std::move(parameters));
}

void MainWindow::BootGame(std::unique_ptr<BootParameters>&& parameters)
{
  const qreal dpr = m_render_widget->devicePixelRatioF();
  INFO_LOG_FMT(VIDEO,
               "Boot surface: fullscreen={}, widget={}x{}, physical={}x{}, dpr={:.3f}, backend={}",
               m_render_widget->isFullScreen(), m_render_widget->width(), m_render_widget->height(),
               qRound(m_render_widget->width() * dpr), qRound(m_render_widget->height() * dpr), dpr,
               Config::Get(Config::MAIN_GFX_BACKEND));

  // Boot up, show an error if it fails to load the game.
  if (!BootManager::BootCore(m_system, std::move(parameters),
                             ::GetWindowSystemInfo(m_render_widget->windowHandle())))
  {
    ModalMessageBox::critical(this, tr("Error"), tr("Failed to init core"), QMessageBox::Ok);
    HideRenderWidget();
    return;
  }

#ifdef USE_DISCORD_PRESENCE
  if (!NetPlay::IsNetPlayRunning())
    Discord::UpdateDiscordPresence();
#endif
}

void MainWindow::SetFullScreenResolution(bool fullscreen)
{
  if (Config::Get(Config::MAIN_FULLSCREEN_DISPLAY_RES) == "Auto")
    return;
#ifdef _WIN32

  if (!fullscreen)
  {
    ChangeDisplaySettings(nullptr, CDS_FULLSCREEN);
    return;
  }

  DEVMODE screen_settings;
  memset(&screen_settings, 0, sizeof(screen_settings));
  screen_settings.dmSize = sizeof(screen_settings);
  sscanf(Config::Get(Config::MAIN_FULLSCREEN_DISPLAY_RES).c_str(), "%lux%lu",
         &screen_settings.dmPelsWidth, &screen_settings.dmPelsHeight);
  screen_settings.dmBitsPerPel = 32;
  screen_settings.dmFields = DM_BITSPERPEL | DM_PELSWIDTH | DM_PELSHEIGHT;

  // Try To Set Selected Mode And Get Results.  NOTE: CDS_FULLSCREEN Gets Rid Of Start Bar.
  ChangeDisplaySettings(&screen_settings, CDS_FULLSCREEN);
#elif defined(HAVE_XRANDR) && HAVE_XRANDR
  if (m_xrr_config)
    m_xrr_config->ToggleDisplayMode(fullscreen);
#endif
}

void MainWindow::ShowRenderWidget()
{
  SetFullScreenResolution(false);
  Host::GetInstance()->SetRenderFullscreen(false);

  if (Config::Get(Config::MAIN_RENDER_TO_MAIN))
  {
    // If we're rendering to main, add it to the stack and update our title when necessary.
    m_rendering_to_main = true;

    m_stack->setCurrentIndex(m_stack->addWidget(m_render_widget));
    connect(Host::GetInstance(), &Host::RequestTitle, this, &MainWindow::setWindowTitle);
    m_stack->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    m_stack->repaint();

    Host::GetInstance()->SetRenderFocus(isActiveWindow());
  }
  else
  {
    // Otherwise, just show it.
    m_rendering_to_main = false;

    m_render_widget->showNormal();
    m_render_widget->restoreGeometry(m_render_widget_geometry);
  }

  m_replay_control_bar->Attach(m_render_widget);
}

void MainWindow::HideRenderWidget(bool reinit, bool is_exit)
{
  m_replay_control_bar->Detach();

  if (m_rendering_to_main)
  {
    // Remove the widget from the stack and reparent it to nullptr, so that it can draw
    // itself in a new window if it wants. Disconnect the title updates.
    m_stack->removeWidget(m_render_widget);
    m_render_widget->setParent(nullptr);
    m_rendering_to_main = false;
    m_stack->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    disconnect(Host::GetInstance(), &Host::RequestTitle, this, &MainWindow::setWindowTitle);
    setWindowTitle(QString::fromStdString(Common::GetScmRevStr()));
  }

  // The following code works around a driver bug that would lead to Dolphin crashing when changing
  // graphics backends (e.g. OpenGL to Vulkan). To avoid this the render widget is (safely)
  // recreated
  if (reinit)
  {
    m_render_widget->hide();
    disconnect(m_render_widget, &RenderWidget::Closed, this, &MainWindow::ForceStop);

    m_render_widget->removeEventFilter(this);
    m_render_widget->deleteLater();

    m_render_widget = new RenderWidget;

    m_render_widget->installEventFilter(this);
    connect(m_render_widget, &RenderWidget::Closed, this, &MainWindow::ForceStop);
    connect(m_render_widget, &RenderWidget::FocusChanged, this, [this](bool focus) {
      if (m_render_widget->isFullScreen())
        SetFullScreenResolution(focus);
    });
    ConnectFullscreenBootSignals();

    // The controller interface will still be registered to the old render widget, if the core
    // has booted. Therefore, we should re-bind it to the main window for now. When the core
    // is next started, it will be swapped back to the new render widget.
    g_controller_interface.ChangeWindow(::GetWindowSystemInfo(windowHandle()).render_window,
                                        is_exit ? ControllerInterface::WindowChangeReason::Exit :
                                                  ControllerInterface::WindowChangeReason::Other);
  }
}

void MainWindow::ShowControllersWindow()
{
  ShowSettingsWindow();
  m_settings_window->SelectPane(SettingsWindowPaneIndex::Controllers);
}

void MainWindow::ShowTriforceWindow()
{
  ShowSettingsWindow();
  m_settings_window->SelectPane(SettingsWindowPaneIndex::Triforce);
}

void MainWindow::ShowFreeLookWindow()
{
  if (!m_freelook_window)
  {
    m_freelook_window = new FreeLookWindow(this);
    InstallHotkeyFilter(m_freelook_window);

#ifdef USE_RETRO_ACHIEVEMENTS
    connect(m_freelook_window, &FreeLookWindow::OpenAchievementSettings, this,
            &MainWindow::ShowAchievementSettings);
#endif  // USE_RETRO_ACHIEVEMENTS
  }

  m_freelook_window->show();
  m_freelook_window->raise();
  m_freelook_window->activateWindow();
}

void MainWindow::ShowSettingsWindow()
{
  if (!m_settings_window)
  {
#ifdef HAVE_XRANDR
    if (GetWindowSystemType() == WindowSystemType::X11)
    {
      m_xrr_config = std::make_unique<X11Utils::XRRConfiguration>(
          static_cast<Display*>(QGuiApplication::platformNativeInterface()->nativeResourceForWindow(
              "display", windowHandle())),
          winId());
    }
#endif
    m_settings_window = new SettingsWindow(this);
    InstallHotkeyFilter(m_settings_window);
  }

  m_settings_window->show();
  m_settings_window->raise();
  m_settings_window->activateWindow();
}

void MainWindow::ShowAudioWindow()
{
  ShowSettingsWindow();
  m_settings_window->SelectPane(SettingsWindowPaneIndex::Audio);
}

void MainWindow::ShowGeneralWindow()
{
  ShowSettingsWindow();
  m_settings_window->SelectPane(SettingsWindowPaneIndex::General);
}

void MainWindow::ShowOSDWindow()
{
  ShowSettingsWindow();
  m_settings_window->SelectPane(SettingsWindowPaneIndex::OnScreenDisplay);
}

void MainWindow::ShowAboutDialog()
{
  AboutDialog about{this};
  about.exec();
}

// P+ change: New updater; credit to RainbowTabitha and the Mario Party Netplay team for the base code!

#ifdef SHOW_UPDATER
void MainWindow::ShowUpdateDialog()
{
    Common::HttpRequest httpRequest;

    // Make the GET request
    auto response = httpRequest.Get("https://api.github.com/repos/ComboModeDevelopment/Combo-Mode-Dolphin/releases/latest");

    if (response)
    {
        // Access the underlying vector and convert it to QByteArray
        QByteArray responseData(reinterpret_cast<const char*>(response->data()), response->size());

        // Parse the JSON response
        QJsonDocument jsonDoc = QJsonDocument::fromJson(responseData);
        QJsonObject jsonObject = jsonDoc.object();
      
        QString currentVersion = QString::fromStdString(SCM_DESC_STR);
        QString latestVersion = jsonObject.value(QStringLiteral("tag_name")).toString();

        if (currentVersion != latestVersion)
        {
          // Create and show the UpdateDialog with the fetched data
          bool forced = false; // Set this based on your logic
          UserInterface::Dialog::UpdateDialog updater(this, jsonObject, forced);
          updater.exec();
        } else {
          QMessageBox::information(this, tr("Info"), tr("You are already up to date."));
        }
    }
    else
    {
        // Handle error
        QMessageBox::critical(this, tr("Error"), tr("Failed to fetch update information."));
    }
}

void MainWindow::CheckForUpdatesAuto()
{
    Common::HttpRequest httpRequest;

    // Make the GET request
    auto response = httpRequest.Get("https://api.github.com/repos/ComboModeDevelopment/Combo-Mode-Dolphin/releases/latest");

    if (response)
    {
        // Access the underlying vector and convert it to QByteArray
        QByteArray responseData(reinterpret_cast<const char*>(response->data()), response->size());

        // Parse the JSON response
        QJsonDocument jsonDoc = QJsonDocument::fromJson(responseData);
        QJsonObject jsonObject = jsonDoc.object();
      
        QString currentVersion = QString::fromStdString(SCM_DESC_STR);
        QString latestVersion = jsonObject.value(QStringLiteral("tag_name")).toString();

        if (currentVersion != latestVersion)
        {
          // Create and show the UpdateDialog with the fetched data
          bool forced = false; // Set this based on your logic
          UserInterface::Dialog::UpdateDialog updater(this, jsonObject, forced);
          updater.exec();
        }
    }
    else
    {
        // Handle error
        QMessageBox::critical(this, tr("Error"), tr("Failed to fetch update information."));
    }
}

// Combo Mode change: The Dolphin updater never touches the mod, so this only tells the user when
// Combo-Mode-Releases has a newer version than the installed launcher.
void MainWindow::CheckForModUpdate()
{
  const QString launcher_dir = QString::fromStdString(File::GetUserPath(D_LAUNCHERS_IDX));
  QFile launcher_xml(QDir(launcher_dir).filePath(QStringLiteral("Combo Mode Netplay Launcher.xml")));
  if (!launcher_xml.open(QIODevice::ReadOnly | QIODevice::Text))
    return;

  static const QRegularExpression version_regex(QStringLiteral("<version>\\s*v?([^<\\s]+)\\s*</version>"));
  const auto match = version_regex.match(QString::fromUtf8(launcher_xml.readAll()));
  const QVersionNumber installed = QVersionNumber::fromString(match.captured(1));

  Common::HttpRequest httpRequest;
  auto response = httpRequest.Get("https://api.github.com/repos/ComboModeDevelopment/Combo-Mode-Releases/releases/latest");
  if (!response)
    return;

  const QByteArray responseData(reinterpret_cast<const char*>(response->data()), response->size());
  QString latest_tag = QJsonDocument::fromJson(responseData).object().value(QStringLiteral("tag_name")).toString();
  const QVersionNumber latest = QVersionNumber::fromString(latest_tag.remove(QRegularExpression(QStringLiteral("^v"))));

  if (installed.isNull() || latest.isNull() || latest <= installed)
    return;

  QMessageBox message(this);
  message.setIcon(QMessageBox::Warning);
  message.setWindowTitle(tr("Combo Mode Update Available"));
  message.setText(tr("Combo Mode v%1 is available, but you have v%2 installed.\n\n"
                     "Download the new version from the Combo-Mode-Releases page.")
                      .arg(latest.toString(), installed.toString()));
  QPushButton* open_button = message.addButton(tr("Open Releases Page"), QMessageBox::AcceptRole);
  message.addButton(tr("Later"), QMessageBox::RejectRole);
  message.exec();

  if (message.clickedButton() == open_button)
  {
    QDesktopServices::openUrl(QUrl(QStringLiteral("https://github.com/ComboModeDevelopment/Combo-Mode-Releases/releases/latest")));
  }
}
#endif  // SHOW_UPDATER

void MainWindow::ShowHotkeyDialog()
{
  if (!m_hotkey_window)
  {
    m_hotkey_window = new MappingWindow(this, MappingWindow::Type::MAPPING_HOTKEYS, 0);
    InstallHotkeyFilter(m_hotkey_window);
  }

  m_hotkey_window->show();
  m_hotkey_window->raise();
  m_hotkey_window->activateWindow();
}

void MainWindow::ShowGraphicsWindow()
{
  ShowSettingsWindow();
  m_settings_window->SelectPane(SettingsWindowPaneIndex::Graphics);
}

void MainWindow::ShowNetPlaySetupDialog()
{
  m_netplay_setup_dialog->show();
  m_netplay_setup_dialog->raise();
  m_netplay_setup_dialog->activateWindow();
}

void MainWindow::ShowNetPlayBrowser()
{
  auto* browser = new NetPlayBrowser(this);
  browser->setAttribute(Qt::WA_DeleteOnClose, true);
  connect(browser, &NetPlayBrowser::Join, this, &MainWindow::NetPlayJoin);
  browser->exec();
}

void MainWindow::ShowFIFOPlayer()
{
  if (!m_fifo_window)
  {
    m_fifo_window.reset(new FIFOPlayerWindow(m_system.GetFifoPlayer(), m_system.GetFifoRecorder()));
    connect(m_fifo_window.get(), &FIFOPlayerWindow::LoadFIFORequested, this,
            [this](const QString& path) { StartGame(path, ScanForSecondDisc::No); });
  }

  m_fifo_window->show();
  m_fifo_window->raise();
  m_fifo_window->activateWindow();
}

void MainWindow::ShowSkylanderPortal()
{
  if (!m_skylander_window)
  {
    m_skylander_window = new SkylanderPortalWindow();
  }

  m_skylander_window->show();
  m_skylander_window->raise();
  m_skylander_window->activateWindow();
}

void MainWindow::ShowInfinityBase()
{
  if (!m_infinity_window)
  {
    m_infinity_window = new InfinityBaseWindow();
  }

  m_infinity_window->show();
  m_infinity_window->raise();
  m_infinity_window->activateWindow();
}

void MainWindow::ShowWiiSpeakWindow()
{
  if (!m_wii_speak_window)
  {
    m_wii_speak_window = new WiiSpeakWindow();
  }

  m_wii_speak_window->show();
  m_wii_speak_window->raise();
  m_wii_speak_window->activateWindow();
}

void MainWindow::ShowLogitechMicWindow()
{
  if (!m_logitech_mic_window)
  {
    m_logitech_mic_window = new LogitechMicWindow();
  }

  m_logitech_mic_window->show();
  m_logitech_mic_window->raise();
  m_logitech_mic_window->activateWindow();
}

void MainWindow::StateLoad()
{
  QString dialog_path = (Config::Get(Config::MAIN_CURRENT_STATE_PATH).empty()) ?
                            QDir::currentPath() :
                            QString::fromStdString(Config::Get(Config::MAIN_CURRENT_STATE_PATH));
  QString path = DolphinFileDialog::getOpenFileName(
      this, tr("Select a File"), dialog_path, tr("All Save States (*.sav *.s??);; All Files (*)"));
  Config::SetBase(Config::MAIN_CURRENT_STATE_PATH, QFileInfo(path).dir().path().toStdString());
  if (!path.isEmpty())
    State::LoadAs(m_system, path.toStdString());
}

void MainWindow::StateSave()
{
  QString dialog_path = (Config::Get(Config::MAIN_CURRENT_STATE_PATH).empty()) ?
                            QDir::currentPath() :
                            QString::fromStdString(Config::Get(Config::MAIN_CURRENT_STATE_PATH));
  QString path = DolphinFileDialog::getSaveFileName(
      this, tr("Select a File"), dialog_path, tr("All Save States (*.sav *.s??);; All Files (*)"));
  Config::SetBase(Config::MAIN_CURRENT_STATE_PATH, QFileInfo(path).dir().path().toStdString());
  if (!path.isEmpty())
    State::SaveAs(m_system, path.toStdString());
}

void MainWindow::StateLoadSlot()
{
  State::Load(m_system, m_state_slot);
}

void MainWindow::StateSaveSlot()
{
  State::Save(m_system, m_state_slot);
}

void MainWindow::StateLoadSlotAt(int slot)
{
  State::Load(m_system, slot);
}

void MainWindow::StateLoadLastSavedAt(int slot)
{
  State::LoadLastSaved(m_system, slot);
}

void MainWindow::StateSaveSlotAt(int slot)
{
  State::Save(m_system, slot);
}

void MainWindow::StateLoadUndo()
{
  State::UndoLoadState(m_system);
}

void MainWindow::StateSaveUndo()
{
  State::UndoSaveState(m_system);
}

void MainWindow::StateSaveOldest()
{
  State::SaveFirstSaved(m_system);
}

void MainWindow::SetStateSlot(int slot)
{
  Settings::Instance().SetStateSlot(slot);
  m_state_slot = slot;

  Core::DisplayMessage(fmt::format("Selected slot {} - {}", m_state_slot,
                                   State::GetInfoStringOfSlot(m_state_slot, false)),
                       2500);
}

void MainWindow::IncrementSelectedStateSlot()
{
  u32 state_slot = m_state_slot + 1;
  if (state_slot > State::NUM_STATES)
    state_slot = 1;
  m_menu_bar->SetStateSlot(state_slot);
}

void MainWindow::DecrementSelectedStateSlot()
{
  u32 state_slot = m_state_slot - 1;
  if (state_slot < 1)
    state_slot = State::NUM_STATES;
  m_menu_bar->SetStateSlot(state_slot);
}

void MainWindow::PerformOnlineUpdate(const std::string& region)
{
  WiiUpdate::PerformOnlineUpdate(region, this);
  // Since the update may have installed a newer system menu, trigger a refresh.
  Settings::Instance().NANDRefresh();
}

void MainWindow::BootWiiSystemMenu()
{
  StartGame(std::make_unique<BootParameters>(BootParameters::NANDTitle{Titles::SYSTEM_MENU}));
}

void MainWindow::NetPlayInit()
{
  const auto& game_list_model = m_game_list->GetGameListModel();
  m_netplay_setup_dialog = new NetPlaySetupDialog(game_list_model, this);
  m_netplay_dialog = new NetPlayDialog(
      game_list_model,
      [this](const std::string& path, std::unique_ptr<BootSessionData> boot_session_data) {
        StartGame(path, ScanForSecondDisc::Yes, std::move(boot_session_data));
      });
#ifdef USE_DISCORD_PRESENCE
  m_netplay_discord = new DiscordHandler(this);
#endif

  connect(m_netplay_dialog, &NetPlayDialog::Stop, this, &MainWindow::ForceStop);
  connect(m_netplay_dialog, &NetPlayDialog::PowerButtonReceived, this, [this] {
    if (m_managed_session)
    {
      ForceManagedProcessExit(false);
      return;
    }

    const bool sent = UICommon::TriggerSTMPowerEvent();
    NOTICE_LOG_FMT(NETPLAY,
                   "Shutdown lifecycle: queued NetPlay STM power event completed (sent={})", sent);
  });
  connect(m_netplay_dialog, &NetPlayDialog::ConnectionFailed, this,
          [this](const QString& message) { FailManagedSession(message.toStdString()); });
  connect(m_netplay_dialog, &NetPlayDialog::rejected, this, &MainWindow::NetPlayQuit);
  connect(m_netplay_setup_dialog, &NetPlaySetupDialog::Join, this, &MainWindow::NetPlayJoin);
  connect(m_netplay_setup_dialog, &NetPlaySetupDialog::Host, this, &MainWindow::NetPlayHost);
#ifdef USE_DISCORD_PRESENCE
  connect(m_netplay_discord, &DiscordHandler::Join, this, &MainWindow::NetPlayJoin);

  Discord::InitNetPlayFunctionality(*m_netplay_discord);
  m_netplay_discord->Start();
#endif
  connect(&Settings::Instance(), &Settings::ConfigChanged, this,
          &MainWindow::UpdateScreenSaverInhibition);
  connect(&Settings::Instance(), &Settings::EmulationStateChanged, this,
          &MainWindow::UpdateScreenSaverInhibition);
}

void MainWindow::ReportManagedStatus(const std::string& state, const std::string& reason)
{
  if (!m_managed_session || m_managed_session->status_path.empty())
  {
    ERROR_LOG_FMT(NETPLAY,
                  "Managed launch could not report status '{}' because no status path is set",
                  state);
    return;
  }

  picojson::object status;
  status["schemaVersion"] = picojson::value(1.0);
  status["matchId"] = picojson::value(m_managed_session->match_id);
  status["sequence"] = picojson::value(static_cast<double>(++m_managed_session->status_sequence));
  status["state"] = picojson::value(state);
  status["reason"] = picojson::value(reason);
  status["processId"] = picojson::value(static_cast<double>(QCoreApplication::applicationPid()));
  if (state == "failed")
    status["errorCode"] = picojson::value("managed_session_failed");
  const std::string temporary_path = m_managed_session->status_path + ".tmp";
  File::Delete(temporary_path);
  const bool wrote_temporary =
      File::WriteStringToFile(temporary_path, picojson::value(status).serialize());
  // Readers may briefly observe no status file on Windows, but can never observe partial JSON.
  const bool published = wrote_temporary && File::Delete(m_managed_session->status_path) &&
                         File::Rename(temporary_path, m_managed_session->status_path);
  if (!published)
  {
    ERROR_LOG_FMT(NETPLAY, "Managed launch could not write status '{}' to '{}'", state,
                  m_managed_session->status_path);
  }
  else
  {
    NOTICE_LOG_FMT(NETPLAY, "Managed launch status: {}{}", state,
                   reason.empty() ? "" : fmt::format(" ({})", reason));
  }
}

void MainWindow::FailManagedSession(const std::string& reason)
{
  if (!m_managed_session)
  {
    ERROR_LOG_FMT(NETPLAY, "Managed launch failed without active session: {}", reason);
    return;
  }
  if (m_managed_session->failure_reported)
    return;
  ERROR_LOG_FMT(NETPLAY, "Managed launch failed: {}", reason);
  m_managed_session->failure_reported = true;
  ReportManagedStatus("failed", reason);
  QTimer::singleShot(0, qApp, [] { QApplication::exit(1); });
}

void MainWindow::TryStartManagedNetplayReplay()
{
  if (!m_managed_session || !m_managed_session->enable_netplay_replays ||
      m_managed_session->netplay_replay_recording_started)
  {
    return;
  }

  if (Core::GetState(m_system) != Core::State::Running || !Rollback::IsGekkoSessionActive())
  {
    QTimer::singleShot(50, this, &MainWindow::TryStartManagedNetplayReplay);
    return;
  }

  if (!Rollback::BeginNetplayReplayRecording(m_managed_session->game))
  {
    ERROR_LOG_FMT(NETPLAY, "Could not start managed Netplay Replay recording");
    return;
  }

  m_managed_session->netplay_replay_recording_started = true;
  emit RecordingStatusChanged(true);
  INFO_LOG_FMT(NETPLAY, "Started managed Netplay Replay recording");
}

void MainWindow::StartManagedNetPlay()
{
  if (!m_managed_session)
    return;

  Config::SetCurrent(Config::MAIN_REPLAY_PLAYBACK_FILE, "");
  Config::SetCurrent(Config::MAIN_REPLAY_PLAYBACK_PROJECT_PLUS, false);

  picojson::value root;
  std::string parse_error;
  const std::string ticket_path = m_managed_session->ticket_path;
  NOTICE_LOG_FMT(NETPLAY, "Managed launch: reading ticket '{}' (exists={})", ticket_path,
                 File::Exists(ticket_path));
  const bool ticket_read = JsonFromFile(ticket_path, &root, &parse_error);
  if (!ticket_read || !root.is<picojson::object>())
  {
    ERROR_LOG_FMT(NETPLAY, "Managed launch: ticket rejected (read={}, object={}, parse_error='{}')",
                  ticket_read, root.is<picojson::object>(),
                  parse_error.empty() ? "none" : parse_error);
    QTimer::singleShot(0, qApp, [] { QApplication::exit(1); });
    m_managed_session.reset();
    return;
  }

  Core::ManagedLaunch::ParseResult parsed_ticket = Core::ManagedLaunch::ParseTicket(root);
  if (!parsed_ticket)
  {
    ERROR_LOG_FMT(NETPLAY, "Managed launch: ticket validation failed: {}", parsed_ticket.error);
    QTimer::singleShot(0, qApp, [] { QApplication::exit(1); });
    m_managed_session.reset();
    return;
  }

  NOTICE_LOG_FMT(NETPLAY, "Managed launch ticket (begin):\n{}\nManaged launch ticket (end)",
                 Core::ManagedLaunch::FormatTicketForLog(root));

  // A ticket is consumed only after the complete document has parsed and passed schema validation.
  File::Delete(ticket_path);

  const picojson::object& ticket = parsed_ticket.ticket->GetFields();
  const auto read_string = [&ticket](const char* name) -> std::optional<std::string> {
    const auto it = ticket.find(name);
    if (it == ticket.end() || !it->second.is<std::string>())
      return std::nullopt;
    return it->second.get<std::string>();
  };
  const auto match_id = read_string("match_id");
  const auto player_id = read_string("player_id");
  const auto game = read_string("game");
  const auto rendezvous_address = read_string("rendezvous_addr");
  const auto rendezvous_token = read_string("rendezvous_token");
  const auto brawl_iso_path = read_string("brawl_iso_path");
  const auto project_plus_sd_path = read_string("project_plus_sd_path");
  const auto custom_sd_card_path = read_string("sd_card_path");
  const auto custom_game_path = read_string("game_path");
  const auto base_disc_path = read_string("base_disc_path");
  const auto replay_game_name = read_string("replay_game_name");
  const auto custom_game_id = read_string("game_id");
  const auto status_path = read_string("status_path");
  const auto mode = read_string("mode");
  const auto replay_path = read_string("replay_path");
  const auto replay_output_path = read_string("replay_output_path");
  const auto replay_input_path = read_string("replay_input_path");
  const auto gecko_codes_path = read_string("gecko_codes_path");
  const auto wii_save_data_bin_path = read_string("wii_save_data_bin_path");
  const auto replay_controller_tag = read_string("controller_tag");
  const auto replay_controller_profile = read_string("controller_profile");
  const auto local_controller_type = read_string("controller_type");
  const auto session_fingerprint = read_string("session_fingerprint");
  const auto gamecube_memory_card_path = read_string("gamecube_memory_card_path");
  const auto wii_nand_path = read_string("wii_nand_path");

  const auto save_replays_it = ticket.find("save_replays");
  const auto start_fullscreen_it = ticket.find("start_fullscreen");
  const auto disable_project_plus_music_it = ticket.find("disable_project_plus_music");
  const bool save_replays = save_replays_it != ticket.end() && save_replays_it->second.is<bool>() &&
                            save_replays_it->second.get<bool>();
  const bool start_fullscreen = start_fullscreen_it != ticket.end() &&
                                start_fullscreen_it->second.is<bool>() &&
                                start_fullscreen_it->second.get<bool>();
  const bool disable_project_plus_music = disable_project_plus_music_it != ticket.end() &&
                                          disable_project_plus_music_it->second.is<bool>() &&
                                          disable_project_plus_music_it->second.get<bool>();
  Config::SetCurrent(Config::MAIN_SAVE_NETPLAY_REPLAYS, save_replays);
  Config::SetCurrent(Config::MAIN_FULLSCREEN, start_fullscreen);
  // Networked/replay sessions must start from the same save and never write it back. Offline Play
  // is a local session on the player's own save, which stays writable like an ordinary launch.
  Config::SetCurrent(Config::NETPLAY_SAVEDATA_WRITE, mode && *mode == "offline");
  if (gamecube_memory_card_path && !gamecube_memory_card_path->empty())
    Config::SetCurrent(Config::MAIN_MEMCARD_A_PATH, *gamecube_memory_card_path);
  if (wii_nand_path && !wii_nand_path->empty())
  {
    Config::SetCurrent(Config::MAIN_FS_PATH, *wii_nand_path);
    File::SetUserPath(D_WIIROOT_IDX, *wii_nand_path);
  }

  const auto aspect_ratio_it = ticket.find("aspect_ratio");
  const auto video_backend = read_string("video_backend");
  const auto internal_resolution_it = ticket.find("internal_resolution");
  const bool has_aspect_ratio =
      aspect_ratio_it != ticket.end() && aspect_ratio_it->second.is<double>();
  const bool has_internal_resolution =
      internal_resolution_it != ticket.end() && internal_resolution_it->second.is<double>();
  const double aspect_ratio = has_aspect_ratio ?
                                  aspect_ratio_it->second.get<double>() :
                                  static_cast<double>(Config::Get(Config::GFX_ASPECT_RATIO));
  const double internal_resolution = has_internal_resolution ?
                                         internal_resolution_it->second.get<double>() :
                                         static_cast<double>(Config::Get(Config::GFX_EFB_SCALE));
  const std::string selected_video_backend =
      video_backend.value_or(Config::Get(Config::MAIN_GFX_BACKEND));
  if ((aspect_ratio_it != ticket.end() && !has_aspect_ratio) ||
      (internal_resolution_it != ticket.end() && !has_internal_resolution))
  {
    FailManagedSession("The managed graphics settings are invalid");
    return;
  }

  if (aspect_ratio < 0.0 || aspect_ratio > 5.0 || internal_resolution < 1.0 ||
      internal_resolution > 12.0 ||
      (selected_video_backend != "D3D" && selected_video_backend != "D3D12" &&
       selected_video_backend != "Vulkan" && selected_video_backend != "OGL"))
  {
    FailManagedSession("The managed graphics settings are invalid");
    return;
  }

  m_managed_session->aspect_ratio = static_cast<u32>(aspect_ratio);
  m_managed_session->video_backend = selected_video_backend;
  m_managed_session->internal_resolution = static_cast<u32>(internal_resolution);
  Config::SetCurrent(Config::GFX_ASPECT_RATIO,
                     static_cast<AspectMode>(m_managed_session->aspect_ratio));
  Config::SetCurrent(Config::MAIN_GFX_BACKEND, m_managed_session->video_backend);
  Config::SetCurrent(Config::GFX_EFB_SCALE,
                     static_cast<int>(m_managed_session->internal_resolution));
  NOTICE_LOG_FMT(NETPLAY,
                 "Managed launch graphics: backend={} internal_resolution={} aspect_ratio={}",
                 m_managed_session->video_backend, m_managed_session->internal_resolution,
                 m_managed_session->aspect_ratio);

  NOTICE_LOG_FMT(NETPLAY,
                 "Managed launch: ticket parsed (mode='{}', game='{}', match_id={}, player_id={}, "
                 "rendezvous_addr={}, rendezvous_token={}, status_path={}, fields={})",
                 mode.value_or("match"), game.value_or("<missing>"), match_id.has_value(),
                 player_id.has_value(), rendezvous_address.has_value(),
                 rendezvous_token.has_value(), status_path.has_value(), ticket.size());

  const auto prepare_replay_game_config =
      [this, &gecko_codes_path, &wii_save_data_bin_path](const std::string& disc_path) -> bool {
    if (gecko_codes_path && !LoadManagedGeckoCodes(*gecko_codes_path))
    {
      FailManagedSession("The configured replay Gecko codes could not be loaded");
      return false;
    }
    if (!wii_save_data_bin_path || wii_save_data_bin_path->empty())
      return true;

    const UICommon::GameFile disc(disc_path);
    if (!disc.IsValid() || disc.GetTitleID() == 0 ||
        WiiSave::ImportForNetplay(*wii_save_data_bin_path, disc.GetTitleID()) !=
            WiiSave::CopyResult(0))
    {
      FailManagedSession(
          "The configured replay Wii data.bin save is invalid or belongs to another game");
      return false;
    }
    return true;
  };

  if (mode == "offline")
  {
    if (match_id)
      m_managed_session->match_id = *match_id;
    if (status_path)
      m_managed_session->status_path = *status_path;
    const auto game_revision_it = ticket.find("game_revision");
    if (!match_id || !game || !status_path || !custom_game_path || custom_game_path->empty() ||
        !custom_game_id || custom_game_id->empty() || game_revision_it == ticket.end() ||
        !game_revision_it->second.is<double>() || !local_controller_type)
    {
      FailManagedSession("The offline launch ticket is incomplete");
      return;
    }

    const u16 expected_revision = static_cast<u16>(game_revision_it->second.get<double>());
    const UICommon::GameFile selected_game(*custom_game_path);
    if (!selected_game.IsValid() || selected_game.GetGameID() != *custom_game_id ||
        selected_game.GetRevision() != expected_revision)
    {
      FailManagedSession("The selected offline game does not match its game ID and revision");
      return;
    }

    std::string disc_path = *custom_game_path;
    if (base_disc_path && !base_disc_path->empty())
    {
      const UICommon::GameFile base_disc(*base_disc_path);
      if (!base_disc.IsValid())
      {
        FailManagedSession("The configured base disc is missing or invalid");
        return;
      }
      disc_path = *base_disc_path;
      SetManagedDefaultIso(disc_path);
    }
    else if (selected_game.GetPlatform() == DiscIO::Platform::WiiDisc ||
             selected_game.GetPlatform() == DiscIO::Platform::GameCubeDisc)
    {
      SetManagedDefaultIso(disc_path);
    }

    const std::optional<std::string> offline_sd =
        custom_sd_card_path && !custom_sd_card_path->empty() ? custom_sd_card_path : std::nullopt;
    if (offline_sd && !File::Exists(*offline_sd))
    {
      FailManagedSession("The configured SD card is missing");
      return;
    }
    Config::SetCurrent(Config::MAIN_WII_SD_CARD, offline_sd.has_value());
    Config::SetCurrent(Config::MAIN_WII_SD_CARD_ENABLE_FOLDER_SYNC, false);
    Config::SetCurrent(Config::MAIN_ALLOW_SD_WRITES, false);
    Config::SetCurrent(Config::MAIN_WII_SD_CARD_IMAGE_PATH, offline_sd.value_or(""));
    Config::SetCurrent(Config::NETPLAY_BRAWL_MUSIC_OFF, disable_project_plus_music);
    File::SetUserPath(F_WIISDCARDIMAGE_IDX, offline_sd.value_or(""));
    // Rush Frame Presentation trades frame pacing for latency, which only helps a netplay session.
    // Offline play has no Gekko session either, so its input reaches the game with no delay.
    Config::SetCurrent(Config::MAIN_RUSH_FRAME_PRESENTATION, false);

    const bool use_wiimote = *local_controller_type == "wiimote";
    const SerialInterface::SIDevices configured_gamecube =
        Config::Get(Config::GetInfoForSIDevice(0));
    const SerialInterface::SIDevices local_gamecube =
        SerialInterface::SIDevice_IsGCController(configured_gamecube) ?
            configured_gamecube :
            SerialInterface::SIDEVICE_GC_CONTROLLER;
    // Port 1 takes the player's chosen controller type. Ports 2-4 keep their configured devices
    // (the GameCube adapter by default), so local multiplayer works offline.
    Config::SetCurrent(Config::GetInfoForSIDevice(0),
                       use_wiimote ? SerialInterface::SIDEVICE_NONE : local_gamecube);
    Config::SetCurrent(Config::GetInfoForWiimoteSource(0),
                       use_wiimote ? WiimoteSource::Emulated : WiimoteSource::None);
    NOTICE_LOG_FMT(NETPLAY, "Managed offline: mapped {} to local port 1; ports 2-4 as configured",
                   use_wiimote ? "emulated Wii Remote" : "GameCube controller");

    if (gecko_codes_path && !LoadManagedGeckoCodes(*gecko_codes_path))
    {
      FailManagedSession("The configured Gecko codes could not be loaded");
      return;
    }

    const UICommon::GameFile disc(disc_path);
    if (wii_save_data_bin_path && !wii_save_data_bin_path->empty() &&
        (!disc.IsValid() || disc.GetTitleID() == 0 ||
         WiiSave::ImportForNetplay(*wii_save_data_bin_path, disc.GetTitleID()) !=
             WiiSave::CopyResult(0)))
    {
      FailManagedSession("The configured Wii data.bin save is invalid or belongs to another game");
      return;
    }

    auto boot_session_data = std::make_unique<BootSessionData>();
    if (replay_controller_tag && replay_controller_profile && !replay_controller_tag->empty())
    {
      const auto profile =
          Rollback::ParseBrawlControllerProfile(*replay_controller_tag, *replay_controller_profile);
      if (!profile)
      {
        FailManagedSession("The offline controller profile is invalid");
        return;
      }
      boot_session_data->SetBrawlControllerProfiles({*profile});
    }
    if (disc.IsValid() && disc.GetTitleID() != 0 &&
        (disc.GetPlatform() == DiscIO::Platform::WiiDisc ||
         disc.GetPlatform() == DiscIO::Platform::WiiWAD))
    {
      boot_session_data->SetWiiSyncData(nullptr, {disc.GetTitleID()}, "", [] {});
    }
    ReportManagedStatus("preparing");
    StartGame(*custom_game_path, ScanForSecondDisc::No, std::move(boot_session_data));
    return;
  }

  if (mode == "netplay_replay")
  {
    if (match_id)
      m_managed_session->match_id = *match_id;
    if (status_path)
      m_managed_session->status_path = *status_path;
    if (!match_id || !game || !status_path || !replay_path || !File::Exists(*replay_path) ||
        !Rollback::LoadNetplayReplay(*replay_path))
    {
      FailManagedSession("The Netplay Replay is invalid");
      return;
    }

    std::string launch_path;
    std::optional<std::string> sd_card_path;
    // Game-config tickets name the boot file and base disc explicitly. Tickets without a boot file
    // use the built-in Brawl and Project+ selection below.
    const bool config_driven = custom_game_path && !custom_game_path->empty();
    const bool has_base_disc = config_driven && base_disc_path && !base_disc_path->empty();
    if (config_driven)
    {
      if (!File::Exists(*custom_game_path) || (has_base_disc && !File::Exists(*base_disc_path)))
      {
        Rollback::StopNetplayReplay();
        FailManagedSession("The configured replay game files are missing");
        return;
      }
      launch_path = *custom_game_path;
      if (has_base_disc)
      {
        SetManagedDefaultIso(*base_disc_path);
        // A launcher chain-loads its base disc. A replay recorded after that hand-off starts from
        // the disc itself; the first three ID characters identify the title in any region.
        const UICommon::GameFile base_disc(*base_disc_path);
        const std::string& recorded_game_id = Rollback::GetNetplayReplayGameID();
        if (base_disc.IsValid() && base_disc.GetGameID().size() >= 3 &&
            recorded_game_id.rfind(base_disc.GetGameID().substr(0, 3), 0) == 0)
        {
          launch_path = *base_disc_path;
        }
      }
      if (custom_sd_card_path && !custom_sd_card_path->empty())
      {
        if (!File::Exists(*custom_sd_card_path))
        {
          Rollback::StopNetplayReplay();
          FailManagedSession("The configured replay SD card is missing");
          return;
        }
        sd_card_path = *custom_sd_card_path;
      }
    }
    else if (*game == "Project+" || *game == "project-plus")
    {
      if (!brawl_iso_path || !project_plus_sd_path || !File::Exists(*project_plus_sd_path))
      {
        Rollback::StopNetplayReplay();
        FailManagedSession("The configured Project+ files are missing");
        return;
      }
      SetManagedDefaultIso(*brawl_iso_path);
      sd_card_path = *project_plus_sd_path;
      launch_path =
          Rollback::GetNetplayReplayGameID().rfind("RSB", 0) == 0 ?
              *brawl_iso_path :
              File::GetUserPath(D_USER_IDX) + "Launcher" DIR_SEP "Project+ Netplay Launcher.dol";
    }
    else if (*game == "Brawl" || *game == "brawl")
    {
      if (!brawl_iso_path)
      {
        Rollback::StopNetplayReplay();
        FailManagedSession("The configured Brawl ISO is missing");
        return;
      }
      launch_path = *brawl_iso_path;
      SetManagedDefaultIso(*brawl_iso_path);
    }
    else
    {
      Rollback::StopNetplayReplay();
      FailManagedSession("The Netplay Replay game is unavailable");
      return;
    }

    Config::SetCurrent(Config::MAIN_WII_SD_CARD, sd_card_path.has_value());
    Config::SetCurrent(Config::MAIN_WII_SD_CARD_ENABLE_FOLDER_SYNC, false);
    Config::SetCurrent(Config::MAIN_ALLOW_SD_WRITES, false);
    Config::SetCurrent(Config::MAIN_WII_SD_CARD_IMAGE_PATH, sd_card_path.value_or(""));
    File::SetUserPath(F_WIISDCARDIMAGE_IDX, sd_card_path.value_or(""));
    const int replay_players = Rollback::GetNetplayReplayPlayerCount();
    const std::vector<Rollback::ControllerType> replay_controller_types =
        Rollback::GetNetplayReplayControllerTypes();
    for (int port = 0; port < SerialInterface::MAX_SI_CHANNELS; ++port)
    {
      const bool has_player =
          port < replay_players && port < static_cast<int>(replay_controller_types.size());
      const bool is_gamecube =
          has_player && replay_controller_types[port] == Rollback::ControllerType::GameCube;
      const bool is_wiimote =
          has_player && replay_controller_types[port] == Rollback::ControllerType::Wiimote;
      Config::SetCurrent(Config::GetInfoForSIDevice(port),
                         is_gamecube ? SerialInterface::SIDEVICE_GC_CONTROLLER :
                                       SerialInterface::SIDEVICE_NONE);
      Config::SetCurrent(Config::GetInfoForWiimoteSource(port),
                         is_wiimote ? WiimoteSource::Emulated : WiimoteSource::None);
    }
    Rollback::ApplySessionEmulationSettingsToCurrentRun();
    if (!Rollback::StartNetplayReplaySession(disable_project_plus_music))
    {
      Rollback::StopNetplayReplay();
      FailManagedSession("The Netplay Replay session could not be started");
      return;
    }
    auto boot_session_data = std::make_unique<BootSessionData>();
    boot_session_data->SetNetplayReplay(true);
    boot_session_data->SetBrawlControllerProfiles(
        Rollback::GetNetplayReplayBrawlControllerProfiles());
    // Recreate the normal NetPlay save initialization for the selected Wii disc. Leaving this list
    // empty makes replay playback boot from a different temporary NAND than the session that
    // recorded it (for example, Brawl takes a different banner/save-loading path).
    std::vector<u64> replay_wii_titles;
    const std::string& replay_disc_path =
        has_base_disc ? *base_disc_path :
        (!config_driven &&
         (*game == "Project+" || *game == "project-plus" || *game == "Brawl" || *game == "brawl")) ?
                        *brawl_iso_path :
                        launch_path;
    const UICommon::GameFile replay_game(replay_disc_path);
    if (!prepare_replay_game_config(replay_disc_path))
    {
      Rollback::StopNetplayReplay();
      return;
    }
    if (replay_game.IsValid() && replay_game.GetTitleID() != 0 &&
        (replay_game.GetPlatform() == DiscIO::Platform::WiiDisc ||
         replay_game.GetPlatform() == DiscIO::Platform::WiiWAD))
    {
      replay_wii_titles.push_back(replay_game.GetTitleID());
      INFO_LOG_FMT(NETPLAY, "Netplay Replay: initializing Wii save for title {:016x}",
                   replay_game.GetTitleID());
    }
    boot_session_data->SetWiiSyncData(nullptr, std::move(replay_wii_titles), "", [] {});
    ReportManagedStatus("preparing");
    StartGame(launch_path, ScanForSecondDisc::No, std::move(boot_session_data));
    return;
  }

  if (mode == "replay")
  {
    if (match_id)
      m_managed_session->match_id = *match_id;
    if (status_path)
      m_managed_session->status_path = *status_path;
    if (!match_id || !game || !status_path || !replay_path || !File::Exists(*replay_path))
    {
      FailManagedSession("The replay launch ticket is incomplete");
      return;
    }

    const bool config_driven = custom_game_path && !custom_game_path->empty();
    const bool has_base_disc = base_disc_path && !base_disc_path->empty();
    const std::string disc_path = has_base_disc ? *base_disc_path : brawl_iso_path.value_or("");
    const UICommon::GameFile brawl_iso(disc_path);
    const std::string& brawl_game_id = brawl_iso.GetGameID();
    if (!brawl_iso.IsValid() || (brawl_game_id != "RSBE01" && brawl_game_id != "RSBP01" &&
                                 brawl_game_id != "RSBJ01" && brawl_game_id != "RSBK01"))
    {
      FailManagedSession("The selected Brawl ISO is invalid");
      return;
    }

    std::string launch_path = disc_path;
    std::optional<std::string> sd_card_path;
    const bool project_plus = *game == "project-plus" || *game == "Project+" ||
                              replay_game_name.value_or("") == "Project+";
    if (config_driven)
    {
      if (!File::Exists(*custom_game_path))
      {
        FailManagedSession("The configured replay launcher is missing");
        return;
      }
      launch_path = *custom_game_path;
      if (*game == "project-plus")
      {
        launch_path =
            File::GetUserPath(D_USER_IDX) + "Launcher" DIR_SEP "Project+ Offline Launcher.dol";
      }
      else if (*game == "brawl")
      {
        launch_path =
            File::GetUserPath(D_USER_IDX) + "Launcher" DIR_SEP "vBrawl Netplay Launcher.dol";
      }
      if (!File::Exists(launch_path))
      {
        FailManagedSession("The configured replay launcher is missing");
        return;
      }
      if (custom_sd_card_path && !custom_sd_card_path->empty())
      {
        if (!File::Exists(*custom_sd_card_path))
        {
          FailManagedSession("The configured replay SD card is missing");
          return;
        }
        sd_card_path = *custom_sd_card_path;
      }
    }
    else if (project_plus)
    {
      if (!project_plus_sd_path || !File::Exists(*project_plus_sd_path))
      {
        FailManagedSession("The selected Project+ SD card is missing");
        return;
      }
      launch_path =
          File::GetUserPath(D_USER_IDX) + "Launcher" DIR_SEP "Project+ Offline Launcher.dol";
      sd_card_path = *project_plus_sd_path;
    }
    else if (*game != "Brawl" && *game != "brawl")
    {
      FailManagedSession("The replay game is unsupported");
      return;
    }

    if (!prepare_replay_game_config(disc_path))
      return;

    SetManagedDefaultIso(disc_path);
    Config::SetCurrent(Config::MAIN_WII_SD_CARD, sd_card_path.has_value());
    Config::SetCurrent(Config::MAIN_WII_SD_CARD_ENABLE_FOLDER_SYNC, false);
    Config::SetCurrent(Config::MAIN_ALLOW_SD_WRITES, false);
    Config::SetCurrent(Config::MAIN_WII_SD_CARD_IMAGE_PATH, sd_card_path.value_or(""));
    Config::SetCurrent(Config::MAIN_REPLAY_PLAYBACK_FILE, *replay_path);
    Config::SetCurrent(Config::MAIN_REPLAY_PLAYBACK_PROJECT_PLUS, project_plus);
    Config::SetCurrent(Config::NETPLAY_BRAWL_MUSIC_OFF, disable_project_plus_music);
    File::SetUserPath(F_WIISDCARDIMAGE_IDX, sd_card_path.value_or(""));
    // Managed multiplayer installations may intentionally leave every emulated SI port disabled
    // because Gekko samples the local controller independently of the in-game seat. Native replay
    // playback has no Gekko session, so it needs a real local port-one SI device for both the
    // automatic Z/A menu sequence and the user's live inputs. This current-run override is cleared
    // at shutdown and never changes Dolphin.ini.
    const SerialInterface::SIDevices replay_si_device = Config::Get(Config::GetInfoForSIDevice(0));
    if (!SerialInterface::SIDevice_IsGCController(replay_si_device))
    {
      Config::SetCurrent(Config::GetInfoForSIDevice(0), SerialInterface::SIDEVICE_WIIU_ADAPTER);
      NOTICE_LOG_FMT(NETPLAY,
                     "Managed native replay: temporarily attached local GameCube port 1 "
                     "to the adapter (configured SI device={})",
                     static_cast<int>(replay_si_device));
    }
    auto boot_session_data = std::make_unique<BootSessionData>();
    boot_session_data->SetBrawlReplay(*replay_path);
    std::vector<Rollback::BrawlControllerProfile> replay_profiles;
    if (replay_controller_tag && replay_controller_profile && !replay_controller_tag->empty())
    {
      const auto profile =
          Rollback::ParseBrawlControllerProfile(*replay_controller_tag, *replay_controller_profile);
      if (!profile)
      {
        FailManagedSession("The replay controller profile is invalid");
        return;
      }
      replay_profiles.push_back(*profile);
    }
    boot_session_data->SetBrawlControllerProfiles(std::move(replay_profiles));
    boot_session_data->SetWiiSyncData(nullptr, {brawl_iso.GetTitleID()}, "", [] {});
    ReportManagedStatus("preparing");
    StartGame(launch_path, ScanForSecondDisc::No, std::move(boot_session_data));
    return;
  }

  const auto seat_it = ticket.find("seat");
  const auto players_it = ticket.find("players");
  const auto game_revision_it = ticket.find("game_revision");
  const auto game_platform_it = ticket.find("game_platform");
  if (match_id)
    m_managed_session->match_id = *match_id;
  if (status_path)
    m_managed_session->status_path = *status_path;
  if (!match_id || !player_id || !game || !rendezvous_address || !rendezvous_token ||
      !status_path || seat_it == ticket.end() || !seat_it->second.is<double>() ||
      players_it == ticket.end() || !players_it->second.is<picojson::array>())
  {
    ERROR_LOG_FMT(
        NETPLAY,
        "Managed launch: incomplete matchmaking ticket (match_id={}, player_id={}, game={}, "
        "rendezvous_addr={}, rendezvous_token={}, status_path={}, seat={}, players={})",
        match_id.has_value(), player_id.has_value(), game.has_value(),
        rendezvous_address.has_value(), rendezvous_token.has_value(), status_path.has_value(),
        seat_it != ticket.end() && seat_it->second.is<double>(),
        players_it != ticket.end() && players_it->second.is<picojson::array>());
    FailManagedSession("The matchmaking ticket is incomplete");
    m_managed_session.reset();
    return;
  }

  m_managed_session->match_id = *match_id;
  m_managed_session->player_id = *player_id;
  m_managed_session->game = *game;
  m_managed_session->rendezvous_address = *rendezvous_address;
  m_managed_session->rendezvous_token = *rendezvous_token;
  m_managed_session->session_fingerprint = session_fingerprint.value_or("");
  m_managed_session->brawl_iso_path = brawl_iso_path.value_or("");
  m_managed_session->project_plus_sd_path = project_plus_sd_path.value_or("");
  m_managed_session->sd_card_path = custom_sd_card_path.value_or("");
  m_managed_session->game_path = custom_game_path.value_or("");
  m_managed_session->base_disc_path = base_disc_path.value_or("");
  m_managed_session->replay_game_name = replay_game_name.value_or("");
  m_managed_session->game_id = custom_game_id.value_or("");
  if (game_revision_it != ticket.end() && game_revision_it->second.is<double>())
    m_managed_session->game_revision = static_cast<u16>(game_revision_it->second.get<double>());
  if (game_platform_it != ticket.end() && game_platform_it->second.is<double>())
    m_managed_session->game_platform = static_cast<u8>(game_platform_it->second.get<double>());
  m_managed_session->status_path = *status_path;
  m_managed_session->replay_output_path = replay_output_path.value_or("");
  m_managed_session->replay_input_path = replay_input_path.value_or("");
  m_managed_session->seat = static_cast<int>(seat_it->second.get<double>());
  m_managed_session->player_count =
      static_cast<int>(players_it->second.get<picojson::array>().size());
  m_managed_session->player_ids.resize(static_cast<size_t>(m_managed_session->player_count) + 1);
  m_managed_session->player_names.resize(static_cast<size_t>(m_managed_session->player_count) + 1);
  m_managed_session->controller_types.resize(static_cast<size_t>(m_managed_session->player_count) +
                                                 1,
                                             static_cast<u8>(Rollback::ControllerType::GameCube));
  m_managed_session->controller_tags.resize(static_cast<size_t>(m_managed_session->player_count) +
                                            1);
  m_managed_session->controller_profiles.resize(
      static_cast<size_t>(m_managed_session->player_count) + 1);
  const auto test_solo_it = ticket.find("test_solo");
  m_managed_session->test_solo = test_solo_it != ticket.end() && test_solo_it->second.is<bool>() &&
                                 test_solo_it->second.get<bool>();
  const auto stress_test_it = ticket.find("stress_test");
  m_managed_session->stress_test = stress_test_it != ticket.end() &&
                                   stress_test_it->second.is<bool>() &&
                                   stress_test_it->second.get<bool>();
  const auto simulate_remote_p2_it = ticket.find("simulate_remote_p2");
  m_managed_session->simulate_remote_p2 = simulate_remote_p2_it != ticket.end() &&
                                          simulate_remote_p2_it->second.is<bool>() &&
                                          simulate_remote_p2_it->second.get<bool>();
  const auto enable_random_inputs_it = ticket.find("enable_random_inputs");
  m_managed_session->enable_random_inputs = enable_random_inputs_it != ticket.end() &&
                                            enable_random_inputs_it->second.is<bool>() &&
                                            enable_random_inputs_it->second.get<bool>();
  m_managed_session->disable_project_plus_music = disable_project_plus_music;
  const auto native_stress_it = ticket.find("native_stress");
  m_managed_session->native_stress = native_stress_it != ticket.end() &&
                                     native_stress_it->second.is<bool>() &&
                                     native_stress_it->second.get<bool>();
  const auto stress_interval_it = ticket.find("stress_interval");
  if (stress_interval_it != ticket.end() && stress_interval_it->second.is<double>())
  {
    const double interval = stress_interval_it->second.get<double>();
    if (interval >= 1.0 && interval <= 600.0)
      m_managed_session->stress_interval = static_cast<u32>(interval);
  }
  const auto rollback_frames_it = ticket.find("rollback_window_override");
  if (rollback_frames_it != ticket.end() && rollback_frames_it->second.is<double>())
  {
    const double frames = rollback_frames_it->second.get<double>();
    if (frames >= 1.0 && frames <= 10.0)
      m_managed_session->rollback_window_override = static_cast<u32>(frames);
  }
  const auto frame_boundary_it = ticket.find("frame_boundary");
  if (frame_boundary_it != ticket.end() && frame_boundary_it->second.is<double>())
  {
    const double boundary = frame_boundary_it->second.get<double>();
    if (boundary >= 0.0 && boundary <= 5.0)
      m_managed_session->frame_boundary = static_cast<u32>(boundary);
  }
  const auto gecko_codes_path_it = ticket.find("gecko_codes_path");
  if (gecko_codes_path_it != ticket.end() && gecko_codes_path_it->second.is<std::string>())
    m_managed_session->gecko_codes_path = gecko_codes_path_it->second.get<std::string>();
  const auto wii_save_data_bin_path_it = ticket.find("wii_save_data_bin_path");
  if (wii_save_data_bin_path_it != ticket.end() &&
      wii_save_data_bin_path_it->second.is<std::string>())
  {
    m_managed_session->wii_save_data_bin_path =
        wii_save_data_bin_path_it->second.get<std::string>();
  }
  const auto full_scan_it = ticket.find("full_scan_benchmark");
  m_managed_session->full_scan_benchmark = full_scan_it != ticket.end() &&
                                           full_scan_it->second.is<bool>() &&
                                           full_scan_it->second.get<bool>();
  const auto full_scan_keep_tracking_it = ticket.find("full_scan_keep_tracking");
  m_managed_session->full_scan_keep_tracking = full_scan_keep_tracking_it != ticket.end() &&
                                               full_scan_keep_tracking_it->second.is<bool>() &&
                                               full_scan_keep_tracking_it->second.get<bool>();
  const auto parallel_dirty_compare_it = ticket.find("parallel_dirty_compare");
  m_managed_session->parallel_dirty_compare = parallel_dirty_compare_it == ticket.end() ||
                                              !parallel_dirty_compare_it->second.is<bool>() ||
                                              parallel_dirty_compare_it->second.get<bool>();
  const auto tracked_bitmap_clear_it = ticket.find("tracked_bitmap_clear");
  m_managed_session->tracked_bitmap_clear = tracked_bitmap_clear_it == ticket.end() ||
                                            !tracked_bitmap_clear_it->second.is<bool>() ||
                                            tracked_bitmap_clear_it->second.get<bool>();
  const auto input_delay_it = ticket.find("input_delay_override");
  if (input_delay_it != ticket.end() && input_delay_it->second.is<double>())
  {
    const double input_delay = input_delay_it->second.get<double>();
    if (input_delay >= 0.0 && input_delay <= 60.0)
    {
      m_managed_session->input_delay_override = static_cast<u32>(input_delay);
      Config::SetCurrent(Config::NETPLAY_ROLLBACK_INPUT_DELAY,
                         *m_managed_session->input_delay_override);
    }
  }
  const auto input_delay_mode_it = ticket.find("input_delay_mode");
  if (input_delay_mode_it != ticket.end() && input_delay_mode_it->second.is<std::string>())
  {
    const std::string& delay_mode = input_delay_mode_it->second.get<std::string>();
    if (delay_mode == "normal")
    {
      m_managed_session->input_delay_mode = delay_mode;
      m_managed_session->input_delay_reduction = 3;
    }
    else if (delay_mode == "aggressive")
    {
      m_managed_session->input_delay_mode = delay_mode;
      m_managed_session->input_delay_reduction = 4;
    }
  }
  const auto compare_ram_it = ticket.find("compare_confirmed_ram");
  m_managed_session->compare_confirmed_ram = compare_ram_it != ticket.end() &&
                                             compare_ram_it->second.is<bool>() &&
                                             compare_ram_it->second.get<bool>();
  const auto realtime_desync_it = ticket.find("realtime_desync_check");
  const bool ticket_realtime_desync_check =
      realtime_desync_it != ticket.end() && realtime_desync_it->second.is<bool>() &&
      realtime_desync_it->second.get<bool>();
  m_managed_session->realtime_desync_check = ticket_realtime_desync_check;
  const auto remote_ram_match_it = ticket.find("remote_ram_match");
  m_managed_session->remote_ram_match = remote_ram_match_it != ticket.end() &&
                                        remote_ram_match_it->second.is<bool>() &&
                                        remote_ram_match_it->second.get<bool>();
  const auto compare_video_it = ticket.find("compare_confirmed_video");
  m_managed_session->compare_confirmed_video = compare_video_it != ticket.end() &&
                                               compare_video_it->second.is<bool>() &&
                                               compare_video_it->second.get<bool>();
  const auto stop_ram_compare_it = ticket.find("stop_ram_compare_on_mismatch");
  m_managed_session->stop_ram_compare_on_mismatch = stop_ram_compare_it != ticket.end() &&
                                                    stop_ram_compare_it->second.is<bool>() &&
                                                    stop_ram_compare_it->second.get<bool>();
  const auto deep_logging_it = ticket.find("enable_deep_logging");
  m_managed_session->deep_logging = deep_logging_it != ticket.end() &&
                                    deep_logging_it->second.is<bool>() &&
                                    deep_logging_it->second.get<bool>();
  const auto netplay_replays_it = ticket.find("enable_netplay_replays");
  m_managed_session->enable_netplay_replays = netplay_replays_it != ticket.end() &&
                                              netplay_replays_it->second.is<bool>() &&
                                              netplay_replays_it->second.get<bool>();
  const auto coarse_fifo_it = ticket.find("coarse_fifo_timing");
  m_managed_session->coarse_fifo_timing = coarse_fifo_it != ticket.end() &&
                                          coarse_fifo_it->second.is<bool>() &&
                                          coarse_fifo_it->second.get<bool>();
  const auto unthrottled_test_it = ticket.find("unthrottled_test");
  m_managed_session->unthrottled_test = unthrottled_test_it != ticket.end() &&
                                         unthrottled_test_it->second.is<bool>() &&
                                         unthrottled_test_it->second.get<bool>();
  const auto late_vi_guard_it = ticket.find("late_vi_guard");
  m_managed_session->late_vi_guard = late_vi_guard_it == ticket.end() ||
                                     !late_vi_guard_it->second.is<bool>() ||
                                     late_vi_guard_it->second.get<bool>();
  if (m_managed_session->stress_test)
  {
    INFO_LOG_FMT(NETPLAY, "Managed launch ticket enabled rollback stress diagnostics");
  }
  for (const picojson::value& player_value : players_it->second.get<picojson::array>())
  {
    if (!player_value.is<picojson::object>())
      continue;
    const picojson::object& player = player_value.get<picojson::object>();
    const auto id = player.find("player_id");
    const auto name = player.find("display_name");
    const auto roster_seat = player.find("seat");
    const auto controller_type = player.find("controller_type");
    const auto controller_tag = player.find("controller_tag");
    const auto controller_profile = player.find("controller_profile");
    if (id == player.end() || !id->second.is<std::string>() || roster_seat == player.end() ||
        !roster_seat->second.is<double>())
    {
      continue;
    }
    const int parsed_seat = static_cast<int>(roster_seat->second.get<double>());
    if (parsed_seat >= 1 && parsed_seat <= m_managed_session->player_count)
    {
      m_managed_session->player_ids[parsed_seat] = id->second.get<std::string>();
      if (name != player.end() && name->second.is<std::string>())
        m_managed_session->player_names[parsed_seat] = name->second.get<std::string>();
      if (controller_type != player.end() && controller_type->second.is<std::string>())
      {
        const std::string& value = controller_type->second.get<std::string>();
        if (value == "wiimote")
        {
          m_managed_session->controller_types[parsed_seat] =
              static_cast<u8>(Rollback::ControllerType::Wiimote);
        }
        else if (value != "gamecube")
        {
          FailManagedSession("The matchmaking ticket contains an invalid controller type");
          m_managed_session.reset();
          return;
        }
      }
      const std::string tag =
          controller_tag != player.end() && controller_tag->second.is<std::string>() ?
              controller_tag->second.get<std::string>() :
              std::string{};
      const std::string profile =
          controller_profile != player.end() && controller_profile->second.is<std::string>() ?
              controller_profile->second.get<std::string>() :
              std::string{};
      if (!Rollback::ParseBrawlControllerProfile(tag, profile))
      {
        FailManagedSession("The matchmaking ticket contains an invalid controller profile");
        m_managed_session.reset();
        return;
      }
      m_managed_session->controller_tags[parsed_seat] = tag;
      m_managed_session->controller_profiles[parsed_seat] = profile;
    }
    if (id != player.end() && id->second.is<std::string>() &&
        id->second.get<std::string>() == *player_id && name != player.end() &&
        name->second.is<std::string>())
    {
      m_managed_session->display_name = name->second.get<std::string>();
    }
  }

  std::string players_formatted;
  for (size_t s = 1; s <= static_cast<size_t>(m_managed_session->player_count); ++s)
  {
    const std::string& p_name = m_managed_session->player_names[s].empty() ?
                                    m_managed_session->player_ids[s] :
                                    m_managed_session->player_names[s];
    if (!p_name.empty())
    {
      if (!players_formatted.empty())
        players_formatted += "_vs_";
      players_formatted += p_name;
    }
  }
  Config::SetCurrent(Config::MAIN_NETPLAY_REPLAY_PLAYERS, players_formatted);
  Config::SetCurrent(Config::MAIN_NETPLAY_REPLAY_DIRECTORY, replay_output_path.value_or(""));

  const bool valid_player_count =
      m_managed_session->player_count >= 1 && m_managed_session->player_count <= 4 &&
      m_managed_session->seat >= 1 && m_managed_session->seat <= m_managed_session->player_count;
  const bool ticket_solo_matches_roster =
      m_managed_session->test_solo == (m_managed_session->player_count == 1);
  const bool complete_roster =
      std::all_of(m_managed_session->player_ids.begin() + 1, m_managed_session->player_ids.end(),
                  [](const std::string& id) { return !id.empty(); });
  if (!valid_player_count || !ticket_solo_matches_roster || !complete_roster ||
      m_managed_session->display_name.empty())
  {
    FailManagedSession("The matchmaking ticket contains an invalid player roster");
    m_managed_session.reset();
    return;
  }
  if ((m_managed_session->simulate_remote_p2 || m_managed_session->native_stress) &&
      (m_managed_session->player_count != 1 || m_managed_session->seat != 1))
  {
    FailManagedSession("Solo rollback diagnostics require a one-player test ticket");
    m_managed_session.reset();
    return;
  }
  if (m_managed_session->native_stress &&
      (!m_managed_session->stress_test || m_managed_session->simulate_remote_p2))
  {
    FailManagedSession("The native rollback stress ticket is inconsistent");
    m_managed_session.reset();
    return;
  }
  if (m_managed_session->stress_test && !m_managed_session->rollback_window_override)
  {
    FailManagedSession("Rollback stress requires an explicit rollback-window override");
    m_managed_session.reset();
    return;
  }

  std::string game_path;
  std::optional<std::string> sd_card_path;
  // Game-config tickets name the boot file, and launchers also name the base disc they chain-load.
  // Tickets without a boot file use the built-in Brawl and Project+ selection below.
  const bool config_driven =
      !m_managed_session->game_path.empty() || m_managed_session->game.rfind("dolphin:", 0) == 0;
  if (config_driven)
  {
    const UICommon::GameFile custom_game(m_managed_session->game_path);
    NOTICE_LOG_FMT(NETPLAY,
                   "Managed launch: game path='{}', exists={}, valid={}, game_id='{}', "
                   "revision={} (expected game_id='{}', revision={}); base disc='{}'",
                   m_managed_session->game_path, File::Exists(m_managed_session->game_path),
                   custom_game.IsValid(), custom_game.GetGameID(), custom_game.GetRevision(),
                   m_managed_session->game_id, m_managed_session->game_revision,
                   m_managed_session->base_disc_path);
    if (!custom_game.IsValid() || custom_game.GetGameID() != m_managed_session->game_id ||
        custom_game.GetRevision() != m_managed_session->game_revision)
    {
      FailManagedSession("The selected game does not match the lobby game ID and revision");
      m_managed_session.reset();
      return;
    }
    if (!m_managed_session->base_disc_path.empty())
    {
      const UICommon::GameFile base_disc(m_managed_session->base_disc_path);
      if (!base_disc.IsValid())
      {
        FailManagedSession("The configured base disc is missing or invalid");
        m_managed_session.reset();
        return;
      }
      SetManagedDefaultIso(m_managed_session->base_disc_path);
    }
    Config::SetCurrent(Config::MAIN_NETPLAY_REPLAY_GAME,
                       !m_managed_session->replay_game_name.empty() ?
                           m_managed_session->replay_game_name :
                           custom_game.GetName(UICommon::GameFile::Variant::LongAndPossiblyCustom));
    game_path = m_managed_session->game_path;
    if (!m_managed_session->sd_card_path.empty())
    {
      if (!File::Exists(m_managed_session->sd_card_path))
      {
        FailManagedSession("The configured SD card is missing");
        m_managed_session.reset();
        return;
      }
      sd_card_path = m_managed_session->sd_card_path;
    }
  }
  else if (m_managed_session->game == "project-plus")
  {
    const UICommon::GameFile brawl_iso(m_managed_session->brawl_iso_path);
    const std::string& brawl_game_id = brawl_iso.GetGameID();
    NOTICE_LOG_FMT(NETPLAY,
                   "Managed launch: Project+ Brawl ISO path='{}', exists={}, valid={}, "
                   "game_id='{}', revision={}",
                   m_managed_session->brawl_iso_path,
                   File::Exists(m_managed_session->brawl_iso_path), brawl_iso.IsValid(),
                   brawl_game_id, brawl_iso.GetRevision());
    if (!brawl_iso.IsValid() || (brawl_game_id != "RSBE01" && brawl_game_id != "RSBP01" &&
                                 brawl_game_id != "RSBJ01" && brawl_game_id != "RSBK01"))
    {
      FailManagedSession("The selected Brawl ISO is invalid");
      m_managed_session.reset();
      return;
    }
    SetManagedDefaultIso(m_managed_session->brawl_iso_path);
    Config::SetCurrent(Config::MAIN_NETPLAY_REPLAY_GAME, "Project+");
    game_path = File::GetUserPath(D_USER_IDX) + "Launcher" DIR_SEP "Project+ Netplay Launcher.dol";
    NOTICE_LOG_FMT(NETPLAY,
                   "Managed launch: Project+ launcher path='{}', exists={}; SD path='{}', "
                   "exists={}",
                   game_path, File::Exists(game_path), m_managed_session->project_plus_sd_path,
                   File::Exists(m_managed_session->project_plus_sd_path));
    if (m_managed_session->project_plus_sd_path.empty() ||
        !File::Exists(m_managed_session->project_plus_sd_path))
    {
      FailManagedSession("The selected Project+ SD card is missing");
      m_managed_session.reset();
      return;
    }
    sd_card_path = m_managed_session->project_plus_sd_path;
  }
  else if (m_managed_session->game == "brawl")
  {
    const UICommon::GameFile brawl_iso(m_managed_session->brawl_iso_path);
    const std::string& brawl_game_id = brawl_iso.GetGameID();
    NOTICE_LOG_FMT(NETPLAY,
                   "Managed launch: Brawl ISO path='{}', exists={}, valid={}, game_id='{}', "
                   "revision={}",
                   m_managed_session->brawl_iso_path,
                   File::Exists(m_managed_session->brawl_iso_path), brawl_iso.IsValid(),
                   brawl_game_id, brawl_iso.GetRevision());
    if (!brawl_iso.IsValid() || (brawl_game_id != "RSBE01" && brawl_game_id != "RSBP01" &&
                                 brawl_game_id != "RSBJ01" && brawl_game_id != "RSBK01"))
    {
      FailManagedSession("The selected Brawl ISO is invalid");
      m_managed_session.reset();
      return;
    }
    SetManagedDefaultIso(m_managed_session->brawl_iso_path);
    Config::SetCurrent(Config::MAIN_NETPLAY_REPLAY_GAME, "Brawl");
    game_path = File::GetUserPath(D_USER_IDX) + "Launcher" DIR_SEP "vBrawl Netplay Launcher.dol";
    if (m_managed_session->sd_card_path.empty() || !File::Exists(m_managed_session->sd_card_path))
    {
      FailManagedSession("The bundled vBrawl SD card is missing");
      m_managed_session.reset();
      return;
    }
    sd_card_path = m_managed_session->sd_card_path;
  }
  else
  {
    FailManagedSession("The selected game is unsupported");
    m_managed_session.reset();
    return;
  }

  const UICommon::GameFile selected_game(game_path);
  const bool selected_game_valid = selected_game.IsValid();
  const bool selected_game_registered =
      selected_game_valid && m_netplay_dialog->SetManagedGamePath(game_path);
  NOTICE_LOG_FMT(NETPLAY,
                 "Managed launch: selected game path='{}', exists={}, valid={}, game_id='{}', "
                 "revision={}, registered={}",
                 game_path, File::Exists(game_path), selected_game_valid, selected_game.GetGameID(),
                 selected_game.GetRevision(), selected_game_registered);
  if (!selected_game_valid || !selected_game_registered)
  {
    const QString detail =
        config_driven ?
            tr("The selected game could not be opened.") :
        m_managed_session->game == "brawl" ?
            tr("vBrawl Netplay Launcher.dol was not found in this Dolphin user folder.") :
            tr("Project+ Netplay Launcher.dol was not found in this Dolphin user folder.");
    FailManagedSession(detail.toStdString());
    m_managed_session.reset();
    return;
  }

  Config::SetCurrent(Config::MAIN_WII_SD_CARD, sd_card_path.has_value());
  Config::SetCurrent(Config::MAIN_WII_SD_CARD_ENABLE_FOLDER_SYNC, false);
  Config::SetCurrent(Config::MAIN_WII_SD_CARD_IMAGE_PATH, sd_card_path.value_or(""));
  const bool has_managed_gecko_codes = !m_managed_session->gecko_codes_path.empty();
  Config::SetCurrent(Config::NETPLAY_SYNC_CODES, true);
  if (has_managed_gecko_codes)
    Config::SetCurrent(Config::MAIN_ENABLE_CHEATS, true);
  File::SetUserPath(F_WIISDCARDIMAGE_IDX, sd_card_path.value_or(""));

  if (!m_managed_session->wii_save_data_bin_path.empty() &&
      WiiSave::ImportForNetplay(m_managed_session->wii_save_data_bin_path,
                                selected_game.GetTitleID()) != WiiSave::CopyResult(0))
  {
    FailManagedSession("The configured Wii data.bin save is invalid or belongs to another game");
    m_managed_session.reset();
    return;
  }

  NOTICE_LOG_FMT(NETPLAY,
                 "Managed launch: validation complete (game='{}', seat={}, players={}, "
                 "sd_enabled={}, managed_gecko_codes={})",
                 m_managed_session->game, m_managed_session->seat, m_managed_session->player_count,
                 sd_card_path.has_value(), !m_managed_session->gecko_codes_path.empty());
  ReportManagedStatus("connecting");

  if (m_managed_session->seat == 1)
  {
    Settings::Instance().ResetNetPlayServer(new NetPlay::NetPlayServer(
        0, false, m_netplay_dialog, NetPlay::NetTraversalConfig{false, {}, 0, 0},
        NetPlay::ManagedNetPlayHostConfig{m_managed_session->match_id,
                                          m_managed_session->player_ids,
                                          m_managed_session->session_fingerprint}));
    const auto server = Settings::Instance().GetNetPlayServer();
    if (!server || !server->is_connected)
    {
      FailManagedSession("Could not create the game session");
      NetPlayQuit();
      return;
    }
    server->SetManagedGeckoCodesPath(m_managed_session->gecko_codes_path);
    server->ChangeGame(selected_game.GetSyncIdentifier(),
                       m_game_list->GetNetPlayName(selected_game));
  }

  if (!NetPlayJoin())
  {
    FailManagedSession("Could not connect to the other players");
    m_managed_session.reset();
    return;
  }

  NOTICE_LOG_FMT(NETPLAY, "Managed launch: NetPlay client joined (seat={})",
                 m_managed_session->seat);
  ReportManagedStatus("synchronizing");

  if (m_managed_session->seat == 1)
    QTimer::singleShot(100, this, &MainWindow::PollManagedNetPlayReady);
}

void MainWindow::PollManagedNetPlayReady()
{
  if (!m_managed_session || m_managed_session->seat != 1 || m_managed_session->start_requested)
  {
    return;
  }

  const auto client = Settings::Instance().GetNetPlayClient();
  const auto server = Settings::Instance().GetNetPlayServer();
  if (!client || !server)
  {
    ERROR_LOG_FMT(NETPLAY, "Managed launch: readiness polling lost {}{}", client ? "" : "client",
                  !client && !server ? " and server" :
                  !server            ? "server" :
                                       "");
    return;
  }

  ++m_managed_session->ready_poll_count;
  const size_t connected_players = client->GetPlayers().size();
  const bool all_players_have_game = client->DoAllPlayersHaveGame();
  if (m_managed_session->ready_poll_count == 1 || m_managed_session->ready_poll_count % 50 == 0)
  {
    NOTICE_LOG_FMT(NETPLAY,
                   "Managed launch: waiting for lobby readiness (connected={}/{}, "
                   "all_have_game={})",
                   connected_players, m_managed_session->player_count, all_players_have_game);
  }

  if (static_cast<int>(connected_players) == m_managed_session->player_count &&
      all_players_have_game)
  {
    if (!m_managed_session->latency_sampling_started)
    {
      // NetPlay publishes its first RTT sample once per second. Do not derive the session delay
      // from the initial zero-valued player records.
      m_managed_session->latency_sampling_started = true;
      NOTICE_LOG_FMT(NETPLAY, "Managed launch: lobby ready; waiting for the first latency sample");
      QTimer::singleShot(1250, this, &MainWindow::PollManagedNetPlayReady);
      return;
    }

    unsigned int rollback_window = m_managed_session->rollback_window_override.value_or(5);
    const u32 ping = client->GetPlayersMaxPing();
    const u32 delay =
        NetPlay::GetGekkoInputDelayForPing(ping, m_managed_session->input_delay_reduction);
    if (!m_managed_session->stress_test)
    {
      // Both the selected preset and the ping are session-wide for managed matchmaking. Expand the
      // shared prediction window only when the negotiated delay does not cover this round trip.
      while (rollback_window < 10 &&
             static_cast<u64>(ping) * 3 > static_cast<u64>(delay + rollback_window) * 100)
      {
        ++rollback_window;
      }
    }
    server->AdjustMinimumPadBufferSize(rollback_window);
    const u32 local_delay = m_managed_session->input_delay_override.value_or(delay);
    client->AdjustPlayerPadBufferSize(local_delay);
    if (!m_managed_session->input_delay_override)
      server->SetManagedGekkoPing(ping);

    NOTICE_LOG_FMT(NETPLAY,
                   "Managed session latency settings: ping={} ms, host_input_delay={}, "
                   "input_delay_mode={}, rollback_window={}{}",
                   ping, local_delay, m_managed_session->input_delay_mode, rollback_window,
                   m_managed_session->input_delay_override ? " (local override)" : "");

    m_managed_session->start_requested = true;
    NOTICE_LOG_FMT(NETPLAY, "Managed launch: requesting synchronized game start");
    if (!server->RequestStartGame())
    {
      FailManagedSession("The synchronized game start failed");
      NetPlayQuit();
    }
    return;
  }

  QTimer::singleShot(100, this, &MainWindow::PollManagedNetPlayReady);
}

bool MainWindow::NetPlayJoin()
{
  if (!Core::IsUninitialized(m_system))
  {
    ModalMessageBox::critical(nullptr, tr("Error"),
                              tr("Can't start a NetPlay Session while a game is still running!"));
    return false;
  }

  if (m_netplay_dialog->isVisible())
  {
    ModalMessageBox::critical(nullptr, tr("Error"),
                              tr("A NetPlay Session is already in progress!"));
    return false;
  }

  auto server = Settings::Instance().GetNetPlayServer();

  // Settings
  const std::string traversal_choice = Config::Get(Config::NETPLAY_TRAVERSAL_CHOICE);
  const bool is_managed = m_managed_session.has_value();
  const bool is_traversal = !is_managed && traversal_choice == "traversal";

  std::string host_ip;
  u16 host_port;
  if (server)
  {
    host_ip = "127.0.0.1";
    host_port = server->GetPort();
  }
  else
  {
    host_ip = is_traversal ? Config::Get(Config::NETPLAY_HOST_CODE) :
                             Config::Get(Config::NETPLAY_ADDRESS);
    host_port = Config::Get(Config::NETPLAY_CONNECT_PORT);
  }

  const std::string traversal_host = Config::Get(Config::NETPLAY_TRAVERSAL_SERVER);
  const u16 traversal_port = Config::Get(Config::NETPLAY_TRAVERSAL_PORT);
  const std::string nickname =
      is_managed ? m_managed_session->display_name : Config::Get(Config::NETPLAY_NICKNAME);
  const std::string network_mode = Config::Get(Config::NETPLAY_NETWORK_MODE);
  const bool host_input_authority = network_mode == "hostinputauthority" || network_mode == "golf";

  if (server)
  {
    server->SetHostInputAuthority(host_input_authority);
    server->AdjustMinimumPadBufferSize(Config::Get(Config::NETPLAY_ROLLBACK_FRAMES));
  }

  // Create Client
  const bool is_hosting_netplay = server != nullptr;
  std::optional<NetPlay::ManagedNetPlayConfig> managed_config;
  if (is_managed)
  {
    managed_config.emplace();
    managed_config->game_name = m_managed_session->game;
    managed_config->rendezvous_address = m_managed_session->rendezvous_address;
    managed_config->match_id = m_managed_session->match_id;
    managed_config->player_id = m_managed_session->player_id;
    managed_config->rendezvous_token = m_managed_session->rendezvous_token;
    managed_config->session_fingerprint = m_managed_session->session_fingerprint;
    managed_config->seat = m_managed_session->seat;
    managed_config->player_count = m_managed_session->player_count;
    managed_config->coordinator = m_managed_session->seat == 1;
    managed_config->input_delay_reduction = m_managed_session->input_delay_reduction;
    managed_config->auto_input_delay = !m_managed_session->input_delay_override.has_value();
    managed_config->controller_types.reserve(m_managed_session->player_count);
    for (int seat = 1; seat <= m_managed_session->player_count; ++seat)
    {
      managed_config->controller_types.push_back(
          m_managed_session->game_platform == 0 ?
              Rollback::ControllerType::GameCube :
              static_cast<Rollback::ControllerType>(m_managed_session->controller_types[seat]));
    }
    auto& rollback_options = managed_config->rollback_options;
    rollback_options.controller_types = managed_config->controller_types;
    rollback_options.brawl_controller_profiles.reserve(m_managed_session->player_count);
    for (int seat = 1; seat <= m_managed_session->player_count; ++seat)
    {
      rollback_options.brawl_controller_profiles.push_back(*Rollback::ParseBrawlControllerProfile(
          m_managed_session->controller_tags[seat], m_managed_session->controller_profiles[seat]));
      if (!m_managed_session->controller_tags[seat].empty())
      {
        NOTICE_LOG_FMT(NETPLAY, "Managed controller profile: P{} tag='{}' payload_bytes={}", seat,
                       m_managed_session->controller_tags[seat],
                       m_managed_session->controller_profiles[seat].size() / 2);
      }
    }
    rollback_options.simulate_remote_p2 = m_managed_session->simulate_remote_p2;
    rollback_options.stress_test = m_managed_session->stress_test;
    rollback_options.enable_random_inputs = m_managed_session->enable_random_inputs;
    rollback_options.disable_project_plus_music = m_managed_session->disable_project_plus_music;
    rollback_options.native_stress = m_managed_session->native_stress;
    rollback_options.stress_interval = m_managed_session->stress_interval;
    rollback_options.compare_confirmed_ram = m_managed_session->compare_confirmed_ram;
    rollback_options.realtime_desync_check = m_managed_session->realtime_desync_check;
    rollback_options.remote_ram_match = m_managed_session->remote_ram_match;
    rollback_options.compare_confirmed_video = m_managed_session->compare_confirmed_video;
    rollback_options.stop_ram_compare_on_mismatch = m_managed_session->stop_ram_compare_on_mismatch;
    rollback_options.deep_logging = m_managed_session->deep_logging;
    rollback_options.coarse_fifo_timing = m_managed_session->coarse_fifo_timing;
    rollback_options.unthrottled_test = m_managed_session->unthrottled_test;
    rollback_options.late_vi_guard = m_managed_session->late_vi_guard;
    rollback_options.frame_boundary =
        static_cast<Rollback::FrameBoundary>(m_managed_session->frame_boundary);
    rollback_options.tracked_bitmap_clear = m_managed_session->tracked_bitmap_clear;
    rollback_options.full_scan_benchmark = m_managed_session->full_scan_benchmark;
    rollback_options.full_scan_keep_tracking = m_managed_session->full_scan_keep_tracking;
    rollback_options.parallel_dirty_compare = m_managed_session->parallel_dirty_compare;
    rollback_options.replay_input_path = m_managed_session->replay_input_path;
  }
  Settings::Instance().ResetNetPlayClient(new NetPlay::NetPlayClient(
      host_ip, host_port, m_netplay_dialog, nickname,
      NetPlay::NetTraversalConfig{is_hosting_netplay ? false : is_traversal, traversal_host,
                                  traversal_port},
      managed_config ? &*managed_config : nullptr));

  if (!Settings::Instance().GetNetPlayClient()->IsConnected())
  {
    NetPlayQuit();
    return false;
  }

  // Publish this client's GekkoNet input-delay setting. Managed matchmaking has already negotiated
  // one preset for the session; legacy fixed-delay NetPlay remains independent of this value.
  Settings::Instance().GetNetPlayClient()->AdjustPlayerPadBufferSize(
      Config::Get(Config::NETPLAY_ROLLBACK_INPUT_DELAY));

  if (is_managed && server)
    server->SetManagedRollbackEndpoints(
        Settings::Instance().GetNetPlayClient()->GetManagedRollbackEndpoints());

  m_netplay_setup_dialog->close();
  m_netplay_dialog->show(nickname, is_traversal, !is_managed);

  return true;
}

bool MainWindow::NetPlayHost(const UICommon::GameFile& game)
{
  if (!Core::IsUninitialized(m_system))
  {
    ModalMessageBox::critical(nullptr, tr("Error"),
                              tr("Can't start a NetPlay Session while a game is still running!"));
    return false;
  }

  if (m_netplay_dialog->isVisible())
  {
    ModalMessageBox::critical(nullptr, tr("Error"),
                              tr("A NetPlay Session is already in progress!"));
    return false;
  }

  // Settings
  u16 host_port = Config::Get(Config::NETPLAY_HOST_PORT);
  const std::string traversal_choice = Config::Get(Config::NETPLAY_TRAVERSAL_CHOICE);
  const bool is_traversal = traversal_choice == "traversal";
  const bool use_upnp = Config::Get(Config::NETPLAY_USE_UPNP);

  const std::string traversal_host = Config::Get(Config::NETPLAY_TRAVERSAL_SERVER);
  const u16 traversal_port = Config::Get(Config::NETPLAY_TRAVERSAL_PORT);
  const u16 traversal_port_alt = Config::Get(Config::NETPLAY_TRAVERSAL_PORT_ALT);

  if (is_traversal)
    host_port = Config::Get(Config::NETPLAY_LISTEN_PORT);

  // Create Server
  Settings::Instance().ResetNetPlayServer(
      new NetPlay::NetPlayServer(host_port, use_upnp, m_netplay_dialog,
                                 NetPlay::NetTraversalConfig{is_traversal, traversal_host,
                                                             traversal_port, traversal_port_alt}));

  if (!Settings::Instance().GetNetPlayServer()->is_connected)
  {
    ModalMessageBox::critical(
        nullptr, tr("Failed to open server"),
        tr("Failed to listen on port %1. Is another instance of the NetPlay server running?")
            .arg(host_port));
    NetPlayQuit();
    return false;
  }

  Settings::Instance().GetNetPlayServer()->ChangeGame(game.GetSyncIdentifier(),
                                                      m_game_list->GetNetPlayName(game));

  // Join our local server
  return NetPlayJoin();
}

void MainWindow::NetPlayQuit()
{
  Settings::Instance().ResetNetPlayClient();
  Settings::Instance().ResetNetPlayServer();
#ifdef USE_DISCORD_PRESENCE
  Discord::UpdateDiscordPresence();
#endif
}

void MainWindow::UpdateScreenSaverInhibition()
{
  const bool inhibit = Config::Get(Config::MAIN_DISABLE_SCREENSAVER) &&
                       (Core::GetState(m_system) == Core::State::Running);

  if (inhibit == m_is_screensaver_inhibited)
    return;

  m_is_screensaver_inhibited = inhibit;

  UICommon::InhibitScreenSaver(inhibit);
}

bool MainWindow::eventFilter(QObject* object, QEvent* event)
{
  if (event->type() == QEvent::Close)
  {
    // A managed Brawlback process belongs to one match. Closing either its main window or render
    // window means exiting that process, not asking the emulated Wii to shut down gracefully.
    // In particular, do not leave fullscreen here: an exclusive-fullscreen surface transition can
    // wait on the GPU thread while the graceful STM path waits on the CPU thread.
    if (m_managed_session && !Core::IsUninitialized(m_system))
    {
      static_cast<QCloseEvent*>(event)->ignore();

      if (!m_exit_requested)
      {
        NOTICE_LOG_FMT(CORE,
                       "Shutdown lifecycle: managed window close requested; bypassing fullscreen "
                       "and guest STM shutdown and forcing process exit");
        ForceManagedProcessExit(true);
      }

      return true;
    }

    if (RequestStop() && object == this)
      m_exit_requested = true;

    static_cast<QCloseEvent*>(event)->ignore();
    return true;
  }

  return false;
}

QMenu* MainWindow::createPopupMenu()
{
  // Disable the default popup menu as it exposes the debugger UI even when the debugger UI is
  // disabled, which can lead to user confusion (see e.g. https://bugs.dolphin-emu.org/issues/13306)
  return nullptr;
}

void MainWindow::dragEnterEvent(QDragEnterEvent* event)
{
  if (event->mimeData()->hasUrls() && event->mimeData()->urls().size() == 1)
    event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent* event)
{
  const QList<QUrl>& urls = event->mimeData()->urls();
  if (urls.empty())
    return;

  QStringList files;
  QStringList folders;

  for (const QUrl& url : urls)
  {
    QFileInfo file_info(url.toLocalFile());
    QString path = file_info.filePath();

    if (!file_info.exists() || !file_info.isReadable())
    {
      ModalMessageBox::critical(this, tr("Error"), tr("Failed to open '%1'").arg(path));
      return;
    }

    (file_info.isFile() ? files : folders).append(path);
  }

  if (!files.isEmpty())
  {
    StartGame(StringListToStdVector(files));
  }
  else
  {
    Settings& settings = Settings::Instance();
    const bool show_confirm = !settings.GetPaths().empty();

    for (const QString& folder : folders)
    {
      if (show_confirm)
      {
        if (ModalMessageBox::question(
                this, tr("Confirm"),
                tr("Do you want to add \"%1\" to the list of Game Paths?").arg(folder)) !=
            QMessageBox::Yes)
          return;
      }
      settings.AddPath(folder);
    }
  }
}

QSize MainWindow::sizeHint() const
{
  return QSize(800, 600);
}

void MainWindow::OnBootGameCubeIPL(DiscIO::Region region)
{
  StartGame(std::make_unique<BootParameters>(BootParameters::IPL{region}));
}

void MainWindow::OnImportNANDBackup()
{
  auto response = ModalMessageBox::question(
      this, tr("Question"),
      tr("Merging a new NAND over your currently selected NAND will overwrite any channels "
         "and savegames that already exist. This process is not reversible, so it is "
         "recommended that you keep backups of both NANDs. Are you sure you want to "
         "continue?"));

  if (response == QMessageBox::No)
    return;

  QString file =
      DolphinFileDialog::getOpenFileName(this, tr("Select NAND Backup"), QDir::currentPath(),
                                         tr("BootMii NAND backup file (*.bin);;"
                                            "All Files (*)"));

  if (file.isEmpty())
    return;

  ParallelProgressDialog dialog(this);
  dialog.GetRaw()->setWindowTitle(tr("Importing NAND backup"));

  std::future<void> result = std::async(std::launch::async, [&] {
    DiscIO::NANDImporter().ImportNANDBin(
        file.toStdString(),
        [&dialog](DiscIO::NANDImporter::Step step, u32 cur, u32 max) {
          switch (step)
          {
          case DiscIO::NANDImporter::Step::Loading:
            dialog.SetLabelText(tr("Loading NAND..."));
            break;
          case DiscIO::NANDImporter::Step::Extracting:
            dialog.SetLabelText(tr("Extracting NAND..."));
            break;
          }
          dialog.SetValue(cur);
          dialog.SetMaximum(max);
          return dialog.WasCanceled();
        },
        [this] {
          std::optional<std::string> keys_file = RunOnObject(this, [this] {
            return DolphinFileDialog::getOpenFileName(
                       this, tr("Select Keys File (OTP/SEEPROM Dump)"), QDir::currentPath(),
                       tr("BootMii keys file (*.bin);;"
                          "All Files (*)"))
                .toStdString();
          });
          if (keys_file)
            return *keys_file;
          return std::string("");
        });
    dialog.Reset();
  });

  dialog.GetRaw()->exec();

  result.wait();

  m_menu_bar->UpdateToolsMenu(Core::State::Uninitialized);
}

void MainWindow::OnPlayRecording()
{
  if (AchievementManager::GetInstance().IsHardcoreModeActive())
  {
    ModalMessageBox::critical(
        this, tr("Error"),
        tr("Playback of input recordings is disabled in RetroAchievements hardcore mode."));
    return;
  }

  QString dtm_file = DolphinFileDialog::getOpenFileName(
      this, tr("Select the Recording File to Play"), QString(), tr("Dolphin TAS Movies (*.dtm)"));

  if (dtm_file.isEmpty())
    return;

  auto& movie = m_system.GetMovie();
  if (!movie.IsReadOnly())
  {
    // let's make the read-only flag consistent at the start of a movie.
    movie.SetReadOnly(true);
    emit ReadOnlyModeChanged(true);
  }

  std::optional<std::string> savestate_path;
  if (movie.PlayInput(dtm_file.toStdString(), &savestate_path))
  {
    emit RecordingStatusChanged(true);

    Play(savestate_path);
  }
}

void MainWindow::OnStartRecording()
{
  auto& movie = m_system.GetMovie();
  if (Core::GetState(m_system) == Core::State::Starting ||
      Core::GetState(m_system) == Core::State::Stopping || movie.IsRecordingInput() ||
      movie.IsPlayingInput())
  {
    return;
  }

  if (movie.IsReadOnly())
  {
    // The user just chose to record a movie, so that should take precedence
    movie.SetReadOnly(false);
    emit ReadOnlyModeChanged(true);
  }

  Movie::ControllerTypeArray controllers{};
  Movie::WiimoteEnabledArray wiimotes{};

  for (int i = 0; i < 4; i++)
  {
    const SerialInterface::SIDevices si_device = Config::Get(Config::GetInfoForSIDevice(i));
    if (si_device == SerialInterface::SIDEVICE_GC_GBA_EMULATED)
      controllers[i] = Movie::ControllerType::GBA;
    else if (SerialInterface::SIDevice_IsGCController(si_device))
      controllers[i] = Movie::ControllerType::GC;
    else
      controllers[i] = Movie::ControllerType::None;
    wiimotes[i] = Config::Get(Config::GetInfoForWiimoteSource(i)) != WiimoteSource::None;
  }

  if (movie.BeginRecordingInput(controllers, wiimotes))
  {
    emit RecordingStatusChanged(true);

    if (Core::IsUninitialized(m_system))
      Play();
  }
}

void MainWindow::OnStopRecording()
{
  NOTICE_LOG_FMT(NETPLAY,
                 "Shutdown lifecycle: OnStopRecording entered "
                 "(managed_npr_recording={}, npr_playback={}, dtm_recording={}, dtm_active={})",
                 m_managed_session && m_managed_session->netplay_replay_recording_started,
                 Rollback::IsNetplayReplayPlaying(), m_system.GetMovie().IsRecordingInput(),
                 m_system.GetMovie().IsMovieActive());
  if (m_managed_session && m_managed_session->netplay_replay_recording_started)
  {
    bool saved = false;
    if (!m_managed_session->replay_output_path.empty())
    {
      const std::string directory =
          m_managed_session->replay_output_path + DIR_SEP "Netplay" DIR_SEP;
      if (File::CreateFullPath(directory))
      {
        const std::string players = Config::Get(Config::MAIN_NETPLAY_REPLAY_PLAYERS);
        const std::string replay_path = directory + m_managed_session->match_id + "-p" +
                                        std::to_string(m_managed_session->seat) +
                                        (players.empty() ? "" : " " + players) + ".npr";
        saved = Rollback::SaveNetplayReplay(replay_path);
        if (saved)
          INFO_LOG_FMT(NETPLAY, "Saved managed Netplay Replay to {}", replay_path);
        else
          ERROR_LOG_FMT(NETPLAY, "Could not save managed Netplay Replay to {}", replay_path);
      }
    }
    Rollback::StopNetplayReplay();
    m_managed_session->netplay_replay_recording_started = false;
    emit RecordingStatusChanged(false);
    NOTICE_LOG_FMT(NETPLAY, "Shutdown lifecycle: managed NPR recording stopped (saved={})", saved);
    return;
  }

  if (Rollback::IsNetplayReplayPlaying())
    Rollback::StopNetplayReplay();

  auto& movie = m_system.GetMovie();
  if (movie.IsRecordingInput())
    OnExportRecording();
  if (movie.IsMovieActive())
    movie.EndPlayInput(false);
  emit RecordingStatusChanged(false);
  NOTICE_LOG_FMT(NETPLAY, "Shutdown lifecycle: OnStopRecording completed");
}

void MainWindow::OnExportRecording()
{
  const Core::CPUThreadGuard guard(m_system);

  QString dtm_file = DolphinFileDialog::getSaveFileName(
      this, tr("Save Recording File As"), QString(), tr("Dolphin TAS Movies (*.dtm)"));
  if (!dtm_file.isEmpty())
    m_system.GetMovie().SaveRecording(dtm_file.toStdString());
}

void MainWindow::OnActivateChat()
{
  if (g_netplay_chat_ui)
    g_netplay_chat_ui->Activate();
}

void MainWindow::OnCollapseChat()
{
  if (g_netplay_chat_ui)
    g_netplay_chat_ui->Collapse();
}

void MainWindow::OnExpandChat()
{
  if (g_netplay_chat_ui)
    g_netplay_chat_ui->Expand();
}

void MainWindow::OnRequestGolfControl()
{
  auto client = Settings::Instance().GetNetPlayClient();
  if (client)
    client->RequestGolfControl();
}

void MainWindow::ShowTASInput()
{
  for (int i = 0; i < num_gc_controllers; i++)
  {
    const auto si_device = Config::Get(Config::GetInfoForSIDevice(i));
    if (si_device == SerialInterface::SIDEVICE_GC_GBA_EMULATED)
    {
      m_gba_tas_input_windows[i]->show();
      m_gba_tas_input_windows[i]->raise();
      m_gba_tas_input_windows[i]->activateWindow();
    }
    else if (si_device != SerialInterface::SIDEVICE_NONE &&
             si_device != SerialInterface::SIDEVICE_GC_GBA)
    {
      m_gc_tas_input_windows[i]->show();
      m_gc_tas_input_windows[i]->raise();
      m_gc_tas_input_windows[i]->activateWindow();
    }
  }

  for (int i = 0; i < num_wii_controllers; i++)
  {
    if (Config::Get(Config::GetInfoForWiimoteSource(i)) == WiimoteSource::Emulated &&
        (!Core::IsRunning(m_system) || m_system.IsWii()))
    {
      m_wii_tas_input_windows[i]->show();
      m_wii_tas_input_windows[i]->raise();
      m_wii_tas_input_windows[i]->activateWindow();
    }
  }
}

void MainWindow::OnConnectWiiRemote(int id)
{
  const Core::CPUThreadGuard guard(m_system);
  if (const auto bt = WiiUtils::GetBluetoothEmuDevice())
  {
    const auto wm = bt->AccessWiimoteByIndex(id);
    wm->Activate(!wm->IsConnected());
  }
}

#ifdef USE_RETRO_ACHIEVEMENTS
void MainWindow::ShowAchievementsWindow()
{
  if (!m_achievements_window)
  {
    m_achievements_window = new AchievementsWindow(this);
  }

  m_achievements_window->show();
  m_achievements_window->raise();
  m_achievements_window->activateWindow();
  m_achievements_window->UpdateData(AchievementManager::UpdatedItems{.all = true});
}

void MainWindow::ShowAchievementSettings()
{
  ShowAchievementsWindow();
  m_achievements_window->ForceSettingsTab();
}

void MainWindow::OnHardcoreChanged()
{
  bool hardcore_active = AchievementManager::GetInstance().IsHardcoreModeActive();
  if (hardcore_active)
    Settings::Instance().SetDebugModeEnabled(false);
  // EmulationStateChanged causes several dialogs to redraw, including anything affected by hardcore
  // mode. Every dialog that depends on hardcore mode is redrawn by EmulationStateChanged.
  if (hardcore_active != m_former_hardcore_setting)
    emit Settings::Instance().EmulationStateChanged(Core::GetState(Core::System::GetInstance()));
  m_former_hardcore_setting = hardcore_active;
}
#endif  // USE_RETRO_ACHIEVEMENTS

void MainWindow::ShowMemcardManager()
{
  GCMemcardManager manager(this);

  manager.exec();
}

void MainWindow::ShowResourcePackManager()
{
  ResourcePackManager manager(this);

  manager.exec();
}

void MainWindow::ShowCheatsManager()
{
  if (!m_cheats_manager)
  {
    m_cheats_manager = new CheatsManager(m_system, this);

    connect(m_cheats_manager, &CheatsManager::ShowMemory, m_memory_widget,
            &MemoryWidget::SetAddress);
    connect(m_cheats_manager, &CheatsManager::RequestWatch, m_watch_widget, &WatchWidget::AddWatch);
    connect(m_cheats_manager, &CheatsManager::OpenGeneralSettings, this,
            &MainWindow::ShowGeneralWindow);

#ifdef USE_RETRO_ACHIEVEMENTS
    connect(m_cheats_manager, &CheatsManager::OpenAchievementSettings, this,
            &MainWindow::ShowAchievementSettings);
#endif  // USE_RETRO_ACHIEVEMENTS
  }

  m_cheats_manager->show();
}

void MainWindow::ShowRiivolutionBootWidget(const UICommon::GameFile& game)
{
  auto second_game = m_game_list->FindSecondDisc(game);
  std::vector<std::string> paths = {game.GetFilePath()};
  if (second_game != nullptr)
    paths.push_back(second_game->GetFilePath());
  std::unique_ptr<BootParameters> boot_params = BootParameters::GenerateFromFile(paths);
  if (!boot_params)
    return;
  if (!std::holds_alternative<BootParameters::Disc>(boot_params->parameters))
    return;

  auto& disc = std::get<BootParameters::Disc>(boot_params->parameters);
  RiivolutionBootWidget w(disc.volume->GetGameID(), disc.volume->GetRevision(),
                          disc.volume->GetDiscNumber(), game.GetFilePath(), this);

#ifdef USE_RETRO_ACHIEVEMENTS
  connect(&w, &RiivolutionBootWidget::OpenAchievementSettings, this,
          &MainWindow::ShowAchievementSettings);
#endif  // USE_RETRO_ACHIEVEMENTS

  w.exec();
  if (!w.ShouldBoot())
    return;

  AddRiivolutionPatches(boot_params.get(), std::move(w.GetPatches()));
  StartGame(std::move(boot_params));
}
