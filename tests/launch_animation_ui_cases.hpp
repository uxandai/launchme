#include "../src/ui/launch_animation.hpp"

int LauncherUiTest::launchAnimation(HWND window) {
    Launcher app; app.hwnd_ = window; app.execute_ = fakeExecute;
    app.foreground_ = [](HWND) { return false; }; // Losing focus must not extend the animation.
    app.overlay_backend_.foreground = [window] { return window; };
    app.steam_libraries_ = [] { return std::vector<steam_accounts::Folder>{}; }; // Not this computer's Steam.
    if (!app.renderer_.initialize(window)) return 2500;
    auto library = std::make_unique<LibraryMessage>(); library->account = 1;
    library->games = {Game{620, L"Portal 2"}, Game{400, L"Portal"}};
    app.onLibrary(std::move(library));
    app.openSettings();
    // Biblioteka → Uruchamianie: the picture is always on, without a switch of its own.
    app.settings_state_.selectCategory(static_cast<int>(settings_ui::Category::library)); app.buildSettingsRows();
    if (std::any_of(app.settings_rows_.begin(), app.settings_rows_.end(), [](const auto& item) { return item.title == L"Animacja uruchamiania gry"; }) ||
        !app.settings_.launch_animation || !loadAppSettings().launch_animation) return 2501;
    app.showCategory(0); app.openLibrary(); app.focusCard(0);
    const auto game = app.cards_[0].game;

    app.notification_center_.items.clear(); app.notifications_.clear();
    dispatched.clear(); app.launch();
    if (!app.launchAnimationActive() || !app.pending_launch_ || app.launch_animation_title_ != game.name || app.launch_artwork_key_ != gameKey(game)) return 2508;
    const auto started = *app.launch_animation_started_;
    app.tick(); // Launch immediately, rather than waiting for the animation to finish.
    if (app.pending_launch_ || dispatched.size() != 1 || !app.launchAnimationActive() || app.launch_progress_ != 0) return 2509;
    if (!app.notification_center_.items.empty() || !app.notifications_.empty()) return 10942;
    app.launch(); app.click(200, 200, true);
    PadReading pad{}; pad.connected = true;
    app.controller(pad); pad.buttons = XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_DPAD_RIGHT; app.controller(pad);
    if (dispatched.size() != 1 || app.selected_ != 0 || app.quick_open_) return 2510;
    app.tickLaunchAnimation(started + std::chrono::milliseconds(800));
    if (!app.launchAnimationActive() || app.screen_ != ScreenMode::library) return 2511;
    app.tickLaunchAnimation(started + std::chrono::seconds(5)); // About ten seconds, not a blink.
    if (!app.launchAnimationActive()) return 2523;
    using launch_animation::seconds;
    using launch_animation::fade_out;
    if (seconds < 8 || launch_animation::opacity(0) != 0 || launch_animation::opacity(0.2f) <= 0 || launch_animation::opacity(0.2f) >= 1 ||
        launch_animation::opacity(seconds * 0.5f) != 1 || launch_animation::opacity(seconds) != 1 || launch_animation::opacity(600) != 1 ||
        launch_animation::opacity(seconds, fade_out) != 0 || launch_animation::opacity(seconds, fade_out * 0.5f) <= 0 ||
        launch_animation::opacity(seconds, fade_out * 0.5f) >= 1 || launch_animation::opacity(seconds, 0) != 1 ||
        launch_animation::longest < 60 ||
        launch_animation::logo(0) != 0 || launch_animation::logo(3) != 1) return 2519;
    // The white dot flies at one speed from one touch of the ring to the next, never leaving it, and keeps going.
    for (int i = 0; i <= 400; ++i) {
        const float time = static_cast<float>(i) * 0.37f;
        const auto d = launch_animation::dot(time), later = launch_animation::dot(time + 0.01f);
        const float radius = std::hypot(d.x, d.y), step = std::hypot(later.x - d.x, later.y - d.y);
        if (radius > 1.0001f || step > 0.06f) return 2538;
    }
    const auto touch = launch_animation::dot(launch_animation::bounce_seconds * 3);
    if (std::abs(std::hypot(touch.x, touch.y) - 1) > 0.001f || std::hypot(launch_animation::dot(launch_animation::bounce_seconds * 3.5f).x,
        launch_animation::dot(launch_animation::bounce_seconds * 3.5f).y) > 0.9f) return 2539;
    if (launch_animation::dot(1).x == launch_animation::dot(30).x && launch_animation::dot(1).y == launch_animation::dot(30).y) return 2540;

    auto captures = userConfigDirectory() / L"launch-captures";
    wchar_t folder[4096]{};
    if (const auto count = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096); count && count < 4096) captures = folder;
    std::filesystem::create_directories(captures);
    app.renderer_.setCover(0, pngFixture(100, 180, 180), {});
    app.launch_animation_started_ = std::chrono::steady_clock::now() - std::chrono::milliseconds(250);
    if (!app.renderer_.captureForTest(captures / L"cover-launch-enter.png", [&] { app.paint(); })) return 2520;
    app.launch_animation_started_ = std::chrono::steady_clock::now() - std::chrono::milliseconds(4000);
    if (!app.renderer_.captureForTest(captures / L"cover-launch.png", [&] { app.paint(); })) return 2512;
    // What stands in its middle: the game's logo, poster, square cover, disc or cartridge, name, or nothing.
    {
        using Centre = AppSettings::LaunchCentre;
        // LAUNCHME_UI_ART: a folder with one game's real pictures, for screenshots.
        const auto real = [](const wchar_t* file, std::vector<uint8_t> otherwise) {
            wchar_t from[4096]{};
            if (const auto count = GetEnvironmentVariableW(L"LAUNCHME_UI_ART", from, 4096); !count || count >= 4096) return otherwise;
            std::ifstream input(std::filesystem::path(from) / file, std::ios::binary);
            std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(input), {}};
            return bytes.empty() ? otherwise : bytes;
        };
        auto& art = app.art_.at(app.launch_artwork_key_);
        art.poster = shareImage(real(L"library_600x900.jpg", pngFixture(140, 200, 300))); art.cover = shareImage(real(L"cover.jpg", pngFixture(60, 240, 240)));
        app.renderer_.setHero(0, real(L"library_hero.jpg", pngFixture(90, 320, 180)));
        if (GetEnvironmentVariableW(L"LAUNCHME_UI_ART", nullptr, 0)) app.renderer_.setLogo(0, real(L"logo.png", pngFixture(200, 200, 60)));
        const auto platform = app.launch_platform_;
        for (const auto& [centre, console, name] : {std::tuple{Centre::logo, L"", L"launch-centre-logo.png"}, {Centre::poster, L"", L"launch-centre-poster.png"},
                 {Centre::square, L"", L"launch-centre-square.png"}, {Centre::medium, L"", L"launch-centre-disc.png"}, {Centre::medium, L"SNES", L"launch-centre-cartridge.png"},
                 {Centre::medium, L"Switch", L"launch-centre-card.png"}, {Centre::name, L"", L"launch-centre-name.png"}, {Centre::none, L"", L"launch-centre-none.png"}}) {
            app.settings_.launch_centre = centre;
            app.launch_platform_ = *console ? std::wstring(console) : platform;
            app.bindLaunchArt();
            app.launch_animation_started_ = std::chrono::steady_clock::now() - std::chrono::milliseconds(4000);
            const bool pictured = centre == Centre::poster || centre == Centre::square || centre == Centre::medium;
            if (!app.renderer_.captureForTest(captures / name, [&] { app.paint(); }) || (pictured && !app.renderer_.launchArtForTest())) return 2541;
        }
        app.settings_.launch_status = false; // The picture alone.
        if (!app.renderer_.captureForTest(captures / L"launch-centre-no-status.png", [&] { app.paint(); })) return 2542;
        app.settings_.launch_centre = Centre::medium;
        saveAppSettings(app.settings_);
        if (const auto saved = loadAppSettings(); saved.launch_centre != Centre::medium || saved.launch_status) return 2543;
        app.settings_.launch_centre = Centre::logo; app.settings_.launch_status = true; app.launch_platform_ = platform;
        saveAppSettings(app.settings_);
    }
    app.launch_animation_started_ = started;
    // Back hides it early, but not the press that started the game.
    if (app.dismissLaunchAnimation(started + std::chrono::milliseconds(300)) || !app.launchAnimationActive()) return 2521;
    if (!app.dismissLaunchAnimation(started + std::chrono::seconds(2))) return 2522;
    if (app.launchAnimationActive() || app.screen_ != ScreenMode::shelves || dispatched.size() != 1) return 2513;
    // X does the same; B, once the game was told to start, gives it up: no session is left, and it is closed should it still come.
    {
        app.focusCard(0); app.game_sessions_.clear(); app.cancelGameFocus();
        std::vector<GameProcess> alive;
        int ended = 0;
        const auto resume = app.quick_resume_;
        app.quick_resume_.find = [&](const Game&) { return alive; };
        app.quick_resume_.terminate = [&](const auto& list) { ended += static_cast<int>(list.size()); return process_freeze::Result::ok; };
        app.settings_.input_hints = true;
        app.launch(); app.tick();
        if (!app.launchCancellable()) return 2544;
        app.launch_animation_started_ = std::chrono::steady_clock::now() - std::chrono::milliseconds(4000);
        if (!app.renderer_.captureForTest(captures / L"launch-hints.png", [&] { app.paint(); })) return 2545;
        const auto press = [&](WORD button) { pad.buttons = 0; app.controller(pad); pad.buttons = button; app.controller(pad); pad.buttons = 0; app.controller(pad); };
        press(XINPUT_GAMEPAD_X);
        if (app.launchAnimationActive() || app.game_sessions_.empty() || app.cancelled_launch_.until || dispatched.size() != 2) return 2546;
        app.game_sessions_.clear(); app.cancelGameFocus(); app.focusCard(0);
        app.launch(); app.tick();
        app.launch_animation_started_ = std::chrono::steady_clock::now() - std::chrono::milliseconds(4000);
        press(XINPUT_GAMEPAD_B);
        if (app.launchAnimationActive() || !app.game_sessions_.empty() || !app.cancelled_launch_.until || ended) return 2547;
        const auto at = app.cancelled_launch_.until - 20000;
        app.pollCancelledLaunch(at);
        if (ended || !app.cancelled_launch_.until) return 2548;
        alive.push_back(GameProcess{77});
        app.pollCancelledLaunch(at + 1500); app.pollCancelledLaunch(at + 3000);
        if (ended != 1 || app.cancelled_launch_.until) return 2549;
        app.quick_resume_ = resume;
        app.game_sessions_.clear(); dispatched.resize(1);
        app.showCategory(0); app.openLibrary(); // Closed, it left the home's row.
    }
    // Left alone in front, it stays while the game still starts and while it runs without having
    // shown a window (a splash, a shader compile), up to its longest wait.
    const auto after = [&](std::chrono::milliseconds ms) { return *app.launch_animation_started_ + ms; };
    const auto past = std::chrono::milliseconds(static_cast<int>(seconds * 1000) + 50);
    const auto fade = std::chrono::milliseconds(static_cast<int>(fade_out * 1000) + 50);
    const auto run = [&](uint64_t at) { app.game_sessions_.at(gameKey(app.pending_game_)).observe(GameActivity::running, at); };
    app.focusCard(0); app.game_sessions_.clear(); app.cancelGameFocus();
    app.launch(); app.tick();
    if (!app.launchAnimationActive() || !app.game_sessions_.contains(app.launch_artwork_key_)) return 2524;
    app.tickLaunchAnimation(after(past)); // The game is not there yet.
    if (!app.launchAnimationActive() || app.launch_animation_ending_) return 2525;
    run(GetTickCount64());
    app.tickLaunchAnimation(after(past)); // Running; its window is still being brought forward.
    if (!app.launchAnimationActive() || app.launch_animation_ending_ || app.launch_focus_key_ != app.launch_artwork_key_) return 2526;
    app.cancelGameFocus();
    app.tickLaunchAnimation(after(past));
    if (!app.launchAnimationActive() || app.launch_animation_ending_) return 2537;
    app.tickLaunchAnimation(after(std::chrono::seconds(static_cast<int>(launch_animation::longest) + 1)));
    if (!app.launchAnimationActive() || !app.launch_animation_ending_ || !app.launchAnimationMoving(after(past))) return 2527;
    app.tickLaunchAnimation(*app.launch_animation_ending_ + fade);
    if (app.launchAnimationActive() || app.screen_ != ScreenMode::shelves) return 2528;
    // A game that never shows, the launcher in front: it gives up after its longest wait.
    app.focusCard(0); app.game_sessions_.clear(); app.cancelGameFocus();
    app.launch(); app.tick();
    app.tickLaunchAnimation(after(std::chrono::seconds(static_cast<int>(launch_animation::longest) - 1)));
    if (!app.launchAnimationActive() || app.launch_animation_ending_) return 2529;
    app.tickLaunchAnimation(after(std::chrono::seconds(static_cast<int>(launch_animation::longest) + 1)));
    if (!app.launch_animation_ending_) return 2530;
    app.stopLaunchAnimation();
    // The game takes the foreground: the picture rests behind it, still (no frames), as long as it runs.
    HWND foreground = window;
    app.overlay_backend_.foreground = [&] { return foreground; };
    app.focusCard(0); app.game_sessions_.clear(); app.cancelGameFocus();
    app.launch(); app.tick();
    run(GetTickCount64());
    foreground = reinterpret_cast<HWND>(static_cast<UINT_PTR>(0x5678));
    app.tickLaunchAnimation(after(std::chrono::seconds(2)));
    if (!app.launchAnimationActive() || !app.launch_animation_rested_ || app.launchAnimationMoving(after(std::chrono::seconds(2)))) return 2531;
    app.tickLaunchAnimation(after(std::chrono::minutes(30)));
    if (!app.launchAnimationActive() || app.launch_animation_ending_) return 2532;
    foreground = nullptr; // A moment between two windows changes nothing.
    app.tickLaunchAnimation(after(std::chrono::minutes(30)));
    if (!app.launchAnimationActive() || app.launch_animation_ending_) return 2533;
    // Seen again (Alt+Tab back): it fades out over the launcher.
    foreground = window;
    app.tickLaunchAnimation(after(std::chrono::minutes(31)));
    if (!app.launch_animation_ending_) return 2534;
    app.tickLaunchAnimation(*app.launch_animation_ending_ + fade);
    if (app.launchAnimationActive()) return 2535;
    // The game ends while the picture rests behind it: it ends with the session.
    app.focusCard(0); app.game_sessions_.clear(); app.cancelGameFocus();
    app.launch(); app.tick();
    const auto started_at = GetTickCount64();
    run(started_at);
    foreground = reinterpret_cast<HWND>(static_cast<UINT_PTR>(0x5678));
    app.tickLaunchAnimation(after(std::chrono::seconds(3)));
    for (const uint64_t at : {started_at + 1000, started_at + 3000}) {
        auto message = std::make_unique<GameActivityMessage>();
        message->generation = app.game_activity_jobs_->generation.load(); message->observed_at = at;
        message->activities.emplace_back(app.launch_artwork_key_, GameActivity::stopped);
        app.onGameActivity(std::move(message));
    }
    if (app.launchAnimationActive() || !app.game_sessions_.empty()) return 2536;
    app.overlay_backend_.foreground = [window] { return window; };
    dispatched.resize(1);

    // Failure reveals the error right away, without leaving a fake loading screen.
    app.game_sessions_.clear(); app.focusCard(0);
    app.execute_ = [](HWND, const GameAction&) -> INT_PTR { return 31; };
    app.launch(); app.finishLaunch();
    if (app.launchAnimationActive() || app.notifications_.empty() || app.audio_.music_target_ <= 0) return 2515;
    app.execute_ = fakeExecute; app.settings_.launch_animation = false;
    app.launch();
    if (app.launchAnimationActive() || !app.pending_launch_) return 2516;
    app.finishLaunch();
    if (app.launchAnimationActive() || dispatched.size() != 2) return 2517;
    // Installation/client actions use their existing feedback even with the effect enabled.
    app.settings_.launch_animation = true; app.game_sessions_.clear();
    app.cards_[app.selected_].game.installed = false;
    app.launch();
    if (app.launchAnimationActive() || !app.pending_launch_) return 2518;
    app.finishLaunch();

    // Biblioteka → Steam: "Ciche uruchamianie Steam" and "Ukryj okno „Uruchamianie…” Steam"
    // are hidden from UI and always enabled. A Steam game always goes through steam.exe -silent,
    // without foreground permission and with a longer focus handoff, even if old config had =0.
    app.settings_.launch_animation = false; app.game_sessions_.clear(); app.cancelGameFocus();
    app.openSettings();
    app.settings_state_.selectCategory(static_cast<int>(settings_ui::Category::library)); app.buildSettingsRows();
    app.openPlatformSettings(GameSource::steam); // Steam's own options live on its page.
    const auto silent_row = std::find_if(app.settings_rows_.begin(), app.settings_rows_.end(),
        [](const auto& item) { return item.id == settings_ui::Id::steam_silent_launch || item.id == settings_ui::Id::steam_hide_launch_window; });
    if (silent_row != app.settings_rows_.end()) return 5104;
    app.settings_.steam_silent_launch = false; // Even with legacy =0, silent launch stays active.
    app.showCategory(0); app.openLibrary(); app.focusCard(0);
    static std::vector<GameAction> silent_actions;
    silent_actions.clear();
    app.steam_executable_ = [] { return std::filesystem::path(L"C:\\Steam\\steam.exe"); };
    app.execute_ = [](HWND, const GameAction& action) -> INT_PTR { silent_actions.push_back(action); return 42; };
    const auto url = L"steam://rungameid/" + std::to_wstring(app.cards_[app.selected_].game.app_id);
    app.launch(); app.finishLaunch();
    if (silent_actions.size() != 1 || silent_actions[0].target != L"C:\\Steam\\steam.exe" ||
        silent_actions[0].arguments != L"-silent -- \"" + url + L"\"" || !silent_actions[0].keep_focus ||
        app.launch_focus_until_ < GetTickCount64() + 30000) return 5106;
    // steam.exe refused: the plain steam:// URL still starts the game, with the usual handoff.
    app.game_sessions_.clear(); app.cancelGameFocus(); silent_actions.clear();
    app.execute_ = [](HWND, const GameAction& action) -> INT_PTR { silent_actions.push_back(action); return action.keep_focus ? 2 : 42; };
    app.launch(); app.finishLaunch();
    if (silent_actions.size() != 2 || silent_actions[1].target != url || silent_actions[1].keep_focus ||
        app.launch_focus_until_ > GetTickCount64() + 16000) return 5107;
    app.game_sessions_.clear(); app.cancelGameFocus(); app.execute_ = fakeExecute;
    app.steam_executable_ = [] { return std::filesystem::path{}; };
    app.settings_.steam_silent_launch = true; app.saveSettings();

    // Przełączanie kont Steam (on by default): a game another remembered account installed restarts
    // Steam signed in to it before it starts; the launch waits for the switch, a failed one ends it.
    {
        using namespace steam_accounts;
        static std::vector<std::string> switched;
        switched.clear(); dispatched.clear();
        app.account_ = steam_id_offset + 1;
        app.steam_accounts_ = [] { return std::vector<Account>{{steam_id_offset + 2, "second", L"Second", true, false}, {steam_id_offset + 3, "third", L"Third", false, false}}; };
        app.steam_switcher_ = [](const Account& account) { switched.push_back(account.account_name); return true; };
        if (!app.settings_.steam_account_switch || !app.settings_.steam_install_dialog) return 5110;
        app.showCategory(0); app.openLibrary(); app.focusCard(0);
        // The focused card (each launch can move the focus to the started game on the home screen).
        const auto prepare = [&](uint64_t owner, bool installed) {
            auto& game = app.cards_[app.selected_].game;
            game.installed = installed; game.steam_owner = owner; game.installation = {};
            return game.app_id;
        };
        const auto switched_url = L"steam://rungameid/" + std::to_wstring(prepare(steam_id_offset + 2, true));
        app.launch();
        if (!app.pending_launch_ || !app.steam_switch_pending_) return 5111;
        for (int i = 0; i < 6; ++i) { app.last_frame_ -= std::chrono::milliseconds(200); app.tick(); }
        if (!dispatched.empty() || !app.pending_launch_) return 5112; // The game waits for Steam.
        for (int i = 0; i < 200 && switched.empty(); ++i) Sleep(5);
        if (switched != std::vector<std::string>{"second"}) return 5113;
        app.steamSwitchFinished(app.steam_switch_generation_, true, L"Second");
        for (int i = 0; i < 15 && app.pending_launch_; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); }
        if (app.pending_launch_ || dispatched.size() != 1 || dispatched.back() != switched_url) return 5114;
        // A failed switch cancels the launch; an account Steam has not remembered is left to Steam.
        app.game_sessions_.clear(); app.cancelGameFocus(); dispatched.clear();
        prepare(steam_id_offset + 2, true);
        app.launch();
        if (!app.steam_switch_pending_) return 5127;
        app.steamSwitchFinished(app.steam_switch_generation_, false, L"Second");
        app.tick();
        if (app.pending_launch_ || app.steam_switch_pending_ || !dispatched.empty() || app.notifications_.empty()) return 5115;
        // A switcher that throws ends as a failed switch (runOnWorker): no launch stays held back.
        app.game_sessions_.clear(); app.cancelGameFocus(); app.notifications_.clear();
        app.steam_switcher_ = [](const Account&) -> bool { throw std::runtime_error("steam.exe vanished"); };
        prepare(steam_id_offset + 2, true);
        app.launch();
        if (!app.steam_switch_pending_) return 5128;
        for (const auto until = GetTickCount64() + 5000; app.steam_switch_pending_ && GetTickCount64() < until; Sleep(5)) {
            MSG m{};
            while (PeekMessageW(&m, window, remote_message, remote_message, PM_REMOVE))
                app.onRemote(std::unique_ptr<RemoteMessage>(reinterpret_cast<RemoteMessage*>(m.lParam)));
        }
        app.tick();
        if (app.steam_switch_pending_ || app.pending_launch_ || !dispatched.empty() || app.notifications_.empty()) return 5129;
        app.steam_switcher_ = [](const Account& account) { switched.push_back(account.account_name); return true; };
        prepare(steam_id_offset + 3, true);
        app.launch();
        if (!app.pending_launch_ || app.steam_switch_pending_) return 5116;
        app.finishLaunch(); app.game_sessions_.clear(); app.cancelGameFocus();
        prepare(app.account_, true); // Its own account: no switch.
        app.launch();
        if (!app.pending_launch_ || app.steam_switch_pending_) return 5117;
        app.finishLaunch(); app.game_sessions_.clear(); app.cancelGameFocus();

        // Instalacja Steam w launcherze (on by default): Install opens Launchme's dialog on the library
        // with the most free space; Install there writes the stub (a fake) and closes it.
        static std::vector<std::wstring> installs;
        installs.clear(); dispatched.clear();
        app.steam_libraries_ = [] {
            constexpr uint64_t gb = 1024ull * 1024 * 1024;
            return std::vector<Folder>{{L"C:\\Program Files (x86)\\Steam", 40 * gb, 500 * gb}, {L"D:\\SteamLibrary", 812 * gb, 1800 * gb}};
        };
        app.steam_app_record_ = [](uint32_t id) -> std::optional<steam_appinfo::App> {
            constexpr uint64_t gb = 1024ull * 1024 * 1024;
            steam_appinfo::App record; record.app_id = id; record.name = L"Game"; record.depots.push_back({"", "", "", 38 * gb, 61 * gb});
            return record;
        };
        const auto arrive = [&](const auto& ready) { // The workers' answers.
            for (const auto until = GetTickCount64() + 5000; !ready() && GetTickCount64() < until; Sleep(5)) {
                MSG m{};
                while (PeekMessageW(&m, window, remote_message, remote_message, PM_REMOVE))
                    app.onRemote(std::unique_ptr<RemoteMessage>(reinterpret_cast<RemoteMessage*>(m.lParam)));
            }
            return ready();
        };
        // What Steam's manifest says of the game, as its library scan brings it.
        const auto manifest = [&](uint32_t id, std::optional<Installation> work, bool installed) {
            LibraryMessage scan; scan.installation_update = true; scan.account = app.account_; scan.excluded = app.excluded_ids_;
            for (const auto& known : app.installed_library_) if (known.app_id != id) scan.games.push_back(known);
            for (const auto& known : app.private_category_.games) if (known.source == GameSource::steam && known.kind == GameKind::steam) scan.private_games.push_back(known);
            if (work || installed) {
                Game copy = app.gog_install_ui_.game; copy.app_id = id; copy.installed = installed; copy.installation = work.value_or(Installation{});
                copy.install_directory = L"D:\\SteamLibrary\\steamapps\\common\\Game";
                scan.games.push_back(copy);
            }
            app.updateSteamInstallations(scan); app.followSteamInstall();
        };
        const auto shot = [&](const wchar_t* name) { for (int i = 0; i < 12; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); } return app.renderer_.captureForTest(captures / name, [&] { app.paint(); }); };
        app.steam_installer_ = [](const Game&, const std::filesystem::path& library, uint64_t) { installs.push_back(library.wstring()); return true; };
        const auto absent = prepare(0, false);
        app.launch();
        if (!app.gogInstallOpen() || !app.gog_install_ui_.steam || app.gog_install_ui_.library != 1 || app.gog_install_ui_.row != 3 ||
            app.pending_launch_ || !dispatched.empty()) return 5118;
        app.notifications_.clear();
        // Pictures for people: a game with its real cover (LAUNCHME_UI_ART_LIBRARY, as in new_views_ui_cases.hpp).
        if (wchar_t art[4096]{}; GetEnvironmentVariableW(L"LAUNCHME_UI_ART_LIBRARY", art, 4096))
            if (std::ifstream input(std::filesystem::path(art) / L"1145360_library_600x900_2x.jpg", std::ios::binary); input) {
                app.gog_install_ui_.game.name = L"Hades";
                app.art_.at(gameKey(app.gog_install_ui_.game)).cover = shareImage(std::vector<uint8_t>{std::istreambuf_iterator<char>(input), {}});
            }
        if (!arrive([&] { return app.gog_install_ui_.steam_disk != 0; }) || !shot(L"steam-install.png")) return 5119;
        app.gog_install_ui_.row = 0; app.gogInstallKey(VK_RIGHT, false);
        if (app.gog_install_ui_.library != 0) return 5120;
        app.gogInstallKey(VK_LEFT, false); app.gogInstallKey(VK_DOWN, false); app.gogInstallKey(VK_DOWN, false); // Library → Steam's window → Install.
        if (app.gog_install_ui_.library != 1 || app.gog_install_ui_.row != 3) return 5121;
        app.gogInstallAccept();
        if (!app.gog_install_ui_.steam_busy) return 5122;
        for (int i = 0; i < 200 && installs.empty(); ++i) Sleep(5);
        if (installs != std::vector<std::wstring>{L"D:\\SteamLibrary"}) return 5123;
        const auto library_before = app.installed_library_;
        std::erase_if(app.installed_library_, [&](const Game& game) { return game.app_id == absent; }); // The fixture library has it installed.
        app.steamInstallFinished(app.steam_install_generation_, true);
        // The card stays and follows Steam's own work, step by step, to Graj.
        {
            constexpr uint64_t gb = 1024ull * 1024 * 1024;
            const auto& ui = app.gog_install_ui_;
            const auto card = [&] { return install_card::of(app.gog_install_ui_); };
            if (!app.gogInstallOpen() || !ui.steam_sent || card().stage != recomps_ui::Stage::running || card().steps.size() != 4 || card().steps[0].state != 1) return 5130;
            manifest(absent, Installation{InstallPhase::downloading, 17 * gb, 38 * gb}, false);
            if (card().steps[1].state != 1 || std::abs(card().progress - 17.0f / 38) > 0.001f || card().facts.empty() || !shot(L"steam-install-running.png")) return 5131;
            app.desktop_mode_ = true;
            const bool desktop = shot(L"steam-install-running-desktop.png");
            app.desktop_mode_ = false;
            if (!desktop || !app.gogInstallOpen()) return 5132;
            // Hidden, then opened again from the game: the same card. Paused in Steam says so.
            app.gogInstallKey(VK_RETURN, false);
            if (app.gogInstallOpen()) return 5133;
            Game going = ui.game; going.installation = {InstallPhase::paused, 17 * gb, 38 * gb};
            manifest(absent, going.installation, false);
            if (!app.steamInstallDialogWanted(going) || !app.openSteamInstall(going) || card().status.find(tr(L"Wstrzymano w Steamie")) != 0) return 5134;
            // Pokaż w Steamie: its own downloads.
            dispatched.clear();
            app.gog_install_ui_.row = install_card::action; app.gogInstallAccept();
            if (app.gogInstallOpen() || dispatched.empty() || dispatched.back() != L"steam://nav/downloads") return 5135;
            // Cancelled in Steam: the choice is back.
            if (!app.openSteamInstall(going)) return 5136;
            manifest(absent, {}, false);
            if (!app.gogInstallOpen() || ui.steam_sent || card().stage != recomps_ui::Stage::files) return 5137;
            going.installation = {InstallPhase::staging, 50 * gb, 61 * gb};
            manifest(absent, going.installation, false);
            if (!app.openSteamInstall(going)) return 5138;
            if (card().steps.size() != 4 || card().steps[3].state != 1) return 5139;
            manifest(absent, {}, true);
            if (!ui.steam_done || card().stage != recomps_ui::Stage::done || !shot(L"steam-install-done.png") || card().buttons.empty() || card().buttons[0].index != install_card::play) return 5140;
            app.gogInstallKey(VK_ESCAPE, false);
            LibraryMessage scan; scan.installation_update = true; scan.account = app.account_; scan.excluded = app.excluded_ids_; scan.games = library_before;
            app.updateSteamInstallations(scan);
            app.showCategory(0); app.openLibrary();
            const auto again = std::find_if(app.cards_.begin(), app.cards_.end(), [&](const GameCard& item) { return item.game.app_id == absent; });
            if (again == app.cards_.end()) return 5141;
            app.focusCard(static_cast<size_t>(again - app.cards_.begin())); app.notifications_.clear();
        }
        if (app.gogInstallOpen()) return 5124;
        // "Okno instalacji Steam": Steam's own install window, as with the switch off.
        prepare(0, false);
        app.launch();
        app.gog_install_ui_.row = 1; app.gogInstallAccept();
        if (app.gogInstallOpen() || dispatched.empty() || dispatched.back() != L"steam://install/" + std::to_wstring(absent)) return 5125;
        app.settings_.steam_install_dialog = false; dispatched.clear();
        prepare(0, false);
        app.launch(); app.finishLaunch();
        if (app.gogInstallOpen() || dispatched.empty() || dispatched.back() != L"steam://install/" + std::to_wstring(absent)) return 5126;
        app.settings_.steam_install_dialog = true;
    }

    // Interfejs / Emulacja → Intro startowe emulacji (src/app/emulation_intro.cpp): plays console boot
    // video topmost instead of Launchme's launch animation, skips via Esc/Enter/Space or pad A/B/X/Y
    // even when the emulator grabbed Windows foreground behind it, and falls back when toggled off.
    {
        const auto intro_dir = userConfigDirectory() / L"test-emulation-intros";
        std::filesystem::create_directories(intro_dir);
        const auto ps2_intro = intro_dir / L"ps2.mp4";
        { std::ofstream out(ps2_intro, std::ios::binary); out << "stub"; }

        std::vector<std::filesystem::path> opened_intros;
        std::vector<bool> topmost_events;
        app.emulation_intro_roots_ = [intro_dir] { return std::vector<std::filesystem::path>{intro_dir}; };
        app.emulation_intro_open_ = [&](const std::filesystem::path& file) { opened_intros.push_back(file); return true; };
        app.emulation_intro_topmost_hook_ = [&](bool on) { topmost_events.push_back(on); };

        // The switch is in the studio and in Emulacja; both flip AppSettings::emulation_launch_intro.
        app.openSettings();
        if (studioOption(app, settings_ui::Id::emulation_launch_intro) < 0) return 5130;
        app.themeStudio(false);
        app.settings_state_.selectCategory(static_cast<int>(settings_ui::Category::emulation));
        app.buildSettingsRows();
        const auto emu_row = std::find_if(app.settings_rows_.begin(), app.settings_rows_.end(),
            [](const auto& r) { return r.id == settings_ui::Id::emulation_launch_intro; });
        if (emu_row == app.settings_rows_.end()) return 5131;

        // Launch an emulated PS2 game with the setting enabled: topmost intro starts instead of launch_animation.
        Game ps2;
        ps2.kind = GameKind::nonsteam;
        ps2.source = GameSource::custom;
        ps2.source_id = "okami-ps2";
        ps2.name = L"Okami";
        ps2.platform = L"PS2";
        ps2.installed = true;
        ps2.play_action = {L"pcsx2.exe", L"okami.iso", {}, ActionKind::play};
        app.settings_.launch_animation = true;
        app.settings_.emulation_launch_intro = true;
        app.game_sessions_.clear(); app.cancelGameFocus(); dispatched.clear();
        app.overlay_backend_.foreground = [window] { return window; };
        app.execute_ = fakeExecute;

        app.launchGame(ps2);
        if (!app.emulationIntroActive() || !app.emulation_intro_lead_in_ || app.launchAnimationActive() ||
            !app.emulation_intro_topmost_ || !opened_intros.empty() ||
            topmost_events != std::vector<bool>{true}) return 5132;
        app.tick(); // Immediately dispatches emulator in background while 2 s lead-in fade runs.
        if (app.pending_launch_ || dispatched.size() != 1 || !app.emulationIntroActive()) return 5133;

        // Mid lead-in (1.0 s): curtain partially opaque, video not opened yet; at 2.0 s video opens.
        const HWND emu_hwnd = reinterpret_cast<HWND>(static_cast<UINT_PTR>(0x9999));
        app.overlay_backend_.foreground = [emu_hwnd] { return emu_hwnd; };
        app.tickEmulationIntro(app.emulation_intro_started_ + std::chrono::milliseconds(1000), 0.016f, app.paint_deferred_);
        if (!app.emulation_intro_lead_in_ || app.emulation_intro_alpha_ <= 0.3f || app.emulation_intro_alpha_ >= 0.7f ||
            !opened_intros.empty() || !app.emulation_intro_emulator_ready_) return 5134;
        app.tickEmulationIntro(app.emulation_intro_started_ + std::chrono::milliseconds(2050), 0.016f, app.paint_deferred_);
        if (app.emulation_intro_lead_in_ || app.emulation_intro_alpha_ < 0.99f ||
            opened_intros != std::vector<std::filesystem::path>{ps2_intro}) return 5143;

        // Too-early dismiss (<300ms) is ignored; pad A/X/Y/B after 300ms skips even when emulator has Windows foreground.
        if (app.dismissEmulationIntro(app.emulation_intro_started_ + std::chrono::milliseconds(100)) || !app.emulationIntroActive()) return 5135;
        app.emulation_intro_started_ = std::chrono::steady_clock::now() - std::chrono::seconds(4);
        PadReading skip_pad{}; skip_pad.connected = true;
        app.controller(skip_pad);
        skip_pad.buttons = XINPUT_GAMEPAD_A;
        app.controller(skip_pad);
        if (app.emulationIntroActive() || app.emulation_intro_topmost_ ||
            topmost_events != std::vector<bool>{true, false}) return 5136;

        // Natural video end holds while emulator hasn't opened yet, then closes once emulator appears and focuses it.
        app.game_sessions_.clear(); app.cancelGameFocus(); dispatched.clear();
        opened_intros.clear(); topmost_events.clear();
        HWND focused_target = nullptr;
        const auto prev_focus = app.overlay_backend_.focus;
        app.overlay_backend_.focus = [&](HWND h) { focused_target = h; };
        app.overlay_backend_.foreground = [window] { return window; };
        app.launchGame(ps2);
        app.tick();
        if (!app.emulationIntroActive()) return 5137;
        const auto t0 = app.emulation_intro_started_;
        app.tickEmulationIntro(t0 + std::chrono::milliseconds(3050), 0.016f, app.paint_deferred_); // Finishes lead-in -> opens video.
        app.emulation_intro_video_ended_ = true;
        app.emulation_intro_video_ended_at_ = t0 + std::chrono::seconds(5);
        app.tickEmulationIntro(t0 + std::chrono::seconds(6), 0.016f, app.paint_deferred_);
        if (!app.emulationIntroActive() || !app.emulation_intro_topmost_) return 5138; // Waiting for emulator.
        app.overlay_backend_.foreground = [emu_hwnd] { return emu_hwnd; };
        app.tickEmulationIntro(t0 + std::chrono::seconds(7), 0.016f, app.paint_deferred_);
        if (app.emulationIntroActive() || app.emulation_intro_topmost_ || focused_target != emu_hwnd) return 5139; // Emulator ready -> revealed and focused!
        app.overlay_backend_.focus = prev_focus;

        // Failed launch stops intro and drops topmost immediately.
        app.game_sessions_.clear(); app.cancelGameFocus(); dispatched.clear();
        app.overlay_backend_.foreground = [window] { return window; };
        app.execute_ = [](HWND, const GameAction&) -> INT_PTR { return 31; };
        app.launchGame(ps2);
        if (!app.emulationIntroActive() || !app.emulation_intro_topmost_) return 5140;
        app.finishLaunch();
        if (app.emulationIntroActive() || app.emulation_intro_topmost_) return 5141;

        // Setting turned OFF: falls back to Launchme's regular launch animation.
        app.execute_ = fakeExecute;
        app.game_sessions_.clear(); app.cancelGameFocus(); dispatched.clear();
        app.settings_.emulation_launch_intro = false;
        app.launchGame(ps2);
        if (app.emulationIntroActive() || !app.launchAnimationActive()) return 5142;
        app.stopLaunchAnimation();
        app.pending_launch_ = false;
        app.emulation_intro_roots_ = {};
        app.emulation_intro_open_ = {};
        app.emulation_intro_topmost_hook_ = {};
    }
    return 0;
}
