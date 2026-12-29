// The RomM server: joined in Ustawienia → Emulacja by its address and a code, its games in the Stores' tab, one
// brought into the ROM folder and found in the library, in Tryb TV and in the desktop window. The server is
// made up and answers in the process; the ROM folder is a fixture.
int LauncherUiTest::rommTab(HWND window) {
    using namespace settings_ui;
    namespace fs = std::filesystem;
    const auto root = userConfigDirectory() / L"romm-fixture";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root / "roms" / "gba"); fs::create_directories(root / "roms" / "snes");
    std::ofstream(root / "roms" / "snes" / "Zamek (Japan).sfc", std::ios::binary) << "rom";
    struct Title { int id; int platform; const char* file; const char* name; int mb; };
    static constexpr Title titles[]{{1, 1, "Kometa (Europe).gba", "Kometa", 8}, {2, 1, "Szlak (Europe).gba", "Szlak Lodowca", 16}, {3, 1, "Kuryer.gba", "Gwiezdny Kurier", 4},
        {4, 2, "Zamek (Japan).sfc", "Zamek nad Chmurami", 3}, {5, 2, "Ogrod.sfc", "Ogród Zegarów", 2}, {6, 3, "Rejs (Europe)", "Rejs na Północ", 650}, {7, 3, "Mgla (Europe).chd", "Kroniki Mgły", 480}};
    const auto step = std::make_shared<std::atomic_int>(0); // The transfer waits here for the screen to be looked at.
    romm::Services services;
    services.call = [](const std::wstring& url, const std::wstring&, const std::string* body, size_t) {
        HttpResponse reply; reply.status = 200;
        std::string text;
        const auto path = url.substr(url.find(L"/", 8));
        if (path == L"/api/heartbeat") text = R"({"SYSTEM":{"VERSION":"5.5.2"}})";
        else if (path == L"/api/client-tokens/exchange") { if (body && body->find("JS7ZAWZW") != body->npos) text = R"({"raw_token":"rmm_test"})"; else reply.status = 404; }
        else if (path == L"/api/platforms") text = R"([{"id":1,"slug":"gba","fs_slug":"gba","name":"Game Boy Advance"},{"id":2,"slug":"snes","fs_slug":"snes","name":"Super Nintendo"},{"id":3,"slug":"psx","fs_slug":"ps","name":"PlayStation"}])";
        else if (path.starts_with(L"/api/roms?")) {
            text = R"({"items":[)";
            for (const auto& one : titles) text += std::string(one.id == 1 ? "" : ",") + "{\"id\":" + std::to_string(one.id) + ",\"platform_id\":" + std::to_string(one.platform) + ",\"fs_name\":\"" + one.file + "\",\"name\":\"" + one.name +
                "\",\"fs_size_bytes\":" + std::to_string(one.mb * 1024 * 1024) + ",\"path_cover_large\":\"/assets/" + std::to_string(one.id) + ".png\"}";
            text += "]}";
        } else if (path == L"/api/roms/1") text = R"({"files":[{"file_name":"Kometa (Europe).gba","file_size_bytes":8388608}]})";
        else reply.status = 404;
        reply.body.assign(text.begin(), text.end());
        return reply;
    };
    services.download = [step](const std::wstring&, const std::wstring&, const fs::path& file, uint64_t, const std::function<bool(uint64_t)>& arrived) {
        HttpResponse reply;
        while (step->load() < 1) { if (!arrived(3 * 1024 * 1024)) return reply; Sleep(150); }
        std::ofstream(file, std::ios::binary) << std::string(8388608, 'x');
        reply.status = 200;
        return reply;
    };
    emulation_scan::Environment environment;
    environment.registry = false; environment.home = root; environment.app_data = root / "AppData";

    Launcher app;
    app.hwnd_ = window; app.execute_ = fakeExecute; app.boundary_feedback_ = [] {};
    app.settings_.launch_animation = false; app.settings_.tour_done = true; app.settings_.glance = app.settings_.companion = false;
    app.settings_.emulation_roms = root / "roms"; app.settings_.emulation_source = AppSettings::EmulationSource::roms;
    app.emulation_environment_ = [environment] { return environment; };
    app.romm_services_ = [services] { return services; };
    app.store_hub_image_ = [](const std::string& image) { return jpegFixture(200, 300, static_cast<uint32_t>(std::hash<std::string>{}(image))); };
    if (!app.renderer_.initialize(window)) return 13200;
    const auto pumpFor = [&](const std::function<bool()>& done) {
        const auto end = GetTickCount64() + 10000;
        do {
            MSG message{};
            while (PeekMessageW(&message, window, remote_message, remote_message, PM_REMOVE)) app.onRemote(std::unique_ptr<RemoteMessage>(reinterpret_cast<RemoteMessage*>(message.lParam)));
            if (done()) return true;
            Sleep(5);
        } while (GetTickCount64() < end);
        return false;
    };
    const auto capture = [&](const wchar_t* name) {
        wchar_t folder[4096]{};
        app.settings_motion_.valid = false;
        if (!GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096)) { app.paint(); return true; }
        for (int i = 0; i < 20; ++i) { app.paint(); Sleep(20); }
        return app.renderer_.captureForTest(fs::path(folder) / name, [&] { app.paint(); });
    };
    const auto select = [&](Id id) {
        const auto row = std::find_if(app.settings_rows_.begin(), app.settings_rows_.end(), [&](const Row& one) { return one.id == id; });
        if (row == app.settings_rows_.end()) return false;
        app.settings_state_.selected[app.settings_state_.category] = static_cast<int>(row - app.settings_rows_.begin());
        app.settings_state_.options = true; app.settings_state_.editing = false; app.ensureSettingVisible();
        return true;
    };
    const auto type = [&](Id id, const wchar_t* text) {
        if (!select(id)) return false;
        app.settingsActivate();
        if (!app.settings_state_.editing) return false;
        app.settings_secret_input_ = text;
        app.settingsActivate();
        return !app.settings_state_.editing;
    };
    auto& r = app.romm_;
    const auto tile = [&](const char* id) -> const plugin_ui::Row* {
        const auto row = std::find_if(app.plugin_page_.rows.begin(), app.plugin_page_.rows.end(), [&](const auto& one) { return one.tile && one.id == id; });
        return row == app.plugin_page_.rows.end() ? nullptr : &*row;
    };
    const auto accept = [&](const char* id) {
        const auto* row = tile(id);
        if (!row) return false;
        app.plugin_page_.focus = static_cast<int>(row - app.plugin_page_.rows.data());
        app.storeHubAccept();
        return true;
    };
    const auto pictures = [&] { return app.recomps_.picture_pending.empty() && !app.recomps_.pictures.empty(); };

    // Without a server there is no tab.
    app.rommDisconnect();
    app.startRomScan();
    if (!pumpFor([&] { return app.emulation_setup_ && !app.rom_scanning_; })) return 13201;
    if (app.storeHubTabs() != store_hub::tab_count || app.storeTabOf(store_hub::romm_id) != -1) return 13202;

    app.openSettings();
    app.openSettingsPage(Page::emulation); // Its category builds the page.
    app.openSettingsPage(Page::romm, {});
    if (!select(Id::romm_code) || !app.settings_rows_[app.settings_state_.row()].locked) return 13203; // The address first.
    if (type(Id::romm_address, L"not an address") || !type(Id::romm_address, L"nas:8080/") || r.address != L"http://nas:8080" || !capture(L"romm-settings.png")) return 13204;
    if (!type(Id::romm_code, L"wrong123") || !pumpFor([&] { return !r.connecting; }) || r.server.connected() || r.status.empty()) return 13205;
    if (!type(Id::romm_code, L"js7z awzw") || !pumpFor([&] { return r.library && !r.loading && !r.looking; }) || r.library->roms.size() != 7) return 13206;
    app.notifications_.clear();
    if (!select(Id::romm_logout) || !capture(L"romm-settings-connected.png")) return 13207;
    {   // The connection comes back with the next start.
        r.read = false; r.server = {};
        app.rommRead();
        if (r.server.address != L"http://nas:8080" || r.server.token != "rmm_test") return 13208;
    }

    app.store_tab_ = store_hub::launchers_tab; // Promocje would ask the shops.
    app.openStores();
    if (app.storeHubTabs() != store_hub::tab_count + 1) return 13209;
    app.openStoreTab(store_hub::tab_count);
    if (app.plugin_page_.plugin != store_hub::romm_id || !pumpFor(pictures)) return 13210;
    if (!tile("1") || !tile("1")->badge.empty() || !tile("4") || !tile("4")->badge_strong || !capture(L"romm-tab.png")) return 13211; // The castle is in the ROM folder already.
    app.rommCommand("console-3", nullptr);
    if (tile("1") || !tile("6") || !tile("7") || app.plugin_page_.filter_count != 1) return 13212;
    app.rommCommand("console-0", nullptr);
    const std::wstring typed = L"gwiezd kur";
    app.rommCommand("search", &typed);
    if (!tile("3") || tile("1")) return 13213;
    const std::wstring none;
    app.rommCommand("search", &none);

    // One is brought here: the tile and Pobierania follow it, a second one waits and leaves the queue.
    if (!accept("1") || !r.job || !pumpFor([&] { return r.job && r.job->progress.done; }) || !accept("7") || r.queue.size() != 1) return 13214;
    app.notifications_.clear();
    for (int i = 0; i < 60; ++i) { app.paint(); Sleep(16); } // The page slides to the second one.
    if (!tile("1")->busy || tile("7")->badge.empty() || !capture(L"romm-downloading.png")) return 13215;
    app.openDownloads();
    if (app.downloads_state_.rows.size() != 2 || app.downloads_state_.rows[0].store != L"RomM" || !app.downloads_state_.rows[0].moving || !capture(L"romm-downloads.png")) return 13216;
    app.rommCancel(7);
    if (!r.queue.empty()) return 13217;
    step->store(1);
    if (!pumpFor([&] { return !r.job && !app.rom_scanning_ && app.rom_library_.size() == 2; }) || !fs::exists(root / "roms" / "gba" / "Kometa (Europe).gba")) return 13218;
    const auto* rom = r.library->rom(1);
    if (!rom || !app.rommLocal(*rom) || app.rommLocal(*rom)->platform != L"Game Boy Advance") return 13219;

    // The desktop window's Stores.
    app.desktop_mode_ = true; app.buildDesktopSidebar();
    app.openStores(); app.openStoreTab(store_hub::tab_count);
    app.notifications_.clear();
    if (!pumpFor(pictures) || !tile("1") || !tile("1")->badge_strong || !capture(L"romm-tab-desktop.png")) return 13220;
    app.desktop_mode_ = false;

    // The server away: the kept list stays, with the reason; signed out, the tab goes and the games stay.
    auto away = services;
    away.call = [](const std::wstring&, const std::wstring&, const std::string*, size_t) { return HttpResponse{}; };
    app.romm_services_ = [away] { return away; };
    r.library.reset();
    app.openStores(); app.openStoreTab(store_hub::tab_count);
    app.rommLoad(true);
    if (!pumpFor([&] { return !r.loading; }) || !r.failed || !r.library || r.library->roms.size() != 7 || app.plugin_page_.status.empty()) return 13221;
    app.rommDisconnect();
    if (app.storeHubTabs() != store_hub::tab_count || !fs::exists(root / "roms" / "gba" / "Kometa (Europe).gba")) return 13222;
    fs::remove_all(root, ec);
    return 0;
}
