// Included after LauncherUiTest: Ustawienia → Profile, "Kto gra?" with its PIN pad, and what a child's profile sees
// and may do (src/app/profiles.cpp, profiles_sign_in.cpp). Captures: profiles-*.png.
#include "../src/artwork/background_focus.hpp"
#include "../src/ui/boot_logo.hpp"
int LauncherUiTest::profiles(HWND window) {
    using namespace settings_ui;
    using Modal = Launcher::Modal;
    const auto root = userConfigDirectory();
    std::error_code ignored;
    std::filesystem::remove(root / L"profiles.json", ignored);
    std::filesystem::remove_all(root / L"profiles", ignored);
    struct Cleanup {
        std::filesystem::path root;
        ~Cleanup() {
            std::error_code ec;
            std::filesystem::remove(root / L"profiles.json", ec); std::filesystem::remove(root / L"sign-in.ticket", ec);
            std::filesystem::remove(root / L"play-today.txt", ec); std::filesystem::remove_all(root / L"profiles", ec);
        }
    } cleanup{root};

    Launcher app;
    app.hwnd_ = window; app.execute_ = fakeExecute; app.boundary_feedback_ = [] {};
    app.settings_.launch_animation = false;
    int restarts = 0;
    app.update_restart_ = [&](const std::filesystem::path&) { ++restarts; return false; }; // Refused: the test goes on.
    if (!app.renderer_.initialize(window)) return 9900;
    const auto capture = [&](const std::wstring& name) {
        for (int i = 0; i < 40; ++i) { app.last_frame_ -= std::chrono::milliseconds(16); app.tick(); } // The home screen has come in by then.
        for (int i = 0; i < 200 && app.profiles_.sign_in.alpha > 0 && app.profiles_.sign_in.alpha < 1; ++i) { Sleep(5); app.tick(); }
        wchar_t folder[32768]{};
        if (!GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, static_cast<DWORD>(std::size(folder)))) return true;
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); }) && SUCCEEDED(app.renderer_.draw_result_for_test);
    };
    auto library = std::make_unique<LibraryMessage>(); library->account = 1;
    library->games = {Game{620, L"Portal 2"}, Game{413150, L"Stardew Valley"}, Game{292030, L"The Witcher 3"}, Game{504230, L"Celeste"}};
    for (auto& game : library->games) { game.installed = true; game.last_played = 1766300000 + static_cast<long long>(game.app_id % 97) * 3600; }
    app.onLibrary(std::move(library));
    // The owner's collection for the child, with one game hidden in Launchme.
    auto& edits = app.library_state_.collections;
    edits.names["local:kids"] = L"Dla dzieci";
    const SteamCollection kids{L"Dla dzieci", {}, "local:kids"};
    for (const auto& game : app.installed_library_)
        if (game.app_id != 292030) setCollectionMember(edits, app.account_, kids, game, true);
    app.library_state_.hidden.insert(app.hiddenKey(Game{504230, L"Celeste"}));
    app.buildShelves();

    // ---- The section -------------------------------------------------------------------------------
    app.settings_state_.category = static_cast<int>(Category::profiles);
    app.openSettings();
    app.settings_state_.selectCategory(static_cast<int>(Category::profiles));
    app.settings_state_.options = true;
    app.buildSettingsRows();
    const auto at = [&](Id id, const std::string& key = {}) {
        for (size_t i = 0; i < app.settings_rows_.size(); ++i)
            if (app.settings_rows_[i].id == id && (key.empty() || app.settings_rows_[i].key == key)) return static_cast<int>(i);
        return -1;
    };
    const auto focus = [&](Id id, const std::string& key = {}) {
        const int row = at(id, key);
        if (row >= 0) app.settings_state_.selected[app.settings_state_.category] = row;
        return row >= 0;
    };
    // Alone: the owner and "Dodaj profil", no question about the start.
    if (at(Id::profile_person, "owner") < 0 || at(Id::profile_add) < 0 || at(Id::profile_sign_in) >= 0 || at(Id::profile_switch) >= 0) return 9901;
    if (!focus(Id::profile_add)) return 9902;
    app.settingsActivate(); // Opens the new person's page.
    if (app.profiles_.store.people.size() != 2 || !app.settings_state_.at(Page::profile)) return 9903;
    const auto child = app.profiles_.store.people[1].id;
    if (!std::filesystem::exists(::profiles::folder(root, child) / L"settings.ini")) return 9904; // Starts with this language and look.
    if (!focus(Id::profile_kind)) return 9905;
    app.settings_state_.editing = true; app.settings_state_.choice = 1; app.settingsChoose(app.settings_rows_[static_cast<size_t>(app.settings_state_.row())]);
    if (app.profiles_.store.people[1].kind != ::profiles::Kind::child || at(Id::profile_admin) >= 0 || at(Id::profile_rule, "chat") < 0) return 9906;
    if (!focus(Id::profile_rule, "screenshots")) return 9907;
    app.settingsActivate();
    if (!app.profiles_.store.people[1].rules.screenshots || ::profiles::load(root).store.people[1].rules.screenshots != true) return 9908;
    app.editProfiles([&](::profiles::Store& store) {
        store.people[0].name = L"Ala"; store.people[0].avatar = "wizard";
        store.people[1].name = L"Kuba"; store.people[1].avatar = "dragon";
        store.people[1].rules.collections = {"local:kids"};
        store.people[1].rules.time = {60, 120, 8 * 60, 20 * 60};
        ::profiles::Profile other; other.id = ::profiles::newId(); other.name = L"Ola"; other.avatar = "owl"; other.admin = true;
        store.people.push_back(other);
        return true;
    });
    app.buildSettingsRows();
    if (!capture(L"profiles-child.png")) return 9909;
    if (!focus(Id::profile_time_page)) return 9910;
    app.settingsActivate();
    if (!app.settings_state_.at(Page::profile_time) || !capture(L"profiles-time.png")) return 9911;
    app.back();
    if (!focus(Id::profile_collection_page)) return 9912;
    app.settingsActivate();
    if (at(Id::profile_collection, "local:kids") < 0 || !app.settings_rows_[static_cast<size_t>(at(Id::profile_collection, "local:kids"))].checked) return 9913;
    app.back(); app.back();
    // A child in the house: administrators without a PIN are told to set one.
    if (at(Id::profile_pin_missing) < 0 || at(Id::profile_sign_in) < 0 || !capture(L"profiles-list.png")) return 9914;
    const auto pin = ::profiles::makePin("2580");
    if (!pin || !app.editProfiles([&](::profiles::Store& store) { store.people[0].pin = *pin; store.people[2].pin = *pin; return true; })) return 9915;
    app.buildSettingsRows();
    if (at(Id::profile_pin_missing) >= 0) return 9916;
    app.setDesktopMode(true);
    app.openSettings(); app.settings_state_.selectCategory(static_cast<int>(Category::profiles)); app.buildSettingsRows();
    if (!capture(L"profiles-list-desktop.png")) return 9917;

    // ---- Kto gra? ----------------------------------------------------------------------------------
    app.openSignIn();
    if (app.topModal() != Modal::sign_in || !capture(L"profiles-sign-in-desktop.png")) return 9920;
    app.modalKey(VK_ESCAPE, false);
    if (app.signInOpen()) return 9921; // While running it can be closed.
    app.setDesktopMode(false);
    // The child has a wallpaper of their own: pointing at them brings it up, pointing away puts it out.
    if (wchar_t picture[32768]{}; GetEnvironmentVariableW(L"LAUNCHME_UI_WALLPAPER", picture, static_cast<DWORD>(std::size(picture)))) {
        auto theirs = loadPersonSettings(root / L"settings.ini", ::profiles::folder(root, child) / L"settings.ini");
        theirs.wallpaper = AppSettings::WallpaperKind::picture; theirs.wallpaper_file = picture; theirs.ui_accent_rgb = 0x57D1F0;
        if (!savePersonSettings(theirs, root / L"settings.ini", ::profiles::folder(root, child) / L"settings.ini")) return 9922;
        app.showSignIn(true);
        app.modalKey(VK_RIGHT, false);
        for (int i = 0; i < 400 && app.profiles_.sign_in.backdrop_mix < 1; ++i) { Sleep(5); app.tick(); app.paint(); }
        if (app.profiles_.sign_in.backdrop != 1 || app.profiles_.sign_in.backdrop_mix < 1 || !capture(L"profiles-sign-in-wallpaper.png")) return 9922;
        app.modalKey(VK_LEFT, false);
        for (int i = 0; i < 400 && app.profiles_.sign_in.backdrop != 0; ++i) { Sleep(5); app.tick(); }
        if (app.profiles_.sign_in.backdrop != 0 || app.profiles_.sign_in.backdrop_mix > 0) return 9922;
        app.closeSignIn();
        for (int i = 0; i < 400 && app.profiles_.sign_in.alpha > 0; ++i) { Sleep(5); app.tick(); }
    }
    {
        // Without a wallpaper: the background of the game last played, and never a hidden one's.
        const auto remembered = [&] { return file_io::readText(::profiles::folder(root, app.profiles_.current) / L"sign-in-art.txt", 32768); };
        const auto art = [&](uint32_t id, uint8_t tint) {
            const auto file = gameArtworkPath(Game{id, L""}, ArtworkKind::hero, coverCacheDirectory());
            const auto bytes = pngFixture(tint, 960, 310);
            std::error_code ec; std::filesystem::create_directories(file.parent_path(), ec);
            return atomic_file::write(file, std::span<const uint8_t>(bytes)) ? text_encoding::utf8Lenient(file.wstring()) : std::string{};
        };
        std::vector<Game> played;
        for (const auto& game : app.public_library_) if (isGame(game) && game.app_id && game.last_played) played.push_back(game);
        std::sort(played.begin(), played.end(), [](const Game& a, const Game& b) { return a.last_played > b.last_played; });
        if (played.size() < 2) return 9960;
        const auto first = art(played[0].app_id, 90), second = art(played[1].app_id, 200);
        app.rememberSignInArt();
        if (first.empty() || remembered() != first) return 9961;
        const auto key = app.hiddenKey(played[0]);
        app.library_state_.hidden.insert(key); app.buildShelves();
        if (!app.profiles_.art_due) return 9962;
        app.rememberSignInArt();
        if (remembered() != second) return 9963;
        app.library_state_.hidden.erase(key); app.buildShelves(); app.rememberSignInArt();
        // The part of it chosen in "Popraw kadr" goes with it, and is gone with another picture.
        if (!saveBackgroundFocus(played[0], file_io::readBytes(text_encoding::wideLenient(first), 1 << 20), {0.2f, 0.5f}, coverCacheDirectory())) return 9969;
        app.rememberSignInArt();
        if (remembered() != first + "\n200 500") return 9970;
        app.showSignIn(true);
        if (const auto& chosen = app.profiles_.sign_in.backdrops[static_cast<size_t>(app.profiles_.sign_in.selected)]; std::abs(chosen.focus_x - 0.2f) > 0.001f || chosen.focus_y != 0.5f) return 9971;
        clearBackgroundFocus(played[0], coverCacheDirectory()); app.rememberSignInArt();
        if (remembered() != first) return 9972;
        const auto& backdrops = app.profiles_.sign_in.backdrops;
        const auto mine = static_cast<size_t>(app.profiles_.sign_in.selected);
        if (mine >= backdrops.size() || backdrops[mine].video || text_encoding::utf8Lenient(backdrops[mine].file.wstring()) != first) return 9964;
        for (int i = 0; i < 400 && app.profiles_.sign_in.backdrop_mix < 1; ++i) { Sleep(5); app.tick(); app.paint(); }
        if (app.profiles_.sign_in.backdrop_mix < 1) return 9965;
        // A capture draws on a target of its own, as after a sleep or a lost graphics card: the picture has to come back
        // on it, and no frame may fail on a bitmap of the old one.
        if (wchar_t folder[32768]{}; GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, static_cast<DWORD>(std::size(folder)))) {
            bool failed = false, back = false;
            const bool saved = app.renderer_.captureForTest(std::filesystem::path(folder) / L"profiles-sign-in-last-game.png", [&] {
                for (int i = 0; i < 400 && !failed && !back; ++i) {
                    back = app.renderer_.signInImageReady();
                    app.paint();
                    failed = FAILED(app.renderer_.draw_result_for_test);
                    if (!back) Sleep(5);
                }
            });
            if (!saved || failed) return 9967;
            if (!back) return 9968;
        }
        app.closeSignIn();
        for (int i = 0; i < 400 && app.profiles_.sign_in.alpha > 0; ++i) { Sleep(5); app.tick(); }
        std::error_code ec;
        for (const auto& path : {first, second}) std::filesystem::remove(text_encoding::wideLenient(path), ec);
        app.rememberSignInArt();
        if (!remembered().empty()) return 9966; // No picture left: only the light.
        std::filesystem::remove(::profiles::folder(root, app.profiles_.current) / L"sign-in-art.txt", ec);
    }
    app.showSignIn(true);
    if (!capture(L"profiles-sign-in.png")) return 9922;
    // The logo at the start goes to black and this comes out of it (src/ui/boot_logo.hpp).
    app.boot_logo_seconds_ = 1.60f;
    if (!capture(L"profiles-sign-in-from-logo.png")) return 9922;
    app.boot_logo_seconds_ = -1;
    // LAUNCHME_UI_START_FRAMES=<folder>: the first five seconds of a start as frames for a clip, 60 a second.
    if (wchar_t frames[32768]{}; GetEnvironmentVariableW(L"LAUNCHME_UI_START_FRAMES", frames, static_cast<DWORD>(std::size(frames)))) {
        for (int i = 0; i < 300; ++i) {
            app.last_frame_ = std::chrono::steady_clock::now() - std::chrono::microseconds(16667);
            app.tick();
            const float seconds = static_cast<float>(i) / 60;
            app.boot_logo_seconds_ = seconds < boot_logo::total ? seconds : -1;
            wchar_t name[32]; swprintf(name, std::size(name), L"start-%03d.png", i);
            if (!app.renderer_.captureForTest(std::filesystem::path(frames) / name, [&] { app.paint(); })) return 9922;
        }
        app.boot_logo_seconds_ = -1;
    }
    app.modalKey(VK_ESCAPE, false);
    if (!app.signInOpen()) return 9923; // At the start somebody has to come in.
    if (app.profileAllows(::profiles::Action::play)) return 9924; // Nothing is done for nobody.
    {
        // "Zasilanie" under the people: the computer's actions, and nothing that opens somebody's launcher.
        using Item = power_menu::Item;
        std::optional<PowerAction> asked;
        const auto actions = app.power_actions_; const auto act = app.power_;
        app.power_actions_ = [] { return std::vector{PowerAction::sleep, PowerAction::restart, PowerAction::shutdown}; };
        app.power_ = [&](PowerAction action) { asked = action; return true; };
        app.modalKey(VK_DOWN, false);
        if (!app.profiles_.sign_in.on_power || !capture(L"profiles-sign-in-power.png")) return 9973;
        app.modalKey(VK_RETURN, false);
        if (app.topModal() != Modal::power_menu || app.power_items_ != std::vector{Item::exit, Item::sleep, Item::restart, Item::shutdown, Item::cancel}) return 9974;
        app.power_was_open_ = true; app.power_opened_at_ = std::chrono::steady_clock::now() - std::chrono::seconds(1); // Risen.
        if (!capture(L"profiles-sign-in-power-menu.png")) return 9975;
        app.modalKey(VK_DOWN, false); app.modalKey(VK_RETURN, false);
        if (asked) return 9976; // Asked twice.
        app.modalKey(VK_RETURN, false);
        if (asked != PowerAction::sleep || app.topModal() != Modal::sign_in) return 9977;
        app.modalKey(VK_UP, false);
        if (app.profiles_.sign_in.on_power) return 9978;
        app.power_actions_ = actions; app.power_ = act;
    }
    app.modalKey(VK_RETURN, false); // The owner, who has a PIN.
    if (!app.profiles_.sign_in.pin) return 9925;
    for (const char digit : {'1', '1', '1', '1'}) app.modalKey(static_cast<WPARAM>(digit), false);
    if (!app.signInOpen() || app.profiles_.sign_in.message.empty() || ::profiles::load(root).store.wrong_pins != 1) return 9926; // Auto-checked on 4th digit and counted on disk.
    app.modalKey('2', false); app.modalKey('5', false);
    if (!capture(L"profiles-pin.png")) return 9927;
    {
        const auto view = app.renderer_.viewport();
        const auto layout = sign_in::layoutOf(view.width, view.height, app.signInView());
        const auto key = layout.key(7); // 8, by the mouse.
        app.click((key.left + 5 + (key.right - key.left) / 2) * view.scale, (key.top + key.bottom) * 0.5f * view.scale, false);
        if (app.profiles_.sign_in.typed != "258") return 9928;
        const auto zero = layout.key(sign_in::key_zero);
        app.click((zero.left + zero.right) * 0.5f * view.scale, (zero.top + zero.bottom) * 0.5f * view.scale, false);
    }
    if (app.signInOpen() || restarts || !app.profileAllows(::profiles::Action::play)) return 9929; // Auto-accepted on 4th digit; their data was open already.
    // Somebody else: a ticket and a restart, never this process.
    app.openSignIn(); app.modalKey(VK_RIGHT, false); app.modalKey(VK_RETURN, false);
    if (restarts != 1 || app.profiles_.current != "owner") return 9930;
    if (std::filesystem::exists(root / L"sign-in.ticket")) return 9931; // The refused restart leaves no open door.
    app.closeSignIn();

    // ---- The child ---------------------------------------------------------------------------------
    while (app.settingsOpen()) app.back();
    app.profiles_.current = child;
    { // A restart uses the owner's presentation and access rules, but keeps this child's stars.
        LibraryState parental = app.library_state_;
        parental.display_platform["shortcut:42"] = L"Switch";
        parental.game_power["shortcut:42"].fan = {"fancontrol", "Gaming", "Desktop"};
        LibraryState personal;
        personal.collections.members[personal_stars_scope]["steam:620"] = true;
        const auto folder = ::profiles::folder(root, child);
        if (!saveLibraryState(parental, root / L"library-state.ini") || !saveLibraryState(personal, folder / L"library-state.ini")) return 99109;
        auto reopened = std::make_unique<Launcher>();
        reopened->profiles_.current = child;
        reopened->profiles_.store = app.profiles_.store;
        const auto before = profileDirectory();
        setProfileDirectory(folder);
        reopened->initializeLibraryPreferences();
        setProfileDirectory(before);
        if (reopened->library_state_.display_platform != parental.display_platform ||
            reopened->library_state_.game_power != parental.game_power || !reopened->isFavorite(Game{620, L"Portal 2"}) ||
            reopened->library_state_.collections.names != parental.collections.names) return 99110;
    }
    app.settings_.companion = false; // As their start does.
    app.local_time_ = [] { SYSTEMTIME now{}; now.wYear = 2026; now.wMonth = 12; now.wDay = 22; now.wDayOfWeek = 2; now.wHour = 15; return now; };
    app.loadPlayTime();
    app.buildShelves(); app.rebuildCards();
    // Two games are in the collection and not hidden; the Witcher is not theirs, Celeste is hidden by the owner.
    if (app.public_library_.size() != 2 || !app.private_category_.games.empty()) return 9940;
    for (const auto& game : app.public_library_) if (game.app_id == 292030 || game.app_id == 504230) return 9941;
    {
        const auto game = app.public_library_.front();
        const auto owner = app.library_state_.collections;
        const auto count = app.public_library_.size();
        if (!app.favoritesShown() || app.isFavorite(game)) return 99101;
        app.toggleFavorite(game);
        if (!app.isFavorite(game) || app.desktopFavoriteGames().size() != 1 || !app.profileSees(game)) return 99102;
        if (!capture(L"profiles-child-star.png")) return 99103;
        app.toggleFavorite(game);
        auto unchanged = app.library_state_.collections;
        unchanged.members.erase(personal_stars_scope);
        if (app.isFavorite(game) || unchanged != owner || app.public_library_.size() != count) return 99104;
        app.openHudMenu();
        if (app.hud_menu_ || app.power_menu_) return 99105;
        app.lossless_.version = "3.3.0.0";
        app.lossless_.program = L"mock.exe";
        app.lossless_.key = gameKey(game);
        app.lossless_.profile.emplace();
        std::vector<drawer_page::Row> rows;
        app.losslessPanelRows(rows, gameKey(game));
        if (rows.size() != 1 || rows.front().id != drawer_page::Id::scaling) return 99106;
        auto fresh = game;
        fresh.last_played = 0;
        app.library_state_.recent_hidden[gameKey(fresh)] = 1;
        app.openDetails(fresh);
        if (app.detailsActions().more || app.favoriteDetailAction() < 0) return 99107;
        if (!capture(L"profiles-child-details.png")) return 99108;
        app.back();
        app.library_state_.recent_hidden.erase(gameKey(fresh));
        app.lossless_.program.clear(); app.lossless_.version.clear();
    }
    if (!capture(L"profiles-child-home.png")) return 9942;
    app.pending_launch_ = false;
    app.launchGame(Game{292030, L"The Witcher 3"}); // A link to a game that is not theirs.
    if (app.pending_launch_) return 9943;
    app.openStores(); app.openCompanion(); app.openScreenshots({});
    if (app.screen_ == ScreenMode::plugin_page || app.companionOpen()) return 9944;
    while (app.screen_ != ScreenMode::shelves) app.back();
    app.openSettings();
    for (int category = 0; category < static_cast<int>(std::size(categories)); ++category) { // Nothing of the grown-ups' in any of them.
        app.settings_state_.selectCategory(category); app.buildSettingsRows();
        if ((app.settings_state_.category == category) != settings_ui::categoryOpen(category) || app.settings_rows_.empty()) { // A closed one leads to theirs.
            std::cerr << "category " << category << " shows " << app.settings_state_.category << ", rows " << app.settings_rows_.size() << '\n';
            return 9946;
        }
        for (const auto& row : app.settings_rows_)
            if (row.id == Id::profile_add || row.id == Id::steam_key || row.id == Id::update || row.id == Id::storage_clear_cache || row.id == Id::theme_studio) return 9945;
    }
    app.settings_state_.selectCategory(static_cast<int>(Category::profiles)); app.buildSettingsRows();
    if (at(Id::profile_unlock) < 0 || settings_ui::categoryOpen(static_cast<int>(Category::system))) return 9946;
    if (!capture(L"profiles-child-settings.png")) return 9947;
    while (app.settingsOpen()) app.back();
    app.profiles_.today.played_seconds = 60 * 60; // The hour of a weekday is over.
    app.launchGame(app.public_library_.front());
    if (app.pending_launch_ || !app.signInOpen() || !capture(L"profiles-time-over.png")) return 9948;
    { // Joining a friend's game is playing too: not with the time up, and never a game that is not theirs.
        for (int i = 0; i < 3 && app.signInOpen(); ++i) app.signInBack();
        static int joined; joined = 0;
        app.execute_ = [](HWND, const GameAction& action) -> INT_PTR { joined += action.target.starts_with(L"steam://join") ? 1 : 0; return 33; };
        FriendInfo person; person.id = 76561198000000001ULL; person.name = L"Kuba"; person.app_id = app.public_library_[0].app_id; person.lobby = 109775240912345678ULL;
        app.joinFriend(person);
        if (joined || !app.signInOpen()) return 9955;
        for (int i = 0; i < 3 && app.signInOpen(); ++i) app.signInBack();
        person.app_id = 292030; app.joinFriend(person);
        if (joined) return 9956;
        app.execute_ = fakeExecute;
        app.launchGame(Game(app.public_library_[0])); // The administrator's question again.
    }
    for (const char digit : {'2', '5', '8', '0'}) app.modalKey(static_cast<WPARAM>(digit), false);
    app.modalKey(VK_RETURN, false);
    if (app.signInOpen() || app.profileTimeLeft().minutes != 30) return 9949;
    // Closing Tryb TV asks a grown-up; the downloads and the tray name nothing of the others'.
    if (!app.requestClose() || app.closing_ || !app.signInOpen()) return 9950;
    app.closeSignIn();
    app.openDownloads();
    if (app.screen_ == ScreenMode::downloads) return 9951;
    for (const auto& game : app.trayRecentGames()) if (!app.profileSees(game)) return 9952;
    { // Updating Launchme is a grown-up's: no icon for a child, and the PIN before anything starts.
        const auto version = app.app_version_;
        app.app_version_ = L"0.9.22";
        app.update_.available = updater::Release{};
        app.update_.available->version = L"0.9.23"; app.update_.available->notes = L"## New\n- One.";
        const auto tools = app.desktopTools();
        if (std::find(tools.begin(), tools.end(), desktop_ui::Tool::update) != tools.end()) return 9957;
        app.updateAction();
        if (!app.signInOpen() || app.whatsNewOpen()) return 9958;
        for (const char digit : {'2', '5', '8', '0'}) app.modalKey(static_cast<WPARAM>(digit), false);
        if (app.signInOpen() || !app.whatsNewOpen()) return 9959;
        app.closeWhatsNew();
        app.update_.available.reset(); app.app_version_ = version;
    }
    { // A game's menu: to play and to look at it. What changes the game, its files or the library opens nothing.
        const Game game = app.public_library_.front();
        for (const int row : {0, 1, 2, 3, 4, 5, 6, 7}) {
            using enum context_menu::Item;
            if (row >= context_menu::rows(app.menuRows())) break;
            const auto item = context_menu::item(row, app.menuRows());
            if (item == artwork || item == launch || item == merge || item == uninstall || item == hide || item == saves || item == collections || item == folder) return 9960;
        }
        if (app.canUninstall(game) || app.launchEditable(game) || app.canToggleSteamPrivate(game) || !app.pluginContext(game).empty()) return 9961;
        const auto screen = app.screen_;
        const auto hidden = app.library_state_.hidden;
        static int opened; opened = 0;
        app.execute_ = [](HWND, const GameAction&) -> INT_PTR { ++opened; return 33; };
        app.openArtworkBrowser(game, {}, {}); app.openCropEditor(game, false); app.openBulkCovers({game}, false);
        app.openLaunchEditor(game, custom_game_ui::Tab::general); app.openCustomEditor({}); app.openMergeDialog(game); app.openIdentifyFor(game);
        app.openSaveCenter(&game); app.askRestoreSaves(game); app.gameSaves(game, false, false, {}); app.toggleHidden(game);
        app.toggleSteamPrivate(game); app.askExcludeGame(game); app.uninstallGame(game); app.openGameUpdate(game);
        app.desktopNewCollection({game}); app.openCollectionManager(game); app.openRatingSource(); app.openGlanceBrowser(L"https://example.com/", false);
        if (app.screen_ != screen || app.settingsOpen() || app.custom_editor_.open || app.library_dialog_.open || app.bulk_ui_.open || app.exit_prompt_ ||
            app.topDialog() != Launcher::Modal::none || app.library_state_.hidden != hidden || opened) {
            std::cerr << "the child opened something: screen " << static_cast<int>(app.screen_) << ", programs " << opened << '\n';
            return 9962;
        }
        Game missing = game; missing.installed = false; // Theirs, but not here: installing it is a grown-up's.
        app.launchGame(missing);
        if (app.pending_launch_ || opened || app.topDialog() != Launcher::Modal::none) return 9963;
        app.execute_ = fakeExecute;
    }
    // Awake again: the owner's PIN first.
    app.profiles_.current = "owner";
    app.resumedFromSleep();
    if (!app.signInOpen() || !app.profiles_.sign_in.start || app.profileAllows(::profiles::Action::play)) return 9953;
    if (!::profiles::resetPins(root) || ::profiles::load(root).store.people[0].pin.set()) return 9954;
    return 0;
}
