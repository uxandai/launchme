// Included after LauncherUiTest: Screenshot gallery UI regression (ThemeStudio toggles,
// TV tile, TV bottom bar, single game filter dropdown with square covers, focusable lightbox
// actions, animated delete confirmation modal, Desktop sidebar & dropdown, custom shortcut).
int LauncherUiTest::screenshots(HWND window) {
    const auto stamp = std::to_wstring(GetTickCount64());
    const auto temp_dir = std::filesystem::temp_directory_path() / (L"launchme-ui-shots-" + stamp);
    const auto low_thumb_dir = std::filesystem::temp_directory_path() / (L"launchme-ui-lowthumb-" + stamp);
    struct Cleanup {
        std::filesystem::path dir, thumb_dir;
        ~Cleanup() { std::error_code ec; std::filesystem::remove_all(dir, ec); std::filesystem::remove_all(thumb_dir, ec); }
    } cleanup{temp_dir, low_thumb_dir};
    std::filesystem::create_directories(temp_dir);
    std::filesystem::create_directories(low_thumb_dir);

    Launcher app; app.settings_.home_top = AppSettings::HomeTop::categories; app.settings_.panel_combined = false; app.settings_.quick_bar_fold = false;
    app.hwnd_ = window;
    static std::vector<std::wstring> opened; // Never the real Steam.
    opened.clear();
    app.execute_ = [](HWND, const GameAction& action) -> INT_PTR { opened.push_back(action.target); return 33; };
    app.boundary_feedback_ = [] {};
    if (!app.renderer_.initialize(window)) return 8800;

    const auto pump = [&](uint64_t ms) {
        const auto end = GetTickCount64() + ms;
        while (GetTickCount64() < end) {
            MSG msg{};
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                // In one loop: a second one for the rest would swallow a result which came between the two.
                if (msg.hwnd == window && msg.message == remote_message) {
                    app.onRemote(std::unique_ptr<RemoteMessage>(reinterpret_cast<RemoteMessage*>(msg.lParam)));
                    continue;
                }
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            Sleep(5);
        }
    };
    const auto waitUntil = [&](auto&& predicate, uint64_t timeout_ms = 3000) {
        const auto end = GetTickCount64() + timeout_ms;
        while (GetTickCount64() < end) {
            if (predicate()) return true;
            pump(15);
        }
        return predicate();
    };
    const auto settleAnimations = [&] {
        for (int i = 0; i < 40; ++i) app.tickScreenshots(0.03f);
    };

    const auto capturePng = [&](const wchar_t* name) {
        wchar_t folder[4096]{};
        if (!GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096)) return true;
        app.screen_transition_ = 1.0f;
        app.launch_animation_started_.reset();
        settleAnimations();
        // Let async image_decoder finish and upload bitmaps before capturing.
        for (int i = 0; i < 6; ++i) { pump(20); app.paint(); }
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] {
            // The picture is drawn on a device of its own, which has none of the gallery's pictures yet.
            app.paint();
            if (app.screenshotsOpen()) {
                app.screenshotsArtLost();
                waitUntil([&] {
                    app.tickScreenshots(0.03f); app.paint();
                    for (int i = app.renderer_.screenshotsShown().first; i <= app.renderer_.screenshotsShown().second; ++i)
                        if (!app.renderer_.screenshotThumbnailSize(static_cast<size_t>(i)).width) return false;
                    return true;
                }, 4000);
                pump(60);
                app.tickScreenshots(0.03f);
            }
            app.paint();
        });
    };

    // Seed library + square covers + two screenshots in the isolated folder (no real Steam scan).
    app.settings_.screenshots_folder = temp_dir;
    app.settings_.screenshots_steam = false;
    app.settings_.screenshots_tile = false;
    app.settings_.screenshots_bar = true;
    app.settings_.home_layout = AppSettings::HomeLayout::shelves;

    auto library = std::make_unique<LibraryMessage>();
    library->account = 1;
    Game g1{710, L"Cyberpunk 2077"}; g1.installed = true; g1.last_played = 5000;
    Game g2{720, L"Elden Ring"}; g2.installed = true; g2.last_played = 4000;
    library->games = {g1, g2};
    app.onLibrary(std::move(library));

    const auto makeImage = [](uint32_t w, uint32_t h, uint8_t r0, uint8_t g0, uint8_t b0) {
        image_codec::Image img;
        img.width = w; img.height = h;
        img.pixels.resize(static_cast<size_t>(w) * h * 4);
        for (uint32_t y = 0; y < h; ++y) {
            for (uint32_t x = 0; x < w; ++x) {
                const size_t idx = (static_cast<size_t>(y) * w + x) * 4;
                img.pixels[idx + 0] = static_cast<uint8_t>((b0 + (x * 160 / std::max(1u, w))) & 0xFF);
                img.pixels[idx + 1] = static_cast<uint8_t>((g0 + (y * 120 / std::max(1u, h))) & 0xFF);
                img.pixels[idx + 2] = static_cast<uint8_t>((r0 + (x * 110 / std::max(1u, w))) & 0xFF);
                img.pixels[idx + 3] = 255;
            }
        }
        return img;
    };

    const auto shot1 = makeImage(1280, 720, 190, 45, 95);
    const auto shot2 = makeImage(1280, 720, 45, 110, 175);
    const auto low_thumb = makeImage(200, 112, 30, 30, 30);
    const auto png1 = image_codec::encodePng(shot1);
    const auto png2 = image_codec::encodePng(shot2);
    const auto low_thumb_png = image_codec::encodePng(low_thumb);
    if (png1.empty() || png2.empty() || low_thumb_png.empty()) return 8801;
    const auto low_thumb_path = low_thumb_dir / L"steam_low_thumb.png";
    {
        std::ofstream out(low_thumb_path, std::ios::binary);
        out.write(reinterpret_cast<const char*>(low_thumb_png.data()), static_cast<std::streamsize>(low_thumb_png.size()));
    }

    // Seed square library covers into art_ so the dropdown shows real square covers.
    app.art_.at(gameKey(g1)).cover = shareImage(image_codec::encodePng(makeImage(128, 128, 220, 185, 25)));
    app.art_.resize(gameKey(g1));
    app.art_.at(gameKey(g2)).cover = shareImage(image_codec::encodePng(makeImage(128, 128, 165, 125, 50)));
    app.art_.resize(gameKey(g2));

    if (!screenshots::saveCapturedBytes(temp_dir, {gameKey(g2), g2.app_id, 0, g2.name, g2.source}, png2, L".png", 1280, 720, 1740000000ULL)) return 8802;
    if (!screenshots::saveCapturedBytes(temp_dir, {gameKey(g1), g1.app_id, 0, g1.name, g1.source}, png1, L".png", 1280, 720, 1740003600ULL)) return 8803;

    // 1. ThemeStudio (Dostosuj wygląd → Układ): tile (default off) right under Kafel „Dodaj grę”, the bottom bar's
    // Kafel „Zrzuty ekranu” under Układ; the bar's Zrzuty ekranu switch (default on) under Pasek dolny.
    app.openSettings();
    app.themeStudio(true);
    const auto findThemeOpt = [&](settings_ui::Id id) {
        for (int i = 0; i < static_cast<int>(app.theme_.options.size()); ++i)
            if (app.theme_.options[static_cast<size_t>(i)].id == id) return i;
        return -1;
    };
    // The bar's switches have a tab of their own (Panel): its style first, Zrzuty ekranu after Sklepy and Pobierania.
    app.theme_.advanced[static_cast<int>(theme_ui::Tab::bar)] = true;
    app.themeSetTab(static_cast<int>(theme_ui::Tab::bar));
    const int bar_opt_idx = findThemeOpt(settings_ui::Id::screenshots_bar);
    if (const int store = findThemeOpt(settings_ui::Id::quick_bar_store); store < 1 || bar_opt_idx != store + 2 || !app.theme_.options[static_cast<size_t>(bar_opt_idx)].on) return 8830;
    app.theme_.advanced[static_cast<int>(theme_ui::Tab::layout)] = true;
    app.themeSetTab(static_cast<int>(theme_ui::Tab::layout));
    const int add_idx = findThemeOpt(settings_ui::Id::add_game_tile);
    const int tile_idx = findThemeOpt(settings_ui::Id::screenshots_tile);
    if (add_idx < 0 || findThemeOpt(settings_ui::Id::stores_tile) != add_idx + 1 || tile_idx != add_idx + 2 || findThemeOpt(settings_ui::Id::screenshots_bar) >= 0) return 15619;
    if (app.theme_.options[static_cast<size_t>(tile_idx)].on) return 8831;
    // Flip Kafel „Zrzuty ekranu” on, capture TV home tile PNG, and verify activating the tile opens the gallery.
    app.themeToggle(tile_idx);
    const auto hasTile = [&] {
        return std::any_of(app.cards_.begin(), app.cards_.end(), [](const GameCard& c) { return c.game.kind == GameKind::screenshots; });
    };
    if (!app.settings_.screenshots_tile || !hasTile()) return 8805;
    app.themeStudio(false);
    while (app.settingsOpen()) app.back(); // Leave Settings back to TV home.
    for (size_t i = 0; i < app.cards_.size(); ++i) {
        if (app.cards_[i].game.kind == GameKind::screenshots) { app.focusCard(i); break; }
    }
    if (!capturePng(L"screenshots-tv-tile.png")) return 8847;
    app.accept(); // Clicking/accepting the tile must open the screenshot gallery directly.
    if (!app.screenshotsOpen()) return 8848;
    app.closeScreenshots();
    // Toggle tile back off via ThemeStudio and verify it disappears.
    app.openSettings();
    app.themeStudio(true);
    app.theme_.advanced[static_cast<int>(theme_ui::Tab::layout)] = true;
    app.themeSetTab(static_cast<int>(theme_ui::Tab::layout));
    app.themeToggle(tile_idx);
    if (app.settings_.screenshots_tile || hasTile()) return 8806;
    app.themeStudio(false);

    // 1b. Opcje filmów (Page::videos): trailer_sound toggle (default off) right after Opóźnienie filmu + volume slider when enabled.
    app.settings_state_.selectCategory(static_cast<int>(settings_ui::Category::media));
    app.openSettingsPage(settings_ui::Page::videos);
    const auto findRow = [&](settings_ui::Id id) {
        for (int i = 0; i < static_cast<int>(app.settings_rows_.size()); ++i)
            if (app.settings_rows_[static_cast<size_t>(i)].id == id) return i;
        return -1;
    };
    const int delay_row = findRow(settings_ui::Id::video_delay);
    const int sound_row = findRow(settings_ui::Id::trailer_sound);
    if (delay_row < 0 || sound_row != delay_row + 1 || app.settings_.trailer_sound || findRow(settings_ui::Id::trailer_volume) >= 0) return 8849;
    app.settingsToggle(app.settings_rows_[static_cast<size_t>(sound_row)]);
    if (!app.settings_.trailer_sound || findRow(settings_ui::Id::trailer_volume) != sound_row + 1) return 8850;
    app.settingsToggle(app.settings_rows_[static_cast<size_t>(sound_row)]);
    if (app.settings_.trailer_sound) return 8851;
    while (app.settingsOpen()) app.back(); // Leave Settings back to TV home.

    // 2. TV bottom bar presence + hide/show toggle (next to controllers/audio).
    const auto findBarAction = [&](bool shown) {
        const int n = quick_menu::count(quick_menu::store_slots, false, shown);
        for (int i = 0; i < n; ++i)
            if (quick_menu::action(i, quick_menu::store_slots, false, shown) == quick_menu::Action::screenshots) return i;
        return -1;
    };
    const int bar_idx = findBarAction(true);
    if (bar_idx < 0 || findBarAction(false) != -1) return 8807;
    if (quick_menu::action(bar_idx + 1, quick_menu::store_slots, false, true) != quick_menu::Action::controllers) return 8808;

    // 3. Open gallery via TV bottom bar.
    app.openQuick();
    app.quick_selected_ = bar_idx;
    app.quickAccept();
    if (!app.screenshotsOpen()) return 8809;
    if (!waitUntil([&] { return !app.screenshots_.ui.loading && app.screenshots_.ui.visible.size() == 2; })) {
        std::cerr << "gallery: loading=" << app.screenshots_.ui.loading << " all=" << app.screenshots_.ui.all.size()
                  << " visible=" << app.screenshots_.ui.visible.size() << '\n';
        return 8810;
    }
    // Newest on top: Cyberpunk 2077 first, Elden Ring second; groups alphabetical.
    if (app.screenshots_.ui.entryAt(0)->game_name != L"Cyberpunk 2077" ||
        app.screenshots_.ui.entryAt(1)->game_name != L"Elden Ring") return 8811;
    if (app.screenshots_.ui.groups.size() != 2 ||
        app.screenshots_.ui.groups[0].name != L"Cyberpunk 2077" ||
        app.screenshots_.ui.groups[1].name != L"Elden Ring") return 8813;
    pump(60);
    if (!capturePng(L"screenshots-tv-grid.png")) return 8812;

    // 4. TV focus: Up from grid goes directly to the single filter dropdown button; Enter opens dropdown.
    app.screenshotsKey(VK_UP);
    if (app.screenshots_.ui.header_focus != 0) return 8832;
    app.screenshotsAccept();
    if (!app.screenshots_.ui.dropdown_open || app.screenshots_.ui.dropdown_focus != 0) return 8833;
    // Move down to Elden Ring (index 2: 0=Ostatnie, 1=Cyberpunk 2077, 2=Elden Ring) & capture dropdown PNG.
    app.screenshotsKey(VK_DOWN);
    app.screenshotsKey(VK_DOWN);
    if (app.screenshots_.ui.dropdown_focus != 2) return 8834;
    if (!capturePng(L"screenshots-tv-dropdown.png")) return 8835;
    app.screenshotsAccept();
    if (app.screenshots_.ui.dropdown_open || app.screenshots_.ui.header_focus != -1) return 8836;
    if (app.screenshots_.ui.visible.size() != 1 || app.screenshots_.ui.entryAt(0)->game_name != L"Elden Ring") return 8814;
    // Re-open dropdown and pick Ostatnie (index 0).
    app.screenshotsOpenDropdown(true);
    app.screenshotsKey(VK_UP);
    app.screenshotsKey(VK_UP);
    if (app.screenshots_.ui.dropdown_focus != 0) return 8837;
    app.screenshotsAccept();
    if (app.screenshots_.ui.visible.size() != 2) return 8815;

    // 5. Open lightbox viewer: test pad/keyboard focus on Otwórz folder (0), Usuń (1), Zamknij (2). Steam is a stand-in.
    std::vector<steam_screenshot::Request> to_steam;
    std::atomic<int> steam_answer = static_cast<int>(steam_screenshot::Result::no_steam);
    app.screenshots_.steam_fn = [&](const steam_screenshot::Request& request) { to_steam.push_back(request); return static_cast<steam_screenshot::Result>(steam_answer.load()); };
    app.screenshotsAccept();
    if (!app.screenshots_.ui.viewer_open || app.screenshots_.ui.viewer_focus != -1) return 8816;
    app.screenshotsKey(VK_UP);
    if (app.screenshots_.ui.viewer_focus != 0) return 8838; // Otwórz folder
    app.screenshotsKey(VK_RIGHT);
    if (app.screenshots_.ui.viewer_focus != 1) return 8839; // Usuń
    app.screenshotsKey(VK_RIGHT);
    if (app.screenshots_.ui.viewer_focus != 2) return 8840; // Zamknij (✕)
    app.screenshotsKey(VK_LEFT);
    if (app.screenshots_.ui.viewer_focus != 1) return 8841; // Back on Usuń
    pump(60);
    if (!capturePng(L"screenshots-tv-lightbox.png")) return 8817;
    { // Dodaj do Steam, left of the folder: refused at first, then taken; after that it shows Steam's own.
        using Steam = screenshots_ui::State::Steam;
        auto& ui = app.screenshots_.ui;
        const auto* shown = ui.entryAt(ui.viewer_index);
        app.screenshotsKey(VK_LEFT); app.screenshotsKey(VK_LEFT);
        if (ui.viewer_focus != 3 || !shown || ui.steam_app != shown->app_id || ui.steam != Steam::offered) return 28237;
        const auto idle = [&] { return app.screenshots_.steam_adding.empty(); };
        app.screenshotsAccept();
        if (ui.steam != Steam::adding) return 28238;
        app.screenshotsAccept(); // Only once at a time.
        if (!waitUntil(idle) || ui.steam != Steam::offered || to_steam.size() != 1 || to_steam[0].app != ui.steam_app || to_steam[0].width != 1280 ||
            to_steam[0].file != shown->path || app.notifications_.empty() || app.notifications_.back().kind != NotificationKind::error) return 28239;
        steam_answer = 0;
        app.screenshotsAccept();
        if (!waitUntil(idle) || ui.steam != Steam::added || to_steam.size() != 2) return 28240;
        if (!capturePng(L"screenshots-tv-steam.png")) return 28241;
        app.screenshotsAccept();
        if (to_steam.size() != 2 || app.screenshots_.steam_adding.size() || opened != std::vector<std::wstring>{L"steam://open/screenshots/" + std::to_wstring(ui.steam_app)}) return 28242;
        app.notifications_.clear();
        app.screenshotsKey(VK_NEXT); // The next picture is offered anew, the focus stays on the button.
        if (ui.viewer_focus != 3 || ui.steam != Steam::offered) return 28243;
        app.screenshotsKey(VK_PRIOR);
        if (ui.steam != Steam::added) return 28244;
        app.screenshotsKey(VK_RIGHT); app.screenshotsKey(VK_RIGHT);
        if (ui.viewer_focus != 1) return 28245;
    }

    // 6. Activate focused Usuń button -> animated delete confirmation modal (stacked pills).
    app.screenshots_.remove_fn = [&](const screenshots::Entry& entry, const std::filesystem::path& folder) {
        return screenshots::removeEntry(entry, folder, false);
    };
    app.screenshotsAccept();
    if (!app.screenshots_.ui.confirm_delete || app.screenshots_.ui.confirm_choice != 1) return 8820;
    app.screenshotsKey(VK_UP); // Up from Anuluj (1) to Usuń (0).
    if (app.screenshots_.ui.confirm_choice != 0) return 8842;
    if (!capturePng(L"screenshots-tv-delete.png")) return 8843;
    app.screenshotsAccept(); // Confirm delete.
    if (!waitUntil([&] { return app.screenshots_.ui.all.size() == 1; })) return 8821;

    // 7. Capture a new screenshot via injected capture backend (shortcut path) and verify it lands on top.
    app.screenshots_.capture_fn = [&](const screen_capture::Request&) {
        screen_capture::Result r;
        r.ok = true;
        r.image = shot1;
        return r;
    };
    app.screenshots_.ui.viewer_open = false;
    app.screenshots_.ui.viewer_focus = -1;
    app.captureScreenshot(true);
    if (!waitUntil([&] { return !app.screenshots_.ui.capturing && app.screenshots_.ui.all.size() == 2; })) return 8818;
    if (app.screenshots_.ui.entryAt(0)->game_name != L"Launchme") return 8819;

    // 7b. One taken while the question about another is open: the question stays with its picture.
    app.screenshots_.ui.viewer_open = true;
    app.screenshots_.ui.viewer_index = 1;
    app.screenshots_.ui.confirm_delete = true;
    const auto asked_about = app.screenshots_.ui.selected()->id;
    app.screenshots_.last_capture_at = 0;
    app.captureScreenshot(true);
    if (!waitUntil([&] { return !app.screenshots_.ui.capturing && app.screenshots_.ui.all.size() == 3; })) return 8879;
    if (app.screenshots_.ui.viewer_index != 2 || !app.screenshots_.ui.confirm_delete || app.screenshots_.ui.selected()->id != asked_about) return 8880;
    app.screenshots_.ui.confirm_delete = false;
    app.screenshots_.ui.viewer_index = 0; // The new one goes again; one deleted during a scan does not come back with it.
    app.refreshScreenshots();
    app.deleteSelectedScreenshot();
    if (!waitUntil([&] { return !app.screenshots_.scan_busy && app.screenshots_.ui.all.size() == 2; })) return 8881;
    app.screenshots_.ui.viewer_open = false;

    // 7c. A clip among the pictures: its tile has one of its own pictures and its length, the viewer plays it, and the
    // grid can show the clips alone.
    const auto addClip = [&] {
        const auto recorded = temp_dir / L"recorded.mp4";
        if (const char* own = std::getenv("LAUNCHME_UI_CLIP")) std::filesystem::copy_file(own, recorded);
        else std::ofstream(recorded, std::ios::binary).write(reinterpret_cast<const char*>(clip_fixture), sizeof(clip_fixture));
        return screenshots::adoptClip(temp_dir, {gameKey(g2), g2.app_id, 0, g2.name, g2.source}, recorded, 1990000000ULL);
    };
    if (app.screenshots_.ui.clips) return 28201; // None yet: nothing to choose from.
    const auto clip = addClip();
    if (!clip || !clip->video || std::filesystem::exists(temp_dir / L"recorded.mp4")) return 28202;
    app.screenshots_.ui.header_focus = -1;
    app.refreshScreenshots();
    if (!waitUntil([&] { return !app.screenshots_.scan_busy && app.screenshots_.ui.all.size() == 3; })) return 28203;
    if (!app.screenshots_.ui.clips || !app.screenshots_.ui.entryAt(0)->video) return 28204;
    if (!waitUntil([&] { app.paint(); return app.screenshots_.ui.all[0].seconds > 0 && app.renderer_.screenshotThumbnailSize(0).width > 0; }, 8000)) return 28205;
    if (!capturePng(L"screenshots-tv-clips.png")) return 28206;
    app.screenshots_.ui.focus = 0;
    app.screenshotsKey(VK_UP);
    app.screenshotsKey(VK_LEFT);
    if (app.screenshots_.ui.header_focus != -3) return 28207;
    app.screenshotsAccept(); // Zrzuty.
    if (app.screenshots_.ui.visible.size() != 2 || app.screenshots_.ui.entryAt(0)->video) return 28208;
    app.screenshotsAccept(); // Klipy.
    if (app.screenshots_.ui.visible.size() != 1 || app.screenshots_.ui.groups.size() != 1 || !app.screenshots_.ui.entryAt(0)->video) return 28209;
    if (!capturePng(L"screenshots-tv-clips-only.png")) return 28210;
    app.screenshotsKey(VK_DOWN);
    app.screenshotsAccept();
    if (!waitUntil([&] { app.tickScreenshots(0.03f); return app.screenshots_.ui.clip_playing && !app.screenshots_.clip_frame.empty(); }, 8000)) return 28211;
    if (!capturePng(L"screenshots-tv-clip.png")) return 28212;
    app.screenshotsAccept(); // Held.
    app.tickScreenshots(0.03f);
    if (!app.screenshots_.ui.clip_paused || !app.screenshots_.player.paused() || app.screenshots_.ui.viewer_focus != -1) return 28213;
    if (!capturePng(L"screenshots-tv-clip-held.png")) return 28214;
    app.screenshotsBack();
    app.tickScreenshots(0.03f);
    if (app.screenshots_.player.active() || app.screenshots_.ui.clip_playing) return 28215;
    app.screenshots_.ui.focus = 0;
    app.screenshotsAccept(); app.tickScreenshots(0.03f);
    app.screenshotsOpenConfirm();
    app.deleteSelectedScreenshot();
    if (!waitUntil([&] { return app.screenshots_.ui.all.size() == 2; }) || app.screenshots_.player.active() || std::filesystem::exists(clip->path)) return 28216;
    if (app.screenshots_.ui.clips || app.screenshots_.ui.show != screenshots_ui::Show::all || app.screenshots_.ui.visible.size() != 2) return 28217;
    app.screenshots_.ui.viewer_open = false;

    // 8. Close TV gallery, switch to Desktop mode, open via sidebar, capture grid + dropdown PNGs.
    app.screenshotsBack();
    if (app.screenshotsOpen()) return 8822;
    app.setDesktopMode(true);
    const int side_idx = app.desktopEntryIndex("screenshots");
    if (side_idx < 0) return 8823;
    app.desktopPickEntry(app.desktop_entries_[static_cast<size_t>(side_idx)], false);
    if (!app.screenshotsOpen() || !app.desktopSheet()) return 8824;
    if (!waitUntil([&] { return !app.screenshots_.ui.loading && app.screenshots_.ui.visible.size() == 2; })) return 8825;
    // Simulate a Steam screenshot that also has a tiny 200x112 thumbnail alongside the 1280x720 image:
    // the gallery must decode from the full screenshot (height >= 320), never Steam's blurry 200x112 preview.
    app.screenshots_.ui.all[0].thumbnail = low_thumb_path;
    app.syncScreenshotThumbnails(true);
    if (!waitUntil([&] { app.paint(); return app.renderer_.screenshotThumbnailSize(0).width > 0; })) return 8852;
    if (app.renderer_.screenshotThumbnailSize(0).height < 300) return 8853;
    if (!capturePng(L"screenshots-desktop-grid.png")) return 8826;
    {   // Clips in the window.
        const auto again = addClip();
        app.refreshScreenshots();
        if (!again || !waitUntil([&] { app.paint(); return !app.screenshots_.scan_busy && app.screenshots_.ui.all.size() == 3 && app.screenshots_.ui.all[0].seconds > 0; }, 8000)) return 28218;
        if (!capturePng(L"screenshots-desktop-clips.png")) return 28219;
        app.desktopScreenshotsHit({desktop_ui::SheetHit::Kind::action, -42});
        if (app.screenshots_.ui.visible.size() != 1) return 28220;
        app.desktopScreenshotsHit({desktop_ui::SheetHit::Kind::row, 0});
        if (!waitUntil([&] { app.tickScreenshots(0.03f); return app.screenshots_.ui.clip_playing; }) || (app.desktopScreenshotsHit({desktop_ui::SheetHit::Kind::action, -15}), !app.screenshots_.ui.clip_paused)) return 28221;
        if (!capturePng(L"screenshots-desktop-clip.png")) return 28222;
        app.deleteSelectedScreenshot();
        if (!waitUntil([&] { return app.screenshots_.ui.all.size() == 2; })) return 28223;
        app.screenshots_.ui.viewer_open = false;
        app.syncScreenshotThumbnails(true);
    }
    // The viewer over the sheet, its buttons by keyboard, and the question before a file goes.
    app.screenshots_.ui.header_focus = -1;
    app.screenshotsAccept();
    if (!app.screenshots_.ui.viewer_open) return 8854;
    app.screenshotsKey(VK_UP);
    if (app.screenshots_.ui.viewer_focus != 0 || !capturePng(L"screenshots-desktop-viewer.png")) return 8855;
    if (app.screenshots_.ui.steam_app) return 28246; // The launcher's own picture is no game's.
    app.screenshotsKey(VK_NEXT);
    app.screenshotsKey(VK_LEFT);
    if (app.screenshots_.ui.viewer_focus != 3 || !capturePng(L"screenshots-desktop-steam.png")) return 28247;
    app.desktopScreenshotsHit({desktop_ui::SheetHit::Kind::action, -16});
    if (app.screenshots_.steam_adding.empty() && app.screenshots_.ui.steam != screenshots_ui::State::Steam::added) return 28248;
    if (!waitUntil([&] { return app.screenshots_.steam_adding.empty(); })) return 28249;
    app.screenshotsKey(VK_PRIOR); // Back on the launcher's own: the focus goes to the folder.
    if (app.screenshots_.ui.viewer_focus != 0) return 28250;
    app.screenshotsKey(VK_RIGHT);
    app.screenshotsAccept();
    if (!app.screenshots_.ui.confirm_delete || !capturePng(L"screenshots-desktop-delete.png")) return 8856;
    app.screenshotsBack();
    app.screenshotsBack();
    if (app.screenshots_.ui.viewer_open || app.screenshots_.ui.confirm_delete || app.screenshots_.ui.all.size() != 2) return 8857;
    app.desktopScreenshotsHit({desktop_ui::SheetHit::Kind::nav, 0});
    if (!app.screenshots_.ui.dropdown_open) return 8844;
    if (!capturePng(L"screenshots-desktop-dropdown.png")) return 8845;
    app.desktopScreenshotsHit({desktop_ui::SheetHit::Kind::badge, 1});
    if (app.screenshots_.ui.dropdown_open || app.screenshots_.ui.visible.size() != 1) return 8846;

    // 8b. Hundreds of screenshots: wherever the list is scrolled to, the tiles on the screen get their pictures, in the
    // window and in TV mode (its wheel leaves the focus behind), and those far away are let go.
    std::vector<screenshots::Entry> many;
    for (int i = 0; i < 400; ++i) {
        auto entry = app.screenshots_.ui.all.back();
        entry.id += "#" + std::to_string(i); entry.captured_at -= static_cast<uint64_t>(i);
        many.push_back(std::move(entry));
    }
    const auto shownLoaded = [&] {
        app.paint();
        const auto [first, last] = app.renderer_.screenshotsShown();
        if (last < first) return false;
        for (int i = first; i <= last; ++i) if (!app.renderer_.screenshotThumbnailSize(static_cast<size_t>(i)).width) return false;
        return true;
    };
    const auto loadedCount = [&] {
        int loaded = 0;
        for (size_t i = 0; i < many.size(); ++i) if (app.renderer_.screenshotThumbnailSize(i).width) ++loaded;
        return loaded;
    };
    for (const bool tv : {false, true}) {
        app.closeScreenshots();
        app.setDesktopMode(!tv);
        app.openScreenshots();
        if (!waitUntil([&] { return !app.screenshots_.ui.loading; })) return 8858;
        app.screenshots_.ui.all = many;
        app.screenshotsSetFilter({});
        if (app.screenshots_.ui.visible.size() != many.size() || !waitUntil(shownLoaded)) return 8859;
        for (const float part : {0.5f, 0.98f, 0.1f}) {
            if (tv) {
                const auto view = app.renderer_.viewport();
                app.screenshots_.ui.scroll = app.screenshots_.ui.scroll_target = screenshots_ui::Layout{view.width, view.height}.maxScroll(static_cast<int>(many.size())) * part;
            } else app.desktop_sheet_scroll_ = app.desktop_sheet_scroll_target_ = app.renderer_.desktopSheetHeight() * part;
            app.paint();
            if (app.renderer_.screenshotsShown().first < 10) return 8860;
            if (!waitUntil(shownLoaded)) { std::cerr << "tiles " << app.renderer_.screenshotsShown().first << " to " << app.renderer_.screenshotsShown().second << " stay empty\n"; return 8861; }
        }
        if (!waitUntil([&] { return app.screenshots_.thumbs_reading == 0; }) || loadedCount() > 160) { std::cerr << loadedCount() << " pictures kept\n"; return 8862; }
    }
    app.closeScreenshots();
    app.setDesktopMode(true);

    // Settings > Zrzuty ekranu > Dodatkowe foldery: Minecraft's own offered once, another added, both in the gallery.
    {
        using Id = settings_ui::Id;
        const auto minecraft = temp_dir.parent_path() / (temp_dir.filename().wstring() + L"-extra") / L".minecraft" / L"screenshots";
        const auto videos = minecraft.parent_path().parent_path() / L"Recordings";
        struct Extra { std::filesystem::path root; ~Extra() { std::error_code ec; std::filesystem::remove_all(root, ec); } } extra{videos.parent_path()};
        std::filesystem::create_directories(minecraft); std::filesystem::create_directories(videos);
        std::error_code copied;
        for (const auto& shot : screenshots::scanOwnFolder(temp_dir, {})) {
            std::filesystem::copy_file(shot.path, minecraft / L"2026-12-23_12.30.11.png", copied); copied.clear();
            std::filesystem::copy_file(shot.path, videos / L"clip.png", copied);
            break;
        }
        app.screenshots_.minecraft_fn = [minecraft] { return minecraft; };
        app.openSettings();
        app.settings_state_.selectCategory(static_cast<int>(settings_ui::Category::media));
        app.openSettingsPage(settings_ui::Page::screenshots);
        const auto press = [&](Id id) {
            for (int i = 0; i < static_cast<int>(app.settings_rows_.size()); ++i)
                if (app.settings_rows_[static_cast<size_t>(i)].id == id) { app.settings_state_.selected[app.settings_state_.category] = i; app.settingsActivate(); return true; }
            return false;
        };
        if (findRow(Id::screenshots_extra) >= 0 || !press(Id::screenshots_extra_minecraft)) return 8870;
        if (app.settings_.screenshots_extra != std::vector<std::filesystem::path>{minecraft} || findRow(Id::screenshots_extra_minecraft) >= 0) return 8871;
        const int added = findRow(Id::screenshots_extra);
        if (added < 0 || app.settings_rows_[static_cast<size_t>(added)].title != L"Minecraft") return 8872;
        app.addScreenshotFolder(videos); app.addScreenshotFolder(videos); // The second time refused.
        if (app.settings_.screenshots_extra.size() != 2) return 8873;
        app.notifications_.clear();
        if (!capturePng(L"screenshots-extra-settings-desktop.png")) return 8874;
        while (app.settingsOpen()) app.back();
        const auto before = app.screenshots_.ui.all.size();
        app.openScreenshots();
        if (!waitUntil([&] { return !app.screenshots_.scan_busy; })) return 8875;
        const auto& all = app.screenshots_.ui.all;
        const auto from = [&](const wchar_t* name) { return std::count_if(all.begin(), all.end(), [&](const auto& e) { return e.source == screenshots::Source::folder && e.game_name == name; }); };
        if (from(L"Minecraft") != 1 || from(L"Recordings") != 1) { std::cerr << before << " then " << all.size() << '\n'; return 8876; }
        if (!waitUntil(shownLoaded) || !capturePng(L"screenshots-extra-desktop.png")) return 8877;
        app.closeScreenshots();
        app.openSettings();
        app.settings_state_.selectCategory(static_cast<int>(settings_ui::Category::media));
        app.openSettingsPage(settings_ui::Page::screenshots);
        if (!press(Id::screenshots_extra) || !press(Id::screenshots_extra) || app.settings_.screenshots_extra != std::vector<std::filesystem::path>{videos} || !std::filesystem::exists(minecraft / L"2026-12-23_12.30.11.png") ||
            findRow(Id::screenshots_extra_minecraft) < 0) return 8878; // Out of the gallery, still on the disk, offered again.
        while (app.settingsOpen()) app.back();
    }

    // 9. Custom keyboard shortcut recording in Settings.
    app.openSettings();
    app.screenshots_.record_mode = ScreenshotsState::RecordMode::keyboard;
    if (!app.screenshotsRecordKey(VK_F9)) return 8827;
    if (app.settings_.screenshot_custom_vk != VK_F9 || app.screenshots_.record_mode != ScreenshotsState::RecordMode::none) return 8828;
    app.screenshots_.record_mode = ScreenshotsState::RecordMode::keyboard; // The Enter that began it repeats; a letter alone would write nowhere.
    if (!app.screenshotsRecordKey(VK_RETURN, true) || !app.screenshotsRecordKey('A') || app.settings_.screenshot_custom_vk != VK_F9 ||
        app.screenshots_.record_mode != ScreenshotsState::RecordMode::keyboard) return 8882;
    app.screenshots_.record_mode = ScreenshotsState::RecordMode::none;

    // 10. On the pad: the A that began it is not the shortcut, nor is one of the menus' buttons alone, and B calls it off.
    {
        PadReading pad{true, L"record-fixture"};
        uint32_t buttons = 0; bool lt = false;
        const auto hold = [&](uint16_t held) { pad.buttons = held; app.pollScreenshotPad(pad); };
        const auto begin = [&] {
            app.screenshots_.record_mode = ScreenshotsState::RecordMode::pad; app.screenshots_.pad_record_ready = false;
            app.screenshots_.pad_record_started = 0; app.screenshots_.pad_record_buttons = 0;
            hold(XINPUT_GAMEPAD_A); Sleep(420); hold(XINPUT_GAMEPAD_A); hold(0);
        };
        app.settings_.screenshot_custom_pad = XINPUT_GAMEPAD_A; // As older versions left it.
        if (app.screenshotPadBinding(buttons, lt) && buttons == XINPUT_GAMEPAD_A) return 8883;
        app.settings_.screenshot_custom_pad = 0;
        begin();
        if (app.settings_.screenshot_custom_pad || app.screenshots_.record_mode != ScreenshotsState::RecordMode::pad) return 8884;
        hold(XINPUT_GAMEPAD_X); hold(0);
        if (app.settings_.screenshot_custom_pad || app.screenshots_.record_mode != ScreenshotsState::RecordMode::pad) return 8885;
        hold(XINPUT_GAMEPAD_BACK); hold(XINPUT_GAMEPAD_BACK | XINPUT_GAMEPAD_X); hold(0);
        if (app.settings_.screenshot_custom_pad != (XINPUT_GAMEPAD_BACK | XINPUT_GAMEPAD_X) || app.screenshots_.record_mode != ScreenshotsState::RecordMode::none) return 8886;
        begin(); hold(XINPUT_GAMEPAD_B); hold(0);
        if (app.screenshots_.record_mode != ScreenshotsState::RecordMode::none || app.settings_.screenshot_custom_pad != (XINPUT_GAMEPAD_BACK | XINPUT_GAMEPAD_X)) return 8887;

        // 11. Clips: off until asked for; then the game in play is recorded, a tap of the shortcut is still a screenshot
        // and holding it saves the clip. The recorder goes with the game.
        struct FakeRecorder final : clip_recorder::Recorder {
            clip_recorder::State now = clip_recorder::State::starting;
            int saves = 0;
            clip_recorder::State state() const override { return now; }
            std::optional<std::filesystem::path> save(const std::filesystem::path& folder) override {
                ++saves;
                const auto file = folder / L".launchme-clip-test.mp4";
                std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(clip_fixture), sizeof(clip_fixture));
                return file;
            }
        };
        const auto recorder = std::make_shared<FakeRecorder>();
        int starts = 0;
        app.clips_.support = clip_recorder::Support::ready; app.clips_.asked = true;
        app.clips_.start_fn = [&, kept = recorder](const clip_recorder::Target&) { ++starts; return kept; };
        GameOverlayMonitor::Snapshot playing;
        playing.target = GameWindow{app.hwnd_, {}, gameKey(g1)};
        app.overlay_backend_.read = [&] { return playing; };
        const auto look = [&] { app.clips_.next = 0; app.tickClips(); };
        look();
        if (starts || app.clips_.recorder) return 28224;
        app.setDesktopMode(false); app.openSettings();
        app.settings_state_.selectCategory(static_cast<int>(settings_ui::Category::media));
        app.openSettingsPage(settings_ui::Page::screenshots);
        const auto toggle = std::find_if(app.settings_rows_.begin(), app.settings_rows_.end(), [](const auto& row) { return row.id == settings_ui::Id::clips; });
        if (toggle == app.settings_rows_.end() || toggle->checked || toggle->locked) return 28225;
        app.settingsToggle(settings_ui::Row(*toggle));
        if (!app.revealSetting(settings_ui::Id::clips)) return 28236;
        if (!app.settings_.clips || !capturePng(L"settings-clips.png")) return 28226;
        while (app.settingsOpen()) app.back();
        look();
        if (starts != 1 || !app.clips_.recorder || app.clipReady()) return 28227;
        recorder->now = clip_recorder::State::recording;
        look();
        if (starts != 1 || !app.clipReady()) return 28228;
        const auto pictures = app.screenshots_.ui.all.size();
        constexpr uint16_t chord = XINPUT_GAMEPAD_BACK | XINPUT_GAMEPAD_X;
        app.screenshots_.last_capture_at = 0;
        hold(chord);
        if (app.screenshots_.ui.capturing || !app.clips_.held) return 28229; // It may become a clip.
        hold(0);
        if (!waitUntil([&] { return !app.screenshots_.ui.capturing && app.screenshots_.ui.all.size() == pictures + 1; }) || recorder->saves || app.screenshots_.ui.all[0].video) return 28230;
        hold(chord); Sleep(760); app.tickClips(); hold(chord); hold(0);
        if (!waitUntil([&] { return !app.clips_.saving && app.screenshots_.ui.all.size() == pictures + 2; }) || recorder->saves != 1) return 28231;
        if (!app.screenshots_.ui.all[0].video || app.screenshots_.ui.all[0].game_key != gameKey(g1) || app.screenshots_.ui.capturing) return 28232;
        recorder->now = clip_recorder::State::failed; // Told once, and not begun again in the same game.
        look(); look();
        if (starts != 1 || !app.clips_.told || app.clipReady()) return 28233;
        recorder->now = clip_recorder::State::recording;
        playing.target.reset();
        look();
        if (!app.clips_.recorder) return 28234; // Another window of it may come.
        app.clips_.seen -= 20'000;
        look();
        if (app.clips_.recorder || app.clipReady()) return 28235;
        app.overlay_backend_.read = {};
        app.settings_.clips = false;
    }

    return 0;
}
