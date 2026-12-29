// The Stores' "Switch" tab (macOS): a fixture list with pictures, the player's folder, a game's page, the
// wizard on a Mac that lacks Xcode and on one that has everything, a build with a fake engine and a built
// game's settings, in Tryb TV and in the desktop window. Nothing is built and no network is used.
#include "../src/platform/file_io.hpp"

int LauncherUiTest::switchTab(HWND window) {
    using namespace recomps_ui;
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / ("launchme-switch-" + std::to_string(GetCurrentProcessId()));
    std::error_code ec;
    fs::remove_all(root, ec);
    const auto put = [](const fs::path& file, std::string_view bytes) {
        std::error_code failed; fs::create_directories(file.parent_path(), failed);
        std::ofstream(file, std::ios::binary | std::ios::trunc).write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    };
    struct Title { const char* id; const char* name; const char* tier; bool second; };
    static constexpr Title titles[]{
        {"0100A00000010000", "Latawce nad Zatoką", "Plays on Mac", false}, {"0100A00000020000", "Kroniki Mgły", "Verified", false}, {"0400A00000030000", "Szlak Lodowca", "Playable", true},
        {"0100A00000040000", "Ogród Zegarów", "Reported working", false}, {"0100A00000050000", "Gwiezdny Kurier", "Partial", false}, {"0100A00000060000", "Miasto Kości", "Profile only", false},
        {"0400A00000070000", "Ostatnia Latarnia", "Profile only", true}, {"0100A00000080000", "Rzeka Snów", "Doesn't run yet", false}};
    std::string list = R"({"games":[)", art = "{\n";
    for (const auto& title : titles) {
        list += std::string(list.ends_with('[') ? "" : ",") + R"J({"name":")J" + title.name + R"J(","id":")J" + title.id + R"J(","update":"1.2.0 (v131072)","switch2":)J" + (title.second ? "true" : "false") + R"J(,"tier":")J" + title.tier +
                R"J(","platforms":["Mac"],"fps":"60","notes":["Pierwsze wczytanie trwa dłużej."],"issues":[{"r":"nx","n":12,"open":true,"t":"Ciemne cienie w jaskini"}],"engine":"Opening, menu and the first area play.","profileDate":"2026-12-06T13:55:47Z"})J";
        art += std::string("    \"") + title.id + "\": {\n        \"bannerUrl\": \"https://img-eshop.cdn.nintendo.net/i/" + title.id + "b.jpg\",\n        \"category\": [\n            \"Adventure\"\n        ],\n        \"iconUrl\": \"https://img-eshop.cdn.nintendo.net/i/" +
               title.id + "i.jpg\",\n        \"id\": \"" + title.id + "\",\n        \"publisher\": \"Studio Zatoka\"\n    },\n";
    }
    list += "]}"; art += "}\n";
    const std::string kite = titles[0].id;
    put(root / "gry" / ("Latawce [" + kite + "][v0].nsp"), "x");
    put(root / "gry" / "Latawce [0100A00000010800][v131072].nsp", "x");
    put(root / "gry" / "Kroniki [0100A00000020000][v0].xci", "x");
    put(root / "prod.keys", "header_key = 00\n");
    const auto bundle = [put, kite](const fs::path& app) {
        put(app / "Contents" / "Info.plist", "<plist><dict><key>CFBundleExecutable</key><string>nxnative</string><key>CFBundleIdentifier</key><string>org.example.launchme-test." + kite + "</string><key>DMTitleID</key><string>" + kite + "</string></dict></plist>");
        put(app / "Contents" / "MacOS" / "nxnative", "x");
        put(app / "Contents" / "Resources" / "dm" / "launcher.json", R"({"schema":1,"game":"0100A00000010000","settings":[
{"env":"DM_FPS","kind":"choice","section":"Game","label":"Frame rate","note":"The rate the game was tested at is 60.","default":"60","options":[["30","30 fps"],["60","60 fps"]]},
{"env":"DM_DOCKED","kind":"choice","section":"Game","label":"Console mode","note":"","default":"1","options":[["1","Docked"],["0","Handheld"]]},
{"env":"DM_RUMBLE","kind":"toggle","section":"Controls","label":"Rumble","note":"","default":"1","on":"1","off":"0"},
{"env":"DM_SCALE","kind":"range","section":"Performance","label":"Render scale","note":"Higher is sharper and slower.","default":"1.0","min":0.5,"max":2,"step":0.25}]})");
    };
    const auto able = std::make_shared<bool>(false);
    const auto hold = std::make_shared<std::atomic_bool>(true);

    Launcher app;
    app.hwnd_ = window; app.execute_ = fakeExecute;
    app.browse_ = [](const std::wstring& url) { dispatched.push_back(url); };
    app.settings_.launch_animation = false; app.settings_.glance = app.settings_.companion = false;
    app.store_hub_image_ = [](const std::string& image) { return jpegFixture(image.ends_with("i.jpg") ? 256 : 320, image.ends_with("i.jpg") ? 256 : 180, static_cast<uint32_t>(std::hash<std::string>{}(image))); };
    app.switch_machine_ = [able] {
        nxnative::Machine machine;
        machine.known = machine.apple_silicon = machine.metal = true;
        machine.system = *able ? "26.6" : "14.3"; machine.brew = "/opt/homebrew/bin/brew"; machine.python = "/opt/homebrew/bin/python3";
        if (*able) { machine.xcode = "/Applications/Xcode.app/Contents/Developer"; machine.xcode_version = "27.0"; }
        return machine;
    };
    app.recomp_download_ = [list, art, put](const std::wstring& url, const fs::path& file) { put(file, url.find(L"titledb") != url.npos ? art : url.find(L"nx-game-list") != url.npos ? list : std::string("{}")); return true; };
    app.recomp_services_ = [put, bundle, hold, machine = app.switch_machine_](std::function<bool()> cancelled, std::function<void(const recomp::Progress&)> progress) {
        recomp::Services services;
        services.cancelled = cancelled; services.progress = std::move(progress); services.now = [] { return int64_t{1}; };
        services.free_space = [](const fs::path&) { return std::optional<uint64_t>(1ull << 40); }; // Not this disk's.
        services.engine = [machine](const recomp::Request& request, const recomp::Services& all) { return nxnative::build(request, all, machine()); };
        services.run = [bundle, hold, cancelled](const fs::path&, const fs::path&, const std::vector<std::wstring>& arguments, const helper_process::Environment&, const std::function<void(std::string_view)>& line) {
            helper_process::Result result; result.started = result.ok = true;
            const auto out = std::find(arguments.begin(), arguments.end(), L"-o");
            if (out == arguments.end()) return result;
            line(R"({"ev":"stage","k":3,"n":7,"name":"Shaders","step":"Compile"})");
            Sleep(200); // The screen takes a few updates a second.
            line(R"({"ev":"progress","k":3,"n":7,"name":"Shaders","step":"Compile","frac":0.42,"eta":840})");
            while (hold->load() && !cancelled()) Sleep(5);
            bundle(*std::next(out));
            return result;
        };
        return services;
    };
    if (!app.renderer_.initialize(window)) return 13000;
    const auto pumpFor = [&](const std::function<bool()>& done) {
        for (int i = 0; i < 1000; ++i) {
            MSG message{};
            while (PeekMessageW(&message, window, remote_message, remote_message, PM_REMOVE)) app.onRemote(std::unique_ptr<RemoteMessage>(reinterpret_cast<RemoteMessage*>(message.lParam)));
            if (done()) return true;
            Sleep(5);
        }
        return false;
    };
    const auto capture = [&](const wchar_t* name) {
        wchar_t folder[4096]{};
        if (!GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096)) { app.paint(); return true; }
        for (int i = 0; i < 20; ++i) { app.paint(); Sleep(20); }
        return app.renderer_.captureForTest(fs::path(folder) / name, [&] { app.paint(); });
    };
    const auto rowOf = [&](std::string_view id) { for (size_t i = 0; i < app.plugin_page_.rows.size(); ++i) if (app.plugin_page_.rows[i].id == id) return static_cast<int>(i); return -1; };
    const auto pictures = [&] { return app.recomps_.picture_pending.empty() && std::all_of(app.plugin_page_.rows.begin(), app.plugin_page_.rows.end(), [&](const auto& row) { return !row.tile || row.image.empty() || row.top > app.plugin_page_.scroll + 400 || app.recomps_.pictures.contains(row.image); }); };
    const auto button = [&](Act act) { const auto& all = app.recomps_.ui.buttons; return std::any_of(all.begin(), all.end(), [&](const auto& one) { return one.act == act && one.enabled; }); };
    const auto marks = [&](Mark mark) { const auto& all = app.recomps_.ui.rows; return std::count_if(all.begin(), all.end(), [&](const auto& one) { return one.mark == mark; }); };
    const std::string id = nxnative::gameId(kite);

    // The tab: its list, the pictures that come after it, and the player's own folder.
    app.recompState().games.clear(); app.recompState().root = root / "installed"; app.recompState().switch_folder = root / "gry";
    app.store_tab_ = store_hub::launchers_tab; // Promocje would ask the shops.
    app.openStores();
    if (app.storeTabCount() != store_hub::tab_count || app.storeTabOf(store_hub::switch_id) != store_hub::switch_tab) return 13001;
    app.openStoreTab(store_hub::switch_tab);
    if (app.plugin_page_.plugin != store_hub::switch_id || !app.plugin_page_.tiled) return 13002;
    auto& nx = app.recomps_.nx;
    if (!pumpFor([&] { return nx.catalog && !nx.loading && !nx.art_loading && nx.scanned && pictures(); })) return 13003;
    if (nx.catalog->apps.size() != std::size(titles) || nx.owned.size() != 2 || rowOf(id) < 0 || app.plugin_page_.rows[static_cast<size_t>(rowOf(id))].badge != tr(L"Masz tę grę") || app.plugin_page_.rows[static_cast<size_t>(rowOf(id))].image.empty()) return 13004;
    if (!capture(L"stores-switch.png")) return 13005;

    // A game's page, and the wizard of a Mac that cannot build: it says what is missing and does not start.
    app.openRecomp(id);
    if (!app.recompOpen() || app.recomps_.ui.stage != Stage::game || !button(Act::install) || button(Act::play)) return 13006;
    if (!pumpFor([&] { return app.recomps_.picture_pending.empty(); }) || !capture(L"stores-switch-game.png")) return 13007;
    app.recompAct(Act::install, 0);
    if (!pumpFor([&] { return app.recomps_.checking.empty(); }) || app.recomps_.ui.stage != Stage::files || marks(Mark::bad) != 2 || button(Act::start)) return 13008;
    if (app.recomps_.given["game"].filename() != fs::path("Latawce [" + kite + "][v0].nsp") || !app.recomps_.given.contains("update")) return 13009;
    if (!capture(L"stores-switch-needs.png")) return 13010;
    app.closeRecomp();

    // A Mac with everything: the files known already, the keys given, the build, the game.
    *able = true;
    nx.machine = app.switch_machine_();
    put(userConfigDirectory() / "recomps" / "nxnative" / "engine-test" / "scripts" / "build_ipa_from_nsp.py", "#");
    app.openRecomp(id); app.recompAct(Act::install, 0);
    app.recompGive({{"keys", root / "prod.keys"}});
    if (!pumpFor([&] { return app.recomps_.checking.empty(); }) || marks(Mark::bad) || !button(Act::start)) return 13011;
    if (!capture(L"stores-switch-files.png")) return 13012;
    app.recompAct(Act::start, 0);
    if (!pumpFor([&] { return app.recomps_.job && app.recomps_.job->progress.total == 1000; }) || app.recomps_.ui.stage != Stage::running) return 13013;
    if (!capture(L"stores-switch-building.png")) return 13014;
    hold->store(false);
    if (!pumpFor([&] { return !app.recomps_.job && app.recomps_.ui.stage == Stage::done; }) || app.recomps_.ui.failed || !button(Act::play)) return 13015;
    if (!capture(L"stores-switch-done.png")) return 13016;

    // Its settings on the pad's card: ◀ ▶ change a value.
    app.closeRecomp(); app.openRecomp(id);
    if (!button(Act::play) || !button(Act::settings) || !button(Act::uninstall)) return 13017;
    app.recompAct(Act::settings, 0);
    if (!pumpFor([&] { return app.recomps_.ui.stage == Stage::settings; }) || nx.settings.size() != 4 || app.recomps_.ui.focus < focus_rows) return 13018;
    app.recompKey(VK_RIGHT, false);
    if (nx.settings[0].value != "30" || !nx.settings_changed) return 13019;
    app.recompKey(VK_LEFT, false);
    if (nx.settings[0].value != "60") return 13020;
    if (!capture(L"stores-switch-settings.png")) return 13021;
    nx.settings_changed = false; // Nothing is written to this Mac's preferences by a test.
    app.recompBack();
    if (app.recomps_.ui.stage != Stage::game) return 13022;
    app.closeRecomp();

    // The same in the desktop window.
    app.back();
    app.desktop_mode_ = true; app.buildDesktopSidebar();
    app.openStores(); app.openStoreTab(store_hub::switch_tab);
    if (!pumpFor([&] { return !nx.loading && pictures(); }) || !capture(L"stores-switch-desktop.png")) return 13023;
    app.openRecomp(id);
    if (!pumpFor([&] { return app.recomps_.picture_pending.empty(); }) || !capture(L"stores-switch-game-desktop.png")) return 13024;
    app.recompAct(Act::settings, 0);
    if (!pumpFor([&] { return app.recomps_.ui.stage == Stage::settings; }) || !capture(L"stores-switch-settings-desktop.png")) return 13025;
    nx.settings_changed = false;
    app.closeRecomp(); app.back(); app.desktop_mode_ = false;
    fs::remove_all(root, ec);
    return 0;
}
