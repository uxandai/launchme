// Cloud saves of GOG and Epic games (src/app/cloud_saves.cpp) without a network: a start waits for them, the question
// about two versions, what comes after a game, the page's rows; and a plugin's row of stars (SDK 5).
int LauncherUiTest::storeCloud(HWND window) {
    using cloud_saves::Outcome; using cloud_saves::Side; using settings_ui::Id;
    Launcher app; app.hwnd_ = window; app.execute_ = fakeExecute; app.settings_.launch_animation = false;
    if (!app.renderer_.initialize(window)) return 32100;
    app.gog_service_ = std::make_unique<FakeGog>();
    app.gog_state_.state = gog::State::connected; app.gog_state_.account = "1";
    Game game; game.source = GameSource::gog; game.kind = GameKind::store; game.source_id = "1207658924"; game.name = L"Cloud fixture";
    game.installed = true; game.play_action = {fixturePath(L"C:\\Fixture\\cloud.exe")};
#if !defined(_WIN32) && !defined(__APPLE__)
    game.platform = L"PC";
#endif
    Game other = game; other.source_id = "2"; other.name = L"Another"; other.play_action = {fixturePath(L"C:\\Fixture\\other.exe")};
    app.public_library_ = {game, other};
    const auto key = gameKey(game);

    std::vector<Side> asked;
    std::function<void(Launcher&, const cloud_saves::Result&)> answer;
    std::shared_ptr<std::atomic_bool> stop;
    app.store_cloud_run_ = [&](Launcher&, const Game&, Side side, std::shared_ptr<std::atomic_bool> flag, std::function<void(Launcher&, const cloud_saves::Result&)> done) {
        asked.push_back(side); stop = std::move(flag); answer = std::move(done);
    };
    const auto capture = [&](const wchar_t* name) {
        wchar_t shots[4096]{};
        if (!GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", shots, 4096)) return true;
        for (int i = 0; i < 40; ++i) { app.last_frame_ -= std::chrono::milliseconds(40); app.tick(); }
        return app.renderer_.captureForTest(std::filesystem::path(shots) / name, [&] { app.paint(); });
    };
#if !defined(_WIN32) && !defined(__APPLE__)
    if (!app.storeCloudGame(game)) return 0; // A native Linux build: GOG has no cloud for it.
#endif
    // Off: nothing is asked. Not for a game Galaxy starts, or one left out.
    if (app.storeCloudBefore(game, false) || !asked.empty()) return 32101;
    app.settings_.store_cloud = true;
    auto galaxy = game; galaxy.play_action = {fixturePath(L"C:\\GOG Galaxy\\GalaxyClient.exe"), L"/command=runGame"};
    if (app.storeCloudWanted(galaxy)) return 32102;
    app.settings_.store_cloud_skip.insert(key);
    if (app.storeCloudWanted(game)) return 32103;
    app.settings_.store_cloud_skip.clear();

    // The start waits; pressed again it stops waiting; another game's start does not jump the queue.
    if (!app.storeCloudBefore(game, false) || asked.size() != 1 || app.store_cloud_wait_ != key) return 32104;
    if (!app.storeCloudBefore(other, false) || stop->load()) return 32105;
    if (!app.storeCloudBefore(game, false) || !stop->load() || asked.size() != 1) return 32106;
    // Both changed: the question, no start; Anuluj leaves everything.
    answer(app, {Outcome::conflict, 0, 1767000000, 1766900000});
    if (!app.store_cloud_wait_.empty() || !app.exit_prompt_ || app.prompt_kind_ != Launcher::PromptKind::cloud_saves || app.exit_prompt_ != 2) return 32107;
    if (!capture(L"store-cloud-question.png")) return 32108;
    app.exit_prompt_.reset(); app.prompt_kind_ = Launcher::PromptKind::exit;
    app.storeCloudAnswer(2);
    if (asked.size() != 1 || app.pending_launch_) return 32109;
    // Asked again and answered: the cloud's version; it could not be taken, so the game does not start.
    if (!app.storeCloudBefore(game, false) || asked.size() != 2) return 32110;
    answer(app, {Outcome::conflict});
    app.exit_prompt_.reset(); app.prompt_kind_ = Launcher::PromptKind::exit;
    app.storeCloudAnswer(0);
    if (asked.size() != 3 || asked.back() != Side::cloud || app.store_cloud_wait_ != key) return 32111;
    answer(app, {Outcome::failed});
    if (!app.store_cloud_wait_.empty() || app.notifications_.empty()) return 32112;
    // Synced a moment ago (or told that it did not work): the next start goes on.
    if (app.storeCloudBefore(game, false)) return 32113;
    // After the game: sent without a question; both changed is a notice that leads to its page.
    app.notifications_.clear();
    app.storeCloudAfter(game);
    if (asked.size() != 4 || asked.back() != Side::automatic) return 32114;
    answer(app, {Outcome::conflict});
    if (const auto& kept = app.notification_center_.items; app.exit_prompt_ ||
        std::none_of(kept.begin(), kept.end(), [&](const auto& entry) { return entry.target.action == NoticeTarget::Action::saves && entry.title == game.name; })) return 32115;

    // Zapisy: the switch on the main page, the game's own rows on its page.
    const auto row = [&](Id id) { return std::find_if(app.settings_rows_.begin(), app.settings_rows_.end(), [&](const auto& item) { return item.id == id; }); };
    app.openSaveCenter(nullptr);
    if (row(Id::save_store_cloud) == app.settings_rows_.end() || !row(Id::save_store_cloud)->checked || !capture(L"store-cloud-saves.png")) return 32116;
    app.settings_state_.closeAll(); app.screen_ = ScreenMode::library; // No library here to go back to.
    app.openSaveCenter(&game);
    if (row(Id::save_store_cloud_now) == app.settings_rows_.end() || row(Id::save_store_cloud_game) == app.settings_rows_.end()) return 32117;
    if (!capture(L"store-cloud-game.png")) return 32118;
    app.saveCenterActivate(settings_ui::Row(*row(Id::save_store_cloud_game)));
    if (!app.settings_.store_cloud_skip.contains(key)) return 32119;
    app.settings_state_.closeAll(); app.screen_ = ScreenMode::library; // No library here to go back to.

    // System: the speed limit.
    app.settings_.download_limit = 5; app.applyDownloadLimit();
    if (download_limit::bytes_per_second != 5000000) return 32120;
    app.openSettings(); app.settings_state_.selectCategory(static_cast<int>(settings_ui::Category::system)); app.buildSettingsRows();
    if (!app.revealSetting(Id::download_limit) || row(Id::download_limit)->value != L"5 MB/s" || !capture(L"download-limit.png")) return 32121;
    app.settings_.download_limit = 0; app.applyDownloadLimit();
    return 0;
}

int LauncherUiTest::pluginRating(HWND window) {
    Launcher app; app.hwnd_ = window; app.execute_ = fakeExecute;
    if (!app.renderer_.initialize(window)) return 32200;
    const auto shot = [&](const wchar_t* name) {
        wchar_t shots[4096]{};
        const bool keep = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", shots, 4096) != 0;
        for (int i = 0; i < 40; ++i) { app.last_frame_ -= std::chrono::milliseconds(40); app.tick(); }
        app.paint();
        return !keep || app.renderer_.captureForTest(std::filesystem::path(shots) / name, [&] { app.paint(); });
    };
    const auto page = json::parse(R"({"title":"Oceny","dialog":true,"sections":[{"title":"Portal 2","items":[{"title":"Przeciągnij po gwiazdkach","rating":0,"command":"rate"},{"title":"Usuń ocenę","command":"none","icon":"trash"}]}]})");
    app.openPluginPage("test.rating", *page);
    if (app.screen_ != ScreenMode::plugin_page || app.plugin_page_.rows.size() != 3 || app.plugin_page_.rows[1].rating != 0) return 32201;
    app.plugin_page_.focus = 1;
    if (!shot(L"rating-empty.png")) return 32202;
    const auto stars = app.renderer_.ratingStars();
    if (stars.row != 1 || stars.box.right <= stars.box.left) return 32203;
    // The pad: half a star a step, not past the ends.
    app.pluginPageSide(-1);
    if (app.plugin_page_.rows[1].rating != 0) return 32204;
    for (int i = 0; i < 12; ++i) app.pluginPageSide(1);
    if (app.plugin_page_.rows[1].rating != 10) return 32205;
    // The mouse: pressed on the third star's left half, dragged on, let go outside the row; cancelled it goes back.
    const float star = (stars.box.right - stars.box.left) / 5, y = (stars.box.top + stars.box.bottom) * 0.5f;
    app.pluginPageClick(stars.box.left + star * 2.3f, y);
    if (!app.plugin_rating_drag_ || app.plugin_page_.rows[1].rating != 5) return 32206;
    app.pluginRatingDrag(stars.box.left + star * 4.4f);
    if (app.plugin_page_.rows[1].rating != 9 || !shot(L"rating-drag.png")) return 32207;
    app.pluginRatingRelease(true);
    if (app.plugin_rating_drag_ || app.plugin_page_.rows[1].rating != 10) return 32208;
    app.pluginPageClick(stars.box.left - 15, y); app.pluginRatingRelease(false);
    if (app.plugin_page_.rows[1].rating != 0) return 32209;
    // A bad number, and stars among tiles, are refused; the window mode draws them too.
    for (const auto* bad : {R"({"title":"X","sections":[{"title":"","items":[{"title":"a","rating":11,"command":"rate"}]}]})", R"({"title":"X","sections":[{"title":"","items":[{"title":"a","rating":2}]}]})"}) {
        bool refused = false;
        try { plugin_ui::parse(*json::parse(bad), "test.rating"); } catch (const std::exception&) { refused = true; }
        if (!refused) return 32210;
    }
    app.desktop_mode_ = true; app.plugin_page_.rows[1].rating = 7;
    if (!shot(L"rating-window.png") || app.renderer_.ratingStars().row != 1) return 32211;
    // Really pressed and moved in the window, through the frame's own scale.
    const auto window_stars = app.renderer_.ratingStars().box;
    const float scale = app.renderer_.viewport().scale, step = (window_stars.right - window_stars.left) / 5;
    float left = 0, top = 0, right = 1000, bottom = 1000; // The frame's map is linear: two points give it.
    app.desktopEmbedMap(left, top); app.desktopEmbedMap(right, bottom);
    const auto at = [&](float x, float y) { return std::pair{(x * scale - left) / (right - left) * 1000, (y * scale - top) / (bottom - top) * 1000}; };
    const float line = (window_stars.top + window_stars.bottom) * 0.5f;
    const auto down = at(window_stars.left + step * 0.8f, line), moved = at(window_stars.left + step * 3.2f, line);
    app.click(down.first, down.second, false);
    if (!app.plugin_rating_drag_ || app.plugin_page_.rows[1].rating != 2) return 32212;
    app.mouseMove(moved.first, moved.second);
    if (app.plugin_page_.rows[1].rating != 7) return 32213;
    app.pointerUp(true);
    app.desktop_mode_ = false;
    return 0;
}
