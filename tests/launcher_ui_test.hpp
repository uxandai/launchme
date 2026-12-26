#pragma once
// The interface tests' shared part: the class every tests/*_ui_cases.hpp defines a function of, and its fakes.
// tests/launcher_ui_tests.cpp holds them all and runs them on Windows; tests/launcher_screens.cpp runs them elsewhere.
#include "../src/app/launcher.hpp"
#include "../src/app/launcher_internal.hpp"
#include "../src/library/game_log.hpp"
#include "../src/library/screenscraper_config.hpp"
#include "../src/library/system_logos.hpp"
#include "../src/ui/game_details_layout.hpp"
#include "../installer/ui/setup_screen.hpp"
#include "../src/ui/context_menu.hpp"
#include "../src/ui/exit_prompt.hpp"
#include "../src/ui/xmb_layout.hpp"
#include "../src/ui/quick_menu.hpp"
#include "../src/ui/tour_view.hpp"
#include "../src/ui/desktop_theme.hpp"
#include "../src/store/game_details.hpp"
#include "image_fixture.hpp"
#include "../src/ui/carousel.hpp"
#include "../src/platform/sound_cues.hpp"
#include "../src/platform/sound_packs.hpp"
#include "../src/platform/music_themes.hpp"
#include "../src/ui/grid_layout.hpp"
#include "../src/platform/frame_clock.hpp"
#include "../src/platform/steam_controller.hpp"
#include "../src/platform/zip_archive.hpp"
#include "../src/artwork/failure_cache.hpp"
#include "../src/platform/atomic_file.hpp"
#include "../src/platform/memory_usage.hpp"
#define MINIZ_NO_ZLIB_COMPATIBLE_NAMES
#include <miniz.h>
#ifndef _WIN32
#include "../src/linux/window/window_internal.hpp"
#endif
#include <fstream>
#include <iostream>
#include <numeric>

namespace {
std::vector<std::wstring> dispatched;
class FakeDevices : public DeviceService {
public:
    devices::Snapshot data;
    std::vector<devices::Command> actions;
    void open(devices::Panel) override {}
    void close() override { data.busy = false; }
    void submit(devices::Command command) override { actions.push_back(std::move(command)); }
    devices::Snapshot snapshot() override { return data; }
};
class FakeGog : public gog::Service {
public:
    std::optional<gog::Snapshot> result;
    std::vector<gog::Command> commands;
    void submit(gog::Command command, std::wstring = {}) override { commands.push_back(command); result.reset(); }
    std::optional<gog::Snapshot> take() override { auto value = std::move(result); result.reset(); return value; }
    std::optional<gog::InstallSnapshot> installation;
    std::vector<gog::InstallRequest> installs;
    int cancellations = 0;
    bool install(gog::InstallRequest request) override { installs.push_back(std::move(request)); return true; }
    void cancelInstall() override { ++cancellations; }
    std::optional<gog::InstallSnapshot> takeInstall() override { auto value = std::move(installation); installation.reset(); return value; }
};
// GetKeyState() sees this key held while it lives.
class HeldKey {
public:
    explicit HeldKey(int key) : key_(key) { set(true); }
    ~HeldKey() { set(false); }
    HeldKey(const HeldKey&) = delete;
    HeldKey& operator=(const HeldKey&) = delete;
private:
    void set(bool down) {
#ifdef _WIN32
        BYTE keys[256]{};
        GetKeyboardState(keys);
        keys[key_] = down ? 0x80 : 0;
        SetKeyboardState(keys);
#else
        lm_window::detail::state().keys[static_cast<size_t>(key_)] = down;
#endif
    }
    int key_;
};
INT_PTR fakeExecute(HWND, const GameAction& action) {
    dispatched.push_back(action.target);
    return 33;
}
// Benchmarks: one line of this process's memory (private, working set, GPU dedicated and shared).
std::string memoryReport(const char* label) {
    const auto usage = currentMemoryUsage();
    const auto mb = [](size_t bytes) { return std::to_string(static_cast<int>(bytes / 1048576.0 + 0.5)); };
    return std::string("memory ") + label + ": private=" + mb(usage.private_bytes) + " MB; working set=" + mb(usage.working_set) +
        " MB; GPU local=" + mb(usage.gpu_local) + " MB; GPU shared=" + mb(usage.gpu_shared) + " MB\n";
}
std::vector<uint8_t> pixel() {
    std::vector<uint8_t> bmp(58, 0);
    bmp[0] = 'B'; bmp[1] = 'M'; bmp[2] = 58; bmp[10] = 54; bmp[14] = 40;
    bmp[18] = bmp[22] = bmp[26] = 1; bmp[28] = 32;
    bmp[54] = bmp[55] = bmp[56] = bmp[57] = 255;
    return bmp;
}
}

