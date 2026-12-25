// The Windows installer's window (installer/ui/setup_screen.hpp), drawn here on every system: its pages, what is
// under the pointer, the keys' order, and the arch that fills up. Captures: setup-*.png.
int LauncherUiTest::setupWindow(HWND window) {
    using namespace setup_ui;
    Launcher app;
    app.hwnd_ = window;
    if (!app.renderer_.initialize(window)) return 11600;
    State state;
    state.texts = {L"Wszystkie Twoje gry w jednym miejscu", L"Zainstaluj", L"Opcje", L"Mniej opcji", L"Folder", L"Zmień", L"Skrót na pulpicie",
                   L"Ikona launchme obok innych programów", L"Synchronizacja na żywo ze Steam", L"Kolekcje i ukryte gry zmieniają się od razu",
                   L"Dla wszystkich na tym komputerze", L"Windows zapyta o administratora", L"Kopiuję pliki", L"Już prawie", L"Gotowe", L"Miłego grania", L"Uruchom launchme"};
    state.path = L"C:\\Users\\Gracz\\AppData\\Local\\Programs\\Launchme";
    Screen screen;
    if (!screen.initialize(app.renderer_.factoryForTest(), app.renderer_.writeForTest())) return 11601;
    // `seconds` of frames, then the last one kept as a picture.
    const auto capture = [&](const wchar_t* name, float seconds, bool settled = false) {
        wchar_t folder[4096]{};
        const auto count = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096);
        const auto file = (count && count < 4096 ? std::filesystem::path(folder) : userConfigDirectory()) / name;
        std::filesystem::create_directories(file.parent_path());
        const bool drawn = app.renderer_.captureForTest(file, [&] {
            auto* target = app.renderer_.targetOfTest();
            screen.dropTarget();
            target->BeginDraw();
            target->SetTransform(D2D1::Matrix3x2F::Identity());
            target->Clear(D2D1::ColorF(0.11f, 0.15f, 0.23f));
            target->SetTransform(D2D1::Matrix3x2F::Scale(1.5f, 1.5f) * D2D1::Matrix3x2F::Translation(140, 15));
            if (settled) screen.settle(state);
            for (float t = 0; t < seconds; t += 0.02f) screen.draw(target, state, 0.02f);
            app.renderer_.draw_result_for_test = target->EndDraw();
        });
        return drawn && SUCCEEDED(app.renderer_.draw_result_for_test);
    };
    if (!capture(L"setup-1-logo.png", 0.45f) || !capture(L"setup-2-letters.png", 0.65f) || !capture(L"setup-3-welcome.png", 2.0f)) return 11602;
    // One button; the options open under the logo and push it down.
    if (hit(state, width / 2, 380) != Item::install || hit(state, width / 2, 436) != Item::options || hit(state, 30, 300) != Item::none ||
        hit(state, width - 38, 34) != Item::close) return 11603;
    state.open = true; state.hover = Item::desktop; state.with_desktop = true;
    if (!capture(L"setup-4-options.png", 1.0f)) return 11604;
    const auto install = place(state, Item::install);
    if (install.top < place(state, Item::everyone).bottom || place(state, Item::options).bottom > height || hit(state, width / 2, install.top + 20) != Item::install) return 11605;
    Item at = Item::none;
    for (const auto expected : {Item::install, Item::options, Item::close, Item::folder, Item::desktop, Item::steam, Item::everyone, Item::install})
        if ((at = next(state, at, 1)) != expected) return 11606;
    if (next(state, Item::folder, -1) != Item::close) return 11607;
    state.focus = Item::steam; state.for_everyone = true; state.error = L"Odmowa dostępu.";
    if (!capture(L"setup-5-options-error.png", 0.5f)) return 11608;
    // Over an installed copy: its folder is not to be changed and there is no "for everyone".
    auto update = state;
    update.update = true;
    const auto folder = place(update, Item::folder);
    if (hit(update, folder.left + 30, folder.top + 20) != Item::none || place(update, Item::everyone).right > 0) return 11609;
    for (int i = 0; i < 12; ++i) if ((at = next(update, at, 1)) == Item::folder || at == Item::everyone) return 11610;
    // Installing: nothing to press, the arch follows the share.
    state.page = Page::installing; state.focus = state.hover = Item::none; state.error.clear(); state.share = 0.62f;
    if (hit(state, width - 38, 34) != Item::none || next(state, Item::install, 1) != Item::none) return 11611;
    if (!capture(L"setup-6-changing.png", 0.12f) || !capture(L"setup-7-progress.png", 3.0f) || screen.filled()) return 11612;
    state.page = Page::done; state.share = 1; state.finishing = true;
    if (!capture(L"setup-8-done.png", 3.0f) || !screen.filled() || hit(state, width / 2, 470) != Item::start || next(state, Item::none, 1) != Item::start) return 11613;
    state.page = Page::welcome; state.open = false; // Without movement: the end at once.
    if (!capture(L"setup-9-still.png", 0.02f, true)) return 11614;
    return 0;
}
