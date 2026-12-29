#include "../src/platform/theme_preset.hpp"
// Included after LauncherUiTest: Settings → Interfejs → Dostosuj wygląd. The studio's tabs, its cards,
// switches and sliders applied at once to the running launcher, Cofnij, and saving, loading and deleting looks.
int LauncherUiTest::themeStudio(HWND window) {
    using namespace settings_ui;
    Launcher app; app.settings_.panel_combined = false; app.settings_.home_top = AppSettings::HomeTop::categories; app.hwnd_ = window;
    app.boundary_feedback_ = [] {};
    if (!app.renderer_.initialize(window)) return 8100;
    const auto capture = [&](const wchar_t* name) {
        wchar_t folder[4096]{};
        if (!GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096)) return true;
        app.launch_animation_started_.reset();
        app.theme_.appear = 1; app.theme_.tab_fade = 1; app.theme_.tab_pos = static_cast<float>(app.theme_.tab); app.theme_.shown_scroll = app.theme_.scroll; // Settled.
        for (auto& option : app.theme_.options) { option.on_shown = option.on ? 1.0f : 0.0f; option.level_shown = option.level; }
        app.theme_.scene_in = 1;
        app.ambient_time_ += 1.0f; // The focus frame snaps to its row after a pause (it glides only between close frames).
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); });
    };
    const auto key = [&](WPARAM vk) { app.themeStudioKey(vk, false); };
    const auto find = [&](Id id) {
        for (int i = 0; i < static_cast<int>(app.theme_.options.size()); ++i) if (app.theme_.options[static_cast<size_t>(i)].id == id) return i;
        return -1;
    };
    auto library = std::make_unique<LibraryMessage>(); library->account = 1;
    for (uint32_t i = 0; i < 12; ++i) { Game game{9300 + i, L"Studio fixture " + std::to_wstring(i)}; game.installed = true; game.last_played = 1000 + i; library->games.push_back(game); }
    app.onLibrary(std::move(library));
    app.scanning_ = false; app.startup_hold_ = false;
    app.settings_.home_layout = AppSettings::HomeLayout::shelves;

    // A real game with available artwork, and two frames uploaded to the video wallpaper slot.
    {
        app.showCategory(0);
        const auto game = std::find_if(app.cards_.begin(), app.cards_.end(), [](const auto& c) { return isGame(c.game); });
        if (game == app.cards_.end()) return 15720;
        app.focusCard(static_cast<size_t>(game - app.cards_.begin()));
        app.snapCardsForTransition();
        app.detail_ = 1; app.screen_transition_ = 1; app.arrived_ = 5;
        app.renderer_.setHero(app.selected_, pngFixture(200, 64, 36), HeroTone::full, true);
        app.paint(); app.paint();
        if (!app.renderer_.heroShownForTest() || app.hideGameBackground()) return 15721;
        app.settings_.hide_home_game_background = true;
        app.paint();
        if (!app.hideGameBackground() || app.renderer_.heroShownForTest() || app.renderer_.heroLeavingForTest() ||
            app.renderer_.wallpaperVisible() || app.trailerFullscreenSupported()) return 15722;
        const auto frame = [&](const wchar_t* name, uint32_t accent) {
            const auto draw = [&] {
                const uint32_t pixels[]{0xff122048, accent, 0xff241a39, 0xff12364b};
                app.renderer_.setWallpaperFrame(reinterpret_cast<const uint8_t*>(pixels), 2, 2);
                app.paint();
            };
            wchar_t folder[4096]{};
            const auto length = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096);
            if (length && length < 4096) {
                if (!app.renderer_.captureForTest(std::filesystem::path(folder) / name, draw)) return false;
            } else draw();
            return app.renderer_.wallpaperVisible() && !app.renderer_.heroShownForTest() && !app.renderer_.heroLeavingForTest();
        };
        if (!frame(L"wallpaper-home.png", 0xff3775bc)) return 15723;
        app.openLibrary();
        using View = library_view::View;
        for (auto mode : {View::grid, View::list, View::list_plus, View::cinematic, View::overview,
                          View::detailed, View::stage, View::coverflow, View::bookshelf}) {
            app.library_controls_.options.view = mode;
            app.snapCardsForTransition();
            app.detail_ = 1; app.screen_transition_ = 1;
            app.renderer_.setHero(app.selected_, pngFixture(200, 64, 36), HeroTone::full, true);
            const auto name = L"wallpaper-library-" + std::to_wstring(static_cast<int>(mode)) + L".png";
            if (!app.hideGameBackground() || !frame(name.c_str(), 0xff308ca0)) return 15740 + static_cast<int>(mode);
        }
        app.library_controls_.options.view = View::grid;
        app.showCategory(0);
        app.snapCardsForTransition();
        app.detail_ = 1; app.screen_transition_ = 1;
        app.screen_ = ScreenMode::details;
        if (app.hideGameBackground()) return 15724;
        app.settings_.hide_details_game_background = true;
        app.settings_.hide_home_game_background = false;
        app.renderer_.setHero(0, pngFixture(200, 64, 36), HeroTone::full, true);
        if (!app.hideGameBackground() || !frame(L"wallpaper-details.png", 0xff93477b)) return 15725;
        app.screen_ = ScreenMode::shelves;
        if (app.hideGameBackground()) return 15726;
        app.settings_.home_layout = AppSettings::HomeLayout::psfive;
        app.psfive_details_ = 0;
        if (!app.hideGameBackground()) return 15732;
        app.psfive_details_ = -1;
        if (app.hideGameBackground()) return 15733;
        app.settings_.home_layout = AppSettings::HomeLayout::showcase; // "Tło gry" gives way to the player's own wallpaper there too.
        app.settings_.showcase_ground = AppSettings::ShowcaseGround::game;
        if (!app.showcaseActive() || app.hideGameBackground() || app.showcaseGround() != AppSettings::ShowcaseGround::game) return 15737;
        app.settings_.hide_home_game_background = true;
        if (!app.hideGameBackground() || app.showcaseGround() != AppSettings::ShowcaseGround::wallpaper || !frame(L"wallpaper-showcase.png", 0xff3775bc)) return 15738;
        app.settings_.hide_home_game_background = false;
        app.settings_.showcase_ground = AppSettings::ShowcaseGround::colour;
        app.settings_.home_layout = AppSettings::HomeLayout::shelves;
        app.settings_.hide_details_game_background = false;
        app.renderer_.clearWallpaperVideo();
    }

    // Interfejs: the short list ends in the studio's door; the classic list is a page behind a tile.
    app.openSettings(); app.settings_state_.selectCategory(0); app.buildSettingsRows();
    const auto has = [&](Id id) {
        return std::any_of(app.settings_rows_.begin(), app.settings_rows_.end(), [&](const Row& row) { return row.id == id; });
    };
    if (!has(Id::theme_studio) || has(Id::launch_tv_mode) || has(Id::font) || has(Id::tile_shape) || !has(Id::tv_text) || !has(Id::less_motion)) return 8101;
    if (!capture(L"settings-interface-short.png")) return 8102;
    // The pictures of layouts stand in the theme's colours: the chosen one, the others in greys.
    {
        const auto kept = app.settings_;
        app.settings_.ui_accent_rgb = 0xC23A55; app.settings_.glass_rgb = 0x8E2138; app.settingsChanged(); app.buildSettingsRows();
        const bool wine = capture(L"settings-layouts-wine.png");
        app.settings_.ui_accent_rgb = 0x2F9E6E; app.settings_.glass_rgb = 0; app.settings_.home_layout = AppSettings::HomeLayout::blades; app.settingsChanged(); app.buildSettingsRows();
        const bool green = capture(L"settings-layouts-green.png");
        app.settings_ = kept; app.settingsChanged(); app.buildSettingsRows();
        if (!wine || !green) return 8102;
    }
    app.revealSetting(Id::theme_studio);
    app.settingsActivate();
    if (!app.themeStudioOpen() || app.topModal() != Launcher::Modal::theme_studio) return 8103;
    if (app.theme_.current() != theme_ui::Tab::looks) return 27001;
    app.themeSetTab(static_cast<int>(theme_ui::Tab::audio));
    if (find(Id::ui_sound) != 0 || find(Id::theme_music_file) < 0 ||
        app.theme_.options.front().cards.front().label != tr(L"Brak") || !capture(L"theme-studio-sound.png")) return 27002;
    for (auto tab : {theme_ui::Tab::tiles, theme_ui::Tab::screens, theme_ui::Tab::backdrop, theme_ui::Tab::bar})
        app.theme_.advanced[static_cast<int>(tab)] = true;
    app.theme_.advanced[static_cast<int>(theme_ui::Tab::layout)] = true;
    app.themeSetTab(static_cast<int>(theme_ui::Tab::layout));
    if (!capture(L"theme-studio-layout.png")) return 8104;
    {
        if (find(Id::mist_top) < 0 || find(Id::mist_expand) >= 0 || app.cards_.size() < 3) return 10951;
        app.focusCard(1);
        const auto chosen = gameKey(app.cards_[1].game);
        app.themeToggle(find(Id::mist_top));
        if (app.theme_.row != find(Id::mist_top)) return 10957;
        if (!app.mistTop() || find(Id::mist_expand) < 0 || gameKey(app.cards_[app.selected_].game) != chosen) return 10952;
        app.themeToggle(find(Id::mist_expand));
        app.themeToggle(find(Id::mist_text));
        app.snapCardsForTransition();
        if (app.cards_[1].aspect >= 1.0f) return 10953; // A missing banner keeps the poster's aspect.
        for (size_t i = 0; i < app.cards_.size(); ++i) {
            const auto art_key = gameKey(app.cards_[i].game);
            if (art_key.empty() || !isGame(app.cards_[i].game)) continue;
            image_codec::Image img;
            img.width = i == 1 ? 300 : 100; img.height = 150;
            img.pixels.resize(img.width * img.height * 4);
            for (size_t j = 0; j < img.pixels.size(); j += 4) {
                img.pixels[j] = static_cast<uint8_t>(80 + i * 19);
                img.pixels[j + 1] = static_cast<uint8_t>(55 + j / (img.width * 4));
                img.pixels[j + 2] = static_cast<uint8_t>(170 - i * 14);
                img.pixels[j + 3] = 255;
            }
            auto png = shareImage(image_codec::encodePng(img));
            auto& art = app.art_.at(art_key);
            if (i == 1) art.landscape = png;
            else art.poster = png;
            app.art_.resize(art_key);
            app.bindLibraryPoster(i, true);
        }
        app.snapCardsForTransition();
        const auto& focus = app.cards_[1];
        if (focus.aspect <= 1 || focus.y >= app.renderer_.viewport().height * 0.3f ||
            app.cards_[2].x <= focus.x + focus.size * focus.aspect) return 10954;
        app.theme_.open = false;
        app.detail_ = 1; app.screen_transition_ = 1; app.arrived_ = 5;
        for (auto& card : app.cards_) card.cover_opacity = 1;
        for (int i = 0; i < 10 && !app.renderer_.hasPoster(1); ++i) { app.paint(); Sleep(10); }
        if (!capture(L"mist-top-banner.png")) return 10955;
        app.theme_.open = true;
        app.settings_.psfive_lower = true;
        app.themeAction(find(Id::layout_reset));
        if (app.settings_.mist_top || app.settings_.mist_expand || app.settings_.mist_text || !app.settings_.psfive_lower) return 10956;
        app.settings_.psfive_lower = false;
    }
    // Panel (after Ekrany) holds the bottom bar's switches: the bar rises in the live preview, its
    // circle on the focused item; it goes away with the tab.
    {
        if (find(Id::quick_bar_audio) >= 0 || find(Id::screenshots_bar) >= 0) return 15609; // No longer under Układ.
        app.theme_.advanced[static_cast<int>(theme_ui::Tab::bar)] = true;
    app.themeSetTab(static_cast<int>(theme_ui::Tab::bar));
        if (app.theme_.current() != theme_ui::Tab::bar || app.theme_.tab - 1 != static_cast<int>(theme_ui::Tab::screens)) return 15610;
        for (int i = 0; i < 45; ++i) app.themeAnimate(.05f);
        if (!capture(L"theme-studio-widget-panel.png")) return 27010;
        const int bar_row = find(Id::quick_bar_audio);
        if (bar_row < 0 || find(Id::panel_mode) != 0 || find(Id::overlay_style) != 1 || find(Id::quick_bar_fold) != 2 || find(Id::quick_bar_store) <= find(Id::theme_advanced) || find(Id::quick_bar_widgets) < 0) return 15605;
        app.theme_.row = bar_row;
        for (int i = 0; i < 60; ++i) app.themeAnimate(0.05f);
        if (app.themeBarItem() != quick_menu::bar_item::audio || app.theme_.bar_shown < 0.99f) return 15606;
        if (!capture(L"theme-studio-bar-preview.png")) return 15607;
        // The glass style is the home's bar too: the preview shows it.
        app.settings_.overlay_style = AppSettings::OverlayStyle::glass;
        if (!capture(L"theme-studio-bar-glass.png")) return 15623;
        app.settings_.overlay_style = AppSettings::OverlayStyle::circles;
        app.themeSetTab(static_cast<int>(theme_ui::Tab::layout));
        for (int i = 0; i < 60; ++i) app.themeAnimate(0.05f);
        if (app.themeBarItem() || app.theme_.bar_shown > 0.01f) return 15608;
    }
    // Paski holds the overlay's options too: its style as two pictures, applied at once; on its own switch the overlay is over the preview's home.
    {
        app.settings_.guide_overlay = true; app.settingsChanged();
        app.themeSetTab(static_cast<int>(theme_ui::Tab::bar));
        const int style = find(Id::overlay_style);
        if (style != 1 || app.theme_.options[static_cast<size_t>(style)].cards.size() != 2 || find(Id::guide_overlay) < 0) return 15611;
        if (find(Id::overlay_pad) >= 0 || find(Id::overlay_key) >= 0) return 15611; // Its shortcuts are in Tryb gry.
        app.theme_.row = style; app.theme_.card = app.theme_.options[static_cast<size_t>(style)].current;
        key(VK_RIGHT);
        if (app.settings_.overlay_style != AppSettings::OverlayStyle::glass || app.theme_.options[static_cast<size_t>(style)].current != 1) return 15612;
        app.theme_.row = find(Id::guide_overlay);
        for (int i = 0; i < 60; ++i) app.themeAnimate(0.05f);
        if (app.theme_.overlay_shown < 0.99f) return 15613;
        app.place_shot_ = shareImage(pngFixture(120, 320, 180)); // Over a game's picture.
        app.paint(); Sleep(300); app.paint(); Sleep(300);
        if (!capture(L"theme-studio-overlay.png")) return 15614;
        if (app.theme_.panel_shown > 0.01f) return 15624;
        // "Razem w panelu": the overlay is the side panel, and so is its preview.
        const bool combined = std::exchange(app.settings_.panel_combined, true);
        app.themeBuildOptions(); app.theme_.row = find(Id::guide_overlay);
        for (int i = 0; i < 60; ++i) app.themeAnimate(0.05f);
        if (app.theme_.overlay_shown < 0.99f || app.theme_.panel_shown < 0.99f || app.theme_.bar_shown > 0.01f) return 15625;
        if (!capture(L"theme-studio-overlay-panel.png")) return 15626;
        app.settings_.panel_combined = combined; app.themeBuildOptions(); app.theme_.row = find(Id::guide_overlay);
        app.place_shot_.reset();
        app.themeSetTab(static_cast<int>(theme_ui::Tab::layout));
        for (int i = 0; i < 60; ++i) app.themeAnimate(0.05f);
        if (app.theme_.overlay_shown > 0.01f) return 15615;
        app.settings_.overlay_style = AppSettings::OverlayStyle::circles; app.settings_.guide_overlay = false; app.settingsChanged();
    }

    // Layout tab: the layout cards apply at once (Right = the next one), and its own options follow it.
    if (find(Id::home_layout) != 0 || app.theme_.options[0].cards.size() != static_cast<size_t>(home_layout_count)) return 8105;
    const auto first = app.settings_.home_layout;
    key(VK_RIGHT);
    if (app.settings_.home_layout == first || app.theme_.options[0].current != static_cast<int>(app.settings_.home_layout)) return 8106;
    key(VK_RIGHT); key(VK_RIGHT); // XMB, Flix, Metro: its options differ.
    if (app.settings_.home_layout != AppSettings::HomeLayout::metro || find(Id::metro_light) < 0 || find(Id::flix_rail) >= 0) return 8107;
    key(VK_RIGHT); key(VK_RIGHT); // PSfive, snitch: its coloured dock icons are in the studio too.
    if (app.settings_.home_layout != AppSettings::HomeLayout::snitch || find(Id::snitch_colour_icons) < 0 || find(Id::metro_light) >= 0) return 8348;
    key(VK_LEFT); key(VK_LEFT); key(VK_LEFT); key(VK_LEFT); key(VK_LEFT); key(VK_LEFT); // Back to the shelves.
    if (app.settings_.home_layout != AppSettings::HomeLayout::shelves || find(Id::shelves_posters) < 0) return 8108;
    // A switch: Down to it, Enter flips it, Left and Right set it.
    app.themeSetTab(static_cast<int>(theme_ui::Tab::screens)); // The corners, square and round again.
    if (app.theme_.options[static_cast<size_t>(app.theme_.row)].id != Id::tv_corners) return 8109;
    key(VK_RIGHT);
    if (!app.settings_.tv_square) return 8109;
    key(VK_LEFT);
    if (app.settings_.tv_square) return 8109;
    app.themeSetTab(static_cast<int>(theme_ui::Tab::layout));
    key(VK_DOWN);
    // The top line: cards as well, and it applies at once.
    if (app.theme_.options[static_cast<size_t>(app.theme_.row)].id != Id::home_top) return 8349;
    key(VK_RIGHT);
    if (app.settings_.home_top != AppSettings::HomeTop::tabs || !capture(L"theme-studio-top.png")) return 8349;
    key(VK_LEFT);
    if (app.settings_.home_top != AppSettings::HomeTop::categories) return 8349;
    { // The preview shows the categories as the home does, in every layout that has them.
        const auto kept = app.settings_.home_layout;
        const int row = app.theme_.row;
        for (const auto layout : {AppSettings::HomeLayout::shelves, AppSettings::HomeLayout::flix, AppSettings::HomeLayout::metro, AppSettings::HomeLayout::psfive,
                                  AppSettings::HomeLayout::strips, AppSettings::HomeLayout::showcase}) {
            app.setHomeLayout(static_cast<int>(layout)); app.themeRefreshHome(true); app.themeBuildOptions();
            app.snapCardsForTransition();
            app.detail_ = 1; app.screen_transition_ = 1; app.arrived_ = 5; app.theme_.scene_in = 1;
            for (int i = 0; i < 40; ++i) app.themeAnimate(0.05f);
            float strip = -1;
            app.context_for_test_ = [&](ViewContext& context) { if (!context.home_tabs.empty()) strip = context.home_tabs_alpha; };
            app.paint();
            app.context_for_test_ = {};
            if (app.homeTabsShown() && strip < 0.6f) return 8351;
            if (!capture((L"theme-studio-categories-" + std::to_wstring(static_cast<int>(layout)) + L".png").c_str())) return 8349;
        }
        // PSfive without the strip: the names, or icons, in its own top bar.
        const auto tabs = std::pair{app.settings_.psfive_category_tabs, app.settings_.home_tab_icons};
        app.setHomeLayout(static_cast<int>(AppSettings::HomeLayout::psfive)); app.settings_.psfive_category_tabs = false;
        for (const bool icons : {false, true}) {
            app.settings_.home_tab_icons = icons; app.themeRefreshHome(true); app.themeBuildOptions(); app.snapCardsForTransition();
            app.detail_ = 1; app.screen_transition_ = 1; app.arrived_ = 5; app.theme_.scene_in = 1;
            for (int i = 0; i < 40; ++i) app.themeAnimate(0.05f);
            if (!capture(icons ? L"theme-studio-categories-icons.png" : L"theme-studio-categories-names.png")) return 8349;
        }
        std::tie(app.settings_.psfive_category_tabs, app.settings_.home_tab_icons) = tabs;
        app.setHomeLayout(static_cast<int>(kept)); app.themeRefreshHome(true); app.themeBuildOptions(); app.theme_.row = row;
    }
    key(VK_DOWN);
    if (app.theme_.options[static_cast<size_t>(app.theme_.row)].kind != theme_ui::Kind::toggle) return 8109;
    const auto toggled = app.theme_.options[static_cast<size_t>(app.theme_.row)].id;
    const bool before = toggled == Id::show_categories ? app.settings_.show_categories : false;
    key(VK_RETURN);
    if (toggled == Id::show_categories && app.settings_.show_categories == before) return 8110;

    // Tiles tab: LB/RB (PgUp/PgDn) change the tab; the shape cards and a slider apply at once.
    key(VK_NEXT); key(VK_NEXT);
    if (app.theme_.tab != static_cast<int>(theme_ui::Tab::tiles) || find(Id::tile_shape) < 0) return 8111;
    app.theme_.row = find(Id::tile_shape); app.theme_.card = app.theme_.options[static_cast<size_t>(app.theme_.row)].current;
    key(VK_RIGHT); key(VK_RIGHT);
    if (app.settings_.tile_shape != AppSettings::TileShape::square) return 8112;
    app.theme_.row = find(Id::glow_level);
    const float glow = app.settings_.glow_level;
    key(VK_LEFT);
    if (!(app.settings_.glow_level < glow)) return 8113;
    app.theme_.row = find(Id::glow_motion);
    app.theme_.card = app.theme_.options[static_cast<size_t>(app.theme_.row)].current;
    key(VK_RIGHT); key(VK_RIGHT);
    if (!app.settings_.glow_trace || app.settings_.glow_pulse) return 8114;
    if (!capture(L"theme-studio-tiles.png")) return 8115;

    // Colours and fonts.
    app.themeSetTab(static_cast<int>(theme_ui::Tab::backdrop));
    if (find(Id::ui_accent) < 0 || find(Id::button_color) < 0 || find(Id::accent) >= 0) return 8116; // The covers' accent is with the tiles.
    app.theme_.row = find(Id::ui_accent); app.theme_.card = app.theme_.options[static_cast<size_t>(app.theme_.row)].current;
    key(VK_RIGHT);
    if (app.settings_.ui_accent_rgb != ui_accents[1]) return 8117;
    if (!capture(L"theme-studio-colors.png")) return 8118;
    app.theme_.row = find(Id::font); // Under the colours, with the library in the preview.
    if (app.theme_.row < 0 || app.themeWantedExample() != 2) return 8119;
    app.theme_.card = app.theme_.options[static_cast<size_t>(app.theme_.row)].current;
    key(VK_RIGHT); key(VK_RIGHT);
    if (app.settings_.font_family != fonts[2]) return 8119;
    if (!capture(L"theme-studio-fonts.png")) return 8120;
    app.themeSetTab(static_cast<int>(theme_ui::Tab::backdrop));
    if (!capture(L"theme-studio-wallpaper.png")) return 8176;
    if (find(Id::glass) < 0 || find(Id::background_grid_style) < 0 || find(Id::wallpaper_pick) < 0) return 8121;
    if (find(Id::hide_home_game_background) < 0 || find(Id::hide_details_game_background) < 0) return 15727;
    app.themeToggle(find(Id::hide_home_game_background));
    if (!app.settings_.hide_home_game_background || app.settings_.hide_details_game_background) return 15728;
    app.themeToggle(find(Id::hide_details_game_background));
    if (!app.settings_.hide_home_game_background || !app.settings_.hide_details_game_background) return 15729;
    app.settings_.wallpaper = AppSettings::WallpaperKind::picture; app.themeBuildOptions(); // The bin appears beside Tapeta.
    {
        const auto view = app.renderer_.viewport();
        const theme_ui::Layout tabs{view.width, view.height};
        for (const auto id : {Id::wallpaper_pick, Id::wallpaper_tiles, Id::glass}) {
            const int i = find(id);
            if (i < 0 || app.theme_.options[i].section.empty()) return 15734;
            app.theme_.row = i; app.themeEnsureVisible();
            const auto r = tabs.option(app.theme_.options, i, app.theme_.scroll);
            if (tabs.hit(app.theme_, r.left + 10, r.top - tabs.section_h / 2).kind != theme_ui::Hit::none) return 15735;
            if (id == Id::glass && !capture(L"theme-wallpaper-effects.png")) return 15736;
        }
        app.theme_.scroll = app.theme_.shown_scroll = 0;
    }
    if (!app.theme_.options[static_cast<size_t>(find(Id::wallpaper_pick))].trash || find(Id::wallpaper_clear) >= 0) return 8140;
    app.theme_.row = find(Id::wallpaper_pick); key(VK_LEFT); // Left reaches the bin.
    if (app.theme_.card != 1) return 8141;
    if (!capture(L"theme-studio-wallpaper.png")) return 8122;
    key(VK_RETURN); // Bin: the wallpaper goes.
    if (app.settings_.wallpaper != AppSettings::WallpaperKind::none || app.theme_.options[static_cast<size_t>(find(Id::wallpaper_pick))].trash) return 8142;
    app.themeSetTab(static_cast<int>(theme_ui::Tab::screens));
    if (find(Id::panel_borders) < 0 || find(Id::search_art) < 0 || find(Id::search_look) < 0) return 8123;
    if (find(Id::search_look) > find(Id::theme_advanced) || find(Id::search_art) > find(Id::theme_advanced)) return 8123; // Not hidden in Zaawansowane.
    if (!capture(L"theme-studio-other.png")) return 8124;

    // Save this look, change it, load it back; delete it (twice: the first press asks).
    const AppSettings saved_look = app.settings_;
    // Down from the last option goes nowhere (the preview is not navigated); the Wyglądy tab holds the rest.
    const int last = static_cast<int>(app.theme_.options.size()) - 1;
    app.theme_.row = last; key(VK_DOWN);
    if (app.theme_.row != last || app.theme_.bar) return 8125;
    {
    app.themeSetTab(static_cast<int>(theme_ui::Tab::looks));
    if (!app.theme_.bar || app.theme_.item != theme_ui::State::first_saved) return 8125;
    key(VK_UP);
    key(VK_RIGHT); key(VK_RETURN); // Zapisz wygląd…
    if (!app.theme_.naming || app.theme_.name.empty()) return 8126;
    for (int i = 0; i < 20; ++i) key(VK_BACK);
    for (const wchar_t ch : std::wstring(L"Neon: 1/x")) app.themeStudioChar(ch); // The file-name characters are left out.
    if (app.theme_.name != L"Neon 1x" || !capture(L"theme-studio-naming.png")) return 8127;
    key(VK_RETURN);
    // The ready-made looks come first, the saved one after them.
    const int ready = static_cast<int>(theme_preset::builtins().size());
    if (app.theme_.naming || app.theme_.builtins != ready || app.theme_.saved.size() != static_cast<size_t>(ready + 1) ||
        app.theme_.saved[0] != L"Launchme" || app.theme_.saved.back() != L"Neon 1x" || app.theme_.active != ready) return 8128;
    app.themeSetTab(static_cast<int>(theme_ui::Tab::tiles)); // Tab change keeps the saved list.
    if (app.theme_.bar) return 8139;
    app.settings_.tile_shape = AppSettings::TileShape::rounded; app.settings_.font_family = L"Arial"; app.settingsChanged();
    app.settings_.hide_home_game_background = app.settings_.hide_details_game_background = false;
    app.themeSetTab(static_cast<int>(theme_ui::Tab::looks)); app.theme_.item = theme_ui::State::first_saved + ready;
    key(VK_RETURN); // Load.
    if (!theme_preset::sameLook(app.settings_, saved_look) || app.settings_.font_family != fonts[2] || app.theme_.active != ready) return 8129;
    if (!capture(L"theme-studio-saved.png")) return 8130;
    key(VK_DELETE);
    if (!app.theme_.delete_armed || app.theme_.saved.size() != static_cast<size_t>(ready + 1)) return 8131;
    key(VK_DELETE);
    if (app.theme_.saved.size() != static_cast<size_t>(ready) || app.theme_.active != -1) return 8132;

    // Steam-ish: the default home with Steam's posters and its blue; Xbox-ish: Metro, square tiles, green.
    // A ready-made look stays (Delete only says so), and its name is not free for a saved one.
    app.theme_.item = theme_ui::State::first_saved + 2; app.theme_.bar = true;
    key(VK_RETURN);
    if (app.settings_.home_layout != AppSettings::HomeLayout::shelves || !app.settings_.shelves_steam || app.settings_.ui_accent_rgb != 0x1A9FFF ||
        app.theme_.active != 2) return 8157;
    if (!capture(L"theme-studio-ready-steam.png")) return 8158;
    key(VK_DELETE); key(VK_DELETE);
    if (app.theme_.delete_armed || app.theme_.saved.size() != static_cast<size_t>(ready) || app.theme_.status.empty()) return 8159;
    key(VK_DOWN); key(VK_RETURN);
    if (app.settings_.home_layout != AppSettings::HomeLayout::metro || app.settings_.tile_shape != AppSettings::TileShape::square ||
        app.settings_.ui_accent_rgb != 0x107C10 || app.theme_.active != 3) return 8160;
    if (!capture(L"theme-studio-ready-xbox.png")) return 8161;
    // PS3-ish: the XMB with landscape icons; Switch-ish: Snitch with the dock in colour.
    key(VK_DOWN); key(VK_DOWN); key(VK_RETURN);
    if (app.settings_.home_layout != AppSettings::HomeLayout::xmb || !app.settings_.xmb_landscape || app.theme_.active != 5) return 8171;
    if (!capture(L"theme-studio-ready-ps3.png")) return 8172;
    key(VK_DOWN); key(VK_RETURN);
    if (app.settings_.home_layout != AppSettings::HomeLayout::snitch || !app.settings_.snitch_colour_icons || app.theme_.active != 6) return 8173;
    if (!capture(L"theme-studio-ready-switch.png")) return 8174;
    app.settings_.ui_accent_rgb = 0xE60012; app.settingsChanged(); // Its accent changed: no look matches; saved under a name of its own.
    app.themeRefreshActive();
    if (app.theme_.active != -1) return 8162;
    app.theme_.item = theme_ui::State::save_item; key(VK_RETURN);
    for (int i = 0; i < 20; ++i) key(VK_BACK);
    for (const wchar_t ch : std::wstring(L"xbox-ish")) app.themeStudioChar(ch);
    key(VK_RETURN);
    if (!app.theme_.naming || app.theme_.saved.size() != static_cast<size_t>(ready)) return 8163; // Taken by the ready-made look.
    for (const wchar_t ch : std::wstring(L" mój")) app.themeStudioChar(ch);
    key(VK_RETURN);
    if (app.theme_.naming || app.theme_.saved.size() != static_cast<size_t>(ready + 1) || app.theme_.active != ready ||
        app.theme_.saved[static_cast<size_t>(ready)] != L"xbox-ish mój") return 8164;
    if (!capture(L"theme-studio-ready-saved.png")) return 8165;
    app.theme_.item = theme_ui::State::first_saved + ready; key(VK_DELETE);
    if (!app.theme_.delete_armed || !capture(L"theme-studio-delete.png")) return 8175;
    key(VK_DELETE);
    if (app.theme_.saved.size() != static_cast<size_t>(ready)) return 8166;

    // Cofnij zmiany restores the look the studio opened with; Back leaves it with the changes kept on disk.
    app.theme_.item = theme_ui::State::undo_item;
    key(VK_RETURN);
    if (app.settings_.font_family != L"SST" || app.settings_.tile_shape != AppSettings::TileShape::squircle) return 8133;
    }
    // "Przywróć ustawienia…" of a tab: all it shows, nothing of the other tabs.
    {
        const auto kept = app.settings_;
        const AppSettings defaults{};
        const auto reset = [&](theme_ui::Tab tab) { app.themeSetTab(static_cast<int>(tab)); app.themeAction(find(Id::layout_reset)); };
        app.settings_.tile_shape = AppSettings::TileShape::square; app.settings_.glow_level = 1.8f; app.settings_.focus_spring = !defaults.focus_spring;
        app.settings_.tv_square = true; app.settings_.search_art = AppSettings::SearchArt::landscape;
        app.settings_.artwork_zoom = 130; app.settings_.friends_bar = !defaults.friends_bar;
        app.settings_.launch_status = !defaults.launch_status; app.settings_.ui_volume = 40;
        app.settingsChanged();
        reset(theme_ui::Tab::tiles);
        if (app.settings_.tile_shape != defaults.tile_shape || std::abs(app.settings_.glow_level - defaults.glow_level) > 0.001f ||
            app.settings_.focus_spring != defaults.focus_spring || !app.settings_.tv_square || app.settings_.artwork_zoom != 130) return 27020;
        reset(theme_ui::Tab::screens);
        if (app.settings_.tv_square || app.settings_.search_art != defaults.search_art || app.settings_.ui_volume != 40) return 27021;
        reset(theme_ui::Tab::backdrop);
        if (app.settings_.artwork_zoom != 100 || app.settings_.friends_bar == defaults.friends_bar) return 27022;
        reset(theme_ui::Tab::bar);
        if (app.settings_.friends_bar != defaults.friends_bar || app.settings_.launch_status == defaults.launch_status) return 27023;
        reset(theme_ui::Tab::startup);
        if (app.settings_.launch_status != defaults.launch_status || app.settings_.ui_volume != 40) return 27024;
        app.settings_.music_theme = 3;
        reset(theme_ui::Tab::audio);
        if (app.settings_.music_theme != defaults.music_theme || app.settings_.ui_volume != 40) return 27025;
        // "Cofnij zmiany" after the resets: also what no look holds.
        app.theme_backup_ = kept;
        app.theme_backup_.friends_bar = !defaults.friends_bar; app.theme_backup_.launch_status = !defaults.launch_status;
        app.theme_backup_.show_wifi = !defaults.show_wifi; app.theme_backup_.tv_text = 1;
        app.themeRevert();
        if (app.settings_.friends_bar == defaults.friends_bar || app.settings_.launch_status == defaults.launch_status ||
            app.settings_.show_wifi == defaults.show_wifi || static_cast<int>(app.settings_.tv_text) != 1 || app.settings_.tile_shape != kept.tile_shape) return 27038;
        app.settings_.friends_bar = defaults.friends_bar; // Only this differs: there is something to undo.
        app.themeRevert();
        if (app.settings_.friends_bar == defaults.friends_bar) return 27039;
        app.theme_backup_ = kept;
        app.themeApplyLook(kept); app.settings_ = kept; app.settingsChanged();
        app.renderer_.setTextSize(kept.tv_text);
    }
    // Settings that had no switch: the battery and Wi-Fi, opening tiles on the home screen.
    {
        const auto kept = app.settings_;
        app.settings_.panel_combined = true; app.themeBuildOptions();
        if (find(Id::overlay_style) >= 0 || find(Id::quick_bar_fold) >= 0) return 27030;
        app.settings_.home_layout = AppSettings::HomeLayout::shelves; app.themeBuildOptions();
        if (studioOption(app, Id::home_inside) < 0) return 27032;
        app.themeToggle(app.theme_.row);
        if (app.settings_.home_inside == kept.home_inside) return 27033;
        const auto battery = app.device_battery_;
        app.device_battery_ = BatteryStatus{80, false};
        app.settings_.show_battery = app.settings_.show_wifi = false;
        if (!app.deviceStatusWanted()) return 27034; // Both off: their switches still have to know there is a battery.
        if (studioOption(app, Id::show_battery) < 0 || find(Id::show_wifi) != app.theme_.row + 1 || app.theme_.current() != theme_ui::Tab::screens) return 27034;
        app.device_battery_.reset(); app.themeBuildOptions();
        if (find(Id::show_battery) >= 0) return 27035; // No battery: nothing to show.
        app.device_battery_ = battery;
        for (int tab = 0; tab < theme_ui::tab_count; ++tab) { // Every tab, as it opens.
            app.theme_.advanced = {}; app.themeSetTab(tab);
            for (int i = 0; i < 40; ++i) app.themeAnimate(0.05f);
            if (!capture((L"theme-studio-tab-" + std::to_wstring(tab) + L".png").c_str())) return 27036;
        }
        app.themeApplyLook(kept); app.settings_ = kept; app.settingsChanged(); app.themeBuildOptions();
    }
    app.settings_.glass = 0.35f; app.settingsChanged();
    key(VK_ESCAPE);
    if (app.themeStudioOpen() || (app.topModal() != Launcher::Modal::none && app.topModal() != Launcher::Modal::theme_studio)) return 8134;
    if (std::abs(loadAppSettings().glass - 0.35f) > 0.001f) return 8135;

    // Interfejs → Gotowy wygląd: Własny, then the ready-made looks; choosing one applies it and saves it.
    {
        const auto before = app.settings_;
        auto row = app.readyLookRow();
        if (row.id != Id::ready_look || row.choices.size() < 4 || row.choice != 0 || row.choices[1].label != L"Launchme") return 8167;
        app.settings_state_.choice = 2; // PS5-ish.
        if (!app.readyLookChoose(row)) return 8168;
        if (app.settings_.home_layout != AppSettings::HomeLayout::psfive || loadAppSettings().home_layout != AppSettings::HomeLayout::psfive ||
            app.readyLookRow().choice != 2) return 8169;
        app.themeApplyLook(before); app.saveSettings();
        if (app.readyLookRow().choice != 0) return 8170;
    }

    // The pointer: the tabs, a card and the close button.
    app.themeStudio(true);
    const auto view = app.renderer_.viewport();
    const theme_ui::Layout layout{view.width, view.height};
    const auto tab = layout.tab(static_cast<int>(theme_ui::Tab::tiles));
    app.themeStudioClick((tab.left + tab.right) * 0.5f, (tab.top + tab.bottom) * 0.5f);
    if (app.theme_.tab != static_cast<int>(theme_ui::Tab::tiles)) return 8136;
    const int shape = find(Id::tile_shape);
    const auto card = layout.card(app.theme_.options, shape, 1, app.theme_.scroll);
    app.themeStudioClick((card.left + card.right) * 0.5f, (card.top + card.bottom) * 0.5f);
    if (app.settings_.tile_shape != AppSettings::TileShape::rounded || app.theme_.options[static_cast<size_t>(shape)].current != 1) return 8137;
    const auto close = layout.close();
    app.themeStudioClick((close.left + close.right) * 0.5f, (close.top + close.bottom) * 0.5f);
    if (app.themeStudioOpen()) return 8138;
    app.settings_.quick_bar_fold = false;
    // ... and on the home the pointer finds the glass bar's icons where they are drawn.
    if (app.topModal() == Launcher::Modal::none) {
        app.settings_.overlay_style = AppSettings::OverlayStyle::glass;
        const auto view = app.renderer_.viewport();
        while (app.settingsOpen()) app.back();
        app.openQuick(); app.quick_progress_ = 1;
        const float y = quick_menu::centerY(view.height, 1, false, true);
        const float x = quick_menu::center(view.width, 1, quick_menu::store_slots, false, app.settings_.screenshots_bar, app.quickBarMask(), true);
        if (!app.quick_open_) return 15624;
        if (!app.hoverButton(x * view.scale, y * view.scale)) return 15626;
        if (app.hoverButton(x * view.scale, (y - 90) * view.scale)) return 15627;
        { // Dźwięk on the home's bar: the compact menu over its button, the bar staying; Back shuts the menu, then the bar.
            auto fake = std::make_unique<FakeDevices>();
            auto* devices = fake.get();
            devices->data.revision = 1;
            devices->data.audio[0].available = true; devices->data.audio[0].volume = 0.3f; devices->data.audio[0].endpoint = L"out1";
            devices->data.endpoints = {{L"out2", L"Słuchawki HDMI", false, false}, {L"out1", L"Głośniki", false, true}};
            auto saved = std::move(app.device_service_);
            app.device_service_ = std::move(fake);
            const int count = quick_menu::count(quick_menu::store_slots, false, app.settings_.screenshots_bar, app.quickBarMask());
            int audio = -1;
            for (int i = 0; i < count; ++i)
                if (quick_menu::action(i, quick_menu::store_slots, false, app.settings_.screenshots_bar, app.quickBarMask()) == quick_menu::Action::audio) audio = i;
            if (audio < 0) return 15651;
            app.quick_selected_ = audio; app.quickAccept();
            if (!app.device_popup_ || app.device_popup_->overlay || !app.quick_open_) return 15652;
            app.pollDevicePopup();
            // The output in use first.
            if (app.device_popup_->rows.size() != 5 || app.device_popup_->rows[2].id != L"out1" || app.device_popup_->rows[3].id != L"out2") return 15653;
            app.quickAccept(); // A gives the slider the focus; Left: quieter.
            if (!app.device_popup_ || !app.device_popup_->editing) return 15660;
            app.navigate(-1, true);
            if (devices->actions.empty() || devices->actions.back().action != devices::Action::volume || std::abs(devices->actions.back().value - 0.28f) > 0.001f) return 15654;
            app.devicePopupKey(VK_DOWN, false);
            if (!capture(L"home-audio-popup.png")) return 15655;
            app.quickAccept(); // A on Wycisz.
            if (devices->actions.back().action != devices::Action::mute || !app.device_popup_->data.audio[0].muted) return 15656;
            // The mouse: the menu's rows are buttons; a click beside it shuts it.
            const auto layout = app.devicePopupLayout();
            const auto output = layout.row(*app.device_popup_, 3);
            if (!app.hoverButton((output.left + 20) * view.scale, (output.top + 10) * view.scale)) return 15657;
            app.back();
            if (app.device_popup_ || !app.quick_open_) return 15658;
            // The window's arrow keys call quickMove itself (main.cpp): Right off the slider shuts the menu and moves
            // the bar's focus to the next button; with the slider driven it is the volume.
            app.quickAccept();
            app.quickMove(1);
            if (app.device_popup_ || !app.quick_open_ || app.quick_selected_ != (audio + 1) % count) return 15666;
            app.quickMove(-1);
            if (app.quick_selected_ != audio) return 15670;
            app.quickAccept(); app.pollDevicePopup(); app.quickAccept();
            const auto sent = devices->actions.size();
            app.quickMove(1);
            if (!app.device_popup_ || app.quick_selected_ != audio || devices->actions.size() != sent + 1 ||
                devices->actions.back().action != devices::Action::volume) return 15667;
            app.quickBack(); // Esc (main.cpp): the slider lets go, then the menu; the bar stays.
            if (!app.device_popup_ || app.device_popup_->editing) return 15668;
            app.quickBack();
            if (app.device_popup_ || !app.quick_open_) return 15669;
            app.settings_.device_menu = AppSettings::DeviceMenu::full; // Pełnoekranowe: the panel, as before.
            app.quickAccept();
            if (app.device_popup_ || !app.devicesOpen() || app.device_state_.panel != devices::Panel::audio) return 15659;
            app.back();
            app.settings_.device_menu = AppSettings::DeviceMenu::compact;
            app.device_service_ = std::move(saved);
        }
        app.closeQuick(); app.quick_progress_ = 0;
        app.settings_.overlay_style = AppSettings::OverlayStyle::circles;
    } else return 15625;

