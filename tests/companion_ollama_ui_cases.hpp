// Included after LauncherUiTest: Ustawienia → Integracje i AI → Model AI with Ollama (src/app/companion_ollama.cpp).
// A fixture server answers: no server yet, models offered for this (made-up) computer, a download with its
// bar, the chosen model's memory, and a game that gets this memory before it starts. Nothing leaves the test.
#include "companion_fixture.hpp"

int LauncherUiTest::companionOllama(HWND window) {
    using settings_ui::Id;
    const companion_fixture::Cast cast;
    Launcher app;
    app.hwnd_ = window; app.execute_ = fakeExecute;
    app.settings_ = AppSettings{};
    app.settings_.launch_animation = false; app.settings_.tour_done = true;
    app.settings_.companion = true;
    app.settings_.companion_provider = AppSettings::CompanionProvider::ollama;
    if (!app.renderer_.initialize(window)) return 9950;
    app.companion_assets_.ready = 1;
    const auto file_checks = std::make_shared<std::atomic_int>(0);
    app.companion_assets_.get = [file_checks](const std::wstring&, const std::wstring&, size_t) { ++*file_checks; return HttpResponse{}; };

    struct Fixture {
        std::mutex mutex;
        bool up = false, pulled = false, loaded = false;
        int released = 0, loads = 0, chats = 0;
        std::string system; // The last chat request's body.
    };
    const auto fixture = std::make_shared<Fixture>();
    const auto reply = [](std::string_view text) { HttpResponse out; out.status = 200; out.body.assign(text.begin(), text.end()); return out; };
    app.companion_.post = [fixture, reply](const std::wstring& url, const std::wstring&, const std::string& body) {
        std::lock_guard lock(fixture->mutex);
        if (!fixture->up) return HttpResponse{};
        if (url.ends_with(L"/api/tags"))
            return reply(std::string(R"({"models":[{"name":"mistral-nemo:12b","size":7100000000,"capabilities":["completion","tools"]},)") +
                         R"({"name":"nomic-embed-text:latest","size":274000000,"capabilities":["embedding"]})" +
                         (fixture->pulled ? R"(,{"name":"gemma4:e2b-it-qat","size":4300000000,"capabilities":["completion","tools","thinking"]}]})" : "]}"));
        if (url.ends_with(L"/api/ps"))
            return reply(fixture->loaded ? R"({"models":[{"name":"gemma4:e2b-it-qat","size":4900000000,"size_vram":4900000000}]})" : R"({"models":[]})");
        if (url.ends_with(L"/api/generate")) {
            const bool out = body.find(R"("keep_alive":0)") != std::string::npos;
            ++(out ? fixture->released : fixture->loads);
            fixture->loaded = !out;
            return reply("{}");
        }
        if (url.ends_with(L"/api/chat")) {
            ++fixture->chats; fixture->system = body; fixture->loaded = true;
            return reply(R"({"message":{"role":"assistant","content":"[smile]Fixture."},"done":true,"done_reason":"stop"})");
        }
        return HttpResponse{};
    };
    auto& state = app.companion_ollama_;
    state.measure = [] { return companion::ollama::Memory{32768, 8188, false}; };
    const auto go = std::make_shared<std::atomic_bool>(false);
    state.pull = [fixture, go](const std::wstring&, const std::wstring&, const std::string&, const companion::Stream::Piece& piece) {
        piece("{\"status\":\"pulling a\",\"digest\":\"sha256:a\",\"total\":4300000000,\"completed\":1900000000}\n");
        for (const auto until = GetTickCount64() + 5000; !go->load() && GetTickCount64() < until;) Sleep(5);
        { std::lock_guard lock(fixture->mutex); fixture->pulled = true; }
        piece("{\"status\":\"success\"}\n");
        HttpResponse out; out.status = 200; return out;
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
    const auto rowOf = [&](Id id, std::string_view key = {}) -> const settings_ui::Row* {
        for (const auto& row : app.settings_rows_) if (row.id == id && (key.empty() || row.key == key)) return &row;
        return nullptr;
    };
    const auto press = [&](Id id, std::string_view key = {}) {
        for (size_t i = 0; i < app.settings_rows_.size(); ++i)
            if (app.settings_rows_[i].id == id && (key.empty() || app.settings_rows_[i].key == key)) {
                app.settings_state_.selected[app.settings_state_.category] = static_cast<int>(i);
                app.settingsActivate();
                return true;
            }
        return false;
    };
    const auto count = [&](int Fixture::* what) { std::lock_guard lock(fixture->mutex); return (*fixture).*what; };

    // No server: what to do about it, and one press to look again.
    app.openCompanionSettings();
    app.openSettingsPage(settings_ui::Page::companion_model);
    if (!wait([&] { return state.looked; })) return 9951;
    if (!rowOf(Id::companion_ollama, "download") || !rowOf(Id::companion_ollama, "look") || rowOf(Id::companion_offer)) return 9952;
    if (!capture(L"companion-ollama-missing-tv.png")) return 9953;
    { std::lock_guard lock(fixture->mutex); fixture->up = true; }
    press(Id::companion_ollama, "look");
    if (!wait([&] { return state.server.answered; })) return 9954;

    // The page without a connection asks for her files once, not with every rebuild.
    for (int i = 0; i < 3; ++i) { app.buildSettingsRows(); pump(); }
    if (file_checks->load() > 1) return 9976;

    // An 8 GB card: Gemma 4 E4B recommended, the 26B one not offered at all; the player's own model is listed,
    // an embedding model is not.
    const auto* best = rowOf(Id::companion_offer, "gemma4:e4b-it-qat");
    if (!best || best->badge.empty() || rowOf(Id::companion_offer, "gemma4:26b-a4b-it-qat")) return 9955;
    if (!rowOf(Id::companion_offer, "mistral-nemo:12b") || rowOf(Id::companion_offer, "nomic-embed-text:latest")) return 9956;
    if (!rowOf(Id::companion_offer, "mistral-nemo:12b")->checked) return 9957; // The only one there: she uses it.
    if (!capture(L"companion-ollama-models-tv.png")) return 9958;

    // A download: its bar, then the model is hers.
    press(Id::companion_offer, "gemma4:e2b-it-qat");
    if (!wait([&] { return state.progress.total > 0; })) return 9959;
    const auto* pulling = rowOf(Id::companion_offer, "gemma4:e2b-it-qat");
    if (!pulling || pulling->progress < 0.4f || pulling->progress > 0.5f || pulling->value != tr(L"Anuluj")) return 9960;
    if (!capture(L"companion-ollama-download-tv.png")) return 9961;
    go->store(true);
    if (!wait([&] { return state.pulling.empty() && state.server.find("gemma4:e2b-it-qat"); })) return 9962;
    if (app.settings_.companion_ollama_model != "gemma4:e2b-it-qat" || !rowOf(Id::companion_offer, "gemma4:e2b-it-qat")->checked) return 9963;

    // Its memory, freed by hand.
    { std::lock_guard lock(fixture->mutex); fixture->loaded = true; }
    app.companionOllamaLook(true);
    if (!wait([&] { return state.server.inMemory("gemma4:e2b-it-qat"); })) return 9964;
    if (const auto* memory = rowOf(Id::companion_unload); !memory || !memory->checked || memory->description.find(L"4,9 GB") == std::wstring::npos) return 9965;
    if (!capture(L"companion-ollama-memory-tv.png")) return 9966;
    app.desktop_mode_ = true;
    app.openCompanionSettings();
    app.openSettingsPage(settings_ui::Page::companion_model);
    if (!capture(L"companion-ollama-desktop.png")) return 9967;
    press(Id::companion_unload);
    if (!wait([&] { return !state.server.inMemory("gemma4:e2b-it-qat"); }) || count(&Fixture::released) != 1) return 9968;

    // A game: the model leaves before it starts, wakes only for the player's own words, and "wraca po grze" loads it.
    const auto play = [&] {
        { std::lock_guard lock(fixture->mutex); fixture->loaded = true; }
        app.pending_launch_ = true;
        app.companionModelRelease();
    };
    app.settings_.companion_model_in_game = AppSettings::CompanionModelInGame::keep;
    play();
    if (state.resting) return 9969;
    app.settings_.companion_model_in_game = AppSettings::CompanionModelInGame::reload;
    play();
    if (!app.companionModelRests() || !wait([&] { return state.released == "gemma4:e2b-it-qat"; }) || count(&Fixture::released) != 2) return 9970;
    if (app.companionAccess().resolve().keep_alive != "1m") return 9971;
    app.pending_launch_ = false;
    app.companionModelReturn();
    if (app.companionModelRests() || !wait([&] { return count(&Fixture::loads) == 1; })) return 9972;
    app.settings_.companion_model_in_game = AppSettings::CompanionModelInGame::release;
    play();
    if (!wait([&] { return !state.released.empty(); })) return 9973;
    app.pending_launch_ = false;
    app.companionModelReturn();
    if (count(&Fixture::loads) != 1 || app.companionAccess().resolve().keep_alive != "30m") return 9974;
    // Another provider's model never rests: nothing of it is on this computer.
    app.settings_.companion_provider = AppSettings::CompanionProvider::gemini;
    play();
    if (state.resting || app.companionModelRests()) return 9975;
    app.pending_launch_ = false;
    return 0;
}
