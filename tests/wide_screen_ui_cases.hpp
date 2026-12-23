#pragma once
// Tryb TV on 21:9 and 32:9: a starting game's background fills the screen, screenshots keep their own shape in tiles
// of the screen's shape. Included after LauncherUiTest; captures: wide-*.png.
#include "../src/artwork/image_codec.hpp"
#include "../src/ui/artwork_fit.hpp"
#include "../src/ui/screenshots_view.hpp"

int LauncherUiTest::wideScreen(HWND window) {
    const auto shots = std::filesystem::temp_directory_path() / (L"launchme-ui-wide-" + std::to_wstring(GetTickCount64()));
    std::filesystem::create_directories(shots);
    struct Restore {
        HWND window; std::filesystem::path folder;
        ~Restore() {
            SetWindowPos(window, nullptr, 0, 0, 1600, 900, SWP_NOZORDER | SWP_NOMOVE | SWP_NOACTIVATE);
            std::error_code ec; std::filesystem::remove_all(folder, ec);
        }
    } restore{window, shots};
    SetWindowPos(window, nullptr, 0, 0, 2100, 900, SWP_NOZORDER | SWP_NOMOVE | SWP_NOACTIVATE);
    Launcher app; app.hwnd_ = window; app.execute_ = fakeExecute;
    app.foreground_ = [](HWND) { return false; };
    app.overlay_backend_.foreground = [window] { return window; };
    app.steam_libraries_ = [] { return std::vector<steam_accounts::Folder>{}; };
    app.settings_.screenshots_folder = shots; app.settings_.screenshots_steam = false;
    if (!app.renderer_.initialize(window)) return 16000;
    app.renderer_.resize();
    if (const auto view = app.renderer_.viewport(); std::abs(view.width - 2100) > 1 || std::abs(view.height - 900) > 1) return 16001;
    const auto pump = [&](uint64_t ms) {
        for (const auto end = GetTickCount64() + ms; GetTickCount64() < end; Sleep(5)) {
            MSG msg{};
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                if (msg.hwnd == window && msg.message == remote_message) { app.onRemote(std::unique_ptr<RemoteMessage>(reinterpret_cast<RemoteMessage*>(msg.lParam))); continue; }
                TranslateMessage(&msg); DispatchMessageW(&msg);
            }
        }
    };
    const auto capture = [&](const wchar_t* name) {
        wchar_t folder[4096]{};
        if (const auto count = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096); !count || count >= 4096) return true;
        app.notifications_.clear();
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] {
            app.paint();
            if (!app.screenshotsOpen()) return;
            app.screenshotsArtLost(); // A capture has a device of its own: the gallery reads its files again, as after a lost one.
            for (int i = 0; i < 60; ++i) { pump(15); app.paint(); }
        });
    };
    // A picture with a frame at its very edge: cut anywhere, the frame is missing there.
    const auto framed = [](uint32_t w, uint32_t h, uint8_t tint) {
        image_codec::Image image; image.width = w; image.height = h;
        image.pixels.resize(static_cast<size_t>(w) * h * 4);
        for (uint32_t y = 0; y < h; ++y) for (uint32_t x = 0; x < w; ++x) {
            auto* pixel = image.pixels.data() + (static_cast<size_t>(y) * w + x) * 4;
            const uint32_t edge = std::max(8u, h / 24);
            const bool rim = x < edge || y < edge || x >= w - edge || y >= h - edge;
            pixel[0] = rim ? 40 : static_cast<uint8_t>(tint + x * 90 / w); pixel[1] = rim ? 200 : static_cast<uint8_t>(60 + y * 90 / h);
            pixel[2] = rim ? 255 : static_cast<uint8_t>(150 - x * 60 / w); pixel[3] = 255;
        }
        return image_codec::encodePng(image);
    };
    auto library = std::make_unique<LibraryMessage>(); library->account = 1;
    library->games = {Game{1145360, L"Hades"}, Game{367520, L"Hollow Knight"}};
    for (auto& game : library->games) { game.installed = true; game.last_played = 500 - game.app_id % 7; }
    app.onLibrary(std::move(library));
    app.showCategory(0);

    // Filled from a store's 3.1:1 picture and a 16:9 one on 21:9; on 16:9 the former keeps its faded edge, as 16:9 on 32:9.
    using artwork_fit::fills; using artwork_fit::store_picture;
    if (!fills(store_picture, 21.0f / 9) || !fills(16.0f / 9, 21.0f / 9) || !fills(16.0f / 9, 16.0f / 10) || fills(store_picture, 16.0f / 9) || fills(16.0f / 9, 32.0f / 9)) return 16012;

    // Starting a game: a store's 3.1:1 picture and a 16:9 one, both over the whole screen.
    app.focusCard(0); app.launch();
    if (!app.launchAnimationActive()) return 16002;
    const auto hero = [&](const wchar_t* variable, uint32_t w, uint32_t h) {
        wchar_t file[4096]{};
        if (const auto count = GetEnvironmentVariableW(variable, file, 4096); count && count < 4096) {
            std::ifstream input(std::filesystem::path(file), std::ios::binary);
            std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(input), {}};
            if (!bytes.empty()) return bytes;
        }
        return framed(w, h, 90);
    };
    for (const auto& [variable, w, h, name] : {std::tuple{L"LAUNCHME_UI_HERO", 1920u, 620u, L"wide-launch-hero.png"}, {L"LAUNCHME_UI_HERO_16X9", 1280u, 720u, L"wide-launch-16x9.png"}}) {
        app.renderer_.setHero(0, hero(variable, w, h));
        app.launch_animation_started_ = std::chrono::steady_clock::now() - std::chrono::milliseconds(4000);
        if (!capture(name)) return 16003;
    }
    app.stopLaunchAnimation(); app.pending_launch_ = false; app.game_sessions_.clear();

    // The gallery: tiles of the screen's shape; every picture whole.
    const screenshots_ui::Layout wide{2100, 900}, usual{1600, 900}, handheld{1280, 800}, widest{3200, 900};
    if (std::abs(usual.shape() - 16.0f / 9) > 0.001f || usual.imageHeight() != std::round(usual.tileWidth() * 9 / 16) || std::abs(wide.shape() - 21.0f / 9) > 0.001f ||
        handheld.shape() != 1.6f || widest.shape() != screenshots_ui::Layout::widest || widest.columns() != 6) return 16004;
    const Game& game = app.public_library_.front();
    uint64_t taken = 1766300000;
    for (const auto& [w, h, tint] : {std::tuple{1680u, 720u, 40}, {1280u, 720u, 90}, {1720u, 720u, 140}, {960u, 720u, 20}, {1280u, 800u, 70}, {2560u, 720u, 110}})
        if (!screenshots::saveCapturedBytes(shots, {gameKey(game), game.app_id, 0, game.name, game.source}, framed(w, h, static_cast<uint8_t>(tint)), L".png", w, h, taken -= 3600)) return 16005;
    app.openScreenshots();
    for (int i = 0; i < 200 && (app.screenshots_.scan_busy || app.screenshots_.ui.visible.size() != 6); ++i) pump(20);
    if (!app.screenshotsOpen() || app.screenshots_.ui.visible.size() != 6) return 16006;
    app.screen_transition_ = 1;
    for (int i = 0; i < 60; ++i) { app.tickScreenshots(0.03f); pump(15); app.paint(); }
    for (int i = 0; i < 6; ++i)
        if (!app.renderer_.screenshotThumbnailSize(static_cast<size_t>(i)).width) {
            std::cerr << "picture " << i << " missing; asked " << app.screenshots_.thumbs_requested.size() << ", reading " << app.screenshots_.thumbs_reading << '\n';
            return 16010;
        }
    if (!capture(L"wide-screenshots.png")) return 16007;
    app.screenshots_.ui.focus = 0;
    app.accept();
    for (int i = 0; i < 60; ++i) { app.tickScreenshots(0.03f); pump(15); app.paint(); }
    if (!app.screenshots_.ui.viewer_open || !capture(L"wide-screenshot-open.png")) return 16008;
    app.back();
    SetWindowPos(window, nullptr, 0, 0, 1600, 900, SWP_NOZORDER | SWP_NOMOVE | SWP_NOACTIVATE);
    app.renderer_.resize();
    for (int i = 0; i < 40; ++i) { app.tickScreenshots(0.03f); pump(10); app.paint(); }
    if (!capture(L"wide-screenshots-16x9.png")) return 16009;
    app.desktop_mode_ = true;
    for (int i = 0; i < 40; ++i) { app.tickScreenshots(0.03f); pump(10); app.paint(); }
    const bool desktop = capture(L"wide-screenshots-desktop.png");
    app.desktop_mode_ = false;
    if (!desktop) return 16011;
    app.closeScreenshots();
    return 0;
}
