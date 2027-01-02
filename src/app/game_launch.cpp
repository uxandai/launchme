// Launching a game: Enter pressed and held on a card (a hold opens its menu), accept() and
// launch() for every screen, the start itself (store actions, Proton/Wine on Linux, sessions) and
// the launch animation over it.
#include "launcher.hpp"
#include "launcher_internal.hpp"
#include "../ui/launch_animation.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/steam_launch_window.hpp"
#ifndef _WIN32
#include "../model/launch_options_catalog.hpp"
#include "../platform/wine_runner.hpp"
#endif

#include <algorithm>

void Launcher::enterDown(bool repeated) {
    if (libraryDialogOpen()) { libraryDialogKey(VK_RETURN, repeated); return; }
    if (identifyOpen()) { if (!repeated) identifyAccept(); return; }
    if (gogInstallOpen()) { gogInstallKey(VK_RETURN, repeated); return; }
    if (topDialog() == Modal::recomp) { recompKey(VK_RETURN, repeated); return; }
    if (customEditorOpen()) { customEditorKey(VK_RETURN, repeated); return; }
    if (repeated || pending_launch_) return;
    if (friends_open_) { if (!dashboardPress(1, true, GetTickCount64())) friendsAccept(); return; } // The drawer overlays every screen.
    if (glanceOpen()) { glanceAccept(); return; }
    if (screenshotsOpen()) { screenshotsAccept(); return; }
    if (companionOpen()) { companionAccept(); return; }
    if (screen_ == ScreenMode::plugin_page) { pluginPageAccept(); return; }
    if (downloadsOpen()) { downloadsAccept(); return; }
    if (searchBackFocused()) { back(); return; }
    if (recentSearchFocused()) { useRecentSearch(); return; }
    if (finderAccept()) return; // Szukaj: all but a game acts at once, no hold.
    if (mainTabsFocused()) { mainTabAccept(); return; }
    if (placeAccept()) return;
    if (!menu_open_ && !quick_open_ && !category_menu_open_ && acceptHoldsForMenu() && !focusedTileKey().empty()) {
        if (!enter_held_) { enter_held_ = true; enter_started_ = std::chrono::steady_clock::now(); }
        return;
    }
    if (libraryAccept()) return;
    if (cropOpen()) { cropAccept(); return; }
    if (devicesOpen()) { deviceAccept(); return; }
    if (artworkOpen()) { artworkAccept(); return; }
    if (flixRailFocused()) { flixRailAccept(flix_rail_focus_); return; }
    if (snitchProfileFocused()) { openProfile(); return; }
    if (quick_open_) { quickAccept(); return; }
    if (screen_ == ScreenMode::settings) { if (homeRowHoldable()) beginSettingsHold(); else settingsActivate(); return; } // Held on a home row: lift it.
    if (screen_ == ScreenMode::details) { if (menu_open_) menuAccept(); else launch(); return; }
    if (category_menu_open_) { categoryMenuAccept(); return; }
    if (enter_held_) return; // Ignore Windows auto-repeat while holding Enter.
    if (menu_open_) { menuAccept(); return; }
    if (categoryRailActive() && category_rail_focus_) { focusCategoryRail(false); return; }
    if (achievementsOpen()) { launch(); return; }
    if (psfiveDetailsShown()) { psfiveDetailsAccept(); return; } // The details under the row: their screenshot or game.
    if (psfiveActions()) { psfiveActivate(); return; } // "Graj" / "…" act at once, no hold.
    if (psfiveTopFocused()) { psfiveTopActivate(); return; } // The top bar acts immediately too.
    if (showcaseAction() == 1) { showcaseAccept(); return; } // Gablota's "…".
    if (glassyTopFocused() || glassyActionsFocused()) { glassyAccept(); return; } // Glassy toolbar and action buttons act immediately.
    // No games: nothing to hold for, so Enter presses the empty home's focused button at once (as Space does).
    if (emptyHomeActive()) { emptyHomeActivate(empty_focus_); return; }
    if (cards_.empty()) return;
    if (cards_[selected_].game.kind == GameKind::platform ||
        cards_[selected_].game.kind == GameKind::pc_platform ||
        uiTile(cards_[selected_].game)) { launch(); return; }
    if (!isGame(cards_[selected_].game)) return;
    enter_held_ = true;
    enter_started_ = std::chrono::steady_clock::now();
}

void Launcher::enterUp() {
    if (settings_hold_) { settings_hold_ = false; settingsActivate(); return; } // Let go before the lift: the row's page.
    if (dashboardPress(1, false, GetTickCount64())) return;
    if (!enter_held_) return;
    enter_held_ = false;
    const float held = std::chrono::duration<float>(std::chrono::steady_clock::now() - enter_started_).count();
    if (menu_open_) return;
    if (held >= enter_hold_seconds) {
        openContextMenu();
    } else accept();
}

// Settings' own hold too: with focus or the pad gone, its release never comes and the row would lift unseen.
void Launcher::cancelEnterHold() { enter_held_ = pad_enter_hold_ = settings_hold_ = false; dashboardCancelPress(); }

