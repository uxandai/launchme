// Included after LauncherUiTest: Downloads dashboard (transfer-rate bar chart, storage breakdown,
// active/queued rows) in both Desktop and TV modes, with PNG captures for visual verification.
int LauncherUiTest::downloadsDashboard(HWND window) {
    Launcher app;
    app.hwnd_ = window;
    app.boundary_feedback_ = [] {};
    if (!app.renderer_.initialize(window)) return 9400;

    const auto capturePng = [&](const wchar_t* name) {
        wchar_t folder[4096]{};
        if (!GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096)) return true;
        app.screen_transition_ = 1.0f;
        app.launch_animation_started_.reset();
        app.paint();
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); });
    };

    // Synthetic library with one active Steam download + one queued game.
    auto library = std::make_unique<LibraryMessage>();
    library->account = 1;
    Game active{70101, L"Cyberpunk 2077"};
    active.installed = false;
    active.install_directory = L"D:\\Games\\Cyberpunk 2077";
    active.installation.phase = InstallPhase::downloading;
    active.installation.done = 25ull * 1024 * 1024 * 1024;
    active.installation.total = 68ull * 1024 * 1024 * 1024;
    active.installation.live = true;
    Game queued{70102, L"Hades II"};
    queued.installed = false;
    queued.install_directory = L"D:\\Games\\Hades II";
    queued.installation.phase = InstallPhase::queued;
    queued.installation.done = 0;
    queued.installation.total = 12ull * 1024 * 1024 * 1024;
    queued.installation.live = true;
    Game owned{70103, L"Portal 2"};
    owned.installed = true;
    owned.install_directory = L"D:\\Games\\Portal 2";
    library->games = {active, queued, owned};
    app.onLibrary(std::move(library));

    // Seed progressive transfer-rate telemetry samples (building right-aligned bar chart).
    downloads_ui::Telemetry telemetry;
    const float ramp[] = {
        1.4f, 2.2f, 4.5f, 9.8f, 16.2f, 21.4f, 24.8f, 27.6f, 29.1f, 32.4f,
        39.5f, 41.2f, 42.8f, 43.9f, 44.6f, 45.2f, 45.8f, 46.1f, 46.6f, 46.9f, 47.3f
    };
    telemetry.samples.assign(std::begin(ramp), std::end(ramp));
    telemetry.current_bps = 47.3 * 1024.0 * 1024.0;
    telemetry.peak_bps = 47.9 * 1024.0 * 1024.0;
    telemetry.avg_bps = 31.8 * 1024.0 * 1024.0;
    app.download_telemetry_.setForTest(telemetry);

    downloads_ui::StorageSummary storage;
    storage.root = L"D:\\";
    storage.label = L"NVMe Gry 2TB";
    storage.capacity = 2000ull * 1024 * 1024 * 1024;
    storage.free = 1280ull * 1024 * 1024 * 1024;
    storage.queued = 55ull * 1024 * 1024 * 1024;
    downloads_ui::StorageSummary storage_c;
    storage_c.root = L"C:\\";
    storage_c.label = L"System";
    storage_c.capacity = 1000ull * 1024 * 1024 * 1024;
    storage_c.free = 340ull * 1024 * 1024 * 1024;
    storage_c.queued = 0;
    app.download_storage_ = storage;
    app.download_storage_drives_ = {storage, storage_c};
    app.download_storage_override_ = true;

    // 1. Desktop Downloads page with active + queued transfer, solid sidebar & bell badges, multi-drive storage, and dashboard.
    app.notification_center_.items.clear();
    for (int i = 0; i < 3; ++i) {
        notifications_ui::Entry n;
        n.unread = true;
        n.title = L"Powiadomienie " + std::to_wstring(i + 1);
        app.notification_center_.items.push_back(std::move(n));
    }
    app.setDesktopMode(true);
    app.openDownloads();
    app.downloads_state_.telemetry = telemetry;
    app.downloads_state_.storage = storage;
    app.downloads_state_.storage_drives = {storage, storage_c};
    if (app.downloads_state_.rows.size() != 2) return 9401;
    app.downloads_state_.rows[0].speed_bps = telemetry.current_bps;
    app.downloads_state_.rows[0].eta_seconds = 920;
    if (!app.downloadsOpen() || !app.downloads_state_.rows[0].moving || app.downloads_state_.rows[1].moving) return 9402;
    {
        desktop_ui::View chrome;
        app.desktopChromeView(chrome);
        const int dl_idx = app.desktopEntryIndex("downloads");
        if (dl_idx < 0 || app.desktop_entries_[static_cast<size_t>(dl_idx)].badge != L"36%") return 9408; // As the page itself counts it.
        if (chrome.notifications_unread != 3) return 9409;
    }
    if (!capturePng(L"downloads-desktop-dashboard.png")) return 9403;

    // 1b. Notification Center as right slide-out drawer in Desktop and TV modes.
    app.openNotificationCenter();
    app.notifications_progress_ = 1.0f;
    if (!app.notificationCenterOpen()) return 9414;
    if (!capturePng(L"notifications-desktop-drawer.png")) return 9415;
    app.closeNotificationCenter();
    app.notifications_progress_ = 0.0f;

    // 2. TV Downloads screen with the same dashboard + rows.
    app.setDesktopMode(false);
    app.openDownloads();
    app.downloads_state_.telemetry = telemetry;
    app.downloads_state_.storage = storage;
    app.downloads_state_.storage_drives = {storage, storage_c};
    app.downloads_state_.rows[0].speed_bps = telemetry.current_bps;
    app.downloads_state_.rows[0].eta_seconds = 920;
    if (!capturePng(L"downloads-tv-dashboard.png")) return 9404;
    // The disc of the game under way turns over every few seconds: its data side, its edge, its print.
    app.renderer_.setCover(0, shareImage(discFixture(false)), {});
    app.renderer_.setDisc(0, shareImage(discFixture()));
    app.paint();
    if (app.renderer_.discSideForTest() < 0) return 9423;
    using recomps_ui::side_rest; using recomps_ui::side_turn;
    if (recomps_ui::sidePrinted(0) || !recomps_ui::sidePrinted(side_rest + side_turn + 0.1f) || !recomps_ui::sideResting(1) || recomps_ui::sideResting(side_rest + 0.5f * side_turn)) return 9421;
    const std::pair<float, const wchar_t*> sides[]{{0.5f, L"downloads-disc-data.png"}, {side_rest + side_turn * 0.36f, L"downloads-disc-turning.png"}, {side_rest + side_turn + 0.5f, L"downloads-disc-print.png"}};
    for (const auto& [at, name] : sides) {
        app.renderer_.disc_side_for_test_ = at;
        if (!capturePng(name)) return 9422;
    }
    app.renderer_.disc_side_for_test_.reset();

    app.openNotificationCenter();
    app.notifications_progress_ = 1.0f;
    if (!capturePng(L"notifications-tv-drawer.png")) return 9416;
    app.closeNotificationCenter();
    app.notifications_progress_ = 0.0f;

    // 2b. Custom interface accent color applies cleanly to chart, storage bar, solid badges, and PS5 glowing bar tip.
    app.settings_.desktop_accent_rgb = 0x38BDF8;
    app.settings_.ui_accent_rgb = 0x38BDF8;
    app.setDesktopMode(true);
    app.applyAccentColors();
    app.openDownloads();
    app.downloads_state_.telemetry = telemetry;
    app.downloads_state_.storage = storage;
    app.downloads_state_.rows[0].speed_bps = telemetry.current_bps;
    app.downloads_state_.rows[0].eta_seconds = 920;
    if (app.renderer_.uiAccentForTest() != 0x38BDF8) return 9411;
    if (!capturePng(L"downloads-desktop-accent.png")) return 9412;

    app.setDesktopMode(false);
    app.applyAccentColors();
    app.openDownloads();
    app.downloads_state_.telemetry = telemetry;
    app.downloads_state_.storage = storage;
    app.downloads_state_.rows[0].speed_bps = telemetry.current_bps;
    app.downloads_state_.rows[0].eta_seconds = 920;
    if (!capturePng(L"downloads-tv-accent.png")) return 9413;
    app.settings_.desktop_accent_rgb = AppSettings{}.desktop_accent_rgb;
    app.settings_.ui_accent_rgb = AppSettings{}.ui_accent_rgb;
    app.applyAccentColors();

    // 3. Empty state still shows clean dashboard + storage card in Desktop and TV (solid badges cleared).
    auto empty_lib = std::make_unique<LibraryMessage>();
    empty_lib->account = 1;
    empty_lib->games = {owned};
    app.onLibrary(std::move(empty_lib));
    app.notification_center_.items.clear();
    app.download_telemetry_.resetSession();
    app.download_storage_.queued = 0;
    app.setDesktopMode(true);
    app.openDownloads();
    if (!app.downloads_state_.rows.empty() || !app.downloads_state_.storage.valid()) return 9405;
    {
        desktop_ui::View chrome;
        app.desktopChromeView(chrome);
        const int dl_idx = app.desktopEntryIndex("downloads");
        if (dl_idx < 0 || !app.desktop_entries_[static_cast<size_t>(dl_idx)].badge.empty() || chrome.notifications_unread != 0) return 9410;
    }
    if (!capturePng(L"downloads-desktop-empty.png")) return 9406;

    app.setDesktopMode(false);
    app.openDownloads();
    if (!capturePng(L"downloads-tv-empty.png")) return 9407;

    // 4. Add Game dialog shows all 3 action pills ("Wskaż plik", "Wskaż folder", "Uruchom instalator") in Desktop and TV.
    app.setDesktopMode(true);
    app.openCustomEditor({});
    app.custom_editor_.focus = custom_game_ui::Item::pick_installer;
    {
        const auto lay = custom_game_ui::Layout::of(app.custom_editor_, 1600.f, 900.f);
        const auto r_folder = lay.pill(1);
        const auto r_inst = lay.pill(2);
        if (r_inst.right <= r_inst.left || r_inst.left < r_folder.right) return 9414;
    }
    if (!capturePng(L"add-game-desktop-3pills.png")) return 9415;
    app.closeCustomEditor();

    app.setDesktopMode(false);
    app.openCustomEditor({});
    app.custom_editor_.focus = custom_game_ui::Item::pick_installer;
    if (!capturePng(L"add-game-tv-3pills.png")) return 9416;
    app.closeCustomEditor();

    // 5. Game details badges: solid filled HDR badge under title (modBadges) + PCGamingWiki & Anti-Cheat chips at top of Informacje (techBadges).
    {
        const auto owned_key = gameKey(owned);
        pcgamingwiki::Facts facts;
        facts.hdr = pcgamingwiki::Support::full;
        facts.ultrawide = pcgamingwiki::Support::full;
        facts.high_fps = pcgamingwiki::Support::full;
        facts.controller = pcgamingwiki::Support::full;
        app.pcgw_facts_[owned_key] = facts;
        compat_intel::AntiCheatDb db;
        compat_intel::AntiCheatDb::Entry ac;
        ac.steam_app_id = owned.app_id;
        ac.info.name = owned.name;
        ac.info.status = compat_intel::AntiCheatStatus::supported;
        ac.info.anticheats = {L"Easy Anti-Cheat"};
        db.entries.push_back(ac);
        app.anticheat_db_ = db;
        const auto badges = app.modBadges(owned);
        const auto tech = app.techBadges(owned);
        int hdr_count = 0;
        bool has_uw = false, has_ac = false;
        for (const auto& b : badges) if (b == L"HDR") ++hdr_count;
        for (const auto& b : tech) {
            if (b == L"Ultrawide") has_uw = true;
            if (b.text.starts_with(L"Anti-Cheat:") && b.mark == GameBadge::Mark::allowed) has_ac = true;
        }
        if (hdr_count != 1 || !has_uw || !has_ac) return 9417;
        app.settings_.pcgw_badges = false;
        if (!app.techBadges(owned).empty()) return 9420;
        app.settings_.pcgw_badges = true;
        app.setDesktopMode(false);
        app.openDetails(owned);
        app.details_loading_ = false;
        app.details_.description = L"Portal 2 testing description for TV details card order and Informacje tech badges.";
        app.details_.developer = L"Valve";
        app.details_.publisher = L"Valve";
        app.details_.release_date = L"2011-04-19";
        app.details_.genres = L"Logiczne, Akcja";
        app.details_.playtime_minutes = 540;
        app.details_.achievements_unlocked = 20;
        app.details_.achievements_total = 51;
        if (!capturePng(L"details-tv-hdr-pcgw-anticheat.png")) return 9418;
        app.setDesktopMode(true);
        app.openDetails(owned);
        app.desktop_details_ = app.details_;
        app.desktop_details_key_ = owned_key;
        app.desktop_details_preview_ = false;
        if (!capturePng(L"details-desktop-hdr-pcgw-anticheat.png")) return 9419;
    }

    // One stopped half way leaves without "Zakończono"; one that got to its end says so.
    {
        const auto leaves = [&](uint64_t done, bool stop) {
            launcher_state::Romm::Job job;
            job.rom.id = 71 + static_cast<int64_t>(done); job.rom.name = L"Leaving " + std::to_wstring(done); job.platform = L"PS2";
            job.cancel = std::make_shared<std::atomic_bool>(false);
            job.progress.done = done << 20; job.progress.total = 100ull << 20;
            app.romm_.job = std::move(job);
            if (app.downloadsOpen()) app.refreshDownloads(); else app.openDownloads(); // The page stays open between them.
            const auto at = [&] {
                for (size_t i = 0; i < app.downloads_games_.size(); ++i) if (app.downloads_games_[i].name.starts_with(L"Leaving")) return static_cast<int>(i);
                return -1;
            };
            if (at() < 0) return -1;
            if (stop) { app.downloadAct(static_cast<size_t>(at()), downloads_ui::Act::stop); app.downloadAct(static_cast<size_t>(at()), downloads_ui::Act::stop); }
            const bool cancelled = app.romm_.job->cancel->load();
            app.romm_.job.reset();
            app.refreshDownloads();
            return at() >= 0 && app.downloads_state_.rows[static_cast<size_t>(at())].finishing ? 2 : cancelled == stop ? 1 : 0;
        };
        if (leaves(96, true) != 1 || leaves(40, false) != 1 || leaves(96, false) != 2) return 9424; // The last: the first one, installed again on the open page.
        app.back();
    }

    app.notification_center_.items.clear();
    app.showNotification(NotificationKind::launch, L"Saved", L"");
    app.showNotification(NotificationKind::download, L"Installing", L"");
    if (!app.notification_center_.items.empty()) return 10943;
    app.showNotification(NotificationKind::error, L"Failure", L"");
    app.downloadFinished(owned.name, &owned);
    if (app.notification_center_.items.size() != 2 || app.notification_center_.items.front().target.key != gameKey(owned)) return 10944;
    app.openNotificationCenter();
    app.notifications_progress_ = 1;
    if (!capturePng(L"notifications-action.png")) return 10945;
    app.notificationsKey(VK_RETURN, false);
    if (app.notification_center_.open || app.detail_games_.empty() || gameKey(app.detail_games_.front()) != gameKey(owned)) return 10946;
    app.showNotification(NotificationKind::error, L"Gone", L"", 0, {NoticeTarget::Action::details, "missing-key"});
    app.openNotificationCenter(); app.notificationsKey(VK_RETURN, false);
    if (!app.notification_center_.open) return 10947;
    app.closeNotificationCenter();
    return 0;
}