#ifdef _WIN32 // The overlay's rows in Kontrolery are Windows' (settings_rows.cpp).
    // Kontrolery → Wygląd nakładki: the studio on its Nakładka tab; closing it goes back to that row.
    app.settings_.guide_overlay = true;
    app.openSettings(); app.settings_state_.selectCategory(static_cast<int>(Category::gaming)); app.buildSettingsRows(); app.openSettingsPage(settings_ui::Page::overlay);
    if (has(Id::overlay_style) || has(Id::device_menu) || !has(Id::overlay_pad) || !has(Id::overlay_studio)) return 15616; // The style in the studio, the shortcuts here.
    app.revealSetting(Id::overlay_studio);
    app.settingsActivate();
    if (!app.themeStudioOpen() || app.theme_.current() != theme_ui::Tab::bar || app.theme_.options[static_cast<size_t>(app.theme_.row)].id != Id::guide_overlay) return 15617;
    key(VK_ESCAPE);
    if (app.themeStudioOpen() || !app.settingsOpen() || app.settings_state_.category != static_cast<int>(Category::gaming) ||
        app.settings_rows_[static_cast<size_t>(app.settings_state_.row())].id != Id::overlay_studio) return 15618;
    app.settings_.guide_overlay = false;
#endif

    // Search in Settings: every category is indexed (also the pages behind tiles), the typed word lists the
    // matches, a result opens its page with the row focused; a word nothing has gives one locked row.
    app.openSettings();
    app.openSettingsSearch();
    if (!app.settings_state_.at(Page::settings_search) || !app.settings_state_.editing || app.settings_hits_.size() < 40) return 8150;
    // A row behind a tile (Wygaszacz ekranu → Po czasie); Interfejs's look is in Dostosuj wygląd since 0.7.6.
    const auto page_hit = std::find_if(app.settings_hits_.begin(), app.settings_hits_.end(), [](const auto& hit) { return hit.id == Id::screensaver_minutes; });
    if (page_hit == app.settings_hits_.end() || page_hit->path.empty()) return 8151;
    const auto page_title = page_hit->title;
    for (const wchar_t ch : page_title.substr(0, page_title.find(L' '))) app.onCharacter(ch);
    const auto result = std::find_if(app.settings_rows_.begin(), app.settings_rows_.end(), [&](const Row& row) { return row.id == Id::settings_hit && row.title == page_title; });
    if (app.settings_rows_.empty() || app.settings_rows_[0].id != Id::settings_search || result == app.settings_rows_.end()) return 8152;
    app.settingsActivate(); // Enter in the field: down to the first result.
    if (app.settings_state_.editing || app.settings_state_.row() != 1 || app.settings_rows_[1].id != Id::settings_hit) return 8153;
    app.settings_state_.selected[app.settings_state_.category] = static_cast<int>(result - app.settings_rows_.begin());
    app.settingsActivate(); // The result: its page, its row.
    if (app.settings_state_.at(Page::settings_search) || app.settings_state_.pages.empty() ||
        app.settings_rows_[app.settings_state_.row()].id != Id::screensaver_minutes || !app.settings_state_.options) return 8154;
    app.openSettingsSearch();
    for (const wchar_t ch : std::wstring(L"qqzzxx")) app.onCharacter(ch);
    if (app.settings_rows_.size() != 2 || !app.settings_rows_[1].locked) return 8155;
    app.settingsActivate();
    app.back(); // The search closes; Settings stay open.
    if (!app.settingsOpen() || app.settings_state_.at(Page::settings_search)) return 8156;
    for (auto id : {Id::hide_home_game_background, Id::hide_details_game_background})
        if (studioOption(app, id) < 0 || app.theme_.current() != theme_ui::Tab::backdrop) return 15730;
    if (!capture(L"wallpaper-settings.png")) return 15731;
    return 0;
}
