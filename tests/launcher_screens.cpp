// Runs the interface tests (tests/launcher_ui_tests.cpp and tests/*_ui_cases.hpp) on Linux and macOS, by hand in a
// session with a screen:
//
//   LAUNCHME_UI_CAPTURE_DIR=<folder> launcher_screens [case...]
//
// Without a name every case runs. With LAUNCHME_UI_CAPTURE_DIR each writes what its screens look like as PNGs.
// The settings are a temporary folder's; Steam's own folder is never read.
#include "launcher_ui_test.hpp"
#include <cstdio>
#include "../src/platform/unicode_text.hpp"

namespace {
struct Case { std::string_view name; int (*run)(HWND); };
constexpr std::string_view live_stores = "live-stores";
const Case cases[] = {
    {"tour", LauncherUiTest::tour},
    {"desktop", LauncherUiTest::desktop},
    {"ux-076", LauncherUiTest::ux076},
    {"home-options", LauncherUiTest::homeOptions},
    {"home-widgets", LauncherUiTest::homeWidgets},
    {"xmb", LauncherUiTest::xmb},
    {"flix", LauncherUiTest::flix},
    {"metro", LauncherUiTest::metro},
    {"psfive", LauncherUiTest::psfive},
    {"snitch", LauncherUiTest::snitch},
    {"new-views", LauncherUiTest::newViews},
    {"blades", LauncherUiTest::bladesHome},
    {"interface", LauncherUiTest::interfacePack},
    {"interface-drafts", LauncherUiTest::interfaceDrafts},
    {"library-perf", LauncherUiTest::libraryPerf},
    {"saves", LauncherUiTest::saves},
    {"home-inside", LauncherUiTest::homeInside},
    {"main-tabs", LauncherUiTest::mainTabs},
    {"settings-modes", LauncherUiTest::settingsModes},
    {"phone", LauncherUiTest::phoneApp},
    {"category-rail", LauncherUiTest::categoryRail},
    {"library-views", LauncherUiTest::libraryViews},
    {"library-state", LauncherUiTest::libraryStateRecovery},
    {"organization", LauncherUiTest::organization},
    {"collection-band", LauncherUiTest::collectionBand},
    {"excluded-games", LauncherUiTest::excludedGames},
    {"private-games", LauncherUiTest::privateGames},
    {"steam-visibility", LauncherUiTest::steamVisibility},
    {"studios", LauncherUiTest::studioLibraries},
    {"studio-tiles", LauncherUiTest::studioTiles},
    {"version-merge", LauncherUiTest::versionMerge},
    {"details-media", LauncherUiTest::detailsMedia},
    {"hltb-details", LauncherUiTest::hltbDetails},
    {"game-lengths", LauncherUiTest::gameLengths},
    {"description-translation", LauncherUiTest::descriptionTranslation},
    {"metadata-find", LauncherUiTest::metadataFind},
    {"manual-games", LauncherUiTest::manualGames},
    {"custom-games", LauncherUiTest::customGames},
    {"launch-scripts", LauncherUiTest::launchScripts},
    {"game-mods", LauncherUiTest::gameMods},
    {"nfc", LauncherUiTest::nfcCartridges},
    {"file-browser", LauncherUiTest::fileBrowserAndColors},
    {"bulk-covers", LauncherUiTest::bulkCovers},
    {"animated-art", LauncherUiTest::animatedArt},
    {"artwork-scheduling", LauncherUiTest::artworkScheduling},
    {"rawg", LauncherUiTest::rawgFlow},
    {"compat", LauncherUiTest::compatPages},
    {"system-wording", LauncherUiTest::systemWording},
    {"store-hub", LauncherUiTest::storeHub},
    {"recomps", LauncherUiTest::recompsTab},
    {"romm", LauncherUiTest::rommTab},
    {"emulator-setup", LauncherUiTest::emulatorSetup},
    {live_stores, LauncherUiTest::liveStores},
    {"store-updates", LauncherUiTest::storeUpdates},
    {"downloads-dashboard", LauncherUiTest::downloadsDashboard},
    {"uninstall", LauncherUiTest::uninstallGames},
    {"aurelia", LauncherUiTest::aureliaIntegration},
    {"amazon", LauncherUiTest::amazonGames},
    {"battlenet", LauncherUiTest::battlenet},
    {"ubisoft", LauncherUiTest::ubisoft},
    {"epic", LauncherUiTest::epicAccount},
    {"gog-comet", LauncherUiTest::gogComet},
    {"xbox", LauncherUiTest::xboxAccount},
    {"xbox-gamepass", LauncherUiTest::xboxGamePass},
    {"drm-free", LauncherUiTest::drmFree},
    {"apps", LauncherUiTest::appsLibrary},
    {"emulation", LauncherUiTest::emulationSettings},
    {"friends", LauncherUiTest::friendNetworksList},
    {"dashboard", LauncherUiTest::dashboard},
    {"profile", LauncherUiTest::profilePage},
    {"music-player", LauncherUiTest::musicPlayer},
    {"game-music", LauncherUiTest::gameMusic},
    {"screenshots", LauncherUiTest::screenshots},
    {"game-index", LauncherUiTest::gameKnowledge},
    {"companion", LauncherUiTest::companionChat},
    {"companion-social", LauncherUiTest::companionSocialDynamics},
    {"companion-semantic", LauncherUiTest::companionSemanticMemory},
    {"companion-appearance", LauncherUiTest::companionAppearance},
    {"companion-reply-length", LauncherUiTest::companionReplyLength},
    {"companion-links", LauncherUiTest::companionLinks},
    {"companion-remote", LauncherUiTest::companionRemote},
    {"companion-assets", LauncherUiTest::companionAssets},
    {"companion-ollama", LauncherUiTest::companionOllama},
    {"settings", LauncherUiTest::settingsDesign},
    {"settings-pc", LauncherUiTest::pcSettings},
    {"settings-devices", LauncherUiTest::settingsDevices},
    {"pc-refresh", LauncherUiTest::pcRefresh},
    {"theme-studio", LauncherUiTest::themeStudio},
    {"light-mode", LauncherUiTest::lightMode},
    {"transfer", LauncherUiTest::transferSettings},
    {"language", LauncherUiTest::language},
    {"system", LauncherUiTest::systemScreens},
    {"updates", LauncherUiTest::updates},
    {"profiles", LauncherUiTest::profiles},
    {"plugin-library", LauncherUiTest::pluginLibrarySupplements},
    {"plugin-achievements", LauncherUiTest::pluginAchievements},
    {"plugin-catalogue", LauncherUiTest::pluginCatalogue},
    {"controllers", LauncherUiTest::controllerFamilies},
    {"controller-connections", LauncherUiTest::controllerConnections},
    {"headphones", LauncherUiTest::headphoneConnections},
    {"startup-audio", LauncherUiTest::startupAudio},
    {"keyboard", LauncherUiTest::onscreenKeyboard},
    {"pad-cursor", LauncherUiTest::padCursor},
    {"modal-layers", LauncherUiTest::modalLayers},
    {"power", LauncherUiTest::power},
    {"exit-animation", LauncherUiTest::exitTransition},
    {"screen-transitions", LauncherUiTest::screenTransitions},
    {"details-window", LauncherUiTest::detailsWindowFrames},
    {"launch-animation", LauncherUiTest::launchAnimation},
    {"artwork-fit", LauncherUiTest::artworkFit},
    {"focus-motion", LauncherUiTest::focusMotion},
    {"boundary-shapes", LauncherUiTest::boundaryAndShapes},
    {"ui-refresh", LauncherUiTest::uiRefresh},
    {"tv-shots", LauncherUiTest::tvShots},
    {"screensaver", LauncherUiTest::screensaver},
    {"low-memory", LauncherUiTest::lowMemory},
    {"game-overlay", LauncherUiTest::gameOverlay},
    {"game-focus", LauncherUiTest::gameFocus},
    {"running-candidates", LauncherUiTest::runningCandidates},
    {"recent-sessions", LauncherUiTest::recentSessions},
    {"drawer-pages", LauncherUiTest::drawerPages},
    {"wide-screen", LauncherUiTest::wideScreen},
    {"achievement-cards", LauncherUiTest::achievementCards},
    {"quick-resume", LauncherUiTest::quickResume},
    {"quick-resume-failures", LauncherUiTest::quickResumeFailures},
    {"tray", LauncherUiTest::trayAndBackgroundCrop},
    {"wallpaper-engine", LauncherUiTest::wallpaperEngine},
    {"dualsense-bt", LauncherUiTest::dualSenseBluetooth},
    {"main", LauncherUiTest::run},
    {"glance", [](HWND window) { return LauncherUiTest::glanceHub(window, GetEnvironmentVariableW(L"LAUNCHME_UI_LIVE", nullptr, 0) > 0); }}, // By hand: the real feeds.
    {"web-imports", [](HWND window) { return LauncherUiTest::webImports(window, false); }},
#ifdef __APPLE__
    {"switch", LauncherUiTest::switchTab},
#endif
};
} // namespace

