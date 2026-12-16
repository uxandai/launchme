#include "../src/artwork/platform_logo.hpp"
#include "../src/library/emulation_platforms.hpp"
#include "../src/ui/metro_layout.hpp"

// The logo rows (Platformy PC, Emulacja, Wydawcy, Developerzy) with more entries than a Metro
// category page holds: every logo has its tile on Metro, the studio logos fit their tiles, the
// default home names none of them under the row, and the studios' tiles are dark like the stores'.
// Nothing reaches the network. Captures: studio-tiles-*.png.
int LauncherUiTest::studioTiles(HWND window) {
    using metro_layout::Role;
    const auto config = userConfigDirectory();
    Launcher app;
    app.hwnd_ = window; app.execute_ = fakeExecute;
    app.settings_.launch_animation = false; app.settings_.tour_done = true;
    app.settings_.glance = app.settings_.companion = false;
    app.settings_.shelves_category_all = true;
    app.settings_.show_emulation = true;
    app.settings_.studio_min_games = 1; // One game per studio here.
    app.settings_.enabled_pc_sources.insert("gog");
    if (!app.renderer_.initialize(window)) return 9900;
    const auto capture = [&](const wchar_t* name) {
        wchar_t folder[4096]{};
        const auto count = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096);
        if (!count || count >= 4096) { app.paint(); return true; }
        app.notifications_.clear();
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); });
    };
    const auto settle = [&] { for (int i = 0; i < 40; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); } };
    // Fourteen games, each published and made by another studio with a logo.
    const char* names[]{"Capcom", "Sega", "Ubisoft", "Konami", "Atari", "Activision", "Bethesda", "Blizzard",
                        "Codemasters", "Eidos", "Interplay", "Koei", "Maxis", "Namco"};
    constexpr size_t studio_count = std::size(names);
    for (size_t i = 0; i < studio_count; ++i) {
        const auto id = 9900 + static_cast<uint32_t>(i);
        const std::string developer = names[(i + 1) % studio_count];
        const std::string json = "{\"" + std::to_string(id) + R"(":{"success":true,"data":{"short_description":"Opis.","developers":[")" +
            developer + R"("],"publishers":[")" + names[i] + R"("]}}})";
        atomic_file::write(config / L"metadata" / (std::to_wstring(id) + L".details.json"), json);
    }
    auto library = std::make_unique<LibraryMessage>(); library->account = 1;
    for (size_t i = 0; i < studio_count; ++i) {
        Game game{9900 + static_cast<uint32_t>(i), L"Studio game " + std::to_wstring(i)}; game.installed = true;
        game.last_played = i < 3 ? 1'760'000'000 + i : 0;
        library->games.push_back(game);
    }
    app.onLibrary(std::move(library));
    // Every emulated console: one shortcut each.
    for (size_t i = 0; i < emulation_platforms.size(); ++i) {
        Game rom{0x90000100u + static_cast<uint32_t>(i), L"ROM " + std::to_wstring(i)};
        rom.kind = GameKind::nonsteam; rom.platform = std::wstring(emulation_platforms[i].name); rom.installed = true;
        app.shortcut_library_.push_back(rom);
    }
    app.buildShelves(); app.showCategory(0);
    app.scanning_ = false;
    app.startGameIndex();
    if (!app.game_index_) return 9901;
    const auto pump = [&] {
        MSG message{};
        while (PeekMessageW(&message, window, game_index_message, game_index_message, PM_REMOVE))
            app.onGameIndex(std::unique_ptr<GameIndexMessage>(reinterpret_cast<GameIndexMessage*>(message.lParam)));
    };
    app.syncGameIndex();
    app.game_index_changed_ = std::chrono::steady_clock::now() - std::chrono::seconds(5);
    app.tickGameIndex();
    const auto& publishers = app.studio_groups_[static_cast<size_t>(studios::Role::publisher)];
    const auto& developers = app.studio_groups_[static_cast<size_t>(studios::Role::developer)];
    for (const auto end = GetTickCount64() + 5000; (publishers.size() < studio_count || developers.size() < studio_count) && GetTickCount64() < end; Sleep(5)) pump();
    if (publishers.size() != studio_count || developers.size() != studio_count) return 9902;
    const auto row = [&](const char* id) -> int {
        for (size_t i = 0; i < app.categories_.size(); ++i) if (app.categories_[i].id == id) return static_cast<int>(i);
        return -1;
    };
    // Every console but PC: a Steam shortcut to a PC program is a library game, not an emulated console.
    if (row("emulation") < 0 || app.categories_[static_cast<size_t>(row("emulation"))].games.size() != emulation_platforms.size() - 1) return 9903;
    for (const auto& tile : app.categories_[static_cast<size_t>(row("emulation"))].games) if (tile.platform == L"PC") return 9903;
    if (app.platform_games_.contains(L"PC") ||
        std::none_of(app.public_library_.begin(), app.public_library_.end(), [](const Game& game) { return game.platform == L"PC"; })) return 9903;
    // Logos: the studios' own, a light stand-in for the consoles and stores.
    const auto logoOf = [&](const Game& game) {
        if (game.kind == GameKind::platform && (game.platform.starts_with(L"publisher:") || game.platform.starts_with(L"developer:")))
            return platformLogoCached(game.platform, {});
        return pngFixture(250, 96, 40, true, WICRect{4, 6, 88, 28});
    };
    const auto bindLogos = [&] {
        for (size_t i = 0; i < app.cards_.size(); ++i) {
            const auto& game = app.cards_[i].game;
            if (game.kind == GameKind::platform || game.kind == GameKind::pc_platform) {
                app.renderer_.setPlatformCover(i, logoOf(game)); app.cards_[i].cover_opacity = 1;
            }
        }
    };

    // Studios on the stores' dark fill in every view; consoles keep their colour.
    const auto& capcom = app.categories_[static_cast<size_t>(row("publishers"))].games[0];
    const auto& ps2 = *std::find_if(app.categories_[static_cast<size_t>(row("emulation"))].games.begin(),
                                    app.categories_[static_cast<size_t>(row("emulation"))].games.end(), [](const Game& game) { return game.platform == L"PS2"; });
    const auto dark = app.renderer_.platformTileFillForTest(capcom), console = app.renderer_.platformTileFillForTest(ps2);
    if (!capcom.platform.starts_with(L"publisher:") || dark.r > 0.06f || dark.g > 0.06f || dark.b > 0.07f || console.b < 0.5f) return 9910;

    // ---- The default home: each logo row focused on its second tile.
    for (const auto* id : {"pc-platforms", "emulation", "publishers", "developers"}) {
        app.showCategory(static_cast<size_t>(row(id)));
        bindLogos();
        app.focusCard(std::min<size_t>(2, app.cards_.size() - 1));
        settle();
        const auto file = L"studio-tiles-home-" + text_encoding::wide(id) + L".png";
        if (!capture(file.c_str())) return 9904;
        if (std::string_view(id) == "emulation") {
            // Console logos keep their colours, but selecting a different one must not replace the wallpaper.
            const auto draw = [&] {
                const uint32_t pixels[]{0xff173857, 0xff794437, 0xff112838, 0xff332042};
                app.renderer_.setWallpaperFrame(reinterpret_cast<const uint8_t*>(pixels), 2, 2);
                app.paint();
            };
            wchar_t folder[4096]{};
            const auto length = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096);
            for (size_t index : {0u, 2u}) {
                app.focusCard(index);
                settle();
                if (length && length < 4096) {
                    const auto path = std::filesystem::path(folder) / (L"studio-tiles-wallpaper-" + std::to_wstring(index) + L".png");
                    if (!app.renderer_.captureForTest(path, draw)) return 9917;
                } else {
                    app.paint(); // Create the render target before uploading the frame.
                    draw();
                }
                if (!app.renderer_.wallpaperVisible()) return 9916;
            }
            app.renderer_.clearWallpaperVideo();
            app.renderer_.setHero(app.selected_, pngFixture(138, 32, 18), HeroTone::dimmed, true);
            app.detail_ = 0; app.paint();
            app.detail_ = 1; app.paint();
            if (!capture(L"studio-tiles-console-backdrop.png")) return 9918;
        }
    }
    // Platform actions are separate from game actions. A short press still opens the library.
    app.showCategory(static_cast<size_t>(row("emulation")));
    app.focusCard(1); bindLogos(); settle();
    const auto key = app.focusedTileKey();
    app.enterDown(false);
    if (!app.enter_held_ || !key.starts_with("console:")) return 9920;
    app.enter_started_ -= std::chrono::seconds(1);
    app.enterUp(); settle();
    if (!app.menu_open_ || app.tile_menu_.size() != 4 || !capture(L"platform-options.png")) return 9921;
    app.menuMove(1); app.menuAccept(); app.navigate(1); settle();
    if (!app.moving_tile_ || app.tile_menu_[2].key != key || !capture(L"platform-move.png")) return 9922;
    app.back();
    if (app.menu_open_ || app.moving_tile_ || app.focusedTileKey() != key || !app.settings_.sidebar_order.empty()) return 9923;
    app.openContextMenu(); app.menuMove(1); app.menuAccept(); app.navigate(1); app.menuAccept();
    if (app.moving_tile_ || app.settings_.sidebar_order.size() < 3 || app.settings_.sidebar_order[2] != key || app.focusedTileKey() != key) return 9924;
    app.openContextMenu(); app.menuMove(2); app.menuAccept(); settle();
    if (!app.settings_state_.at(settings_ui::Page::tile_places) || !capture(L"platform-visibility.png")) return 9925;
    app.settingsActivate();
    if (!app.settings_.hidden_home_sections.contains(key) || app.settings_.hidden_library_tabs.contains(key)) return 9926;
    app.settingsActivate();
    if (app.settings_.hidden_home_sections.contains(key)) return 9927;
    app.changeCategory(-1); settle();
    if (!app.settings_state_.pageBackFocused() || !capture(L"platform-visibility-back.png")) return 13961;
    app.changeCategory(1);
    if (!app.settings_state_.options || app.settings_state_.row() != 0) return 13962;
    app.changeCategory(-1); app.enterDown(false);
    if (app.settingsOpen() || app.focusedTileKey() != key) return 13963;
    app.showCategory(static_cast<size_t>(row("pc-platforms"))); app.focusCard(0);
    app.openContextMenu(); settle();
    if (app.tile_menu_.empty() || !capture(L"pc-options.png")) return 9928;
    app.dismissMenu();
    app.desktop_mode_ = true; app.buildDesktopSidebar(); app.rebuildCards(true);
    const int entry = app.desktopEntryIndex(key);
    if (entry < 0) return 9929;
    app.desktopOpenSectionMenu(entry, 192, 264); settle();
    if (!app.desktop_menu_ || app.desktop_menu_->items.size() != 5 || !capture(L"desktop-platform-options.png")) return 9930;
    app.desktopMenuPick(app.desktop_menu_->items[3], false); settle();
    if (!app.settings_state_.at(settings_ui::Page::tile_places) || !capture(L"desktop-platform-visibility.png")) return 9931;
    app.tileSettingsActivate(app.settings_rows_[2]);
    if (app.desktopEntryIndex(key) >= 0 || !app.settings_.hidden_sidebar.contains(key)) return 9932;
    app.tileSettingsActivate(app.settings_rows_[2]);
    if (app.desktopEntryIndex(key) < 0) return 9933;
    app.changeCategory(-1); settle();
    if (!app.settings_state_.pageBackFocused() || !capture(L"desktop-platform-visibility-back.png")) return 13964;
    app.enterDown(false);
    if (app.settingsOpen()) return 13965;
    app.desktop_mode_ = false;
    app.settings_.sidebar_order.clear(); app.buildShelves(); app.showCategory(0);
    // The boards.
    for (const auto* id : {"publishers", "emulation"}) {
        app.openCategoryLibrary(id);
        bindLogos(); settle();
        const auto file = L"studio-tiles-board-" + text_encoding::wide(id) + L".png";
        if (!capture(file.c_str())) return 9905;
        app.back();
    }

    // ---- Metro: every logo of each row on its page.
    app.settings_.home_layout = AppSettings::HomeLayout::metro;
    app.buildShelves(); app.showCategory(0);
    if (!app.metroActive()) return 9906;
    for (const auto* id : {"pc-platforms", "emulation", "publishers", "developers"}) {
        std::optional<size_t> page;
        for (size_t p = 0; p < app.metro_pages_.size(); ++p) if (app.categories_[app.metro_pages_[p].category].id == id) page = p;
        if (!page) return 9907;
        const auto& p = app.metro_pages_[*page];
        // Every logo of the row (more than a poster page's twelve), each in a logo cell.
        const auto& listed = app.categories_[p.category].games;
        if (p.count != listed.size() || (std::string_view(id) != "pc-platforms" && p.count <= metro_layout::category_tiles)) return 9911;
        for (size_t i = p.begin; i < p.begin + p.count; ++i)
            if (app.metro_tiles_[i].role != Role::logo || app.metro_tiles_[i].rect.height() != metro_layout::cell_h) return 9912;
        app.metroFocus(p.begin);
        bindLogos(); settle();
        const auto file = L"studio-tiles-metro-" + text_encoding::wide(id) + L".png";
        if (!capture(file.c_str())) return 9908;
        app.metroFocus(p.begin + p.count - 1);
        bindLogos(); settle();
        const auto last = L"studio-tiles-metro-" + text_encoding::wide(id) + L"-end.png";
        if (!capture(last.c_str())) return 9909;
        // The page scrolled to its last logo: on screen, inside the right margin.
        const auto& end = app.cards_[p.begin + p.count - 1];
        if (end.x < metro_layout::left - 1 || end.x + end.width() > app.renderer_.viewport().width - metro_layout::right_margin + 1) return 9913;
    }
    // ---- The other home layouts: the publishers' row on the stores' dark fill.
    for (const auto layout : {AppSettings::HomeLayout::xmb, AppSettings::HomeLayout::flix, AppSettings::HomeLayout::psfive}) {
        app.settings_.home_layout = layout;
        app.buildShelves();
        const int publishers_row = row("publishers");
        if (publishers_row < 0) return 9914;
        app.showCategory(static_cast<size_t>(publishers_row));
        bindLogos(); settle();
        const auto file = L"studio-tiles-layout-" + std::to_wstring(static_cast<int>(layout)) + L".png";
        if (!capture(file.c_str())) return 9915;
    }
    app.settings_.home_layout = AppSettings::HomeLayout::shelves;
    app.buildShelves(); app.showCategory(0);
    return 0;
}
