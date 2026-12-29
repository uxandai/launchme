// Small things that move instead of jumping (src/ui/motion_renderer.cpp): the frame of a held tile, a wrong PIN, the
// lit tab of the game's properties, the home's logo, Szukaj's rows, a game leaving its row and a list being fetched.
// Each stands still at a chosen moment (Renderer::motion_at_for_test); with the animations off none of it moves.
// LAUNCHME_UI_ART_LIBRARY as in new_views_ui_cases.hpp. Captures: micro-*.png.
int LauncherUiTest::microMotion(HWND window) {
    Launcher app;
    app.hwnd_ = window; app.execute_ = fakeExecute;
    app.settings_.launch_animation = false; app.settings_.tour_done = true;
    app.settings_.glance = app.settings_.companion = false;
    app.settings_.home_layout = AppSettings::HomeLayout::shelves;
    if (!app.renderer_.initialize(window)) return 31000;
    app.screen_motion_for_test_ = true;
    wchar_t folder[4096]{}, from[4096]{};
    const auto count = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096);
    const bool captures = count && count < 4096, real = GetEnvironmentVariableW(L"LAUNCHME_UI_ART_LIBRARY", from, 4096) > 0;
    struct Title { uint32_t id; const wchar_t* name; };
    static constexpr Title titles[] = {{1145360, L"Hades"}, {1086940, L"Baldur's Gate 3"}, {504230, L"Celeste"}, {268910, L"Cuphead"}, {1091500, L"Cyberpunk 2077"},
                                       {588650, L"Dead Cells"}, {1245620, L"ELDEN RING"}, {367520, L"Hollow Knight"}};
    auto library = std::make_unique<LibraryMessage>(); library->account = 1;
    for (const auto& title : titles) {
        Game game{title.id, title.name};
        game.installed = true; game.last_played = 1000 - static_cast<uint32_t>(&title - titles);
        library->games.push_back(std::move(game));
    }
    app.onLibrary(std::move(library));
    for (const auto& title : titles)
        for (const auto& [kind, name, w, h] : {std::tuple{CoverMessage::Kind::poster, L"library_600x900_2x.jpg", 200u, 300u}, std::tuple{CoverMessage::Kind::cover, L"library_600x900_2x.jpg", 200u, 200u},
                                               std::tuple{CoverMessage::Kind::hero, L"library_hero.jpg", 620u, 200u}, std::tuple{CoverMessage::Kind::logo, L"logo.png", 200u, 80u}}) {
            auto message = std::make_unique<CoverMessage>();
            message->key = gameKey(Game{title.id, title.name}); message->kind = kind; message->generation = app.jobs_->generation.load();
            if (real) {
                std::ifstream input(std::filesystem::path(from) / (std::to_wstring(title.id) + L"_" + name), std::ios::binary);
                message->bytes.assign(std::istreambuf_iterator<char>(input), {});
            } else message->bytes = pngFixture(static_cast<uint8_t>(60 + title.id % 150), w, h);
            app.onCover(std::move(message));
        }
    app.buildShelves(); app.showCategory(0);
    const auto settle = [&] { app.renderer_.motion_at_for_test = -1; for (int i = 0; i < 60; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); } app.detail_ = 1; };
    struct { bool logo = false; size_t cards = 0, rows = 0; } on_way; // In that frame: a capture's target takes its pictures along.
    // Two frames of how it was, then what happens, then a frame `seconds` after it.
    const auto moment = [&](const wchar_t* name, float seconds, const std::function<void()>& happens) {
        app.notifications_.clear();
        const auto draw = [&] {
            app.renderer_.motion_at_for_test = -1;
            app.paint(); if (captures) Sleep(250); app.paint();
            happens();
            app.renderer_.motion_at_for_test = seconds;
            app.paint();
            on_way = {app.renderer_.leavingLogoForTest(), app.renderer_.leavingCardsForTest(), app.renderer_.leavingRowsForTest()};
        };
        const bool drawn = !captures || app.renderer_.captureForTest(std::filesystem::path(folder) / name, draw);
        if (!captures) draw();
        return drawn && SUCCEEDED(app.renderer_.draw_result_for_test);
    };
    settle();

    // A held tile: nothing for a tap, a frame that fills while it is held, and the menu at its end.
    const auto held = [&](int milliseconds) {
        float seen = -1;
        app.enter_held_ = true; app.enter_started_ = std::chrono::steady_clock::now() - std::chrono::milliseconds(milliseconds);
        app.context_for_test_ = [&](ViewContext& context) { seen = context.enter_hold; };
        app.paint();
        app.context_for_test_ = nullptr; app.enter_held_ = false;
        return seen;
    };
    if (held(40) != 0 || held(280) < 0.4f || held(280) > 0.75f || held(900) != 1) return 31001;
    for (const bool spring : {false, true}) {
        app.settings_.focus_spring = spring; settle();
        if (!moment(spring ? L"micro-hold-spring.png" : L"micro-hold.png", -1, [&] { app.enter_held_ = true; app.enter_started_ = std::chrono::steady_clock::now() - std::chrono::milliseconds(330); })) return 31002;
        app.enter_held_ = false;
    }
    app.settings_.focus_spring = false; settle();

    // Another game on the home: the last logo still goes out while the new one comes.
    if (!moment(L"micro-logo.png", 0.05f, [&] { app.navigate(1, false); }) || !on_way.logo) return 31003;
    app.paint(); app.renderer_.motion_at_for_test = 0.2f; app.paint();
    if (app.renderer_.leavingLogoForTest()) return 31004;
    settle();

    // A favourite no longer one: it fades where it stood, the row waits for it.
    for (const auto& title : titles) if (!app.isFavorite(Game{title.id, title.name})) app.toggleFavorite(Game{title.id, title.name});
    size_t loved = SIZE_MAX;
    for (size_t i = 0; i < app.categories_.size(); ++i) if (app.categories_[i].id.find("favorite") != std::string::npos) loved = i;
    if (loved == SIZE_MAX) return 31005;
    app.showCategory(loved); settle();
    const auto before = app.cards_.size();
    float stood = 0;
    if (!moment(L"micro-leaving.png", 0.04f, [&] { stood = app.cards_[3].x; app.toggleFavorite(app.cards_[2].game); }) || app.cards_.size() + 1 != before) return 31006;
    if (on_way.cards != 1 || app.cards_wait_ <= 0 || std::abs(app.cards_[2].x - stood) > 0.01f) return 31007;
    app.last_frame_ = std::chrono::steady_clock::now() - std::chrono::milliseconds(30); app.tick();
    if (std::abs(app.cards_[2].x - stood) > 0.01f) return 31008;
    settle(); app.paint();
    if (app.renderer_.leavingCardsForTest() || app.cards_wait_ > 0 || app.cards_[2].x >= stood) return 31009;

    // Szukaj: another letter, what is still found glides, the rest fades where it stood.
    app.openSearch();
    app.onCharacter(L'c'); app.updateSearch(); settle();
    const auto found = app.finder_.rows.size();
    if (!moment(L"micro-search.png", 0.05f, [&] { app.onCharacter(L'e'); app.updateSearch(); }) || app.finder_.rows.size() >= found || !on_way.rows) return 31010;
    app.renderer_.motion_at_for_test = 0.3f; app.paint();
    if (app.renderer_.leavingRowsForTest()) return 31011;
    // The outline springs to the next result instead of jumping; the covers take the tiles' shape.
    app.search_query_ = L"e"; app.updateSearch(); settle();
    for (const auto shape : {AppSettings::TileShape::rounded, AppSettings::TileShape::square}) {
        app.settings_.search_look = shape == AppSettings::TileShape::square ? AppSettings::SearchLook::covers : AppSettings::SearchLook::list;
        app.renderer_.setTileShape(shape); app.updateSearch(); settle(); app.paint();
        if (app.finder_.rows.size() < 2) return 31040;
        app.finderFocus(0, false); for (int i = 0; i < 400; ++i) app.paint();
        const auto from = app.renderer_.finderRingForTest();
        app.finderFocus(1, false); app.paint();
        const auto layout = app.finderLayout();
        const auto a = layout.row(0, 0), b = layout.row(1, 0);
        const auto now = app.renderer_.finderRingForTest();
        const float way = b.left - a.left + b.top - a.top, gone = now.left - from.left + now.top - from.top;
        if (gone <= 0 || gone >= way * 0.9f) return 31041;
        if (!moment(shape == AppSettings::TileShape::square ? L"micro-search-ring-covers.png" : L"micro-search-ring-list.png", -1, [&] { for (int i = 0; i < 60; ++i) app.paint(); })) return 31042;
    }
    app.settings_.search_look = AppSettings::SearchLook::list; app.renderer_.setTileShape(app.settings_.tile_shape);
    app.showCategory(0); settle();

    // The game's properties: the lit tab between two, the page coming from the same side.
    const Game hades{titles[0].id, titles[0].name};
    app.openLaunchEditor(hades, custom_game_ui::Tab::general); settle();
    if (!app.customEditorOpen()) return 31012;
    if (!moment(L"micro-tabs.png", 0.05f, [&] { app.custom_editor_.tab = custom_game_ui::Tab::launch; })) return 31013;
    app.closeCustomEditor(); settle();

    // A list on its way: its outline, then the list over it.
    app.openDetails(hades); settle();
    app.achievements_ = {}; app.achievements_.open = app.achievements_.loading = true; app.achievements_.title = L"Hades"; app.achievements_.key = gameKey(hades);
    if (!app.achievementsOpen() || !moment(L"micro-list-outline.png", 0.4f, [] {})) return 31014;
    if (!moment(L"micro-list-coming.png", 0.05f, [&] {
            for (const auto* name : {L"Pierwsza ucieczka", L"Pełna kolekcja", L"Bez zadraśnięcia"}) { achievements_ui::Item item; item.name = name; item.description = L"Opis osiągnięcia"; app.achievements_.all_items.push_back(item); }
            app.achievements_.items = app.achievements_.all_items; app.achievements_.loading = false;
        })) return 31015;
    app.achievements_ = {};

    // A wrong PIN: what was typed stands red for a moment and is gone with the next digit.
    app.profiles_.store.people = {::profiles::Profile{}};
    auto& s = app.profiles_.sign_in;
    s.open = s.pin = true; s.alpha = 1; s.message = L"Zły PIN"; s.refused = s.message; s.wrong = 0.05f; s.wrong_dots = 4;
    if (!moment(L"micro-pin.png", -1, [] {})) return 31016;
    app.last_frame_ = std::chrono::steady_clock::now() - std::chrono::milliseconds(30); app.tick();
    if (s.wrong <= 0.05f) return 31017;
    app.signInDigit(1); app.tick();
    if (s.wrong >= 0 || app.signInView().refused) return 31018;
    s = {};

    // Animacje przejść ekranów off: the game goes at once, nothing waits.
    app.settings_.screen_transitions = false;
    app.showCategory(loved); settle(); app.paint();
    app.toggleFavorite(app.cards_[1].game); app.paint();
    return app.renderer_.leavingCardsForTest() || app.cards_wait_ > 0 ? 31019 : 0;
}
