int LauncherUiTest::settingsDesign(HWND window) {
    Launcher app; app.hwnd_ = window; app.execute_ = fakeExecute;
    if (!app.renderer_.initialize(window)) return 1800;
    auto library = std::make_unique<LibraryMessage>(); library->account = 1; library->games = {Game{620, L"Portal 2"}};
    app.onLibrary(std::move(library)); app.openSettings();
    if (app.settings_rows_.empty() || app.settings_rows_[0].id != settings_ui::Id::theme_studio || app.settings_rows_[0].section.empty()) return 1801;
    const auto view = app.renderer_.viewport();
    const auto capture = [&](const wchar_t* name) {
        wchar_t folder[32768]{};
        if (!GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, static_cast<DWORD>(std::size(folder)))) return true;
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); });
    };
    // The last row can be focused, stands inside the list and is found by the pointer.
    app.settings_state_.options = true; app.settingsMove(100);
    const auto layout = settings_ui::Layout::of(view.width, view.height, app.settings_state_, app.settings_rows_);
    const auto last = layout.row(app.settings_state_.row(), app.settings_state_.offset());
    if (last.bottom > layout.listBottom() + 0.1f || last.top < layout.listTop() ||
        layout.hitRow(last.left + 10, last.top + 10, static_cast<int>(app.settings_rows_.size()), app.settings_state_.offset()) != app.settings_state_.row()) return 1812;
    for (auto category : {settings_ui::Category::library, settings_ui::Category::media, settings_ui::Category::audio,
                          settings_ui::Category::gaming, settings_ui::Category::companion, settings_ui::Category::system}) {
        app.settings_state_.selectCategory(static_cast<int>(category)); app.buildSettingsRows(); app.settingsPreviewFocus();
        app.settings_motion_.valid = false; // Capture the settled category, not an in-flight rail transition.
        if (app.settings_preview_.option != -1) return 1813;
        // System opens with language and links to task pages, Asystent with its big tiles. The other categories use titled sections.
        if (app.settings_rows_.empty()) return 1816;
        const auto& first = app.settings_rows_.front();
        if (category == settings_ui::Category::system) {
            if (first.id != settings_ui::Id::language || !first.section.empty() || app.settings_rows_.size() < 3 ||
                app.settings_rows_[1].id != settings_ui::Id::startup_monitor ||
                app.settings_rows_[2].page != settings_ui::Page::system_updates) return 31816;
        } else if (category == settings_ui::Category::companion) {
            if (first.featured != settings_ui::Featured::companion) return 31821;
        } else if (first.section.empty()) return 31820 + static_cast<int>(category);
        // Dźwięk opens with its two sources, Tryb gry with the face to start in, then the pads and "Sparuj kontroler".
        if (category == settings_ui::Category::audio && (app.settings_rows_[0].control != settings_ui::Control::sources ||
            app.settings_rows_[0].tiles.size() != 2)) return 1817;
        if (category == settings_ui::Category::gaming && (app.settings_rows_[0].control != settings_ui::Control::pictures ||
            app.settings_rows_[2].control != settings_ui::Control::pads || app.settings_rows_[2].tiles.empty() || !app.settings_rows_[2].tiles.back().pair)) return 1818;
        const auto plain = settings_ui::Layout::of(view.width, view.height, static_cast<int>(category));
        if (plain.row(1, 0).bottom - plain.row(1, 0).top != settings_ui::Layout::row_height) return 1814;
        if (!capture((L"settings-unified-" + std::to_wstring(static_cast<int>(category)) + L".png").c_str())) return 1815;
    }
#ifdef _WIN32
    // Both sides of the Windows setting are fakes. Never run powercfg or show a UAC prompt in a test.
    using H = windows_hibernation::State;
    using R = windows_hibernation::Result;
    static_assert(windows_hibernation::classify(true, true, true) == H::reduced);
    static_assert(windows_hibernation::classify(true, false, false) == H::off);
    static_assert(windows_hibernation::classify(true, true, false) == H::on);
    static_assert(windows_hibernation::classify(false, false, false) == H::unsupported);
    auto system = std::make_shared<std::atomic<H>>(H::off);
    app.hibernation_read_ = [system] { return system->load(); };
    app.hibernation_change_ = [](H) { return R::cancelled; };
    app.settings_state_.options = true;
    app.buildSettingsRows();
    const auto found = std::find_if(app.settings_rows_.begin(), app.settings_rows_.end(),
        [](const auto& r) { return r.id == settings_ui::Id::windows_hibernate; });
    if (found == app.settings_rows_.end()) return 31980;
    const auto index = static_cast<int>(found - app.settings_rows_.begin());
    app.settings_state_.selected[app.settings_state_.category] = index;
    const auto row = [&]() -> const settings_ui::Row& { return app.settings_rows_.at(index); };
    const auto finished = [&] {
        const auto until = GetTickCount64() + 3000;
        while (app.hibernation_busy_ && GetTickCount64() < until) {
            MSG msg{};
            while (PeekMessageW(&msg, window, remote_message, remote_message, PM_REMOVE))
                app.onRemote(std::unique_ptr<RemoteMessage>(reinterpret_cast<RemoteMessage*>(msg.lParam)));
            if (app.hibernation_busy_) Sleep(5);
        }
        return !app.hibernation_busy_ && !row().locked;
    };
    if (row().checked || row().locked || !capture(L"hibernate-off.png")) return 31981;
    app.settingsActivate();
    if (app.hibernation_busy_ || row().control != settings_ui::Control::action ||
        row().value != L"Potwierdź" || !capture(L"hibernate-confirm.png")) return 31982;
    app.settingsActivate();
    if (!app.hibernation_busy_ || !row().locked || !finished() || row().checked) return 31983;
    app.hibernation_change_ = [system](H from) {
        if (from != system->load()) return R::failed;
        system->store(from == H::on ? H::off : H::on);
        return R::changed;
    };
    for (const auto from : {H::off, H::on, H::reduced}) {
        system->store(from);
        app.buildSettingsRows();
        if (row().checked != (from == H::on)) return 31984;
        app.settingsActivate();
        app.settingsActivate();
        if (!finished() || row().checked != (from != H::on)) return 31985;
    }
    if (!capture(L"hibernate-on.png")) return 31986;
    for (const auto unavailable : {H::unknown, H::unsupported}) {
        system->store(unavailable);
        app.buildSettingsRows();
        app.settingsActivate();
        if (!row().locked || app.hibernation_busy_ || app.settings_confirm_id_) return 31987;
    }
#endif
    return 0;
}
