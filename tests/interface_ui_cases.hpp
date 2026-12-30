// Included after LauncherUiTest: 1.2.0's Szukaj (src/app/finder.cpp), the side panel (side_panel.cpp), Szczegóły w
// oknie, the pictured settings, their categories along the top and the glass tint. LAUNCHME_UI_ART_LIBRARY as in
// new_views_ui_cases.hpp.
#include "../src/ui/details_modal.hpp"
#include "../src/ui/finder_view.hpp"
#include "../src/ui/side_panel.hpp"

int LauncherUiTest::interfacePack(HWND window) {
    using side_panel::Section;
    Launcher app; app.hwnd_ = window; app.execute_ = fakeExecute;
    app.settings_.launch_animation = false; app.settings_.companion = false; app.settings_.glance = true;
    app.settings_.show_uninstalled = true; app.place_scan_ = false;
    app.fetch_friend_avatar_ = [](const FriendInfo&) { return std::vector<uint8_t>{}; };
    if (!app.renderer_.initialize(window)) return 29000;
    wchar_t folder[4096]{}, from[4096]{};
    const auto count = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096);
    const bool captures = count && count < 4096, real = GetEnvironmentVariableW(L"LAUNCHME_UI_ART_LIBRARY", from, 4096) > 0;
    const auto settle = [&] { for (int i = 0; i < 60; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); } };
    // The README's pictures: the same library in English (LAUNCHME_UI_LANGUAGE=en).
    const char* const language = std::getenv("LAUNCHME_UI_LANGUAGE");
    const bool english = language && std::string_view(language) == "en";
    struct Title { uint32_t id; const wchar_t* name; const wchar_t* date; const wchar_t* genres; uint32_t minutes; const wchar_t* about; };
    static constexpr Title titles[] = {
        {1245620, L"ELDEN RING", L"2022-02-24", L"Akcja, RPG", 7320, L"Powstań, Zmatowiały, i podążaj drogą ku potędze Kręgu."}, {1091500, L"Cyberpunk 2077", L"2020-12-10", L"RPG", 5100, L"Przygoda w otwartym świecie Night City."},
        {1145360, L"Hades", L"2020-09-17", L"Akcja, Indie", 2640, L"Zbuntuj się przeciw bogowi umarłych i wyrąb sobie drogę z podziemi."}, {1174180, L"Red Dead Redemption 2", L"2019-12-05", L"Akcja, Przygodowe", 4200, L"Ameryka, rok 1899. Koniec ery Dzikiego Zachodu."},
        {292030, L"Wiedźmin 3: Dziki Gon", L"2015-05-18", L"RPG", 9060, L"Jesteś Geraltem z Rivii, zabójcą potworów."}, {367520, L"Hollow Knight", L"2017-02-24", L"Akcja, Indie", 1980, L"Zejdź w głąb zrujnowanego królestwa owadów."},
        {413150, L"Stardew Valley", L"2016-02-26", L"Symulacje, RPG", 6300, L"Odziedziczyłeś starą farmę dziadka."}, {504230, L"Celeste", L"2018-01-25", L"Platformowe", 1260, L"Pomóż Madeline przetrwać wewnętrzne demony w drodze na szczyt góry Celeste. Setki ręcznie zaprojektowanych wyzwań, ukryte sekrety i historia o tym, że warto się wspinać dalej."},
        {588650, L"Dead Cells", L"2018-08-06", L"Akcja", 1500, L"Zamek, który za każdym razem wygląda inaczej."}, {1086940, L"Baldur's Gate 3", L"2023-08-03", L"RPG", 8400, L"Zbierz drużynę i wróć do Zapomnianych Krain."},
        {620, L"Portal 2", L"2011-04-18", L"Logiczne", 900, L"Dalszy ciąg testów w Aperture Science."}, {632470, L"Disco Elysium", L"2019-10-15", L"RPG", 2100, L"Zostań bohaterem albo kompletną katastrofą."}};
    std::vector<Title> shown_titles(std::begin(titles), std::end(titles));
    if (english) for (auto& title : shown_titles) {
        if (title.id == 292030) title.name = L"The Witcher 3: Wild Hunt";
        title.genres = title.id == 504230 ? L"Platformer, Indie" : L"Action, RPG";
        title.about = title.id == 504230 ? L"Help Madeline survive her inner demons on her journey to the top of Celeste Mountain." : L"";
    }
    auto library = std::make_unique<LibraryMessage>(); library->account = 1;
    for (const auto& title : shown_titles) {
        Game game{title.id, title.name};
        game.last_played = 1000 - static_cast<uint32_t>(&title - shown_titles.data()); game.installed = title.id != 588650; game.store_playtime_minutes = title.minutes;
        library->games.push_back(std::move(game));
    }
    library->collections.push_back(SteamCollection{english ? L"Couch co-op" : L"Na kanapę", {1145360, 504230, 588650}, "couch"});
    library->collections.push_back(SteamCollection{english ? L"Celestial RPGs" : L"Celownik i spust", {1245620, 1091500, 292030, 1086940}, "aim"});
    app.onLibrary(std::move(library));
    const auto file = [&](uint32_t id, const wchar_t* name) {
        std::ifstream input(std::filesystem::path(from) / (std::to_wstring(id) + L"_" + name), std::ios::binary);
        return std::vector<uint8_t>{std::istreambuf_iterator<char>(input), {}};
    };
    const auto art = [&](uint32_t id, const wchar_t* name, uint32_t w, uint32_t h) { return shareImage(real ? file(id, name) : pngFixture(static_cast<uint8_t>(60 + id % 150), w, h)); };
    for (const auto& title : shown_titles) {
        const Game game{title.id, title.name};
        for (const auto& [kind, name, w, h] : {std::tuple{CoverMessage::Kind::poster, L"library_600x900_2x.jpg", 200u, 300u}, std::tuple{CoverMessage::Kind::cover, L"library_600x900_2x.jpg", 200u, 200u},
                                               std::tuple{CoverMessage::Kind::hero, L"library_hero.jpg", 620u, 200u}, std::tuple{CoverMessage::Kind::logo, L"logo.png", 200u, 80u}}) {
            if (kind == CoverMessage::Kind::logo && !real) continue;
            auto message = std::make_unique<CoverMessage>();
            message->key = gameKey(game); message->kind = kind; message->generation = app.jobs_->generation.load(); message->bytes = *art(title.id, name, w, kind == CoverMessage::Kind::cover && title.id == 1145360 ? 300u : h); // Hades has only a poster.
            app.onCover(std::move(message));
        }
    }
    const auto told = [&] { // What the store's page says about the focused game.
        if (app.selected_ >= app.cards_.size()) return;
        for (const auto& title : shown_titles) if (title.id == app.cards_[app.selected_].game.app_id) {
            auto message = std::make_unique<PreviewMessage>();
            message->generation = app.preview_.generation(); message->app_id = title.id;
            message->details.release_date = title.date; message->details.genres = title.genres; message->details.playtime_minutes = title.minutes; message->details.description = title.about;
            message->details.achievements_total = 42; message->details.achievements_unlocked = 17;
            app.onPreview(std::move(message));
        }
    };
    const auto capture = [&](const wchar_t* name) {
        app.notifications_.clear(); told(); settle(); app.detail_ = 1;
        if (!captures) { app.paint(); return SUCCEEDED(app.renderer_.draw_result_for_test); }
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); Sleep(400); app.paint(); Sleep(200); app.paint(); }) && SUCCEEDED(app.renderer_.draw_result_for_test);
    };
    const auto person = [](uint64_t id, const wchar_t* name, const wchar_t* game, int status) { FriendInfo info; info.id = id; info.name = name; info.game = game; info.status = status; return info; };
    app.friends_.friends = {person(76561190000000001, L"Celina", L"Stardew Valley", 1), person(76561190000000002, L"Marek", L"", 1), person(76561190000000003, L"Ola", L"", 0)};
    app.settings_.home_layout = AppSettings::HomeLayout::blades;
    app.buildShelves(); app.showCategory(0); settle();

    // ---- Szukaj -----------------------------------------------------------------------------------------
    const auto type = [&](std::wstring_view words) { for (const wchar_t c : words) app.onCharacter(c); app.updateSearch(); };
    const auto rowOf = [&](desktop_ui::QuickItem::Kind kind) {
        for (size_t i = 0; i < app.finder_.rows.size(); ++i) if (app.finder_.rows[i].item >= 0 && app.finder_.items[static_cast<size_t>(app.finder_.rows[i].item)].kind == kind) return static_cast<int>(i);
        return -1;
    };
    using Kind = desktop_ui::QuickItem::Kind;
    app.openSearch(); settle();
    if (!app.finderShown() || !app.finder_.rows.empty() || !capture(L"search-empty.png")) return 29001;
    app.quickSettings(L"motyw", 3); // The index lives as long as the search: the values may be others the next time.
    if (app.quick_hits_.empty()) return 29090;
    app.openSearch();
    if (!app.quick_hits_.empty()) return 29091;
    type(L"cel");
    // Two games, a collection, a friend, all under Wszystko; the best match has the focus.
    if (app.finder_.rows.empty() || app.finder_.rows[0].card != 0 || app.cards_[0].game.name != L"Celeste" || rowOf(Kind::section) < 0 || rowOf(Kind::person) < 0 || app.finderItem()) return 29002;
    if (!capture(L"search.png")) return 29003;
    // Right to the actions and through them; Left back to the list.
    app.navigate(1, true);
    if (app.finder_.action != 0 || !app.finderActions()) return 29004;
    app.navigate(1, true); app.changeCategory(1);
    if (app.finder_.action != 3) return 29005;
    if (!capture(L"search-action.png")) return 29006;
    const bool loved = app.isFavorite(app.cards_[0].game);
    app.enterDown(false); app.enterUp(); // Ulubione, without leaving.
    if (app.isFavorite(app.cards_[0].game) == loved || !app.finderShown() || app.finder_.action != 3) return 29007;
    app.navigate(-1, true); app.navigate(-1, true);
    if (app.finder_.action != -1) return 29008;
    // A collection opens; the way back finds the search as it was.
    const int own = rowOf(Kind::section);
    app.finderFocus(own, false); settle();
    if (!app.finderItem() || app.acceptHoldsForMenu() || !capture(L"search-collection.png")) return 29009;
    app.openContextMenu();
    if (app.menu_open_) return 29010;
    app.enterDown(false); app.enterUp(); settle();
    if (app.screen_ != ScreenMode::library) return 29011;
    app.back(); settle();
    if (app.screen_ == ScreenMode::library) return 29012;
    if (!app.finderShown()) { app.openSearch(); type(L"cel"); }
    // Details and back: the same game keeps the focus.
    app.finderFocus(0, false);
    const auto key = gameKey(app.cards_[app.selected_].game);
    app.finderAct(finder::Act::details); settle();
    if (app.screen_ != ScreenMode::details) return 29013;
    app.back(); settle();
    if (!app.finderShown() || app.search_query_ != L"cel" || app.finderItem() || gameKey(app.cards_[app.selected_].game) != key || app.finder_.rows[static_cast<size_t>(app.finder_.focus)].card != static_cast<int>(app.selected_)) return 29014;
    // The chips: only groups with something in them, by LB and RB or a click.
    app.finderGroupStep(1);
    if (app.finder_.group != finder::games || app.finder_.rows.size() != app.cards_.size()) return 29015;
    app.finderGroupStep(1);
    if (app.finder_.group != finder::collections) return 29016;
    app.paint();
    if (captures) {
        const auto view = app.renderer_.viewport();
        for (float y = 0; y < view.height && app.finder_.group != finder::everything; y += 6)
            for (float x = 0; x < view.width; x += 12)
                if (app.renderer_.finderChip(x, y) == finder::everything) { app.click((x + 4) * view.scale, (y + 4) * view.scale, false); break; }
        if (app.finder_.group != finder::everything) return 29017;
    }
    app.back(); app.openSearch(); type(english ? L"sound" : L"dźwięk");
    if (rowOf(Kind::setting) < 0) return 29018;
    app.finderFocus(rowOf(Kind::setting), false);
    if (!capture(L"search-settings.png")) return 29019;
    app.enterDown(false); app.enterUp(); settle();
    if (!app.settingsOpen()) return 29020;
    app.back(); app.back(); app.showCategory(0);
    app.openSearch(); type(L"qqqq");
    if (!app.cards_.empty() || rowOf(Kind::section) >= 0 || !capture(L"search-nothing.png")) return 29021;
    app.back();
    for (const auto shape : {AppSettings::SearchArt::square, AppSettings::SearchArt::landscape, AppSettings::SearchArt::poster}) {
        app.settings_.search_art = shape; app.openSearch(); type(L"e"); settle();
        if (app.finder_.rows.size() < 5) return 29022;
        if (shape == AppSettings::SearchArt::poster && !capture(L"search-posters.png")) return 29023;
        app.back();
    }
    app.settings_.search_art = AppSettings::SearchArt::square;
    // Mistakes in a name: the game all the same, and the page says so.
    app.openSearch(); type(L"celetse"); settle();
    if (app.cards_.empty() || app.cards_[0].game.name != L"Celeste" || app.searchNote(app.cards_[0].game).empty() || !capture(L"search-typo.png")) return 29024;
    app.back(); app.openSearch(); type(L"celinna"); // A friend's name too, when nothing else answers.
    if (rowOf(Kind::person) < 0) return 29025;
    app.back();
    // Okładki: full-width covers. Neither pad nor mouse can reach a hidden action.
    app.settings_.search_look = AppSettings::SearchLook::covers;
    for (const auto shape : {AppSettings::SearchArt::poster, AppSettings::SearchArt::square, AppSettings::SearchArt::landscape}) {
        app.settings_.search_art = shape; app.openSearch(); type(L"e"); settle();
        const auto layout = app.finderLayout();
        const int columns = layout.columns();
        if (app.finder_.covers < columns + 1 || app.finder_.covers > 2 * columns || layout.row(0, 0).right > layout.row(1, 0).left || layout.row(columns - 1, 0).right > layout.listRight() + 1) return 29026;
        { // Two rows whole on the screen, and a longer page of them still ends on a whole row.
            auto many = layout; many.covers = 6 * columns;
            const float end = many.reveal(4 * columns - 1, many.covers, 0);
            if (many.row(2 * columns - 1, 0).bottom > many.listBottom() + 0.5f || many.row(4 * columns - 1, end).bottom > many.listBottom() + 0.5f || std::abs(std::remainder(end, many.coverStep())) > 0.5f) return 29037;
            finder::Layout list{layout.width, layout.height};
            const int whole = static_cast<int>(std::round((list.room() + finder::Layout::row_gap) / (list.rowHeight() + finder::Layout::row_gap)));
            if (std::abs(list.row(whole - 1, 0).bottom - list.listBottom()) > 0.5f) return 29038;
        }
        app.navigate(1, true);
        if (app.finder_.focus != 1 || app.finder_.action != -1) return 29027;
        app.navigate(-1, true); app.changeCategory(1);
        if (app.finder_.focus != std::min(columns, app.finder_.covers - 1)) return 29028;
        app.changeCategory(-1); settle();
        if (app.finder_.focus != 0 || !capture(shape == AppSettings::SearchArt::poster ? L"search-covers-posters.png" : shape == AppSettings::SearchArt::square ? L"search-covers-squares.png" : L"search-covers-wide.png")) return 29029;
        for (int i = 0; i < columns; ++i) app.navigate(1, true);
        if (app.finder_.action != -1 || app.finder_.focus != columns - 1 || layout.hasPreview()) return 29030;
        if (layout.listRight() != layout.width - finder::Layout::margin || !app.finderActionList().empty()) return 29031;
        const auto last = layout.row(columns - 1, 0);
        const float x = last.right - 10, y = (last.top + last.bottom) * 0.5f;
        if (layout.hitAction(x, y, 4) != -1 || layout.hitRow(x, y, app.finder_.covers, 0) != columns - 1) return 29032;
        app.navigate(-1, true);
        if (app.finder_.action != -1 || app.finder_.focus != columns - 2) return 29033;
        app.back();
    }
    app.openSearch(); type(L"cel"); settle();
    // Under the covers the rest stands in rows; down reaches them and up comes back.
    app.changeCategory(1);
    if (!app.finderItem() || app.finder_.focus != app.finder_.covers || !capture(L"search-covers-rows.png")) return 29034;
    app.changeCategory(-1);
    if (app.finderItem()) return 29035;
    app.back(); app.openSearch(); app.settings_.search_art = AppSettings::SearchArt::poster; type(L"celetse"); settle();
    if (app.finder_.covers != 1 || !capture(L"search-covers-typo.png")) return 29036;
    app.back();
    app.settings_.search_look = AppSettings::SearchLook::list; app.settings_.search_art = AppSettings::SearchArt::square;
    // Quick 1-click "Zainstalowane" toggle in TV Szukaj (mouse and pad/keyboard).
    {
        Game uninstalled;
        uninstalled.app_id = 29200; uninstalled.name = L"Niezainstalowana Epicka"; uninstalled.installed = false;
        app.installed_library_.push_back(uninstalled);
        app.settings_.show_uninstalled = true;
        app.buildShelves();
        app.openSearch(); type(L"epicka"); settle();
        if (app.cards_.size() != 1) return 29201;
        if (!capture(L"search-installed-toggle-off.png")) return 29206;
        const auto layout = app.finderLayout();
        const auto toggle = layout.installedToggle();
        const float scale = app.renderer_.viewport().scale;
        app.mouse_transition_until_ = 0;
        app.click((toggle.left + toggle.right) * 0.5f * scale, (toggle.top + toggle.bottom) * 0.5f * scale, false);
        settle();
        if (app.settings_.show_uninstalled || !app.cards_.empty()) return 29202;
        if (!capture(L"search-installed-toggle-on.png")) return 29203;
        // Up from empty results lands straight on the toggle; Accept brings all games back.
        app.changeCategory(-1);
        if (!app.finder_.installed_focus || app.grid_back_focus_) return 29204;
        if (!capture(L"search-installed-toggle-focus.png")) return 29207;
        app.launch();
        settle();
        if (!app.settings_.show_uninstalled || app.cards_.size() != 1) return 29205;
        // F6 toggles installed-only directly from anywhere in Szukaj.
        app.focusLibraryControls(); settle();
        if (app.settings_.show_uninstalled || !app.cards_.empty()) return 29208;
        app.focusLibraryControls(); settle();
        if (!app.settings_.show_uninstalled || app.cards_.size() != 1) return 29209;
        app.installed_library_.pop_back();
        app.buildShelves();
        app.back();
    }

    // ---- Szczegóły w oknie --------------------------------------------------------------------------------
    app.showCategory(0); settle();
    app.settings_.details_window = true;
    const auto shown_game = app.cards_[0].game;
    if (captures) { // In one capture: the home it lies over is kept from the frame before.
        if (!app.renderer_.captureForTest(std::filesystem::path(folder) / L"details-window.png", [&] {
                app.paint(); Sleep(300); app.renderer_.armScene(); app.paint();
                app.openDetails(shown_game); told(); settle(); app.detail_ = 1; app.paint(); Sleep(400); app.paint(); app.paint();
            })) return 29030;
    } else { app.openDetails(shown_game); settle(); }
    if (!app.detailsWindow() || app.details_window_progress_ < 1 || app.detailsView().width >= app.renderer_.viewport().width * 1.2f) return 29031;
    {
        // The second button under the pointer: the canvas is the card's.
        const auto view = app.renderer_.viewport();
        const details_modal::Layout card{view.width, view.height};
        const auto items = app.detailsLayout().items(app.detailsActions());
        const auto play = std::find_if(items.begin(), items.end(), [](const auto& item) { return item.action == 0; });
        if (play == items.end()) return 29033;
        const float x = card.card().left + (play->rect.left + 8) * card.scale(), y = card.card().top + (play->rect.top + 8) * card.scale();
        const auto [px, py] = app.detailsPoint(x, y);
        if (app.detailsLayout().hit(app.detailsActions(), px, py) != 0) return 29034;
        app.click(8 * view.scale, 8 * view.scale, false); // Beside the card.
    }
    if (app.screen_ == ScreenMode::details) return 29035;
    app.settings_.details_window = false;

    // ---- The side panel -----------------------------------------------------------------------------------
    app.settings_.panel_combined = true; app.showCategory(0); settle();
    app.toggleFriendsDrawer(); settle();
    if (!app.friends_open_ || !app.panelCombined() || app.panelSection() != Section::widgets || app.panelShortcuts().empty()) return 29040;
    if (!capture(L"panel-widgets.png")) return 29041;
    const auto items = app.panelItems();
    if (std::any_of(items.begin(), items.end(), [](const auto& item) { return item.section == Section::game; })) return 29042; // Nothing runs.
    app.panelStep(1); settle();
    if (app.panelSection() == Section::widgets) return 29043;
    // Every section shows.
    for (const auto& item : items) {
        if (side_panel::atFoot(item.section)) continue;
        app.panelShow(item.section); settle();
        if (app.panelSection() != item.section) return 29044;
        const wchar_t* name = item.section == Section::audio ? L"panel-audio.png" : item.section == Section::controllers ? L"panel-pads.png" : item.section == Section::screenshots ? L"panel-shots.png" :
                              item.section == Section::friends ? L"panel-friends.png" : item.section == Section::power ? L"panel-power.png" : item.section == Section::network ? L"panel-network.png" : nullptr;
        if (name && !capture(name)) return 29045;
    }
    {   // Znajomi: cards as in the other sections, and no Back: nothing where it was, nothing to land on.
        const auto steam = [&](std::vector<FriendInfo> people) {
            auto message = std::make_unique<FriendsMessage>();
            message->generation = app.friends_generation_; message->result.friends = std::move(people);
            app.onFriends(std::move(message));
        };
        std::vector<FriendInfo> people{{76561198000000001ULL, L"Ala", L"Hades II", L"", 1}, {76561198000000002ULL, L"Kuba", L"", L"", 1}, {76561198000000003ULL, L"Ola", L"", L"", 0}};
        people[0].app_id = 1145350; people[0].lobby = 109775240912345678ULL;
        app.panelShow(Section::friends); app.panel_.rail = -1; settle();
        steam(people); app.friends_back_ = false; app.friends_cursor_ = 0; settle();
        if (app.friends_.friends.size() != 3 || !capture(L"panel-friends-list.png")) return 29112;
        if (!app.drawer_glide_.valid || std::abs(app.drawer_glide_.box.left.value - drawer_page::margin) > 0.5f) return 29113;
        if (app.friendsListHit(0, 42, 56, true)) return 29114;
        app.friendsListClick(0, 42, 56, true);
        if (!app.friends_open_ || app.panelSection() != Section::friends) return 29115;
        app.friendsMove(-1);
        if (app.friends_back_ || app.friends_cursor_ != 0) return 29116;
        steam({}); settle();
        if (!app.friends_.friends.empty() || app.drawer_glide_.valid) return 29117;
        app.friendsAccept();
        if (!app.friends_open_ || app.panelSection() != Section::friends) return 29118;
    }
    {   // Kontrolery: a card for each pad, its photo, and its buttons; disconnecting is asked first.
        using drawer_page::Id;
        const auto kept = app.connected_pads_;
        const auto pad = [](const wchar_t* id, const wchar_t* name, devices::Picture picture, std::optional<int> battery, const wchar_t* address) {
            devices::Controller one; one.id = id; one.name = name; one.picture = picture; one.battery = battery; one.bluetooth_id = address; one.bluetooth = *address;
            one.connection = *address ? L"Bluetooth" : L"USB"; return one;
        };
        app.connected_pads_ = {pad(L"a", L"DualSense Wireless Controller", devices::Picture::dualsense, 80, L"aa")};
        app.connected_pads_[0].player_index = 1; app.connected_pads_[0].led_color = 0x2D6BFF;
        app.panelShow(Section::controllers); app.panel_.rail = -1; settle();
        const auto cards = [&] { return std::count_if(app.drawer_page_.rows.begin(), app.drawer_page_.rows.end(), [](const auto& row) { return row.kind == drawer_page::Kind::pad; }); };
        if (cards() != 1 || app.drawer_page_.rows[0].actions != std::vector{Id::pad_options, Id::pad_link} || app.drawer_page_.rows[0].player != 1 || app.drawer_page_.rows[0].value != 80) return 29090;
        app.drawer_page_.focus = 0; app.drawerPageMove(1, 0);
        if (app.drawer_page_.rows[0].chosen != 1 || !capture(L"panel-pads-one.png")) return 29091;
        app.drawerPageAccept();
        if (!app.drawer_page_.rows[0].danger || app.drawer_page_.rows[0].options[1] != L"Na pewno?" || !capture(L"panel-pads-sure.png")) return 29092;
        app.drawerPageMove(-1, 0);
        if (app.drawer_page_.rows[0].danger) return 29093; // Moved away: not asked any more.
        app.connected_pads_.push_back(pad(L"b", L"Xbox Wireless Controller", devices::Picture::xbox, 35, L""));
        app.panelShow(Section::controllers); app.panel_.rail = -1; settle();
        if (cards() != 2 || app.drawer_page_.rows[1].actions != std::vector{Id::pad_options} || !capture(L"panel-pads-two.png")) return 29094;
        app.connected_pads_.push_back(pad(L"c", L"Nintendo Switch Pro Controller", devices::Picture::switch_pro, std::nullopt, L"cc"));
        app.connected_pads_.push_back(pad(L"d", L"DUALSHOCK 4 Wireless Controller", devices::Picture::dualshock4, 10, L"dd"));
        app.connected_pads_[3].connected = false;
        app.panelShow(Section::controllers); app.panel_.rail = -1; settle();
        if (cards() != 4 || !app.drawer_page_.rows[3].compact || app.drawer_page_.rows[3].options.back() != L"Połącz" || !capture(L"panel-pads-four.png")) return 29095;
        if (drawer_page::Layout{app.drawer_page_, 0, 900}.maxScroll() > 0) return 29096;
        // A click on a card, beside its buttons: a connected pad's options; one that is away keeps the panel.
        const auto press = [&](int row) {
            const auto card = drawer_page::Layout{app.drawer_page_, 0, app.drawerViewport().height}.row(row);
            app.drawerPageClick(card.left + 40, card.top + 24);
        };
        press(3);
        if (!app.friends_open_ || app.settingsOpen()) return 29097;
        press(1); settle();
        if (app.friends_open_ || !app.settingsOpen() || !app.settings_state_.at(settings_ui::Page::controllers) || !capture(L"panel-pads-options.png")) return 29098;
        app.back(); settle();
        if (app.settingsOpen()) return 29099; // Back where it was asked for.
        app.toggleFriendsDrawer(); app.panelShow(Section::controllers); app.panel_.rail = -1; settle();
        press(0);
        if (!app.dualsense_.setup.open) return 29110;
        app.dualsense_.setup = {};
        app.toggleFriendsDrawer(); settle();
        if (!app.friends_open_) return 29111;
        app.connected_pads_ = kept;
    }
    {   // Muzyka: a large cover, the bar and the buttons; no list of tracks.
        using drawer_page::Id;
        const auto rows = [&] { std::vector<Id> ids; for (const auto& row : app.drawer_page_.rows) ids.push_back(row.id); return ids; };
        app.panelShow(Section::music); app.panel_.rail = -1; settle();
        if (rows() != std::vector{Id::player, Id::soundtrack} || !app.drawer_page_.rows[0].compact || !capture(L"panel-music-empty.png")) return 29100;
        app.media_ = {};
        app.media_.active = app.media_.playing = app.media_.can_play_pause = app.media_.can_next = app.media_.can_previous = true;
        app.media_.title = L"Midnight City"; app.media_.artist = L"M83"; app.media_.app_name = L"Spotify";
        app.media_.cover = std::make_shared<const std::vector<uint8_t>>(pngFixture(150, 640, 640));
        app.drawerPageRepaint(); settle();
        if (rows() != std::vector{Id::player, Id::soundtrack} || app.drawer_page_.rows[0].maximum != 3) return 29101; // Its volume is its own.
        app.paint(); Sleep(120); app.paint();
        if (!capture(L"panel-music-other-player.png")) return 29102;
        app.media_ = {};
        const auto kept = app.music_.session.current_album;
        auto& album = app.music_.session.current_album;
        album.id = "test"; album.title = L"Hades: Original Soundtrack"; album.tracks.resize(3);
        app.drawerPageRepaint(); settle();
        if (rows() != std::vector{Id::player, Id::music_volume, Id::soundtrack} || app.drawer_page_.rows[0].compact || app.drawer_page_.rows[0].maximum != 1 || app.drawer_page_.rows[0].chosen != 0 || !capture(L"panel-music-last.png")) return 29103;
        album = kept;
        app.drawerPageRepaint();
    }
    // Left from the contents: the rail; Up and Down there change the section; Right goes back in.
    app.panelShow(Section::widgets); app.panel_.shortcut = 0;
    app.navigate(-1, true);
    if (app.panel_.rail < 0) return 29046;
    app.friendsMove(1);
    if (app.panelSection() == Section::widgets || !capture(L"panel-rail.png")) return 29047;
    app.navigate(1, true);
    if (app.panel_.rail >= 0) return 29048;
    app.panelShow(Section::widgets); settle();
    if (!capture(L"panel-icons-left.png")) return 29049;
    app.back(); settle();
    if (app.friends_open_) return 29050;
    // Two games run: their cards stand beside the game's section.
    const auto now = GetTickCount64();
    const Game first = app.cards_[0].game, second = app.cards_[1].game;
    app.game_sessions_.try_emplace(gameKey(first), now).first->second.observe(GameActivity::running, now);
    app.game_sessions_.try_emplace(gameKey(second), now - 60000).first->second.observe(GameActivity::running, now - 60000);
    app.toggleFriendsDrawer(); app.panelStart(); settle(); // As it opens over a game: on the list of the games.
    if (app.panelSection() != Section::game || app.panel_.games.size() != 2 || app.panel_.recent != 0 || app.panel_.rail >= 0) return 29051;
    app.navigate(1, true); app.navigate(1, true); // Over the rail to the section's own rows.
    if (app.panel_.recent >= 0 || app.panel_.rail >= 0) return 29051;
    if (!capture(L"panel-game.png")) return 29052;
    app.navigate(-1, true); app.navigate(-1, true); // The rail, then the cards beyond it.
    if (app.panel_.recent < 0) return 29053;
    app.friendsMove(1); settle(); // One under another.
    if (app.panel_.recent != 1 || !capture(L"panel-game-cards.png")) return 29054;
    {   // Held, it asks whether to close the game; Back or moving on takes the question back.
        const auto running = app.game_sessions_.size();
        if (!app.dashboardPress(2, true, 1000)) return 29056;
        app.dashboardPollHold(1300);
        if (!app.panel_.asked.empty() || app.panel_.press != 2) return 29056;
        app.dashboardPollHold(1700);
        if (!app.dashboardPress(2, false, 1800) || app.panel_.press) return 29056; // Let go: neither the game nor its end.
        settle();
        if (app.panel_.asked.empty() || app.game_sessions_.size() != running || !capture(L"panel-game-asked.png")) return 29057;
        app.back();
        if (!app.panel_.asked.empty() || app.panel_.recent != 1) return 29058;
        app.dashboardPress(2, true, 2000); app.dashboardPollHold(2700); app.dashboardPress(2, false, 2800);
        app.panelMove(0, -1);
        if (!app.panel_.asked.empty() || app.panel_.recent != 0) return 29058;
    }
    {   // A limit for one game does not bring the forgotten global one back.
        const auto kept = app.settings_;
        app.settings_.fps_limiter = false; app.settings_.fps_limit = 60;
        app.limiterForOneGame(); app.settings_.fps_game_limits["steam:1"] = 30;
        if (app.gameFpsLimit("steam:1") != 30 || app.gameFpsLimit("steam:2") != 0) return 29059;
        app.settings_ = kept;
    }
    app.back();
    if (app.panel_.recent >= 0 || !app.friends_open_) return 29055;
    app.back(); settle();
    // The separate widgets: the game in play stands first, then a row of icons that starts with the screenshot.
    app.closeFriends(); app.settings_.panel_combined = false; app.toggleFriendsDrawer();
    app.overlay_target_ = GameWindow{window, {}, gameKey(first)};
    app.next_overlay_poll_ = GetTickCount64() + 60'000; // There is no such window: the overlay would be closed again.
    app.dashboard_tile_ = app.dashboardLayout().items.front().source;
    settle();
    {
        const auto tiles = app.dashboardLayout().items;
        if (tiles.size() < 6 || tiles[0].id != "game" || tiles[0].size != widgets::Size::wide ||
            std::any_of(tiles.begin(), tiles.end(), [](const auto& item) { return item.id == "capture"; }) || app.dashboardGameTools() != std::vector{drawer_page::Id::capture, drawer_page::Id::close} || app.dashboard_tile_ != tiles[0].source) return 29071;
        for (size_t i = 1; i < 4; ++i) if (tiles[i].size != widgets::Size::icon || tiles[i].box.top != tiles[1].box.top) return 29072;
        if (!capture(L"widgets-game.png")) return 29073;
        struct Recording final : clip_recorder::Recorder {
            clip_recorder::State state() const override { return clip_recorder::State::recording; }
            std::optional<std::filesystem::path> save(const std::filesystem::path&) override { return std::nullopt; }
        };
        app.clips_.recorder = std::make_shared<Recording>(); // Klip beside the screenshot while the game is recorded.
        const auto with_clip = app.dashboardLayout().items;
        settle();
        if (with_clip.size() != tiles.size() || app.dashboardGameTools() != std::vector{drawer_page::Id::capture, drawer_page::Id::clip, drawer_page::Id::close}) return 29080;
        // Right walks along the buttons, then the tile is left as before; Left comes back to it.
        app.dashboardMove(1, 0); app.dashboardMove(1, 0);
        if (app.dashboard_tool_ != 1 || app.dashboard_tile_ != tiles[0].source || !capture(L"widgets-game-clip.png")) return 29081;
        app.dashboardMove(-1, 0); app.dashboardMove(-1, 0);
        if (app.dashboard_tool_ != -1 || app.dashboard_tile_ != tiles[0].source) return 29082;
        app.dashboardMove(1, 0); app.dashboardMove(0, 1);
        if (app.dashboard_tool_ != -1 || app.dashboard_tile_ == tiles[0].source) return 29083;
        app.dashboard_tile_ = tiles[0].source;
        // Placed by hand and shown, the widget is there as well; hidden, only the button.
        app.settings_.widget_layout = {{"capture", widgets::Size::icon, true}};
        if (app.dashboardLayout().find(static_cast<int>(friends_layout::dashboard::Tile::capture)) || app.dashboardGameTools().empty()) return 29084;
        app.settings_.widget_layout = {{"capture", widgets::Size::icon, false}};
        if (!app.dashboardLayout().find(static_cast<int>(friends_layout::dashboard::Tile::capture))) return 29085;
        app.settings_.widget_layout.clear();
        app.clips_.recorder.reset();
        // Arranging keeps what is seen.
        const auto saved = app.settings_.widget_layout;
        app.dashboardEdit(true);
        const auto arranged = app.dashboardLayout().items;
        if (arranged.size() < tiles.size() || !app.gameWidgetsPlaced()) return 29074;
        for (size_t i = 0; i < tiles.size(); ++i) if (arranged[i].id != tiles[i].id || arranged[i].size != tiles[i].size) return 29075;
        app.dashboardEdit(false);
        app.settings_.widget_layout = saved;
        app.dashboard_tile_ = tiles[0].source;
        app.overlay_target_.reset(); app.next_overlay_poll_ = 0;
        app.dashboardActivate(app.dashboard_tile_); settle(); // Its page: pause, close, the frame limit.
        if (app.drawer_page_.page != drawer_page::Page::game || app.drawer_page_.rows.size() < 3 || !capture(L"widgets-game-page.png")) return 29076;
        app.friendsBack(); settle();
        if (app.drawer_page_ || !app.friends_open_) return 29077;
        app.game_sessions_.clear(); settle(); if (!capture(L"widgets-game-gone.png")) return 29079; // The game ends: its widget goes and the focus with it to the first one.
        if (!app.friends_open_ || !app.dashboardLayout().find(app.dashboard_tile_)) return 29078;
        app.closeFriends();
    }
    app.game_sessions_.clear(); app.settings_.panel_combined = false;

    // ---- Settings -----------------------------------------------------------------------------------------
    app.showCategory(0); app.openSettings();
    app.settings_state_.selectCategory(static_cast<int>(settings_ui::Category::appearance)); app.buildSettingsRows();
    if (!app.settingsOpen()) return 29060;
    app.settingsPicture(settings_ui::Id::panel_mode, 0); settle(); // Its cards are on the theme studio's page of the bar.
    if (!app.settings_.panel_combined) return 29062;
    app.settingsPicture(settings_ui::Id::details_mode, 1);
    if (!app.settings_.details_window || !capture(L"settings-details.png")) return 29064;
    app.settingsPicture(settings_ui::Id::menu_dialog, 2); settle();
    if (app.menuLook() != 2 || !capture(L"settings-menu.png")) return 29070;
    app.settingsPicture(settings_ui::Id::menu_dialog, 1);
    if (app.menuLook() != 1) return 29071;
    app.settings_.panel_combined = app.settings_.details_window = false;
    app.settings_.settings_icons_top = true; app.settingsChanged(); app.buildSettingsRows(); settle();
    if (!app.settingsIconsOnTop() || !capture(L"settings-icons-top.png")) return 29065;
    const int category = app.settings_state_.category;
    app.settingsShoulder(1); settle();
    if (app.settings_state_.category == category || !capture(L"settings-icons-top-next.png")) return 29066;
    app.settings_.settings_icons_top = false; app.settingsChanged();
    // The bottom hints stand on the picture; with the option off, on their glass pill.
    app.settings_state_.selectCategory(category); app.buildSettingsRows(); settle();
    if (!app.settings_.hints_clean || !capture(L"hints-clean.png")) return 29195;
    app.settings_.hints_clean = false; app.settingsChanged(); settle();
    if (!capture(L"hints-pill.png")) return 29196;
    app.settings_.hints_clean = true; app.settingsChanged();
    app.settings_.glass_rgb = 0x2A6FB0; app.settings_.glass_rgb_level = 0.6f; app.settingsChanged();
    app.back(); app.back(); app.showCategory(0); settle();
    if (!capture(L"glass-tint.png")) return 29067;
    app.settings_.panel_combined = true; app.toggleFriendsDrawer(); settle();
    if (!capture(L"glass-tint-panel.png")) return 29068;

    // ---- The window: Ctrl+K with the buttons of its rows, the pictured settings ------------------------------
    app.closeFriends(); app.settings_.panel_combined = false; app.settings_.glass_rgb = 0; app.settingsChanged();
    app.desktop_mode_ = true; app.screen_ = ScreenMode::shelves; app.buildDesktopSidebar(); app.rebuildCards(true); settle();
    app.friends_.friends = {person(76561190000000001, L"Celina", L"Stardew Valley", 1)}; // The panel asked for them anew.
    app.desktopQuickOpen();
    app.desktop_quick_.query = L"cel"; app.desktopQuickUpdate();
    const auto has = [&](Kind kind) { return std::any_of(app.desktop_quick_.items.begin(), app.desktop_quick_.items.end(), [&](const auto& item) { return item.kind == kind; }); };
    if (app.desktop_quick_.items.empty() || app.desktop_quick_.items[0].title != L"Celeste" || !has(Kind::section) || !has(Kind::person)) return 29080;
    app.desktopQuickKey(VK_TAB); app.desktopQuickKey(VK_TAB);
    if (app.desktop_quick_.action != 1 || !capture(L"window-search.png")) return 29081;
    const Game wanted = shown_game;
    app.desktop_quick_.query = wanted.name; app.desktopQuickUpdate();
    const bool starred = app.isFavorite(wanted);
    for (int i = 0; i < 4; ++i) app.desktopQuickKey(VK_TAB);
    if (app.desktop_quick_.action != 3) return 29082;
    app.desktopQuickKey(VK_RETURN);
    if (app.isFavorite(wanted) == starred) return 29083;
    if (app.desktop_quick_.open) app.desktopQuickClose();
    app.openSettings(); app.settings_state_.selectCategory(static_cast<int>(settings_ui::Category::appearance)); app.buildSettingsRows();
    if (!app.revealSetting(settings_ui::Id::menu_dialog) || !capture(L"window-settings-menu.png")) return 29084;
    return 0;
}
