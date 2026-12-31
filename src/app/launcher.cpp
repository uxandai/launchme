#include "launcher.hpp"
#include "../library/earned_achievements.hpp"
#include "../ui/mist_layout.hpp"
#include "launcher_internal.hpp"
#include "../artwork/image_compact.hpp"
#include "../platform/diagnostics.hpp"
#include "../platform/text_encoding.hpp"
#include "../ui/carousel.hpp"
#include "../ui/category_menu.hpp"
#include "../ui/category_rail.hpp"
#include "../ui/grid_layout.hpp"
#include "../ui/drawer_clock.hpp"
#include "../ui/psfive_layout.hpp"

#include <algorithm>
#include <cmath>
#ifndef _WIN32
#include "../linux/window/window_system.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/system.hpp"
#include "../platform/updater.hpp"
#ifdef __APPLE__
#include "../mac/login_item_mac.hpp"
#endif
#include <cstdlib>
#include <fstream>
#endif

namespace {
std::wstring monitorName(HMONITOR monitor) {
    MONITORINFOEXW info{}; info.cbSize = sizeof(info);
    return monitor && GetMonitorInfoW(monitor, &info) ? std::wstring(info.szDevice) : std::wstring{};
}
HMONITOR monitorNamed(const std::wstring& name) {
    if (name.empty()) return nullptr;
    struct Search { const std::wstring* name; HMONITOR found = nullptr; } search{&name};
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR monitor, HDC, LPRECT, LPARAM data) -> BOOL {
        auto* s = reinterpret_cast<Search*>(data);
        if (monitorName(monitor) == *s->name) { s->found = monitor; return FALSE; }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&search));
    return search.found;
}
std::wstring monitorFriendlyName(const MONITORINFOEXW& info, int index) {
    std::wstring label;
#ifdef _WIN32
    DISPLAY_DEVICEW dd{}; dd.cb = sizeof(dd);
    if (EnumDisplayDevicesW(info.szDevice, 0, &dd, 0) && dd.DeviceString[0]) {
        std::wstring s(dd.DeviceString);
        if (s != L"Generic PnP Monitor" && s != L"Rodzajowy monitor PnP") label = std::move(s);
    }
    if (label.empty()) {
        std::wstring dev(info.szDevice);
        if (dev.starts_with(L"\\\\.\\")) dev.erase(0, 4);
        label = dev.empty() ? (L"Monitor " + std::to_wstring(index)) : std::move(dev);
    }
#else
    label = info.szDevice[0] ? std::wstring(info.szDevice) : (L"Monitor " + std::to_wstring(index));
#endif
    const int w = static_cast<int>(info.rcMonitor.right - info.rcMonitor.left);
    const int h = static_cast<int>(info.rcMonitor.bottom - info.rcMonitor.top);
    std::wstring out = std::to_wstring(index) + L" · " + label;
    if (w > 0 && h > 0) out += L" (" + std::to_wstring(w) + L"×" + std::to_wstring(h);
    if (info.dwFlags & MONITORINFOF_PRIMARY) out += (w > 0 && h > 0 ? L", " : L" (") + std::wstring(tr(L"główny"));
    if ((w > 0 && h > 0) || (info.dwFlags & MONITORINFOF_PRIMARY)) out += L")";
    return out;
}
}

HMONITOR Launcher::preferredStartupMonitor() const {
    if (!settings_.startup_monitor.empty())
        if (const HMONITOR chosen = monitorNamed(settings_.startup_monitor)) return chosen;
    return monitorNamed(settings_.tv_monitor);
}

std::vector<std::pair<std::wstring, std::wstring>> Launcher::startupMonitorChoices() const {
    std::vector<std::pair<std::wstring, std::wstring>> choices;
    choices.emplace_back(L"", tr(L"Automatyczny"));
    struct Collect {
        std::vector<std::pair<std::wstring, std::wstring>>* choices;
        int index = 0;
    } collect{&choices, 0};
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR monitor, HDC, LPRECT, LPARAM data) -> BOOL {
        auto* c = reinterpret_cast<Collect*>(data);
        MONITORINFOEXW info{}; info.cbSize = sizeof(info);
        if (!GetMonitorInfoW(monitor, &info) || !info.szDevice[0]) return TRUE;
        ++c->index;
        c->choices->emplace_back(info.szDevice, monitorFriendlyName(info, c->index));
        return TRUE;
    }, reinterpret_cast<LPARAM>(&collect));
    if (!settings_.startup_monitor.empty() &&
        std::none_of(choices.begin(), choices.end(), [&](const auto& p) { return p.first == settings_.startup_monitor; })) {
        std::wstring label = settings_.startup_monitor;
        if (label.starts_with(L"\\\\.\\")) label.erase(0, 4);
        choices.emplace_back(settings_.startup_monitor, label + L" (" + std::wstring(tr(L"odłączony")) + L")");
    }
    return choices;
}

