// Included after LauncherUiTest: Settings' basic and advanced modes (src/app/settings_mode.cpp) in both windows.
int LauncherUiTest::settingsModes(HWND window) {
    using settings_ui::Category; using settings_ui::Id;
    Launcher app; app.hwnd_ = window; app.execute_ = fakeExecute;
    if (!app.renderer_.initialize(window)) return 27800;
    app.settings_.launch_animation = false; app.settings_.tour_done = true; app.settings_.glance = app.settings_.companion = false;
    const auto settle = [&] { for (int i = 0; i < 40; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); } };
    const auto capture = [&](const std::wstring& name) {
        settle(); app.notifications_.clear();
        wchar_t folder[4096]{};
        const auto count = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096);
        if (!count || count >= 4096) { app.paint(); return SUCCEEDED(app.renderer_.draw_result_for_test); }
        return app.renderer_.captureForTest(std::filesystem::path(folder) / (name + L".png"), [&] { app.paint(); });
    };
    if (AppSettings{}.settings_basic) return 27801; // Everything, as it comes.
    app.showCategory(0); app.openSettings();
    const auto has = [&](Id id) { return std::any_of(app.settings_rows_.begin(), app.settings_rows_.end(), [&](const auto& row) { return row.id == id; }); };
    const auto show = [&](Category category) { app.settings_state_.selectCategory(static_cast<int>(category)); app.buildSettingsRows(); };
    std::array<size_t, settings_ui::categories.size()> all{};
    for (size_t i = 0; i < all.size(); ++i) { show(static_cast<Category>(i)); all[i] = app.settings_rows_.size(); if (has(Id::settings_hidden)) return 27802; }
    // The switch: Up from the first row, Left and Right set it, Down returns.
    show(Category::system);
    app.settings_state_.enter(static_cast<int>(app.settings_rows_.size()));
    app.settingsMove(-1);
    if (!app.settings_state_.modeFocused()) return 27803;
    if (!capture(L"settings-mode-advanced")) return 27804;
    app.settingsAdjust(-1);
    if (!app.settings_.settings_basic || !app.settings_state_.modeFocused()) return 27805;
    if (!capture(L"settings-mode-basic")) return 27806;
    app.settingsMove(1);
    if (app.settings_state_.modeFocused() || !app.settings_state_.options || app.settings_state_.row() != 0) return 27807;
    size_t fewer = 0;
    for (size_t i = 0; i < all.size(); ++i) {
        show(static_cast<Category>(i));
        if (app.settings_rows_.empty() && all[i]) return 27810 + static_cast<int>(i);
        for (const auto& row : app.settings_rows_) if (settings_ui::advanced(row)) return 27830 + static_cast<int>(i);
        if (has(Id::settings_hidden)) ++fewer; else if (app.settings_rows_.size() != all[i]) return 27850 + static_cast<int>(i);
    }
    if (fewer < 4) return 27808;
    // The last row brings the rest back, until Settings close.
    show(Category::system);
    const auto last = static_cast<int>(app.settings_rows_.size()) - 1;
    if (app.settings_rows_[static_cast<size_t>(last)].id != Id::settings_hidden || has(Id::logs)) return 27870;
    app.settings_state_.enter(last + 1); app.settings_state_.selected[app.settings_state_.category] = last;
    app.settingsActivate();
    if (!has(Id::logs) || has(Id::settings_hidden) || !app.settings_.settings_basic) return 27871;
    app.openSettings(); show(Category::system);
    if (has(Id::logs)) return 27872;
    // The search still finds a hidden one and leads to it.
    app.buildSettingsSearchIndex();
    if (has(Id::logs)) return 27873;
    size_t hit = app.settings_hits_.size();
    for (size_t i = 0; i < app.settings_hits_.size(); ++i) if (app.settings_hits_[i].id == Id::low_memory) hit = i;
    if (hit == app.settings_hits_.size()) return 27874;
    app.settingsSearchJump(hit);
    if (!has(Id::low_memory) || app.settings_rows_[static_cast<size_t>(app.settings_state_.row())].id != Id::low_memory) return 27875;
    // An advanced page opened on purpose shows all it has.
    app.openSettings(); show(Category::media);
    app.openSettingsPage(settings_ui::Page::service_keys);
    if (!has(Id::sgdb_key) || has(Id::settings_hidden) || app.settingsModeShown()) return 27876;
    app.settings_state_.closeAll(); show(Category::system);
    // The desktop window: a click on either half.
    app.setDesktopMode(true); settle(); app.openSettings(); show(Category::system); app.paint();
    const auto at = app.desktopSettingsLayout().modeSwitch();
    if (!capture(L"settings-mode-desktop")) return 27877;
    const auto press = [&](float share) { const float scale = app.renderer_.desktopViewport().scale; const float x = (at.left + (at.right - at.left) * share) * scale, y = (at.top + at.bottom) * 0.5f * scale; app.click(x, y, false); app.desktopPointerUp(x, y); app.pointerUp(); };
    press(0.75f); if (app.settings_.settings_basic) return 27878;
    press(0.25f); if (!app.settings_.settings_basic) return 27879;
    return 0;
}
