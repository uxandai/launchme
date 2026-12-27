// Native settings / installer / launch routing. No real account, helper or game.
#include "../src/ui/install_card.hpp"
#include "../src/ui/launch_animation.hpp"
namespace {
class FakeEpic final : public epic::Service {
public:
    std::optional<epic::Snapshot> result;
    std::optional<gog::InstallSnapshot> download;
    std::optional<epic::LaunchResult> start;
    std::vector<epic::Command> commands;
    int installs = 0, launches = 0, cancelled = 0, asked = 0;
    gog::InstallRequest request;
    std::optional<epic::ExtrasAnswer> parts;
    void askExtras(const Game&, GameSystem) override { ++asked; parts.reset(); }
    std::optional<epic::ExtrasAnswer> takeExtras() override { auto r = std::move(parts); parts.reset(); return r; }
    bool active = false;
    void submit(epic::Command c, std::wstring = {}) override { commands.push_back(c); result.reset(); active = false; }
    std::optional<epic::Snapshot> take() override { auto r = std::move(result); result.reset(); return r; }
    bool install(const Game&, gog::InstallRequest wanted) override { ++installs; request = std::move(wanted); active = true; return true; }
    bool launch(const Game&) override { ++launches; active = true; return true; }
    void cancelOperation() override { ++cancelled; active = false; }
    bool busy() const override { return active; }
    std::optional<gog::InstallSnapshot> takeInstall() override { auto r = std::move(download); download.reset(); return r; }
    std::optional<epic::LaunchResult> takeLaunch() override { auto r = std::move(start); start.reset(); if (r) active = false; return r; }
};
}
// Dodatki: the optional parts in the install dialog and, later, of the installed game. The names are Legendary's own
// published ones for this game; the sizes are made up. LAUNCHME_UI_ART_LIBRARY puts a real cover on the disc.
template<class Service, class Capture> int LauncherUiTest::epicExtras(Launcher& app, Service& fake, const Game& before, const Capture& capture) {
    using Asked = gog_install_ui::State::Asked;
    auto& ui = app.gog_install_ui_;
    app.gogInstallKey(VK_ESCAPE, false); ui = {};
    Game game = before; game.source_id = "Ginger"; game.name = L"Cyberpunk 2077";
    wchar_t from[4096]{};
    const bool real = GetEnvironmentVariableW(L"LAUNCHME_UI_ART_LIBRARY", from, 4096) > 0;
    const auto cover = [&](const Game& of, const wchar_t* file) {
        if (!real) return;
        std::ifstream input(std::filesystem::path(from) / file, std::ios::binary);
        app.art_.at(gameKey(of)).cover = shareImage(std::vector<uint8_t>{std::istreambuf_iterator<char>(input), {}});
    };
    cover(game, L"1091500_library_600x900_2x.jpg");
    const int asked = fake.asked;
    app.openEpicInstall(game);
    if (fake.asked != asked + 1 || ui.asked != Asked::waiting || !app.gogInstallOpen()) return 1730;
    const auto card = [&] { return install_card::of(ui); };
    if (card().rows.size() != 3 || card().rows[2].actionable()) return 1731; // "Sprawdzam dodatki…": nothing to press yet.
    // The first answer went to a sync: asked once more.
    const auto system = gog_install_ui::system(ui);
    fake.parts = epic::ExtrasAnswer{"Ginger", system, {}}; app.pollEpic();
    if (fake.asked != asked + 2 || ui.asked != Asked::waiting) return 1732;
    epic::Extras parts;
    parts.required = {""}; parts.sizes[""] = {70ull << 30, 58ull << 30};
    const auto part = [&](const char* id, const wchar_t* name, const wchar_t* note, std::vector<std::string> tags, uint64_t mib, bool on) {
        epic::Extra item; item.id = id; item.name = name; item.note = note; item.tags = std::move(tags); item.on = on; item.dlc = item.tags.empty();
        for (const auto& tag : item.tags) if (!parts.sizes.contains(tag)) parts.sizes[tag] = {mib << 20, mib * 9 / 10 << 20};
        if (!item.dlc) item.disk = mib << 20;
        parts.items.push_back(std::move(item));
    };
    part("DlcOne", L"Phantom Liberty", L"DLC", {}, 0, true);
    struct Voice { const char* id; const wchar_t* name; uint64_t mib; };
    for (const auto& voice : {Voice{"de", L"Deutsch", 2140}, Voice{"es", L"español (España)", 2080}, Voice{"fr", L"français", 2110}, Voice{"it", L"italiano", 2050},
                              Voice{"pl", L"polski", 2090}, Voice{"pt", L"português brasileiro", 2070}, Voice{"ru", L"русский", 2130}, Voice{"cn", L"中文（中国）", 1980}, Voice{"ja", L"日本語", 2010}, Voice{"ko", L"한국어", 1990}})
        part(voice.id, voice.name, tr(L"Dodatkowy język"), {std::string("voice_") + voice.id}, voice.mib, std::string_view(voice.id) == "pl");
    fake.parts = epic::ExtrasAnswer{"Ginger", system, parts}; app.pollEpic();
    // How much the add-ons are, before the list is opened; the DLC's size comes a moment later, and keeps the choice.
    if (card().rows[2].chips.size() != 2 || card().rows[2].chips[0].find(L" / ") == std::wstring::npos) return 1753;
    const auto unsized = card().rows[2].chips[0];
    ui.extras.items[2].on = true;
    parts.items[0].disk = 22ull << 30; parts.items[0].download = 20ull << 30;
    fake.parts = epic::ExtrasAnswer{"Ginger", system, parts}; app.pollEpic();
    if (!ui.extras.items[2].on || ui.extras.items[0].disk != 22ull << 30 || card().rows[2].chips[0] == unsized) return 1754;
    ui.extras.items[2].on = false;
    if (ui.asked != Asked::known || !card().rows[2].actionable() || card().rows[2].note.find(L"Phantom Liberty, polski") != 0 || card().status.find(L"94") == std::wstring::npos) return 1733;
    ui.request.install_directory = L"/Games/Epic-Ginger"; // Not this computer's own folder on a picture.
    if (!capture(L"epic-install.png")) return 1734;
    // Up from the button: the extras; Enter opens them as a list with switches.
    ui.row = install_card::action; app.gogInstallKey(VK_UP, false);
    if (ui.row != install_card::extras) return 1735;
    app.gogInstallAccept();
    if (!ui.picking || ui.row != install_card::extra0 || card().rows.size() != 11 || card().rows[0].mark != recomps_ui::Mark::on || card().buttons.size() != 2) return 1736;
    if (!capture(L"epic-extras.png")) return 1737;
    app.desktop_mode_ = true;
    const bool window = capture(L"epic-extras-desktop.png");
    ui.picking = false; const bool dialog = capture(L"epic-install-desktop.png"); ui.picking = true;
    app.desktop_mode_ = false;
    if (!window || !dialog) return 1752;
    app.gogInstallKey(VK_DOWN, false); app.gogInstallAccept(); // Deutsch on.
    if (!ui.extras.items[1].on || ui.extras.items[2].on) return 1738;
    for (int i = 0; i < 9; ++i) app.gogInstallKey(VK_DOWN, false);
    if (ui.row != install_card::extra0 + 10 || !ui.first) return 1739; // The list followed.
    if (!capture(L"epic-extras-end.png")) return 1740;
    // The pointer: a row of the scrolled list, on the row that is there.
    const auto view = app.renderer_.viewport();
    const recomps_ui::Layout layout{view.width, view.height};
    const auto spot = layout.row(card(), 9);
    if (install_card::hit(ui, view.width, view.height, spot.left + 40, (spot.top + spot.bottom) / 2) != install_card::extra0 + 9) return 1741;
    app.gogInstallKey(VK_ESCAPE, false); // Back to the dialog, not out of it.
    if (!ui.open || ui.picking || ui.row != install_card::extras) return 1742;
    ui.row = install_card::action;
    const int installs = fake.installs;
    app.gogInstallAccept();
    if (fake.installs != installs + 1 || !fake.request.extras || fake.request.extras_only || fake.request.extras->dlc != std::vector<std::string>{"DlcOne"} ||
        fake.request.extras->tags != std::vector<std::string>{"", "voice_de", "voice_pl"}) return 1743;
    gog::InstallSnapshot running; running.product = "Ginger"; running.state = gog::InstallState::downloading; running.done = 23ull << 30; running.total = 62ull << 30;
    fake.download = running; app.pollEpic();
    if (!capture(L"epic-install-running.png")) return 1744;
    fake.active = false; app.gogInstallKey(VK_ESCAPE, false); ui = {};

    // Dodatki gry… of the installed one: the list alone; Zastosuj once something differs.
    auto local = game; local.installed = true; local.epic_managed = local.extras = true; local.install_directory = std::filesystem::temp_directory_path() / L"Epic-Ginger";
    if (app.extrasAvailable(game) || !app.extrasAvailable(local)) return 1745;
    app.openExtras(local);
    if (!ui.open || !ui.extras_only || ui.asked != Asked::waiting || card().rows.size()) return 1746;
    parts.installed = true;
    fake.parts = epic::ExtrasAnswer{"Ginger", gog_install_ui::system(ui), parts}; app.pollEpic();
    if (ui.asked != Asked::known || card().rows.size() != 11 || card().buttons[0].enabled) return 1747;
    ui.row = install_card::action; app.gogInstallAccept();
    if (fake.installs != installs + 1) return 1748; // Nothing changed: nothing to do.
    for (int i = 0; i < 6; ++i) app.gogInstallKey(i ? VK_DOWN : VK_UP, false);
    ui.row = install_card::extra0 + 5; app.gogInstallAccept(); // polski off.
    if (!card().buttons[0].enabled || card().status.find(tr(L"Na dysku zwolni się ")) != 0) return 1749;
    if (!capture(L"epic-extras-installed.png")) return 1750;
    ui.row = install_card::action; app.gogInstallAccept();
    if (fake.installs != installs + 2 || !fake.request.extras_only || fake.request.extras->tags != std::vector<std::string>{""}) return 1751;
    fake.active = false; app.gogInstallKey(VK_ESCAPE, false); ui = {}; fake.installs = 0;
    app.openEpicInstall(before);
    return 0;
}
// GOG's DLC in the same dialog: which come with a new game, and added to an installed one. A real game's names and
// published installer sizes; the account is a fixture.
template<class Capture> int LauncherUiTest::gogExtras(Launcher& app, const Capture& capture) {
    auto service = std::make_unique<FakeGog>(); auto& fake = *service; app.gog_service_ = std::move(service);
    app.gog_state_ = {}; app.gog_state_.state = gog::State::connected; app.gog_state_.account = "11";
    auto& ui = app.gog_install_ui_; ui = {};
    Game game; game.kind = GameKind::store; game.source = GameSource::gog; game.source_id = "1423049311"; game.name = L"Cyberpunk 2077"; game.installed = false;
    wchar_t from[4096]{};
    if (GetEnvironmentVariableW(L"LAUNCHME_UI_ART_LIBRARY", from, 4096) > 0) {
        std::ifstream input(std::filesystem::path(from) / L"1091500_library_600x900_2x.jpg", std::ios::binary);
        app.art_.at(gameKey(game)).cover = shareImage(std::vector<uint8_t>{std::istreambuf_iterator<char>(input), {}});
    }
    const auto card = [&] { return install_card::of(ui); };
    const auto dlcRow = [&]() -> const recomps_ui::Row* { static recomps_ui::State kept; kept = card(); for (const auto& row : kept.rows) if (row.index == install_card::extras) return &row; return nullptr; };
    app.openGogInstall(game);
    if (fake.installs.size() != 1 || !fake.installs[0].variant.empty() || dlcRow()) return 1760;
    gog::InstallSnapshot list; list.product = game.source_id; list.state = gog::InstallState::ready;
    gog::InstallerChoice windows{"installer_windows_en", L"English", L"2.51", 114865209344}, mac{"installer_mac_en", L"English", L"2.51_macOS", 64841842688, GameSystem::mac};
    windows.dlc = {{"1256837418", L"Cyberpunk 2077: Phantom Liberty", 31395414016}, {"1597316373", L"Cyberpunk 2077 REDmod", 310378496}};
    mac.dlc_on_site = true;
    list.choices = {windows, mac};
    fake.installation = list; app.pollGogInstall();
    ui.request.install_directory = L"/Games/GOG-1423049311"; ui.request.download_root = L"/Downloads"; // Not this computer's own folders on a picture.
    if (!dlcRow() || !dlcRow()->actionable() || dlcRow()->chips.size() != 2 || dlcRow()->note.find(L"Phantom Liberty") == std::wstring::npos) return 1761;
    ui.row = install_card::action;
    if (!capture(L"gog-install-dlc.png")) return 1762;
    ui.row = install_card::extras; app.gogInstallAccept();
    if (!ui.picking || card().rows.size() != 2 || ui.row != install_card::extra0) return 1763;
    app.gogInstallAccept(); // The first one off: they are in order of their names.
    if (ui.extras.items[0].on || ui.extras.items[0].name != L"Phantom Liberty" || !capture(L"gog-dlc.png")) return 1764;
    app.gogInstallKey(VK_ESCAPE, false);
    if (dlcRow()->chips[0].find(L" / ") == std::wstring::npos) return 1765;
    // The macOS build: its DLC are for GOG's own installer; back on Windows' the choice is as it was.
    ui.row = 0; app.gogInstallKey(VK_RIGHT, false);
    if (ui.variant != 1 || !dlcRow() || dlcRow()->actionable() || !capture(L"gog-install-dlc-mac.png")) return 1766;
    app.gogInstallKey(VK_LEFT, false);
    if (ui.variant != 0 || ui.extras.items.size() != 2 || ui.extras.items[0].on || !ui.extras.items[1].on) return 1767;
    ui.row = install_card::action; app.gogInstallAccept();
    if (fake.installs.size() != 2 || fake.installs[1].variant != windows.id || !fake.installs[1].extras || fake.installs[1].extras->dlc != std::vector<std::string>{ui.extras.items[1].id} || fake.installs[1].extras_only) return 1768;
    // Later, from the installed game's menu: what it has stays on, the rest can be added.
    app.gogInstallKey(VK_ESCAPE, false); ui = {};
    auto local = game; local.installed = local.extras = true; local.install_directory = std::filesystem::temp_directory_path() / L"GOG-1423049311";
    if (app.extrasAvailable(game) || !app.extrasAvailable(local)) return 1769;
    app.openExtras(local);
    if (!ui.open || !ui.extras_only || fake.installs.size() != 3 || fake.installs[2].install_directory != local.install_directory) return 1770;
    list.choices = {windows}; list.dlc = {"1597316373"}; // REDmod is there.
    fake.installation = list; app.pollGogInstall();
    if (card().rows.size() != 2 || ui.row != install_card::extra0 || ui.extras.items[0].on || !ui.extras.items[1].on || card().buttons[0].enabled) return 1771;
    ui.row = install_card::extra0 + 1; app.gogInstallAccept();
    if (!ui.extras.items[1].on) return 1772; // Here already: only its own uninstaller takes it away.
    ui.row = install_card::extra0; app.gogInstallAccept();
    if (!card().buttons[0].enabled || !capture(L"gog-dlc-installed.png")) return 1773;
    ui.row = install_card::action; app.gogInstallAccept();
    if (fake.installs.size() != 4 || !fake.installs[3].extras_only || fake.installs[3].extras->dlc.size() != 2) return 1774;
    app.gogInstallKey(VK_ESCAPE, false); ui = {};
    app.gog_state_ = {}; app.gog_service_.reset();
    return 0;
}
int LauncherUiTest::epicAccount(HWND window) {
    Launcher app; app.hwnd_ = window; app.execute_ = fakeExecute;
    if (!app.renderer_.initialize(window)) return 1700;
    const auto capture = [&](const wchar_t* name) {
        wchar_t folder[4096]{}; if (!GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096)) return true;
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); });
    };
    auto service = std::make_unique<FakeEpic>(); auto* fake = service.get(); app.epic_service_ = std::move(service);
    app.onLibrary(std::make_unique<LibraryMessage>());
    app.openSettings(); app.settings_state_.selectCategory(static_cast<int>(settings_ui::Category::library)); app.platforms_all_ = true; app.buildSettingsRows();
    const auto row = std::find_if(app.settings_rows_.begin(), app.settings_rows_.end(), [](auto& r) { return r.id == settings_ui::Id::pc_platform && r.source == GameSource::epic; });
    if (row == app.settings_rows_.end() || row->value != tr(L"Opcje")) return 1701;
    app.settings_state_.selected[app.settings_state_.category] = static_cast<int>(row - app.settings_rows_.begin());
    app.settings_state_.options = app.settings_state_.editing = true; app.settingsActivate();
    if (app.settings_state_.platform() != GameSource::epic || !fake->commands.empty() || app.settings_rows_[0].id != settings_ui::Id::pc_connect) return 1716;
    app.settingsActivate(); // Account -> Connect, inside Epic's options.
    if (fake->commands.back() != epic::Command::connect) return 1702;
    epic::Snapshot signing; signing.state = epic::State::signing_in; signing.browser_url = L"https://example.test/epic";
    fake->result = signing; app.pollEpic();
    if (!app.editingSecret() || app.settings_rows_[app.settings_state_.row()].id != settings_ui::Id::epic_callback || dispatched.back() != signing.browser_url) return 1703;
    app.settings_secret_input_ = L"{\"authorizationCode\":\"SYNTHETICCODE1234\"}";
    if (!capture(L"epic-signin.png")) return 1704;
    app.settingsActivate();
    if (fake->commands.back() != epic::Command::complete || !app.settings_secret_input_.empty()) return 1705;
    Game owned; owned.source = GameSource::epic; owned.kind = GameKind::store; owned.source_id = "TestEpic"; owned.name = L"Epic installation fixture"; owned.installed = false; owned.account_id = "account-A";
    epic::Snapshot connected; connected.state = epic::State::connected; connected.account = "account-A"; connected.games = {owned}; connected.synced_at = 1;
    fake->result = connected; app.pollEpic();
    if (!app.settings_.enabled_pc_sources.contains("epic")) return 1706;
    auto combined = connected;
    combined.accounts = {{"account-A", "First"}, {"account-B", "Second"}};
    combined.owners[owned.source_id] = {"account-A", "account-B"};
    fake->result = combined; app.pollEpic();
    if (app.settings_rows_[0].value != tr(L"Dodaj konto") ||
        std::count_if(app.settings_rows_.begin(), app.settings_rows_.end(), [](const auto& r) {
            return r.id == settings_ui::Id::epic_logout && (r.key == "account-A" || r.key == "account-B");
        }) != 2) return 1781;
    auto choice = owned;
    if (!app.chooseEpicAccount(choice, library_manager_ui::EpicPick::install) || app.library_dialog_.rows.size() != 2) return 1782;
    app.library_dialog_.focus = 1;
    app.collectionDialogAccept();
    if (!app.gogInstallOpen() || app.gog_install_ui_.game.epic_player != "account-B") return 1783;
    app.gogInstallKey(VK_ESCAPE, false);
    app.settings_.epic_launch_accounts[owned.source_id] = "account-A";
    if (app.chooseEpicAccount(choice, library_manager_ui::EpicPick::launch) || choice.epic_player != "account-A") return 1784;
    app.settings_.epic_launch_accounts.erase(owned.source_id);
    fake->result = connected; app.pollEpic();
    auto pc = std::make_unique<PcLibraryMessage>(); pc->generation = app.pc_token_->load(); pc->library.visible = {owned}; app.onPcLibrary(std::move(pc));
    app.openPcLibrary(GameSource::epic); app.openEpicInstall(owned);
    if (!app.gogInstallOpen() || fake->installs) return 1707;
    app.gogInstallKey(VK_DOWN, false);
    if (app.gog_install_ui_.row != 3) return 1708;
    fake->parts = epic::ExtrasAnswer{owned.source_id, gog_install_ui::system(app.gog_install_ui_), epic::Extras{}}; app.pollEpic();
    if (const int failed = epicExtras(app, *fake, owned, capture)) return failed;
    app.gogInstallKey(VK_ESCAPE, false);
    if (const int failed = gogExtras(app, capture)) return failed;
    app.openEpicInstall(owned);
    fake->parts = epic::ExtrasAnswer{owned.source_id, gog_install_ui::system(app.gog_install_ui_), epic::Extras{}}; app.pollEpic();
    app.gog_install_ui_.row = install_card::action;
    app.gogInstallAccept(); if (fake->installs != 1) return 1709;
    gog::InstallSnapshot download; download.product = owned.source_id; download.state = gog::InstallState::downloading; download.done = 3750; download.total = 10000;
    fake->download = download; app.pollEpic();
    if (app.gog_install_ui_.snapshot.progress().percent() != 37 || !capture(L"epic-download.png")) return 1710;
    app.gogInstallAccept(); if (fake->cancelled != 1) return 1711;
    app.gogInstallKey(VK_ESCAPE, false);
    auto local = owned; local.source_id = "LocalEpic"; local.account_id.clear(); local.installed = true; local.epic_managed = true;
    app.store_library_.push_back(local);
    app.startEpicGame(local);
    if (fake->launches != 1) return 1712;
    const auto before = dispatched.size(); fake->start = epic::LaunchResult{local, {L"synthetic-game.exe"}}; app.pollEpic();
    if (dispatched.size() != before + 1 || dispatched.back() != L"synthetic-game.exe") return 1713;
    if (!app.launchAnimationActive() || app.launch_animation_title_ != local.name) return 1728;
    // The game never shows and the launcher stays in front: past its longest wait it fades out.
    app.overlay_backend_.foreground = [window] { return window; };
    const auto launched = *app.launch_animation_started_ + std::chrono::seconds(static_cast<int>(launch_animation::longest) + 1);
    app.tickLaunchAnimation(launched);
    app.tickLaunchAnimation(launched + std::chrono::seconds(1));
    if (app.launchAnimationActive() || app.screen_ != ScreenMode::shelves) return 1729;
    app.epicCommand(epic::Command::logout);
    if (!app.epic_state_.account.empty() || app.store_library_.size() != 1 || !app.store_library_[0].epic_managed) return 1714;
    const auto launches = fake->launches; app.startEpicGame(local); if (fake->launches != launches) return 1715;
    return 0;
}
