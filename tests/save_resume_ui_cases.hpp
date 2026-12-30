// Integracje i AI → Gdzie skończyłeś: settings page with toggle, recognized games list, Discord
// request link, and replacing the game description (even when descriptions are turned off) across
// PSfive, Shelves/Mist, Details and Desktop pane. Uses a mock reader so real saves are never touched.
int LauncherUiTest::saveResume(HWND window) {
    using namespace settings_ui;
    Launcher app; app.hwnd_ = window; app.execute_ = fakeExecute;
    if (!app.renderer_.initialize(window)) return 14100;

    // Seed library with Hollow Knight, Silksong and Esoteric Ebb (plus an unsupported game).
    Game hk; hk.source = GameSource::steam; hk.app_id = 367520; hk.name = L"Hollow Knight"; hk.installed = true; hk.last_played = 1777967599;
    Game ss; ss.source = GameSource::steam; ss.app_id = 1030300; ss.name = L"Hollow Knight: Silksong"; ss.installed = true; ss.last_played = 1777967500;
    Game eb; eb.source = GameSource::steam; eb.app_id = 2057760; eb.name = L"Esoteric Ebb"; eb.installed = true; eb.last_played = 1777967400;
    Game other; other.source = GameSource::steam; other.app_id = 620; other.name = L"Portal 2"; other.installed = true; other.last_played = 1777967300;
    auto library = std::make_unique<LibraryMessage>();
    library->account = 1;
    library->games = {hk, ss, eb, other};
    app.onLibrary(std::move(library));
    app.showCategory(0);
    const auto settle = [&] { for (int i = 0; i < 30; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); } };

    app.save_resume_.reader = [](std::string_view id) -> std::optional<save_resume::Entry> {
        if (id == "hollow_knight") {
            save_resume::Entry e;
            e.game_id = "hollow_knight";
            e.title = L"Greenpath";
            e.detail = std::wstring(tr(L"Cień czeka")) + L": Greenpath (527 Geo)";
            e.stats = {L"42%", L"1 250 Geo", std::wstring(tr(L"Maski")) + L": 6", L"3h 08m"};
            e.facts = {L"Bench scene: Greenpath", L"Waiting Shade: Greenpath"};
            e.saved_at = 1777967599;
            e.save_size = 4096;
            return e;
        }
        if (id == "esoteric_ebb") {
            save_resume::Entry e;
            e.game_id = "esoteric_ebb";
            e.title = L"Tolstad";
            e.detail = std::wstring(tr(L"Dzień")) + L" 1 \u00B7 09:31";
            e.stats = {std::wstring(tr(L"Poz.")) + L" 2", L"6 " + std::wstring(tr(L"Koron")), L"HP 10/11", L"XP 35"};
            e.facts = {L"Current location: Tolstad", L"Day 1"};
            e.saved_at = 1777967599;
            e.save_size = 8192;
            return e;
        }
        return std::nullopt; // Silksong: in library, no local save yet.
    };
    app.save_resume_.synopsis_generator = [](const std::wstring&, const save_resume::Entry& e, i18n::Language lang) -> std::optional<std::wstring> {
        if (e.game_id == "hollow_knight") {
            return lang == i18n::Language::en
                ? L"You reached Greenpath and left your Shade behind with 527 Geo. Track it down before pushing deeper into the overgrown ruins."
                : L"Dotarłeś do Greenpath, ale zostawiłeś po sobie Cień z 527 Geo. Odzyskaj go, zanim ruszysz głębiej w zarośnięte ruiny.";
        }
        return std::nullopt;
    };

    const auto capture = [&](const wchar_t* name) {
        wchar_t folder[4096]{}; const auto count = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096);
        app.notifications_.clear();
        if (!count || count >= 4096) { app.paint(); return true; }
        std::filesystem::create_directories(folder);
        app.settings_motion_.valid = false;
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); });
    };
    const auto pump = [&] {
        MSG m{}; while (PeekMessageW(&m, window, remote_message, remote_message, PM_REMOVE))
            app.onRemote(std::unique_ptr<RemoteMessage>(reinterpret_cast<RemoteMessage*>(m.lParam)));
    };
    const auto waitScan = [&] {
        for (const auto until = GetTickCount64() + 5000; GetTickCount64() < until;) {
            pump();
            if (app.save_resume_.catalog_scanned && !app.save_resume_.catalog_scanning) return true;
            Sleep(5);
        }
        return false;
    };
    const auto selectApp = [&](uint32_t app_id) -> bool {
        for (size_t i = 0; i < app.cards_.size(); ++i) {
            if (app.cards_[i].game.app_id == app_id) {
                app.selected_ = i;
                app.detail_ = 1.0f;
                settle();
                return true;
            }
        }
        return false;
    };

    // 1. Settings → Integracje i AI: entry row opens Page::save_resume.
    app.openSettings();
    app.settings_state_.selectCategory(static_cast<int>(Category::companion));
    app.buildSettingsRows();
    const auto door = std::find_if(app.settings_rows_.begin(), app.settings_rows_.end(),
                                   [](const Row& r) { return r.control == Control::page && r.page == Page::save_resume; });
    if (door == app.settings_rows_.end()) return 14101;
    app.openSettingsPage(Page::save_resume);
    if (!waitScan()) return 14102;
    app.buildSettingsRows();

    const auto findRow = [&](Id id, const std::string& key = {}) {
        const auto it = std::find_if(app.settings_rows_.begin(), app.settings_rows_.end(),
                                     [&](const Row& r) { return r.id == id && (key.empty() || r.key == key); });
        return it == app.settings_rows_.end() ? -1 : static_cast<int>(it - app.settings_rows_.begin());
    };
    const int toggle_row = findRow(Id::save_resume);
    const int ai_row = findRow(Id::save_resume_ai);
    const int hk_row = findRow(Id::save_resume_game, "hollow_knight");
    const int ss_row = findRow(Id::save_resume_game, "silksong");
    const int eb_row = findRow(Id::save_resume_game, "esoteric_ebb");
    const int discord_row = findRow(Id::save_resume_discord);
    if (toggle_row < 0 || ai_row < 0 || hk_row < 0 || ss_row < 0 || eb_row < 0 || discord_row < 0) return 14103;
    if (app.settings_rows_[hk_row].value != tr(L"Zapis znaleziony")) return 14104;
    if (app.settings_rows_[ss_row].value != tr(L"Brak zapisu")) return 14105;
    if (app.settings_rows_[eb_row].value != tr(L"Zapis znaleziony")) return 14106;

    // Toggle on (both save_resume and AI synopsis) and capture the settings page.
    app.settings_state_.options = true;
    app.settings_state_.selected[app.settings_state_.category] = toggle_row;
    app.settingsActivate();
    if (!app.settings_.save_resume) return 14107;
    app.settings_state_.selected[app.settings_state_.category] = ai_row;
    app.settingsActivate();
    if (!app.settings_.save_resume_ai) return 14125;
    for (const auto until = GetTickCount64() + 5000; GetTickCount64() < until;) {
        pump();
        if (app.save_resume_.synopsis_pending.empty()) break;
        Sleep(5);
    }
    if (!app.save_resume_.entries["hollow_knight"] || app.save_resume_.entries["hollow_knight"]->synopsis.empty()) return 14126;
    if (!capture(L"save-resume-settings.png")) return 14108;

    // 2. PSfive home with Krótki opis OFF: save resume still shows in its place.
    app.settings_state_.pages.clear();
    app.settings_state_.options = false;
    app.screen_ = ScreenMode::shelves;
    app.settings_.home_layout = AppSettings::HomeLayout::psfive;
    app.settings_.psfive_summary = false;
    app.showCategory(0);
    app.psfiveFocusTop(-1);
    if (!selectApp(367520)) return 14109;
    if (!app.psfiveSummaryShown()) return 14110;
    if (!capture(L"save-resume-psfive.png")) return 14111;

    // 3. Shelves / Mist home with mist_summary OFF: Esoteric Ebb still shows resume block.
    app.settings_.home_layout = AppSettings::HomeLayout::shelves;
    app.settings_.mist_summary = false;
    app.showCategory(0);
    if (!selectApp(2057760)) return 14112;
    if (!app.mistSummaryShown()) return 14113;
    if (!capture(L"save-resume-mist.png")) return 14114;

    // 4. TV Details screen: Opis card is replaced by GDZIE SKOŃCZYŁEŚ even without a store description.
    app.openDetails(hk);
    app.details_ = {};
    app.details_requested_ = true;
    app.details_loading_ = false;
    app.details_scroll_ = 220.0f; // Scroll cards fully into view for capture.
    if (app.detailsActions().description < 0) return 14115;
    if (!capture(L"save-resume-details.png")) return 14116;

    // 5. Desktop pane with Opis folded: save resume still shows in its place.
    app.screen_ = ScreenMode::shelves;
    app.setDesktopMode(true);
    app.settings_.desktop_pane_description_folded = true;
    app.showCategory(0);
    if (!selectApp(2057760)) return 14117;
    if (!capture(L"save-resume-desktop.png")) return 14118;

    // 6. English captures for visual check.
    i18n::setLanguage(i18n::Language::en);
    app.saveResumeRefreshAll();
    if (!waitScan()) return 14119;
    app.saveResumeRequestSynopsis("hollow_knight", *app.save_resume_.entries["hollow_knight"]);
    for (const auto until = GetTickCount64() + 5000; GetTickCount64() < until;) {
        pump();
        if (app.save_resume_.synopsis_pending.empty()) break;
        Sleep(5);
    }
    app.setDesktopMode(false);
    app.openSettings();
    app.settings_state_.selectCategory(static_cast<int>(Category::companion));
    app.openSettingsPage(Page::save_resume);
    app.buildSettingsRows();
    if (!capture(L"save-resume-en-settings.png")) return 14120;

    app.settings_state_.pages.clear();
    app.settings_state_.options = false;
    app.screen_ = ScreenMode::shelves;
    app.settings_.home_layout = AppSettings::HomeLayout::psfive;
    app.showCategory(0);
    app.psfiveFocusTop(-1);
    if (!selectApp(367520)) return 14121;
    if (!capture(L"save-resume-en-psfive.png")) return 14122;

    app.setDesktopMode(true);
    app.showCategory(0);
    if (!selectApp(2057760)) return 14123;
    if (!capture(L"save-resume-en-desktop.png")) return 14124;

    i18n::setLanguage(i18n::Language::pl);
    return 0;
}
