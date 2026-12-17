// Native UI coverage of the Retro (pixel-font list, poster, themes) and Wee (pages of channels, bottom buttons) home layouts.
#include "../src/ui/retro_layout.hpp"
#include "../src/ui/wee_layout.hpp"

namespace retro_wee_test {
inline std::unique_ptr<LibraryMessage> library(uint32_t first, uint32_t count, uint32_t played, const wchar_t* prefix) {
    auto message = std::make_unique<LibraryMessage>(); message->account = 1;
    for (uint32_t i = 0; i < count; ++i) {
        Game game{first + i, prefix + std::to_wstring(i)};
        game.last_played = i < played ? 1000 + i : 0;
        game.installed = i != 2;
        message->games.push_back(std::move(game));
    }
    return message;
}
}

int LauncherUiTest::retro(HWND window) {
    Launcher app;
    app.settings_.launch_animation = false;
    app.settings_.home_layout = AppSettings::HomeLayout::retro;
    app.settings_.show_uninstalled = true;
    app.settings_.companion = app.settings_.glance = false;
    app.hwnd_ = window; app.execute_ = fakeExecute;
    if (!app.renderer_.initialize(window)) return 4500;
    if (!app.renderer_.pixelFontLoaded()) return 4501; // Press Start 2P copied beside the program (assets/fonts).
    app.local_time_ = [] { SYSTEMTIME now{}; now.wYear = 2026; now.wMonth = 12; now.wDay = 17; now.wHour = 21; now.wMinute = 7; return now; };
    const auto art = [&](CoverMessage::Kind kind, uint32_t width, uint32_t height, uint32_t every) {
        for (const auto& game : app.public_library_) {
            if (game.app_id % every) continue;
            auto image = std::make_unique<CoverMessage>(); image->key = gameKey(game);
            image->generation = app.jobs_->generation.load(); image->kind = kind;
            image->bytes = pngFixture(static_cast<uint8_t>(40 + game.app_id % 12 * 17), width, height);
            app.onCover(std::move(image));
        }
    };
    const auto settle = [&] { for (int i = 0; i < 30; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); } };
    const auto capture = [&](const wchar_t* name) {
        wchar_t folder[4096]{};
        const auto count = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096);
        app.notifications_.clear();
        app.retro_blink_ = false; // The blink's shown half: PRESS START and the cursor.
        if (!count || count >= 4096) { app.paint(); return SUCCEEDED(app.renderer_.draw_result_for_test); }
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); }) && SUCCEEDED(app.renderer_.draw_result_for_test);
    };
    auto library = retro_wee_test::library(4500, 40, 10, L"Pixel Quest ");
    library->games[0].name = L"Zażółć gęślą jaźń: Wyprawa";
    library->collections.push_back(SteamCollection{L"Akcja", {4500, 4501, 4503}, "retro-action"});
    app.onLibrary(std::move(library)); app.showCategory(0);
    if (!app.retroActive() || app.cards_.size() < retro_layout::recent_games || app.cards_[0].game.app_id != 4509 ||
        app.categories_.size() < 2) return 4502;
    art(CoverMessage::Kind::cover, 256, 256, 1);
    art(CoverMessage::Kind::poster, 200, 300, 2);
    settle();
    if (!capture(L"retro-home.png") || app.renderer_.retroPosterTheme() != 0) return 4503;
    // Down the list: it scrolls a row at a time, the focus never past the second row from the edge.
    const auto view = app.renderer_.viewport();
    const size_t shown = retro_layout::visibleRows(view.width, view.height);
    for (size_t i = 0; i < shown + 3; ++i) app.changeCategory(1);
    settle();
    if (app.selected_ != shown + 3 || app.retro_first_ == 0 || app.selected_ + 2 >= app.retro_first_ + shown + 1 ||
        app.selected_ < app.retro_first_) return 4504;
    if (!capture(L"retro-scrolled.png")) return 4505;
    // The pointer: a row's click focuses it; the header's arrow changes the category, Back returns to Recent.
    const size_t clicked = app.retro_first_ + 1;
    const auto row = retro_layout::row(clicked, app.retro_first_, view.width, view.height);
    app.click((row.left + 40) * view.scale, (row.top + row.bottom) * 0.5f * view.scale, false);
    if (app.selected_ != clicked || app.screen_ != ScreenMode::shelves) return 4506;
    const auto next = retro_layout::categoryNext(view.width, view.height);
    app.click((next.left + next.right) * 0.5f * view.scale, (next.top + next.bottom) * 0.5f * view.scale, false);
    settle();
    if (app.category_ != 1 || !app.retroActive() || app.retro_first_ != 0) return 4507;
    if (!capture(L"retro-category.png")) return 4508;
    app.back(); settle();
    if (app.category_ != 0) return 4509;
    // Left/Right are the categories too; Up above the first game opens the quick bar, Down closes it.
    app.navigate(1); settle();
    if (app.category_ != 1) return 4510;
    app.navigate(-1); settle();
    app.focusCard(0); app.changeCategory(-1); settle();
    if (!app.quick_open_) return 4511;
    app.changeCategory(1); settle();
    if (app.quick_open_) return 4512;
    // The themes: each draws, the one-colour ones tone the poster again.
    app.focusCard(1); settle();
    for (int theme = 0; theme < static_cast<int>(retro_layout::themes.size()); ++theme) {
        app.settings_.retro_theme = theme;
        const std::wstring name = L"retro-theme-" + std::to_wstring(theme) + L".png";
        if (!capture(name.c_str()) || app.renderer_.retroPosterTheme() != theme) return 4520 + theme;
    }
    app.settings_.retro_pixel_art = false;
    if (!capture(L"retro-smooth-poster.png")) return 4530;
    app.settings_.retro_pixel_art = true; app.settings_.retro_theme = 0;
    // Dostosuj wygląd → Układ: Retro's tile chosen, its theme swatches and the pixel switch.
    app.themeStudio(true); settle();
    bool swatches = false;
    for (const auto& option : app.theme_.options) if (option.id == settings_ui::Id::retro_theme && option.cards.size() == retro_layout::themes.size()) swatches = true;
    if (!swatches || !capture(L"retro-theme-studio.png")) return 4537;
    app.back(); settle();
    if (!app.retroActive()) return 4538;
    // Opcje układu: the theme row and the pixel toggle.
    settings_ui::Row theme_row{settings_ui::Id::retro_theme, settings_ui::Control::choice, L"", L""};
    app.settings_state_.choice = 3;
    if (!app.settingsExtraChoose(theme_row) || app.settings_.retro_theme != 3) return 4531;
    app.settings_.retro_theme = 0;
    // The game menu over the list.
    app.openContextMenu(); settle();
    if (!app.menu_open_ || !capture(L"retro-menu.png")) return 4532;
    app.dismissMenu(); app.menu_progress_ = 0;
    // "Wszystkie gry" at the end of Recent opens the library; Back returns to it.
    size_t all = SIZE_MAX;
    for (size_t i = 0; i < app.cards_.size(); ++i) if (app.cards_[i].game.kind == GameKind::all) all = i;
    if (all == SIZE_MAX) return 4533;
    app.focusCard(all); settle();
    if (!capture(L"retro-all.png")) return 4534;
    app.accept();
    if (app.screen_ != ScreenMode::library) return 4535;
    app.back(); settle();
    if (!app.retroActive() || app.selected_ != all) return 4536;
    return 0;
}

