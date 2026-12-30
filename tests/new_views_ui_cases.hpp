// Included after LauncherUiTest: the library's Ściana and Album (src/ui/wall_renderer.cpp) and the Strips home
// (src/ui/strips_renderer.cpp), slanted and straight. Captures: wall-*.png, album-*.png, strips-*.png.
// LAUNCHME_UI_ART_LIBRARY: a folder of <app ID>_library_600x900_2x.jpg, _library_hero.jpg, _logo.png and platform_Steam.png, for screenshots.
#include "../src/ui/grid_layout.hpp"
#include "../src/ui/strips_layout.hpp"
#include "../src/ui/boot_logo.hpp"

int LauncherUiTest::newViews(HWND window) {
    Launcher app; app.hwnd_ = window; app.execute_ = fakeExecute;
    app.settings_.home_top = AppSettings::HomeTop::categories;
    app.settings_.launch_animation = false; app.settings_.glance = app.settings_.companion = false;
    app.settings_.show_uninstalled = true;
    if (!app.renderer_.initialize(window)) return 26000;
    wchar_t folder[4096]{}, from[4096]{};
    const auto count = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096);
    const bool captures = count && count < 4096, real = GetEnvironmentVariableW(L"LAUNCHME_UI_ART_LIBRARY", from, 4096) > 0;
    const auto settle = [&] { for (int i = 0; i < 60; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); } };
    const auto capture = [&](const wchar_t* name) {
        app.notifications_.clear(); settle(); app.detail_ = 1;
        if (!captures) { app.paint(); return SUCCEEDED(app.renderer_.draw_result_for_test); }
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); Sleep(380); app.paint(); }) && SUCCEEDED(app.renderer_.draw_result_for_test);
    };
    struct Title { uint32_t id; const wchar_t* name; const wchar_t* date; const wchar_t* genres; uint32_t minutes; };
    static constexpr Title titles[] = {
        {1245620, L"ELDEN RING", L"2022-02-24", L"Akcja, RPG", 7320}, {1091500, L"Cyberpunk 2077", L"2020-12-10", L"RPG", 5100}, {1145360, L"Hades", L"2020-09-17", L"Akcja, Indie", 2640},
        {1174180, L"Red Dead Redemption 2", L"2019-12-05", L"Akcja, Przygodowe", 4200}, {292030, L"Wiedźmin 3: Dziki Gon", L"2015-05-18", L"RPG", 9060}, {367520, L"Hollow Knight", L"2017-02-24", L"Akcja, Indie", 1980},
        {413150, L"Stardew Valley", L"2016-02-26", L"Symulacje, RPG", 6300}, {504230, L"Celeste", L"2018-01-25", L"Platformowe", 1260}, {588650, L"Dead Cells", L"2018-08-06", L"Akcja", 1500},
        {1086940, L"Baldur's Gate 3", L"2023-08-03", L"RPG", 8400}, {620, L"Portal 2", L"2011-04-18", L"Logiczne", 900}, {632470, L"Disco Elysium", L"2019-10-15", L"RPG", 2100},
        {753640, L"Outer Wilds", L"2020-06-18", L"Przygodowe", 1740}, {105600, L"Terraria", L"2011-05-16", L"Akcja, Przygodowe", 3300}, {268910, L"Cuphead", L"2017-09-29", L"Akcja", 960},
        {391540, L"Undertale", L"2015-09-15", L"RPG", 780}, {400, L"Portal", L"2007-10-10", L"Logiczne", 420}, {1888930, L"The Last of Us Part I", L"2023-03-28", L"Akcja", 1320}};
    // The website's pictures: the same library in English (LAUNCHME_UI_LANGUAGE=en).
    const char* const language = std::getenv("LAUNCHME_UI_LANGUAGE");
    const bool english = language && std::string_view(language) == "en";
    const auto genres = [&](std::wstring value) {
        if (!english) return value;
        for (const auto& [polish, other] : {std::pair{L"Akcja", L"Action"}, std::pair{L"Przygodowe", L"Adventure"}, std::pair{L"Symulacje", L"Simulation"}, std::pair{L"Platformowe", L"Platformer"}, std::pair{L"Logiczne", L"Puzzle"}})
            if (const auto at = value.find(polish); at != std::wstring::npos) value.replace(at, std::wcslen(polish), other);
        return value;
    };
    const auto about = [&](uint32_t id) -> const wchar_t* {
        switch (id) {
        case 292030: return english ? L"You are Geralt of Rivia, a hunter of monsters for hire. Somewhere across a land at war is Ciri, and the Wild Hunt is looking for her too."
                                    : L"Jesteś Geraltem z Rivii, zabójcą potworów na zlecenie. Gdzieś w kraju ogarniętym wojną jest Ciri, a Dziki Gon też jej szuka.";
        case 1086940: return english ? L"Gather your party and return to the Forgotten Realms. Every choice counts, and so does every roll of the dice."
                                     : L"Zbierz drużynę i wróć do Zapomnianych Krain. Liczy się każdy wybór i każdy rzut kością.";
        case 1145360: return english ? L"Fight your way out of the Underworld. If it doesn't work, you wake up at home and try again."
                                     : L"Wywalcz sobie drogę z Podziemia. Jeśli się nie uda, budzisz się w domu i próbujesz jeszcze raz.";
        case 1245620: return english ? L"Rise, Tarnished, and cross the Lands Between on your way to the Elden Ring."
                                     : L"Powstań, Zmatowiały, i przemierz Ziemie Pomiędzy w drodze do Eldeńskiego Kręgu.";
        default: return english ? L"One more hour, and then really to bed." : L"Jeszcze godzinka i naprawdę do łóżka.";
        }
    };
    auto library = std::make_unique<LibraryMessage>(); library->account = 1;
    for (const auto& title : titles) {
        Game game{title.id, english && title.id == 292030 ? L"The Witcher 3: Wild Hunt" : title.name};
        const auto index = static_cast<uint32_t>(&title - titles);
        game.last_played = 1000 - index; game.installed = index % 6 != 5;
        library->games.push_back(std::move(game));
    }
    library->collections.push_back(SteamCollection{english ? L"Couch co-op" : L"Na kanapę", {1145360, 504230, 588650, 268910}, "couch"});
    library->collections.push_back(SteamCollection{L"RPG", {1245620, 1091500, 292030, 1086940}, "rpg"});
    app.onLibrary(std::move(library));
    const auto file = [&](uint32_t id, const wchar_t* name) {
        std::ifstream input(std::filesystem::path(from) / (std::to_wstring(id) + L"_" + name), std::ios::binary);
        return std::vector<uint8_t>{std::istreambuf_iterator<char>(input), {}};
    };
    if (real) {
        std::ifstream mark(std::filesystem::path(from) / L"platform_Steam.png", std::ios::binary);
        app.renderer_.setPlatformBadge(L"Steam", {std::istreambuf_iterator<char>(mark), {}});
    }
    const auto pictures = [&] { // The cards' own pictures; without the folder: plain fixtures in the pictures' shapes.
        for (size_t i = 0; i < app.cards_.size(); ++i) {
            if (const auto* list = app.cards_[i].game.kind == GameKind::category ? app.findCategory(app.cards_[i].game.source_id) : nullptr; list && real) { // A list's tile: its first covers.
                int slot = 0;
                for (const auto& game : list->games) if (isGame(game) && slot < 4) app.renderer_.setTileThumbnail(i, slot++, file(game.app_id, L"library_600x900_2x.jpg"), {});
            }
            if (!isGame(app.cards_[i].game)) continue;
            const auto id = app.cards_[i].game.app_id;
            const auto tint = static_cast<uint8_t>(60 + i * 37 % 150);
            app.renderer_.setPoster(i, shareImage(real ? file(id, L"library_600x900_2x.jpg") : pngFixture(tint, 200, 300)));
            app.renderer_.setCover(i, real ? file(id, L"library_600x900_2x.jpg") : pngFixture(tint, 200, 200), {});
            app.renderer_.setHero(i, real ? file(id, L"library_hero.jpg") : pngFixture(tint, 620, 200), HeroTone::full, true);
            if (real) app.renderer_.setLogo(i, file(id, L"logo.png"));
        }
    };
    const auto told = [&] { // The focused game's facts.
        const auto& game = app.cards_[app.selected_].game;
        if (!isGame(game)) return;
        const auto title = std::find_if(std::begin(titles), std::end(titles), [&](const auto& entry) { return entry.id == game.app_id; });
        if (title == std::end(titles)) return;
        auto message = std::make_unique<PreviewMessage>();
        message->generation = app.preview_.generation(); message->app_id = game.app_id;
        message->details.release_date = title->date; message->details.genres = genres(title->genres); message->details.playtime_minutes = title->minutes;
        message->details.achievements_total = 42; message->details.achievements_unlocked = 17;
        message->details.description = about(game.app_id);
        app.onPreview(std::move(message));
    };

    // ---- Ściana and Album ----
    app.openLibrary();
    if (app.cards_.size() != std::size(titles)) return 26001;
    const auto view = app.renderer_.viewport();
    const auto choose = [&](library_view::View mode) {
        app.openLibraryPanel(library_ui::Panel::views); app.libraryAccept();
        app.library_controls_.choice = library_view::drawerRow(mode); app.libraryAccept();
        if (app.library_controls_.options.view != mode) {
            app.library_controls_.view_row = 1;
            int target = 0;
            for (; target < library_view::variantCount(library_view::family(mode)); ++target) if (library_view::variantAt(library_view::family(mode), target).view == mode) break;
            app.adjustLibraryView(target - library_view::variantIndex(app.library_controls_.options));
            app.library_controls_.view_row = 0;
        }
        app.closeLibraryPanel(); app.library_controls_.focus = -1; app.focusCard(app.selected_);
    };
    const auto focusOn = [&](uint32_t id) { for (size_t i = 0; i < app.cards_.size(); ++i) if (app.cards_[i].game.app_id == id) { app.focusCard(i); told(); return true; } return false; };
    choose(library_view::View::wall);
    if (!app.libraryWall() || !library_view::posterArt(app.libraryPresentation())) return 26002;
    if (!focusOn(292030)) return 26003;
    pictures();
    if (!capture(L"wall.png")) return 26004;
    if (app.cards_[app.selected_].width() < app.cards_[app.selected_ ? 0 : 1].width() * 2) return 26005; // The focused one is wide.
    for (size_t i = 0; i < app.cards_.size(); ++i) for (size_t j = i + 1; j < app.cards_.size(); ++j) { // Nothing covers anything.
        const auto &a = app.cards_[i], &b = app.cards_[j];
        if (a.x + 1 < b.x + b.width() && b.x + 1 < a.x + a.width() && a.y + 1 < b.y + b.size && b.y + 1 < a.y + a.size) return 26006;
    }
    app.focusCard(app.cards_.size() - 1); told();
    if (!capture(L"wall-end.png")) return 26007;
    if (app.cards_[app.selected_].y + app.cards_[app.selected_].size > view.height) return 26008;
    choose(library_view::View::album);
    if (!app.libraryAlbum() || !focusOn(1086940)) return 26010;
    pictures();
    if (!capture(L"album-slanted.png")) return 26011;
    app.settings_.album_slanted = false;
    if (!capture(L"album-straight.png")) return 26012;
    app.settings_.album_slanted = true;
    app.openLibraryPanel(library_ui::Panel::views); app.libraryAccept();
    if (!capture(L"album-options.png")) return 26013;
    app.closeLibraryPanel(); app.library_controls_.focus = -1; settle();

    for (const auto& [mode, name] : {std::pair{library_view::View::list, L"list.png"}, std::pair{library_view::View::list_plus, L"list-plus.png"}, std::pair{library_view::View::detailed, L"detailed.png"}}) {
        choose(mode);
        if (!focusOn(1145360)) return 26014;
        pictures();
        if (!capture(name)) return 26015;
    }

    // ---- Katalog: collections, stores and consoles in a list on the left, the games beside it ----
    {
        const auto store = [&](GameSource source, const wchar_t* name, size_t count) {
            Game tile; tile.name = name; tile.kind = GameKind::pc_platform; tile.source = source;
            if (std::none_of(app.pc_tiles_.begin(), app.pc_tiles_.end(), [&](const Game& have) { return have.source == source; })) app.pc_tiles_.push_back(tile);
            app.pc_source_counts_[source] = count;
        };
        store(GameSource::steam, L"Steam", std::size(titles)); store(GameSource::gog, L"GOG", 12); store(GameSource::epic, L"Epic Games", 31);
        app.console_tiles_.clear();
        for (const auto& [name, count] : {std::pair{L"PS2", 9}, std::pair{L"Switch", 14}, std::pair{L"SNES", 6}, std::pair{L"PSP", 4}}) {
            Game tile; tile.name = tile.platform = name; tile.kind = GameKind::platform;
            app.console_tiles_.push_back(tile);
            auto& games = app.platform_games_[name]; games.clear();
            for (int i = 0; i < count; ++i) { // Games of the library under other names of their own.
                Game game{titles[i].id, titles[i].name}; game.platform = name; game.shortcut_id = 90000 + static_cast<uint32_t>(i); game.installed = true;
                games.push_back(std::move(game));
            }
        }
        app.catalog_.built = 0;
        choose(library_view::View::catalog);
        app.library_controls_.options.grid_art = library_view::GridArt::posters; app.applyLibraryOptions(); settle();
        if (!app.catalogShown() || app.libraryTabsShown() || app.catalogActive() != 0 || app.catalogEntries().size() < 9) return 26030;
        pictures();
        app.focusCard(2);
        if (!capture(L"catalog.png")) return 26031;
        for (const auto& card : app.cards_) if (card.x < catalog_layout::left + catalog_layout::width || card.x + card.width() > view.width) return 26032;
        // Left from the first column reaches the list, Down walks it and a rest opens the entry; Right goes back to the games.
        app.focusCard(0); app.navigate(-1, true);
        if (!app.catalogFocused() || app.library_controls_.open()) return 26033;
        const auto& entries = app.catalogEntries();
        const auto console = static_cast<int>(std::find_if(entries.begin(), entries.end(), [](const auto& entry) { return entry.kind == catalog_layout::Kind::console; }) - entries.begin());
        if (console >= static_cast<int>(entries.size())) return 26034;
        app.catalogFocus(console - 1); app.libraryVertical(1);
        if (app.catalog_.focus != console || !app.catalog_.open_at) return 26035;
        app.catalog_.open_at = 1; settle();
        if (app.catalogActive() != console || !app.catalogFocused() || app.library_console_.empty() || !app.catalogShown() || app.cards_.empty()) return 26036;
        pictures();
        if (!capture(L"catalog-list.png")) return 26037;
        app.navigate(1, true);
        if (app.catalogFocused() || app.catalog_.focus >= 0) return 26038;
        // LB/RB walk the list from the games, and a click opens an entry.
        app.switchLibraryTab(-1); settle();
        if (app.catalogActive() != console - 1 || !app.pc_source_) return 26039;
        const auto first = catalog_layout::Layout{view.height, app.catalogEntries()}.box(0, app.catalog_.scroll);
        app.catalog_.scroll = app.catalog_.scroll_target = 0;
        app.click((first.left + 60) * view.scale, (catalog_layout::top + 20) * view.scale, false); settle();
        if (app.catalogActive() != 0 || app.pc_source_ || !app.catalogShown()) return 26040;
        app.library_controls_.options.grid_art = library_view::GridArt::squares; app.applyLibraryOptions(); settle(); pictures();
        if (!capture(L"catalog-squares.png")) return 26041;
        // A plugin's lists are collections here (SDK 4): in the list on the left, off the home screen until switched on,
        // with nothing to edit; its window closes once the choice is made.
        plugins::Plugin backlog; backlog.enabled = true; backlog.manifest.id = "launchme.backlog"; backlog.manifest.sdk = 4; backlog.manifest.name = {L"Backlog", L"Backlog"};
        plugins::Contribution lists; lists.id = lists.command = "lists"; lists.kind = "badges";
        plugins::Contribution choice; choice.id = choice.command = "state"; choice.kind = "context"; choice.title = {L"Backlog", L"Backlog"};
        backlog.manifest.contributions.push_back(choice); backlog.manifest.contributions.push_back(lists); app.plugins_.plugins.push_back(backlog); app.refreshPluginContributions();
        const auto answer = [&](plugins::Job::Kind kind, const std::string& response) {
            auto message = std::make_unique<PluginsMessage>();
            message->job.kind = kind; message->job.plugin = backlog.manifest.id; message->job.key = "state"; message->job.epoch = app.plugin_epoch_;
            message->job.generation = kind == plugins::Job::Kind::badges ? app.plugin_badges_.asked[backlog.manifest.id].generation : app.plugin_command_generation_;
            message->response = *json::parse(response); app.onPlugins(std::move(message));
        };
        const auto keyed = [&](size_t i) { return '"' + gameKey(app.public_library_[i]) + '"'; };
        answer(plugins::Job::Kind::badges, R"({"badges":[{"gameKey":)" + keyed(0) + R"(,"label":"Backlog: Gram","installed":true,"icon":"play"}],"collections":[{"id":"playing","title":"Gram","icon":"play","games":[)" + keyed(0) + "," + keyed(1) +
               R"(]},{"id":"want","title":"Chcę zagrać","icon":"bookmark","games":[)" + keyed(2) + "," + keyed(3) + "," + keyed(4) + "]}]}");
        app.library_controls_.options.grid_art = library_view::GridArt::posters; app.applyLibraryOptions(); app.catalog_.built = 0; settle();
        const auto& listed = app.catalogEntries();
        const auto playing = static_cast<int>(std::find_if(listed.begin(), listed.end(), [](const auto& entry) { return entry.id == "plugin:launchme.backlog/playing"; }) - listed.begin());
        if (playing >= static_cast<int>(listed.size()) || listed[static_cast<size_t>(playing)].count != 2 || !app.settings_.hidden_collections.contains("plugin:launchme.backlog/playing")) return 26042;
        if (app.homeRowOnHome("plugin:launchme.backlog/playing")) return 26043;
        if (listed[static_cast<size_t>(playing)].heading != L"Backlog" || listed[static_cast<size_t>(playing)].icon != plugins::icons::find("play") ||
            listed[static_cast<size_t>(playing) + 1].icon != plugins::icons::find("bookmark") || !listed[static_cast<size_t>(playing) + 1].heading.empty()) return 26047;
        app.catalogOpen(playing); settle(); pictures();
        if (app.cards_.size() != 2 || !capture(L"catalog-backlog.png")) return 26044;
        answer(plugins::Job::Kind::command, R"({"page":{"title":"Backlog","dialog":true,"sections":[{"title":"Hades","items":[{"title":"Chcę zagrać","command":"set.want","icon":"bookmark"},{"title":"Gram","subtitle":"Teraz tutaj, od dziś","command":"set.playing","icon":"play"},)"
                                            R"({"title":"Odłożone","command":"set.paused","icon":"pause"},{"title":"Ukończone","command":"set.done","icon":"check"},{"title":"Porzucone","command":"set.dropped","icon":"cross"},{"title":"Usuń z backlogu","command":"set.none","icon":"trash"}]}]}})");
        settle();
        if (app.screen_ != ScreenMode::plugin_page || !capture(L"backlog-choice.png")) return 26045;
        answer(plugins::Job::Kind::command, R"({"close":true,"changed":true,"message":"Backlog: Gram"})"); settle();
        if (!app.catalogShown() || app.cards_.size() != 2) return 26046; // Back in the list the game's menu was opened in.
        app.openDetails(app.public_library_[0]); settle(); pictures();
        // The picker is present even before assigning a status and never duplicates an existing badge.
        const auto unset = app.pluginPills(app.public_library_[1]);
        if (unset.size() != 1 || unset.front().badge->label != L"Backlog" || !app.pluginBadges(app.public_library_[1]).empty()) return 260921;
        app.plugins_.plugins.back().enabled = false;
        if (!app.pluginPills(app.public_library_[1]).empty()) return 260922;
        app.plugins_.plugins.back().enabled = true;
        const auto shown = app.modBadges(app.public_library_[0]);
        if (shown.empty() || shown.front().text != L"Backlog: Gram" || shown.front().icon != plugins::icons::find("play")) return 26048;
        app.paint(); // A pill among the page's buttons: collapsed to icon while idle, expands on focus or hover.
        const auto actions = app.detailsActions();
        const auto pill = app.detailsLayout().rect(actions, details_layout::pill_action);
        if (app.detail_pills_.size() != 1 || pill.right - pill.left > 56 || actions.badges) return 26055;
        app.detail_action_ = app.collectionsDetailAction(); app.detailsMove(1, 0); settle(); app.paint();
        const auto expanded_pill = app.detailsLayout().rect(app.detailsActions(), details_layout::pill_action);
        if (app.detail_action_ != details_layout::pill_action || expanded_pill.right - expanded_pill.left < 120 || !capture(L"details-backlog-focus.png")) return 26056;
        app.launch(); // Pressed: the plugin's choice, and back to this page with the focus where it was.
        if (!app.plugin_command_pending_) return 26058;
        answer(plugins::Job::Kind::command, R"({"page":{"title":"Backlog","dialog":true,"sections":[{"title":"ELDEN RING","items":[{"title":"Ukończone","command":"set.done","icon":"check"}]}]}})"); settle();
        if (app.screen_ != ScreenMode::plugin_page) return 26059;
        answer(plugins::Job::Kind::command, R"({"close":true})"); settle();
        if (app.screen_ != ScreenMode::details || app.detail_action_ != details_layout::pill_action) return 26060;
        app.detail_action_ = 0; settle(); pictures();
        if (!capture(L"details-backlog.png")) return 26057;
        app.back(); settle();
        if (!app.catalogShown()) return 26049;
        choose(library_view::View::grid); settle();
    }

    // ---- Strips ----
    app.back(); settle();
    if (app.screen_ != ScreenMode::shelves) return 26019;
    { // PSfive: what the plugin says is a third button beside "…"; pressed, the plugin's choice opens.
        app.settings_.home_layout = AppSettings::HomeLayout::psfive;
        app.buildShelves(); app.showCategory(0); settle();
        const auto key = gameKey(app.public_library_[0]);
        const auto at = static_cast<size_t>(std::find_if(app.cards_.begin(), app.cards_.end(), [&](const auto& card) { return gameKey(card.game) == key; }) - app.cards_.begin());
        if (!app.psfiveActive() || at >= app.cards_.size()) return 26061;
        app.focusCard(at); settle(); pictures(); app.paint();
        if (app.psfive_pill_.width <= 0 || app.psfive_pill_.width > 64 || app.psfiveActionCount() != 3) return 26062;
        app.psfiveFocusAction(0); app.psfiveHorizontal(1); app.psfiveHorizontal(1); settle(); app.paint();
        if (app.psfive_action_ != 2 || app.psfive_pill_.width < 120 || !capture(L"psfive-backlog.png")) return 26063;
        const auto r = psfive_layout::action(2, view.height, app.psfiveScale(), 0, app.psfiveRaise(), app.psfive_pill_.width);
        if (psfive_layout::hitAction((r.left + r.right) * 0.5f, (r.top + r.bottom) * 0.5f, view.height, app.psfiveScale(), app.psfiveRaise(), app.psfive_pill_.width) != 2) return 26064;
        app.psfiveActivate();
        if (!app.plugin_command_pending_) return 26065;
        app.plugin_command_pending_ = false;
        app.plugins_.plugins.clear(); app.refreshPluginContributions(); app.plugin_badges_.known.clear(); app.notifications_.clear(); app.refreshRecentGames();
        app.paint();
        if (app.psfive_pill_.width > 0 || app.psfive_action_ > 1) return 26066;
    }
    app.settings_.home_layout = AppSettings::HomeLayout::strips;
    app.buildShelves(); app.showCategory(0);
    if (!app.stripsActive() || app.cards_.size() < 8 || app.snitchActive() || app.shelfPosters()) return 26020;
    pictures();
    app.focusCard(1); told();
    if (!capture(L"strips-slanted.png")) return 26021;
    const strips_layout::Layout layout{view.width, view.height, true};
    if (std::abs(app.cards_[1].width() - layout.wide(app.cards_.size())) > 2 || std::abs(app.cards_[0].width() - layout.narrow()) > 2) return 26022;
    // The pointer follows the slanted edge: near the top a strip's left border is further right than at the foot.
    const float edge = app.cards_[1].x, top = layout.lean(20), low = layout.lean(view.height - 20);
    if (!app.cardHit(0, edge + top - 6, 20) || !app.cardHit(1, edge + top + 6, 20) || !app.cardHit(1, edge + low + 6, view.height - 20) || app.cardHit(1, edge + low - 6, view.height - 20)) return 26023;
    app.settings_.strips_slanted = false;
    if (!capture(L"strips-straight.png")) return 26024;
    app.settings_.strips_slanted = true;
    app.focusCard(app.cards_.size() - 1);
    if (!capture(L"strips-end.png")) return 26025;
    if (const auto& last = app.cards_.back(); last.x + last.width() + layout.tilt() * 0.5f < view.width - 1) return 26026; // No gap at the right.
    app.changeCategory(1); settle();
    pictures(); told();
    if (!capture(L"strips-collection.png")) return 26027;
    app.navigate(1); settle();
    if (app.selected_ != 1) return 26028;
    { // Gablota: the box on the left, the name on the right, its neighbours over and under it.
        using Ground = AppSettings::ShowcaseGround;
        using Letters = AppSettings::ShowcaseLetters;
        app.settings_.home_layout = AppSettings::HomeLayout::showcase;
        app.buildShelves(); app.showCategory(0);
        pictures(); app.focusCard(2); told();
        if (!app.showcaseActive() || app.stripsActive() || !app.boxShown() || app.selected_ != 2) return 26080;
        if (!capture(L"showcase-colour-thin.png")) return 26081;
        // Down and Up change the game, Right goes to "…", which another game does not keep.
        app.changeCategory(1); settle();
        if (app.selected_ != 3 || app.category_ != 0 || std::abs(app.showcase_glide_.value.value - 3) > 0.01f) return 26082;
        app.navigate(1, true); app.paint();
        if (app.showcaseAction() != 1 || app.selected_ != 3 || app.menu_open_) return 26083;
        const auto more = app.renderer_.showcaseActionRect(1);
        if (!more || app.renderer_.showcaseActionAt((more->left + more->right) * 0.5f, (more->top + more->bottom) * 0.5f) != 1) return 26084;
        app.accept();
        if (!app.menu_open_) return 26085;
        if (!capture(L"showcase-menu.png")) return 26086;
        app.dismissMenu(); settle();
        app.changeCategory(-1); settle();
        if (app.selected_ != 2 || app.showcaseAction() != 0) return 26087;
        // The names answer to the pointer.
        app.paint();
        const showcase_layout::Layout place{view.width, view.height};
        if (app.renderer_.showcaseRowAt(place.titleLeft() + 20, place.middle()) != 2) return 26088;
        // LB/RB: the categories.
        app.homePage(1); settle();
        if (app.category_ != 1) return 26089;
        app.homePage(-1); settle(); pictures(); app.focusCard(2); told();
        const struct { Ground ground; Letters letters; const wchar_t* name; } looks[] = {{Ground::colour, Letters::bold, L"showcase-colour-bold.png"}, {Ground::night, Letters::bold, L"showcase-night-bold.png"},
            {Ground::paper, Letters::thin, L"showcase-paper-thin.png"}, {Ground::wallpaper, Letters::thin, L"showcase-wallpaper-thin.png"}, {Ground::game, Letters::bold, L"showcase-game-bold.png"}};
        for (const auto& look : looks) {
            app.settings_.showcase_ground = look.ground; app.settings_.showcase_letters = look.letters;
            if (!capture(look.name)) return 26090;
        }
        app.settings_.showcase_ground = Ground::colour; app.settings_.showcase_letters = Letters::thin;
        if (app.bigBoxReachable()) { app.bigBoxTurn(); if (!capture(L"showcase-turned.png")) return 26091; app.bigBoxTurn(); settle(); }
        app.focusCard(app.cards_.size() - 1); // "Wszystkie gry": no box and one button.
        if (!capture(L"showcase-end.png")) return 26092;
        app.settings_.home_layout = AppSettings::HomeLayout::strips;
        app.buildShelves(); app.showCategory(1); settle();
    }
    { // A plugin's lists: a page of their own on Blades, a group of their own in the window's sidebar, each list with its icon.
        plugins::Plugin backlog; backlog.enabled = true; backlog.manifest.id = "launchme.backlog"; backlog.manifest.sdk = 4; backlog.manifest.name = {L"Backlog", L"Backlog"};
        plugins::Contribution lists; lists.id = lists.command = "lists"; lists.kind = "badges";
        backlog.manifest.contributions.push_back(lists); app.plugins_.plugins.push_back(backlog); app.refreshPluginContributions();
        const auto key = [&](size_t i) { return gameKey(app.public_library_[i]); };
        auto& known = app.plugin_badges_.known["launchme.backlog"];
        known.asked = true;
        known.collections = {{"playing", L"Gram", {key(0), key(1)}, "play"}, {"want", L"Chcę zagrać", {key(2), key(3), key(4)}, "bookmark"}, {"done", L"Ukończone", {key(5)}, "check"}};
        for (const char* id : {"playing", "want", "done"}) app.settings_.hidden_collections.erase(std::string("plugin:launchme.backlog/") + id);
        app.settings_.home_layout = AppSettings::HomeLayout::blades;
        app.buildShelves();
        const auto page = std::find_if(app.categories_.begin(), app.categories_.end(), [](const auto& one) { return one.id == "lists:launchme.backlog"; });
        if (page == app.categories_.end() || page->title != L"Backlog" || page->games.size() != 3) return 26050;
        app.showCategory(static_cast<size_t>(page - app.categories_.begin())); settle(); pictures();
        if (!capture(L"blades-backlog.png")) return 26051;
        app.settings_.glass_rgb = 0x2E9C5A; app.settings_.glass_rgb_level = 0.6f; app.settingsChanged(); settle(); // Odcień szkła is the blades' colour.
        if (!capture(L"blades-green.png")) return 26053;
        app.settings_.glass_rgb = 0; app.settingsChanged(); settle();
        app.setDesktopMode(true); settle();
        app.desktop_collapsed_[static_cast<size_t>(desktop_ui::Group::lists)] = false; settle();
        const auto own = std::count_if(app.desktop_entries_.begin(), app.desktop_entries_.end(), [](const auto& entry) { return entry.group == desktop_ui::Group::lists && entry.icon; });
        if (own != 3 || !capture(L"desktop-backlog.png")) return 26052;
        app.setDesktopMode(false); settle();
        app.plugins_.plugins.clear(); app.refreshPluginContributions(); app.plugin_badges_.known.clear();
        app.settings_.home_layout = AppSettings::HomeLayout::strips; app.buildShelves(); app.showCategory(1); settle();
    }
    // ---- Leaving and arriving: every exit effect and the logo's start over this home screen ----
    // LAUNCHME_UI_EFFECT_FRAMES=1 writes each as frames for a clip (30 a second); otherwise three moments are drawn.
    const bool clip = GetEnvironmentVariableW(L"LAUNCHME_UI_EFFECT_FRAMES", from, 4096) > 0 && captures;
    const auto frame = [&](const std::wstring& name) {
        if (!captures) { app.paint(); return SUCCEEDED(app.renderer_.draw_result_for_test); }
        return app.renderer_.captureForTest(std::filesystem::path(folder) / (name + L".png"), [&] { app.paint(); }) && SUCCEEDED(app.renderer_.draw_result_for_test);
    };
    const auto number = [](int value) { return (value < 10 ? L"-00" : L"-0") + std::to_wstring(value); };
    static constexpr std::pair<AppSettings::ExitStyle, const wchar_t*> leaving[] = {
        {AppSettings::ExitStyle::smear, L"leave-smear"}, {AppSettings::ExitStyle::tv, L"leave-tv"}, {AppSettings::ExitStyle::tiles, L"leave-tiles"}};
    app.closing_ = true;
    for (const auto& [style, name] : leaving) {
        app.settings_.exit_style = style;
        for (int i = clip ? 0 : 8; i <= 30; i += clip ? 1 : 8) {
            const auto leave = [&] { // The scene is frozen on the first frame, then it leaves.
                app.renderer_.exitAgainForTest();
                app.exit_progress_ = 0; app.paint();
                app.exit_progress_ = static_cast<float>(i) / 30; app.paint();
            };
            if (!captures) leave();
            else if (!app.renderer_.captureForTest(std::filesystem::path(folder) / (name + number(i) + L".png"), leave)) return 26040;
            if (!SUCCEEDED(app.renderer_.draw_result_for_test) || !app.renderer_.exitSnapshotForTest() != captures) return 26042;
        }
    }
    app.closing_ = false; app.exit_progress_ = 0;
    for (int i = clip ? 0 : 5; i < static_cast<int>(boot_logo::total * 30); i += clip ? 1 : 7) {
        app.boot_logo_seconds_ = static_cast<float>(i) / 30;
        if (!frame(L"arrive-logo" + number(i))) return 26041;
    }
    // A frame that hung does not cut into it; the picture behind is waited for, but not for long; a press ends it early.
    const auto run = [&](int stall_ms, int press_at) {
        app.startBootLogo(); app.boot_logo_running_ = true; app.boot_logo_frame_ = std::chrono::steady_clock::now();
        int frames = 0;
        for (; app.boot_logo_seconds_ >= 0 && frames < 1000; ++frames) {
            if (frames == press_at) app.dismissBootVideo();
            app.boot_logo_frame_ -= std::chrono::milliseconds(stall_ms); app.tickBootLogo();
        }
        return frames;
    };
    {
        const int whole = run(5000, -1), pressed = run(5000, 6), least = static_cast<int>(boot_logo::total / boot_logo::longest_frame);
        if (whole < least || whole > least + 2 + static_cast<int>(boot_logo::longest_hold / boot_logo::longest_frame) + 1 || pressed >= 30 || !app.boot_logo_opened_ || app.bootInputHeld()) return 26043;
    }
    // Until it opens nothing behind it is drawn; then the home is, under the black. A boot video covers it too, until it fades.
    {
        const auto covered = [&](float logo, float video) {
            app.boot_logo_seconds_ = logo; app.boot_video_alpha_ = video;
            const int before = app.renderer_.intros_for_test;
            app.paint();
            return app.renderer_.intros_for_test != before;
        };
        if (!covered(0.3f, 0) || !covered(boot_logo::leaves + 0.1f, 0) || covered(boot_logo::opens, 0) || !covered(-1, 1) || covered(-1, 0.9f) || covered(-1, 0)) return 26044;
    }
    app.boot_logo_seconds_ = -1;
    // ---- The tabs at the top over the same library, and Settings in both modes ----
    app.device_status_fixed_ = true; app.device_battery_ = BatteryStatus{}; app.device_battery_->percent = 82; app.device_wifi_ = 90;
    app.settings_.home_top = AppSettings::HomeTop::tabs;
    for (const auto& [layout, name] : {std::pair{AppSettings::HomeLayout::psfive, L"top-psfive.png"}, std::pair{AppSettings::HomeLayout::flix, L"top-flix.png"},
                                       std::pair{AppSettings::HomeLayout::metro, L"top-metro.png"}, std::pair{AppSettings::HomeLayout::shelves, L"top-mist.png"}}) {
        app.settings_.home_layout = layout;
        app.buildShelves(); app.showCategory(0); settle();
        pictures(); told();
        if (!app.mainTabsShown() || !capture(name)) return 26050;
    }
    app.mainTabGo(main_tabs::Tab::library); choose(library_view::View::grid); pictures(); told();
    if (app.screen_ != ScreenMode::library || !capture(L"top-library.png")) return 26051;
    app.mainTabGo(main_tabs::Tab::more); settle(); pictures();
    if (!app.quick_open_ || !capture(L"top-more.png")) return 26052;
    app.closeQuick(); app.openSettings();
    app.settings_state_.selectCategory(static_cast<int>(settings_ui::Category::gaming)); app.buildSettingsRows();
    if (!capture(L"controller-settings.png")) return 26053;
    app.back(); app.settings_.home_top = AppSettings::HomeTop::categories;
    // ---- The other looks over the real pictures: only for screenshots ----
    if (real) {
        for (const auto& [layout, name] : {std::pair{AppSettings::HomeLayout::shelves, L"look-mist.png"}, std::pair{AppSettings::HomeLayout::xmb, L"look-xmb.png"},
                                           std::pair{AppSettings::HomeLayout::psfive, L"look-psfive.png"}, std::pair{AppSettings::HomeLayout::glassy, L"look-glassy.png"},
                                           std::pair{AppSettings::HomeLayout::snitch, L"look-snitch.png"}}) {
            app.settings_.home_layout = layout;
            app.buildShelves(); app.showCategory(0); settle();
            pictures(); told();
            if (!capture(name)) return 26060;
        }
        app.settings_.home_layout = AppSettings::HomeLayout::shelves;
        app.buildShelves(); app.showCategory(0); app.openLibrary();
        for (const auto& [mode, name] : {std::pair{library_view::View::coverflow, L"look-coverflow.png"}, std::pair{library_view::View::cinematic, L"look-cinematic.png"},
                                         std::pair{library_view::View::overview, L"look-overview.png"}, std::pair{library_view::View::bookshelf, L"look-bookshelf.png"},
                                         std::pair{library_view::View::stage, L"look-stage.png"}, std::pair{library_view::View::big_box, L"look-big-box.png"}}) {
            choose(mode);
            if (!focusOn(292030)) return 26061;
            pictures();
            if (!capture(name)) return 26062;
        }
        choose(library_view::View::grid); focusOn(1245620); pictures();
        app.openDetails(app.cards_[app.selected_].game); settle(); told();
        if (!capture(L"look-details.png")) return 26063;
        app.back(); settle(); app.back(); settle();
    }
    app.settings_.home_layout = AppSettings::HomeLayout::shelves;
    app.buildShelves(); app.showCategory(0);
    return app.stripsActive() ? 26029 : 0;
}
