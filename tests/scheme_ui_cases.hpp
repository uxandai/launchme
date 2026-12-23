// Included after LauncherUiTest: Kolory okna / Kolory trybu TV. The choice reaches the screen at once, each mode
// has its own, and every Tryb TV layout stays readable in the light interface over the brightest and the darkest
// wallpaper.
int LauncherUiTest::lightMode(HWND window) {
    using Scheme = AppSettings::Scheme;
    using Layout = AppSettings::HomeLayout;
    Launcher app; app.hwnd_ = window;
    app.boundary_feedback_ = [] {};
    if (!app.renderer_.initialize(window)) return 9900;
    const bool forced = GetEnvironmentVariableW(L"LAUNCHME_UI_LIGHT", nullptr, 0) != 0; // The whole run is light.
    Microsoft::WRL::ComPtr<IWICImagingFactory> wic;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)))) return 9901;
    wchar_t folder[4096]{};
    const bool keep = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096) != 0;
    const auto root = keep ? std::filesystem::path(folder) : std::filesystem::temp_directory_path();
    // The wallpaper goes in with every paint: without a file of its own the launcher takes it off again.
    std::array<uint32_t, 4> wallpaper{};
    const auto paint = [&] {
        if (wallpaper[0]) app.renderer_.setWallpaperFrame(reinterpret_cast<const uint8_t*>(wallpaper.data()), 2, 2);
        app.paint();
    };
    // The screen as drawn: its average brightness, 0..255, or below 0.
    const auto shot = [&](const std::wstring& name) {
        const auto file = root / (L"light-" + name + L".png");
        app.ambient_time_ += 1.0f;
        if (!app.renderer_.captureForTest(file, paint)) return -1.0;
        std::ifstream input(file, std::ios::binary);
        const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{input}, {});
        input.close();
        const auto image = decodeImage(wic.Get(), bytes, {});
        if (!keep) { std::error_code error; std::filesystem::remove(file, error); }
        if (!image.valid()) return -1.0;
        uint64_t sum = 0;
        for (size_t i = 0; i < image.pixels.size(); i += 4) sum += image.pixels[i] + image.pixels[i + 1] + image.pixels[i + 2];
        return static_cast<double>(sum) / (static_cast<double>(image.pixels.size()) * 0.75);
    };
    auto library = std::make_unique<LibraryMessage>(); library->account = 1;
    const wchar_t* names[] = {L"Alan Wake", L"Celeste", L"Hades", L"Portal 2", L"Disco Elysium", L"Bastion", L"Gris", L"Inside",
                              L"Elden Ring", L"Factorio", L"Tunic", L"Outer Wilds"};
    for (uint32_t i = 0; i < 12; ++i) {
        Game game{9500 + i, names[i]};
        game.installed = i % 4 != 3; game.last_played = 1000 + i;
        library->games.push_back(std::move(game));
    }
    app.onLibrary(std::move(library));
    app.scanning_ = false; app.startup_hold_ = false;
    app.launch_animation_started_.reset();

    // Tryb TV's choice and the window's are two; the one in use answers at once.
    if (!forced) {
        app.settings_.tv_scheme = Scheme::dark; app.settings_.desktop_scheme = Scheme::light;
        app.desktop_mode_ = false; app.applyScheme();
        if (app.renderer_.light()) return 9902;
        const double dark = shot(L"switch-dark");
        app.settings_.tv_scheme = Scheme::light; app.applyScheme();
        if (!app.renderer_.light()) return 9903;
        const double light = shot(L"switch-light");
        if (dark < 0 || light < 0 || dark > 90 || light < 160) return 9904;
        app.settings_.tv_scheme = Scheme::dark; app.desktop_mode_ = true; app.applyScheme();
        if (!app.renderer_.light()) return 9905;
        app.desktop_mode_ = false;
    }
    // The corners: each mode's own too.
    if (!GetEnvironmentVariableW(L"LAUNCHME_UI_SQUARE", nullptr, 0)) {
        app.settings_.tv_square = true; app.applyScheme();
        if (!corners::square || corners::rect({0, 0, 10, 10}, 4, 4).radiusX != 0) return 9906;
        app.desktop_mode_ = true; app.applyScheme();
        if (corners::square || corners::rect({0, 0, 10, 10}, 4, 4).radiusX != 4) return 9907;
        app.desktop_mode_ = false; app.settings_.tv_square = false;
    }
    app.settings_.tv_scheme = Scheme::light; app.applyScheme();

    const std::pair<Layout, const wchar_t*> layouts[] = {
        {Layout::shelves, L"mist"}, {Layout::xmb, L"xmb"}, {Layout::flix, L"flix"}, {Layout::metro, L"metro"},
        {Layout::psfive, L"psfive"}, {Layout::snitch, L"snitch"}, {Layout::glassy, L"glassy"}};
    const std::tuple<const wchar_t*, uint32_t, uint32_t> wallpapers[] = {{L"white", 0xfffcfcfa, 0xffe9eef4}, {L"black", 0xff060608, 0xff14121c}};
    for (const auto& [layout, layout_name] : layouts) {
        for (const auto& [tone, first, second] : wallpapers) {
            app.settings_.home_layout = layout; app.settings_.hide_home_game_background = true;
            app.settingsChanged();
            app.showCategory(0);
            app.snapCardsForTransition();
            app.detail_ = 1; app.screen_transition_ = 1; app.arrived_ = 5;
            wallpaper = {first, second, second, first};
            paint(); paint();
            if (!app.renderer_.wallpaperVisible()) return 9909;
            const double mean = shot(std::wstring(layout_name) + L"-on-" + tone);
            // A light screen over a black wallpaper too: a veil lies between.
            if (mean < 110) { std::cerr << "Too dark: " << mean << '\n'; return 9910 + static_cast<int>(layout); }
            if (layout == Layout::glassy) { // Its red button keeps a white mark.
                app.glassy_top_ = glassy_layout::top_power;
                if (shot(std::wstring(layout_name) + L"-power-on-" + tone) < 110) return 9932;
                app.glassy_top_ = -1;
            }
        }
    }
    // The library, the settings and a dialog over the black one.
    app.settings_.home_layout = Layout::shelves; app.settingsChanged();
    app.openLibrary();
    app.library_controls_.options.view = library_view::View::grid;
    app.snapCardsForTransition(); app.detail_ = 1; app.screen_transition_ = 1; paint(); paint();
    if (shot(L"library-on-black") < 110) return 9930;
    app.library_controls_.options.view = library_view::View::list;
    app.snapCardsForTransition(); app.detail_ = 1; app.screen_transition_ = 1; paint(); paint();
    if (shot(L"list-on-black") < 110) return 9931;
    return 0;
}
