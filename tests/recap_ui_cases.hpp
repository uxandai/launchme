// Included after LauncherUiTest: Podsumowanie, the month's and the year's film over the profile.
int LauncherUiTest::recap(HWND window) {
    Launcher app; app.hwnd_ = window; app.execute_ = fakeExecute;
    app.settings_.launch_animation = false; app.settings_.tour_done = true; app.settings_.glance = app.settings_.companion = false;
    if (!app.renderer_.initialize(window)) return 31500;
    wchar_t folder[4096]{};
    const auto length = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096);
    const auto capture = [&](const std::wstring& name) {
        app.notifications_.clear();
        if (!length || length >= 4096) { app.paint(); return SUCCEEDED(app.renderer_.draw_result_for_test); }
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); }) && SUCCEEDED(app.renderer_.draw_result_for_test);
    };
    const auto settle = [&](float seconds) { for (float t = 0; t < seconds; t += 0.05f) app.tickProfile(0.05f); };
    struct Fixture { uint32_t id; const wchar_t* name; };
    static constexpr Fixture games[] = {{1245620, L"ELDEN RING"}, {1145360, L"Hades"}, {413150, L"Stardew Valley"}, {292030, L"Wiedźmin 3: Dziki Gon"}, {504230, L"Celeste"}, {588650, L"Dead Cells"}, {1174180, L"Red Dead Redemption 2"}};
    auto library = std::make_unique<LibraryMessage>(); library->account = 1;
    for (const auto& one : games) { Game game{one.id, one.name}; game.installed = true; library->games.push_back(std::move(game)); }
    app.onLibrary(std::move(library)); app.showCategory(0);
    const auto keyOf = [](uint32_t id) { return "steam:" + std::to_string(id); };
    app.loadProfileData();
    app.journal_ = {};
    app.openProfile();
    if (!app.profile_.open) return 31501;
    // Nothing played: the button is there, and says what is missing.
    app.profileKey(VK_DOWN, false);
    if (app.profile_.focus.section != profile_ui::Section::recap) return 31502;
    settle(3);
    if (!capture(L"recap-profile.png")) return 31503;
    app.profileKey(VK_RETURN, false); settle(1);
    if (!app.recap_.open || !app.recap_.scenes.empty() || !capture(L"recap-empty.png")) return 31504;
    app.profileKey(VK_ESCAPE, false); settle(1);
    if (app.recap_.open || !app.profile_.open) return 31505;
    // Two months of play, and a game nobody may see.
    const int today = play_journal::dateOf(unix_time::now());
    const int month = today / 100 * 100 + 1, back = play_journal::addDays(month, -1) / 100 * 100 + 1, first = play_journal::addDays(back, -1) / 100 * 100 + 1;
    constexpr uint64_t minute = 60000;
    for (int i = 0; i < 59; ++i) {
        const int date = play_journal::addDays(first, i);
        if (date >= month || (i * 7) % 5 == 0) continue;
        for (size_t game = 0; game < std::size(games); ++game) {
            const auto minutes = static_cast<uint64_t>((i * 13 + static_cast<int>(game) * 29) % 97) * (game ? 1 : 3) / (game + 1);
            if (minutes > 6) { play_journal::launched(app.journal_, date, keyOf(games[game].id), games[game].name); play_journal::played(app.journal_, date, keyOf(games[game].id), games[game].name, minutes * minute); }
        }
        play_journal::played(app.journal_, date, "steam:999", L"Sekret", 600 * minute);
    }
    // Achievements of both months; a secret game's never show.
    using achievement_history::Unlock;
    const auto unlock = [&](const wchar_t* name, float rarity, int day) {
        uint64_t at = unix_time::now();
        while (play_journal::dateOf(at) > play_journal::addDays(back, day)) at -= 43200;
        return Unlock{{}, std::to_string(day) + "-" + std::to_string(rarity), name, {}, fixturePath(L"C:\\Fixture\\trophy") + std::to_wstring(day) + L".png",
                      at, rarity};
    };
    achievement_history::merge(app.history_, keyOf(1245620), games[0].name, {unlock(L"Władca Kręgu", 9.4f, 4), unlock(L"Pogromczyni półbogów", 1.8f, 9), unlock(L"Pierwsza łaska", 71, 1)}, {30, 42});
    achievement_history::merge(app.history_, keyOf(504230), games[4].name, {unlock(L"Truskawkowy mistrz", 3.1f, 12), unlock(L"Na szczyt", 40, 13)}, {32, 32});
    achievement_history::merge(app.history_, "steam:999", L"Sekret", {unlock(L"Tajne", 0.1f, 6)}, {5, 5});
    app.profile_reader_ = [icon = pngFixture(163, 64, 64)](const ProfileScanRequest& request, const std::function<bool()>&) {
        ProfileScanResult result;
        for (const auto& [url, folder] : request.icons) { (void)folder; result.icons[url] = icon; }
        return result;
    };
    app.openRecap(); settle(0.5f);
    auto& recap = app.recap_;
    if (recap.choices.size() < 2 || recap.scenes.size() != 8 || app.recap_images_.empty()) return 31506;
    for (const auto& scene : recap.scenes) for (const auto& line : scene.lines) if (line.title == L"Sekret" || line.title.empty()) return 31507;
    if (recap.scenes[2].lines[0].title != games[0].name) return 31508;
    const auto& trophies = recap.scenes[4];
    if (trophies.kind != recap_ui::Kind::trophies || trophies.number != 5 || trophies.lines.size() != 3 || trophies.lines[0].title != L"Pogromczyni półbogów" ||
        trophies.note.find(games[4].name) == std::wstring::npos) return 31522;
    for (const auto end = GetTickCount64() + 5000; app.recap_icons_.size() < 3 && GetTickCount64() < end; Sleep(5)) {
        MSG message{};
        while (PeekMessageW(&message, window, remote_message, remote_message, PM_REMOVE)) app.onRemote(std::unique_ptr<RemoteMessage>(reinterpret_cast<RemoteMessage*>(message.lParam)));
    }
    if (app.recap_icons_.size() != 3) return 31523;
    // The pictures, as the artwork would bring them.
    wchar_t art[4096]{};
    const auto art_length = GetEnvironmentVariableW(L"LAUNCHME_UI_ART_LIBRARY", art, 4096);
    const auto bringPictures = [&] { for (const auto& image : std::vector(app.recap_images_)) {
        if (!image.icon.empty()) continue;
        std::vector<uint8_t> bytes;
        if (art_length && art_length < 4096) {
            std::ifstream input(std::filesystem::path(art) / (image.key.substr(6) + "_library_600x900_2x.jpg"), std::ios::binary);
            bytes.assign(std::istreambuf_iterator<char>(input), {});
        }
        if (bytes.empty()) bytes = pngFixture(static_cast<uint8_t>(90 + image.key.size() * 7), image.upright ? 200 : 200, image.upright ? 300 : 200);
        app.recapArtArrived(image.key, image.upright ? CoverMessage::Kind::poster : CoverMessage::Kind::cover, shareImage(std::move(bytes)));
    } };
    bringPictures();
    // It plays by itself, stops and goes on.
    const float started = recap.time;
    settle(0.5f);
    if (recap.time <= started) return 31509;
    app.profileKey(VK_RETURN, false);
    const float held = recap.time; settle(0.5f);
    if (!recap.paused || recap.time != held) return 31510;
    // Every scene: its card, the gate opening, the whole of it, the slats.
    for (size_t i = 0; i < recap.scenes.size(); ++i) {
        const float from = recap_ui::starts(recap.scenes, i), card = recap.scenes[i].card.empty() ? 0 : recap_ui::card_for, whole = recap_ui::length(recap.scenes[i]);
        const std::pair<const wchar_t*, float> moments[] = {{L"card", card * 0.7f}, {L"gate", card + 0.36f}, {L"middle", card + 1.0f}, {L"end", whole - 0.6f}, {L"slats", whole - 0.16f}};
        for (const auto& [name, at] : moments) {
            if (!card && (name == std::wstring_view(L"card") || name == std::wstring_view(L"gate"))) continue;
            recap.time = from + at;
            if (!capture(L"recap-" + std::to_wstring(i) + L"-" + name + L".png")) return 31511;
        }
    }
    // By hand: every scene in every language.
    if (GetEnvironmentVariableW(L"LAUNCHME_UI_ALL_LANGUAGES", nullptr, 0))
        for (const auto& [language, code] : {std::pair{i18n::Language::en, L"en"}, {i18n::Language::de, L"de"}, {i18n::Language::es, L"es"}, {i18n::Language::fr, L"fr"}, {i18n::Language::pt_br, L"pt"}, {i18n::Language::pl, L"pl"}}) {
            i18n::setLanguage(language);
            app.closeRecap(); settle(1); app.openRecap(); settle(0.5f); app.profileKey(VK_RETURN, false); bringPictures();
            for (size_t i = 0; i < recap.scenes.size(); ++i)
                for (const bool card : {true, false}) {
                    if (card && recap.scenes[i].card.empty()) continue;
                    recap.time = recap_ui::starts(recap.scenes, i) + (card ? 1.2f : recap_ui::length(recap.scenes[i]) - 0.6f);
                    if (!capture(L"recap-" + std::wstring(code) + L"-" + std::to_wstring(i) + (card ? L"a" : L"b") + L".png")) return 31524;
                }
        }
    // Scenes by Right and Left, months by Up and Down, a click stops it.
    recap.time = 0;
    app.profileKey(VK_RIGHT, false);
    if (recap_ui::place(recap.scenes, recap.time).scene != 1 || recap.paused) return 31512;
    settle(0.2f); app.profileKey(VK_LEFT, false);
    if (recap_ui::place(recap.scenes, recap.time).scene != 0) return 31513;
    const int choice = recap.choice;
    app.profileKey(choice + 1 < static_cast<int>(recap.choices.size()) ? VK_DOWN : VK_UP, false);
    if (recap.choice == choice || recap.time != 0 || recap.scenes.empty()) return 31514;
    const auto view = app.renderer_.viewport();
    const auto stage = recap_ui::Layout{view.width, view.height}.stage();
    app.recapClick((stage.left + stage.right) * 0.5f, 400);
    if (!recap.paused) return 31515;
    app.recapChoose(0);
    bringPictures();
    recap.time = 2.4f;
    if (!capture(L"recap-year.png")) return 31516;
    // The film's file: a short one, every frame of it drawn, encoded and put into the gallery.
    app.settings_.screenshots_folder = userConfigDirectory() / L"recap-film";
    if (GetEnvironmentVariableW(L"LAUNCHME_UI_WHOLE_RECAP", nullptr, 0)) { app.recapChoose(1); bringPictures(); } // By hand: all of a month.
    else {
        recap.scenes.erase(recap.scenes.begin() + 3, recap.scenes.end() - 1);
        recap.scenes.erase(recap.scenes.begin() + 1); // The opening, the most played game, the closing.
    }
    app.profileKey('F', false);
    if (recap.saving != 0 || !app.recap_film_) return 31519;
    const int frames = app.recap_film_count_;
    for (int i = 0; i < 20000 && app.recap_film_; ++i) {
        app.tickProfile(0.016f);
        if (!recap.film.empty()) app.paint();
        MSG message{};
        while (PeekMessageW(&message, window, remote_message, remote_message, PM_REMOVE)) app.onRemote(std::unique_ptr<RemoteMessage>(reinterpret_cast<RemoteMessage*>(message.lParam)));
        Sleep(2);
    }
    std::vector<std::filesystem::path> films;
    std::error_code ec;
    for (const auto& item : std::filesystem::recursive_directory_iterator(app.settings_.screenshots_folder, ec)) if (item.path().extension() == L".mp4") films.push_back(item.path());
    if (app.recap_film_ || recap.saving >= 0 || films.size() != 1 || std::filesystem::file_size(films[0], ec) < 20000) return 31520;
    std::cout << "recap film: " << frames << " frames, " << std::filesystem::file_size(films[0], ec) << " bytes\n";
    if (length && length < 4096) std::filesystem::copy_file(films[0], std::filesystem::path(folder) / L"recap-film.mp4", std::filesystem::copy_options::overwrite_existing, ec);
    // Given up half-way: no file is left.
    std::filesystem::remove_all(app.settings_.screenshots_folder, ec);
    app.profileKey('F', false); app.tickProfile(0.016f); app.paint();
    app.back(); settle(1);
    if (recap.open || recap.alpha > 0 || !app.profile_.open) return 31517;
    app.openRecap(); app.closeProfile(); settle(1);
    if (recap.open || app.recap_film_) return 31518;
    for (int i = 0; i < 100; ++i) {
        films.clear();
        for (const auto& item : std::filesystem::recursive_directory_iterator(app.settings_.screenshots_folder, ec)) if (item.path().extension() == L".mp4") films.push_back(item.path());
        if (films.empty()) return 0;
        Sleep(30);
    }
    return 31521;
}
