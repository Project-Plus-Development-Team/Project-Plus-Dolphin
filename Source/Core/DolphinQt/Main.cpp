// Copyright 2015 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <cstdio>
#include <string>
#include <string_view>
#ifdef _WIN32
#include <vector>

#include <windows.h>
#endif

#ifdef __linux__
#include <cstdlib>
#endif

#include <algorithm>
#include <atomic>
#include <list>

#include <OptionParser.h>
#include <fmt/format.h>
#include <picojson.h>
#include <QAbstractEventDispatcher>
#include <QApplication>
#include <QBuffer>
#include <QImage>
#include <QObject>
#include <QPushButton>
#include <QTimer>
#include <QWidget>

#include "Common/Config/Config.h"
#include "Common/FileUtil.h"
#include "Common/JsonUtil.h"
#include "Common/MsgHandler.h"
#include "Common/ScopeGuard.h"
#include "Common/StringUtil.h"

#include "Core/Boot/Boot.h"
#include "Core/Config/MainSettings.h"
#include "Core/Config/UISettings.h"
#include "Core/Core.h"
#include "Core/ManagedLaunch/ManagedLaunchSchema.h"
#include "Core/DolphinAnalytics.h"
#include "Core/System.h"

#include "DiscIO/Enums.h"
#include "DiscIO/Volume.h"
#include "DiscIO/VolumeVerifier.h"

#include "DolphinQt/Host.h"
#include "DolphinQt/MainWindow.h"
#include "DolphinQt/QtUtils/AnalyticsPrompt.h"
#include "DolphinQt/QtUtils/ModalMessageBox.h"
#include "DolphinQt/QtUtils/RunOnObject.h"
#ifdef _WIN32
#include "DolphinQt/QtUtils/SetWindowDecorations.h"
#endif
#include "DolphinQt/Resources.h"
#include "DolphinQt/Settings.h"
#include "DolphinQt/Translation.h"

#include "UICommon/CommandLineParse.h"
#include "UICommon/GameFile.h"
#include "UICommon/GameFileCache.h"
#include "UICommon/UICommon.h"

static std::string EncodeBannerDataUrl(const UICommon::GameBanner& banner)
{
  if (banner.empty() || banner.width == 0 || banner.height == 0)
    return {};

  const auto* pixels = reinterpret_cast<const uchar*>(banner.buffer.data());
  const QImage source(pixels, banner.width, banner.height, QImage::Format_RGBX8888);
  const QImage image = source.rgbSwapped();
  QByteArray png;
  QBuffer output(&png);
  if (!output.open(QIODevice::WriteOnly) || !image.save(&output, "PNG"))
    return {};

  return "data:image/png;base64," + png.toBase64().toStdString();
}

static bool ExportBrawlbackGameList(const std::string& output_path,
                                    const std::list<std::string>& additional_directories,
                                    const std::list<std::string>& additional_files)
{
  std::vector<std::string> directories = Config::GetIsoPaths();
  for (const std::string& directory : additional_directories)
  {
    if (!directory.empty() &&
        std::ranges::find(directories, directory) == directories.end())
    {
      directories.emplace_back(directory);
    }
  }
  std::vector<std::string_view> directory_views;
  directory_views.reserve(directories.size());
  for (const std::string& directory : directories)
    directory_views.emplace_back(directory);

  const std::vector<std::string> paths = UICommon::FindAllGamePaths(
      directory_views, Config::Get(Config::MAIN_RECURSIVE_ISO_PATHS));
  UICommon::GameFileCache cache;
  cache.Load();
  const std::atomic_bool processing_halted = false;
  cache.Update(paths, {}, {}, processing_halted);
  bool cache_changed = false;
  for (const std::string& file : additional_files)
  {
    if (!file.empty())
      cache.AddOrGet(file, &cache_changed);
  }
  cache.UpdateAdditionalMetadata({}, processing_halted);
  cache.Save();

  picojson::array games;
  cache.ForEach([&games](const std::shared_ptr<const UICommon::GameFile>& game) {
    if (!game->IsValid() || game->GetGameID().empty())
      return;

    picojson::object value;
    value["name"] = picojson::value(
        game->GetName(UICommon::GameFile::Variant::LongAndPossiblyCustom));
    value["path"] = picojson::value(game->GetFilePath());
    value["gameId"] = picojson::value(game->GetGameID());
    value["revision"] = picojson::value(static_cast<double>(game->GetRevision()));
    value["discNumber"] = picojson::value(static_cast<double>(game->GetDiscNumber()));
    value["platform"] = picojson::value(static_cast<double>(game->GetPlatform()));
    value["region"] = picojson::value(static_cast<double>(game->GetRegion()));
    value["country"] = picojson::value(static_cast<double>(game->GetCountry()));
    value["regionName"] = picojson::value(DiscIO::GetName(game->GetRegion(), false));
    value["bannerDataUrl"] = picojson::value(EncodeBannerDataUrl(game->GetBannerImage()));
    games.emplace_back(std::move(value));
  });

  return File::WriteStringToFile(output_path, picojson::value(games).serialize(true));
}

