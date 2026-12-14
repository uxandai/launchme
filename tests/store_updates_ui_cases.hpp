// Aktualizuj beyond Xbox (src/app/store_updates.cpp): Epic, GOG and Amazon games Launchme installed,
// and a Steam update the client holds back. Fake services (FakeEpic, FakeGog, FakeAmazon); the check
// itself never runs here (no runtime), the answers are set as the workers would deliver them.
#include "../src/store/store_updates.hpp"
int LauncherUiTest::storeUpdates(HWND window) {
    Launcher app; app.hwnd_ = window; app.execute_ = fakeExecute;
    if (!app.renderer_.initialize(window)) return 9800;
    const auto capture = [&](const wchar_t* name) {
        wchar_t folder[4096]{}; if (!GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096)) return true;
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); });
    };
    auto epic = std::make_unique<FakeEpic>(); app.epic_service_ = std::move(epic);
    auto gog = std::make_unique<FakeGog>(); auto* gog_fake = gog.get(); app.gog_service_ = std::move(gog);
    auto amazon = std::make_unique<FakeAmazon>(); app.amazon_service_ = std::move(amazon);
    app.epic_state_.account = "epic-fixture"; app.gog_state_.account = "gog-fixture"; app.amazon_state_.account = "amzn1.account.TEST";

    wchar_t temp[MAX_PATH]{}; GetTempPathW(MAX_PATH, temp);
    const auto root = std::filesystem::path(temp) / (L"launchme-store-updates-ui-" + std::to_wstring(GetCurrentProcessId()));
    std::error_code ec; std::filesystem::create_directories(root, ec);
    const auto store_game = [&](GameSource source, std::string id, std::wstring name) {
        Game g; g.source = source; g.kind = GameKind::store; g.source_id = std::move(id); g.name = std::move(name);
        g.installed = true; g.install_directory = root / g.name; g.executable = g.install_directory / L"Game.exe";
        std::filesystem::create_directories(g.install_directory, ec);
        g.play_action = {g.executable.wstring(), {}, g.install_directory, ActionKind::play};
        return g;
    };
    auto fern = store_game(GameSource::epic, "Fern", L"Fern Valley"); fern.epic_managed = true;
    auto moss = store_game(GameSource::epic, "Moss", L"Moss Garden"); moss.epic_managed = true; // Up to date.
    auto lantern = store_game(GameSource::gog, "1207658924", L"Lantern Keep");
    constexpr auto product = "amzn1.adg.product.0b1d1c6e-3f1a-4a6b-9e0f-1c2d3e4f5a6b";
    auto tide = store_game(GameSource::amazon, product, L"Tide Runner");
    auto pc = std::make_unique<PcLibraryMessage>(); pc->generation = app.pc_token_->load(); pc->library.visible = {fern, moss, lantern, tide};
    app.onPcLibrary(std::move(pc));
    Game held{4242, L"Harbor Lights"}; held.installed = true; held.steam_update_waiting = true; held.last_played = 200;
    held.install_directory = root / L"steamapps" / L"common" / L"Harbor Lights";
    Game current{4243, L"Quiet Shore"}; current.installed = true; current.last_played = 100;
    current.install_directory = root / L"steamapps" / L"common" / L"Quiet Shore";
    auto library = std::make_unique<LibraryMessage>(); library->account = 76561198000000001ULL; library->games = {held, current};
    app.onLibrary(std::move(library));

    // Nothing known yet: no Aktualizuj but Steam's own flag.
    if (app.gameUpdateAvailable(fern) || app.gameUpdateAvailable(lantern) || app.gameUpdateAvailable(tide) ||
        !app.gameUpdateAvailable(held) || app.gameUpdateAvailable(current)) return 9801;
    // The workers' answers: Epic's and GOG's builds, Nile's list.
    app.store_updates_ = {store_updates::key("epic", "Fern"), store_updates::key("gog", "1207658924")};
    app.amazon_state_.updates = {product};
    if (!app.gameUpdateAvailable(fern) || app.gameUpdateAvailable(moss) || !app.gameUpdateAvailable(lantern) || !app.gameUpdateAvailable(tide)) return 9802;
    // Not installed, or the account gone: nothing to update.
    { auto gone = fern; gone.installed = false; if (app.gameUpdateAvailable(gone)) return 9803; }
    { auto other = fern; other.epic_managed = false; if (app.gameUpdateAvailable(other)) return 9804; }
    // Szczegóły' badges and the desktop pane's status: the update, Steam's said as waiting in Steam.
    if (app.xboxBadges(fern) != std::vector<std::wstring>{tr(L"Dostępna aktualizacja")} || !app.xboxBadges(moss).empty() ||
        app.xboxBadges(held) != std::vector<std::wstring>{tr(L"Aktualizacja czeka w Steamie")}) return 9805;
    // The TV game menu offers Aktualizuj for exactly those games.
    for (const auto source : {GameSource::epic, GameSource::gog, GameSource::amazon}) {
        app.openPcLibrary(source);
        if (app.cards_.empty()) return 9806;
        for (size_t i = 0; i < app.cards_.size(); ++i) {
            app.focusCard(i);
            const bool expected = app.gameUpdateAvailable(app.cards_[i].game);
            if (app.menuRows().update != expected || (expected && context_menu::row(context_menu::Item::update, app.menuRows()) < 0)) return 9807;
            if (app.cards_[i].game.source_id == "Moss" && expected) return 9808;
        }
    }
    // Aktualizuj: the store's install window in the game's own folder.
    app.openGameUpdate(fern);
    if (!app.gogInstallOpen() || app.gog_install_ui_.game.source_id != "Fern" || app.gog_install_ui_.request.install_directory != fern.install_directory) return 9809;
    app.gogInstallKey(VK_ESCAPE, false); app.gog_install_ui_ = {};
    app.openDetails(fern);
    if (!capture(L"store-update-details.png")) return 9810;
    app.back();
    app.openGameUpdate(lantern);
    if (!app.gogInstallOpen() || gog_fake->installs.empty() || gog_fake->installs.back().product != "1207658924" ||
        app.gog_install_ui_.request.install_directory != lantern.install_directory) return 9811;
    app.gogInstallKey(VK_ESCAPE, false); app.gog_install_ui_ = {};
    app.openGameUpdate(tide);
    if (!app.gogInstallOpen() || app.gog_install_ui_.game.source_id != product || app.gog_install_ui_.request.install_directory != tide.install_directory) return 9812;
    if (gog_install_ui::action(app.gog_install_ui_) != tr(L"Aktualizuj")) return 9816;
    if (!capture(L"store-update-install.png")) return 9813;
    app.gogInstallKey(VK_ESCAPE, false); app.gog_install_ui_ = {};
    dispatched.clear(); app.openGameUpdate(held);
    if (dispatched != std::vector<std::wstring>{L"steam://open/downloads"}) return 9814;
    // A finished update takes the game off the list.
    app.storeUpdateInstalled(fern); app.storeUpdateInstalled(tide);
    if (app.gameUpdateAvailable(fern) || app.gameUpdateAvailable(tide) || !app.gameUpdateAvailable(lantern)) return 9815;
    std::filesystem::remove_all(root, ec);
    return 0;
}
