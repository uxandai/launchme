// Included after LauncherUiTest: Aplikacje, the programs beside the games. Detection, the file picker and the start are fakes.
namespace {
std::vector<GameAction> app_launches;
INT_PTR appExecute(HWND, const GameAction& action) { app_launches.push_back(action); return 33; }
}

int LauncherUiTest::appsLibrary(HWND window) {
    using namespace settings_ui;
    Launcher app; app.hwnd_ = window; app.execute_ = appExecute; app_launches.clear();
    app.boundary_feedback_ = [] {};
    if (!app.renderer_.initialize(window)) return 15000;
    const auto root = userConfigDirectory() / L"apps-fixture";
    std::filesystem::create_directories(root);
    const auto own = root / L"Notatnik.exe";
    std::ofstream(own) << "x";
    app.launcher_probe_ = [own] {
        launchers::Probe probe;
        probe.windows = false; probe.mac = true; probe.applications = {"/Applications"};
        probe.exists = [own](const std::filesystem::path& file) {
            return file == own || file == "/Applications/Spotify.app" || file == "/Applications/Discord.app" || file == "/Applications/Stremio.app" ||
                   file == "/Applications/VLC.app" || file == "/Applications/Steam.app" || file == "/Applications/Firefox.app";
        };
        return probe;
    };
    const auto pumpFor = [&](const std::function<bool()>& done) {
        for (int i = 0; i < 2000; ++i) {
            MSG message{};
            while (PeekMessageW(&message, window, remote_message, remote_message, PM_REMOVE)) app.onRemote(std::unique_ptr<RemoteMessage>(reinterpret_cast<RemoteMessage*>(message.lParam)));
            if (done()) return true;
            Sleep(5);
        }
        return false;
    };
    const auto capture = [&](const wchar_t* name) {
        wchar_t folder[4096]{};
        if (!GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096)) return true;
        app.settings_motion_.valid = false;
        for (int i = 0; i < 40; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); app.paint(); } // The tiles have faded in.
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); });
    };
    const auto rowOf = [&](Id id, std::string_view key = {}) {
        return std::find_if(app.settings_rows_.begin(), app.settings_rows_.end(), [&](const Row& row) { return row.id == id && (key.empty() || row.key == key); });
    };
    const auto press = [&](Id id, std::string_view key = {}) {
        const auto row = rowOf(id, key);
        if (row == app.settings_rows_.end()) return false;
        app.settings_state_.selected[app.settings_state_.category] = static_cast<int>(row - app.settings_rows_.begin());
        app.settings_state_.options = true; app.settings_state_.editing = false; app.ensureSettingVisible();
        app.settingsActivate();
        return true;
    };
    const auto listed = [&](std::string_view key) {
        const auto* row = app.findCategory("apps");
        return row && std::any_of(row->games.begin(), row->games.end(), [&](const Game& game) { return gameKey(game) == key; });
    };
    auto steam = std::make_unique<LibraryMessage>(); steam->account = 1; steam->games = {Game{620, L"Portal 2"}, Game{400, L"Portal"}};
    app.onLibrary(std::move(steam));
    app.loadApps();
    if (app.findCategory("apps") || app.apps_looking_) return 15001; // Off by default: nothing is looked for.

    // Off, its row waits in the "Więcej platform" fold; switching it on finds the programs.
    app.openSettings(); app.settings_state_.selectCategory(static_cast<int>(Category::library)); app.platforms_all_ = false; app.buildSettingsRows();
    const auto platform = [&] {
        return std::find_if(app.settings_rows_.begin(), app.settings_rows_.end(), [](const Row& row) { return row.id == Id::pc_platform && row.source == GameSource::app; });
    };
    if (platform() != app.settings_rows_.end() || rowOf(Id::platforms_more) == app.settings_rows_.end()) return 15027;
    app.platforms_all_ = true; app.buildSettingsRows();
    if (platform() == app.settings_rows_.end() || platform()->checked) return 15002;
    app.settings_state_.selected[app.settings_state_.category] = static_cast<int>(platform() - app.settings_rows_.begin());
    app.settings_state_.options = true; app.settings_state_.editing = false;
    app.settingsActivate();
    if (!app.appsShown() || !pumpFor([&] { return app.apps_known_; })) return 15003;
    if (!listed("app:spotify") || !listed("app:discord") || !listed("app:steam") || listed("app:firefox")) return 15004;
    if (!capture(L"apps-overview.png")) return 15005;
    app.openPlatformSettings(GameSource::app);
    if (rowOf(Id::app_add) == app.settings_rows_.end() || rowOf(Id::app_found, "firefox") == app.settings_rows_.end() || rowOf(Id::app_found, "firefox")->checked ||
        !rowOf(Id::app_found, "spotify")->checked) return 15006;
    if (!capture(L"apps-settings.png")) return 15007;
    // A browser waits until it is switched on; the answer is kept on disk.
    if (!press(Id::app_found, "firefox") || !listed("app:firefox") || !press(Id::app_found, "steam") || listed("app:steam")) return 15008;
    if (const auto saved = apps::load(userConfigDirectory() / L"apps.json"); !saved.readable || saved.shown != std::map<std::string, bool, std::less<>>{{"firefox", true}, {"steam", false}}) return 15009;
    // One of the player's own, once.
    app.pick_path_ = [own](HWND, bool, const std::filesystem::path&) { return own; };
    if (!press(Id::app_add) || app.app_choice_.added.size() != 1 || app.app_choice_.added[0].name != L"Notatnik") return 15010;
    const auto own_key = "app:" + app.app_choice_.added[0].id;
    if (!listed(own_key) || !press(Id::app_add) || app.app_choice_.added.size() != 1) return 15011;
    app.notifications_.clear();
    if (!pumpFor([&] { return !app.apps_looking_; }) || rowOf(Id::app_added) == app.settings_rows_.end()) return 15012;
    while (app.settingsOpen()) app.back();

    // Beside the games, not among them.
    app.openLibrary();
    if (std::any_of(app.grouped_library_.begin(), app.grouped_library_.end(), appEntry) || app.grouped_library_.size() != 2) return 15013;
    if (std::any_of(app.categories_[0].games.begin(), app.categories_[0].games.end(), appEntry)) return 15014;
    for (const auto& game : app.companionGames()) if (game.key.starts_with("app:")) return 15015;
    app.openCategoryLibrary("apps");
    if (app.screen_ != ScreenMode::library || app.cards_.size() != 6) return 15016;
    if (!capture(L"apps-library.png")) return 15017;
    app.showCategory(static_cast<size_t>(app.findCategory("apps") - app.categories_.data()));
    if (!capture(L"apps-home.png")) return 15018;

    // Its menu: open, favourite, collections, picture, hide, remove; nothing about playing. Opening starts the program and nothing else.
    const auto spotify = std::find_if(app.cards_.begin(), app.cards_.end(), [](const GameCard& card) { return gameKey(card.game) == "app:spotify"; });
    if (spotify == app.cards_.end()) return 15019;
    app.selected_ = static_cast<size_t>(spotify - app.cards_.begin());
    const auto rows = app.menuRows();
    if (context_menu::offered(context_menu::Item::details, rows) || context_menu::offered(context_menu::Item::saves, rows) || context_menu::offered(context_menu::Item::launch, rows) ||
        context_menu::offered(context_menu::Item::exclude, rows) || context_menu::offered(context_menu::Item::identify, rows) ||
        !context_menu::offered(context_menu::Item::primary, rows) || !context_menu::offered(context_menu::Item::artwork, rows) || !context_menu::offered(context_menu::Item::remove, rows)) return 15020;
    const Game game = app.cards_[app.selected_].game;
    if (app.actionLabel(game) != L"Otwórz") return 15021;
    app.launchGame(game);
    app.openDetails(game);
    if (app_launches.size() != 2 || std::filesystem::path(app_launches[0].target) != std::filesystem::path("/Applications/Spotify.app") || app.pending_launch_ || app.screen_ == ScreenMode::details || !app.game_sessions_.empty()) return 15022;

    // Usuń z biblioteki and Cofnij, for a found one and an added one.
    app.askRemoveFromLibrary(game);
    if (listed("app:spotify") || app.exit_prompt_ || !app.undoLast() || !listed("app:spotify")) return 15023;
    const auto* row = app.findCategory("apps");
    const Game added = *std::find_if(row->games.begin(), row->games.end(), [&](const Game& item) { return gameKey(item) == own_key; });
    app.askRemoveFromLibrary(added);
    if (listed(own_key) || !app.app_choice_.added.empty() || !app.undoLast() || !listed(own_key)) return 15024;
    // Hidden like a game; the search finds the visible ones.
    app.search_query_ = L"stremio"; app.updateSearch();
    if (app.search_results_.size() != 1 || gameKey(app.search_results_[0]) != "app:stremio") return 15025;
    app.settings_.enabled_pc_sources.erase("app");
    app.buildShelves();
    if (app.findCategory("apps") || std::any_of(app.public_library_.begin(), app.public_library_.end(), appEntry)) return 15026;
    return 0;
}
