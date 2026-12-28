// Included after LauncherUiTest: Interfejs → Tło i szkło → Tła gier (src/ui/background_renderer.cpp).
// A wide background shown whole stands at the top with the page under it, a narrow one at the right;
// one of the screen's own shape and a poster stay as they were. The clarity makes the picture brighter
// or darker. Both have a row in Ustawienia and in the studio. Captures: artwork-*.png.
// LAUNCHME_UI_ART: a folder with one game's real pictures, for screenshots.

int LauncherUiTest::artworkFit(HWND window) {
    using Id = settings_ui::Id;
    Launcher app; app.hwnd_ = window;
    app.settings_.launch_animation = false; app.settings_.glance = app.settings_.companion = false;
    if (!app.renderer_.initialize(window)) return 25000;
    wchar_t folder[4096]{}, from[4096]{};
    const auto count = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096);
    const auto captures = count && count < 4096 ? std::filesystem::path(folder) : userConfigDirectory() / L"artwork-captures";
    std::filesystem::create_directories(captures);
    const bool real = GetEnvironmentVariableW(L"LAUNCHME_UI_ART", from, 4096) > 0;
    const auto file = [&](const wchar_t* name) {
        std::ifstream input(std::filesystem::path(from) / name, std::ios::binary);
        return std::vector<uint8_t>{std::istreambuf_iterator<char>(input), {}};
    };
    auto library = std::make_unique<LibraryMessage>(); library->account = 1;
    for (uint32_t i = 0; i < 8; ++i) { Game game{7300 + i, i ? L"Fit fixture " + std::to_wstring(i) : L"Portal 2"}; game.installed = true; game.last_played = 1000 - i; library->games.push_back(game); }
    app.onLibrary(std::move(library));
    app.scanning_ = false; app.startup_hold_ = false;
    app.settings_.home_layout = AppSettings::HomeLayout::shelves;
    app.showCategory(0);
    const auto game = std::find_if(app.cards_.begin(), app.cards_.end(), [](const auto& card) { return isGame(card.game); });
    if (game == app.cards_.end()) return 25001;
    app.focusCard(static_cast<size_t>(game - app.cards_.begin()));

    // The mean brightness (0..255) of a part of the captured frame, given in shares of it.
    struct Part { float left, top, right, bottom; };
    std::filesystem::path shot;
    const auto capture = [&](const wchar_t* name) {
        app.snapCardsForTransition(); app.detail_ = 1; app.screen_transition_ = 1; app.arrived_ = 5;
        app.renderer_.setArtworkFit(app.settings_.artwork_fit, app.settings_.artwork_clarity, app.settings_.backdrop_fade, app.settings_.artwork_zoom);
        app.paint(); app.paint();
        shot = captures / name;
        return app.renderer_.captureForTest(shot, [&] { app.paint(); });
    };
    const auto light = [&](Part part) {
        std::ifstream input(shot, std::ios::binary);
        const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(input), {}};
        const auto image = image_codec::decode(bytes, image_codec::original);
        if (!image || !image->width) return -1.0;
        double sum = 0; size_t seen = 0;
        for (auto y = static_cast<uint32_t>(part.top * image->height); y < static_cast<uint32_t>(part.bottom * image->height); ++y)
            for (auto x = static_cast<uint32_t>(part.left * image->width); x < static_cast<uint32_t>(part.right * image->width); ++x, ++seen) {
                const auto* pixel = image->pixels.data() + (static_cast<size_t>(y) * image->width + x) * 4;
                sum += (pixel[0] + pixel[1] + pixel[2]) / 3.0;
            }
        return seen ? sum / static_cast<double>(seen) : -1.0;
    };
    const auto place = [&](std::vector<uint8_t> bytes) { app.renderer_.setHero(app.selected_, std::move(bytes), HeroTone::full, true); };
    const auto wide = [&] { place(real ? file(L"library_hero.jpg") : pngFixture(230, 620, 200)); };
    if (real) app.renderer_.setLogo(app.selected_, file(L"logo.png"));
    const bool dark = !GetEnvironmentVariableW(L"LAUNCHME_UI_LIGHT", nullptr, 0);

    // The game's page: cropped to fill, then whole.
    app.screen_ = ScreenMode::details;
    const Part top{0.80f, 0.10f, 0.95f, 0.22f}, low{0.965f, 0.60f, 0.99f, 0.66f};
    app.settings_.artwork_fit = AppSettings::ArtworkFit::fill;
    wide();
    if (!capture(L"artwork-details-fill.png")) return 25002;
    const double filled_top = light(top), filled_low = light(low);
    app.settings_.artwork_fit = AppSettings::ArtworkFit::whole;
    if (!capture(L"artwork-details-whole.png")) return 25003;
    const double whole_top = light(top), whole_low = light(low);
    if (filled_top < 0 || whole_low < 0) return 25004;
    if (!real && dark && (std::abs(whole_top - filled_top) > 12 || whole_low > filled_low * 0.5)) return 25005; // As bright at the top; the page alone below.
    // The clarity, up and down.
    app.settings_.artwork_clarity = 1;
    if (!capture(L"artwork-details-clear.png")) return 25006;
    const double clear = light({0.05f, 0.10f, 0.20f, 0.14f});
    app.settings_.artwork_clarity = 0;
    if (!capture(L"artwork-details-faint.png")) return 25007;
    const double faint = light({0.05f, 0.10f, 0.20f, 0.14f});
    if (dark && !real && clear < faint * 1.8) return 25008;
    app.settings_.artwork_clarity = 0.5f;

    if (!real) {
        // The screen's own shape: whole is the same picture; a narrow one leaves the left to the page.
        place(pngFixture(230, 320, 180));
        if (!capture(L"artwork-same-shape.png")) return 25009;
        const double same = light(low);
        app.settings_.artwork_fit = AppSettings::ArtworkFit::fill;
        if (!capture(L"artwork-same-shape-fill.png") || std::abs(light(low) - same) > 1.5) return 25010;
        app.settings_.artwork_fit = AppSettings::ArtworkFit::whole;
        place(pngFixture(230, 280, 210));
        if (!capture(L"artwork-narrow.png")) return 25011;
        if (dark && light({0.01f, 0.03f, 0.05f, 0.05f}) > light({0.90f, 0.03f, 0.95f, 0.05f}) * 0.5) return 25012;
        // By itself: the wide picture whole on this screen, one nearly of its shape filling it.
        app.settings_.artwork_fit = AppSettings::ArtworkFit::automatic;
        if (!capture(L"artwork-narrow-automatic.png")) return 25022;
        const Part corner{0.01f, 0.03f, 0.05f, 0.05f};
        const double by_itself = light(corner);
        app.settings_.artwork_fit = AppSettings::ArtworkFit::fill;
        if (!capture(L"artwork-narrow-fill.png") || std::abs(light(corner) - by_itself) > 1.5) return 25023;
        app.settings_.artwork_fit = AppSettings::ArtworkFit::automatic;
        wide();
        if (!capture(L"artwork-details-automatic.png") || (dark && std::abs(light(low) - whole_low) > 1.5)) return 25024;
        {
            // Zoomed, the same picture reaches lower down.
            app.settings_.artwork_zoom = 150;
            if (!capture(L"artwork-details-zoom.png")) return 25034;
            const double zoomed = light(low);
            app.settings_.artwork_zoom = 100;
            if (dark && zoomed < whole_low + 1) { std::cerr << "zoom " << zoomed << ' ' << whole_low << '\n'; return 25035; }
        }
        app.settings_.artwork_fit = AppSettings::ArtworkFit::whole;
        // A poster standing in for a background is cropped as before: whole, it would be a strip.
        place(pngFixture(230, 200, 300));
        if (!capture(L"artwork-poster.png")) return 25013;
        const double poster = light(low);
        app.settings_.artwork_fit = AppSettings::ArtworkFit::fill;
        if (!capture(L"artwork-poster-fill.png") || std::abs(light(low) - poster) > 1.5) return 25014;
    }

    if (!real) {
        // A 4:3 video: over the whole screen when it is to be filled, else in the middle between dimmed sides.
        const std::vector<uint8_t> frame(64 * 48 * 4, 200);
        const Part side{0.01f, 0.10f, 0.05f, 0.20f};
        double sides[2]{};
        for (const bool whole : {false, true}) {
            app.settings_.artwork_fit = whole ? AppSettings::ArtworkFit::whole : AppSettings::ArtworkFit::fill;
            app.renderer_.setArtworkFit(app.settings_.artwork_fit, app.settings_.artwork_clarity);
            shot = captures / (whole ? L"artwork-video-whole.png" : L"artwork-video-fill.png");
            if (!app.renderer_.captureForTest(shot, [&] { app.renderer_.setVideoFrame(frame.data(), 64, 48); app.renderer_.settleVideoForTest(); app.paint(); })) return 25028;
            sides[whole] = light(side);
        }
        if (dark && sides[0] < sides[1] * 1.3) { std::cerr << "video sides " << sides[0] << ' ' << sides[1] << '\n'; return 25029; }
        app.renderer_.clearVideo();
    }

    // Home, in the layouts that show the picture themselves.
    app.screen_ = ScreenMode::shelves;
    for (const auto& [layout, name] : {std::pair{AppSettings::HomeLayout::shelves, L"shelves"}, {AppSettings::HomeLayout::psfive, L"psfive"}, {AppSettings::HomeLayout::flix, L"flix"}, {AppSettings::HomeLayout::metro, L"metro"}}) {
        app.settings_.home_layout = layout; app.showCategory(0);
        const auto card = std::find_if(app.cards_.begin(), app.cards_.end(), [](const auto& one) { return isGame(one.game); });
        if (card == app.cards_.end()) return 25015;
        app.focusCard(static_cast<size_t>(card - app.cards_.begin()));
        wide(); if (real) app.renderer_.setLogo(app.selected_, file(L"logo.png"));
        for (const bool whole : {false, true}) {
            app.settings_.artwork_fit = whole ? AppSettings::ArtworkFit::whole : AppSettings::ArtworkFit::fill;
            app.settings_.artwork_clarity = whole ? 0.75f : 0.5f;
            if (!capture((std::wstring(L"artwork-home-") + name + (whole ? L"-whole.png" : L"-fill.png")).c_str())) return 25016;
        }
    }

    // The studio changes them, without opening Zaawansowane; without any game background there is nothing to set.
    app.settings_.artwork_fit = AppSettings::ArtworkFit::fill; app.settings_.artwork_clarity = 0.5f;
    app.settingsChanged();
    app.openSettings(); app.themeStudio(true);
    app.themeSetTab(static_cast<int>(theme_ui::Tab::backdrop));
    const auto row = [&](Id id) {
        const auto found = std::find_if(app.theme_.options.begin(), app.theme_.options.end(), [&](const auto& one) { return one.id == id; });
        return found == app.theme_.options.end() ? -1 : static_cast<int>(found - app.theme_.options.begin());
    };
    if (row(Id::artwork_fit) < 0 || row(Id::artwork_clarity) >= 0 || row(Id::artwork_zoom) >= 0) return 25017;
    if (app.theme_.options[static_cast<size_t>(row(Id::artwork_fit))].cards.size() != 3) return 25026;
    app.themeChooseCard(row(Id::artwork_fit), static_cast<int>(AppSettings::ArtworkFit::whole));
    if (app.settings_.artwork_fit != AppSettings::ArtworkFit::whole || row(Id::artwork_zoom) >= 0) return 25018;
    // Automatically: the zoom, 100-150% in tens, by the arrows as by the pointer.
    app.themeChooseCard(row(Id::artwork_fit), static_cast<int>(AppSettings::ArtworkFit::automatic));
    const int zoom = row(Id::artwork_zoom);
    if (zoom != row(Id::artwork_fit) + 1 || app.theme_.options[static_cast<size_t>(zoom)].value != L"100%") return 25030;
    app.theme_.bar = false; app.theme_.row = zoom;
    app.themeStudioKey(VK_RIGHT, false); app.themeStudioKey(VK_RIGHT, false);
    if (app.settings_.artwork_zoom != 120 || app.theme_.options[static_cast<size_t>(zoom)].value != L"120%") return 25031;
    app.themeSetLevel(zoom, 1.0f);
    if (app.settings_.artwork_zoom != 150) return 25032;
    app.saveSettings();
    if (loadAppSettings().artwork_zoom != 150) return 25033;
    for (int i = 0; i < 40; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); }
    if (!capture(L"artwork-studio-zoom.png")) return 25020;
    app.themeSetLevel(zoom, 0.0f);
    if (app.settings_.artwork_zoom != 100) return 25032;
    app.theme_.row = row(Id::artwork_fit); app.themeEnsureVisible();
    for (int i = 0; i < 40; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); }
    if (!capture(L"artwork-studio-fit.png")) return 25027;
    if (const int clarity = studioOption(app, Id::artwork_clarity); clarity < 0) return 25019;
    else app.themeSetLevel(clarity, 0.8f);
    if (std::abs(app.settings_.artwork_clarity - 0.8f) > 0.001f) return 25019;
    app.settings_.hide_home_game_background = app.settings_.hide_details_game_background = true; app.themeBuildOptions();
    if (row(Id::artwork_fit) >= 0 || row(Id::artwork_zoom) >= 0 || row(Id::artwork_clarity) >= 0) return 25021;
    app.themeStudio(false);
    return 0;
}
