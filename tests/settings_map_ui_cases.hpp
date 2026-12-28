// Every setting once and within reach, in both faces: the search index reads every category and every page behind a
// tile, so a row left out of its page, listed twice or behind a page nothing opens is found here.
// LAUNCHME_SETTINGS_MAP=<folder>: the whole list as text, to compare two builds when rows move.
int LauncherUiTest::settingsMap(HWND window) {
    using namespace settings_ui;
    for (const bool desktop : {false, true}) {
        Launcher app; app.hwnd_ = window; app.execute_ = fakeExecute;
        if (!app.renderer_.initialize(window)) return 35100;
        auto library = std::make_unique<LibraryMessage>(); library->account = 1; library->games = {Game{620, L"Portal 2"}};
        app.onLibrary(std::move(library));
        app.setDesktopMode(desktop);
        // The rows that stand only under a switch that is on.
        auto& s = app.settings_;
        s.guide_overlay = s.fps_limiter = s.hud_enabled = s.fps_frametime = s.fps_graph = s.quick_resume = s.dualsense_bt_bridge = s.desktop_poster_glow = true;
        s.game_fps = true;
        s.hud_level = AppSettings::HudLevel::custom;
        s.two_pads_category = "favorites";
        app.openSettings();
        app.buildSettingsSearchIndex();
        const auto hits = app.settings_hits_;
        if (hits.size() < 100) return 35101;
        std::string text;
        int twice = 0, lost = 0;
        std::map<Id, std::wstring> places; // Of the plain rows: a setting has one place.
        for (const auto& hit : hits) {
            const auto line = hit.where + L" | " + hit.title;
            text += text_encoding::utf8Lenient(line) + '\n';
            if (hit.studio_tab >= 0 || hit.platform || hit.id == Id::page || hit.id == Id::pc_platform || !hit.key.empty()) continue;
            if (const auto [at, first] = places.emplace(hit.id, line); !first && at->second != line) {
                ++twice; std::cerr << "Twice: " << text_encoding::utf8Lenient(at->second + L"   and   " + line) << '\n';
            }
        }
        wchar_t folder[32768]{};
        if (GetEnvironmentVariableW(L"LAUNCHME_SETTINGS_MAP", folder, static_cast<DWORD>(std::size(folder))))
            std::ofstream(std::filesystem::path(folder) / (desktop ? L"settings-desktop.txt" : L"settings-tv.txt"), std::ios::binary) << text;
        for (const auto& hit : hits) {
            if (hit.studio_tab >= 0 || hit.platform || hit.id == Id::plugin_setting) continue; // Their own tests.
            app.settingsJumpTo(hit);
            const int row = app.settings_state_.row();
            if (app.settings_state_.category != hit.category || row < 0 || row >= static_cast<int>(app.settings_rows_.size()) ||
                app.settings_rows_[static_cast<size_t>(row)].id != hit.id || app.settings_rows_[static_cast<size_t>(row)].title != hit.title) {
                ++lost; std::cerr << "Out of reach: " << text_encoding::utf8Lenient(hit.where + L" | " + hit.title) << '\n';
            }
        }
        if (twice) return 35102;
        if (lost) return 35103;
    }
    return 0;
}
