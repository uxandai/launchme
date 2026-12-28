#include <xinput.h>

int LauncherUiTest::glanceHub(HWND window, bool live) {
    Launcher app; app.settings_.home_top = AppSettings::HomeTop::categories; app.settings_.quick_bar_fold = false; app.settings_.panel_combined = false;
    app.hwnd_ = window; app.execute_ = fakeExecute;
    app.browse_ = [](const std::wstring& url) { dispatched.push_back(url); };
    app.overlay_backend_.foreground = [window] { return window; };
    app.settings_.launch_animation = false;
    if (!app.renderer_.initialize(window)) return 6000;
    auto library = std::make_unique<LibraryMessage>(); library->account = 1;
    const uint32_t live_ids[] = {570,730,440,620,4000,646570,1145360,1091500};
    const wchar_t* live_names[] = {L"Dota 2",L"Counter-Strike 2",L"Team Fortress 2",L"Portal 2",L"Garry's Mod",L"Slay the Spire",L"Hades",L"Cyberpunk 2077"};
    for (uint32_t i = 0; i < 8; ++i) { Game game{live ? live_ids[i] : 100+i,live ? live_names[i] : L"Game "+std::to_wstring(i)}; game.last_played = 1000-i; library->games.push_back(game); }
    app.onLibrary(std::move(library)); app.showCategory(0); app.navigate(2);
    app.snapCardsForTransition(); app.detail_ = 1;
    for (size_t i = 0; i < app.cards_.size(); ++i) app.renderer_.setCover(i,pngFixture(static_cast<uint8_t>(30+i*20),64,64),{});
    app.renderer_.setHero(app.selected_,pngFixture(90,320,180));
    const auto capture = [&](const wchar_t* name, bool settled = true) {
        if (settled) for (int i = 0; i < 40; ++i) app.tickGlance(0.025f);
        wchar_t folder[4096]{};
        if (!GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR",folder,4096)) return true;
        return app.renderer_.captureForTest(std::filesystem::path(folder)/name,[&] { app.paint(); });
    };
    if (!app.glanceAvailable() || !capture(L"glance-home.png")) return 6001;
    app.paint();
    if (!app.renderer_.glance_frosted_for_test) return 6100;
    app.renderer_.setGlass(0); app.paint();
    if (app.renderer_.glance_frosted_for_test) return 6101;
    app.renderer_.setGlass(0.7f);
    // Neither vertical direction adds the shortcut to the shelf's focus order.
    ViewContext hints;
    app.inputHints(hints); if (hints.hints.empty()) return 6002;
    app.changeCategory(-1);
    if (app.glanceOpen() || !app.quick_open_) return 6003;
    app.inputHints(hints); if (!hints.hints.empty() || app.glanceAvailable()) return 6004;
    app.quick_progress_ = 1;
    if (!capture(L"glance-bottom-menu.png")) return 6005;
    app.closeQuick(); app.quick_progress_ = 0.4f;
    app.inputHints(hints); if (!hints.hints.empty()) return 6006;
    if (!app.glanceAvailable(true) || app.glanceAvailable() || app.glance_shortcut_progress_!=0) return 6120;
    app.tickGlance(0.075f);
    if (app.glance_shortcut_progress_<=0 || app.glance_shortcut_progress_>=1 || !capture(L"glance-menu-fade-quarter.png",false)) return 6121;
    const auto quarter = app.glance_shortcut_progress_;
    app.tickGlance(0.075f);
    if (app.glance_shortcut_progress_<=quarter || app.glance_shortcut_progress_>=1 || !capture(L"glance-menu-fade-half.png",false)) return 6122;
    app.quick_open_ = true; app.tickGlance(0.016f);
    if (app.glance_shortcut_progress_!=0) return 6123; // Reopening midway resets the next fade-in.
    app.quick_open_ = false;
    app.quick_progress_ = 0;
    app.inputHints(hints); if (hints.hints.empty()) return 6007;
    app.changeCategory(1); if (app.glanceOpen()) return 6008;
    app.showCategory(0); app.navigate(2-static_cast<int>(app.selected_));
    const auto selected = app.selected_;

    std::string feed = "{\"new_releases\":{\"items\":[";
    for (int i = 0; i < 9; ++i) {
        if (i) feed += ',';
        feed += "{\"id\":"+std::to_string(700+i)+",\"name\":\"Nowa przygoda "+std::to_string(i+1)+"\",\"large_capsule_image\":\"https://shared.akamai.steamstatic.com/fixture.jpg\"}";
    }
    feed += "]},\"coming_soon\":{\"items\":[]}}";
    const auto fixture = pngFixture(135,320,180);
    const DWORD ui_thread = GetCurrentThreadId();
    const auto wrong_thread = std::make_shared<std::atomic_bool>(false);
    if (!live) app.glance_get_ = [feed,fixture,ui_thread,wrong_thread](const std::wstring& url,const auto&,size_t) {
        if (GetCurrentThreadId() == ui_thread) wrong_thread->store(true);
        if (url.find(L"/search/results/")!=url.npos) {
            const std::string empty=R"({"success":1,"start":0,"total_count":0,"results_html":""})";
            return HttpResponse{200,{empty.begin(),empty.end()}};
        }
        // Some outlets keep their feed and their pictures at one address.
        const bool rss_feed = url.find(L"/rss") != url.npos || url.find(L"/feed") != url.npos;
        if (!rss_feed && glance::imageUrl(url)) return HttpResponse{200,fixture};
        Sleep(25);
        if (const auto at = url.find(L"appid="); at != url.npos) {
            const auto id = std::stoul(url.substr(at+6));
            const std::string json = "{\"appnews\":{\"appid\":"+std::to_string(id)+",\"newsitems\":[{\"appid\":"+std::to_string(id)+
                ",\"gid\":\""+std::to_string(id)+"01\",\"title\":\"Nowa aktualizacja i wydarzenie w Twojej grze\",\"url\":\"https://store.steampowered.com/news/app/"+
                std::to_string(id)+"\",\"date\":1700000000,\"feedname\":\"steam_community_announcements\"}]}}";
            return HttpResponse{200,{json.begin(),json.end()}};
        }
        if (url.find(L"/api/") != url.npos) return HttpResponse{200,{feed.begin(),feed.end()}};
        const bool gry = url.find(L"gry-online") != url.npos, features = url.find(L"/features") != url.npos, action = url.find(L"cdaction") != url.npos;
        const std::string site = gry ? "https://www.gry-online.pl/" : action ? "https://cdaction.pl/" : "https://www.eurogamer.pl/", picture = gry ? "https://www.gry-online.pl/a.jpg" : action ? "https://cdaction.pl/a.jpg" : "https://assetsio.gnwcdn.com/a.jpg";
        std::string rss = R"(<rss xmlns:media="http://search.yahoo.com/mrss/"><channel>)";
        for (int i = 0; i < (features ? 2 : 4); ++i)
            rss += "<item><title>" + std::string(features ? "Jak powstają światy gier: rozmowa z twórcami" : i % 2 ? "Wielka aktualizacja dodaje tryb współpracy" : "Zapowiedziano nową część, znamy datę premiery i pierwsze szczegóły") + "</title><link>" + site + (features ? "f" : "n") + std::to_string(i) +
                "</link><description>Twórcy opowiadają, co się zmieni, kiedy zagramy i czego nauczyła ich poprzednia odsłona serii.</description><pubDate>Tue, 22 Dec 2026 " + std::to_string(10 + i + (gry ? 4 : 0)) + ":15:00 +0000</pubDate><media:content url=\"" + picture + "\"/></item>";
        rss += "</channel></rss>";
        return HttpResponse{200,{rss.begin(),rss.end()}};
    };
    const auto wait = [&] {
        const auto end = GetTickCount64()+(live ? 45000 : 5000);
        do {
            MSG message{};
            while (PeekMessageW(&message,window,glance_message,glance_message,PM_REMOVE))
                app.onGlance(std::unique_ptr<GlanceMessage>(reinterpret_cast<GlanceMessage*>(message.lParam)));
            if (!app.glance_busy_) return !wrong_thread->load();
            Sleep(5);
        } while (GetTickCount64()<end);
        return false;
    };
    const auto view = app.renderer_.viewport(); const auto tile = glance_ui::shortcut(view.width, 0, app.glanceTop());
    app.click((tile.left+30)*view.scale,(tile.top+30)*view.scale,false);
    if (!app.glanceOpen() || !app.glance_.loading || !capture(L"glance-loading.png") || !wait()) return 6009;
    if (app.glance_.section != static_cast<int>(glance::Section::owned) || app.glance_.feed.items.empty()) return 6102;
    if (!capture(L"glance-personal.png")) return 6103;
    if (live) {
        // Explicit manual capture only; CTest always uses the offline fixtures below.
        for (int section = 0; section < glance::section_count; ++section) {
            app.glanceSection(section);
            if (!wait() || app.glance_.feed.unavailable || app.glance_.feed.items.empty()) return 6050+section;
            app.glance_.focus = 0;
            if (!capture((L"glance-live-"+std::to_wstring(section)+L".png").c_str())) return 6060+section;
            const auto chips = app.glance_.feed.chips;
            for (size_t chip = 1; chip < chips.size(); ++chip) {
                app.glanceChip(static_cast<int>(chip));
                if (!wait() || app.glance_.feed.items.empty()) return 6070+section;
                if (!capture((L"glance-live-"+std::to_wstring(section)+L"-"+std::to_wstring(chip)+L".png").c_str())) return 6080+section;
            }
        }
        app.back();
        app.desktop_mode_ = true; app.screen_ = ScreenMode::shelves; app.buildDesktopSidebar(); app.rebuildCards(true);
        app.desktopPickEntry(app.desktop_entries_[static_cast<size_t>(app.desktopEntryIndex("glance"))]);
        for (const auto section : {glance::Section::news, glance::Section::upcoming}) {
            app.glanceSection(static_cast<int>(section));
            if (!wait() || !capture((L"glance-live-desktop-"+std::to_wstring(static_cast<int>(section))+L".png").c_str())) return 6090;
        }
        app.desktop_mode_ = false; return 0;
    }
    if (app.glance_.feed.games_total!=8 || app.glance_.feed.games_checked!=8 || app.glance_.feed.items[0].app_id!=100) return 6104;
    app.glance_hover_ = true;
    app.tickGlance(0.025f); // A hub does not animate the hidden shortcut.
    if (app.glance_hover_motion_.value != 0) return 6115;
    app.glance_hover_ = false;
    // Non-Steam and hidden entries cannot enter the source roster; new owners never reuse an aggregate.
    Game external{900,L"Other store"}; external.source = GameSource::gog;
    Game hidden{901,L"Hidden"}; hidden.visibility = GameVisibility::private_game;
    app.installed_library_.push_back(external); app.installed_library_.push_back(hidden);
    if (app.glanceGames().size()!=8) return 6105;
    app.installed_library_.pop_back(); app.installed_library_.pop_back();
    app.glanceSection(0); // New on Steam.
    if (!wait() || app.glance_.section!=0) return 6106;
    if (app.glance_.content_age!=0 || !app.tickGlance(0.08f) || app.glance_.appearance(0)<=0 || app.glance_.appearance(0)>=1) return 6107;
    if (!capture(L"glance-enter-mid.png",false)) return 6108;
    if (app.glance_.feed.items.size()!=9 || app.glance_.loading) return 6010;
    app.changeCategory(1); // Tabs -> first article.
    if (app.glance_.focus!=0 || !capture(L"glance-hub.png")) return 6011;
    app.navigate(1); app.accept();
    if (dispatched.empty() || dispatched.back()!=L"https://store.steampowered.com/app/701/" || app.pending_launch_) return 6012;
    // The large card takes two columns and two rows: right of it the small ones, below it the third row.
    const glance_ui::Layout layout{view.width,view.height};
    const auto grid = layout.grid(app.glance_);
    if (!grid.large || app.glance_.focus!=1 || grid.move(0,0,1,9)!=grid.at(0,2) || grid.move(1,-1,0,9)!=0 || grid.move(1,0,-1,9)!=-1 || grid.move(8,0,1,9)!=8) return 6142;
    for (int i = 0; i < 9; ++i) if (grid.at(grid.cell(i).first,grid.cell(i).second)!=i) return 6143;
    app.changeCategory(1); app.changeCategory(1);
    if (app.glance_.focus<5 || app.glance_.scroll<=0) return 6013;
    if (!app.tickGlance(0.016f) || app.glance_.drawScroll()>=app.glance_.scroll || app.glance_.drawScroll()<=0) return 6109;
    const auto moving_card = layout.visualCard(3,app.glance_);
    if (layout.hit((moving_card.left+moving_card.right)/2,(moving_card.top+moving_card.bottom)/2,app.glance_)!=3) return 6110;
    if (!capture(L"glance-scroll-mid.png",false)) return 6111;
    app.settings_.screen_transitions = false; app.tickGlance(0.016f);
    if (app.glance_.drawScroll()!=app.glance_.scroll || app.glance_.appearance(0)!=1) return 6112;
    app.settings_.screen_transitions = true;
    const auto generation = app.glance_generation_;
    app.glanceSection(1); app.glanceSection(3); app.glanceSection(2); // Only the newest pending tab matters.
    if (!wait() || app.glance_.section!=2 || app.glance_.feed.items.size()!=14 || app.glance_.feed.items[0].source!=L"GRYOnline.pl") return 6014;
    auto late = std::make_unique<GlanceMessage>(); late->generation = generation; late->feed.items.resize(1); late->feed.items[0].title = L"Old";
    app.onGlance(std::move(late));
    if (app.glance_.feed.items[0].title == L"Old") return 6015;
    const auto pictures = [&] { for (size_t i=0;i<app.glance_.feed.items.size();++i) app.renderer_.setGlanceThumbnail(i,shareImage(pngFixture(static_cast<uint8_t>(40+i*13),320,180))); };
    pictures();
    if (!capture(L"glance-news.png")) return 6015;
    // The chips: under the tabs, an arrow changes the outlet at once, the cards are the ones already read.
    if (app.glance_.feed.chips.size()!=5 || app.glance_.chip_widths.size()!=5 || app.glance_.chip()!=0) return 6144;
    app.glance_.focus = -1; app.changeCategory(1);
    if (app.glance_.focus!=-4) return 6145;
    app.navigate(1); app.navigate(1);
    if (!wait() || app.glance_.focus!=-4 || app.glance_.feed.chip!="gryonline" || app.glance_.feed.items.size()!=4 || app.glance_.feed.chips.size()!=5 || app.glance_.feed.partial) return 6146;
    pictures();
    if (!capture(L"glance-news-outlet.png")) return 6147;
    const auto first_chip = layout.chip(0,app.glance_);
    app.click((first_chip.left+6)*view.scale,(first_chip.top+6)*view.scale,false);
    if (!wait() || app.glance_.feed.items.size()!=14 || !app.glance_.feed.chip.empty()) return 6148;
    // The calendar: its months as chips, each game with the leaf of its day.
    app.glanceSection(1); if (!wait()) return 6130;
    const auto show = [&](const char* chip) {
        SYSTEMTIME now{}; GetLocalTime(&now);
        const auto today = std::chrono::sys_days(std::chrono::year(now.wYear)/now.wMonth/now.wDay);
        std::vector<glance::Item> found;
        const auto add = [&](const wchar_t* title, glance::ReleasePrecision precision, int days, int rank, bool recent = false) {
            glance::Item item; item.title = title; item.app_id = static_cast<uint32_t>(800+found.size()); item.url = L"https://store.steampowered.com/app/"+std::to_wstring(item.app_id)+L"/";
            const std::chrono::year_month_day day{today+std::chrono::days(days)};
            item.release.precision = precision; item.release.year = int(day.year()); item.release.month = precision==glance::ReleasePrecision::quarter ? (unsigned(day.month())-1)/3*3+1 : unsigned(day.month()); item.release.day = unsigned(day.day());
            item.release.available = true; item.release.recent = recent; item.rank = rank; if (recent) item.review_percent = 91;
            found.push_back(std::move(item));
        };
        using P = glance::ReleasePrecision;
        add(L"Kroniki Północy",P::day,1,0); add(L"Ostatni sygnał z orbity: wydanie rozszerzone",P::day,7,14); add(L"Miasto pod lodem",P::day,29,3); add(L"Turniej mistrzów",P::day,12,0);
        add(L"Dolina mgieł",P::month,45,8); add(L"Żelazny szlak",P::day,48,21); add(L"Imperium piasku",P::quarter,200,5); add(L"Nowy świat",P::year,400,1); add(L"Projekt Aurora",P::unknown,0,2);
        add(L"Pierwsza warta",P::day,0,0,true); add(L"Cienie Karpat",P::day,-3,0,true);
        auto message = std::make_unique<GlanceMessage>(); message->generation = app.glance_generation_; message->section = 1;
        message->feed = glance::calendar(std::move(found),now.wYear*10000+now.wMonth*100+now.wDay,chip);
        app.onGlance(std::move(message)); pictures();
    };
    show("near");
    if (!app.glance_.calendar() || layout.grid(app.glance_).large || app.glance_.feed.items.size()!=4 || app.glance_.feed.items[0].app_id!=800 || !capture(L"glance-release-timeline.png")) return 6131;
    show("wanted");
    if (app.glance_.feed.items.size()!=7 || !capture(L"glance-release-wanted.png")) return 6132;
    app.renderer_.resetGlanceThumbnails(7);
    if (!capture(L"glance-timeline-stars.png")) return 6140;
    app.glance_.focus = -1; app.changeCategory(1); app.changeCategory(1);
    if (app.glance_.focus!=0) return 6133;
    app.accept(); if (dispatched.back()!=L"https://store.steampowered.com/app/807/") return 6134;
    show("recent");
    if (app.glance_.feed.items.size()!=2 || app.glance_.chip()!=static_cast<int>(app.glance_.feed.chips.size())-1 || !capture(L"glance-release-recent.png")) return 6141;
    app.back(); if (app.glanceOpen() || app.selected_!=selected) return 6016;

    // R2 fires once, never on a held reconnection or after returning while still held.
    PadReading pad{true,L"fixture-dualsense",pad_right_trigger}; pad.name = L"DualSense";
    app.controller(pad); if (app.glanceOpen()) return 6017;
    pad.buttons = 0; app.controller(pad); pad.buttons = pad_right_trigger; app.controller(pad);
    if (!app.glanceOpen() || !wait()) return 6018;
    app.back(); app.controller(pad); if (app.glanceOpen()) return 6019;
    pad.buttons = 0; app.controller(pad);
    if (!capture(L"glance-home-pad.png")) return 6020;
    app.quick_open_ = true; pad.buttons = pad_right_trigger; app.controller(pad);
    if (app.glanceOpen()) return 6021;
    app.quick_open_ = false;
    app.openSettings(); app.settings_state_.category = static_cast<int>(settings_ui::Category::system); app.buildSettingsRows(); app.openSettingsPage(settings_ui::Page::system_features);
    const auto row = std::find_if(app.settings_rows_.begin(),app.settings_rows_.end(),[](const auto& r) { return r.id==settings_ui::Id::glance; });
    if (row == app.settings_rows_.end() || !app.settings_state_.at(settings_ui::Page::system_features)) return 6022; // System → Funkcje, first of its section.
    app.settings_state_.options = true; app.settings_state_.selected[app.settings_state_.category] = static_cast<int>(row-app.settings_rows_.begin());
    app.settingsActivate(); app.saveSettings();
    if (app.settings_.glance || loadAppSettings().glance) return 6023;
    app.showCategory(0); app.openGlance(); if (app.glanceOpen() || app.glanceAvailable()) return 6024;
    // XMB: G still opens it; its tile is one of the row's (home_widgets_ui_cases.hpp), nothing floats.
    app.settings_.glance = true; app.settings_.home_layout = AppSettings::HomeLayout::xmb;
    if (!app.glanceAvailable() || app.homeWidgetSpots().glance) return 6025;
    app.settings_.home_layout = AppSettings::HomeLayout::shelves;
    app.power_menu_ = 0; if (app.glanceAvailable()) return 6026; app.power_menu_.reset();
    app.keyboard_.open = true; if (app.glanceAvailable()) return 6027; app.keyboard_.open = false;
    app.openGlance(); app.glanceSection(2); app.back();
    if (!wait() || app.glanceOpen() || !app.glance_cancel_->load()) return 6028;
    // A temporary device panel must not eat a feed response or leave a stuck spinner on return.
    app.openGlance(); app.screen_ = ScreenMode::devices; app.device_return_ = ScreenMode::glance;
    if (!wait() || app.glance_.loading || app.glance_.feed.items.empty()) return 6029;
    app.back(); if (!app.glanceOpen()) return 6030;
    app.back();
    app.openGlance(); app.back();
    auto account = std::make_unique<LibraryMessage>(); account->account = 2; account->games = {Game{999,L"New account game"}};
    app.onLibrary(std::move(account));
    if (!wait() || !app.glance_.feed.items.empty() || app.glanceGames().size()!=1 || app.glanceGames()[0].app_id!=999) return 6113;
#ifdef _WIN32 // Elsewhere the browser is a program of its own, which reads the pad itself.
    // Browser focus owns the pad; B closes it without moving the underlying Glance selection.
    app.openGlance(); if (!wait()) return 6135;
    app.glance_.focus=0;
    app.browser_=std::make_unique<BrowserWindow>(); app.browser_->testPage(L"",true);
    BrowserWindow::Options browser_options; browser_options.activate=false;
    if (!app.browser_->open(window,L"https://launchme.test/",userConfigDirectory()/L"browser-test",browser_options)) return 6136;
    const auto browser_window=app.browser_->handle();
    app.overlay_backend_.foreground=[browser_window] { return browser_window; };
    pad.buttons=0; app.controller(pad); pad.buttons=XINPUT_GAMEPAD_DPAD_DOWN; app.controller(pad);
    if (app.glance_.focus!=0) return 6137;
    pad.buttons=XINPUT_GAMEPAD_B; app.controller(pad);
    MSG closed{}; while (PeekMessageW(&closed,browser_window,0,0,PM_REMOVE)) { TranslateMessage(&closed); DispatchMessageW(&closed); }
    if (app.browser_->isOpen() || !app.glanceOpen() || app.glance_.focus!=0 || !IsWindowEnabled(window)) return 6138;
    app.browser_.reset(); app.back();
#endif
    app.settings_dirty_ = false;
    return 0;
}
