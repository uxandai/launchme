// Included after LauncherUiTest: Epic's giveaways in the library, on Glance and in the Stores (src/app/giveaways.cpp).
int LauncherUiTest::giveaways(HWND window) {
    std::vector<std::wstring> opened;
    const int64_t now = static_cast<int64_t>(unix_time::now());
    const auto iso = [](int64_t time) {
        const std::chrono::sys_seconds at{std::chrono::seconds(time)};
        const auto day = std::chrono::floor<std::chrono::days>(at);
        const std::chrono::year_month_day date{day};
        const std::chrono::hh_mm_ss clock{at - day};
        char text[40];
        snprintf(text, sizeof(text), "%04d-%02u-%02uT%02d:%02d:%02d.000Z", static_cast<int>(date.year()), static_cast<unsigned>(date.month()), static_cast<unsigned>(date.day()),
                 static_cast<int>(clock.hours().count()), static_cast<int>(clock.minutes().count()), static_cast<int>(clock.seconds().count()));
        return std::string(text);
    };
    const auto offer = [&](const char* title, const char* id, int64_t from, int64_t to, const char* type = "OTHERS") {
        const auto times = "[{\"promotionalOffers\":[{\"startDate\":\"" + iso(from) + "\",\"endDate\":\"" + iso(to) + "\",\"discountSetting\":{\"discountType\":\"PERCENTAGE\",\"discountPercentage\":0}}]}]";
        return std::string("{\"title\":\"") + title + "\",\"id\":\"" + id + "\",\"namespace\":\"shared\",\"offerType\":\"" + type + "\",\"productSlug\":\"" + id + "\",\"keyImages\":["
               "{\"type\":\"OfferImageTall\",\"url\":\"https://cdn1.epicgames.com/" + id + "-tall.png\"},{\"type\":\"OfferImageWide\",\"url\":\"https://cdn1.epicgames.com/" + id + "-wide.png\"}],"
               "\"price\":{\"totalPrice\":{\"discountPrice\":0,\"originalPrice\":0,\"currencyCode\":\"PLN\"}},\"promotions\":{\"promotionalOffers\":" +
               (from <= now ? times : "[]") + ",\"upcomingPromotionalOffers\":" + (from > now ? times : "[]") + "}}";
    };
    const std::string body = "{\"data\":{\"Catalog\":{\"searchStore\":{\"elements\":[" + offer("Latarnia: Sunset Edition", "lamp", now - 3600, now + 3 * 86400) + "," +
        offer("Kopalnia Ultimate Edition", "mine", now - 5 * 86400, now + 86400) + "," + offer("Strój do Latarni", "suit", now - 3600, now + 86400, "ADD_ON") + "," +
        offer("Tajemnicza gra", "mystery", now + 3 * 86400, now + 4 * 86400) + "]}}}}";
    const auto asked = std::make_shared<std::atomic_int>(0);
    Launcher app; app.hwnd_ = window;
    app.execute_ = fakeExecute;
    app.browse_ = [&](const std::wstring& url) { opened.push_back(url); };
    app.settings_.launch_animation = false; app.settings_.tour_done = true; app.settings_.companion = false; app.settings_.merge_versions = false; app.settings_.screen_transitions = false; app.settings_.tile_entrance = AppSettings::TileEntrance::none;
    app.promos_region_ = [] { promos::Region region; region.country = "PL"; region.currency = "PLN"; region.steam_language = L"polish"; region.locale = L"pl-PL"; return region; };
    app.promos_get_ = [body, asked](const std::wstring& url) {
        if (url.find(L"freeGamesPromotions") == url.npos) return HttpResponse{};
        ++*asked;
        return HttpResponse{200, {body.begin(), body.end()}};
    };
    app.glance_get_ = [body, picture = pngFixture(150, 640, 360)](const std::wstring& url, const auto&, size_t) {
        if (url.find(L"freeGamesPromotions") != url.npos) return HttpResponse{200, {body.begin(), body.end()}};
        return url.find(L"cdn1.epicgames.com") != url.npos ? HttpResponse{200, picture} : HttpResponse{};
    };
    if (!app.renderer_.initialize(window)) return 31600;
    const auto pump = [&](const std::function<bool()>& done) {
        for (int i = 0; i < 1000; ++i) {
            MSG message{};
            while (PeekMessageW(&message, window, remote_message, remote_message, PM_REMOVE)) app.onRemote(std::unique_ptr<RemoteMessage>(reinterpret_cast<RemoteMessage*>(message.lParam)));
            while (PeekMessageW(&message, window, glance_message, glance_message, PM_REMOVE)) app.onGlance(std::unique_ptr<GlanceMessage>(reinterpret_cast<GlanceMessage*>(message.lParam)));
            if (done()) return true;
            Sleep(5);
        }
        return false;
    };
    const auto capture = [&](const wchar_t* name) {
        app.notifications_.clear();
        wchar_t folder[4096]{};
        if (!GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096)) { app.paint(); return SUCCEEDED(app.renderer_.draw_result_for_test); }
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); }) && SUCCEEDED(app.renderer_.draw_result_for_test);
    };
    {
        auto library = std::make_unique<LibraryMessage>(); library->account = 1;
        library->games.push_back(Game{31600, L"Kopalnia"}); library->games.push_back(Game{31601, L"Ogrody"});
        app.onLibrary(std::move(library)); app.showCategory(0);
    }
    // Frames to rest, with nothing of the running app's looks at stores and the network.
    const auto settle = [&] {
        const bool started = std::exchange(app.runtime_started_, false);
        for (int i = 0; i < 40; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); }
        app.runtime_started_ = started;
    };
    const auto gift = [&]() -> const Game* {
        const auto found = std::find_if(app.public_library_.begin(), app.public_library_.end(), [](const Game& game) { return game.giveaway_ends != 0; });
        return found == app.public_library_.end() ? nullptr : &*found;
    };
    const bool running = std::exchange(app.runtime_started_, true);
    // Off by default: nothing is asked for.
    app.pollGiveaways();
    if (app.settings_.epic_free_games || app.giveaways_.loading || *asked || gift()) return 31601;
    app.settings_.epic_free_games = true; app.settings_.enabled_pc_sources.insert("epic");
    app.pollGiveaways();
    if (!pump([&] { return !app.giveaways_.loading; })) return 31602;
    // The one with a day it ends on; not the game owned elsewhere under a shorter name, the add-on or the next one.
    if (app.giveaways_.offers.size() != 2 || std::count_if(app.public_library_.begin(), app.public_library_.end(), [](const Game& game) { return game.giveaway_ends != 0; }) != 1) return 31603;
    if (gift()->name != L"Latarnia: Sunset Edition" || gift()->source != GameSource::epic || gift()->installed || app.actionLabel(*gift()) != tr(L"Odbierz") || !app.actionEnabled(*gift())) return 31604;
    app.pollGiveaways();
    if (app.giveaways_.loading) return 31605; // An hour until the next look.
    const auto have = app.ownedTitles();
    promos::Offer own; own.title = L"Latarnia";
    if (have.has(own)) return 31606; // What is only on offer is not owned.
    if (app.giveawayNote() != tr(L"Za darmo: ") + std::wstring(L"Latarnia: Sunset Edition")) return 31607;
    app.settings_.glance = true;
    for (const auto kind : {CoverMessage::Kind::cover, CoverMessage::Kind::poster}) {
        auto art = std::make_unique<CoverMessage>(); art->key = gameKey(*gift()); art->generation = app.jobs_->generation.load();
        art->kind = kind; art->bytes = pngFixture(151, 300, kind == CoverMessage::Kind::cover ? 300 : 400);
        app.onCover(std::move(art));
    }
    app.showCategory(0);
    for (size_t i = 0; i < app.cards_.size(); ++i) if (app.cards_[i].game.giveaway_ends) app.focusCard(i);
    settle();
    if (!capture(L"giveaway-home.png")) return 31608;
    app.openPcLibrary(GameSource::epic);
    settle();
    if (app.cards_.size() != 1 || !capture(L"giveaway-library.png")) return 31609;
    // "Odbierz" opens the page, nothing else.
    app.launchGame(*gift());
    if (opened != std::vector<std::wstring>{L"https://store.epicgames.com/pl/p/lamp"}) return 31610;
    if (app.giveaways_.claim.id != "lamp") return 31611;
    // Coming back reads the account's library, once, and only after having been away.
    const auto account = std::exchange(app.epic_state_.account, {});
    app.giveawayFocus(false); app.giveawayFocus(true);
    if (app.giveaways_.synced) return 31627; // No account: nothing to read.
    app.epic_state_.account = "Fixture";
    app.giveaways_.claim_left = false; app.giveawayFocus(true);
    if (app.giveaways_.synced) return 31628;
    app.giveawayFocus(false); app.giveawayFocus(true);
    if (!app.giveaways_.synced || app.giveaways_.claim_left) return 31629;
    app.epic_state_.account = account;
    app.showCategory(0);
    app.openDetails(*gift());
    if (!capture(L"giveaway-details.png")) return 31612;
    app.showCategory(0);
    // Glance leads with it.
    app.openGlance();
    if (!app.glanceOpen() || !pump([&] { return !app.glance_busy_; })) return 31613;
    if (app.glance_.feed.items.size() != 1 || !app.glance_.feed.items[0].gift || app.glance_.feed.items[0].id != "lamp") return 31614;
    if (!capture(L"giveaway-glance.png")) return 31615;
    i18n::setLanguage(i18n::Language::de);
    const bool german = capture(L"giveaway-glance-de.png");
    i18n::setLanguage(i18n::Language::pl);
    if (!german) return 31626;
    app.giveaways_.claim = {}; app.glance_.focus = 0; app.glanceAccept();
    if (app.giveaways_.claim.id != "lamp") return 31616;
    app.closeGlance();
    // The Stores mark the owned one as owned, the other with nothing.
    app.openStores(); app.openStoreTab(store_hub::promos_tab);
    if (!pump([&] { return app.store_hub_.feed_loaded; })) return 31617;
    const auto row = [&](const wchar_t* title) { return std::find_if(app.plugin_page_.rows.begin(), app.plugin_page_.rows.end(), [&](const auto& one) { return one.title == title; }); };
    if (row(L"Latarnia: Sunset Edition") == app.plugin_page_.rows.end() || !row(L"Latarnia: Sunset Edition")->corner.empty() ||
        row(L"Kopalnia Ultimate Edition") == app.plugin_page_.rows.end() || row(L"Kopalnia Ultimate Edition")->corner != tr(L"W bibliotece")) return 31618;
    if (!capture(L"giveaway-stores.png")) return 31619;
    app.showCategory(0);
    // Taken: the account's game replaces the tile, and the player hears of it.
    Game taken; taken.kind = GameKind::store; taken.source = GameSource::epic; taken.source_id = "Lamp"; taken.name = L"Latarnia"; taken.installed = false;
    app.epic_state_.games = {taken};
    app.giveaways_.claim_until = GetTickCount64() + 1000;
    app.giveawayOwned(); app.buildShelves();
    if (gift() || !app.giveaways_.claim.title.empty()) return 31620;
    app.epic_state_.games.clear();
    // Over: gone at the next look; switched off: gone at once.
    app.buildShelves();
    if (!gift()) return 31621;
    app.giveaways_.offers[0].ends = now - 1; app.giveaways_.offers[1].ends = now - 1; app.buildShelves();
    if (gift()) return 31622;
    app.settings_.epic_free_games = false; app.pollGiveaways();
    if (!app.giveaways_.offers.empty()) return 31623;
    // The desktop window: the switch, the game's page.
    app.settings_.epic_free_games = true; app.giveaways_.next = 0; app.pollGiveaways();
    if (!pump([&] { return !app.giveaways_.loading; }) || !gift()) return 31624;
    app.setDesktopMode(true);
    app.openDetails(*gift());
    if (!capture(L"giveaway-details-window.png")) return 31625;
    app.setDesktopMode(false);
    app.runtime_started_ = running;
    return 0;
}
