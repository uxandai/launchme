// Included after LauncherUiTest: what is new in 0.9.20 on every system, and macOS's own screens. The glass sweep
// (Kafle → Szklany błysk) over a focused tile, the Apple Silicon mark, the desktop window's Jak zacząć with a line
// under each step, AudioLoader's sound themes from a list made here, the reset at the end of System, and on
// macOS the ways to play Windows games from Steam. Nothing reaches the network. Captures: system-*.png.
int LauncherUiTest::systemScreens(HWND window) {
    using settings_ui::Id;
    using settings_ui::Page;
    Launcher app;
    app.hwnd_ = window; app.execute_ = fakeExecute;
    app.settings_.launch_animation = false; app.settings_.tour_done = true;
    app.settings_.glance = app.settings_.companion = false;
    if (!app.renderer_.initialize(window)) return 16100;
    const auto capture = [&](const wchar_t* name) {
        wchar_t folder[4096]{};
        const auto count = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096);
        if (!count || count >= 4096) { app.paint(); return true; }
        app.notifications_.clear();
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); });
    };
    const auto settle = [&] { for (int i = 0; i < 40; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); } };
    const auto pumpFor = [&](const std::function<bool()>& done) {
        for (int i = 0; i < 1000; ++i) {
            MSG message{};
            while (PeekMessageW(&message, window, remote_message, remote_message, PM_REMOVE))
                app.onRemote(std::unique_ptr<RemoteMessage>(reinterpret_cast<RemoteMessage*>(message.lParam)));
            if (done()) return true;
            Sleep(5);
        }
        return false;
    };
    const auto find = [&](Id id, std::string_view key = {}) {
        for (size_t i = 0; i < app.settings_rows_.size(); ++i)
            if (app.settings_rows_[i].id == id && (key.empty() || app.settings_rows_[i].key == key)) return static_cast<int>(i);
        return -1;
    };
    const auto select = [&](int row) {
        app.settings_state_.selected[static_cast<size_t>(app.settings_state_.category)] = row;
        app.settings_state_.enter(static_cast<int>(app.settings_rows_.size()));
    };
    const auto open = [&](settings_ui::Category category) { app.settings_state_.selectCategory(static_cast<int>(category)); app.buildSettingsRows(); };

    auto library = std::make_unique<LibraryMessage>(); library->account = 1;
    for (uint32_t i = 0; i < 8; ++i) {
        Game game{16100 + i, L"Gra " + std::to_wstring(i + 1)};
        game.installed = true; game.last_played = 100 + i;
        library->games.push_back(std::move(game));
    }
    app.onLibrary(std::move(library)); app.showCategory(0); settle();
    // The launcher reads the builds from the games' files, which these have none of.
    const auto natives = [&] { for (auto& card : app.cards_) if (card.game.app_id % 2) card.game.mac_build = MacBuild::apple_silicon; };

    // ---- The mark and the sweep, in each layout with tiles.
    app.settings_.glass_sweep = true; app.renderer_.setGlassSweep(true);
    for (const auto& [layout, name] : {std::pair{AppSettings::HomeLayout::shelves, L"system-sweep-mist.png"}, std::pair{AppSettings::HomeLayout::flix, L"system-sweep-flix.png"},
                                       std::pair{AppSettings::HomeLayout::metro, L"system-sweep-metro.png"}}) {
        app.settings_.home_layout = layout; app.buildShelves(); app.showCategory(0); settle();
        natives();
        app.paint(); // The tile takes the focus; then the band is half way (the clock runs only in a watched window).
        app.ambient_time_ += layout == AppSettings::HomeLayout::shelves ? 0.72f : 7.0f; // The same game keeps its rhythm.
        if (!capture(name)) return 16101;
    }
    app.settings_.home_layout = AppSettings::HomeLayout::shelves; app.buildShelves(); app.showCategory(0); settle();

    // ---- Jak zacząć: a menu of steps, each with what it does.
    app.settings_.start_done = 0; app.settings_.start_hidden = false;
    app.desktop_mode_ = true; app.buildShelves(); app.showCategory(0); settle();
    natives(); app.desktopOpenStartMenu();
    if (!app.desktop_menu_ || app.desktop_menu_->kind != desktop_ui::Menu::Kind::start || app.desktop_menu_->items.empty() || app.desktop_menu_->items.front().line.empty()) return 16102;
    if (!capture(L"system-first-steps.png")) return 16103;
    app.desktopCloseMenu();
    app.desktop_mode_ = false; app.buildShelves(); app.showCategory(0); settle();

    // ---- AudioLoader's themes: the list, a download that is heard and chosen, and the removal behind a second Enter.
    const auto archive = std::filesystem::temp_directory_path() / ("launchme-theme-" + std::to_string(GetCurrentProcessId()) + ".zip");
    struct Cleanup { std::filesystem::path file; ~Cleanup() { std::error_code ec; std::filesystem::remove(file, ec); } } cleanup{archive};
    {
        zip_archive::Writer writer;
        if (!writer.open(archive) || !writer.add("Kieszonkowy/pack.json", R"({"name":"Kieszonkowy","author":"Autor"})") ||
            !writer.add("Kieszonkowy/deck_ui_navigation.wav", "RIFF") || !writer.finish()) return 16104;
    }
    app.sound_themes_get_ = [archive](const std::wstring& url, size_t) {
        HttpResponse reply; reply.status = 200;
        if (url.find(L"/blobs/") != url.npos) {
            std::ifstream input(archive, std::ios::binary);
            reply.body.assign(std::istreambuf_iterator<char>(input), {});
            return reply;
        }
        std::string body = R"({"total":4,"items":[)";
        int n = 0;
        for (const char* name : {"Kieszonkowy", "Konsola do salonu", "Ciche drewno", "Automat 1986"}) {
            const std::string separator = n++ ? "," : "";
            body += separator + R"({"id":"a)" + std::to_string(n) + R"(","displayName":")" + name + R"(","target":"Audio","version":"v1.0","specifiedAuthor":"Autor )" +
                    std::to_string(n) + R"(","download":{"id":"b)" + std::to_string(n) + R"(","downloadCount":)" + std::to_string(130000 / n) + "}}";
        }
        body += "]}";
        reply.body.assign(body.begin(), body.end());
        return reply;
    };
    app.openSettings(); open(settings_ui::Category::audio);
    app.openSettingsPage(Page::sounds);
    if (std::none_of(app.settings_rows_.begin(), app.settings_rows_.end(), [](const auto& row) { return row.title == tr(L"Motywy AudioLoadera"); })) return 16105;
    app.openSettingsPage(Page::sound_themes);
    if (!pumpFor([&] { return app.sound_themes_.list.size() == 4 && find(Id::sound_theme) >= 0; }) || app.sound_themes_.next != 0) return 16106;
    select(find(Id::sound_theme, "a1")); app.settingsActivate();
    if (!pumpFor([&] { return app.sound_themes_.installing.empty(); }) || app.settings_.ui_sound_pack != L"Kieszonkowy" ||
        app.settings_rows_[static_cast<size_t>(find(Id::sound_theme, "a1"))].value != tr(L"W użyciu")) return 16107;
    settle();
    if (!capture(L"system-sound-themes.png")) return 16108;
    if (wchar_t listed[4096]{}; GetEnvironmentVariableW(L"LAUNCHME_UI_SOUND_THEMES", listed, 4096)) { // For pictures: deckthemes.com's own answer, from a file.
        const auto answer = file_io::readText(std::filesystem::path(listed), 4 << 20);
        app.sound_themes_ = {};
        app.sound_themes_get_ = [answer](const std::wstring&, size_t) { HttpResponse reply; reply.status = 200; reply.body.assign(answer.begin(), answer.end()); return reply; };
        app.buildSettingsRows();
        if (!pumpFor([&] { return app.sound_themes_.list.size() > 4; })) return 16112;
        select(1); settle();
        if (!capture(L"system-sound-themes-listed.png")) return 16113;
    }

    // ---- System ends with the walkthrough and its reset.
    open(settings_ui::Category::system);
    app.openSettingsPage(settings_ui::Page::system_help);
    if (find(Id::start_reset) < 0 || find(Id::start_reset) + 1 != static_cast<int>(app.settings_rows_.size())) return 16109;
    select(find(Id::start_reset)); app.settingsMove(-1); app.settingsMove(1); settle(); // The move scrolls to it.
    if (!capture(L"system-reset.png")) return 16110;
    while (app.settingsOpen()) app.back();
    settle();
#ifdef __APPLE__
    app.openAurelia(nullptr, false);
    app.aureliaPage(aurelia_ui::Page::windows); settle();
    if (!capture(L"system-steam-ways.png")) return 16111;
#endif
    return 0;
}