// A press on a game card that may become a hold for its menu (Enter, A on the pad): the
// cases accept() itself would hand to a dialog, panel or non-game tile act at once instead.
bool Launcher::acceptHoldsForMenu() const {
    if (glanceOpen() || companionOpen()) return false;
    if (pending_launch_ || emulationIntroActive() || menu_open_ || identifyOpen() || screen_ == ScreenMode::plugin_page || screen_ == ScreenMode::details || downloadsOpen() ||
        cropOpen() || devicesOpen() || artworkOpen() || (categoryRailActive() && category_rail_focus_) || mainTabsFocused() || quick_open_ || metroTabsFocused() || psfiveActions() || psfiveTopFocused() || psfiveDetailsShown() || glassyTopFocused() || glassyActionsFocused() || flixRailFocused() || snitchProfileFocused() || placesFocused() ||
        (libraryControls() && (library_controls_.focus >= 0 || library_controls_.open() || library_controls_.action >= 0)) ||
        searchBackFocused() || finderItem() || finderActions() || cards_.empty() || selected_ >= cards_.size()) return false;
    const auto& game = cards_[selected_].game;
    if (!focusedTileKey().empty()) return true;
    return isGame(game) && game.kind != GameKind::platform && game.kind != GameKind::pc_platform && !uiTile(game);
}

void Launcher::accept() {
    if (libraryDialogOpen()) { collectionDialogAccept(); return; }
    if (desktopActive() && topDialog() == Modal::none && !friends_open_ && !quick_open_) { desktopAccept(); return; }
    if (searchBackFocused() && !friends_open_ && !menu_open_) { back(); return; }
    if (recentSearchFocused() && !friends_open_ && !menu_open_) { useRecentSearch(); return; }
    if (finderAccept()) return;
    if (mainTabsFocused()) { mainTabAccept(); return; }
    if (placeAccept()) return;
    if (metroTabsFocused()) { launch(); return; } // Enter/A on the tabs: back to the page's tile.
    if (snitchProfileFocused()) { openProfile(); return; }
    if (psfiveAccept()) return; // PSfive: a game goes down to "Graj" / "…", a button acts.
    if (glassyAccept()) return;
    if (showcaseAccept()) return;
    // Only a plain pick of a game card; dialogs, panels, menus, tiles, the Store (always
    // details), the details screen and the Detailed view's buttons keep launch()'s handling.
    const bool details = settings_.accept_action == AppSettings::AcceptAction::details &&
        !launchAnimationActive() && !emulationIntroActive() && !pending_launch_ && !friends_open_ && !category_menu_open_ && !quick_open_ && !menu_open_ &&
        screen_ != ScreenMode::plugin_page && !identifyOpen() && !gogInstallOpen() && !installCardOpen() && !customEditorOpen() && !cropOpen() &&
        !devicesOpen() && !artworkOpen() && !achievementsOpen() && !(categoryRailActive() && category_rail_focus_) &&
        (screen_ == ScreenMode::shelves || screen_ == ScreenMode::platform_games || screen_ == ScreenMode::library || screen_ == ScreenMode::search) &&
        !(libraryControls() && (library_controls_.focus >= 0 || library_controls_.open() || library_controls_.action >= 0)) && !libraryBandFocused() && !catalogFocused() &&
        selected_ < cards_.size() && isGame(cards_[selected_].game) && !appEntry(cards_[selected_].game) && cards_[selected_].game.kind != GameKind::catalog;
    if (details) openDetails(cards_[selected_].game); else launch();
}

