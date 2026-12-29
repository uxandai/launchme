// "live-stores": the Stores' tabs with the real catalogues, prices and covers, in Tryb TV and in the desktop
// window. It needs the network, so it runs only when named. Installing is played out: nothing is fetched to
// the disk but the lists and the pictures, and nothing is run.
int LauncherUiTest::liveStores(HWND window) {
    using namespace recomps_ui;
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / ("launchme-live-" + std::to_string(GetCurrentProcessId()));
    std::error_code ec;
    fs::create_directories(root, ec);
    const auto step = std::make_shared<std::atomic_int>(0);

    Launcher app;
    app.hwnd_ = window; app.execute_ = fakeExecute;
    app.browse_ = [](const std::wstring& url) { dispatched.push_back(url); };
    app.settings_.launch_animation = false; app.settings_.glance = app.settings_.companion = false;
    app.recomp_services_ = [step](std::function<bool()> cancelled, std::function<void(const recomp::Progress&)> progress) {
        recomp::Services services;
        services.cancelled = cancelled; services.progress = progress; services.now = [] { return int64_t{1}; };
        services.download = [step, cancelled](const std::wstring&, const fs::path&, const std::function<void(uint64_t)>& done) {
            for (uint64_t at = 1; step->load() == 0 && !cancelled(); ++at) { done(std::min<uint64_t>(at, 24) * 1024 * 1024); Sleep(150); }
            return false;
        };
        services.unpack = [](const fs::path&, const fs::path&) { return false; };
        return services;
    };
    if (!app.renderer_.initialize(window)) return 13300;
    // Painting asks for the pictures on the screen, so it goes on while they come.
    const auto pumpFor = [&](int seconds, const std::function<bool()>& done) {
        for (int i = 0; i < seconds * 20; ++i) {
            MSG message{};
            while (PeekMessageW(&message, window, remote_message, remote_message, PM_REMOVE)) app.onRemote(std::unique_ptr<RemoteMessage>(reinterpret_cast<RemoteMessage*>(message.lParam)));
            if (done()) return true;
            app.paint();
            Sleep(50);
        }
        return false;
    };
    const auto capture = [&](const std::wstring& name) {
        pumpFor(6, [] { return false; });
        wchar_t folder[4096]{};
        return !GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096) || app.renderer_.captureForTest(fs::path(folder) / name, [&] { app.paint(); });
    };
    auto& r = app.recomps_;
    app.recompState().games.clear(); app.recompState().root = root / "installed";
    for (const bool desktop : {false, true}) {
        const std::wstring face = desktop ? L"-desktop.png" : L"-tv.png";
        app.desktop_mode_ = desktop;
        if (desktop) app.buildDesktopSidebar();
        app.openStores();
        app.openStoreTab(store_hub::launchers_tab);
        if (!capture(L"live-launchers" + face)) return 13301;
        app.openStoreTab(store_hub::promos_tab);
        pumpFor(25, [&] { return std::count_if(app.plugin_page_.rows.begin(), app.plugin_page_.rows.end(), [](const auto& row) { return row.tile; }) > 8; });
        if (!capture(L"live-deals" + face)) return 13302;
        app.openStoreTab(store_hub::recomps_tab);
        if (!pumpFor(30, [&] { return r.catalog && !r.loading; }) || r.catalog->apps.size() < 100) return 13303;
        if (!capture(L"live-recomps" + face)) return 13304;
        // The most downloaded port that installs by itself, and one that asks for the player's own disc.
        const auto pick = [&](bool easy) {
            const recomp::App* best = nullptr;
            for (const auto& one : r.catalog->apps)
                if (!one.cover.empty() && !one.hero.empty() && one.engine.empty() && !one.mac.file.empty() && one.mac.easy == easy && !recomp::blocked(one.mac) && (!best || one.downloads > best->downloads)) best = &one;
            return best ? best->id : std::string{};
        };
        if (const auto guided = pick(true); !guided.empty()) {
            app.openRecomp(guided);
            app.recompAct(Act::install, 0);
            if (!capture(L"live-recomp-files" + face)) return 13309;
            app.closeRecomp();
        }
        const auto shown = pick(false);
        app.openRecomp(shown);
        if (!app.recompOpen() || !capture(L"live-recomp-game" + face)) return 13305;
        step->store(0);
        app.recompAct(Act::install, 0);
        if (r.ui.stage == Stage::files) app.recompAct(Act::start, 0);
        if (r.ui.stage == Stage::running && pumpFor(5, [&] { return r.job && r.job->progress.done; })) {
            if (!capture(L"live-recomp-installing" + face)) return 13306;
            app.closeRecomp(); app.back(); app.openDownloads();
            if (!capture(L"live-downloads" + face)) return 13307;
            app.back(); app.openStores();
        } else { std::cout << "live-stores: " << shown << " did not start: stage " << static_cast<int>(r.ui.stage) << std::endl; app.closeRecomp(); }
        step->store(1);
        pumpFor(5, [&] { return !r.job; });
        app.closeRecomp();
#ifdef __APPLE__
        app.openStoreTab(store_hub::switch_tab);
        pumpFor(30, [&] { return std::count_if(app.plugin_page_.rows.begin(), app.plugin_page_.rows.end(), [](const auto& row) { return row.tile; }) > 8; });
        if (!capture(L"live-switch" + face)) return 13308;
#endif
        app.back();
    }
    fs::remove_all(root, ec);
    return 0;
}
