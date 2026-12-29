// Included after LauncherUiTest: a large library. Checked: two backgrounds cross-fading are sharpened once each.
// Measured by hand with LAUNCHME_PERF_VIEW=-1 (or one library_view::View, 100: the desktop window): what a focus move,
// a frame's step and its drawing cost the processor, over LAUNCHME_PERF_GAMES games (1500) and LAUNCHME_PERF_FRAMES frames.
int LauncherUiTest::libraryPerf(HWND window) {
    using Clock = std::chrono::steady_clock;
    Launcher app; app.hwnd_ = window; app.execute_ = fakeExecute;
    app.settings_.launch_animation = false; app.settings_.glance = app.settings_.companion = false;
    app.settings_.show_uninstalled = true;
    if (!app.renderer_.initialize(window)) return 31000;
    wchar_t text[32]{};
    const auto number = [&](const wchar_t* name, int fallback) { return GetEnvironmentVariableW(name, text, 32) ? _wtoi(text) : fallback; };
    const auto count = static_cast<uint32_t>(std::clamp(number(L"LAUNCHME_PERF_GAMES", 1500), 50, 20000));
    const int only = number(L"LAUNCHME_PERF_VIEW", -2), frames = std::clamp(number(L"LAUNCHME_PERF_FRAMES", 60), 10, 5000);
    static constexpr const wchar_t* words[] = {L"Shadow", L"Legends of", L"Star", L"Crimson", L"Iron", L"The Last", L"Ocean", L"Neon", L"Kingdom", L"Echoes"};
    const auto name = [&](uint32_t i) { return std::wstring(words[i % 10]) + L' ' + words[(i / 10) % 10] + L' ' + std::to_wstring(i); };
    auto library = std::make_unique<LibraryMessage>(); library->account = 1;
    std::vector<uint32_t> favourites, others;
    for (uint32_t i = 0; i < count * 2 / 3; ++i) {
        Game game{1000 + i, name(i)};
        game.installed = i % 4 != 0; game.last_played = i < 40 ? 1000 - i : 0;
        (i % 3 ? others : favourites).push_back(game.app_id);
        library->games.push_back(std::move(game));
    }
    library->collections.push_back(SteamCollection{L"Na kanapę", favourites, "couch"});
    library->collections.push_back(SteamCollection{L"Reszta", others, "rest"});
    app.onLibrary(std::move(library));
    app.settings_.enabled_pc_sources.insert({"gog", "epic"});
    auto pc = std::make_unique<PcLibraryMessage>(); pc->generation = app.pc_token_->load();
    for (uint32_t i = count * 2 / 3; i < count; ++i) {
        Game game; game.source = i % 2 ? GameSource::gog : GameSource::epic; game.source_id = std::to_string(i); game.name = name(i); game.installed = i % 4 != 0;
        pc->library.visible.push_back(std::move(game));
    }
    app.onPcLibrary(std::move(pc));
    app.openLibrary();
    if (app.cards_.size() < count * 2 / 3) return 31001;
    const auto cover = pngFixture(120, 200, 200), poster = pngFixture(90, 200, 300), hero = pngFixture(70, 620, 200);
    const auto pictures = [&] {
        const size_t first = app.selected_ > 60 ? app.selected_ - 60 : 0, end = std::min(app.cards_.size(), app.selected_ + 90);
        for (size_t i = first; i < end; ++i) {
            if (!app.renderer_.hasCover(i)) app.renderer_.setCover(i, cover, {});
            if (!app.renderer_.hasPoster(i)) app.renderer_.setPoster(i, shareImage(std::vector<uint8_t>(poster)));
        }
        if (app.selected_ < app.cards_.size()) app.renderer_.setHero(app.selected_, hero, HeroTone::full, true);
    };
    struct Cost { double total = 0, worst = 0; int n = 0; void add(double ms) { total += ms; worst = std::max(worst, ms); ++n; } double mean() const { return n ? total / n : 0; } };
    const auto time = [](Cost& cost, const auto& work) { const auto began = Clock::now(); work(); cost.add(std::chrono::duration<double, std::milli>(Clock::now() - began).count()); };
    const auto measure = [&](const std::string& label) {
        app.focusCard(app.cards_.size() / 2); pictures();
        for (int i = 0; i < 30; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); }
        app.paint(); Sleep(200); app.paint();
        Cost move, step, draw, still, still_draw;
        for (int i = 0; i < frames; ++i) {
            if (i % 6 == 0) { time(move, [&] { app.focusCard((app.selected_ + 7) % app.cards_.size()); }); pictures(); }
            app.last_frame_ = Clock::now() - std::chrono::microseconds(16600);
            time(step, [&] { app.tick(); });
            time(draw, [&] { app.paint(); });
        }
        for (int i = 0; i < 40; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); }
        for (int i = 0; i < frames / 2; ++i) {
            app.last_frame_ = Clock::now() - std::chrono::microseconds(16600);
            time(still, [&] { app.tick(); });
            time(still_draw, [&] { app.paint(); });
        }
        std::cout << "perf " << label << ": cards=" << app.cards_.size() << std::fixed << std::setprecision(2) << " move=" << move.mean() << "/" << move.worst << " tick=" << step.mean() << "/"
                  << step.worst << " paint=" << draw.mean() << "/" << draw.worst << " still tick=" << still.mean() << " paint=" << still_draw.mean() << " ms, picture slots=" << app.renderer_.pictureSlots() << "\n" << std::flush;
        return step.mean() + draw.mean();
    };
    if (only == 200) { // Szukaj: what a letter costs, the first over a fresh library and the next ones.
        for (const wchar_t* typed : {L"s", L"sh", L"shadow", L"shadow star", L"shdaow", L"qqqqqqq"}) {
            app.openSearch(); app.search_query_ = L"x"; app.updateSearch();
            Cost letter; app.search_query_ = typed;
            for (int i = 0; i < 10; ++i) time(letter, [&] { app.updateSearch(true); });
            std::cout << "perf search " << text_encoding::utf8(typed) << ": " << std::fixed << std::setprecision(2) << letter.mean() << "/" << letter.worst << " ms, " << app.search_total_ << " found\n" << std::flush;
            app.back();
        }
        return 0;
    }
    if (only == 201) { // Szukaj drawn: the focus going along what was found, in each look.
        app.screen_motion_for_test_ = true;
        const bool paced = number(L"LAUNCHME_PERF_PACED", 1) != 0;
        app.renderer_.setHighQualityEffects(number(L"LAUNCHME_PERF_HQ", 1) != 0);
        for (const auto look : {AppSettings::SearchLook::covers, AppSettings::SearchLook::list})
            for (const auto art : {AppSettings::SearchArt::poster, AppSettings::SearchArt::square, AppSettings::SearchArt::landscape}) {
                app.settings_.search_look = look; app.settings_.search_art = art;
                app.openSearch(); app.search_query_ = L"s"; app.updateSearch(); pictures();
                for (int i = 0; i < 40; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); app.paint(); }
                Sleep(200); app.paint();
                Cost draw;
                for (int i = 0; i < frames * 4; ++i) {
                    if (i % 12 == 0) app.finderFocus((app.finder_.focus + 1) % static_cast<int>(std::min<size_t>(8, app.finder_.rows.size())), false);
                    app.last_frame_ = Clock::now() - std::chrono::microseconds(16600);
                    app.tick();
                    const auto next = Clock::now() + std::chrono::microseconds(16600);
                    time(draw, [&] { app.paint(); app.renderer_.waitForGpuForTest(); });
                    if (paced) std::this_thread::sleep_until(next); // The graphics card at its everyday clocks.
                }
                std::cout << "perf search " << (look == AppSettings::SearchLook::covers ? "covers " : "list ") << static_cast<int>(art) << ": " << std::fixed << std::setprecision(2) << draw.mean() << "/" << draw.worst << " ms a frame, " << app.finder_.covers << " covers\n" << std::flush;
                app.back();
            }
        return 0;
    }
    // A background goes through the sharpening shader once, whatever its shape, however long it is shown or cross-fades:
    // once a frame, and once for every strip of a fading edge (0.9.24), brought this view down to a few frames a second.
    app.renderer_.setWallpaperUpscale(true);
    app.library_controls_.options.view = library_view::View::overview; app.applyLibraryOptions();
    if (!app.libraryOverview()) return 31004;
    if (only < 0) for (const bool alike : {true, false}) {
        const auto picture = [](const wchar_t* name, std::vector<uint8_t> fixture) { // LAUNCHME_UI_ART_LIBRARY: real ones, for a look at the captures.
            wchar_t from[4096]{};
            const auto size = GetEnvironmentVariableW(L"LAUNCHME_UI_ART_LIBRARY", from, 4096);
            if (!size || size >= 4096) return fixture;
            std::ifstream input(std::filesystem::path(from) / name, std::ios::binary);
            std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(input), {}};
            return bytes.empty() ? fixture : bytes;
        };
        const auto wide = picture(L"292030_library_hero.jpg", pngFixture(70, 620, 200));
        const auto other = alike ? picture(L"1245620_library_hero.jpg", pngFixture(150, 620, 200)) : pngFixture(150, 280, 200);
        const size_t at = alike ? 20 : 30;
        for (const auto& [index, bytes] : {std::pair{at, &wide}, std::pair{at + 1, &other}}) {
            auto message = std::make_unique<CoverMessage>();
            message->key = gameKey(app.cards_[index].game); message->generation = app.jobs_->generation.load();
            message->kind = CoverMessage::Kind::hero; message->bytes = *bytes;
            app.onCover(std::move(message));
        }
        app.focusCard(at);
        for (int i = 0; i < 40; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); app.paint(); Sleep(10); }
        app.focusCard(at + 1);
        wchar_t folder[4096]{};
        const auto length = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096);
        app.renderer_.sharpened_for_test = 0;
        for (int i = 0; i < 80; ++i) {
            app.tick(); app.paint();
            Sleep(10);
        }
        const unsigned passes = app.renderer_.sharpened_for_test;
        if (length && length < 4096) { // Both pictures half-way, then the new one alone.
            const auto name = std::filesystem::path(folder) / (alike ? L"cross-fade-alike" : L"cross-fade-other");
            const auto rest = [&] { for (int i = 0; i < 30; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); app.paint(); Sleep(15); } };
            app.renderer_.captureForTest(name.wstring() + L".png", [&] {
                app.focusCard(at); rest(); app.focusCard(at + 1);
                for (int i = 0; i < 12; ++i) { app.last_frame_ -= std::chrono::milliseconds(20); app.tick(); }
                app.paint(); Sleep(165); app.paint();
            });
            app.renderer_.captureForTest(name.wstring() + L"-after.png", rest);
        }
        const bool real = GetEnvironmentVariableW(L"LAUNCHME_UI_ART_LIBRARY", nullptr, 0) > 0; // Full-size pictures need no sharpening here.
        if (passes != 1 && !real) { std::cout << "sharpening passes for the new background: " << passes << "\n"; return 31002; }
    }
    if (only < 0) {
        app.paint(); // The captures let the target go.
        const double fhd = app.renderer_.sharpenCostForTest(1920, 1080, 3840, 2160), wide = app.renderer_.sharpenCostForTest(1920, 620, 3840, 1240);
        std::cout << "perf sharpen: 1920x1080 to 4K " << fhd << " ms, 1920x620 to 3840x1240 " << wide << " ms a picture\n";
        if (fhd < 0) return 31005;
    }
    app.renderer_.setWallpaperUpscale(false);
    // LAUNCHME_PERF_ROMS: a ROM folder of that many games on top: what they take in memory, on the shelves and in the library.
    if (const int roms = std::clamp(number(L"LAUNCHME_PERF_ROMS", 0), 0, 200000)) {
        const auto heap = [] {
#ifdef __APPLE__
            malloc_statistics_t stats{}; malloc_zone_statistics(nullptr, &stats); return static_cast<double>(stats.size_in_use) / (1 << 20);
#else
            return 0.0;
#endif
        };
        const double without = heap();
        auto setup = std::make_shared<emulation_scan::Setup>(); setup->paths.roms = L"D:\\Emulation\\roms";
        std::vector<Game> games; games.reserve(static_cast<size_t>(roms));
        static constexpr const wchar_t* systems[] = {L"snes", L"psx", L"n64", L"gba", L"megadrive", L"ps2", L"nes", L"gc"};
        for (int i = 0; i < roms; ++i) {
            const std::wstring system = systems[i % 8], title = name(static_cast<uint32_t>(i)) + L" (Europe) (En,Fr,De)";
            Game game; game.kind = GameKind::nonsteam; game.source = GameSource::custom; game.name = title; game.platform = system; game.installed = true;
            game.app_id = 0x80000000u + static_cast<uint32_t>(i); game.shortcut_id = (static_cast<uint64_t>(game.app_id) << 32) | 0x02000000ULL;
            game.rom = L"D:\\Emulation\\roms\\" + system + L"\\" + title + L".zip"; game.install_directory = L"D:\\Emulation\\roms\\" + system;
            game.play_action.edit().target = L"D:\\Emulation\\RetroArch\\retroarch.exe"; game.play_action.edit().working_directory = L"D:\\Emulation\\RetroArch";
            game.play_action.edit().arguments = L"-L \"D:\\Emulation\\RetroArch\\cores\\" + system + L"_libretro.dll\" \"" + std::wstring(game.rom.wstring()) + L"\"";
            games.push_back(std::move(game));
        }
        const double made = heap();
        app.settings_.emulation_source = AppSettings::EmulationSource::roms; app.settings_.show_emulation = true;
        app.onRomScan(app.rom_scan_generation_, setup, std::move(games));
        const double shelves = heap();
        app.openLibrary(); app.paint();
        std::cout << "roms " << roms << ": sizeof(Game)=" << sizeof(Game) << std::fixed << std::setprecision(1) << " one list=" << made - without
                  << " MB, everywhere=" << shelves - without << " MB, library open=" << heap() - without << " MB, cards=" << app.cards_.size() << "\n" << std::flush;
        measure("roms");
        if (app.cards_.size() < static_cast<size_t>(roms)) return 31005;
        return 0;
    }
    if (only == -2) return 0;
    for (const int mode : {0, 1, 2, 3, 5, 9, 10, 11, 12, 13, 14, 15}) {
        if (only != -1 && mode != only) continue;
        app.library_controls_.options.view = static_cast<library_view::View>(mode);
        app.applyLibraryOptions();
        measure("view " + std::to_string(mode));
    }
    if (only == -1 || only == 100) {
        app.back(); app.desktop_mode_ = true; app.showCategory(0);
        if (app.desktopActive()) measure("desktop");
    }
    return 0;
}
