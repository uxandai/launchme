// Interfejs → Tapeta → Animowane: "Wallpaper Engine (Video)" is the third source; its gallery lists
// the subscribed videos (wallpaper_engine_tests.cpp covers the scan) with their preview pictures, and
// the focused one's moving preview is the file itself. LAUNCHME_UI_WALLPAPER_ENGINE_LIBRARY=<Steam
// library folder> lists that library's real items for the captures (wallpaper-engine*.png) instead
// of the two made up here.
#include "../src/artwork/wallpaper_sources.hpp"

int LauncherUiTest::wallpaperEngine(HWND window) {
    Launcher app; app.hwnd_ = window; app.execute_ = fakeExecute;
    app.foreground_ = [](HWND) { return true; };
    if (!app.renderer_.initialize(window)) return 4400;
    const auto capture = [&](const wchar_t* name) {
        wchar_t folder[4096]{};
        if (!GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096)) return true;
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); });
    };
    auto library = std::filesystem::temp_directory_path() / (L"launchme-ui-wallpaper-engine-" + std::to_wstring(GetCurrentProcessId()));
    struct Cleanup { std::filesystem::path root; ~Cleanup() { std::error_code ec; std::filesystem::remove_all(root, ec); } } cleanup{library};
    const auto workshop = library / L"steamapps" / L"workshop" / L"content" / L"431960";
    const auto write = [](const std::filesystem::path& file, std::string_view text) {
        std::filesystem::create_directories(file.parent_path());
        std::ofstream output(file, std::ios::binary); output.write(text.data(), static_cast<std::streamsize>(text.size()));
    };
    const auto picture = pngFixture();
    for (const auto& [id, title, type] : {std::tuple{"1", "Neon City Rain", "video"}, std::tuple{"2", "Forest Loop", "video"}, std::tuple{"3", "A Scene", "scene"}}) {
        write(workshop / id / L"project.json", std::string(R"({"type":")") + type + R"(","file":"clip.mp4","preview":"preview.png","title":")" + title + R"("})");
        write(workshop / id / L"clip.mp4", "video");
        write(workshop / id / L"preview.png", std::string_view(reinterpret_cast<const char*>(picture.data()), picture.size()));
    }
    if (wchar_t real[4096]{}; GetEnvironmentVariableW(L"LAUNCHME_UI_WALLPAPER_ENGINE_LIBRARY", real, 4096)) library = real;

    if (wallpaper_sources::workshopVideo(1, {library}) != workshop / L"1" / L"clip.mp4" ||
        !wallpaper_sources::workshopVideo(3, {library}).empty()) return 27008;
    app.openWallpaperBrowser();
    if (!app.artworkOpen() || !app.artwork_state_.wallpaper) return 4401;
    app.showArtworkCategory(1);
    const auto& choices = app.artwork_state_.choices;
    if (choices != std::vector{ArtworkProvider::motionbgs, ArtworkProvider::steam_backgrounds, ArtworkProvider::wallpaper_engine}) return 4402;
    app.chooseArtworkProvider(2);
    if (app.artwork_state_.activeProvider() != ArtworkProvider::wallpaper_engine) return 4403;
    {
        std::lock_guard lock(app.artwork_jobs_->mutex);
        const auto& jobs = app.artwork_jobs_->jobs;
        if (std::none_of(jobs.begin(), jobs.end(), [](const auto& job) {
                return job.type == ArtworkBrowserMessage::Type::list && job.wallpaper && job.provider == ArtworkProvider::wallpaper_engine; })) return 4404;
        app.artwork_jobs_->jobs.clear();
    }
    auto listed = std::make_unique<ArtworkBrowserMessage>();
    listed->generation = app.artwork_jobs_->generation.load(); listed->wallpaper = true;
    listed->page = wallpaper_sources::wallpaperEngine(L"", 0, {library});
    const auto assets = listed->page.assets;
    if (assets.empty() || (!GetEnvironmentVariableW(L"LAUNCHME_UI_WALLPAPER_ENGINE_LIBRARY", nullptr, 0) && assets.size() != 2)) return 4405;
    app.onArtworkBrowser(std::move(listed));
    if (app.artwork_state_.assets.size() != assets.size() || !app.artwork_state_.status.empty()) return 4406;
    // No video is requested while still on the rail. Moving onto the tile starts its preview.
    if (app.wallpaper_preview_id_ != 0) return 4413;
    app.artwork_state_.gallery = true;
    app.syncArtworkPreview();
    if (app.wallpaper_preview_id_ != assets.front().id) return 4414;
    // Tiles from the preview pictures; the focused video's preview is the file where it is.
    {
        std::lock_guard lock(app.artwork_jobs_->mutex);
        const auto& jobs = app.artwork_jobs_->jobs;
        const auto preview = std::find_if(jobs.begin(), jobs.end(), [](const auto& job) { return job.type == ArtworkBrowserMessage::Type::preview; });
        if (preview == jobs.end() || preview->provider != ArtworkProvider::wallpaper_engine || preview->asset.id != assets[0].id) return 4407;
        if (wallpaper_sources::preview(preview->asset, library / L"unused") != std::filesystem::path(assets[0].url)) return 4408;
    }
    for (const auto& asset : assets) {
        auto tile = std::make_unique<ArtworkBrowserMessage>();
        tile->type = ArtworkBrowserMessage::Type::thumbnail; tile->generation = app.artwork_jobs_->generation.load();
        tile->asset_id = asset.id; tile->wallpaper = true;
        tile->bytes = wallpaper_sources::thumbnail(asset);
        if (tile->bytes.empty()) return 4409;
        app.onArtworkBrowser(std::move(tile));
    }
    app.paint();
    if (!capture(L"wallpaper-engine.png")) return 4410;
    app.openArtworkProviders();
    if (!app.artwork_state_.provider_open || app.artwork_state_.provider_row != 2) return 4411;
    app.paint();
    if (!capture(L"wallpaper-engine-sources.png")) return 4412;
    app.chooseArtworkProvider(2);

    // The next page comes by itself near the end, once, under the pictures there are; a repeated one is left out.
    {
        auto& state = app.artwork_state_;
        const auto lists = [&] {
            std::lock_guard lock(app.artwork_jobs_->mutex);
            const auto& jobs = app.artwork_jobs_->jobs;
            return std::count_if(jobs.begin(), jobs.end(), [](const auto& job) { return job.type == ArtworkBrowserMessage::Type::list && job.append && job.page == 1; });
        };
        state.more = true; state.selected = 0;
        app.requestArtworkThumbnails(); app.requestArtworkThumbnails();
        if (!state.loading_more || lists() != 1) return 4415;
        app.paint();
        if (!capture(L"wallpaper-more.png")) return 4416;
        auto next = std::make_unique<ArtworkBrowserMessage>();
        next->generation = app.artwork_jobs_->generation.load(); next->wallpaper = true; next->append = true; next->page_number = 1;
        next->page.provider = ArtworkProvider::wallpaper_engine;
        next->page.assets = {state.assets.front()};
        for (uint32_t i = 0; i < 30; ++i) { GridAsset asset = assets.front(); asset.id = 0x50001000u + i; next->page.assets.push_back(asset); }
        const auto before = state.assets.size();
        app.onArtworkBrowser(std::move(next));
        if (state.loading_more || state.more || state.last_page != 1 || state.assets.size() != before + 30) return 4417;
        // A page key moves by a screen, and a picture without a small copy says so.
        app.artworkPage(1);
        if (!state.gallery || state.selected < 2) return 4418;
        state.missing.insert(state.assets[state.selected].id);
        app.paint();
        if (!capture(L"wallpaper-missing.png")) return 4419;
    }
    // Ostatnie: ten, newest first, only those whose file is there; one of them is on at once.
    {
        auto& state = app.artwork_state_;
        const auto videos = library / L"used";
        app.settings_.recent_wallpapers.clear(); app.settings_.wallpaper = AppSettings::WallpaperKind::none; app.settings_.wallpaper_file.clear();
        for (int i = 0; i < 12; ++i) {
            const auto file = videos / (std::to_wstring(i) + L".mp4");
            write(file, "video");
            app.useWallpaper(true, file, 100u + static_cast<uint32_t>(i), L"Clip | " + std::to_wstring(i));
        }
        const auto still = videos / L"still.png";
        write(still, std::string_view(reinterpret_cast<const char*>(picture.data()), picture.size()));
        app.useWallpaper(false, still, 500, L"Still");
        const auto& recent = app.settings_.recent_wallpapers;
        if (recent.size() != AppSettings::recent_wallpapers_kept || recent[0].id != 500 || recent[1].id != 111 || recent[1].title.find(L'|') != std::wstring::npos) return 4420;
        std::error_code ec;
        std::filesystem::remove(recent[3].file, ec);
        app.showArtworkCategory(2);
        if (state.assets.size() != 9 || state.loading || state.providerChoice() || state.applied_id != 500 || !state.assets[0].preview.empty() || state.assets[1].preview.empty()) return 4421;
        app.renderer_.setArtworkThumbnail(0, shareImage(wallpaper_sources::fileThumbnail(still)), false);
        for (const auto& asset : state.assets) if (!asset.preview.empty()) state.missing.insert(asset.id);
        state.gallery = true; state.selected = 1;
        app.syncArtworkPreview();
        if (app.wallpaper_preview_ != std::filesystem::path(state.assets[1].url)) return 4422;
        app.paint();
        if (!capture(L"wallpaper-recent.png")) return 4423;
        app.artworkAccept();
        if (app.settings_.wallpaper != AppSettings::WallpaperKind::video || app.settings_.wallpaper_id != 111 || recent[0].id != 111 || recent[1].id != 500 || recent.size() != 10) return 4424;
    }
    return 0;
}