static std::string HexString(const std::vector<u8>& bytes)
{
  std::string hex;
  hex.reserve(bytes.size() * 2);
  for (const u8 byte : bytes)
    hex += fmt::format("{:02x}", byte);
  return hex;
}

// Writes the disc's MD5 exactly as the Verify tab computes it: over the whole raw disc that the
// blob reader reconstructs, so an ISO and a lossless RVZ, WIA, GCZ, or CISO of one dump agree and
// a good dump matches its Redump entry.
static bool ExportBrawlbackDiscHash(const std::string& disc_path, const std::string& output_path)
{
  picojson::object result;
  const std::unique_ptr<DiscIO::Volume> volume = DiscIO::CreateVolume(disc_path);
  if (!volume)
  {
    result["error"] = picojson::value("Dolphin could not open this file as a disc image");
  }
  else
  {
    DiscIO::Hashes<bool> hashes_to_calculate{};
    hashes_to_calculate.md5 = true;
    DiscIO::VolumeVerifier verifier(*volume, false, hashes_to_calculate);
    verifier.Start();
    while (verifier.GetBytesProcessed() != verifier.GetTotalBytes())
      verifier.Process();
    verifier.Finish();
    const std::vector<u8>& md5 = verifier.GetResult().hashes.md5;
    if (md5.empty())
      result["error"] = picojson::value("Dolphin could not read the whole disc image to hash it");
    else
      result["md5"] = picojson::value(HexString(md5));
  }
  const bool hashed = result.contains("md5");
  return File::WriteStringToFile(output_path, picojson::value(result).serialize()) && hashed;
}

static bool QtMsgAlertHandler(const char* caption, const char* text, bool yes_no,
                              Common::MsgType style)
{
  const bool called_from_cpu_thread = Core::IsCPUThread();
  const bool called_from_gpu_thread = Core::IsGPUThread();

  std::optional<bool> r = RunOnObject(QApplication::instance(), [&] {
    // If we were called from the CPU/GPU thread, set us as the CPU/GPU thread.
    // This information is used in order to avoid deadlocks when calling e.g.
    // Host::SetRenderFocus or Core::CPUThreadGuard. (Host::SetRenderFocus
    // can get called automatically when a dialog steals the focus.)

    Common::ScopeGuard cpu_scope_guard(&Core::UndeclareAsCPUThread);
    Common::ScopeGuard gpu_scope_guard(&Core::UndeclareAsGPUThread);

    if (!called_from_cpu_thread)
      cpu_scope_guard.Dismiss();
    if (!called_from_gpu_thread)
      gpu_scope_guard.Dismiss();

    if (called_from_cpu_thread)
      Core::DeclareAsCPUThread();
    if (called_from_gpu_thread)
      Core::DeclareAsGPUThread();

    ModalMessageBox message_box(QApplication::activeWindow(), Qt::ApplicationModal);
    message_box.setWindowTitle(QString::fromUtf8(caption));
    message_box.setText(QString::fromUtf8(text));

    message_box.setStandardButtons(yes_no ? QMessageBox::Yes | QMessageBox::No : QMessageBox::Ok);
    if (style == Common::MsgType::Warning)
      message_box.addButton(QMessageBox::Ignore)->setText(QObject::tr("Ignore for this session"));

    message_box.setIcon([&] {
      switch (style)
      {
      case Common::MsgType::Information:
        return QMessageBox::Information;
      case Common::MsgType::Question:
        return QMessageBox::Question;
      case Common::MsgType::Warning:
        return QMessageBox::Warning;
      case Common::MsgType::Critical:
        return QMessageBox::Critical;
      }
      // appease MSVC
      return QMessageBox::NoIcon;
    }());

    const int button = message_box.exec();
    if (button == QMessageBox::Yes)
      return true;

    if (button == QMessageBox::Ignore)
    {
      Config::SetCurrent(Config::MAIN_USE_PANIC_HANDLERS, false);
      return true;
    }

    return false;
  });
  if (r.has_value())
    return *r;
  return false;
}