void Launcher::launch() {
    if (glanceOpen() && !friends_open_) { glanceAccept(); return; }
    if (screenshotsOpen() && !friends_open_) { screenshotsAccept(); return; }
    if (companionOpen() && !friends_open_) { companionAccept(); return; }
    if (libraryDialogOpen()) { collectionDialogAccept(); return; }
    if (menu_open_ && screen_ == ScreenMode::details) { menuAccept(); return; }
    if (launchAnimationActive() || emulationIntroActive()) return;
    if (screen_ == ScreenMode::plugin_page && !friends_open_) { pluginPageAccept(); return; }
    if (identifyOpen()) { identifyAccept(); return; }
    if (downloadsOpen() && !friends_open_ && !gogInstallOpen()) { downloadsAccept(); return; }
    if (gogInstallOpen()) { gogInstallAccept(); return; }
    if (topDialog() == Modal::recomp) { recompAccept(); return; }
    if (searchBackFocused() && !friends_open_ && !menu_open_) { back(); return; }
    if (recentSearchFocused() && !friends_open_ && !menu_open_) { useRecentSearch(); return; }
    if (finderAccept()) return;
    if (customEditorOpen()) { customEditorAccept(); return; }
    if (libraryAccept()) return;
    if (cropOpen()) { cropAccept(); return; }
    if (devicesOpen()) { deviceAccept(); return; }
    if (artworkOpen()) { artworkAccept(); return; }
    if (categoryRailActive() && category_rail_focus_ && !friends_open_ && !quick_open_) { focusCategoryRail(false); return; }
    if (metroTabsFocused() && !friends_open_ && !quick_open_ && !pending_launch_) { metroFocusTabs(false); audio_.navigate(); return; }
    if (snitchProfileFocused()) { openProfile(); return; }
    if (placeAccept()) return;
    // No games: Accept presses the empty home's focused button (Dodaj grę, Platformy, Odśwież).
    if (emptyHomeActive()) { emptyHomeActivate(empty_focus_); return; }
    if (cards_.empty() || pending_launch_ || friends_open_ || category_menu_open_ || quick_open_) return;
    if (achievementsOpen()) { // Back above the list closes it; an achievement opens its card, which closes again.
        if (achievements_.card) closeAchievementCard();
        else if (achievements_.selected < 0) closeAchievements();
        else openAchievementCard(achievements_.selected);
        return;
    }
    if (detailsMediaAccept()) return; // Szczegóły: a screenshot, a similar game, the viewer.
    const Game active = cards_[selected_].game; // A copy: most of what follows replaces the cards.
    if (screen_ == ScreenMode::search && isGame(active)) rememberSearch();
    if (screen_ == ScreenMode::store) { openDetails(active); return; }
    if (screen_ == ScreenMode::details && (detail_action_ == details_layout::mods_action || detail_action_ == details_layout::dismiss_mods_action)) {
        const bool open = detail_action_ == details_layout::mods_action;
        detail_action_ = 0;
        const auto tip = detailTip(active);
        if (tip.empty()) return;
        auto key = gameKey(active);
        if (!tip.plugin.empty()) { // The plugin's own page of this game; the line goes once the game has it, or with ✕.
            if (open) { openPluginBadge(active, tip.plugin); return; }
            key = "plugin:" + tip.plugin + ":" + key;
        }
        if (open && tip.plugin.empty()) {
            const bool patches = mods_.scanned.at(key).profile.format == emulator_mods::Format::pcsx2;
            openLaunchEditor(active);
            if (!custom_editor_.open || !custom_editor_.mods_offered) return;
            custom_editor_.openMods(custom_game_ui::ModGroup::recommended, true);
            modsPanelRefresh(false);
            customEditorTab(custom_game_ui::Tab::mods);
            if (patches) return; // Keep the shortcut for changing the selection later.
        }
        library_state_.dismissed_mod_tips.insert(key);
        details_glide_.valid = false;
        library_state_dirty_ = true;
        saveLibraryPreferences();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (screen_ == ScreenMode::details && details_layout::pillAction(detail_action_)) { // Backlog: Gram; the focus stays on it.
        const auto pills = pluginPills(active);
        if (const auto at = static_cast<size_t>(detail_action_ - details_layout::pill_action); at < pills.size()) openPluginBadge(active, pills[at].plugin);
        return;
    }
    if (screen_ == ScreenMode::details && detail_action_ == -1) { back(); return; }
    if (screen_ == ScreenMode::details && detail_action_ >= 0 && detail_action_ == closeDetailAction()) { const auto game = active; detail_action_ = 0; closeGame(game); return; } // ✕ beside Wróć.
    if (screen_ == ScreenMode::details && detail_action_ >= 0 && detail_action_ == cloudDetailAction()) {
        const auto game = active; openAurelia(&game); aureliaPage(aurelia_ui::Page::cloud); return;
    }
    if (screen_ == ScreenMode::details && detail_action_ == pluginDetailAction()) { openPluginDetail(); return; }
    if (screen_ == ScreenMode::details && detail_action_ == favoriteDetailAction()) { toggleFavorite(active); return; }
    if (screen_ == ScreenMode::details && detail_action_ == collectionsDetailAction()) { openCollectionManager(active); return; }
    if (screen_ == ScreenMode::details && detail_action_ == versionsDetailAction()) { openVersions(active, false); return; }
    if (screen_ == ScreenMode::details && detail_action_ >= 0 && detail_action_ == streamDetailAction()) { openStreamDialog(active); return; }
    if (screen_ == ScreenMode::details && detail_action_ == identifyDetailAction()) { openIdentify(); return; }
    if (screen_ == ScreenMode::details && detail_action_ == ratingDetailAction()) { openRatingSource(); return; }
    if (screen_ == ScreenMode::details && detail_action_ == achievementsDetailAction()) { openAchievements(); return; }
    if (screen_ == ScreenMode::details && detail_action_ == 1) { openContextMenu(); return; }
    if (screen_ == ScreenMode::details && active.kind == GameKind::catalog) { catalogAction(active); return; }
    if (active.kind == GameKind::all && active.source_id == xmb_see_all) { openPcLibrary(active.source); return; } // XMB: a PC platform's "Zobacz wszystkie".
    if (active.kind == GameKind::all) { openLibrary(); return; }
    if (active.kind == GameKind::back) { back(); return; }
    if (active.kind == GameKind::settings) { openSettings(); return; }
    // Metro and XMB: Glance and Towarzyszka are tiles of the layout.
    if (active.kind == GameKind::glance) { openGlance(); return; }
    if (active.kind == GameKind::companion) { openCompanion(); return; }
    // Kafle Wszystkie, Glance…: Dodaj grę as a tile of the first row.
    if (active.kind == GameKind::add) { openCustomEditor({}); return; }
    if (active.kind == GameKind::stores) { openStores(); return; }
    if (active.kind == GameKind::screenshots) { openScreenshots(); return; }
    if (active.kind == GameKind::music) { openMusicPlayer(); return; }
    // XMB collection/console tiles open their column below instead of a separate screen.
    if (xmbActive() && selected_ < xmb_top_.size() && xmbColumn(active)) { xmbVertical(1); return; }
    if (active.kind == GameKind::category && (flixActive() || shelfAllTile() || psfiveActive() || glassyActive())) { openCategoryLibrary(active.source_id); return; }
    if (metroActivate()) return; // Metro: store/console shortcuts slide to their page, "Wszystkie" opens the library.
    if (active.kind == GameKind::category && bladesActive()) { if (!homeInsideEnter(GameKind::category, {}, GameSource::steam)) openCategoryLibrary(active.source_id); return; }
    if (active.kind == GameKind::category) return;
    if (active.kind == GameKind::platform) { openPlatform(active.platform); return; }
    if (active.kind == GameKind::pc_platform) { openPcLibrary(active.source); return; }
    if (!active.version_group.empty() && !(screen_ == ScreenMode::details && detail_version_selected_)) {
        if (const auto pref = library_state_.preferred_versions.find(active.version_group); pref != library_state_.preferred_versions.end())
            for (const auto& copy : public_library_)
                if (const auto group = versions_.by_game.find(gameKey(copy)); gameKey(copy) == pref->second &&
                    group != versions_.by_game.end() && group->second == active.version_group && actionEnabled(copy)) { launchGame(copy); return; }
        openVersions(active, true); return;
    }
    launchGame(active);
}

void Launcher::launchGame(const Game& original, bool via_steam) {
    Game active = original; active.version_group.clear();
    if (pending_launch_ || launch_script_wait_ || launchAnimationActive() || emulationIntroActive() || !isGame(active)) return;
    if (!profileMayPlay(active)) return;
    if (goneGame(active)) { showNotification(NotificationKind::error, tr(L"Tej gry nie ma już w bibliotece"), active.name); navigationBoundary(); return; }
    // Graj on a game that is not here installs it, whatever its store.
    if (!active.installed && !active.preloaded && !active.installation.playable && !profileMay(profiles::Action::install)) return;
    if (active.giveaway_ends) { claimGiveaway(active); return; }
    if (launcherTile(active)) { openLauncher(active.source_id.substr(9)); return; } // A client opens; it is not a played game.
    if (appEntry(active)) { openApp(active); return; }
    if (switchToGame(active)) { focusPlayedGame(gameKey(active)); return; }
    if (macBuildFor(active) == MacBuild::intel32) {
        showNotification(NotificationKind::error, active.name, tr(L"To gra 32-bitowa, a ten system uruchamia tylko programy 64-bitowe. Poszukaj jej wersji dla Windows."));
        navigationBoundary();
        return;
    }
    // A preload: downloaded, not released yet; Steam installs it on the release day by itself.
    if (active.preloaded) {
        showNotification(NotificationKind::launch, active.name, tr(L"Pobrana wstępnie - gotowa do gry w dniu premiery."));
        audio_.context(); return;
    }
    // Its store's cloud saves first; the start comes back here once they are in.
    if (active.epic_managed && chooseEpicAccount(active, library_manager_ui::EpicPick::launch, via_steam)) return;
    if (storeCloudBefore(active, via_steam)) return;
    // Wersje: which one, asked every time; a program of its own starts past the store's client.
    if (askLaunchSet(active, via_steam)) return;
    const auto choice = std::exchange(launch_set_choice_, {});
    const auto* set = launchSet(choice.key, choice.index);
    const auto custom_exe = launchProgram(active);
    const std::wstring own_path = set && !set->program.empty() ? set->program : custom_exe;
    const bool own_program = !own_path.empty();
    // A game Aurelia is downloading: its card with the progress.
    if (aurelia_active_ && aurelia::validGame(active) && !active.installed && aurelia_downloads_.contains(active.app_id) && openAureliaInstall(active)) return;
    if (aurelia_active_ && aurelia::validGame(active) && (aurelia_operations_.contains(active.app_id) || aurelia_playing_.contains(active.app_id))) {
        showNotification(NotificationKind::error, L"Aurelia", tr(L"Operacja dla tej gry już trwa"), 0, {NoticeTarget::Action::temporary}); return;
    }
    // A game Aurelia manages is installed and launched through it; any other Steam game, or one
    // whose launch through Aurelia was refused, keeps the Steam client (below).
    if (!via_steam && !own_program && (aureliaManaged(active) || (aurelia_active_ && aurelia::validGame(active) && aurelia_downloads_.contains(active.app_id)))) {
        // Opcje uruchamiania → Skrypty: the script before the launch first.
        if (!launchScriptBefore(active, [active](Launcher& app) { app.aureliaLaunch(active); })) aureliaLaunch(active);
        return;
    }
    // Opcje uruchamiania → Uruchamianie: an installed game chosen to start through a plugin launch
    // provider goes through it instead of the store's own path (the activity watch follows the process).
    if (!via_steam && !own_program && active.installed) {
        if (const auto provider = selectedLaunchProvider(active)) {
            const auto chosen = *provider;
            if (!launchScriptBefore(active, [active, chosen](Launcher& app) { app.pluginLaunch(active, chosen); })) pluginLaunch(active, chosen);
            return;
        }
    }
#ifdef _WIN32
    if (active.source == GameSource::ubisoft && !active.installed && settings_.ubisoft_method != AppSettings::UbisoftMethod::connect) {
        ubiInstall(active);
        return;
    }
#endif
    if (active.openbnet_managed && !active.installed && !active.installation.playable) { openBnetInstall(active); return; }
    if (active.source == GameSource::gog && !active.installed && !gog_state_.account.empty() &&
        (!active.account_id.empty() || active.installation.active())) { openGogInstall(active); return; }
    if (active.source == GameSource::itch && !active.installed && !active.account_id.empty()) { openItchInstall(active); return; }
    if (active.source == GameSource::epic && !active.installed && !epic_state_.account.empty() &&
        (!active.account_id.empty() || active.installation.active())) { openEpicInstall(active); return; }
    if (active.source == GameSource::epic && active.epic_managed && !own_program) {
        launch_set_now_ = choice; // Its options go behind Epic's own (epic.cpp).
        if (!launchScriptBefore(active, [active](Launcher& app) { app.startEpicGame(active); })) startEpicGame(active);
        return;
    }
    // Amazon Games: an account title is installed through Nile; an installed one starts from its fuel.json.
    if (active.source == GameSource::amazon && !active.installed && amazonConnected() &&
        (!active.account_id.empty() || active.installation.active())) { openAmazonInstall(active); return; }
    // Xbox: with Instalacja przez Launchme an account's GDK title is installed by the helper; otherwise
    // (and for every other title) Instaluj opens the Xbox app.
    if (active.source == GameSource::xbox && !active.installed && xboxConnected() && xboxOwnInstall(active)) { openXboxInstall(active); return; }
    // A Steam game to install: the library picked in Launchme's dialog (src/app/steam_install.cpp).
    if (steamInstallDialogWanted(active) && openSteamInstall(active)) return;
    // An emulated game whose console has no emulator here: one added by hand can name its own command.
    if (active.kind == GameKind::nonsteam && active.source == GameSource::custom && active.installed && !active.play_action) {
        dismissMenu();
        if (canRemoveFromLibrary(active)) openCustomEditor(active.source_id, custom_game_ui::Item::arguments);
        showNotification(NotificationKind::error, std::wstring(tr(L"Brak emulatora: ")) + active.platform,
                         tr(L"Zainstaluj go w EmuDecku albo wpisz polecenie emulatora w Opcjach uruchamiania."), 0, {NoticeTarget::Action::emulation});
        return;
    }
    // A game added by hand without its file ("Wskaż plik"): its editor opens at the file.
    if (fileNotChosen(active)) {
        dismissMenu();
        openCustomEditor(active.source_id, desktop_mode_ ? custom_game_ui::Item::file : custom_game_ui::Item::file_browse);
        return;
    }
    const auto action = launchSetAction(active, set);
    std::error_code missing;
    if (own_program && !std::filesystem::is_regular_file(own_path, missing)) {
        showNotification(NotificationKind::error, tr(L"Nie znaleziono pliku gry"), own_path); navigationBoundary(); return;
    }
    if (!action) {
        if (localFileGame(active.source))
            showNotification(NotificationKind::error, tr(L"Nie znaleziono pliku gry"), active.play_action->target);
        else showNotification(NotificationKind::error, tr(L"Brak akcji dla tej gry"),
                              std::wstring(tr(L"Sprawdź konfigurację ")) + sourceName(active.source), 0, {NoticeTarget::Action::temporary});
        return;
    }
#ifndef _WIN32
    // A Windows game and no Proton or Wine on this computer: GE-Proton is downloaded, then it starts.
    if (action.kind == ActionKind::play && compatGame(active) && !compatToolReady(active)) { dismissMenu(); launch_set_choice_ = choice; compatProvision(active); return; }
    // Its anti-cheat runtime (EAC, BattlEye) without Steam: downloaded as Heroic does, then it starts.
    if (action.kind == ActionKind::play && compatGame(active))
        if (const auto runtime = compatMissingRuntime(active); !runtime.empty()) { dismissMenu(); launch_set_choice_ = choice; compatProvisionRuntime(active, runtime); return; }
    // An Xbox game Launchme installed: Visual C++ into its prefix the first time.
    if (action.kind == ActionKind::play && compatGame(active) && compatNeedsVcRuntime(active)) { dismissMenu(); launch_set_choice_ = choice; compatProvisionVcRuntime(active); return; }
#endif
    // A Steam game another remembered account installed: Steam restarts signed in to it first.
    if (action.kind == ActionKind::play && !own_program && !beginSteamAccountSwitch(active)) { launch_set_choice_ = choice; return; }
    bool started_emulation_intro = false;
    if (action.kind == ActionKind::play) {
        if (const auto intro = findEmulationIntro(active); !intro.empty())
            started_emulation_intro = startEmulationIntro(active, intro);
    }
    if (!started_emulation_intro) {
        if (settings_.launch_animation && action.kind == ActionKind::play) startLaunchAnimation(active);
        audio_.launch();
    }
    if (action.kind == ActionKind::play) { audio_.stopMusic(); companionModelRelease(); } // Her local model makes room first.
    pending_game_ = active;
    launch_set_now_ = choice;
    pending_launch_ = true;
    launch_age_ = 0;
    // Opcje uruchamiania → Skrypty: finishLaunch waits for the script before the launch (launch_script_wait_).
    if (action.kind == ActionKind::play) launchScriptBefore(active, {});
    // A GOG game: comet answers its Galaxy calls (achievements, stats) from now on.
    if (action.kind == ActionKind::play) startGogComet(active);
    dismissMenu();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::finishLaunch() {
    cancelled_launch_ = {};
    const auto choice = std::exchange(launch_set_now_, {});
    const auto* set = launchSet(choice.key, choice.index);
    auto action = launchSetAction(pending_game_, set); // Wersje: its program or options in place of the game's.
    pending_launch_ = false;
    // "Opcje uruchamiania…": a Steam game's own options go through steam.exe -applaunch.
    // Silent Steam launch is always enabled so Steam stays in the tray and never steals focus.
    if (const auto options = set ? set->options : launchArguments(pending_game_); !options.empty() && action.kind == ActionKind::play)
        action = steamOptionsAction(std::move(action), steam_executable_(), pending_game_.app_id, options, true);
    if (pending_game_.source == GameSource::steam && action.kind == ActionKind::play)
        action = silentSteamAction(std::move(action), steam_executable_());
#ifndef _WIN32
    // A Windows program runs through umu/Proton/Wine with the game's options in its prefix.
    if (compatGame(pending_game_)) action.compat = launch_options_store::compatLaunch(pending_game_);
    // The mods in its folder (game_mods.hpp): Wine is told to load their DLLs, unless the game's options say otherwise.
    if (action.compat && action.kind == ActionKind::play)
        if (const auto wanted = game_mods::overridesUnder(modsData(), gameFolder(pending_game_)); !wanted.empty()) {
            auto modded = std::make_shared<CompatLaunch>(*action.compat);
            const auto own = launch_options_catalog::dllEntries(modded->options.dll_overrides);
            for (const auto& entry : launch_options_catalog::dllEntries(wanted))
                if (std::none_of(own.begin(), own.end(), [&](const auto& set) { return set.dlls == entry.dlls; }))
                    modded->options.dll_overrides = launch_options_catalog::withDllOverride(modded->options.dll_overrides, entry.dlls, std::string_view(entry.mode));
            action.compat = std::move(modded);
        }
    if (action.compat && action.kind == ActionKind::play && gogCometWanted(pending_game_)) {
        gogGalaxyServiceIntoPrefix(*action.compat);
        gogOverlayWrap(action); // GOG Galaxy's overlay: galaxy-helper starts the game and attaches it.
    }
    // Zapisuj logi: Proton's or Wine's own log too (the runner's output is always kept).
    if (action.compat && (launchFlags(pending_game_) & launch_flag::log) && !action.compat->options.log) {
        auto logged = std::make_shared<CompatLaunch>(*action.compat);
        logged->options.log = true;
        action.compat = std::move(logged);
    }
#endif
#ifdef __APPLE__
    // The frame limit of a Windows game: DXMT's own (the other engines have none; they ignore it).
    if (const int limit = gameFpsLimit(gameKey(pending_game_)); action.kind == ActionKind::play && action.compat && limit > 0) {
        auto limited = std::make_shared<CompatLaunch>(*action.compat);
        auto& environment = limited->options.environment;
        auto config = std::find_if(environment.begin(), environment.end(), [](const auto& one) { return one.name == "DXMT_CONFIG"; });
        if (config == environment.end()) { environment.push_back({}); config = environment.end() - 1; config->name = "DXMT_CONFIG"; }
        config->value = game_hud::dxmtLimit(config->value, limit);
        action.compat = std::move(limited);
    }
#endif
#ifndef _WIN32
    // Its frames are measured, its widget shown and its limit kept by what it is started with (game_hud.hpp).
    if (action.kind == ActionKind::play) {
        auto more = game_hud::variables(gameHudLook(pending_game_, action.compat.get()));
        // A variable the game already has (its launch options) stays.
        std::erase_if(more, [&](const auto& one) {
            return std::any_of(action.environment.begin(), action.environment.end(), [&](const auto& own) { return own.first == one.first; });
        });
        action.environment.insert(action.environment.end(), more.begin(), more.end());
    }
#endif
    // Opcje uruchamiania's switches: the game's log begins, HDR goes on.
    const auto flags_key = gameKey(pending_game_);
    if (action.kind == ActionKind::play) launchFlagsBegin(pending_game_, &action);
    if (action.kind == ActionKind::play) startRecompSession(pending_game_, action);
#ifndef _WIN32
    if (action.compat && !launchLog(flags_key).empty())
        launchFlagsNote(flags_key, std::wstring(tr(L"Proton / Wine")) + L": " + (wine_runner::logFolder(userConfigDirectory()) / wine_runner::logName(*action.compat)).wstring() + L"(.log)");
#endif
#ifndef LAUNCHME_UI_TEST
    // Watch for Steam's progress window. Leave launch options and unknown dialogs visible.
    if (pending_game_.source == GameSource::steam && action.kind == ActionKind::play)
        steam_launch_window::watch(30000, alive_);
#endif
    auto result = execute_(hwnd_, action);
    if (result <= 32 && result != launch_error::cancelled && action.keep_focus) {
        // steam.exe refused (moved, blocked): the plain steam:// URL still starts the game.
        action = primaryGameAction(pending_game_);
        result = execute_(hwnd_, action);
    }
    // The started program's process, when Windows reports one (a link handed to a running
    // client has none): its process tree follows the session (scripts, .lnk, launcher stubs).
    std::shared_ptr<void> job;
    if (const HANDLE process = execute_ == executeGameAction ? takeLaunchedProcess() : HANDLE{}) {
        if (result > 32 && action.kind == ActionKind::play)
            if (const HANDLE created = launchJob(process)) job = ownLaunchJob(created);
        closeLaunchedProcess(process);
    }
    // Linux: why umu/Proton/Wine could not start it, and the options it went without.
    [[maybe_unused]] const auto problems = execute_ == executeGameAction ? takeLaunchProblems() : LaunchProblems{};
    std::wstring skipped;
#ifndef _WIN32
    for (const auto& code : problems.missing)
        if (const auto* text = launch_options_catalog::text(wine_runner::problemText(code)); text && *text) skipped += (skipped.empty() ? L"" : L"; ") + std::wstring(text);
    if (action.kind == ActionKind::play && result != launch_error::cancelled) {
        if (launch_reports_.size() >= 128 && !launch_reports_.contains(flags_key)) launch_reports_.erase(launch_reports_.begin());
        launch_reports_[flags_key] = {problems.runner, problems.prefix, problems.client, skipped, {}};
    }
#endif
    if (result <= 32) {
        stopRecompSession(flags_key);
        launchFlagsEnd(flags_key, L"Not started (error " + std::to_wstring(static_cast<long long>(result)) + L")");
    }
    // Not started after its script before the launch ran: the script after the exit undoes what it did.
    if (const auto* scripts = launchScripts(flags_key); result <= 32 && action.kind == ActionKind::play && scripts && !scripts->before.empty())
        runLaunchScript(flags_key, pending_game_.name, launch_scripts::Phase::exited);
    else launchFlagsNote(flags_key, L"Started");
    if (result <= 32) {
        stopLaunchAnimation();
        stopEmulationIntro();
        if (!anyActiveSession()) { audio_.resumeMusic(); companionModelReturn(); }
        if (result == launch_error::cancelled) return; // The user said no (UAC, the client's own dialog).
        const bool file = std::filesystem::path(action.target).has_root_path() && action.target.find(L"://") == std::wstring::npos;
        const auto title = action.kind == ActionKind::open_client ? tr(L"Nie udało się otworzyć klienta") :
                           action.kind == ActionKind::install ? tr(L"Nie udało się rozpocząć instalacji") : tr(L"Nie udało się uruchomić gry");
        std::wstring detail;
#ifndef _WIN32
        if (!problems.error.empty()) detail = launch_options_catalog::text(wine_runner::problemText(problems.error));
#endif
        if (!detail.empty()) {} // umu/Proton/Wine's own reason ("No Proton or Wine…").
        else if (result == launch_error::no_handler && !file)
            detail = std::wstring(sourceName(pending_game_.source)) + L": " + tr(L"klient nie jest zainstalowany");
        else if ((result == launch_error::file_missing || result == launch_error::path_missing) && file)
            detail = std::wstring(tr(L"Brak pliku: ")) + action.target;
        else if (result == launch_error::denied && file)
            detail = std::wstring(tr(L"Brak dostępu: ")) + action.target;
        else if (file || localFileGame(pending_game_.source)) detail = action.target; // A file on disk: show which one.
        else detail = std::wstring(tr(L"Sprawdź, czy ")) + sourceName(pending_game_.source) + tr(L" jest dostępny");
#ifndef _WIN32
        if (action.kind == ActionKind::play) launch_reports_[flags_key].failure = detail;
#endif
        showNotification(NotificationKind::error, title, pending_game_.name + L" · " + detail, 0,
                         {NoticeTarget::Action::launch_options, flags_key});
    } else if (action.kind == ActionKind::play) {
        // Silent Steam (and console startup intros): wait longer for the game's window so we can focus it cleanly.
        beginGameSession(pending_game_, (action.keep_focus || emulationIntroActive()) ? silent_focus_ms : default_focus_ms, std::move(job));
        // Clients and updates can take a while. An option whose program is missing is named.
        if (!skipped.empty())
            showNotification(NotificationKind::launch, pending_game_.name, tr(L"Uruchamianie bez: ") + skipped, 0,
                             {NoticeTarget::Action::launch_options, flags_key});
        if (settings_.quick_resume) freezeOthers(gameKey(pending_game_));
        // On return the started game waits at the front of Recent, focused; under the
        // cover animation (or console startup intro) the view behind it changes only when it ends.
        if (launchAnimationActive() || emulationIntroActive()) launch_played_key_ = gameKey(pending_game_);
        else focusPlayedGame(gameKey(pending_game_));
    }
}

void Launcher::startLaunchAnimation(const Game& game) {
    if (!settings_.launch_animation) return;
    launch_animation_title_ = game.name;
    launch_platform_ = activePlatformName(game);
    launch_artwork_key_ = gameKey(game);
    launch_animation_started_ = std::chrono::steady_clock::now();
    launch_animation_ending_.reset();
    launch_animation_rested_ = false;
    launch_progress_ = 0;
    dismissMenu(); closeQuick(); closeFriends(); closeCategoryMenu();
    cancelEnterHold(); cancelTabHold();
    // Its background and logo on the focused card (the picture uses them); missing ones are asked for.
    if (selected_ < cards_.size() && gameKey(cards_[selected_].game) == launch_artwork_key_) {
        if (const auto* art = art_.find(launch_artwork_key_)) {
            if (art->hero) renderer_.setHero(selected_, art->hero, art->hero_tone, false, art->hero_focus);
            if (art->logo) renderer_.setLogo(selected_, art->logo);
        }
        requestArt(game, CoverMessage::Kind::hero);
        requestArt(game, CoverMessage::Kind::logo);
    }
    if (const auto centre = settings_.launch_centre; centre != AppSettings::LaunchCentre::logo && centre != AppSettings::LaunchCentre::name && centre != AppSettings::LaunchCentre::none) {
        if (centre != AppSettings::LaunchCentre::square) requestArt(game, CoverMessage::Kind::poster);
        if (centre == AppSettings::LaunchCentre::medium) requestArt(game, CoverMessage::Kind::disc);
        requestArt(game, CoverMessage::Kind::cover);
        bindLaunchArt();
    }
    POINT cursor{};
    if (GetCursorPos(&cursor) && WindowFromPoint(cursor) == hwnd_) SetCursor(nullptr);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// The picture in its middle, as soon as it is there: the kind chosen, else the other shape of the same game.
void Launcher::bindLaunchArt() {
    using Centre = AppSettings::LaunchCentre;
    const auto centre = settings_.launch_centre;
    if (centre != Centre::poster && centre != Centre::square && centre != Centre::medium) return;
    const auto* art = art_.find(launch_artwork_key_);
    if (!art) return;
    const bool square = art->cover && (centre == Centre::square || !art->poster);
    if (const auto& picture = square ? art->cover : art->poster)
        renderer_.setLaunchArt(picture, square ? art->focus : CropFocus{}, centre == Centre::medium ? art->disc : ImageBytes{});
}

void Launcher::stopLaunchAnimation() {
    if (!launchAnimationActive()) return;
    renderer_.setLaunchArt({}, {}, {});
    launch_animation_started_.reset();
    launch_animation_ending_.reset();
    launch_animation_rested_ = false;
    launch_animation_title_.clear();
    launch_artwork_key_.clear();
    launch_played_key_.clear();
    POINT cursor{};
    if (GetCursorPos(&cursor) && WindowFromPoint(cursor) == hwnd_) SetCursor(LoadCursorW(nullptr, IDC_ARROW));
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// The picture stays until the game is there (src/ui/launch_animation.hpp):
// - another program's window in front (the game, its own launcher): it rests, still, behind it. A
//   store client's window (Steam's "Preparing to launch", an update) or the desktop is not the game:
//   the picture goes on, and the launcher seen again after it is still waiting;
// - the launcher seen again after the game's window while the game runs (Alt+Tab, the Guide's home):
//   it fades out;
// - in front all along: at least `seconds`, then for as long as the game has shown no window of its
//   own (its process may already run: a splash, a shader compile, an anti-cheat), never beyond `longest`;
// - the game's session ending (or failing to start) ends it at once (onGameActivity).
void Launcher::tickLaunchAnimation(std::chrono::steady_clock::time_point now) {
    if (!launchAnimationActive()) return;
    bindLaunchArt();
    if (launch_animation_ending_) {
        if (now - *launch_animation_ending_ >= std::chrono::duration<float>(launch_animation::fade_out)) endLaunchAnimation();
        return;
    }
    if (pending_launch_) return; // Waiting for a Steam account switch: the game is not started yet.
    const float age = std::chrono::duration<float>(now - *launch_animation_started_).count();
    if (const HWND foreground = overlay_backend_.foreground(); foreground != hwnd_) {
        // No foreground at all is a moment between two windows; a client's or the shell's is not the game.
        if (foreground && !leftByGame(foreground)) launch_animation_rested_ = true;
        return;
    }
    const auto session = game_sessions_.find(launch_artwork_key_);
    const bool running = session != game_sessions_.end() && session->second.running();
    if (launch_animation_rested_ && running) { fadeLaunchAnimation(now); return; }
    if (age < launch_animation::seconds) return;
    if (age < launch_animation::longest && session != game_sessions_.end()) return;
    fadeLaunchAnimation(now);
}

void Launcher::fadeLaunchAnimation(std::chrono::steady_clock::time_point now) {
    if (!launchAnimationActive() || launch_animation_ending_) return;
    launch_animation_ending_ = now;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// Behind the game the picture is still: no frames until it is seen again (or fades out).
bool Launcher::launchAnimationMoving(std::chrono::steady_clock::time_point) const {
    if (!launchAnimationActive()) return false;
    if (launch_animation_ending_) return true;
    if (overlay_backend_.foreground() == hwnd_) return true;
    return !launch_animation_rested_;
}

// X (Backspace, the mouse's back button) hides the picture early, the game starts on; the press that started the game
// (and its repeats) does not.
bool Launcher::dismissLaunchAnimation(std::chrono::steady_clock::time_point now) {
    if (!launchAnimationActive() || now - *launch_animation_started_ < std::chrono::duration<float>(launch_animation::dismiss_after)) return false;
    endLaunchAnimation();
    return true;
}

// Its session is there: the start can be given up.
bool Launcher::launchCancellable() const { return launchAnimationActive() && !launch_animation_ending_ && !pending_launch_ && game_sessions_.contains(launch_artwork_key_); }

// Anuluj (B, Esc): the picture goes and the game that was starting is closed.
bool Launcher::cancelGameLaunch(std::chrono::steady_clock::time_point now) {
    const bool close = launchCancellable();
    const auto key = launch_artwork_key_;
    if (!dismissLaunchAnimation(now)) return false;
    if (!close) return true;
    cancelGameFocus();
    auto game = trackedGame(key);
    if (gameKey(game) != key) game = pending_game_;
    if (gameKey(game) != key) return true;
    if (sessionProcesses(key, game).empty()) cancelled_launch_ = {game, GetTickCount64() + 30000, 0}; // Steam may still be on its way with it.
    closeGame(game);
    return true;
}

void Launcher::pollCancelledLaunch(uint64_t now) {
    auto& gone = cancelled_launch_;
    if (!gone.until || now < gone.next) return;
    gone.next = now + 1000;
    if (now >= gone.until) { gone = {}; return; }
    const auto game = gone.game;
    const auto processes = sessionProcesses(gameKey(game), game);
    if (processes.empty()) return;
    gone = {};
    if (game_sessions_.contains(gameKey(game))) closeGame(game);
    else quick_resume_.terminate(processes);
}

void Launcher::endLaunchAnimation() {
    const auto played = std::move(launch_played_key_);
    stopLaunchAnimation();
    if (screen_ == ScreenMode::details) {
        store_jobs_->generation.fetch_add(1);
        details_loading_ = false;
    }
    if (screen_ != ScreenMode::shelves) showCategory(category_);
    focusPlayedGame(played);
}