int LauncherUiTest::wee(HWND window) {
    Launcher app;
    app.settings_.launch_animation = false;
    app.settings_.home_layout = AppSettings::HomeLayout::wee;
    app.settings_.show_uninstalled = true;
    app.settings_.companion = app.settings_.glance = false;
    app.hwnd_ = window; app.execute_ = fakeExecute;
    if (!app.renderer_.initialize(window)) return 4600;
    app.local_time_ = [] { SYSTEMTIME now{}; now.wYear = 2026; now.wMonth = 12; now.wDay = 17; now.wHour = 21; now.wMinute = 7; return now; };
    const auto art = [&](CoverMessage::Kind kind, uint32_t width, uint32_t height, uint32_t every) {
        for (const auto& game : app.public_library_) {
            if (game.app_id % every) continue;
            auto image = std::make_unique<CoverMessage>(); image->key = gameKey(game);
            image->generation = app.jobs_->generation.load(); image->kind = kind;
            image->bytes = pngFixture(static_cast<uint8_t>(40 + game.app_id % 12 * 17), width, height);
            app.onCover(std::move(image));
        }
    };
    const auto settle = [&] { for (int i = 0; i < 40; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); } };
    const auto capture = [&](const wchar_t* name) {
        wchar_t folder[4096]{};
        const auto count = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096);
        app.notifications_.clear();
        if (!count || count >= 4096) { app.paint(); return SUCCEEDED(app.renderer_.draw_result_for_test); }
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); }) && SUCCEEDED(app.renderer_.draw_result_for_test);
    };
    app.onLibrary(retro_wee_test::library(4600, 30, 30, L"Channel ")); app.showCategory(0);
    using wee_layout::per_page;
    if (!app.weeActive() || app.cards_.size() < 31 || app.cards_[0].game.app_id != 4629 || app.category_) return 4601;
    size_t all = SIZE_MAX;
    for (size_t i = 0; i < app.cards_.size(); ++i) if (app.cards_[i].game.kind == GameKind::all) { all = i; break; }
    if (all != 30) return 4602; // Every played game, uninstalled ones too, then "Wszystkie gry".
    art(CoverMessage::Kind::cover, 256, 256, 1);
    art(CoverMessage::Kind::landscape, 460, 215, 2);
    settle();
    if (!capture(L"wee-home.png")) return 4603;
    // Right along the top row, past the page's edge onto the next page's first column.
    for (int i = 0; i < 4; ++i) app.navigate(1);
    settle();
    if (app.selected_ != per_page || std::abs(app.wee_page_ - 1.0f) > 0.01f) return 4604;
    if (!capture(L"wee-page-2.png")) return 4605;
    app.navigate(-1); settle();
    if (app.selected_ != 3 || std::abs(app.wee_page_) > 0.01f) return 4606;
    // LB/RB: a page at a time, the same slot.
    app.homePage(1); settle();
    if (app.selected_ != per_page + 3) return 4607;
    app.homePage(1); app.homePage(1); settle();
    if (app.selected_ != std::min(app.cards_.size() - 1, 2 * per_page + 3)) return 4608;
    // Back: to the first page.
    app.back(); settle();
    if (app.selected_ != 0) return 4609;
    // Down to the bottom row, then the round buttons; Right reaches the other, Up returns to the channels.
    app.navigate(1); app.navigate(1);
    app.changeCategory(1); app.changeCategory(1);
    if (app.selected_ != 10 || app.weeButtonsFocused()) return 4610;
    app.changeCategory(1); settle();
    if (!app.weeButtonsFocused() || app.wee_button_ != 1) return 4611;
    if (!capture(L"wee-buttons.png")) return 4612;
    app.navigate(-1);
    if (app.wee_button_ != 0) return 4613;
    app.changeCategory(-1);
    if (app.weeButtonsFocused() || app.selected_ != 10) return 4614;
    // Up from the top row: the quick bar; Down closes it.
    app.focusCard(1); app.changeCategory(-1); settle();
    if (!app.quick_open_) return 4615;
    if (!capture(L"wee-quick.png")) return 4616;
    app.changeCategory(1); settle();
    if (app.quick_open_) return 4617;
    // The pointer: a channel's click focuses it, the arrow turns the page.
    const auto view = app.renderer_.viewport();
    const auto tile = wee_layout::channel(5, app.wee_page_, view.width, view.height);
    app.click((tile.left + tile.right) * 0.5f * view.scale, (tile.top + tile.bottom) * 0.5f * view.scale, false);
    if (app.selected_ != 5 || app.screen_ != ScreenMode::shelves) return 4618;
    const auto arrow = wee_layout::arrow(1, view.width, view.height);
    app.click((arrow.left + arrow.right) * 0.5f * view.scale, (arrow.top + arrow.bottom) * 0.5f * view.scale, false);
    settle();
    if (app.selected_ != per_page + 5) return 4619;
    // "Wszystkie gry" opens the library; Back returns to its channel.
    app.focusCard(all); settle();
    if (!capture(L"wee-all.png")) return 4620;
    app.accept();
    if (app.screen_ != ScreenMode::library) return 4621;
    app.back(); settle();
    if (!app.weeActive() || app.selected_ != all) return 4622;
    // Ustawienia → Interfejs: the layout slider with Wee chosen (its animated tile in view).
    app.openSettings(); app.settings_state_.selectCategory(static_cast<int>(settings_ui::Category::appearance)); app.buildSettingsRows();
    app.settingsPreviewFocus(); settle();
    if (!capture(L"settings-wee-layout.png")) return 4624;
    app.back(); settle();
    if (!app.weeActive()) return 4625;
    // The game menu over the channels.
    app.focusCard(0); settle();
    app.openContextMenu(); settle();
    if (!app.menu_open_ || !capture(L"wee-menu.png")) return 4623;
    return 0;
}