#ifdef _WIN32
#define main app_main
#endif

int main(int argc, char* argv[])
{
#ifdef _WIN32
  const HANDLE stdout_handle = ::GetStdHandle(STD_OUTPUT_HANDLE);
  const HANDLE stderr_handle = ::GetStdHandle(STD_ERROR_HANDLE);

  const bool is_invalid_stdout_handle =
      stdout_handle == nullptr || stdout_handle == INVALID_HANDLE_VALUE;
  const bool is_invalid_stderr_handle =
      stderr_handle == nullptr || stderr_handle == INVALID_HANDLE_VALUE;

  // If we already have a console don't try to use one from our parent. This happens when running
  // Dolphin using `Git Bash`.
  if (is_invalid_stdout_handle && is_invalid_stderr_handle)
  {
    // See if the parent process has a console we can use (which happens when Dolphin is launched
    // via `Command Prompt` or `PowerShell`). If this fails Dolphin was probably launched via the
    // GUI, in which case we don't want a console anyway.
    const bool attached_to_parent_console = AttachConsole(ATTACH_PARENT_PROCESS) != FALSE;
    if (attached_to_parent_console)
    {
      static_cast<void>(freopen("CONOUT$", "w", stdout));
      static_cast<void>(freopen("CONOUT$", "w", stderr));
    }
  }
#endif

#ifdef __APPLE__
  // On macOS, a command line option matching the format "-psn_X_XXXXXX" is passed when
  // the application is launched for the first time. This is to set the "ProcessSerialNumber",
  // something used by the legacy Process Manager from Carbon. optparse will fail if it finds
  // this as it isn't a valid Dolphin command line option, so pretend like it doesn't exist
  // if found.
  if (strncmp(argv[argc - 1], "-psn", 4) == 0)
  {
    argc--;
  }
#endif

#ifdef __linux__
  // Qt 6.3+ has a bug which causes mouse inputs to not be registered in our XInput2 code.
  // If we define QT_XCB_NO_XI2, Qt's xcb platform plugin no longer initializes its XInput
  // code, which makes mouse inputs work again.
  // For more information: https://bugs.dolphin-emu.org/issues/12913
#if (QT_VERSION >= QT_VERSION_CHECK(6, 3, 0))
  setenv("QT_XCB_NO_XI2", "1", true);
#endif
  // Dolphin currently doesn't work on Wayland (Only the UI does, games do not launch.) This makes
  // XCB the default and forces it on if the platform is specified to be wayland, to prevent this
  // from happening.
  // For more information: https://bugs.dolphin-emu.org/issues/11807
  const char* current_qt_platform = getenv("QT_QPA_PLATFORM");
  const bool replace_qt_platform = current_qt_platform != nullptr &&
                                   Common::CaseInsensitiveContains(current_qt_platform, "wayland");
  setenv("QT_QPA_PLATFORM", "xcb", replace_qt_platform);
#endif

  // This path intentionally runs before QApplication construction so contract validation works on
  // headless build and CI hosts without a display server or Qt platform plugin.
  for (int index = 1; index + 1 < argc; ++index)
  {
    if (std::string_view{argv[index]} != "--validate-brawlback-ticket")
      continue;

    picojson::value ticket;
    std::string error;
    if (!JsonFromFile(argv[index + 1], &ticket, &error))
    {
      std::fprintf(stderr, "Managed launch ticket is not valid JSON: %s\n", error.c_str());
      return 1;
    }
    const Core::ManagedLaunch::ParseResult parsed = Core::ManagedLaunch::ParseTicket(ticket);
    if (!parsed)
    {
      std::fprintf(stderr, "Managed launch ticket is invalid: %s\n", parsed.error.c_str());
      return 1;
    }
    std::fprintf(stdout, "%s\n", Core::ManagedLaunch::NormalizedSummary(ticket).c_str());
    return 0;
  }

  QCoreApplication::setOrganizationName(QStringLiteral("Dolphin Emulator"));
  QCoreApplication::setOrganizationDomain(QStringLiteral("dolphin-emu.org"));
  QCoreApplication::setApplicationName(QStringLiteral("dolphin-emu"));

  // QApplication will parse arguments and remove any it recognizes as targeting Qt
  QApplication app(argc, argv);

  auto parser = CommandLineParse::CreateParser(CommandLineParse::ParserOptions::IncludeGUIOptions);
  const optparse::Values& options = CommandLineParse::ParseArguments(parser.get(), argc, argv);
  const std::vector<std::string> args = parser->args();
  const bool managed_session = options.is_set("brawlback_ticket");

  if (options.is_set("validate_brawlback_ticket"))
  {
    picojson::value ticket;
    std::string error;
    const std::string path =
        static_cast<const char*>(options.get("validate_brawlback_ticket"));
    if (!JsonFromFile(path, &ticket, &error))
    {
      std::fprintf(stderr, "Managed launch ticket is not valid JSON: %s\n", error.c_str());
      return 1;
    }
    const Core::ManagedLaunch::ParseResult parsed = Core::ManagedLaunch::ParseTicket(ticket);
    if (!parsed)
    {
      std::fprintf(stderr, "Managed launch ticket is invalid: %s\n", parsed.error.c_str());
      return 1;
    }
    std::fprintf(stdout, "%s\n", Core::ManagedLaunch::NormalizedSummary(ticket).c_str());
    return 0;
  }

#ifdef _WIN32
  QtUtils::InstallWindowDecorationFilter(&app);

  FreeConsole();
#endif

  UICommon::SetUserDirectory(static_cast<const char*>(options.get("user")));
  UICommon::CreateDirectories();
  UICommon::Init();

  if (options.is_set("brawlback_disc_hash"))
  {
    const bool hashed =
        ExportBrawlbackDiscHash(static_cast<const char*>(options.get("brawlback_disc_hash")),
                                static_cast<const char*>(options.get("brawlback_disc_hash_output")));
    UICommon::Shutdown();
    return hashed ? 0 : 1;
  }

  if (options.is_set("brawlback_game_list"))
  {
    const std::list<std::string> additional_directories =
        options.is_set_by_user("brawlback_game_path") ? options.all("brawlback_game_path") :
                                                        std::list<std::string>{};
    const std::list<std::string> additional_files =
        options.is_set_by_user("brawlback_game_file") ? options.all("brawlback_game_file") :
                                                        std::list<std::string>{};
    const bool exported = ExportBrawlbackGameList(
        static_cast<const char*>(options.get("brawlback_game_list")), additional_directories,
        additional_files);
    UICommon::Shutdown();
    return exported ? 0 : 1;
  }

  Resources::Init();
  Settings::Instance().SetBatchModeEnabled(options.is_set("batch"));

  // Hook up alerts from core
  Common::RegisterMsgAlertHandler(QtMsgAlertHandler);

  // Hook up translations
  Translation::Initialize();

  // Whenever the event loop is about to go to sleep, dispatch the jobs
  // queued in the Core first.
  QObject::connect(QAbstractEventDispatcher::instance(), &QAbstractEventDispatcher::aboutToBlock,
                   &app, [] { Core::HostDispatchJobs(Core::System::GetInstance()); });

  std::optional<std::string> save_state_path;
  if (options.is_set("save_state"))
  {
    save_state_path = static_cast<const char*>(options.get("save_state"));
  }

  std::unique_ptr<BootParameters> boot;
  bool game_specified = false;
  if (options.is_set("exec"))
  {
    const std::list<std::string> paths_list = options.all("exec");
    const std::vector<std::string> paths{std::make_move_iterator(std::begin(paths_list)),
                                         std::make_move_iterator(std::end(paths_list))};
    boot = BootParameters::GenerateFromFile(
        paths, BootSessionData(save_state_path, DeleteSavestateAfterBoot::No));
    game_specified = true;
  }
  else if (options.is_set("nand_title"))
  {
    const std::string hex_string = static_cast<const char*>(options.get("nand_title"));
    if (hex_string.length() == 16)
    {
      const u64 title_id = std::stoull(hex_string, nullptr, 16);
      boot = std::make_unique<BootParameters>(BootParameters::NANDTitle{title_id});
    }
    else
    {
      ModalMessageBox::critical(nullptr, QObject::tr("Error"), QObject::tr("Invalid title ID."));
    }
    game_specified = true;
  }
  else if (!args.empty())
  {
    boot = BootParameters::GenerateFromFile(
        args.front(), BootSessionData(save_state_path, DeleteSavestateAfterBoot::No));
    game_specified = true;
  }

  int retval;

  if (save_state_path && !game_specified)
  {
    ModalMessageBox::critical(
        nullptr, QObject::tr("Error"),
        QObject::tr("A save state cannot be loaded without specifying a game to launch."));
    retval = 1;
  }
  else if (Settings::Instance().IsBatchModeEnabled() && !game_specified && !managed_session)
  {
    ModalMessageBox::critical(
        nullptr, QObject::tr("Error"),
        QObject::tr("Batch mode cannot be used without specifying a game to launch."));
    retval = 1;
  }
  else if (!boot && (Settings::Instance().IsBatchModeEnabled() || save_state_path) &&
           !managed_session)
  {
    // A game to launch was specified, but it was invalid.
    // An error has already been shown by code above, so exit without showing another error.
    retval = 1;
  }
  else
  {
    DolphinAnalytics::Instance().ReportDolphinStart("qt");

    Settings::Instance().InitDefaultPalette();
    Settings::Instance().ApplyStyle();

    MainWindow win{Core::System::GetInstance(), std::move(boot),
                   static_cast<const char*>(options.get("movie")),
                   static_cast<const char*>(options.get("brawlback_ticket"))};
    if (options.is_set("brawlback_controller_settings"))
      QTimer::singleShot(0, &win, &MainWindow::ShowControllersWindow);

#if defined(USE_ANALYTICS) && USE_ANALYTICS
    if (!managed_session && !Config::Get(Config::MAIN_ANALYTICS_PERMISSION_ASKED))
    {
      // To ensure that the analytics prompt appears aligned with the center of the main window,
      // the dialog is only shown after the application is ready, as only then it is guaranteed that
      // the main window has been placed in its final position.
      auto* const connection_context = new QObject(&win);
      QObject::connect(qApp, &QGuiApplication::applicationStateChanged, connection_context,
                       [connection_context, &win](const Qt::ApplicationState state) {
                         if (state != Qt::ApplicationState::ApplicationActive)
                           return;

                         // Severe the connection after the first run.
                         delete connection_context;

                         ShowAnalyticsPrompt(&win);
                       });
    }
#endif

    retval = app.exec();
  }

  Core::Shutdown(Core::System::GetInstance());
  UICommon::Shutdown();
  Host::GetInstance()->deleteLater();

  return retval;
}

#ifdef _WIN32
int WINAPI wWinMain(_In_ HINSTANCE, _In_opt_ HINSTANCE, _In_ LPWSTR, _In_ int)
{
  std::vector<std::string> args = Common::CommandLineToUtf8Argv(GetCommandLineW());
  const int argc = static_cast<int>(args.size());
  std::vector<char*> argv(args.size());
  for (size_t i = 0; i < args.size(); ++i)
    argv[i] = args[i].data();

  return main(argc, argv.data());
}

#undef main
#endif
