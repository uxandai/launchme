// Included after LauncherUiTest: Ustawienia → Integracje i AI without her downloaded files (src/app/companion_assets.cpp).
// Her switch is locked and the row under it offers "Pobierz wymagane pliki"; the download shows a bar (Tryb TV
// and the desktop window), then she can be switched on; a newer pack on the release turns the row into
// "Zaktualizuj pliki asystentki" naming what changed. The release is a local folder: nothing reaches GitHub.
#include "companion_fixture.hpp"
#include "../src/platform/zip_archive.hpp"

int LauncherUiTest::companionAssets(HWND window) {
    namespace ca = companion_assets;
    const companion_fixture::Cast cast;
    Launcher app;
    app.hwnd_ = window; app.execute_ = fakeExecute;
    app.settings_ = AppSettings{};
    app.settings_.companion = false; app.settings_.launch_animation = false; app.settings_.tour_done = true;
    if (!app.renderer_.initialize(window)) return 9900;
    const auto root = userConfigDirectory() / L"companion-assets-test";
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    const auto release = root / L"release";
    std::filesystem::create_directories(release);
    const auto pack = [&](const wchar_t* name, std::string_view body) {
        zip_archive::Writer zip;
        zip.open(release / name);
        zip.add("readme.txt", body);
        zip.finish();
        return ca::Entry{{}, name, std::filesystem::file_size(release / name), updater::sha256File(release / name)};
    };
    auto memory = pack(L"companion-memory-win-x64-1.zip", "memory one"), characters = pack(L"companion-characters-1.zip", "pictures one");
    std::string manifest_text;
    const auto publish = [&](const ca::Entry& m, const ca::Entry& c) {
        manifest_text = R"({"packs":[{"id":")" + std::string(ca::packId(ca::Pack::memory)) + R"(","file":")" + text_encoding::utf8Lenient(m.file) +
                        R"(","size":)" + std::to_string(m.size) + R"(,"sha256":")" + m.sha256 + R"("},{"id":"characters","file":")" +
                        text_encoding::utf8Lenient(c.file) + R"(","size":)" + std::to_string(c.size) + R"(,"sha256":")" + c.sha256 + R"("}]})";
    };
    publish(memory, characters);
    auto& state = app.companion_assets_;
    state.root = root;
    state.ready = -1;
    auto requests = std::make_shared<std::atomic_int>(0);
    state.get = [&, requests](const std::wstring& url, const std::wstring&, size_t) {
        ++*requests;
        HttpResponse reply;
        if (url != ca::assetUrl(ca::manifest_file)) return reply;
        reply.status = 200;
        reply.body.assign(manifest_text.begin(), manifest_text.end());
        return reply;
    };
    // The download stops halfway until the test lets it go: the bar is captured there.
    auto go = std::make_shared<std::atomic_bool>(false);
    state.download = [release, go](const std::wstring& url, const std::filesystem::path& partial, uint64_t total, const std::function<bool()>& cancel,
                                   const std::function<void(uint64_t)>& progress, const std::function<bool(std::wstring_view)>& allowed) {
        if (!allowed(url)) return DownloadError::invalid_response;
        progress(total * 45 / 100);
        for (const auto until = GetTickCount64() + 5000; !go->load() && !cancel() && GetTickCount64() < until;) Sleep(5);
        std::error_code error;
        std::filesystem::copy_file(release / std::filesystem::path(url.substr(url.rfind(L'/') + 1)), partial, std::filesystem::copy_options::overwrite_existing, error);
        if (error) return DownloadError::network;
        progress(total);
        return DownloadError::none;
    };
    const auto pump = [&] {
        MSG m{}; while (PeekMessageW(&m, window, remote_message, remote_message, PM_REMOVE))
            app.onRemote(std::unique_ptr<RemoteMessage>(reinterpret_cast<RemoteMessage*>(m.lParam)));
    };
    const auto wait = [&](const auto& ready) {
        for (const auto until = GetTickCount64() + 5000; GetTickCount64() < until;) { pump(); if (ready()) return true; Sleep(5); }
        return false;
    };
    wchar_t folder[4096]{};
    const bool capturing = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096) > 0;
    const auto capture = [&](const wchar_t* name) {
        if (!capturing) { app.paint(); return true; }
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); });
    };
    const auto rowOf = [&](settings_ui::Id id) -> const settings_ui::Row* {
        for (const auto& row : app.settings_rows_) if (row.id == id) return &row;
        return nullptr;
    };
    const auto select = [&](settings_ui::Id id) {
        for (size_t i = 0; i < app.settings_rows_.size(); ++i)
            if (app.settings_rows_[i].id == id) { app.settings_state_.selected[app.settings_state_.category] = static_cast<int>(i); return true; }
        return false;
    };

    // Missing: her switch is locked, the row under it is the button, the release's sizes in its text.
    if (app.companionAssetsReady()) return 9901;
    app.openCompanionSettings();
    if (!wait([&] { return state.manifest.has_value(); })) return 9902; // The manifest, once a run.
    app.buildSettingsRows();
    const auto* toggle = rowOf(settings_ui::Id::companion);
    const auto* files = rowOf(settings_ui::Id::companion_assets);
    if (!toggle || !toggle->locked || !files || files->title != tr(L"Pobierz wymagane pliki") || files->value != tr(L"Niepobrane")) return 9903;
    if (files->description.find(tr(L"Model pamięci asystentki (ONNX)")) == std::wstring::npos || files->description.find(L" KB)") == std::wstring::npos) return 9904; // The release's size (tiny test packs: KB).
    if (!capture(L"companion-assets-missing.png")) return 9905;
    // The switch does not turn on; it says why.
    select(settings_ui::Id::companion);
    app.settingsActivate();
    if (app.settings_.companion || state.status != tr(L"Najpierw pobierz wymagane pliki.")) return 9906;

    // The download: a bar under the row while it runs, Tryb TV and the desktop window.
    select(settings_ui::Id::companion_assets);
    app.settingsActivate();
    if (!state.busy) return 9907;
    if (!wait([&] { return state.received > 0; })) return 9908;
    app.buildSettingsRows();
    files = rowOf(settings_ui::Id::companion_assets);
    if (!files || files->progress <= 0 || files->progress >= 1 || files->title != tr(L"Pobieranie plików asystentki…") || files->value.find(L'%') == std::wstring::npos) return 9909;
    if (!capture(L"companion-assets-progress-tv.png")) return 9910;
    app.desktop_mode_ = true;
    app.openCompanionSettings();
    if (!capture(L"companion-assets-progress-desktop.png")) return 9911;
    go->store(true);
    if (!wait([&] { return !state.busy; })) return 9912;
    if (!app.companionAssetsReady()) { std::wcerr << L"status: " << state.status << L"\n"; return 9913; }
    const auto done = ca::installed(root);
    if (!ca::has(root, done, ca::Pack::memory) || !ca::has(root, done, ca::Pack::characters)) return 9914;
    app.buildSettingsRows();
    files = rowOf(settings_ui::Id::companion_assets);
    toggle = rowOf(settings_ui::Id::companion);
    if (!files || files->value != tr(L"Pobrane") || files->progress >= 0 || !toggle || toggle->locked) return 9915;
    if (!capture(L"companion-assets-ready-desktop.png")) return 9916;
    // Now she can be switched on.
    select(settings_ui::Id::companion);
    app.settingsActivate();
    if (!app.settings_.companion) return 9917;

    // A newer build of her pictures on the release: "Zaktualizuj" names it; only that pack is fetched.
    characters = pack(L"companion-characters-2.zip", "pictures two");
    publish(memory, characters);
    app.companionAssetsCheck(true);
    if (!wait([&] { return !state.checking && !app.companionAssetUpdates().empty(); })) return 9918;
    app.buildSettingsRows();
    files = rowOf(settings_ui::Id::companion_assets);
    if (!files || files->title != tr(L"Zaktualizuj pliki asystentki") || files->description.find(tr(L"Grafiki postaci")) == std::wstring::npos ||
        files->description.find(tr(L"Model pamięci asystentki (ONNX)")) != std::wstring::npos) return 9919;
    if (!capture(L"companion-assets-update-desktop.png")) return 9920;
    select(settings_ui::Id::companion_assets);
    app.settingsActivate();
    if (!wait([&] { return !state.busy; })) return 9921;
    if (ca::installed(root)["characters"] != characters.sha256 || ca::installed(root)[std::string(ca::packId(ca::Pack::memory))] != memory.sha256) return 9922;
    if (!app.companionAssetUpdates().empty()) return 9923;

    // Her switch on with her files gone (a profile from another PC): off at start, fetched, back on.
    std::filesystem::remove_all(root / L"memory", ec);
    std::filesystem::remove(root / L"installed.txt", ec);
    state.ready = -1;
    app.settings_.companion = true;
    app.companionAssetsStart();
    if (app.settings_.companion || !state.enable_after) return 9924;
    app.companionAssetsDownload();
    if (!wait([&] { return !state.busy; })) return 9925;
    if (!app.settings_.companion || state.enable_after) return 9926;
    std::filesystem::remove_all(root, ec);
    return 0;
}