class LauncherUiTest {
public:
    // Interfejs's classic list ("Wszystkie opcje wyglądu") has had no tile since 0.7.6 (Dostosuj wygląd has its
    // options), so revealSetting cannot reach it: open it, then the page behind one of its tiles, and focus the row.
    static bool revealClassicSetting(Launcher& app, settings_ui::Id id) {
        const auto here = [&] {
            return std::any_of(app.settings_rows_.begin(), app.settings_rows_.end(), [&](const auto& row) { return row.id == id; });
        };
        app.settings_state_.selectCategory(static_cast<int>(settings_ui::Category::appearance));
        app.settings_state_.closeAll(); app.buildSettingsRows();
        app.openSettingsPage(settings_ui::Page::appearance_all);
        if (here()) return app.revealSetting(id);
        std::vector<std::pair<int, settings_ui::Page>> tiles;
        for (int i = 0; i < static_cast<int>(app.settings_rows_.size()); ++i)
            if (app.settings_rows_[static_cast<size_t>(i)].control == settings_ui::Control::page) tiles.push_back({i, app.settings_rows_[static_cast<size_t>(i)].page});
        for (const auto& [index, page] : tiles) {
            app.settings_state_.selected[app.settings_state_.category] = index;
            app.openSettingsPage(page);
            if (here()) return app.revealSetting(id);
            app.closeSettingsPage();
        }
        return false;
    }
    static bool waitPlugins(Launcher& app) {
        const auto end = GetTickCount64() + 5000;
        do {
            MSG msg{};
            while (PeekMessageW(&msg, app.hwnd_, plugins_message, plugins_message, PM_REMOVE))
                app.onPlugins(std::unique_ptr<PluginsMessage>(reinterpret_cast<PluginsMessage*>(msg.lParam)));
            if (!app.plugins_busy_ && !app.plugin_command_pending_) return true;
            Sleep(5);
        } while (GetTickCount64() < end);
        return false;
    }
#if __has_include("local_ui_members.hpp") // Cases for extras built only on this machine (local/).
#include "local_ui_members.hpp"
#endif
    // The row of `item` in the game's menu; when it is in a submenu, that submenu is opened first. -1: not in the menu.
    static int menuRowOf(Launcher& app, context_menu::Item item) {
        app.menu_group_ = -1;
        if (const int row = context_menu::row(item, app.menuRows()); row >= 0) return row;
        app.menu_group_ = context_menu::submenu(item);
        const int row = context_menu::row(item, app.menuRows());
        if (row < 0) app.menu_group_ = -1;
        return row;
    }
    static int pluginLibrarySupplements(HWND window);
    static int settingsDesign(HWND window);
    static int settingsDevices(HWND window);
    static int pcSettings(HWND window);
    static int pcRefresh(HWND window);
    static int gogComet(HWND window);
    static int storeCloud(HWND window);
    static int pluginRating(HWND window);
    static int drmFree(HWND window);
    static int appsLibrary(HWND window);
    static int themeStudio(HWND window);
    static int lightMode(HWND window);
    static int xmb(HWND window);
    static int quickResume(HWND window);
    static int exitTransition(HWND window);
    static int screenTransitions(HWND window);
    static int detailsWindowFrames(HWND window);
    static int quickResumeFailures(HWND window);
    static int runningCandidates(HWND window);
    static int gameOverlay(HWND window);
    static int gameFocus(HWND window);
    static int trayAndBackgroundCrop(HWND window); // tray_ui_cases.hpp
    static int recentSessions(HWND window);
    static int drawerPages(HWND window); // drawer_page_ui_cases.hpp
    static int achievementCards(HWND window); // achievement_cards_ui_cases.hpp
    static int wideScreen(HWND window);  // wide_screen_ui_cases.hpp
    static int onscreenKeyboard(HWND window);
    static int battlenet(HWND window);
    static int ubisoft(HWND window);
    static int webImports(HWND window, bool exercise_browser = false);
    static int epicAccount(HWND window);
    template<class Capture> static int gogExtras(Launcher& app, const Capture& capture);
    template<class Service, class Capture> static int epicExtras(Launcher& app, Service& fake, const Game& before, const Capture& capture);
    static int power(HWND window);
    static int modalLayers(HWND window);
    static int language(HWND window);
    static int customGames(HWND window);
    static int emulationSettings(HWND window);
    static int manualGames(HWND window); // manual_games_ui_cases.hpp
    static int launchScripts(HWND window); // launch_scripts_ui_cases.hpp
    static int gameMods(HWND window);      // game_mods_ui_cases.hpp
    static int nfcCartridges(HWND window); // nfc_ui_cases.hpp
    static int metadataFind(HWND window); // metadata_find_ui_cases.hpp
    static int collectionBand(HWND window); // collection_band_ui_cases.hpp
    static int ux076(HWND window); // ux_076_ui_cases.hpp
    static int fileBrowserAndColors(HWND window);
    static int dashboard(HWND window);
    static int screensaver(HWND window);
    static int controllerFamilies(HWND window);
    static int controllerConnections(HWND window);
    static int headphoneConnections(HWND window);
    static int startupAudio(HWND window);
    static int libraryViews(HWND window);
    static int artworkScheduling(HWND window);
    static int libraryStateRecovery(HWND window);
    static int flix(HWND window);
    static int metro(HWND window);
    static int tvShots(HWND window);
    static int detailsMedia(HWND window);
    static int psfive(HWND window);
    static int snitch(HWND window);
    static int newViews(HWND window); // new_views_ui_cases.hpp
    static int bladesHome(HWND window); // blades_ui_cases.hpp
    static int interfacePack(HWND window); // interface_ui_cases.hpp
    static int interfaceDrafts(HWND window); // interface_drafts_ui_cases.hpp
    static int libraryPerf(HWND window); // library_perf_ui_cases.hpp
    static int saves(HWND window); // saves_ui_cases.hpp
    static int homeInside(HWND window); // home_inside_ui_cases.hpp
    static int settingsModes(HWND window); // settings_mode_ui_cases.hpp
    static int mainTabs(HWND window); // main_tabs_ui_cases.hpp
    static int phoneApp(HWND window);   // phone_ui_cases.hpp
    static int glanceHub(HWND window, bool live = false);
    static int padCursor(HWND window);
    static int storeHub(HWND window);
    static int storeHubLive(HWND window);
    static int friendNetworksList(HWND window); // friends_ui_cases.hpp.
    static int friendsBarPopup(HWND window);    // Run at its end.
    static int recompsTab(HWND window);
    static int rommTab(HWND window); // romm_ui_cases.hpp.
    static int emulatorSetup(HWND window);
    static int liveStores(HWND window); // live_ui_cases.hpp: uses the network, only when named.
    static int switchTab(HWND window); // switch_ui_cases.hpp, macOS.
    static int profilePage(HWND window);
    static int recap(HWND window);
    static int giveaways(HWND window);
    static int aureliaIntegration(HWND window);
    static int amazonGames(HWND window);
    static int transferSettings(HWND window);
    static int screenshots(HWND window);
    static int musicPlayer(HWND window);
    static int gameMusic(HWND window);
    static int xboxAccount(HWND window);
    static int xboxGamePass(HWND window);
    static int storeUpdates(HWND window);
    static int versionMerge(HWND window);
    static int launchSets(HWND window);
    static int setupWindow(HWND window);
    static int microMotion(HWND window);
    static int descriptionTranslation(HWND window);
    static int companionAssets(HWND window);
    static int companionOllama(HWND window);
    static int downloadsDashboard(HWND window);
    static int studioLibraries(HWND window);
    static int homeOptions(HWND window); // home_options_ui_cases.hpp
    static int studioTiles(HWND window); // studio_tiles_ui_cases.hpp
    static int updates(HWND window);
    static int profiles(HWND window); // profiles_ui_cases.hpp
    static int gameLengths(HWND window);
    static int companionChat(HWND window);
    static int companionSocialDynamics(HWND window);
    static int companionSemanticMemory(HWND window);
    static int companionAppearance(HWND window);
    static int companionReplyLength(HWND window);
    static int companionLinks(HWND window);
    static int companionPaste(HWND window);
    static int companionRemote(HWND window);
    static int gameKnowledge(HWND window);
    static int homeWidgets(HWND window);
    static int uiRefresh(HWND window);
    static int desktop(HWND window);
    static int categoryRail(HWND window);
    static int boundaryAndShapes(HWND window);
    static int focusMotion(HWND window);
    static int rawgFlow(HWND window);
    static int privateGames(HWND window);
    static int steamVisibility(HWND window);
    static int bulkCovers(HWND window);
    static int dualSenseBluetooth(HWND window); // dualsense_bt_ui_cases.hpp
    static int animatedArt(HWND window); // animated_art_ui_cases.hpp
    static int wallpaperEngine(HWND window); // wallpaper_engine_ui_cases.hpp
    static int tour(HWND window);
    static int systemScreens(HWND window); // system_screens_ui_cases.hpp
    static int launchAnimation(HWND window);
    static int artworkFit(HWND window);
    static int organization(HWND window);
    static int excludedGames(HWND window);
    static int uninstallGames(HWND window);
#ifndef _WIN32
    static int compatPages(HWND window);
    static int systemWording(HWND window);
#endif
    static int hltbDetails(HWND window);
    static int pluginAchievements(HWND window);
    static int pluginCatalogue(HWND window);
    static int lowMemory(HWND window); // low_memory_ui_cases.hpp
    static int profileDesktop(HWND window, int seconds); // LAUNCHME_PERF_DESKTOP=1 (desktop_perf_case.hpp).
    static int profile(HWND window, int seconds);
    static int run(HWND window);
};