int main(int argc, char** argv) {
    unicode_text::useUnicodeCase();
    // The checks compare Polish labels. LAUNCHME_UI_ENGLISH=1 and LAUNCHME_UI_LANGUAGE=en|pt|es|de|fr are for
    // pictures only: many checks then fail.
    const char* const pictures = std::getenv("LAUNCHME_UI_ENGLISH");
    i18n::setLanguage(pictures && *pictures == '1' ? i18n::Language::en : i18n::Language::pl);
    if (const char* const named = std::getenv("LAUNCHME_UI_LANGUAGE"))
        for (const auto& [code, language] : {std::pair{"en", i18n::Language::en}, {"pt", i18n::Language::pt_br}, {"es", i18n::Language::es},
                                             {"de", i18n::Language::de}, {"fr", i18n::Language::fr}})
            if (std::string_view(named) == code) i18n::setLanguage(language);
    const auto root = std::filesystem::temp_directory_path() / ("launchme-screens-" + std::to_string(GetCurrentProcessId()));
    std::filesystem::create_directories(root / "steam");
    SetEnvironmentVariableW(L"LAUNCHME_CONFIG_DIR", root.wstring().c_str());
    SetEnvironmentVariableW(L"STEAM_DIR", (root / "steam").wstring().c_str());
    WNDCLASSW type{};
    type.lpfnWndProc = DefWindowProcW;
    type.lpszClassName = L"LaunchmeUiRegression";
    RegisterClassW(&type);
    // LAUNCHME_UI_SIZE=2100x900: another screen, for pictures only (the checks expect 1600 × 900).
    int width = 1600, height = 900;
    if (const char* const size = std::getenv("LAUNCHME_UI_SIZE"); size && std::sscanf(size, "%dx%d", &width, &height) != 2) { width = 1600; height = 900; }
    const auto window = CreateWindowW(type.lpszClassName, L"Test", WS_POPUP, 0, 0, width, height, nullptr, nullptr, type.hInstance, nullptr);
    if (!window) { std::cerr << "No window: launcher_screens needs a session with a screen\n"; return 99; }
    int failures = 0;
    for (const auto& item : cases) {
        if (argc > 1 && std::none_of(argv + 1, argv + argc, [&](const char* name) { return item.name == name; })) continue;
        if (argc == 1 && item.name == live_stores) continue; // Uses the network.
        const int code = item.run(window);
        std::cout << item.name << ": " << (code ? "failed at checkpoint " + std::to_string(code) : std::string("passed")) << std::endl;
        failures += code != 0;
    }
    DestroyWindow(window);
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    return failures;
}
