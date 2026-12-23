// Included after LauncherUiTest: 1.2.0's screens (side panel, Kafle, Blades…) with made-up contents.
// LAUNCHME_UI_ART_LIBRARY as in new_views_ui_cases.hpp.
#include "../src/ui/hub_layout.hpp"
#include "../src/ui/side_panel.hpp"
#include "../src/ui/finder_view.hpp"

int LauncherUiTest::interfaceDrafts(HWND window) {
    using Glyph = wchar_t;
    namespace glyph = desktop_ui::glyph;
    Launcher app; app.hwnd_ = window; app.execute_ = fakeExecute;
    app.settings_.launch_animation = false; app.settings_.glance = app.settings_.companion = false;
    app.settings_.show_uninstalled = true;
    if (!app.renderer_.initialize(window)) return 27000;
    wchar_t folder[4096]{}, from[4096]{};
    const auto count = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096);
    const bool captures = count && count < 4096, real = GetEnvironmentVariableW(L"LAUNCHME_UI_ART_LIBRARY", from, 4096) > 0;
    const auto settle = [&] { for (int i = 0; i < 60; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); } };
    struct Title { uint32_t id; const wchar_t* name; const wchar_t* date; const wchar_t* genres; uint32_t minutes; };
    static constexpr Title titles[] = {
        {1245620, L"ELDEN RING", L"2022-02-24", L"Akcja, RPG", 7320}, {1091500, L"Cyberpunk 2077", L"2020-12-10", L"RPG", 5100}, {1145360, L"Hades", L"2020-09-17", L"Akcja, Indie", 2640},
        {1174180, L"Red Dead Redemption 2", L"2019-12-05", L"Akcja, Przygodowe", 4200}, {292030, L"Wiedźmin 3: Dziki Gon", L"2015-05-18", L"RPG", 9060}, {367520, L"Hollow Knight", L"2017-02-24", L"Akcja, Indie", 1980},
        {413150, L"Stardew Valley", L"2016-02-26", L"Symulacje, RPG", 6300}, {504230, L"Celeste", L"2018-01-25", L"Platformowe", 1260}, {588650, L"Dead Cells", L"2018-08-06", L"Akcja", 1500},
        {1086940, L"Baldur's Gate 3", L"2023-08-03", L"RPG", 8400}, {620, L"Portal 2", L"2011-04-18", L"Logiczne", 900}, {632470, L"Disco Elysium", L"2019-10-15", L"RPG", 2100}};
    auto library = std::make_unique<LibraryMessage>(); library->account = 1;
    for (const auto& title : titles) {
        Game game{title.id, title.name};
        game.last_played = 1000 - static_cast<uint32_t>(&title - titles); game.installed = true;
        library->games.push_back(std::move(game));
    }
    library->collections.push_back(SteamCollection{L"Na kanapę", {1145360, 504230, 588650}, "couch"});
    library->collections.push_back(SteamCollection{L"RPG", {1245620, 1091500, 292030, 1086940}, "rpg"});
    app.onLibrary(std::move(library));
    const auto file = [&](uint32_t id, const wchar_t* name) {
        std::ifstream input(std::filesystem::path(from) / (std::to_wstring(id) + L"_" + name), std::ios::binary);
        return std::vector<uint8_t>{std::istreambuf_iterator<char>(input), {}};
    };
    const auto poster = [&](uint32_t id) { return shareImage(real ? file(id, L"library_600x900_2x.jpg") : pngFixture(static_cast<uint8_t>(60 + id % 150), 200, 300)); };
    const auto hero = [&](uint32_t id) { return shareImage(real ? file(id, L"library_hero.jpg") : pngFixture(static_cast<uint8_t>(60 + id % 150), 620, 200)); };
    if (real) {
        std::ifstream mark(std::filesystem::path(from) / L"platform_Steam.png", std::ios::binary);
        app.renderer_.setPlatformBadge(L"Steam", {std::istreambuf_iterator<char>(mark), {}});
    }
    const auto pictures = [&] {
        for (size_t i = 0; i < app.cards_.size(); ++i) {
            if (!isGame(app.cards_[i].game)) continue;
            const auto id = app.cards_[i].game.app_id;
            app.renderer_.setPoster(i, poster(id)); app.renderer_.setCover(i, *poster(id), {});
            app.renderer_.setHero(i, *hero(id), HeroTone::full, true);
            if (real) app.renderer_.setLogo(i, file(id, L"logo.png"));
        }
    };
    const auto capture = [&](const wchar_t* name) {
        app.notifications_.clear(); settle(); pictures(); app.detail_ = 1;
        if (!captures) { app.paint(); return SUCCEEDED(app.renderer_.draw_result_for_test); }
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); Sleep(500); app.paint(); Sleep(300); app.paint(); }) && SUCCEEDED(app.renderer_.draw_result_for_test);
    };
    const auto told = [&] {
        const auto& game = app.cards_[app.selected_].game;
        for (const auto& title : titles) if (title.id == game.app_id) {
            auto message = std::make_unique<PreviewMessage>();
            message->generation = app.preview_.generation(); message->app_id = game.app_id;
            message->details.release_date = title.date; message->details.genres = title.genres; message->details.playtime_minutes = title.minutes;
            message->details.achievements_total = 42; message->details.achievements_unlocked = 17;
            app.onPreview(std::move(message));
        }
    };
    using places::Id;
    const auto tiles = [&] {
        std::vector<places::Tile> all;
        const auto add = [&](Id id, std::wstring title, std::wstring text, Glyph icon, int columns = 1) -> places::Tile& {
            places::Tile tile; tile.id = id; tile.title = std::move(title); tile.text = std::move(text); tile.icon = icon; tile.columns = columns;
            all.push_back(std::move(tile)); return all.back();
        };
        add(Id::library, tr(L"Wszystkie gry"), L"248 gier", glyph::library, 2).pictures = {poster(292030), poster(1086940), poster(367520), poster(620)};
        add(Id::stores, tr(L"Sklepy"), L"3 darmowe gry", glyph::shop);
        { auto& t = add(Id::downloads, tr(L"Pobierania"), L"Hades II, 42%", glyph::download); t.progress = 0.42f; }
        add(Id::screenshots, tr(L"Zrzuty ekranu"), L"128 zdjęć", 0xE91B, 2).pictures = {hero(1174180)};
        add(Id::glance, L"Glance", L"5 premier w tym tygodniu", 0xE787, 2).pictures = {hero(1091500)};
        { auto& t = add(Id::friends, tr(L"Znajomi"), L"4 gra teraz", glyph::people); t.badge = 2; }
        add(Id::emulation, tr(L"Emulacja"), L"7 konsol", glyph::tv);
        add(Id::music, tr(L"Muzyka"), L"Celeste OST", glyph::music);
        add(Id::settings, tr(L"Ustawienia"), L"", glyph::settings);
        return all;
    }();

    // ---- Kafle ----
    app.settings_.home_layout = AppSettings::HomeLayout::hub;
    app.showCategory(0);
    app.focusCard(0); told(); pictures();
    int focus = -1;
    app.context_for_test_ = [&](ViewContext& context) { context.places = tiles; context.place_focus = focus; if (context.home_clock.empty()) context.home_clock = L"21:37"; };
    if (!capture(L"draft-hub.png")) return 27001;
    app.focusCard(3); told();
    if (!capture(L"draft-hub-next.png")) return 27002;
    focus = 3;
    if (!capture(L"draft-hub-places.png")) return 27003;
    focus = -1;

    // ---- Blades ----
    app.settings_.home_layout = AppSettings::HomeLayout::blades;
    app.focusCard(3); told();
    app.context_for_test_ = [&](ViewContext& context) {
        context.places = tiles; context.place_focus = focus;
        context.blades = {{tr(L"Sklepy"), glyph::shop}, {tr(L"Znajomi"), glyph::people}, {tr(L"Gry"), glyph::game}, {L"Media", glyph::music}, {tr(L"System"), glyph::settings}};
        context.blade = 2;
        context.hints_inset = 62 * 2 + 24;
    };
    if (!capture(L"draft-blades.png")) return 27010;

    // ---- The side panel: on the home ----
    app.settings_.home_layout = AppSettings::HomeLayout::hub;
    app.focusCard(0); told();
    using side_panel::Section;
    const auto sections = [&](bool game) {
        std::vector<side_panel::Item> items;
        if (game) items.push_back({Section::game, tr(L"Gra"), glyph::game});
        items.push_back({Section::widgets, tr(L"Widżety"), 0xE7B3});
        items.push_back({Section::power, tr(L"Zasilanie"), 0xE945});
        items.push_back({Section::screenshots, tr(L"Zrzuty ekranu"), 0xE91B});
        items.push_back({Section::audio, tr(L"Dźwięk"), 0xE767});
        items.push_back({Section::network, tr(L"Sieć"), 0xE701});
        items.push_back({Section::controllers, tr(L"Kontrolery"), glyph::game});
        items.push_back({Section::friends, tr(L"Znajomi"), glyph::people, 2});
        items.push_back({Section::settings, tr(L"Ustawienia"), glyph::settings});
        items.push_back({Section::leave, tr(L"Zasilanie"), glyph::power});
        return items;
    };
    app.friends_open_ = true; app.friends_progress_ = 1;
    drawer_page::State page;
    const auto panel = [&](ViewContext& context, bool game, Section section, bool rail) {
        ViewContext::SidePanel view;
        view.items = sections(game); view.rail_focus = rail;
        for (size_t i = 0; i < view.items.size(); ++i) if (view.items[i].section == section) view.current = static_cast<int>(i);
        if (section == Section::widgets && !game) {
            const auto add = [&](Id id, const wchar_t* title, Glyph icon, int badge = 0) { places::Tile tile; tile.id = id; tile.title = title; tile.icon = icon; tile.badge = badge; view.shortcuts.push_back(tile); };
            add(Id::search, tr(L"Szukaj"), glyph::search); add(Id::library, tr(L"Gry"), glyph::library); add(Id::stores, tr(L"Sklepy"), glyph::shop); add(Id::downloads, tr(L"Pobierania"), glyph::download, 1);
            view.shortcut_focus = rail ? -1 : 0;
        }
        context.side_panel = std::move(view);
        context.friends_progress = 1;
        context.places = tiles; context.hints.clear();
        if (section != Section::widgets && section != Section::friends) { context.drawer_page = &page; context.drawer_glide.reset(); }
    };
    using drawer_page::Row; using PageId = drawer_page::Id; using Kind = drawer_page::Kind;
    app.context_for_test_ = [&](ViewContext& context) { panel(context, false, Section::widgets, false); };
    if (!capture(L"draft-panel-widgets.png")) return 27020;
    const auto row = [&](PageId id, Kind kind, std::wstring title, std::wstring text = {}) -> Row& { Row next; next.id = id; next.kind = kind; next.title = std::move(title); next.text = std::move(text); page.rows.push_back(std::move(next)); return page.rows.back(); };
    page = {}; page.page = drawer_page::Page::audio;
    { auto& r = row(PageId::volume, Kind::slider, tr(L"Głośność")); r.value = 64; r.maximum = 100; r.unit = L"%"; }
    row(PageId::mute, Kind::toggle, tr(L"Wycisz"));
    { auto& r = row(PageId::output, Kind::pick, L"Telewizor", L"HDMI"); r.on = true; r.icon = glyph::tv; }
    { auto& r = row(PageId::output, Kind::pick, L"Słuchawki", L"Bluetooth"); r.icon = 0xE7F6; }
    { auto& r = row(PageId::output, Kind::pick, L"Głośniki", L"Karta dźwiękowa"); r.icon = 0xE767; }
    page.focus = 0;
    app.context_for_test_ = [&](ViewContext& context) { panel(context, false, Section::audio, false); };
    if (!capture(L"draft-panel-audio.png")) return 27021;
    page = {}; page.page = drawer_page::Page::screenshots;
    const uint32_t shots[] = {1174180, 292030, 1091500, 1245620, 367520, 1086940, 588650, 413150, 1145360, 504230};
    for (size_t i = 0; i + 1 < std::size(shots); i += 2) { auto& r = row(PageId::shots, Kind::pictures, L""); r.images = {hero(shots[i]), hero(shots[i + 1])}; r.chosen = 0; }
    page.focus = 0;
    app.context_for_test_ = [&](ViewContext& context) { panel(context, false, Section::screenshots, false); };
    if (!capture(L"draft-panel-screenshots.png")) return 27022;

    // ---- Over a game: the game's section and the running games as cards ----
    page = {}; page.page = drawer_page::Page::game;
    { auto& r = row(PageId::game, Kind::game, L"Cyberpunk 2077", L"Grasz od 1 godz. 12 min"); r.images = {poster(1091500)}; }
    row(PageId::readouts, Kind::readouts, L"").options = {L"117|FPS", L"1440p|144 Hz", L"HDR|" + std::wstring(tr(L"Włączone")), L"VRR|48–144"};
    { auto& r = row(PageId::resume, Kind::action, tr(L"Wróć do gry")); r.icon = glyph::play; }
    { auto& r = row(PageId::close, Kind::action, tr(L"Zamknij grę")); r.icon = glyph::close; r.danger = true; }
    { auto& r = row(PageId::fps_limit, Kind::choice, tr(L"Limit klatek")); r.options = {tr(L"Brak"), L"30", L"60", L"120"}; r.chosen = 2; }
    row(PageId::fps, Kind::toggle, tr(L"Licznik klatek")).on = true;
    page.focus = 2;
    int action = -1; float chosen = 0;
    app.context_for_test_ = [&](ViewContext& context) {
        panel(context, true, Section::game, false);
        if (action >= 0) page.focus = -1;
        context.scene_for_test = hero(1091500);
        context.recent_apps = {{L"Cyberpunk 2077", tr(L"Teraz grasz"), hero(1091500), poster(1091500), true, false}, {L"ELDEN RING", tr(L"Wstrzymana"), hero(1245620), poster(1245620), false, true},
                               {L"Hades", tr(L"Wstrzymana"), hero(1145360), poster(1145360), false, true}};
        context.recent_app = chosen; context.recent_app_action = action;
    };
    if (!capture(L"draft-panel-game.png")) return 27030;
    chosen = 1; action = 0;
    if (!capture(L"draft-panel-game-switch.png")) return 27031;
    app.friends_open_ = false; app.friends_progress_ = 0;

    // ---- Szukaj ----
    finder::State find;
    find.query = L"ce"; find.placeholder = tr(L"Szukaj");
    find.groups = {{tr(L"Wszystko"), 9}, {tr(L"Gry"), 3}, {tr(L"Kolekcje"), 1}, {tr(L"Ustawienia"), 2}, {tr(L"Znajomi"), 1}, {tr(L"Sklepy"), 2}};
    find.rows = {{.title = L"Celeste", .text = L"Steam  ·  Zainstalowane  ·  21 godz.", .picture = poster(504230)},
                 {.title = L"Dead Cells", .text = L"Steam  ·  Zainstalowane  ·  25 godz.", .picture = poster(588650)},
                 {.title = L"Hollow Knight", .text = L"Steam  ·  Zainstalowane  ·  33 godz.", .picture = poster(367520)},
                 {.title = L"Cele na ten rok", .text = L"12 gier", .kind = tr(L"Kolekcja"), .icon = 0xE81E},
                 {.title = L"Centrum zapisów", .text = L"Ustawienia → Zapisy", .kind = tr(L"Ustawienie"), .icon = glyph::settings},
                 {.title = L"Celina", .text = L"Gra w Stardew Valley", .kind = tr(L"Znajomy"), .icon = glyph::people, .round = true},
                 {.title = L"Celeste Classic", .text = L"itch.io  ·  Za darmo", .kind = tr(L"Sklep"), .icon = glyph::shop}};
    find.preview = {L"Celeste", L"2018  ·  Platformowe  ·  21 godz.", L"Pomóż Madeline przetrwać wewnętrzne demony w drodze na szczyt góry Celeste. Setki ręcznie zaprojektowanych wyzwań, ukryte sekrety i historia o tym, że warto się wspinać dalej.",
                    hero(504230), real ? shareImage(file(504230, L"logo.png")) : nullptr,
                    {{tr(L"Graj"), glyph::play}, {tr(L"Szczegóły"), 0xE946}, {tr(L"Do kolekcji"), glyph::add}, {tr(L"Ulubione"), glyph::star}}};
    app.context_for_test_ = [&](ViewContext& context) { context.finder = &find; context.hints.clear(); context.home_tabs.clear(); };
    if (!capture(L"draft-search.png")) return 27040;
    find.action = 2;
    if (!capture(L"draft-search-action.png")) return 27041;

    // ---- Szczegóły w oknie ----
    {
        std::ifstream home(std::filesystem::path(folder) / L"draft-hub.png", std::ios::binary);
        const auto scene = captures ? shareImage(std::vector<uint8_t>{std::istreambuf_iterator<char>(home), {}}) : nullptr;
        app.context_for_test_ = nullptr;
        app.openDetails(app.cards_[0].game); told();
        app.context_for_test_ = [&, scene](ViewContext& context) { context.details_modal_progress = 1; context.scene_for_test = scene; context.details_glide.reset(); };
        if (!capture(L"draft-details-modal.png")) return 27050;
        app.context_for_test_ = nullptr;
        app.back();
    }

    // ---- Ustawienia: the pictured choice of the panel, the categories along the top ----
    app.openSettings();
    std::vector<settings_ui::Row> rows;
    bool top = false;
    app.context_for_test_ = [&](ViewContext& context) {
        rows = *context.settings_rows;
        settings_ui::Row pick{settings_ui::Id::panel_mode, settings_ui::Control::pictures, tr(L"Pasek i widżety"), L"Gdzie są skróty, widżety i menu w grze."};
        pick.choices = {{.label = L"Osobno", .detail = L"Pasek na dole, widżety z boku"}, {.label = L"Razem w panelu", .detail = L"Wszystko z boku, bez dolnego paska"}};
        pick.choice = 1;
        settings_ui::Row side{settings_ui::Id::panel_mode, settings_ui::Control::choice, L"Strona panelu", L"Z której strony się wysuwa."};
        side.choices = {{.label = L"Prawa"}, {.label = L"Lewa"}}; side.value = L"Prawa";
        rows.insert(rows.begin(), {pick, side});
        context.settings_rows = &rows;
        context.settings_state.icons_top = top;
        context.settings_state.options = true; context.settings_state.selected[static_cast<size_t>(context.settings_state.category)] = 0; context.settings_state.scroll[static_cast<size_t>(context.settings_state.category)] = 0;
        context.settings_motion.reset();
    };
    if (!capture(L"draft-settings-panel.png")) return 27060;
    top = true;
    if (!capture(L"draft-settings-top.png")) return 27061;
    app.context_for_test_ = nullptr;
    return 0;
}
