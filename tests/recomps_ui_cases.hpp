// The Stores' "Recompy" tab: a fixture catalogue with covers, a port's page, the installer's cards (the player's
// disc, the download, the setup, the end) and the page of an installed game, in Tryb TV and in the desktop
// window. Nothing is run and no network is used.
int LauncherUiTest::recompsTab(HWND window) {
    using namespace recomps_ui;
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / ("launchme-recomps-" + std::to_string(GetCurrentProcessId()));
    std::error_code ec;
    fs::remove_all(root, ec);
    const auto put = [](const fs::path& file, std::string_view bytes) {
        std::error_code failed; fs::create_directories(file.parent_path(), failed);
        std::ofstream(file, std::ios::binary | std::ios::trunc).write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    };
    struct Title { const char* id; const char* name; const char* game; const char* origin; const char* genre; int downloads; };
    static constexpr Title titles[]{
        {"kite", "KiteRecomp", "Latawce nad Zatoką", "n64", "adventure", 90000}, {"mist", "Mist: Unleashed", "Kroniki Mgły", "x360", "rpg", 70000},
        {"glacier", "GlacierPort", "Szlak Lodowca", "n64", "racing", 50000}, {"clocks", "OpenClocks", "Ogród Zegarów", "ps2", "puzzle", 30000},
        {"courier", "Star Courier PC", "Gwiezdny Kurier", "gc", "shooter", 20000}, {"bones", "BoneTown", "Miasto Kości", "x360", "action", 10000}};
    std::string list = R"J({"catalogVersion":1,"updated":"2026-12-20","origins":[{"id":"n64","name":"Nintendo 64"},{"id":"x360","name":"Xbox 360"},{"id":"ps2","name":"PlayStation 2"},{"id":"gc","name":"GameCube"}],"banner":["mist","kite"],"apps":[)J";
    for (const auto& title : titles) {
        const std::string id = title.id;
        std::string files, assets;
        for (const auto* system : {"windows", "linux", "macos"}) {
            files += std::string(files.empty() ? "" : ",") + "\"" + system + R"J(":{"name":")J" + id + R"J(.7z","scan":"green"})J";
            assets += std::string(assets.empty() ? "" : ",") + "\"" + system + R"J(":")J" + id + R"J(*.7z")J";
        }
        list += std::string(list.ends_with('[') ? "" : ",") + R"J({"id":")J" + id + R"J(","name":")J" + title.name + R"J(","game":")J" + title.game + R"J(","origin":")J" + title.origin + R"J(","genre":")J" + title.genre +
                R"J(","repo":"studio/)J" + id + R"J(","tag":"v1.2","version":"1.2","downloads":)J" + std::to_string(title.downloads) + R"J(,"stars":1200,"cover":"https://recompstore.com/media/)J" + id + R"J(-cover.jpg","hero":"https://recompstore.com/media/)J" + id +
                R"J(-hero.jpg","size":"240 MB","added":"2026-11-01","description":"Port na PC z szerokim ekranem i 60 klatkami.","assets":{)J" + assets + R"J(},"files":{)J" + files +
                R"J(},"launcher":{"format":1,"inputs":[{"id":"game","label":"Twój kartridż (.z64)","formats":[{"type":"file","extensions":["z64"]}]},{"id":"dlc","role":"dlc","optional":true,"label":"Dodatek","formats":[{"type":"file","extensions":["bin"]}]}],"prepare":{"program":["tool.exe","tool.sh"],"args":["{input:game}"],"options":[{"id":"hd","label":"Tekstury HD","args":["--hd"],"default":true}]},"start":{"program":["game.exe","game.sh"]}}})J";
    }
    list += "]}";
    put(root / "gry" / "Latawce.z64", std::string(4096, 'x'));
    const auto step = std::make_shared<std::atomic_int>(0); // How far the fake installation may go.

    Launcher app;
    app.hwnd_ = window; app.execute_ = fakeExecute;
    app.browse_ = [](const std::wstring& url) { dispatched.push_back(url); };
    app.settings_.launch_animation = false; app.settings_.glance = app.settings_.companion = false;
    app.store_hub_image_ = [](const std::string& image) { const bool cover = image.ends_with("-cover.jpg"); return jpegFixture(cover ? 200 : 640, cover ? 300 : 360, static_cast<uint32_t>(std::hash<std::string>{}(image))); };
    app.recomp_download_ = [list, put](const std::wstring&, const fs::path& file) { put(file, list); return true; };
    app.recomp_services_ = [put, step](std::function<bool()> cancelled, std::function<void(const recomp::Progress&)> progress) {
        recomp::Services services;
        services.cancelled = cancelled; services.progress = progress; services.now = [] { return int64_t{1}; };
        const auto wait = [step, cancelled](int until) { while (step->load() < until && !cancelled()) Sleep(5); };
        services.download = [put, wait](const std::wstring&, const fs::path& file, const std::function<void(uint64_t)>& done) { put(file, "x"); Sleep(200); done(100ull * 1024 * 1024); wait(1); return true; }; // The screen takes a few updates a second.
        services.unpack = [put](const fs::path&, const fs::path& folder) { for (const auto* name : {"game.exe", "game.sh", "tool.exe", "tool.sh"}) put(folder / name, "#!/bin/sh\n"); return true; };
        services.run = [wait](const fs::path&, const fs::path&, const std::vector<std::wstring>&, const helper_process::Environment&, const std::function<void(std::string_view)>& line) {
            Sleep(200);
            line("progress 0.6 Tekstury");
            wait(2);
            helper_process::Result result; result.started = result.ok = true;
            return result;
        };
        return services;
    };
    if (!app.renderer_.initialize(window)) return 13100;
    const auto pumpFor = [&](const std::function<bool()>& done) {
        for (int i = 0; i < 1000; ++i) {
            MSG message{};
            while (PeekMessageW(&message, window, remote_message, remote_message, PM_REMOVE)) app.onRemote(std::unique_ptr<RemoteMessage>(reinterpret_cast<RemoteMessage*>(message.lParam)));
            if (done()) return true;
            Sleep(5);
        }
        return false;
    };
    const auto capture = [&](const wchar_t* name) {
        wchar_t folder[4096]{};
        if (!GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096)) { app.paint(); return true; }
        for (int i = 0; i < 20; ++i) { app.paint(); Sleep(20); }
        return app.renderer_.captureForTest(fs::path(folder) / name, [&] { app.paint(); });
    };
    auto& r = app.recomps_;
    const auto pictures = [&] { return r.picture_pending.empty() && std::all_of(app.plugin_page_.rows.begin(), app.plugin_page_.rows.end(), [&](const auto& row) { return !row.tile || row.image.empty() || row.top > app.plugin_page_.scroll + 400 || r.pictures.contains(row.image); }); };
    const auto button = [&](Act act) { return std::any_of(r.ui.buttons.begin(), r.ui.buttons.end(), [&](const auto& one) { return one.act == act && one.enabled; }); };
    const auto tab = [&] { app.openStoreTab(store_hub::recomps_tab); return app.plugin_page_.plugin == store_hub::recomps_id; };

    app.recompState().games.clear(); app.recompState().root = root / "installed";
    app.store_tab_ = store_hub::launchers_tab; // Promocje would ask the shops.
    app.openStores();
    if (!tab()) return 13101;
    if (!pumpFor([&] { return r.catalog && !r.loading && pictures(); })) return 13102;
    if (r.catalog->apps.size() != std::size(titles) || !capture(L"recomps-tab.png")) return 13103;

    // A port's page, then the installer: it waits for the player's own copy.
    app.openRecomp("kite");
    if (!app.recompOpen() || r.ui.stage != Stage::game || !button(Act::install) || button(Act::play)) return 13104;
    if (!pumpFor([&] { return r.picture_pending.empty(); }) || !capture(L"recomps-game.png")) return 13105;
    app.recompAct(Act::install, 0);
    if (r.ui.stage != Stage::files || button(Act::start) || !capture(L"recomps-files.png")) return 13106;
    app.recompGive({{"game", root / "gry" / "Latawce.z64"}});
    if (!pumpFor([&] { return r.checking.empty(); }) || !button(Act::start) || !capture(L"recomps-files-ready.png")) return 13107;
    {   // It leans to the mouse, and lies flat again when the mouse goes away.
        const auto [x, y] = app.renderer_.medalForTest();
        const float scale = app.renderer_.viewport().scale;
        const float away = app.renderer_.medalRadiusForTest() * 0.6f;
        app.mouseMove((x + away * 0.8f) * scale, (y - away * 0.6f) * scale);
        app.paint();
        if (app.renderer_.medalLeanForTest() < 0.5f || !capture(L"recomps-files-leaning.png")) return 13120;
        app.mouseMove(4, 4);
        app.paint();
        if (app.renderer_.medalLeanForTest() > 0.02f) return 13121;
    }

    // The download, hidden meanwhile and shown in Pobieranie i instalacja, the setup and the end.
    app.recompAct(Act::start, 0);
    if (r.ui.stage != Stage::running || !pumpFor([&] { return r.job && r.job->progress.phase == recomp::Phase::download && r.job->progress.done; })) return 13108;
    Sleep(300); pumpFor([] { return true; });
    if (!capture(L"recomps-downloading.png")) return 13109;
    const auto desktopCapture = [&](const wchar_t* name) { // The same moment in the desktop window.
        app.desktop_mode_ = true; app.buildDesktopSidebar();
        const bool saved = capture(name);
        app.desktop_mode_ = false;
        return saved;
    };
    if (!desktopCapture(L"recomps-downloading-desktop.png")) return 13125;
    app.closeRecomp(); app.back();
    app.openDownloads();
    if (!app.downloadsOpen() || !pumpFor([&] { return app.renderer_.hasCover(0); }) || !capture(L"recomps-in-downloads.png")) return 13110; // The port's own cover on the disc.
    if (!desktopCapture(L"recomps-in-downloads-desktop.png")) return 13126;
    app.back();
    app.openStores();
    if (!tab()) return 13111;
    app.openRecomp("kite");
    if (r.ui.stage != Stage::running) return 13112; // Back where the installation is.
    step->store(1);
    if (!pumpFor([&] { return r.job && r.job->progress.phase == recomp::Phase::prepare; }) || !capture(L"recomps-preparing.png")) return 13113;
    step->store(2);
    if (!pumpFor([&] { return !r.job && r.ui.stage == Stage::done; }) || r.ui.failed || !button(Act::play) || !capture(L"recomps-done.png")) return 13114;
    app.closeRecomp(); app.openRecomp("kite");
    if (!button(Act::play) || !button(Act::uninstall) || !capture(L"recomps-installed.png")) return 13115;
    app.closeRecomp(); app.back();

    // The same in the desktop window.
    app.desktop_mode_ = true; app.buildDesktopSidebar();
    app.openStores();
    if (!tab() || !pumpFor([&] { return !r.loading && pictures(); }) || !capture(L"recomps-tab-desktop.png")) return 13116;
    app.openRecomp("mist");
    if (!pumpFor([&] { return r.picture_pending.empty(); }) || !capture(L"recomps-game-desktop.png")) return 13117;
    {   // The pointer finds each button where it is drawn: over a desktop page the dialogs have a smaller canvas (0.86 of the window's).
        const auto desk = app.renderer_.desktopViewport();
        const float compact = 0.86f, scale = desk.scale * compact;
        const recomps_ui::Layout drawn{desk.width / compact, desk.height / compact, 0.40f, r.ui.wide};
        if (r.ui.buttons.size() < 2) return 13127;
        for (int i = 0; i < static_cast<int>(r.ui.buttons.size()); ++i) {
            const auto place = drawn.button(r.ui, i);
            const float x = (place.left + place.right) * 0.5f * scale, y = (place.top + 6) * scale;
            app.mouseMove(x, y);
            if (r.ui.hover != i || !app.hoverButton(x, y)) return 13128;
        }
        if (!capture(L"recomps-hover-desktop.png")) return 13129;
        const auto back = drawn.back(r.ui);
        app.click((back.left + back.right) * 0.5f * scale, (back.top + back.bottom) * 0.5f * scale, false);
        if (app.recompOpen()) return 13130;
        app.openRecomp("mist");
    }
    app.recompAct(Act::install, 0);
    if (r.ui.stage != Stage::files || !capture(L"recomps-files-desktop.png")) return 13118;
    app.closeRecomp(); app.back(); app.desktop_mode_ = false;
    fs::remove_all(root, ec);
    return 0;
}
