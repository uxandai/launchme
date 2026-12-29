// Included after LauncherUiTest: the Blades home (src/app/hub.cpp, places.cpp). LAUNCHME_UI_ART_LIBRARY as in
// new_views_ui_cases.hpp.
#include "../src/ui/hub_layout.hpp"

int LauncherUiTest::bladesHome(HWND window) {
    using places::Id;
    Launcher app; app.hwnd_ = window; app.execute_ = fakeExecute;
    app.settings_.launch_animation = false; app.settings_.companion = false;
    app.settings_.show_uninstalled = true;
    app.place_scan_ = false;
    if (!app.renderer_.initialize(window)) return 28000;
    wchar_t folder[4096]{}, from[4096]{};
    const auto count = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096);
    const bool captures = count && count < 4096, real = GetEnvironmentVariableW(L"LAUNCHME_UI_ART_LIBRARY", from, 4096) > 0;
    const auto settle = [&] { for (int i = 0; i < 60; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); } };
    struct Title { uint32_t id; const wchar_t* name; uint32_t minutes; };
    static constexpr Title titles[] = {{1245620, L"ELDEN RING", 7320}, {1091500, L"Cyberpunk 2077", 5100}, {1145360, L"Hades", 2640}, {1174180, L"Red Dead Redemption 2", 4200},
        {292030, L"Wiedźmin 3: Dziki Gon", 9060}, {367520, L"Hollow Knight", 1980}, {413150, L"Stardew Valley", 6300}, {504230, L"Celeste", 1260}, {588650, L"Dead Cells", 1500},
        {1086940, L"Baldur's Gate 3", 8400}, {620, L"Portal 2", 900}, {632470, L"Disco Elysium", 2100}};
    const char* const language = std::getenv("LAUNCHME_UI_LANGUAGE"); // The README's pictures.
    const bool english = language && std::string_view(language) == "en";
    auto library = std::make_unique<LibraryMessage>(); library->account = 1;
    for (const auto& title : titles) {
        Game game{title.id, english && title.id == 292030 ? L"The Witcher 3: Wild Hunt" : title.name};
        game.last_played = 1000 - static_cast<uint32_t>(&title - titles); game.installed = true; game.store_playtime_minutes = title.minutes;
        library->games.push_back(std::move(game));
    }
    library->collections.push_back(SteamCollection{english ? L"Couch co-op" : L"Na kanapę", {1145360, 504230, 588650}, "couch"});
    library->collections.push_back(SteamCollection{L"RPG", {1245620, 1091500, 292030, 1086940}, "rpg"});
    app.onLibrary(std::move(library));
    const auto file = [&](uint32_t id, const wchar_t* name) {
        std::ifstream input(std::filesystem::path(from) / (std::to_wstring(id) + L"_" + name), std::ios::binary);
        return std::vector<uint8_t>{std::istreambuf_iterator<char>(input), {}};
    };
    const auto art = [&](uint32_t id, const wchar_t* name, uint32_t w, uint32_t h) { return shareImage(real ? file(id, name) : pngFixture(static_cast<uint8_t>(60 + id % 150), w, h)); };
    // The pictures come as they do from the workers.
    for (const auto& title : titles) {
        const Game game{title.id, title.name};
        for (const auto& [kind, name, w, h] : {std::tuple{CoverMessage::Kind::poster, L"library_600x900_2x.jpg", 200u, 300u}, std::tuple{CoverMessage::Kind::cover, L"library_600x900_2x.jpg", 200u, 200u},
                                               std::tuple{CoverMessage::Kind::hero, L"library_hero.jpg", 620u, 200u}, std::tuple{CoverMessage::Kind::logo, L"logo.png", 200u, 80u}}) {
            if (kind == CoverMessage::Kind::logo && !real) continue;
            auto message = std::make_unique<CoverMessage>();
            message->key = gameKey(game); message->kind = kind; message->generation = app.jobs_->generation.load(); message->bytes = *art(title.id, name, w, h);
            app.onCover(std::move(message));
        }
    }
    const auto capture = [&](const wchar_t* name) {
        app.notifications_.clear(); settle(); app.detail_ = 1;
        if (!captures) { app.paint(); return SUCCEEDED(app.renderer_.draw_result_for_test); }
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); Sleep(400); app.paint(); Sleep(200); app.paint(); }) && SUCCEEDED(app.renderer_.draw_result_for_test);
    };
    app.settings_.home_layout = AppSettings::HomeLayout::blades;
    app.buildShelves(); app.showCategory(0);
    settle();

    // The first blade: recent games over two rows of places, each tile as wide as it is made and the rows in the middle; the collections are one blade of tiles.
    if (!app.bladesActive() || app.places_.empty() || app.placesFocused()) return 28001;
    const auto centred = [&] {
        const auto grid = app.hubLayout().grid();
        const auto cells = grid.cells(app.places_);
        if (places::rowsOf(app.places_, grid.columns) > hub_layout::Layout::place_rows) return false;
        const float unit = (grid.area.right - grid.area.left + grid.gap) / static_cast<float>(grid.columns);
        for (size_t from = 0; from < cells.size();) {
            size_t to = from;
            for (; to < cells.size() && cells[to].top == cells[from].top; ++to)
                if (std::abs(cells[to].right - cells[to].left - unit * static_cast<float>(app.places_[to].columns) + grid.gap) > 1) return false;
            if (std::abs((cells[from].left - grid.area.left) - (grid.area.right - cells[to - 1].right)) > 1) return false;
            from = to;
        }
        return std::all_of(app.places_.begin(), app.places_.end(), [](const auto& tile) { return tile.columns == (tile.id == Id::library ? 2 : 1) || tile.id == Id::screenshots; });
    };
    if (!centred() || app.places_.front().id != Id::library) return 28002;
    // The home is in the middle: the collections at its left, the friends, the player and the settings at its right.
    const auto around = app.blades();
    if (app.bladeIndex() != 1 || around.size() != 5 || around[0].key != "collections" || around[2].page != places::Page::friends || around[4].page != places::Page::settings) return 28030;
    if (std::none_of(app.categories_.begin(), app.categories_.end(), [](const auto& one) { return one.id == "collections" && one.games.size() == 2; }) || !app.findCategory("rpg")) return 28003;
    if (!capture(L"blades-home.png")) return 28004;

    // Fewer tiles, chosen in the layout's options: what is left keeps its size, in the middle; none at all leaves the games alone.
    {
        const auto kept = app.settings_;
        const auto stands = [&] { app.refreshPlaces(true); return centred(); };
        app.settings_.blades_library = app.settings_.blades_music = false;
        if (!stands() || std::any_of(app.places_.begin(), app.places_.end(), [](const auto& tile) { return tile.id == Id::library || tile.id == Id::music; })) return 28043;
        if (!capture(L"blades-fewer-tiles.png")) return 28044;
        for (auto field : {&AppSettings::blades_stores, &AppSettings::blades_downloads, &AppSettings::blades_glance}) { app.settings_.*field = false; if (!stands()) return 28045; }
        app.settings_.blades_shots = false;
        if (!stands() || !app.places_.empty()) return 28046;
        app.settings_ = kept;
        if (!stands() || app.places_.front().id != Id::library) return 28047;
    }
    // Right goes through the games; Down takes the focus off the game to a tile, and back.
    app.navigate(1, true); app.navigate(1, true);
    if (app.selected_ != 2) return 28005;
    app.changeCategory(1); settle();
    if (!app.placesFocused() || app.cards_[app.selected_].emphasis > 0.05f || app.acceptHoldsForMenu()) return 28006;
    if (!capture(L"blades-place.png")) return 28007;
    app.back(); settle();
    if (app.placesFocused() || app.selected_ != 2 || app.cards_[app.selected_].emphasis < 0.9f || app.category_ != 0) return 28008;
    app.changeCategory(1);
    const int upper = app.place_focus_;
    app.changeCategory(1);
    const int lower = app.place_focus_;
    if (!app.placesFocused()) return 28009;
    if (lower != upper) { app.changeCategory(-1); if (!app.placesFocused() || app.place_focus_ == lower) return 28009; } // Two rows of tiles.
    app.changeCategory(-1);
    if (app.placesFocused()) return 28010;

    // The blade of the collections, at the left; a collection opens its games on a further one, and Back closes them
    // one at a time.
    app.changeCategory(-1);
    app.homePage(-1); settle();
    if (app.categories_[app.category_].id != "collections" || app.cards_.size() != 2 || app.hubLayout().kind != hub_layout::Kind::tiles) return 28012;
    if (!capture(L"blades-collections.png")) return 28013;
    const size_t blades = app.blades().size();
    for (size_t i = 0; i < app.cards_.size(); ++i) if (app.cards_[i].game.source_id == "rpg") app.focusCard(i);
    app.launch(); settle();
    if (!app.homeInsideOpen() || app.blades().size() != blades + 1 || app.cards_.size() != 4 || app.hubLayout().kind != hub_layout::Kind::posters || app.selected_ != 0 ||
        std::any_of(app.cards_.begin(), app.cards_.end(), [](const auto& card) { return card.game.kind == GameKind::back; })) return 28014;
    if (!capture(L"blades-collection.png")) return 28015;
    app.back(); settle();
    if (app.homeInsideOpen() || app.categories_[app.category_].id != "collections" || app.cards_[app.selected_].game.source_id != "rpg") return 28016;
    app.back(); settle();
    if (app.category_ != 0) return 28017;

    // LB and RB, and a click on a blade's edge.
    app.homePage(-1); settle();
    if (app.category_ != 1) return 28018;
    if (!capture(L"blades-games.png")) return 28019;
    const auto layout = app.bladeLayout();
    if (!app.hubClick(layout.base(1) + 4, layout.height * 0.5f) || (settle(), app.category_ != 0)) return 28020;
    if (!app.hubClick(6, layout.height * 0.5f) || (settle(), app.category_ == 0)) return 28021;
    app.showCategory(0);

    // The pages of tiles at the right: friends, the player, the settings. Back goes home from each.
    const auto person = [](uint64_t id, const wchar_t* name, const wchar_t* game, int status) { FriendInfo one; one.id = id; one.name = name; one.game = game; one.status = status; return one; };
    app.friends_.friends = {person(1, L"Ania", L"Hades", 1), person(2, L"Bartek", L"", 1), person(3, L"Celina", L"Stardew Valley", 1), person(4, L"Darek", L"", 0), person(5, L"Ewa", L"", 1)};
    app.homePage(1); settle();
    if (!app.bladePageOpen() || app.bladeIndex() != 2 || !app.placesFocused() || app.places_.size() != 5 || app.places_[1].title != L"Ania" || app.places_[2].title != L"Celina") return 28031;
    if (!capture(L"blades-friends.png")) return 28032;
    app.changeCategory(-1); // Nothing above.
    if (!app.placesFocused() || app.place_focus_ != 0) return 28033;
    app.homePage(1); settle();
    if (app.blade_page_ != places::Page::profile || !capture(L"blades-profile.png")) return 28034;
    for (size_t i = 0; i < app.places_.size(); ++i) if (app.places_[i].id == Id::phone) app.placeFocus(static_cast<int>(i));
    app.enterDown(false); app.enterUp(); settle();
    if (!app.settings_state_.at(settings_ui::Page::phone)) return 28041;
    app.back(); settle();
    if (!app.bladePageOpen() || app.blade_page_ != places::Page::profile || app.places_[static_cast<size_t>(app.place_focus_)].id != Id::phone) return 28042;
    app.homePage(1); settle();
    if (app.blade_page_ != places::Page::settings || app.places_.size() < 11 || !capture(L"blades-settings.png")) return 28035;
    app.homePage(1);
    if (app.blade_page_ != places::Page::settings) return 28036; // The last one.
    // A tile opens its part of Settings, and Back comes back to it.
    app.navigate(1, true); app.enterDown(false); app.enterUp(); settle();
    if (!app.settingsOpen() || app.settings_state_.category != 1) return 28037;
    app.back(); settle();
    if (!app.bladePageOpen() || app.blade_page_ != places::Page::settings || app.place_focus_ != 1) return 28038;
    if (app.cardHit(app.selected_, app.cards_[app.selected_].x + 20, app.cards_[app.selected_].y + 20)) return 28039; // The games behind it take no click.
    app.back(); settle();
    if (app.bladePageOpen() || app.category_ != 0 || app.placesFocused()) return 28040;

    // Halfway through the motion, and the categories as a strip.
    app.settings_.launch_animation = true; app.tick();
    app.homePage(-1);
    for (int i = 0; i < 3; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); }
    if (app.blade_motion_.progress <= 0 || app.blade_motion_.progress >= 1) return 28022;
    if (captures && !app.renderer_.captureForTest(std::filesystem::path(folder) / L"blades-motion.png", [&] { app.paint(); })) return 28023;
    settle();
    if (app.blade_motion_.progress < 1 || app.blade_motion_.leaving) return 28024;
    app.settings_.launch_animation = false;
    app.settings_.blades_categories = true; app.showCategory(0);
    if (!app.homeTabsShown() || !capture(L"blades-categories.png")) return 28025;
    app.settings_.blades_categories = false;

    // Another layout: the collections are rows again and nothing of the tiles is left.
    app.placeFocus(0); app.setHomeLayout(static_cast<int>(AppSettings::HomeLayout::shelves)); settle();
    if (app.bladesActive() || app.placesFocused() || std::any_of(app.categories_.begin(), app.categories_.end(), [](const auto& one) { return one.id == "collections"; })) return 28026;
    return 0;
}