void Launcher::applyStartupMonitor() {
    if (!hwnd_ || settings_.startup_monitor.empty()) return;
    const HMONITOR monitor = monitorNamed(settings_.startup_monitor);
    MONITORINFO info{sizeof(info)};
    if (!monitor || !GetMonitorInfoW(monitor, &info)) return;
    if (coversMonitor()) {
        const RECT& r = info.rcMonitor;
        SetWindowPos(hwnd_, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        resize();
    } else if (desktop_mode_) {
        const bool zoomed = IsZoomed(hwnd_) != FALSE;
        if (zoomed) ShowWindow(hwnd_, SW_RESTORE);
        RECT current{};
        GetWindowRect(hwnd_, &current);
        const auto& work = info.rcWork;
        const LONG width = std::min(std::max<LONG>(640, current.right - current.left), work.right - work.left);
        const LONG height = std::min(std::max<LONG>(480, current.bottom - current.top), work.bottom - work.top);
        const LONG x = work.left + (work.right - work.left - width) / 2;
        const LONG y = work.top + (work.bottom - work.top - height) / 2;
        SetWindowPos(hwnd_, nullptr, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
        if (zoomed) ShowWindow(hwnd_, SW_MAXIMIZE);
        rememberDesktopWindow();
        resize();
    }
}

// Tryb TV covers the chosen startup monitor (or the one it covered last time), when present.
void Launcher::placeOnTvMonitor() {
    if (!coversMonitor()) return;
    const HMONITOR monitor = preferredStartupMonitor();
    MONITORINFO info{sizeof(info)};
    if (!monitor || !GetMonitorInfoW(monitor, &info)) return;
    const RECT& r = info.rcMonitor;
    SetWindowPos(hwnd_, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
}

// Ustawienia → System → Uruchamiaj z systemem Windows: the user's own Run entry (no service, no
// task, no elevation), started minimized. Also rewritten at start, should the EXE have moved.
bool Launcher::applyAutostart(bool enabled) {
#ifdef LAUNCHME_UI_TEST
    (void)enabled;
    return true; // Tests never change what starts with Windows.
#elif defined(__APPLE__)
    const char* home = std::getenv("HOME");
    return home && *home == '/' && login_item::apply(enabled, system_info::executablePath(), std::filesystem::path(home) / "Library" / "LaunchAgents");
#elif !defined(_WIN32)
    // The desktop's autostart entry ($XDG_CONFIG_HOME/autostart, XDG Autostart), started minimized.
    const char* config = std::getenv("XDG_CONFIG_HOME");
    const char* home = std::getenv("HOME");
    std::filesystem::path folder = config && *config == '/' ? std::filesystem::path(config) :
                                   home && *home ? std::filesystem::path(home) / ".config" : std::filesystem::path{};
    if (folder.empty()) return false;
    folder /= "autostart";
    const auto file = folder / "launchme.desktop";
    std::error_code error;
    if (!enabled) { std::filesystem::remove(file, error); return !error; }
    // The AppImage itself when run as one (its mount point changes with every start).
    const auto program = updater::appImage().value_or(system_info::executablePath());
    if (program.empty()) return false;
    // Exec's quoting (Desktop Entry Specification): ", `, $ and \ escaped (\ twice, as the string
    // escape applies first), % doubled.
    std::string exec = "\"";
    for (const char c : program.string()) {
        if (c == '\\') exec += "\\\\\\\\";
        else if (c == '"' || c == '`' || c == '$') { exec += '\\'; exec += c; }
        else if (c == '%') exec += "%%";
        else exec += c;
    }
    exec += "\" --minimized";
    std::filesystem::create_directories(folder, error);
    const auto staged = folder / ".launchme.desktop.new";
    {
        std::ofstream out(staged, std::ios::binary | std::ios::trunc);
        out << "[Desktop Entry]\nType=Application\nName=launchme\nComment=Console-style game launcher\n"
            << "Exec=" << exec << "\nIcon=io.github.uxandai.launchme\nTerminal=false\nCategories=Game;\n"
            << "X-GNOME-Autostart-enabled=true\n";
        if (!out.flush()) { out.close(); std::filesystem::remove(staged, error); return false; }
    }
    if (atomic_file::replace(staged, file)) return true;
    std::filesystem::remove(staged, error);
    return false;
#else
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, nullptr, 0,
                        KEY_SET_VALUE | KEY_QUERY_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS) return false;
    bool ok = true;
    if (enabled) {
        wchar_t module[MAX_PATH * 2]{};
        const DWORD length = GetModuleFileNameW(nullptr, module, static_cast<DWORD>(std::size(module)));
        const std::wstring command = L"\"" + std::wstring(module, length) + L"\" --minimized";
        ok = length && RegSetValueExW(key, L"Launchme", 0, REG_SZ, reinterpret_cast<const BYTE*>(command.c_str()),
                                      static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
    } else {
        const auto status = RegDeleteValueW(key, L"Launchme");
        ok = status == ERROR_SUCCESS || status == ERROR_FILE_NOT_FOUND;
    }
    RegCloseKey(key);
    return ok;
#endif
}

void Launcher::rememberTvMonitor() {
    if (!coversMonitor() || !hwnd_ || IsIconic(hwnd_) || !settings_.startup_monitor.empty()) return;
    const auto name = monitorName(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST));
    if (name.empty() || name == settings_.tv_monitor) return;
    settings_.tv_monitor = name;
    settings_dirty_ = true; settings_save_failed_ = false; settings_edited_ = std::chrono::steady_clock::now();
}

Launcher::~Launcher() {
    if (hwnd_) diagnostics::log("info", "Exit");
    stopEmulationIntro();
    stopAllRecompSessions();
    browser_.reset(); // Close WebView/its callbacks before any Launcher state is destroyed.
    webClose();
    { std::lock_guard lock(store_gateway_->mutex); store_gateway_->gog = nullptr; store_gateway_->epic = nullptr; } // The plugin worker may outlive us.
    glance_cancel_->store(true);
    companion_.cancel->store(true);
    storageCancel();
    if (companion_.semantic) companion_.semantic->stop();
    if (bulk_control_) bulk_control_->cancel = true;
    if (hwnd_) {
        KillTimer(hwnd_, guide_timer);
        if (guide_hotkey_active_) UnregisterHotKey(hwnd_, guide_hotkey);
        if (screenshots_.hotkey_active) UnregisterHotKey(hwnd_, screenshot_hotkey);
    }
    removeTrayIcon(); // Left behind, it would stay in the notification area until hovered.
    overlay_monitor_.stop();
    overlay_target_.reset();
    game_overlay_.reset();
    overlay_pause_.reset();
    if (still_games_.value_or(false)) quick_resume_.expect_still(false);
    controller_input_.stopRumble();
    ratings_alive_->store(false);
    ++*identify_token_;
    if (drm_stop_) drm_stop_->store(true);
    if (playtime_dirty_) library_state_dirty_ = true;
    profile_cancel_->store(true);
    saveJournal(); // The profile's week: the last minutes of a game still running.
    desktopSaveState(); rememberDesktopWindow(); rememberTvMonitor(); // The window's section, selection and placement.
    rememberPlace(); saveLibraryPreferences();
    if (settings_dirty_) saveSettings();
    shutdownMusicPlayer();
    alive_->store(false);
    shutdownNfc();
    if (remote_) remote_->stop(); // Phone access: its requests waiting on this thread give up.
    steam_rescan_->wake(); pc_watch_wake_->wake(); steam_apps_wake_->wake(); // Workers sleeping on change notifications.
    controller_rescan_->wake(); headphones_rescan_->wake();
    if (hwnd_) { KillTimer(hwnd_, foreground_scan_timer); KillTimer(hwnd_, awake_timer); }
    if (awake_ != Awake::none) keepAwake(Awake::none);
    if (game_index_) game_index_->stop(); // Saves the index on its way out.
    volume_monitor_.stop();
    friends_token_->store(UINT32_MAX);
    metadata_token_->store(UINT32_MAX);
    pc_token_->store(UINT32_MAX);
    { std::lock_guard lock(jobs_->mutex); }
    jobs_->wake.notify_all();
    { std::lock_guard lock(steam_sync_queue_->mutex); }
    steam_sync_queue_->wake.notify_all();
    // Each wake after its queue's lock: a worker between its `alive` check and its wait would
    // otherwise miss it, sleep on, and hold the shutdown for its whole budget.
    { std::lock_guard lock(store_jobs_->mutex); }
    store_jobs_->wake.notify_all();
    { std::lock_guard lock(plugin_jobs_->mutex); }
    plugin_jobs_->wake.notify_all();
    { std::lock_guard lock(artwork_jobs_->mutex); }
    artwork_jobs_->wake.notify_all();
    { std::lock_guard lock(music_jobs_->mutex); }
    music_jobs_->wake.notify_all();
    { std::lock_guard lock(game_activity_jobs_->mutex); }
    game_activity_jobs_->wake.notify_all();
    { std::lock_guard lock(running_scan_->mutex); } // A scan between its check and its wait still gets the wake-up.
    running_scan_->wake.notify_all();
    preview_.stop();
    { std::lock_guard lock(achievement_jobs_->mutex); achievement_jobs_->generation.fetch_add(1); achievement_jobs_->jobs.clear(); }
    achievement_jobs_->wake.notify_all();
    stopDashboardPoll();
    {
        std::lock_guard lock(saver_jobs_->mutex);
        saver_jobs_->generation.fetch_add(1);
    }
    saver_jobs_->wake.notify_all();
    // Workers poll `alive` at most every ~100 ms outside blocking I/O. The window is
    // already gone here, so this wait is invisible; a worker stuck in a network
    // read longer than the budget is released as before.
    work_.shutdown(std::chrono::milliseconds(1500));
}

bool Launcher::initialize(HWND hwnd) {
    hwnd_ = hwnd;
    fullscreen_ = true;
    const int windowed_width = 1540, windowed_height = 870;
    const int x = (GetSystemMetrics(SM_CXSCREEN) - windowed_width) / 2;
    const int y = (GetSystemMetrics(SM_CYSCREEN) - windowed_height) / 2;
    previous_rect_ = RECT{x, y, x + windowed_width, y + windowed_height};
    settings_ = loadAppSettings();
    { // Whose data this process runs on was decided before the window (main.cpp): the profile's folder names them.
        auto loaded = profiles::load(userConfigDirectory());
        profiles_.store = std::move(loaded.store);
        profiles_.damaged = loaded.damaged;
        const auto folder = profileDirectory();
        if (folder != userConfigDirectory()) profiles_.current = text_encoding::utf8Lenient(folder.filename().wstring());
        if (currentProfile().kind == profiles::Kind::child) {
            settings_.companion = false; // Never there.
            settings_.glance = false;    // News lead to the web.
            settings_.companion_remote = settings_.companion_remote && currentProfile().rules.phone;
        }
        loadPlayTime();
    }
    initializeAurelia();
    companionApplyHomes(); // Where they live, before anything reads their clocks.
    // The desktop window unless Tryb gry → "Launchme otwiera się jako" asks for Tryb TV.
    desktop_mode_ = !settings_.launch_tv_mode;
    audio_.setFocusWeight([this] { return focusWeight(); });
    audio_.setDesktop(desktop_mode_);
    if (desktop_mode_) {
        desktop_section_ = settings_.desktop_section.empty() ? std::string("all") : settings_.desktop_section;
        desktop_restore_key_ = settings_.desktop_game;
        desktopRestoreGroups();
    } else if (settings_.windowed) { toggleFullscreen(); settings_dirty_ = false; }
    else placeOnTvMonitor();
    if (settings_.autostart) applyAutostart(true); // The EXE may have moved since it was switched on.
    audio_.setMusicLevel(settings_.music_volume);
    audio_.suppressMusic(settings_.game_music);
    audio_.setGameMusicLevel(settings_.game_music_volume);
    audio_.setSoundtrackLevel(settings_.music_player_volume);
    applyUiSounds();
    prepareBootVideo();
    initializeMusic(); // Decode boot first, in parallel with renderer and library startup.
    if (!renderer_.initialize(hwnd)) {
        diagnostics::log("error", "Renderer initialization failed (Direct2D/DirectWrite/WIC): graphics driver or system components");
        return false;
    }
    profiler_.configure(); renderer_.profile(profiler_.enabled());
    applyLanguage(); // Before any row, shelf or tile text is built.
    {
        wchar_t module[MAX_PATH * 2]{};
        GetModuleFileNameW(nullptr, module, static_cast<DWORD>(std::size(module)));
        diagnostics::log("info", L"Start " + diagnostics::version() + L" " + module + (desktop_mode_ ? L" (desktop window)" : L" (Tryb TV)"));
    }
    if (settings_.load_failed) {
        diagnostics::log("error", "settings.ini could not be read; defaults in use");
        showNotification(NotificationKind::error, tr(L"Nie można odczytać ustawień"),
            tr(L"Używane są domyślne. Dotychczasowy plik zostanie zachowany jako settings.unreadable.ini."));
    }
    // A crash in the previous run: where its report is, and a plugin that caused it is switched off.
    if (const auto crash = diagnostics::takeUnseenCrash()) {
        const auto packages = (userConfigDirectory() / L"plugins" / L"packages").lexically_normal().wstring();
        const auto module = std::filesystem::path(crash->module).lexically_normal().wstring();
        if (!packages.empty() && module.size() > packages.size() &&
            CompareStringOrdinal(module.c_str(), static_cast<int>(packages.size()), packages.c_str(), static_cast<int>(packages.size()), TRUE) == CSTR_EQUAL) {
            const auto rest = std::filesystem::path(module.substr(packages.size() + 1));
            if (!rest.empty()) crashed_plugin_ = text_encoding::utf8(rest.begin()->wstring());
        }
        if (!crashed_plugin_.empty()) {
            diagnostics::log("error", "Previous run crashed in plugin " + crashed_plugin_ + "; it is switched off");
            showNotification(NotificationKind::error, tr(L"Plugin spowodował awarię i został wyłączony"),
                text_encoding::wide(crashed_plugin_) + L" · " + tr(L"Raport: ") + L"crashes\\" + crash->dump, 0, {NoticeTarget::Action::plugins});
        } else showNotification(NotificationKind::error, tr(L"Launcher zakończył się błędem"),
            tr(L"Raport: ") + (userConfigDirectory() / L"crashes" / crash->dump).wstring());
    }
    initializeLibraryPreferences();
    // The first start on a handheld (Steam Deck, ROG Ally, Legion Go…): Tryb handhelda on by itself;
    // Interfejs turns it off again, and it is never asked twice.
    if (!settings_.handheld_detected) {
        settings_.handheld_detected = true;
        settings_.handheld_mode = settings_.handheld_mode || handheld_detect_();
        if (settings_.handheld_mode && !settings_.panel_combined) settings_.panel_combined = settings_.handheld_panel = true;
        settings_dirty_ = true; settings_save_failed_ = false; settings_edited_ = std::chrono::steady_clock::now();
        if (settings_.handheld_mode) diagnostics::log("info", "Handheld detected: Tryb handhelda on");
    }
    renderer_.setDrawerStyle(settings_.drawer);
    renderer_.setFontFamily(settings_.font_family);
    renderer_.setHandheld(settings_.handheld_mode);
    renderer_.setTextSize(settings_.tv_text);
    renderer_.setCoverAccent(settings_.cover_accent_rgb);
    applyAccentColors();
    renderer_.setDesktopTheme(settings_.desktop_theme);
    applyScheme();
    renderer_.setDesktopGlass(settings_.desktop_glass);
    renderer_.setFocusGap(settings_.focus_gap);
    renderer_.setGlow(settings_.glow_level, settings_.glow_pulse, settings_.glow_trace, settings_.cover_art_glow);
    renderer_.setGlassSweep(settings_.glass_sweep);
    renderer_.setBackgroundGrid(settings_.background_grid, settings_.background_grid_style);
    renderer_.setWallpaperUpscale(settings_.wallpaper_upscale);
    renderer_.setArtworkFit(settings_.artwork_fit, settings_.artwork_clarity, settings_.backdrop_fade, settings_.artwork_zoom);
    setBackgrounds4k(settings_.backgrounds_4k);
    noteScreen();
    renderer_.setTileShape(settings_.tile_shape);
    renderer_.setPanelBorders(settings_.panel_borders);
    renderer_.setGlass(settings_.glass);
    renderer_.setGlassColour(settings_.glass_rgb, settings_.glass_rgb_level);
    renderer_.setHighQualityEffects(settings_.hq_effects);
    applyCrt();
    renderer_.setConsoleColors(settings_.console_colors);
    renderer_.setMetroLight(settings_.metro_light);
    applyWallpaper(); // Interfejs → Tapeta (src/app/wallpaper.cpp).
    applyDownloadLimit();
    applyLowMemory(); // System → Wydajność → Tryb niskiego zużycia RAM.
#ifndef LAUNCHME_UI_TEST
    // Kompresja grafik: compressed art kept on disk, so each picture is compressed once (tests
    // decode inline and keep nothing).
    renderer_.setTextureCache(userConfigDirectory() / L"textures");
#endif
    // Play a boot cue already decoded during renderer startup before initializing services.
    // Only consume our own audio payloads; do not reenter general window/input handling.
    MSG ready_audio{};
    while (PeekMessageW(&ready_audio, hwnd_, audio_message, audio_message, PM_REMOVE))
        onAudio(std::unique_ptr<AudioMessage>(reinterpret_cast<AudioMessage*>(ready_audio.lParam)));
    runtime_started_ = true;
    psfive_intro_ = true; // Starting on PSfive: its start-up intro (psfive_layout::intro), once.
    volume_monitor_.start(work_);
#ifdef _WIN32
    controller_input_.initialize(hwnd);
#else
    controller_input_.initialize(lm_window::sdlWindow(hwnd)); // SDL's window: the Steam Controller's focus check.
#endif
    controller_input_.steamController(settings_.steam_controller);
    readDualSenseStatus(); // The switch's state line and the Bluetooth offer.
    syncDualSenseDsxServer(); // Optional loopback DSX UDP (127.0.0.1:6969) mod receiver.
    configureGameOverlay();
    initializeControllerMonitor();
    initializeHeadphoneMonitor();
    initializeNfc();
    initMusicPlayer();
    initializeStore();
    initializePlugins();
    if (aurelia_active_) preview_.start(work_, hwnd_, [invoke = aurelia_transport_, alive = alive_](uint32_t app, uint64_t account) {
        aurelia::Request request{aurelia::Command::info, app}; request.language = i18n::steamLanguage();
        const auto reply = invoke ? invoke(request, [alive] { return !alive->load(); }, {}) : aurelia::Reply{};
        auto details = reply.ok ? aurelia::details(reply.data) : GameDetails{}; details.error = reply.error;
        if (reply.ok && invoke && alive->load()) {
            request.command = aurelia::Command::achievements;
            const auto response = invoke(request, [alive] { return !alive->load(); }, {});
            if (response.ok) { auto list = aurelia::achievements(response.data); earned::book().apply(earned::steamGame(app), std::to_string(account), list); details.achievements_total = list.total; details.achievements_unlocked = list.unlocked; }
        }
        return details;
    });
    else preview_.start(work_, hwnd_);
    openEarnedAchievements();
    initializeAchievements();
    initializeArtworkBrowser();
    initializeGog();
    initializeEpic();
    initializeAmazon();
    initializeXbox();
    loadCustomGames(); // Before the first shelves; file checks run on a worker.
    loadCachedItchLibrary();
    loadDrmFree();     // Likewise; folder scans start after the first library scans.
    loadApps();
    startRomScan();    // Gry emulowane: the ROM folder read on a worker (emulation_library.cpp).
    startLibraryWorker();
    startPcWatcher();
    SetTimer(hwnd_, awake_timer, 30000, nullptr);
    startSteamSync();
    initializeGameSessions();
    startGameIndex();
    companionAssetsStart(); // Her files: without them she stays off (fetched now when she was on).
    companionRemoteSync(); // Phone access, when switched on.
    phoneSync();
    restoreFrozenGames();
    game_pause::recover(userConfigDirectory() / L"overlay-pause.txt");
    announceImport();    // What a staged import brought in (applied by main before this).
    initializeUpdates(); // The previous update's old files away, its changes shown once; then a look for a newer one.
#ifndef _WIN32
    shortcutProgram(false); // The shortcuts' helper follows Launchme when it moved (a new AppImage).
#ifndef __APPLE__ // Proton's own; a Mac plays through Soju.
    compatRefreshDatabase();
    compatAutoUpdate();
#endif
    steamGamePendingWatch(); // Steam games' changes still waiting for Steam to close.
#endif
    if (desktop_mode_) { applyWindowMode(); buildDesktopSidebar(); } // The window's style and place; ShowWindow follows in main.cpp.
    if (!settings_.tour_done && !settings_.aurelia_intro_done) openAurelia(nullptr, true);
    else if (!desktop_mode_ && !settings_.tour_done) startTour(); // First start: the walkthrough over the loading home screen.
    if (profiles_.sign_in.start) openSignIn(true); // Above everything opened so far; the boot video plays before it.
    if (tour_.open || aurelia_ui_.open || whats_new_.open) cancelBootVideo();
    profiler_.startup(FrameProfiler::Startup::initialized);
    return true;
}

void Launcher::saveSessionState() {
    if (session_saved_) return; // WM_QUERYENDSESSION then WM_ENDSESSION: once is enough.
    session_saved_ = true;
    diagnostics::log("info", "Windows session ending: saving state");
    if (playtime_dirty_) { library_state_dirty_ = true; playtime_dirty_ = false; }
    desktopSaveState(); rememberDesktopWindow(); rememberTvMonitor(); rememberPlace();
    saveLibraryPreferences();
    if (library_writer_) library_writer_->flush(std::chrono::milliseconds(3000));
    if (settings_dirty_) saveSettings();
}

void Launcher::displayChanged() {
    if (closing_ || !hwnd_) return;
    if (coversMonitor()) {
        // Cover the monitor the window is on now (it may have a new size, or be another one); the
        // chosen startup monitor or remembered TV when it has just come back.
        const HMONITOR remembered = preferredStartupMonitor();
        MONITORINFO monitor{sizeof(monitor)};
        if (!GetMonitorInfoW(remembered ? remembered : MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST), &monitor)) return;
        const RECT& r = monitor.rcMonitor;
        RECT current{};
        GetWindowRect(hwnd_, &current);
        if (!EqualRect(&current, &r))
            SetWindowPos(hwnd_, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    } else if (desktop_mode_ && !IsZoomed(hwnd_) && !IsIconic(hwnd_)) {
        // A window left (partly) outside every monitor comes back onto the nearest one.
        RECT current{};
        GetWindowRect(hwnd_, &current);
        MONITORINFO monitor{sizeof(monitor)};
        if (!GetMonitorInfoW(MonitorFromRect(&current, MONITOR_DEFAULTTONEAREST), &monitor)) return;
        const RECT& work = monitor.rcWork;
        const LONG width = std::min(current.right - current.left, work.right - work.left);
        const LONG height = std::min(current.bottom - current.top, work.bottom - work.top);
        const LONG x = std::clamp(current.left, work.left, work.right - width);
        const LONG y = std::clamp(current.top, work.top, work.bottom - height);
        if (x != current.left || y != current.top || width != current.right - current.left || height != current.bottom - current.top)
            SetWindowPos(hwnd_, nullptr, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    resize();
}

void Launcher::resumedFromSleep() {
    if (closing_) return;
    diagnostics::log("info", "Resumed from sleep");
    audio_.recover();                // An output device that went away meanwhile.
    controller_input_.deviceChanged(nullptr); // Pads are probed again.
    noteFrozenDevicesChanged();      // Suspended games missed device changes during standby.
    moveSuspendedToDisk();           // Windows/GPU can page frozen games back into RAM after sleep.
    displayChanged();                // A TV may have come back in another mode.
    pokeRunningScan();
    // Woken by who knows whom: the PIN again, unless a game was left running.
    if (currentProfile().pin.set() && !anyActiveSession() && !profiles_.sign_in.open) showSignIn(true);
}

void Launcher::onAudio(std::unique_ptr<AudioMessage> message) {
    if (message->cue == SoundCue::music) {
        if (message->generation != music_jobs_->generation.load()) return;
        // Kept as the Polish key; the settings row translates it.
        music_status_ = message->clip.samples.empty() ? trKey(L"Nie znaleziono lub nie można odczytać pliku motywu. Wskaż folder dźwięków powyżej.") : L"";
        if (settingsOpen()) buildSettingsRows();
        audio_.setCue(message->cue, std::move(message->clip));
        return;
    }
    if (message->cue == SoundCue::achievement) { audio_.setCue(message->cue, std::move(message->clip)); return; }
    if (message->cue == SoundCue::open || message->cue == SoundCue::back || message->cue == SoundCue::start || message->cue == SoundCue::set_achievement) {
        // UI SFX's cues beside its focus one: dropped when another sound was chosen since.
        if (message->generation == sound_generation_[static_cast<size_t>(soundCueSlot(SoundCue::navigation))]) audio_.setCue(message->cue, std::move(message->clip));
        return;
    }
    const int slot = soundCueSlot(message->cue);
    if (slot < 0 || message->generation != sound_generation_[slot]) return;
    const bool preview = message->preview;
    const auto cue = message->cue;
    if (cue != SoundCue::boot && message->clip.samples.empty()) return;
    audio_.setCue(cue, std::move(message->clip));
    if (cue == SoundCue::boot) {
        if (preview) audio_.boot();
        else if (!boot_played_) {
            if (desktop_mode_) audio_.skipBoot();
            else if (!bootVideoActive() || boot_logo_seconds_ >= 0) audio_.boot(); // Over the logo; a video has its own sound.
        } // The desktop window starts silently; boot video holds music until it ends.
        boot_played_ = true;
    } else if (preview) {
        if (cue == SoundCue::toast) audio_.toast();
        else audio_.navigate(true);
    }
}

void Launcher::beginScreenTransition() {
    transition_screen_ = screen_;
    bool motion = runtime_started_ && !desktop_mode_ && !library_transition_ && settings_.screen_transitions;
#ifdef LAUNCHME_UI_TEST
    motion = screen_motion_for_test_ && settings_.screen_transitions;
#endif
    screen_transition_ = motion ? 0.04f : 1.0f;
    if (fadesWanted() && !detailsWindow() && details_window_progress_ <= 0) ++fade_serial_; // Szczegóły w oknie move on their own.
    if (motion) {
        arrived_ = 10.0f;
        snapCardsForTransition();
    }
}

void Launcher::syncScreenTransition() {
    if (screen_ != transition_screen_) {
        const bool store_tab_swap = stores_open_ &&
            ((screen_ == ScreenMode::store && transition_screen_ == ScreenMode::plugin_page) ||
             (screen_ == ScreenMode::plugin_page && transition_screen_ == ScreenMode::store));
        if (store_tab_swap) { transition_screen_ = screen_; return; }
        beginScreenTransition();
    }
}

void Launcher::snapCardsForTransition() {
    if (cards_.empty() || screen_ == ScreenMode::plugin_page || screen_ == ScreenMode::downloads) return;
    const auto view = renderer_.viewport();
    const bool grid = gridScreen(screen_);
    const bool rail = categoryRailActive();
    const float shelf_inset = rail ? category_rail::Layout{view.width, view.height}.right() : 0;
    const bool shelf_posters = shelfPosters();
    const float shelf_selected_mult = carousel::selectedFactor(shelf_posters, shelfScale());
    // Ostatnio grane fits on one line while its tiles keep their size (8 games and Wszystkie); with more
    // (Glance, Towarzyszka, Dodaj grę as tiles) it scrolls sideways like the other rows instead of shrinking.
    const bool fixed_row = !rail && category_ == 0 && !grid && carousel::fitsFixedRow(cards_.size(), view.width - shelf_inset, shelfScale(), shelf_selected_mult);
    const bool xmb = xmbActive(), flix = flixActive(), metro = metroActive(), psfive = psfiveActive(), list = libraryList();
    const bool psfive_buttons = psfive && (psfiveActions() || psfiveTopFocused() || psfiveDetailsShown());
    const float shelf_aspect = shelf_posters ? 2.0f / 3.0f : 1.0f;
    const bool mist = mistTop();
    const auto* banner = mist && shelfWideCard(selected_) ? art_.find(gameKey(cards_[selected_].game)) : nullptr;
    const mist_layout::Row mist_row{view.height, settings_.mist_compact, banner && (banner->landscape || banner->hero)};
    const bool steam_row = shelfSteamRow(); // Wygląd Steam: the first row's own geometry (steamTarget).
    const int grid_columns = library_layout::gridColumns(libraryView(), view.width, libraryPresentation()); // Siatka's option (0: by the width).
    const float grid_width = library_layout::gridCanvas(libraryView(), view.width), grid_start = library_layout::gridStart(libraryView()); // Katalog's list on the left.
    const bool finder_cards = finderShown();
    const float search_pad = (screen_ == ScreenMode::search || (screen_ == ScreenMode::library && library_controls_.search)) && !desktopActive() && !catalogShown() ? 22.0f : 0.0f;
    const float grid_head = (screen_ == ScreenMode::store && !desktopActive()) ? 36.0f :
        library_layout::gridHead(libraryView(), view.width, libraryPresentation()) + search_pad; // Siatka's collection tiles above the rows.
    const float compact_size = grid ? grid_layout::cell(grid_width, grid_columns) :
                               carousel::smallSize(cards_.size(), view.width - shelf_inset, fixed_row, shelfScale(), shelf_selected_mult);
    for (size_t i = 0; i < cards_.size(); ++i) {
        auto& card = cards_[i];
        float target_size = 0, target_x = 0, target_y = 0, delay = 0, aspect = 1;
        if (xmb) xmbTarget(i, target_x, target_y, target_size, aspect, delay);
        else if (flix) flixTarget(i, target_x, target_y, target_size, aspect, delay);
        else if (metro) metroTarget(i, target_x, target_y, target_size, aspect, delay);
        else if (psfive) psfiveTarget(i, target_x, target_y, target_size, aspect, delay);
        else if (snitchActive()) snitchTarget(i, target_x, target_y, target_size, aspect, delay);
        else if (glassyActive()) glassyTarget(i, target_x, target_y, target_size, aspect, delay);
        else if (stripsActive()) stripsTarget(i, target_x, target_y, target_size, aspect, delay);
        else if (showcaseActive()) showcaseTarget(i, target_x, target_y, target_size, aspect, delay);
        else if (bladesActive()) hubTarget(i, target_x, target_y, target_size, aspect, delay);
        else if (finder_cards) finderTarget(i, target_x, target_y, target_size, aspect);
        else if (libraryCarousel()) {
            const coverflow_layout::Layout flow{view.width, view.height, libraryView(), libraryPresentation().coverflow_cd};
            flow.target(i, selected_, target_x, target_y, target_size, aspect);
        } else if (list) {
            target_size = list_layout::thumb;
            target_x = library_layout::rowThumbLeft(libraryView(), view.width, view.height);
            target_y = list_layout::thumbTop(list_layout::top(i, grid_scroll_));
        } else if (libraryCinematic()) {
            library_layout::cinematicTarget(i, view.width, view.height, grid_scroll_, libraryPresentation(), target_x, target_y, target_size);
            aspect = cinematic_layout::aspect;
        } else if (libraryWall()) {
            wall_layout::target(i, selected_, view.width, grid_scroll_, library_controls_.search ? wall_layout::search_drop : 0.0f, target_x, target_y, target_size, aspect);
        } else if (libraryOverview()) {
            const int columns = libraryPresentation().overview_columns;
            target_size = overview_layout::cell(view.width, columns);
            target_x = overview_layout::x(i, view.width, columns);
            target_y = overview_layout::top(i, view.width, grid_scroll_, columns);
            aspect = overview_layout::aspect;
        } else if (libraryGridLandscape()) {
            target_size = landscape_grid::cell(grid_width, grid_columns);
            target_x = grid_start + landscape_grid::left(grid_width, i, grid_columns);
            target_y = landscape_grid::top(i, grid_width, grid_scroll_, grid_columns, grid_head);
            aspect = landscape_grid::aspect;
        } else if (libraryGridPosters()) {
            target_size = grid_layout::cell(grid_width, grid_columns) * 1.5f;
            target_x = grid_start + grid_layout::left(grid_width, i, grid_columns);
            target_y = grid_layout::top(i, grid_width, grid_scroll_, true, grid_columns, grid_head);
            aspect = 2.0f / 3.0f;
        } else {
            target_size = grid ? compact_size : (i == selected_ ? shelf_selected_mult * compact_size : compact_size) / shelf_aspect;
            target_x = grid ? grid_start + grid_layout::left(grid_width, i, grid_columns) :
                       shelf_inset + carousel::left(i, selected_, cards_.size(), view.width - shelf_inset, fixed_row, shelfScale(), shelf_selected_mult);
            if (!grid) aspect = shelf_aspect;
            target_y = grid ? grid_layout::top(i, grid_width, grid_scroll_, false, grid_columns, grid_head) :
                       carousel::bottom(view.height, settings_.shelves_lift, shelf_selected_mult * compact_size / shelf_aspect) - target_size - (quick_open_ ? 100.0f : 0.0f);
            if (mist && !grid) {
                target_size = mist_row.size();
                aspect = mist_row.aspect(i == selected_);
                target_x = mist_row.left(i, selected_);
                target_y = mist_row.top();
            } else if (steam_row && !grid) steamTarget(i, view, shelf_inset, target_x, target_y, target_size, aspect);
            if (rail) {
                if (i < selected_) target_x -= category_rail::Layout::hidden_card_offset;
                if (i != selected_) target_y -= category_rail::Layout::compact_lift;
            }
        }
        card.x = target_x;
        card.y = target_y;
        card.size = target_size;
        card.aspect = aspect;
        card.opacity = 1.0f;
        card.emphasis = i == selected_ && !quick_open_ && !snitchProfileFocused() && !placesFocused() && !flixRailFocused() && !mainTabsFocused() && !(metro && metro_tabs_) && !psfive_buttons && !searchBackFocused() && !libraryBandFocused() && !catalogFocused() &&
            !(libraryControls() && (library_controls_.focus >= 0 || library_controls_.open() ||
                                    (libraryOverview() && library_controls_.action >= 0))) ? 1.0f : 0.0f;
        if (renderer_.hasCover(i) || renderer_.hasPoster(i)) card.cover_opacity = 1.0f;
    }
}

void Launcher::tick() {
    const auto now = std::chrono::steady_clock::now();
    last_tick_ms_ = GetTickCount64();
    if (closing_) { frame_limit_ = 240; tickClose(now); return; } // The exit animation at the full rate.
    flixRailInset(); // Flix's rows start right of Pasek boczny while it is shown.
    pollMemory();
    pollGameFocus();
    pollTray();
    pollReturnFocus();
    pollStartupForeground(GetTickCount64());
    if (!pointer_hidden_ && pointerIdle() && GetForegroundWindow() == hwnd_) {
        // The mouse rests over Tryb TV: WM_SETCURSOR comes only with a move, so the pointer goes now.
        pointer_hidden_ = true;
        POINT cursor{};
        if (GetCursorPos(&cursor) && WindowFromPoint(cursor) == hwnd_) SetCursor(nullptr);
    }
    pollOverlayReturn();
    startRatings();
    pollLibrarySave();
    pollPluginGameViews();
    focusCouchCategory();
    showDualSenseOffer();
    showFullscreenNotice();
    pollLossless();
    pollCancelledLaunch(GetTickCount64());
    pollStillGames();
    tickFrozenMemory();
    pollJumpList();
    rememberPlace();
    if (library_state_dirty_ && !restore_pending_ && GetTickCount64() >= next_library_save_) {
        saveLibraryPreferences(); next_library_save_ = GetTickCount64() + 1000;
    }
    if (settings_dirty_ && !settings_save_failed_ && !settings_dragging_ &&
        std::chrono::duration<float>(now - settings_edited_).count() >= 0.35f) saveSettings();
    if (searching() && !pluginPageTyping() && !companionTyping() && search_dirty_ && // A plugin's field searches on Enter.
        std::chrono::duration<float>(now - search_edited_).count() >= (screen_ == ScreenMode::store ? 0.40f : 0.16f)) {
        if (screen_ == ScreenMode::store) searchStore(); else updateSearch(true);
    }
    releaseSearch();
    if (screen_ == ScreenMode::details && !details_loading_ && GetTickCount64() >= next_install_poll_) requestDetails();
    pollPluginPageRefresh();
    pollStoreHub();
    pollRecomps();
    pollRomm();
    pollPhone();
    tickDeviceStatus();
    tickEnergy();
    tickWeb();
    tickPresence();
    tickRefreshAsked();
    pollGlancePrefetch();
    pollPluginDownloads();
    pollPluginLibraries();
    aureliaPoll(GetTickCount64());
    pollDownloadArt();
    pollCompanionLife(); // Her life goes on in the background (her web reading), a look every ten minutes.
    const float dt = std::clamp(std::chrono::duration<float>(now - last_frame_).count(), 0.001f, 0.05f);
    last_frame_ = now;
    ui_motion::reduced = settings_.less_motion != 0;
    syncScreenTransition();
    const bool screen_transitioning = screen_transition_ < 1.0f;
    if (screen_transitioning) screen_transition_ = std::min(1.0f, screen_transition_ + dt / (screen_ == ScreenMode::details ? details_transition_duration : screen_transition_duration));
    const bool row_sliding = slide_age_ < 1;
    slide_age_ = std::min(1.0f, slide_age_ + ui_motion::part(dt, 0.24f));
    // The picture keeps its crop across navigation. Details gently approaches 101%
    // over several seconds; leaving eases back from the current scale, never snaps.
    const bool details_wallpaper = screen_ == ScreenMode::details && settings_.screen_transitions;
    const float wallpaper_target = details_wallpaper ? 1.01f : 1.0f;
    const bool wallpaper_moving = wallpaper_zoom_ != wallpaper_target;
    wallpaper_zoom_ += (wallpaper_target - wallpaper_zoom_) * ease(dt, details_wallpaper ? 0.45f : 2.4f);
    if (std::abs(wallpaper_zoom_ - wallpaper_target) < 0.0002f) wallpaper_zoom_ = wallpaper_target;
    arrived_ += dt;
    detail_ = std::min(1.0f, detail_ + ui_motion::part(dt, 1.0f / 1.7f));
    const bool startup_hold = startupHold(); // The libraries still re-sort the first row: the entrance waits.
    if (startup_hold) { arrived_ = 0; detail_ = 0; }
    library_focus_age_ += dt;
    if (pending_launch_) {
        launch_age_ += dt;
        launch_progress_ = (launchAnimationActive() || emulationIntroActive()) ? 0 : std::min(1.0f, launch_age_ / 0.52f);
        // A Steam account switch first restarts Steam (src/app/steam_install.cpp): the game waits for it.
        // So does the game's script before the launch (launch_scripts.cpp).
        if (!steam_switch_pending_ && !launch_script_wait_ && (launchAnimationActive() || emulationIntroActive() || launch_age_ >= 0.52f)) finishLaunch();
    } else launch_progress_ = std::max(0.0f, launch_progress_ - dt / 0.30f);
    tickLaunchAnimation(now);
    if (enter_held_ && !menu_open_ && !cards_.empty() &&
        std::chrono::duration<float>(now - enter_started_).count() >= enter_hold_seconds) {
        openContextMenu();
    }
    pollHoldGestures();
    pollIdentifyAccept();
    tickSettingsHold(now);
    pollFileBrowserPreview();
    pollCustomEditorPoster(); // Dodaj / Edytuj grę: the typed name's poster once typing rests.
    menu_progress_ += ((menu_open_ ? 1.0f : 0.0f) - menu_progress_) * ease(dt, 13.0f);
    // Edytuj metadane and Dodaj / Edytuj grę: in and out; a faded one lets its last state go.
    meta_motion_ += ((desktop_meta_.open ? 1.0f : 0.0f) - meta_motion_) * ease(dt, 15.0f);
    if (!desktop_meta_.open && meta_motion_ < 0.003f) { meta_motion_ = 0; if (meta_closing_.open) { meta_closing_ = {}; meta_closing_poster_ = {}; } }
    if (desktop_meta_.open && meta_motion_ > 0.997f) meta_motion_ = 1;
    editor_hold_ = custom_editor_.open ? 0.0f : std::max(0.0f, editor_hold_ - dt);
    if (editor_hold_ <= 0) editor_motion_ += ((custom_editor_.open ? 1.0f : 0.0f) - editor_motion_) * ease(dt, 15.0f);
    if (!custom_editor_.open && editor_motion_ < 0.003f) { editor_motion_ = 0; if (editor_closing_.open) { editor_closing_ = {}; editor_closing_poster_ = {}; } }
    if (custom_editor_.open && editor_motion_ > 0.997f) editor_motion_ = 1;
    aurelia_motion_ += ((aurelia_ui_.open ? 1.0f : 0.0f) - aurelia_motion_) * ease(dt, 15.0f);
    if (!aurelia_ui_.open && aurelia_motion_ < 0.003f) { aurelia_motion_ = 0; if (aurelia_closing_.open) aurelia_closing_ = {}; }
    if (aurelia_ui_.open && aurelia_motion_ > 0.997f) aurelia_motion_ = 1;
    // Siatka's collection tiles slide sideways to the focused one.
    band_slide_ += (band_slide_target_ - band_slide_) * ease(dt, 14.0f);
    if (std::abs(band_slide_target_ - band_slide_) < 0.5f) band_slide_ = band_slide_target_;
    if (keyboard_.open && !textFieldActive()) closeKeyboard(); // Its field closed (Esc, a click, a screen change).
    keyboard_progress_ += ((keyboard_.open ? 1.0f : 0.0f) - keyboard_progress_) * ease(dt, 14.0f);
    if (keyboard_progress_ < 0.002f) keyboard_progress_ = 0;
    quick_progress_ += ((quick_open_ ? 1.0f : 0.0f) - quick_progress_) * ease(dt, 18.0f);
    if (!quick_open_ && quick_progress_ < 0.003f) quick_progress_ = 0;
    if (quick_open_ && quick_progress_ > 0.997f) quick_progress_ = 1;
    snitch_profile_progress_ += ((snitchProfileFocused() ? 1.0f : 0.0f) - snitch_profile_progress_) * ease(dt, 7.0f);
    if (snitch_profile_progress_ < 0.002f) snitch_profile_progress_ = 0;
    if (desktop_mode_ && !gameOverlayOpen()) friends_progress_ = friends_open_ ? 1.0f : 0.0f;
    else friends_progress_ += ((friends_open_ ? 1.0f : 0.0f) - friends_progress_) * ease(dt, 7.0f);
    notifications_progress_ += ((notification_center_.open ? 1.0f : 0.0f) - notifications_progress_) * ease(dt, 9.0f);
    if (!notification_center_.open && notifications_progress_ < 0.003f) notifications_progress_ = 0;
    if (notification_center_.open && notifications_progress_ > 0.997f) notifications_progress_ = 1;
    category_menu_progress_ += ((category_menu_open_ ? 1.0f : 0.0f) - category_menu_progress_) * ease(dt, psfiveDropdown() ? 14.0f : 7.0f);
    const bool library_panels = libraryControls();
    const bool filters_open = library_panels && library_controls_.panel == library_ui::Panel::filters;
    const bool views_open = library_panels && library_controls_.panel == library_ui::Panel::views;
    library_menu_progress_ += ((filters_open ? 1.0f : 0.0f) - library_menu_progress_) * ease(dt, 13.0f);
    library_views_progress_ += ((views_open ? 1.0f : 0.0f) - library_views_progress_) * ease(dt, 7.0f);
    const float dropdown_target = views_open && library_controls_.view_dropdown ? 1.0f : 0.0f;
    library_dropdown_progress_ += (dropdown_target - library_dropdown_progress_) * ease(dt, 14.0f);
    if (std::abs(library_dropdown_progress_ - dropdown_target) < 0.002f) library_dropdown_progress_ = dropdown_target;
    if (!library_panels) library_menu_progress_ = library_views_progress_ = library_dropdown_progress_ = 0;
    // Quick scrolling in the library: vertical moves held for about a second, each soon after the last.
    const bool alphabetic_scroll = screen_ == ScreenMode::library && library_controls_.options.order == library_view::Order::alphabetical;
    const bool fast_scroll = alphabetic_scroll && !library_controls_.open() && library_controls_.focus < 0 &&
                             now - fast_scroll_at_ < std::chrono::milliseconds(480) &&
                             now - fast_scroll_started_ >= std::chrono::milliseconds(550);
    fast_scroll_alpha_ += ((fast_scroll ? 1.0f : 0.0f) - fast_scroll_alpha_) * ease(dt, fast_scroll ? 16.0f : 6.0f);
    if (!alphabetic_scroll) fast_scroll_alpha_ = 0;
    if (library_view::metadata(libraryPresentation()) || finderShown() || extraPreviewShown() || heroFactsShown() || psfiveSummaryShown() || mistSummaryShown() || showcaseActive()) requestPreview(); // The preview component debounces focus changes.
    // Library search field: unfolds under the title; typed text filters the games a moment later.
    const bool library_search = screen_ == ScreenMode::library && library_controls_.search;
    library_search_progress_ += ((library_search ? 1.0f : 0.0f) - library_search_progress_) * ease(dt, 12.0f);
    if (screen_ != ScreenMode::library) library_search_progress_ = 0;
    if (library_query_dirty_ && screen_ == ScreenMode::library && now - library_query_edited_ >= std::chrono::milliseconds(160)) applyLibraryQuery();
    const auto view = renderer_.viewport();
    if (category_menu_open_ && !psfiveDropdown()) {
        const float target = category_menu::top(view.height, category_titles_.size()) +
                             category_cursor_ * category_menu::row_height - category_menu_scroll_;
        category_highlight_y_ += (target - category_highlight_y_) * ease(dt, 13.0f);
    }
    const bool grid = gridScreen(screen_);
    const bool rail = categoryRailActive();
    const float shelf_inset = rail ? category_rail::Layout{view.width, view.height}.right() : 0;
    const bool shelf_posters = shelfPosters();
    const float shelf_selected_mult = carousel::selectedFactor(shelf_posters, shelfScale());
    // Ostatnio grane fits on one line while its tiles keep their size (8 games and Wszystkie); with more
    // (Glance, Towarzyszka, Dodaj grę as tiles) it scrolls sideways like the other rows instead of shrinking.
    const bool fixed_row = !rail && category_ == 0 && !grid && carousel::fitsFixedRow(cards_.size(), view.width - shelf_inset, shelfScale(), shelf_selected_mult);
    const bool glance_motion = tickGlance(dt);
    const bool screenshots_motion = tickScreenshots(dt);
    const bool companion_motion = tickCompanion(dt);
    const bool profile_motion = tickProfile(dt);
    const bool case_motion = tickBigBox(dt), manual_motion = tickGameManual(dt);
    tickGameIndex();
    tickEarnedAchievements();
    tickGameLight(dt);
    tickUpdates();
    bool needs_paint = scanning_ || startup_hold || detail_ < 1.0f || screen_transitioning || row_sliding || editor_hold_ > 0 || wallpaper_moving || glance_motion || screenshots_motion || companion_motion || profile_motion || case_motion || manual_motion ||
                       dashboardEditing() || (friends_open_ && !friends_list_ && media_.playing) ||
                       launch_progress_ > 0.003f || pending_launch_ || launchAnimationMoving(now) ||
                        (friends_progress_ > 0.003f && friends_progress_ < 0.997f) ||
                       (notifications_progress_ > 0.003f && notifications_progress_ < 0.997f) ||
                       (category_menu_progress_ > 0.003f && category_menu_progress_ < 0.997f) ||
                       (category_menu_open_ && !psfiveDropdown() && std::abs(category_highlight_y_ -
                            (category_menu::top(view.height, category_titles_.size()) +
                             category_cursor_ * category_menu::row_height - category_menu_scroll_)) > 0.18f) ||
                       (menu_progress_ > 0.003f && menu_progress_ < 0.997f) ||
                       (keyboard_progress_ > 0.003f && keyboard_progress_ < 0.997f) ||
                       (quick_progress_ > 0.003f && quick_progress_ < 0.997f) ||
                       (snitch_profile_progress_ > 0.003f && snitch_profile_progress_ < 0.997f) ||
                       (library_menu_progress_ > 0.003f && library_menu_progress_ < 0.997f) ||
                       (library_views_progress_ > 0.003f && library_views_progress_ < 0.997f) ||
                       (library_dropdown_progress_ > 0 && library_dropdown_progress_ < 1) ||
                       (library_search_progress_ > 0.003f && library_search_progress_ < 0.997f) ||
                       (fast_scroll_alpha_ > 0.003f && fast_scroll_alpha_ < 0.997f);
    needs_paint |= (meta_motion_ > 0 && meta_motion_ < 1) || (editor_motion_ > 0 && editor_motion_ < 1) || (aurelia_motion_ > 0 && aurelia_motion_ < 1) ||
                   band_slide_ != band_slide_target_;
    needs_paint |= tickCatalog(dt); // Katalog's list.
    const bool xmb = xmbActive(), flix = flixActive(), metro = metroActive(), psfive = psfiveActive(), list = libraryList();
    // Flix: a rest on a game of a poster row unfolds its tile (flixTarget follows flix_unfold_).
    if (flix) needs_paint |= tickFlixUnfold(now, dt);
    else { flix_unfold_ = 0; flix_unfold_index_ = SIZE_MAX; }
    // The buttons or the top bar have the focus: the focused tile keeps its size, not its outline.
    const bool psfive_buttons = psfive && (psfiveActions() || psfiveTopFocused() || psfiveDetailsShown());
    // Shelves of posters: 2:3 cards as wide as the square covers (so 1.5x as tall).
    const float shelf_aspect = shelf_posters ? 2.0f / 3.0f : 1.0f;
    const bool mist = mistTop();
    // Let quick navigation pass without widening each poster in turn.
    const auto* banner = mist && library_focus_age_ >= 0.16f && shelfWideCard(selected_) ? art_.find(gameKey(cards_[selected_].game)) : nullptr;
    const mist_layout::Row mist_row{view.height, settings_.mist_compact, banner && (banner->landscape || banner->hero)};
    const bool steam_row = shelfSteamRow(); // Wygląd Steam: the first row's own geometry (steamTarget).
    // Per frame, not per card: a library grid can hold thousands of cards.
    const int grid_columns = library_layout::gridColumns(libraryView(), view.width, libraryPresentation()); // Siatka's option (0: by the width).
    const float grid_width = library_layout::gridCanvas(libraryView(), view.width), grid_start = library_layout::gridStart(libraryView()); // Katalog's list on the left.
    const bool finder_cards = finderShown();
    const float search_pad = (screen_ == ScreenMode::search || (screen_ == ScreenMode::library && library_controls_.search)) && !desktopActive() && !catalogShown() ? 22.0f : 0.0f;
    const float grid_head = (screen_ == ScreenMode::store && !desktopActive()) ? 36.0f :
        library_layout::gridHead(libraryView(), view.width, libraryPresentation()) + search_pad; // Siatka's collection tiles above the rows.
    const float compact_size = grid ? grid_layout::cell(grid_width, grid_columns) :
                               carousel::smallSize(cards_.size(), view.width - shelf_inset, fixed_row, shelfScale(), shelf_selected_mult);
    const float ease_x = ease(dt, 12.0f), ease_size = ease(dt, 10.5f), ease_opacity = ease(dt, 8.0f), ease_cover = ease(dt, 7.0f);
    const auto entrance = settings_.tile_entrance;
    // A move while the tiles still grow in (the grow entrance places them at their targets, which a
    // new focus just moved): the entrance ends there and every tile glides on from where it is,
    // instead of the row jumping at once. A focus restored before the tiles appear keeps the wave.
    constexpr float grow_entrance_end = 0.28f + 0.85f + 0.72f; // lead + longest delay + grow (below).
    if (entrance == AppSettings::TileEntrance::grow && selected_ != entrance_selected_ && arrived_ > 0.3f && arrived_ < grow_entrance_end)
        arrived_ = grow_entrance_end;
    // PSfive at start-up (psfive_layout::intro): the same, a move ends the intro where the tiles are.
    const bool psfive_intro = psfiveIntro();
    if (psfive_intro && selected_ != entrance_selected_ && arrived_ > 0.3f && arrived_ < psfive_layout::intro::end)
        arrived_ = psfive_layout::intro::end;
    entrance_selected_ = selected_;
    // One spring for the lift, rather than stacking the slow drawer fade and
    // card easing. About 95% of the 100px movement completes in 170ms.
    const float ease_y = ease(dt, quick_open_ || quick_progress_ > 0.003f ? 18.0f : 9.0f);
    // Siatka's collection tiles follow the scroll at the cards' rate (their tiles ease the same way).
    if (libraryBandShown() && arrived_ > 0.05f) {
        band_scroll_ += (grid_scroll_ - band_scroll_) * ease_y;
        if (std::abs(grid_scroll_ - band_scroll_) < 0.5f) band_scroll_ = grid_scroll_;
        else needs_paint = true;
    } else band_scroll_ = grid_scroll_; // Shown fresh: in place at once.
    float focus_x = 0, focus_y = 0, focus_w = 0, focus_h = 0; // The focused card's resting rectangle.
    needs_paint |= tickBlades(dt);
    if (!gameOverlayOpen()) needs_paint |= tickPanel(dt);
    needs_paint |= tickFinder(dt);
    if (const float wanted = detailsWindow() ? 1.0f : 0.0f; details_window_progress_ != wanted) {
        details_window_progress_ = !wanted || !settings_.screen_transitions ? wanted : std::min(1.0f, details_window_progress_ + ui_motion::part(dt, 0.22f));
        needs_paint = true;
    }
    if (screen_ == ScreenMode::details) {
        for (size_t i = 0; i < detail_pill_expand_.size(); ++i) {
            const int act = details_layout::pill_action + static_cast<int>(i);
            const float wanted = (detail_action_ == act || detail_hover_ == act) ? 1.0f : 0.0f;
            if (detail_pill_expand_[i] != wanted) {
                const float step = !settings_.screen_transitions ? 1.0f : ui_motion::part(dt, 0.16f);
                detail_pill_expand_[i] = wanted > detail_pill_expand_[i]
                    ? std::min(wanted, detail_pill_expand_[i] + step)
                    : std::max(wanted, detail_pill_expand_[i] - step);
                needs_paint = true;
            }
        }
    } else {
        detail_pill_expand_.fill(0.0f);
    }
    if (psfiveActive() && psfiveButtons()) {
        const float wanted = (psfive_action_ == psfive_layout::action_count || psfive_action_hover_ == psfive_layout::action_count) ? 1.0f : 0.0f;
        if (psfive_pill_expand_ != wanted) {
            const float step = !settings_.screen_transitions ? 1.0f : ui_motion::part(dt, 0.16f);
            psfive_pill_expand_ = wanted > psfive_pill_expand_
                ? std::min(wanted, psfive_pill_expand_ + step)
                : std::max(wanted, psfive_pill_expand_ - step);
            needs_paint = true;
        }
    } else {
        psfive_pill_expand_ = 0.0f;
    }
    needs_paint |= refreshPlaces();
    if (metro) { // The Metro tab strip glides with the pages.
        const float page = static_cast<float>(metro_page_);
        metro_tab_ += (page - metro_tab_) * ease_x;
        if (std::abs(page - metro_tab_) > 0.001f) needs_paint = true; else metro_tab_ = page;
    }
    const bool desktop = desktopActive(); // Its grid moves on its own (tickDesktop).
    if (desktop) needs_paint |= tickDesktop(dt);
    else if (desktopPageDocked()) needs_paint |= tickDesktopChrome(dt); // The sidebar beside a page.
    needs_paint |= tickDesktopSheet(dt); // Ustawienia as a desktop dialog: its scroll and caret.
    tickDownloadBars(dt, needs_paint);   // Pobierania: the bars glide to the stores' samples.
    needs_paint |= themeAnimate(dt);     // Dostosuj wygląd: its motion, and its return from the wallpaper picker.
    needs_paint |= tickDesktopDialog();  // Kolekcje, Dodaj grę, Zidentyfikuj grę: the caret.
    needs_paint |= custom_editor_.open && renderer_.customPosterPending(); // Its poster shows once decoded.
    needs_paint |= desktop_meta_.open && renderer_.dialogImagesPending(); // Edytuj metadane's poster, Identyfikuj grę's pictures.
    if (favorite_pulse_ > 0.0f) {
        favorite_pulse_ = std::max(0.0f, favorite_pulse_ - dt / 0.22f);
        needs_paint = true;
    }
    if (settingsOpen()) {
        const auto page = settingsPage();
        if (page != settings_toggles_page_) { settings_toggles_page_ = page; settings_toggles_.clear(); }
        for (const auto& item : settings_rows_) {
            if (item.control != settings_ui::Control::toggle &&
                item.control != settings_ui::Control::platform) continue;
            const float target = item.checked ? 1.0f : 0.0f;
            const auto [it, inserted] = settings_toggles_.try_emplace(settingsToggleKey(item), target);
            if (!inserted) {
                if (std::abs(it->second - target) > 0.004f) { it->second += (target - it->second) * ease(dt, 18.0f); needs_paint = true; }
                else it->second = target;
            }
        }
    } else if (!settings_toggles_.empty()) {
        settings_toggles_.clear();
        settings_toggles_page_.clear();
    }
    // A library already in place steps only the rows near the screen, however many games there are: those around
    // where the scroll is now, around where it goes, and between. The others wait out of sight (GameCard::parked).
    grid_lag_ = (grid_lag_ + grid_scroll_ - grid_lag_scroll_) * (1 - ease_y); // What the cards still have to go.
    grid_lag_scroll_ = grid_scroll_;
    if (std::abs(grid_lag_) < 0.1f) grid_lag_ = 0;
    const bool step_cards = !desktop && screen_ != ScreenMode::plugin_page && screen_ != ScreenMode::downloads && !artworkOpen() && !glanceOpen() && !screenshotsOpen() && !companionOpen();
    const bool near_only = step_cards && grid && !finder_cards && !libraryCarousel() && arrived_ > 3.5f && cards_.size() > 400;
    size_t near_first = 0, near_end = cards_.size(), walk_first = 0, walk_end = step_cards ? cards_.size() : 0;
    if (near_only) {
        const auto [first, end] = gridCards();
        const auto [now_first, now_end] = library_layout::visibleRange(libraryView(), cards_.size(), view.width, view.height,
                                                                       std::max(0.0f, grid_scroll_ - grid_lag_), libraryPresentation());
        const size_t span = std::max<size_t>(end > first ? end - first : 0, 24);
        near_first = std::min(first, now_first);
        near_first = near_first > span ? near_first - span : 0;
        near_end = std::min(cards_.size(), std::max(end, now_end) + span);
        walk_first = std::min(near_first, grid_near_.first);
        walk_end = std::min(cards_.size(), std::max(near_end, grid_near_.second));
    }
    if (step_cards) grid_near_ = near_only ? std::pair{near_first, near_end} : std::pair{size_t{0}, SIZE_MAX};
    const size_t walked = walk_end - walk_first;
    const bool focus_apart = near_only && selected_ < cards_.size() && (selected_ < walk_first || selected_ >= walk_end);
    for (size_t step = 0; step < walked + (focus_apart ? 1 : 0); ++step) {
        const size_t i = step < walked ? walk_first + step : selected_;
        auto& card = cards_[i];
        if (i != selected_ && (i < near_first || i >= near_end)) {
            card.parked = true; card.y = -100000; card.opacity = 1;
            continue;
        }
        float target_size = 0, target_x = 0, target_y = 0, delay = 0, aspect = 1;
        if (xmb) xmbTarget(i, target_x, target_y, target_size, aspect, delay);
        else if (flix) flixTarget(i, target_x, target_y, target_size, aspect, delay);
        else if (metro) metroTarget(i, target_x, target_y, target_size, aspect, delay);
        else if (psfive) psfiveTarget(i, target_x, target_y, target_size, aspect, delay);
        else if (snitchActive()) snitchTarget(i, target_x, target_y, target_size, aspect, delay);
        else if (glassyActive()) glassyTarget(i, target_x, target_y, target_size, aspect, delay);
        else if (stripsActive()) stripsTarget(i, target_x, target_y, target_size, aspect, delay);
        else if (showcaseActive()) showcaseTarget(i, target_x, target_y, target_size, aspect, delay);
        else if (bladesActive()) hubTarget(i, target_x, target_y, target_size, aspect, delay);
        else if (finder_cards) finderTarget(i, target_x, target_y, target_size, aspect);
        else if (libraryCarousel()) {
            const coverflow_layout::Layout flow{view.width, view.height, libraryView(), libraryPresentation().coverflow_cd};
            flow.target(i, selected_, target_x, target_y, target_size, aspect);
            delay = std::min<size_t>(i > selected_ ? i - selected_ : 0, 8) * 0.035f;
        } else if (list) {
            target_size = list_layout::thumb;
            target_x = library_layout::rowThumbLeft(libraryView(), view.width, view.height);
            target_y = list_layout::thumbTop(list_layout::top(i, grid_scroll_));
            delay = std::min<size_t>(i, 10) * 0.03f;
        } else if (libraryCinematic()) {
            library_layout::cinematicTarget(i, view.width, view.height, grid_scroll_, libraryPresentation(), target_x, target_y, target_size);
            aspect = cinematic_layout::aspect;
            delay = std::min<size_t>(i, 10) * 0.03f;
        } else if (libraryWall()) {
            wall_layout::target(i, selected_, view.width, grid_scroll_, library_controls_.search ? wall_layout::search_drop : 0.0f, target_x, target_y, target_size, aspect);
            delay = std::min<size_t>(i, 12) * 0.025f;
        } else if (libraryOverview()) {
            const int columns = libraryPresentation().overview_columns;
            target_size = overview_layout::cell(view.width, columns);
            target_x = overview_layout::x(i, view.width, columns);
            target_y = overview_layout::top(i, view.width, grid_scroll_, columns);
            aspect = overview_layout::aspect;
            delay = std::min<size_t>(i, 12) * 0.025f;
        } else if (libraryGridLandscape()) {
            target_size = landscape_grid::cell(grid_width, grid_columns);
            target_x = grid_start + landscape_grid::left(grid_width, i, grid_columns);
            target_y = landscape_grid::top(i, grid_width, grid_scroll_, grid_columns, grid_head);
            aspect = landscape_grid::aspect;
            delay = std::min<size_t>(i, 10) * 0.035f;
        } else if (libraryGridPosters()) {
            target_size = grid_layout::cell(grid_width, grid_columns) * 1.5f;
            target_x = grid_start + grid_layout::left(grid_width, i, grid_columns);
            target_y = grid_layout::top(i, grid_width, grid_scroll_, true, grid_columns, grid_head);
            aspect = 2.0f / 3.0f;
            delay = std::min<size_t>(i, 10) * 0.035f;
        } else {
            target_size = grid ? compact_size : (i == selected_ ? shelf_selected_mult * compact_size : compact_size) / shelf_aspect;
            target_x = grid ? grid_start + grid_layout::left(grid_width, i, grid_columns) :
                       shelf_inset + carousel::left(i, selected_, cards_.size(), view.width - shelf_inset, fixed_row, shelfScale(), shelf_selected_mult);
            if (!grid) aspect = shelf_aspect;
            target_y = grid ? grid_layout::top(i, grid_width, grid_scroll_, false, grid_columns, grid_head) :
                       carousel::bottom(view.height, settings_.shelves_lift, shelf_selected_mult * compact_size / shelf_aspect) - target_size - (quick_open_ ? 100.0f : 0.0f);
            if (mist && !grid) {
                target_size = mist_row.size();
                aspect = mist_row.aspect(i == selected_);
                target_x = mist_row.left(i, selected_);
                target_y = mist_row.top();
            } else if (steam_row && !grid) steamTarget(i, view, shelf_inset, target_x, target_y, target_size, aspect);
            if (rail) {
                // Keep earlier covers (including their shadows) behind the rail's clip.
                if (i < selected_) target_x -= category_rail::Layout::hidden_card_offset;
                // The selected title sits beside the large cover, under the compact row.
                if (i != selected_) target_y -= category_rail::Layout::compact_lift;
            }
            // The entry wave starts at the card before the focus: a shelf remembered far to the
            // right shows its focused card at once, not after every card off screen to the left.
            const size_t wave_first = fixed_row || !selected_ ? 0 : selected_ - 1;
            delay = grid ? std::min<size_t>(i, 10) * 0.035f : static_cast<float>(i > wave_first ? i - wave_first : 0) * 0.09f;
        }
        if ((mist || libraryWall() || stripsActive() || bladesActive()) && card.size > 0 && std::abs(card.aspect - aspect) > 0.001f) {
            card.aspect += (aspect - card.aspect) * ease_x;
            needs_paint = true;
        } else card.aspect = aspect;
        if (i == selected_) { focus_x = target_x; focus_y = target_y; focus_w = target_size * aspect; focus_h = target_size; }
        const float emphasis = i == selected_ && !quick_open_ && !snitchProfileFocused() && !placesFocused() && !flixRailFocused() && !mainTabsFocused() && !(metro && metro_tabs_) && !psfive_buttons && !searchBackFocused() && !libraryBandFocused() && !catalogFocused() &&
            !(libraryControls() && (library_controls_.focus >= 0 || library_controls_.open() ||
                                    (libraryOverview() && library_controls_.action >= 0))) ? 1.0f : 0.0f; // Przegląd: its panel's buttons.
        // PSfive at start-up: the row slides in from the right, small, tile after tile, then the first
        // grows to its focused size and the others move aside for it (psfive_layout::intro).
        if (psfive_intro && arrived_ < psfive_layout::intro::end) {
            namespace intro = psfive_layout::intro;
            const int offset = static_cast<int>(i) - static_cast<int>(selected_);
            card.y = target_y;
            if (offset < 0) { // Before the focus: out of view under the left margin; they come in after.
                card.x = target_x; card.size = target_size; card.opacity = 0; card.emphasis = 0;
                needs_paint = true;
                continue;
            }
            const float scale = psfiveScale(), grown = intro::growth(arrived_);
            const float small_size = psfive_layout::tileSize(false, scale);
            // Its place in a row of small tiles, then its place once the first is large.
            const float small_x = psfive_layout::rowAnchor(selected_, scale) + offset * (psfive_layout::tile + psfive_layout::gap) * scale;
            const float rest_x = std::lerp(small_x, target_x, grown);
            const float in = intro::slideIn(arrived_, offset);
            card.x = std::lerp(rest_x + view.width * 0.75f, rest_x, in);
            card.size = offset == 0 ? std::lerp(small_size, target_size, grown) : target_size;
            card.opacity = std::clamp(in * 2.5f, 0.0f, 1.0f);
            card.emphasis = emphasis * std::clamp(grown, 0.0f, 1.0f);
            if (renderer_.hasCover(i) || renderer_.hasPoster(i)) card.cover_opacity = 1.0f;
            needs_paint = true;
            continue;
        }
        // The entrance of a fresh screen (Interfejs → Pojawianie się kafli; arrived_ restarts with a new list).
        if (entrance == AppSettings::TileEntrance::grow) {
            // PS5-like: the screen first stands empty for a moment (only its background), then every
            // tile grows from its own centre after the one before it, slowly, with a soft settle; the
            // focused one already has its focus size and outline, so nothing grows after. The wave is
            // capped so a long row is in place within about 1.8 s.
            constexpr float lead = 0.28f, grow_seconds = 0.72f, grow_from = 0.62f, stagger = 1.35f, longest = 0.85f;
            delay = (entrance_lead_ ? lead : 0.0f) + std::min(delay * stagger, longest);
            const float t = (arrived_ - delay) / grow_seconds;
            if (t < 1) {
                const float u = std::clamp(t, 0.0f, 1.0f) - 1, overshoot = 0.9f;
                const float curve = t <= 0 ? 0.0f : 1 + (overshoot + 1) * u * u * u + overshoot * u * u; // Back-out.
                const float scale = grow_from + (1 - grow_from) * curve, w = target_size * aspect;
                card.size = target_size * scale;
                card.x = target_x + w * (1 - scale) * 0.5f;
                card.y = target_y + target_size * (1 - scale) * 0.5f + 10 * (1 - curve); // A slight rise as it grows.
                const float shown = std::clamp(t * 1.8f, 0.0f, 1.0f);
                card.opacity = shown * shown * (3 - 2 * shown);
                card.emphasis = emphasis;
                if (renderer_.hasCover(i) || renderer_.hasPoster(i)) card.cover_opacity = 1.0f;
                needs_paint = true;
                continue;
            }
            if (card.size == 0) { card.x = target_x; card.y = target_y; card.size = target_size; } // Added later: in place.
        } else if (entrance == AppSettings::TileEntrance::none) {
            if (card.size == 0 || arrived_ < 0.05f) { card.x = target_x; card.y = target_y; card.size = target_size; card.opacity = 1; card.emphasis = emphasis; }
        } else {
            // Rising from below, a little smaller, one after another.
            if (card.size == 0) {
                card.x = target_x;
                card.y = target_y + 28.0f;
                card.size = target_size * 0.94f;
            }
            if (arrived_ < delay) {
                card.x = target_x;
                card.y = target_y + 28.0f;
                card.size = target_size * 0.94f;
                card.opacity = 0;
                needs_paint = true;
                continue;
            }
        }
        if (card.parked) { // Near the screen again: where it would be by now.
            card.parked = false;
            card.x = target_x; card.y = target_y + (grid ? grid_lag_ : 0); card.size = target_size; card.emphasis = emphasis;
        }
        if (cards_wait_ <= 0) {
            card.x += (target_x - card.x) * ease_x;
            card.y += (target_y - card.y) * ease_y;
            card.size += (target_size - card.size) * ease_size;
        }
        card.emphasis += (emphasis - card.emphasis) * ease_size;
        if (std::abs(card.emphasis - emphasis) > 0.002f) needs_paint = true;
        const bool steelbook = libraryCoverflow() || (libraryListPlus() && libraryPresentation().list_plus_steelbook);
        if (steelbook) {
            if (libraryCoverflow()) { // Lista+ has the finish without the disc.
                const float disc = emphasis > 0 && !menu_open_ && !pending_launch_ && library_focus_age_ >= 0.85f ? 1.0f : 0.0f;
                card.disc += (disc - card.disc) * ease(dt, disc > 0 ? 4.5f : 14.0f);
                if (i != selected_ && i != selected_ + 1 && card.disc < 0.003f) renderer_.releaseDisc(i);
                if (std::abs(card.disc - disc) > 0.002f || library_focus_age_ < 0.85f) needs_paint = true;
            }
            // Every selection turns the plain print into a steelbook (0 -> 100% in 0.9 s, after a
            // short hold so fast scrolling does not flash); leaving the poster fades it quicker.
            // Lista+'s poster stays the selected game's while the top bar or the view drawer has
            // the focus, so its finish stays too (switching the option shows it at once).
            const bool finish = libraryListPlus() ? i == selected_ && !quick_open_ && !menu_open_ : emphasis > 0;
            const float previous = card.steelbook;
            if (!finish) card.steelbook = std::max(0.0f, card.steelbook - dt / 0.35f);
            else if (library_focus_age_ >= 0.15f) card.steelbook = std::min(1.0f, card.steelbook + dt / 0.9f);
            if (card.steelbook != previous || (finish && library_focus_age_ < 0.15f)) needs_paint = true;
        } else if (card.steelbook > 0) {
            card.steelbook = 0;
            needs_paint = true;
        }
        card.opacity += (1.0f - card.opacity) * ease_opacity;
        // Bound cover = its bytes arrived (the renderer shares art_'s buffer); no key lookup per frame.
        if (renderer_.hasCover(i) || renderer_.hasPoster(i)) {
            card.cover_opacity += (1.0f - card.cover_opacity) * ease_cover;
            if (card.cover_opacity < 0.995f) needs_paint = true;
        }
        if (std::abs(card.x - target_x) > 0.12f || std::abs(card.y - target_y) > 0.12f ||
            std::abs(card.size - target_size) > 0.12f || card.opacity < 0.995f)
            needs_paint = true;
    }
    if (cards_wait_ > 0) { cards_wait_ -= dt; needs_paint = true; }
    if (enter_held_ && !menu_open_ && !cards_.empty()) needs_paint = true; // The held tile charges.
    // The fresh screen's wave has played: later rebuilds (another shelf, a filter) start at once.
    if (entrance_lead_ && !desktop && !cards_.empty() && arrived_ > 2.2f) entrance_lead_ = false;
    // The start-up intro plays once: on the first PSfive row, not after another screen or category.
    if (psfive_intro_ && ((psfive && !cards_.empty() && arrived_ >= psfive_layout::intro::end) ||
        (!desktop_mode_ && settings_.home_layout == AppSettings::HomeLayout::psfive && screen_ != ScreenMode::shelves) ||
        settings_.home_layout != AppSettings::HomeLayout::psfive)) psfive_intro_ = false;
    if (bladesActive() && placesFocused()) {
        const auto cells = hubLayout().grid().cells(places_.size());
        if (place_focus_ >= 0 && place_focus_ < static_cast<int>(cells.size())) {
            const auto& cell = cells[static_cast<size_t>(place_focus_)];
            focus_x = cell.left; focus_y = cell.top; focus_w = cell.right - cell.left; focus_h = cell.bottom - cell.top;
        }
    }
    if (!desktop) animateFocus(dt, focus_x, focus_y, focus_w, focus_h, needs_paint);
    else if (!gameOverlayOpen()) animateMenuFocus(dt, needs_paint); // The Znajomi page's frame and scroll; over a game the overlay steps them.
    tickTour(dt, needs_paint);
    tickSignIn(dt, needs_paint);
    tickPlayTime(dt);
    if (settingsOpen()) {
        needs_paint |= settings_preview_.tick(GetTickCount64());
        if (settings_flash_row_ >= 0) {
            if (now >= settings_flash_until_ || settingsPage() != settings_flash_page_) settings_flash_row_ = -1;
            needs_paint = true;
        }
    }
    else { settings_preview_.focus(-1, GetTickCount64()); settings_hover_row_ = -1; settings_flash_row_ = -1; }
    // The Settings picker fading in or out (paint.cpp).
    if (settingsOpen() && (settingsPicking() != settings_picker_open_ || GetTickCount64() - settings_picker_changed_ < 220)) needs_paint = true;
    // Continuous parallax/glow follows the frame clock, not a second 30Hz gate, but
    // only while someone is watching: launcher in the foreground and either recent
    // input or a visible activity (spinning install disc, search caret, scan).
    // Otherwise frames are painted only for real state changes - no GPU work while
    // a game runs or the screen idles. Static panels always repaint on change only.
    const bool visible_activity = searching() || scanning_ || (gogInstallOpen() && (gog_install_ui_.snapshot.busy() || steamInstallMoving())) ||
        (recompOpen() && recomps_.ui.stage == recomps_ui::Stage::running) || (emuSetupOpen() && (emu_setup_.plan || emu_setup_.searching || emu_setup_.looking)) ||
        cardsInstalling().moving;
    const bool watched = windowWatched();
    const bool active_view = watched && (now - last_input_ < std::chrono::seconds(60) || visible_activity);
    if (active_view) ambient_time_ += dt;
    const bool ambient = active_view && !(custom_editor_.open && renderer_.hasEditorScene());
    // The desktop library repaints only for its own motion and visible activity (an install's bar).
    if ((ambient && !desktop && !cards_.empty() && (screen_ == ScreenMode::shelves || screen_ == ScreenMode::platform_games ||
        screen_ == ScreenMode::details || grid)) || (ambient && desktop && visible_activity) || (ambient && searching()) ||
        (ambient && !desktop && (quick_open_ || quick_progress_ > 0.003f || snitch_profile_progress_ > 0.003f)) || // The quick bar's focus ring light travels.
        profiler_.overlay() || profiler_.fpsNeedsDecayPaint() || renderer_.animating())
        needs_paint = true;
    const auto input_started = std::chrono::steady_clock::now();
#ifdef LAUNCHME_UI_TEST
    const bool read_pads = real_pads_;
#else
    constexpr bool read_pads = true;
#endif
    if (!guide_timer_active_) { if (read_pads) controller(); tickGameOverlay(GetTickCount64()); }
    else if (gameOverlayOpen()) tickGameOverlay(GetTickCount64());
    autoKeyboard();
    pollGameOverlay();
    const auto input_finished = std::chrono::steady_clock::now();
    pollDevices();
    pollDevicePopup();
    syncSettingsDevices();
    pollSettingsDevices();
    tickDualSenseDirectTest();
    pollGog();
    tickGogComet();
    pollEpic();
    pollGiveaways();
    if (profiles_.art_due && runtime_started_ && GetTickCount64() >= profiles_.art_next) rememberSignInArt();
    if (store_updates_at_ && last_tick_ms_ >= store_updates_at_) checkStoreUpdates();
    pollAmazon();
    pollXbox();
    pollGogInstall();
    pumpInstallQueue();
    pollPcInstallations();
    pollDrmFree();
    followSteamInstall();
    if (gogInstallOpen() && (gog_install_ui_.snapshot.busy() || steamInstallMoving())) {
        needs_paint = true;
        if (last_tick_ms_ >= install_art_at_) { install_art_at_ = last_tick_ms_ + 1000; requestInstallArt(); }
    }
    if (emuSetupOpen() && (emu_setup_.plan || emu_setup_.searching || emu_setup_.looking)) needs_paint = true; // The marks turn.
    if (recompOpen() && recomps_.job) needs_paint = true; // The disc turns in the drive.
    // Pobierania follows the sources four times a second while it is open.
    if (downloadsOpen()) {
        const auto stamp = std::chrono::steady_clock::now();
        if (stamp - downloads_refreshed_ >= std::chrono::milliseconds(250)) { downloads_refreshed_ = stamp; refreshDownloads(); }
        // Active transfers animate the PS5-style glowing leading dot and wave on the progress bar.
        if (std::any_of(downloads_state_.rows.begin(), downloads_state_.rows.end(), [](const auto& row) { return row.moving; }))
            needs_paint = true;
    }
    // Aurelia's roster came without statuses: ask again (the third time after reconnecting the daemon).
    if (friends_retry_at_ != std::chrono::steady_clock::time_point{} && std::chrono::steady_clock::now() >= friends_retry_at_) {
        friends_retry_at_ = {};
        if (friends_open_ && aurelia_active_ && !friends_loading_) {
            const bool reconnect = ++friends_retries_ == 3;
            if (reconnect) aureliaRequest({aurelia::Command::reconnect}, [](Launcher& app, aurelia::Reply) { if (app.friends_open_) app.loadFriends(true); });
            else loadFriends(true);
            needs_paint = true;
        }
    }
    // Drawer clock (and PSfive's in its top bar): one repaint when the displayed minute changes,
    // also while idle. The local time is read at most once a second (and right at the minute boundary).
    if ((friends_open_ && !friends_list_) || (psfive && settings_.psfive_clock) || snitchActive() || bladesActive() || (glassyActive() && settings_.glassy_clock)) {
        const auto ms = GetTickCount64();
        if (ms >= clock_check_at_) {
            const auto local = local_time_();
            if (drawer_clock::minute(local) != clock_minute_) needs_paint = true;
            clock_check_at_ = ms + std::min(1000u, drawer_clock::millisecondsToNextMinute(local) + 2);
        }
    }
    volume_monitor_.watched(watched); // Its indicator is seen only while the launcher is in front.
    pollVolume();
    const auto system_finished = std::chrono::steady_clock::now();
    if (!notifications_.empty()) {
        // An error raised while a game (or another app) is in front waits until the launcher is
        // seen again instead of expiring unseen behind it; other toasts keep their time.
        if (notifications_.front().kind != NotificationKind::error || watched) notifications_.front().age += dt;
        if (notifications_.front().age >= notificationLifetime(notifications_.front())) notifications_.pop_front();
        if (watched) needs_paint = true;
    }
    if (volume_notice_) {
        volume_notice_->age += dt;
        if (volume_notice_->age >= 1.8f) volume_notice_.reset();
        needs_paint = true;
    }
    audio_.update(dt);
    // Screensaver (src/app/screensaver.cpp): starts after the idle period, then paints
    // every frame while the window is watched; losing the foreground ends it.
    updateScreensaver(now, dt);
    if (screensaverActive()) needs_paint = true;
    tickVideo(needs_paint); // After the screensaver: it stops the video the moment it starts.
    bool music_decorative = false;
    tickMusicPlayer(dt, needs_paint, music_decorative); // Built-in Soundtrack Player (before game music so it holds floor cleanly).
    tickGameMusic();        // Focused game's soundtrack when AppSettings::game_music is active.
    tickScreenTranslator(); // SDK 6 game companion live screen translation & auto-hide.
    if (runtime_started_ && watched && !screensaverActive()) prefetchDescriptionTranslations(); // Tłumacz opisy gier, ahead.
    tickWallpaper(needs_paint); // A video wallpaper's frames while it is seen (src/app/wallpaper.cpp).
    tickBootVideo(dt, needs_paint); // Startup video in Tryb TV (src/app/boot_video.cpp).
    tickEmulationIntro(now, dt, needs_paint); // Console startup intro on emulated game launch (src/app/emulation_intro.cpp).
    tickAnimatedArt(needs_paint); // The focused card's animated artwork (src/app/animated_art.cpp).
    if (artworkOpen() && renderer_.artworkAnimationDue()) needs_paint = true; // Zmień grafikę's moving tiles.
    tickPsfiveDetails(dt, needs_paint); // PSfive's details sliding in under the row (src/app/psfive_details.cpp).
    if (tickPowerEntrance()) needs_paint = true;
    tickDetailsMedia(dt, needs_paint);  // Szczegóły's screenshots and similar games (src/app/details_media.cpp).
    // Endless decorative motion alone (below) draws at most 60 times a second: on a 144 or 240 Hz
    // screen a gliding name or a pulsing frame does not need every refresh.
    // Transitions must keep their own cadence between frames of a low-frame-rate wallpaper.
    const bool browsing_motion = (glanceOpen() || artworkOpen()) && watched && !settings_.less_motion &&
        settings_.screen_transitions && now - last_input_ < std::chrono::milliseconds(350);
    bool decorative = music_decorative || browsing_motion;
    if (renderer_.marqueeActive() && GetForegroundWindow() == hwnd_) decorative = true; // A long focused name glides (fadingLine).
    // Card rows (controllers, companions, the TV layouts) and the on-screen keyboard: their focus frame
    // glides, pulses or carries its travelling light as a focused cover's does.
    if (GetForegroundWindow() == hwnd_ && !IsIconic(hwnd_) &&
        (keyboard_.open || (screen_ == ScreenMode::devices && device_state_.panel == devices::Panel::controllers && device_state_.gallery()) ||
         (settingsOpen() && std::any_of(settings_rows_.begin(), settings_rows_.end(), [](const settings_ui::Row& row) {
              return row.control == settings_ui::Control::pads || row.control == settings_ui::Control::avatar || row.control == settings_ui::Control::layout || row.control == settings_ui::Control::pictures;
          }))))
        decorative = true;
    const bool decorative_only = decorative && !needs_paint;
    needs_paint |= decorative;
    if (GetForegroundWindow() == hwnd_) watchEsde(); // Every 20 s: did ES-DE scrape meanwhile?
    if (profiler_.enabled()) profiler_.tick(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - now).count(),
        std::chrono::duration<double, std::milli>(input_finished - input_started).count(),
        std::chrono::duration<double, std::milli>(system_finished - input_finished).count());
    // The CRT filter's phosphor still fading after the last change: its own frames, marked as only that.
    if (!needs_paint && renderer_.crtGlowing() && !IsIconic(hwnd_)) { renderer_.crtGlowFrame(); needs_paint = true; }
    if (needs_paint) {
        if (gameOverlayOpen()) invalidateGameOverlay();
        else if (!IsIconic(hwnd_)) InvalidateRect(hwnd_, nullptr, FALSE);
    }
    // Fewer wake-ups while nothing moves: after 3 s of a still screen without input 60 Hz, after 20 s
    // 30 Hz (a pad press is still seen within a frame of that; 15 Hz with no pad, as keys and the mouse
    // wake the loop themselves), 10 Hz behind a game. Any motion, paint
    // or input brings the full rate back with the next tick (main.cpp: FrameClock::limit).
    if (needs_paint || paint_deferred_ || gameOverlayOpen() || profiler_.overlay() || emulationIntroVisible()) still_since_ = now;
    const auto still = std::min(now - still_since_, now - last_input_);
    // Left alone for half a minute: the graphics memory of the screens before this one goes back, once.
    if (now - last_input_ < std::chrono::seconds(30)) idle_trimmed_ = false;
    else if (!idle_trimmed_ && !gameOverlayOpen() && !launchAnimationActive()) { idle_trimmed_ = true; renderer_.trimIdle(); }
    frame_limit_ = (background_mode_ && !emulationIntroVisible()) ? 10 : still >= std::chrono::seconds(20) ? (pad_connected_ ? 30 : 15) : still >= std::chrono::seconds(3) ? 60 : 240;
    // Only the decorative motion (and no input for a moment): 60 Hz. Input within the last
    // half-second keeps the full rate, so a key press is answered within a refresh.
    if (decorative_only && !paint_deferred_ && now - last_input_ >= std::chrono::milliseconds(500)) frame_limit_ = std::min(frame_limit_, 60);
    if (profiler_.enabled()) {
        using State = FrameProfiler::State;
        unsigned bits = (screensaverActive() ? State::screensaver : 0u) | (anyActiveSession() ? State::game_session : 0u) |
                        (audio_.gameMusicActive() ? State::game_music : 0u) | (video_player_.active() ? State::video : 0u) |
                        (background_mode_ ? State::background : 0u) | ((wallpaper_background_.player.active() || wallpaper_tile_.player.active()) ? State::wallpaper : 0u);
        bits |= static_cast<unsigned>(std::min<size_t>(work_.owned(), 255)) << 8;
        profiler_.state(bits, screensaverActive() ? screensaverRate() : frame_limit_);
    }
}

// Library scan/poller and artwork downloaders: src/app/library_worker.cpp.
// Library -> categories/cards: src/app/shelves.cpp; artwork requests: src/app/artwork_requests.cpp.
// Keyboard/pad navigation: src/app/navigation.cpp, menus: navigation_menus.cpp, launching:
// game_launch.cpp; mouse: src/app/pointer.cpp.
// Friends drawer: src/app/friends.cpp; ViewContext, notifications and window state: src/app/paint.cpp.
// Gamepad/keyboard dispatch, Guide/Start gestures and the power menu: src/app/input.cpp.
