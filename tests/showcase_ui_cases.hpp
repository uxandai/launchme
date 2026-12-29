#pragma once
// Gablota's options (src/app/showcase.cpp, console_pack.cpp): laid across, the plain ground, the order by date, the
// consoles in 3D, and the hints' looks on it. LAUNCHME_CONSOLE_MODELS: the real pack's unpacked files, for screenshots;
// a cube stands for every console without it.
int LauncherUiTest::showcaseOptions(HWND window) {
    using Ground = AppSettings::ShowcaseGround;
    using Colour = AppSettings::ShowcaseColour;
    using Order = AppSettings::ShowcaseOrder;
    Launcher app; app.hwnd_ = window; app.execute_ = fakeExecute;
    app.settings_.launch_animation = false; app.settings_.glance = app.settings_.companion = false; app.settings_.screen_transitions = false;
    app.settings_.home_layout = AppSettings::HomeLayout::showcase; app.settings_.show_uninstalled = true;
    if (!app.renderer_.initialize(window)) return 34000;
    wchar_t folder[4096]{}, from[4096]{};
    const auto count = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096);
    const bool real = GetEnvironmentVariableW(L"LAUNCHME_CONSOLE_MODELS", from, 4096) > 0;
    const auto pump = [&] {
        MSG message{};
        while (PeekMessageW(&message, window, 0, 0, PM_REMOVE)) {
            if (message.message == remote_message) app.onRemote(std::unique_ptr<RemoteMessage>(reinterpret_cast<RemoteMessage*>(message.lParam)));
            else DispatchMessageW(&message);
        }
    };
    const auto settle = [&] {
        for (int i = 0; i < 40; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); pump(); }
        for (int i = 0; i < 300 && !app.console_pack_.reading.empty(); ++i) { Sleep(5); pump(); }
        app.detail_ = 1;
    };
    const auto capture = [&](const wchar_t* name) {
        app.notifications_.clear(); settle(); app.paint(); app.paint();
        if (!count || count >= 4096) return SUCCEEDED(app.renderer_.draw_result_for_test);
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); app.paint(); }) && SUCCEEDED(app.renderer_.draw_result_for_test);
    };
    auto library = std::make_unique<LibraryMessage>(); library->account = 1;
    const std::pair<const wchar_t*, int> titles[] = {{L"Hades", 20200917}, {L"Portal 2", 20110418}, {L"Celeste", 20180125}, {L"Wiedźmin 3: Dziki Gon", 20150518}, {L"Zapomniana gra", 0}, {L"Terraria", 20110516}, {L"Baldur's Gate 3", 20230803}};
    std::vector<uint32_t> ids;
    for (uint32_t i = 0; i < std::size(titles); ++i) {
        Game game{9100 + i, titles[i].first}; game.installed = true; game.last_played = 1000 - i; ids.push_back(game.app_id);
        library->games.push_back(std::move(game));
    }
    library->collections.push_back(SteamCollection{L"Oś czasu", ids, "line"});
    app.onLibrary(std::move(library));
    for (const auto* name : {L"PS2", L"Game Boy", L"GameCube", L"N64", L"Game Boy Color", L"PS1", L"Mega Drive"}) {
        Game game; game.kind = GameKind::nonsteam; game.source = GameSource::custom; game.platform = name; game.name = std::wstring(L"Gra na ") + name;
        game.source_id = "custom:" + text_encoding::utf8Lenient(name); game.installed = true; game.rom = std::filesystem::path(L"C:/roms") / (std::wstring(name) + L".rom");
        app.custom_library_.push_back(std::move(game));
    }
    const auto rows = [&](const char* id) {
        app.buildShelves();
        for (const auto& game : app.installed_library_)
            for (const auto& [title, date] : titles) if (date && game.name.get() == title) app.showcase_dates_[gameKey(game)] = date;
        app.showcaseOrderRows(false);
        for (size_t i = 0; i < app.categories_.size(); ++i) if (app.categories_[i].id == id) { app.showCategory(i); return true; }
        return false;
    };
    const auto name = [&](size_t i) { return std::wstring(app.cards_[i].game.name.get()); };

    // By date: the oldest first, the undated one last either way round.
    app.settings_.showcase_order = Order::oldest;
    std::string line;
    app.buildShelves();
    for (const auto& category : app.categories_) if (category.title == L"Oś czasu") line = category.id;
    if (line.empty() || !rows(line.c_str()) || name(0) != L"Portal 2" || name(1) != L"Terraria" || app.cards_.size() != 7 || name(6) != L"Zapomniana gra") return 34001;
    app.settings_.showcase_order = Order::newest;
    if (!rows(line.c_str()) || name(0) != L"Baldur's Gate 3" || name(6) != L"Zapomniana gra") return 34002;
    if (!rows("recent") || name(0) != L"Baldur's Gate 3") return 34056; // Ostatnio grane too, and then it is not called that.
    if (app.categories_[app.category_].title != tr(L"Według daty premiery") || app.category_titles_.front() != tr(L"Według daty premiery")) return 34067;
    app.settings_.showcase_order = Order::usual;
    if (!rows("recent") || app.categories_[app.category_].title != tr(L"Ostatnio grane") || app.category_titles_.front() != tr(L"Ostatnie")) return 34068;
    app.settings_.showcase_order = Order::oldest;

    // Across: Left and Right change the game, Down goes to "…".
    app.settings_.showcase_across = true; app.settings_.showcase_ground = Ground::solid;
    rows(line.c_str()); settle();
    app.navigate(1, true); app.navigate(1, true); settle();
    if (app.selected_ != 2 || app.showcaseAction() != 0) return 34003;
    app.changeCategory(1);
    if (app.showcaseAction() != 1 || app.selected_ != 2) return 34004;
    app.changeCategory(-1);
    if (app.showcaseAction() != 0 || app.quick_open_) return 34005;
    if (!capture(L"showcase-across-museum.png")) return 34006;
    if (app.renderer_.showcaseRowAt(app.renderer_.viewport().width * 0.5f, showcase_layout::Layout{app.renderer_.viewport().width, app.renderer_.viewport().height, true}.line() - 30) != 2) return 34007;
    for (const auto& [colour, file] : {std::pair{Colour::navy, L"showcase-across-navy.png"}, std::pair{Colour::sand, L"showcase-across-sand.png"}, std::pair{Colour::box, L"showcase-across-box.png"}}) {
        app.settings_.showcase_colour = colour;
        if (!capture(file)) return 34008;
    }
    app.settings_.showcase_ground = Ground::night;
    if (!capture(L"showcase-across-night.png")) return 34009;
    app.settings_.showcase_ground = Ground::solid; app.settings_.showcase_colour = Colour::museum; app.settings_.showcase_across = false;
    rows(line.c_str()); app.focusCard(2);
    if (!capture(L"showcase-solid-museum.png")) return 34010;

    // Discs as large as they are beside their boxes, both ways of the layout.
    if (rows("recent")) {
        const auto kept = app.cards_;
        for (const bool across : {false, true}) {
            app.settings_.showcase_across = across;
            for (const auto* platform : {L"PS1", L"PS2", L"PS4", L"GameCube", L"N64"}) {
                auto& game = app.cards_[0].game;
                game = Game{}; game.kind = GameKind::nonsteam; game.source = GameSource::custom; game.platform = platform; game.name = std::wstring(L"Gra na ") + platform;
                game.source_id = "custom:disc-" + text_encoding::utf8Lenient(platform); game.installed = true; game.rom = L"C:/roms/x.iso";
                app.focusCard(0);
                app.renderer_.gpuCaptureForTest(true);
                if (!capture((std::wstring(across ? L"showcase-disc-across-" : L"showcase-disc-") + platform + L".png").c_str())) return 34057;
                app.renderer_.gpuCaptureForTest(false);
            }
        }
        app.cards_ = kept; app.settings_.showcase_across = false;
        // A game whose scan is on its way: its box waits for it, no longer than it must, then comes in whole.
        {
            auto& box = app.big_box_;
            const bool moving = std::exchange(app.settings_.screen_transitions, true);
            app.focusCard(1); settle();
            box.shown = 0; box.waiting = true; box.seen = 0; app.case_scans_done_.clear();
            const float yaw = box.yaw;
            if (!app.tickBigBox(0.05f) || !box.waiting || box.seen != 0 || box.yaw != yaw) return 34060;
            app.case_scans_done_ = box.key; // Nobody scanned it.
            app.tickBigBox(0.05f);
            if (box.waiting || box.seen <= 0 || box.seen >= 1 || box.medium != 0) return 34061;
            app.detail_ = 0.5f; app.tickBigBox(0.3f);
            if (box.seen != 1 || box.medium != 0) return 34062; // The box shows through still: nothing behind it yet.
            app.detail_ = 1; app.tickBigBox(0.05f);
            if (box.medium <= 0 || box.medium >= 1) return 34069;
            app.tickBigBox(0.3f);
            if (box.medium != 1) return 34070;
            box.shown = 0; box.waiting = true; box.seen = 0; app.case_scans_done_.clear();
            for (int i = 0; i < 20 && box.waiting; ++i) app.tickBigBox(0.05f);
            if (box.waiting || box.shown > big_box::scan_wait + 0.06f) return 34063;
            // One seen before, or read ahead: with its box from the first moment. The shelf lets go of the oldest.
            const auto id = app.caseArtId(app.cards_[1].game);
            if (app.caseArtReady(app.cards_[1].game)) return 34064;
            app.case_art_.put(id, {});
            if (!app.caseArtReady(app.cards_[1].game)) return 34064;
            CaseArtShelf shelf;
            CaseArt large; large.front = shareImage(std::vector<uint8_t>(CaseArtShelf::max_bytes / 2 - 1));
            shelf.put("a", large); shelf.put("b", large);
            if (!shelf.find("a")) return 34065;
            shelf.put("c", large);
            if (!shelf.contains("a") || shelf.contains("b") || !shelf.contains("c")) return 34065;
            app.forgetCaseArt();
            if (app.caseArtReady(app.cards_[1].game)) return 34066;
            app.settings_.screen_transitions = moving;
            settle();
        }
        // Laid across, Left and Right change the game: with a pad the way to the menu is said beside "…"; Down reaches it too.
        app.settings_.showcase_across = true;
        app.settings_.input_hints = true; app.pad_input_ = app.pad_connected_ = true;
        app.focusCard(1);
        { ViewContext context; app.showcaseContext(context); if (!context.showcase_hold) return 34058; }
        if (!capture(L"showcase-across-hold.png")) return 34051;
        app.settings_.showcase_ground = Ground::night;
        if (!capture(L"showcase-across-hold-dark.png")) return 34051;
        app.settings_.showcase_ground = Ground::solid;
        app.showcaseVertical(1);
        if (app.showcaseAction() != 1) return 34052;
        app.showcaseVertical(-1);
        app.settings_.showcase_across = false;
        { ViewContext context; app.showcaseContext(context); if (context.showcase_hold) return 34059; }
    }
    // The line of years beside the names: one console's games begin with its own date, the newest first end with it.
    app.settings_.showcase_timeline = true;
    if (!capture(L"showcase-timeline.png")) return 34041;
    if (app.showcaseOrigin().second) return 34042; // Games of no console.
    const auto mixed = app.cards_;
    for (auto& card : app.cards_) card.game.platform = L"PS2";
    app.focusCard(0);
    if (app.showcaseOrigin() != std::pair{std::wstring(L"PS2"), 20000304} || !capture(L"showcase-timeline-console.png")) return 34043;
    app.settings_.showcase_ground = Ground::night; app.settings_.showcase_order = Order::newest;
    app.focusCard(app.cards_.size() - 1);
    if (!capture(L"showcase-timeline-newest.png")) return 34044;
    app.settings_.showcase_across = true;
    if (!capture(L"showcase-timeline-across.png")) return 34045;
    app.settings_.showcase_across = false; app.settings_.showcase_ground = Ground::solid; app.settings_.showcase_order = Order::oldest;
    app.cards_ = mixed; app.focusCard(2);
    app.settings_.showcase_timeline = false;

    // The consoles: logos without the pack, then the models; GameCube has a photograph, which does not turn.
    const auto root = userConfigDirectory() / L"console-fixture";
    app.companion_assets_.root = root; app.console_pack_.present = -1;
    if (!rows("emulation")) return 34011;
    if (name(0) != L"Mega Drive" && name(0) != L"Game Boy") return 34012; // 1988, 1989.
    if (app.consolePackPresent() || !app.showcaseConsole().empty() || app.bigBoxReachable()) return 34013;
    if (!capture(L"showcase-console-logo.png")) return 34014;
    std::filesystem::create_directories(root / L"consoles");
    std::string cube("LMCM"); // One material, a cube's eight corners, twelve triangles.
    const auto put = [&](auto value) { cube.append(reinterpret_cast<const char*>(&value), sizeof value); };
    put(console_model::version); put(uint32_t{1}); put(uint32_t{8}); put(uint32_t{36});
    put(uint16_t{30000}); put(uint16_t{30000}); put(uint16_t{34000}); put(uint8_t{120}); put(uint8_t{0});
    for (int i = 0; i < 8; ++i) {
        for (const int bit : {1, 2, 4}) put(static_cast<int16_t>(i & bit ? 18000 : -18000));
        for (const int bit : {1, 2}) put(static_cast<int16_t>((i & 4 ? 10922 : 21845) * (i & bit ? 1 : -1))); // Towards its corner, folded.
        put(uint8_t{255}); put(uint8_t{0});
    }
    int last = 0;
    for (const int corner : {0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5}) {
        const int step = corner - last; last = corner;
        put(static_cast<uint8_t>(step < 0 ? -step * 2 - 1 : step * 2));
    }
    if (!console_model::parse({reinterpret_cast<const uint8_t*>(cube.data()), cube.size()}) || console_model::parse({reinterpret_cast<const uint8_t*>(cube.data()), cube.size() - 1})) return 34015;
    // With textures: the place on them after each vertex, their number after the counts; one it has not is damage.
    std::string pictured = cube.substr(0, 4);
    const auto word3 = [&](auto value) { pictured.append(reinterpret_cast<const char*>(&value), sizeof value); };
    word3(console_model::textured_version); pictured += cube.substr(8, 12); word3(uint32_t{0}); pictured += cube.substr(20, 8); word3(uint16_t{0});
    for (size_t i = 0; i < 8; ++i) { pictured += cube.substr(28 + i * 12, 12); word3(int16_t{8192}); word3(int16_t{-4096}); }
    pictured += cube.substr(28 + 8 * 12);
    const auto readBack = [&] { return console_model::parse({reinterpret_cast<const uint8_t*>(pictured.data()), pictured.size()}); };
    if (const auto model = readBack(); !model || model->vertices[3].u != 1 || model->vertices[3].v != -0.5f || model->indices.size() != 36 || !console_model::decodeTextures(*model)) return 34049;
    pictured[32] = 1;
    if (readBack()) return 34050;
    std::string dot("BM"); // One red pixel.
    const auto word = [&](auto value) { dot.append(reinterpret_cast<const char*>(&value), sizeof value); };
    for (const uint32_t value : {58u, 0u, 54u, 40u, 1u, 1u, 0x00180001u, 0u, 4u, 0u, 0u, 0u, 0u, 0x00FF0000u}) word(value);
    for (const auto& one : console_models::all) if (!one.model.empty()) {
        const bool photo = one.model == "gamecube";
        const auto file = root / L"consoles" / (std::string(one.model) + (photo ? ".webp" : ".lmc"));
        std::error_code ec;
        if (!real || !std::filesystem::copy_file(std::filesystem::path(from) / file.filename(), file, std::filesystem::copy_options::overwrite_existing, ec)) std::ofstream(file, std::ios::binary) << (photo ? dot : cube);
    }
    std::ofstream(root / L"consoles" / L"version.txt") << "3\n";
    std::ofstream(root / L"installed.txt") << "consoles=" << std::string(64, 'a') << "\n";
    app.console_pack_.present = -1;
    if (app.consolePackPresent()) return 34046; // An older pack: downloaded again.
    std::ofstream(root / L"consoles" / L"version.txt") << "3.1\n";
    app.console_pack_.present = -1;
    settle();
    if (!app.consolePackPresent() || app.showcaseConsole().empty() || !app.bigBoxReachable()) return 34016;
    if (!app.console_pack_.models[std::string(app.showcaseConsole())]) return 34017;
    app.renderer_.gpuCaptureForTest(true); // The models are Direct3D's.
    size_t shots = 0;
    for (const bool across : {false, true}) {
        app.settings_.showcase_across = across;
        for (size_t i = 0; i < app.cards_.size(); ++i) {
            app.focusCard(i);
            const bool model = app.cards_[i].game.platform != L"GameCube";
            settle();
            if (app.showcaseConsole().empty() || app.showcaseConsoleTurns() != model || app.bigBoxReachable() != model) return 34018;
            if (!capture((std::wstring(across ? L"showcase-console-across-" : L"showcase-console-") + std::to_wstring(i) + L".png").c_str())) return 34019;
            ++shots;
        }
    }
    if (shots != 14) return 34020;
    app.settings_.input_hints = false; app.pad_input_ = app.pad_connected_ = false;
    app.settings_.showcase_across = true;
    // The logo waits for the console and its shaders, which a worker makes; the frames after it are then short.
    app.focusCard(0);
    app.console_pack_.models.clear();
    if (!app.showcaseDue()) return 34053;
    app.prepareSolids();
    for (int i = 0; i < 1000 && !app.solids_ready_->load(); ++i) Sleep(5);
    settle();
    if (app.showcaseDue()) return 34054;
    app.renderer_.discardTargetForTest();
    for (int i = 0; i < 6; ++i) {
        app.boot_logo_seconds_ = i < 2 ? 1.0f : boot_logo::opens + 0.034f * static_cast<float>(i - 2);
        const auto from = std::chrono::steady_clock::now();
        app.paint();
        if (count) std::printf("logo frame %d: %.1f ms\n", i, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count());
        if (FAILED(app.renderer_.draw_result_for_test)) return 34055;
    }
    app.boot_logo_seconds_ = -1;
    app.focusCard(0); settle();
    app.bigBoxTurn();
    if (!capture(L"showcase-console-back.png")) return 34021;
    app.bigBoxTurn(); settle();
    app.renderer_.gpuCaptureForTest(false);
    app.settings_.showcase_consoles = false;
    if (!app.showcaseConsole().empty()) return 34022;
    app.settings_.showcase_consoles = true;
    // PC stores are no consoles: their logo or mark, dark on a pale page; so are the other tiles' signs.
    const auto shelf = app.cards_;
    app.focusCard(0);
    const std::tuple<GameKind, GameSource, const wchar_t*> tiles[] = {{GameKind::pc_platform, GameSource::steam, L"steam"}, {GameKind::pc_platform, GameSource::xbox, L"xbox"},
        {GameKind::pc_platform, GameSource::gacha, L"gacha"}, {GameKind::settings, GameSource::steam, L"settings"}, {GameKind::add, GameSource::steam, L"add"}};
    for (const auto& [kind, source, file] : tiles) {
        auto& game = app.cards_[0].game;
        game = Game{}; game.kind = kind; game.source = source; game.name = game.platform = file;
        app.renderer_.setPlatformCover(0, std::vector<uint8_t>{});
        if (!app.showcaseConsole().empty() || app.showcaseConsoleTurns()) return 34047;
        if (!capture((std::wstring(L"showcase-tile-") + file + L".png").c_str())) return 34048;
    }
    app.cards_ = shelf;

    // The hints' looks.
    using Hint = AppSettings::HintStyle;
    app.settings_.input_hints = true; app.settings_.hint_glyphs = AppSettings::HintGlyphs::xbox; app.settings_.hint_colors = true;
    app.pad_input_ = app.pad_connected_ = true;
    const std::pair<Hint, const wchar_t*> looks[] = {{Hint::glass, L"glass"}, {Hint::white, L"white"}, {Hint::solid, L"solid"}, {Hint::outline, L"outline"}, {Hint::museum, L"museum"}};
    for (const auto ground : {Ground::solid, Ground::night}) {
        app.settings_.showcase_ground = ground;
        for (const auto& [look, file] : looks) {
            app.settings_.hint_style = look; app.settings_.hint_size = look == Hint::museum && ground == Ground::night ? 2 : 0;
            if (!capture((std::wstring(L"hints-") + file + (ground == Ground::solid ? L"-pale.png" : L"-dark.png")).c_str())) return 34023;
        }
    }
    app.settings_.hint_glyphs = AppSettings::HintGlyphs::playstation; app.settings_.hint_size = 0;
    if (!capture(L"hints-museum-ps.png")) return 34024;

    // The studio's page of Gablota.
    app.settings_.showcase_ground = Ground::solid;
    app.themeStudio(true); app.themeSetTab(static_cast<int>(theme_ui::Tab::layout));
    if (!capture(L"showcase-studio.png")) return 34025;
    for (size_t i = 0; i < app.theme_.options.size(); ++i) if (app.theme_.options[i].id == settings_ui::Id::showcase_colour) { app.theme_.row = static_cast<int>(i); app.theme_.card = app.theme_.options[i].current; app.themeEnsureVisible(); }
    if (!capture(L"showcase-studio-colour.png")) return 34026;
    app.themeSetTab(static_cast<int>(theme_ui::Tab::screens));
    for (int tab = 0; tab < theme_ui::tab_count; ++tab) {
        if (tab != app.theme_.tab) app.themeSetTab(tab);
        for (size_t i = 0; i < app.theme_.options.size(); ++i) if (app.theme_.options[i].id == settings_ui::Id::hint_style) {
            app.theme_.row = static_cast<int>(i); app.theme_.card = app.theme_.options[i].current; app.themeEnsureVisible();
            if (!capture(L"hints-studio.png")) return 34027;
        }
    }
    std::error_code ec; std::filesystem::remove_all(root, ec);
    return 0;
}
