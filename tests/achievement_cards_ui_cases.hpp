#pragma once
// Cards for what is earned in a running game (src/app/achievement_sources.cpp) and their page, Ustawienia → System →
// Osiągnięcia. Included after LauncherUiTest; captures: achievement-*.png.
#include "../src/ui/achievement_toast_view.hpp"

int LauncherUiTest::achievementCards(HWND window) {
    using achievement_watch::Source;
    using settings_ui::Id;
    namespace card = achievement_toast;
    // The card's place: its corner of the screen; the picture first, then the card unrolling away from its edge, and back.
    {
        const auto at = card::windowAt(card::Place::bottom_right, 1920, 1080, 1), top = card::windowAt(card::Place::top, 1920, 1080, 1);
        if (at.x != 1920 - card::window_width || at.y != 1080 - card::window_height || top.x != (1920 - card::window_width) / 2 || top.y != 0) return 16100;
        for (const auto place : {card::Place::bottom_right, card::Place::bottom, card::Place::bottom_left, card::Place::top_right, card::Place::top, card::Place::top_left})
            for (const bool rare : {false, true}) {
                float widest = 0, last = 0;
                for (uint64_t ms = 0; ms < card::whole_ms; ms += 10) {
                    const auto pose = card::poseAt(ms, rare);
                    if (!pose) return 16101;
                    const auto box = card::cardBox(place, *pose);
                    if (box.left < 0 || box.top < 0 || box.right > card::window_width || box.bottom > card::window_height || box.right - box.left < card::card_height - 0.5f) return 16101;
                    if (ms < card::come_ms && box.right - box.left < last - 0.01f) return 16101; // Only opens while it comes.
                    last = box.right - box.left; widest = std::max(widest, last);
                    if (!card::moving(ms, rare) && !card::moving(ms + 10, rare)) { // A resting card really rests.
                        const auto next = card::poseAt(ms + 10, rare);
                        if (!next || next->sweep != pose->sweep || next->open != pose->open || next->words != pose->words || next->seen != 1 || next->spark != pose->spark) return 16101;
                    }
                    if (!rare && pose->spark >= 0) return 16101;
                }
                if (std::abs(widest - card::card_width) > 0.01f) return 16101;
            }
        const auto calm = card::poseAt(100, true, true);
        if (card::poseAt(card::whole_ms, false) || !calm || calm->open != 1 || calm->sweep >= 0 || calm->spark >= 0) return 16101;
    }
    Launcher app; app.hwnd_ = window; app.execute_ = fakeExecute; app.settings_.launch_animation = false;
    app.steam_libraries_ = [] { return std::vector<steam_accounts::Folder>{}; };
    if (!app.renderer_.initialize(window)) return 16102;
    plugins::Plugin plugin;
    plugin.manifest = plugins::parseManifest(R"({"apiVersion":1,"architecture":")" + std::string(plugins::host_architecture) + R"(","id":"test.achievements","version":"1.0.0","entry":"fixture)" + std::string(plugins::library_extension) + R"(",
        "name":"Achievements","iconText":"ACH","contributions":[{"id":"list","kind":"achievements","title":"Achievements","command":"list"}]})");
    plugin.enabled = true; app.plugins_.plugins.push_back(plugin); app.refreshPluginContributions();
    const auto capture = [&](const wchar_t* name) {
        wchar_t folder[4096]{};
        if (const auto count = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096); !count || count >= 4096) { app.paint(); return true; }
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); });
    };
    const auto pump = [&](uint64_t ms) {
        for (const auto end = GetTickCount64() + ms; GetTickCount64() < end; Sleep(5)) {
            MSG msg{};
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                if (msg.hwnd == window && msg.message == remote_message) { app.onRemote(std::unique_ptr<RemoteMessage>(reinterpret_cast<RemoteMessage*>(msg.lParam))); continue; }
                TranslateMessage(&msg); DispatchMessageW(&msg);
            }
        }
    };
    const auto cards = [&] {
        std::vector<std::wstring> names;
        for (const auto& item : app.notification_center_.items) if (item.achievement) names.push_back(item.title);
        return names;
    };
    const auto wait = [&](size_t count) { for (int i = 0; i < 100 && cards().size() < count; ++i) pump(20); pump(40); return cards().size() == count; };
#ifndef _WIN32
    std::vector<achievement_card::Card> shown;
    app.achievement_card_ = [&](const achievement_card::Card& one) { shown.push_back(one); return true; };
#endif

    // Where each game's come from.
    Game epic; epic.source = GameSource::epic; epic.kind = GameKind::store; epic.source_id = "Fixture"; epic.epic_namespace = "space"; epic.name = L"Alan Wake 2"; epic.installed = true;
    Game gog; gog.source = GameSource::gog; gog.kind = GameKind::store; gog.source_id = "1207658924"; gog.name = L"The Witcher 3"; gog.installed = true;
    Game steam{620, L"Portal 2"};
    Game snes; snes.source = GameSource::custom; snes.kind = GameKind::nonsteam; snes.platform = L"SNES"; snes.name = L"Chrono Trigger"; snes.rom = L"/roms/snes/chrono.sfc"; snes.shortcut_id = 7;
    app.account_ = 0;
    if (app.achievementSource(epic) != Source::epic || app.achievementSource(gog) != Source::gog || app.achievementSource(steam) != Source::none || app.achievementSource(snes) != Source::retro) return 16103;
    app.account_ = 76561198000000001ULL;
    if (app.achievementSource(steam) != Source::steam) return 16104;
    app.aurelia_playing_.insert(620);
    if (app.achievementSource(steam) != Source::aurelia) return 16104;
    app.aurelia_playing_.clear();
    if (!app.achievementCardsFor(Source::epic) || app.achievementCardsFor(Source::steam) || app.achievementCardsFor(Source::retro)) return 16105;

    // An Epic game runs: its list is asked for at the start, then now and then, and only what is new gets a card.
    const auto play = [&](const Game& game) {
        { std::lock_guard lock(app.game_activity_jobs_->mutex); app.game_activity_jobs_->active[gameKey(game)].game = game; }
        app.game_sessions_[gameKey(game)].observe(GameActivity::running, GetTickCount64());
    };
    const auto look = [&] { app.runtime_started_ = true; app.watchLocalAchievements(); app.runtime_started_ = false; };
    const auto answer = [&](const std::string& items) {
        if (app.plugin_jobs_->jobs.size() != 1) return false;
        auto message = std::make_unique<PluginsMessage>(); message->job = app.plugin_jobs_->jobs.front(); app.plugin_jobs_->jobs.clear(); message->job.epoch = app.plugin_epoch_;
        message->response = *json::parse(R"({"achievements":{"source":"Epic Games","items":[)" + items + "]}}");
        app.onPlugins(std::move(message));
        return true;
    };
    const auto now = std::to_string(unix_time::now() + 5);
    const std::string old_one = R"({"id":"OLD","name":"Long ago","description":"Before today","achieved":true,"unlockedAt":1709634030,"percent":60})";
    const auto item = [](const char* id, const char* name, const std::string& at, int percent = 4) {
        return std::string(R"(,{"id":")") + id + R"(","name":")" + name + R"(","description":"Just now","achieved":)" + (at.empty() ? "false" : "true,\"unlockedAt\":" + at) + R"(,"percent":)" + std::to_string(percent) + "}";
    };
    play(epic); app.plugin_jobs_->jobs.clear();
    look();
    if (app.plugin_jobs_->jobs.size() != 1 || plugins::wire::field(app.plugin_jobs_->jobs.front().value, "refresh").type != json::Value::Type::boolean ||
        plugins::wire::field(app.plugin_jobs_->jobs.front().value, "refresh").flag) return 16106; // Not looked up anew: only its list.
    look();
    if (app.plugin_jobs_->jobs.size() != 1) return 16107; // One question at a time.
    if (!answer(old_one + item("NEW", "Night Springs", ""))) return 16108;
    pump(60);
    if (!cards().empty()) return 16109;
    auto& watch = app.achievement_watch_.at(gameKey(epic));
    if (!watch.baseline || watch.unlocked.size() != 1 || watch.next_at < GetTickCount64() + 50000) return 16110;
    watch.next_at = 0; look();
    if (!answer(old_one + item("NEW", "Night Springs", now)) || !wait(1) || cards()[0] != L"Night Springs") return 16111;
    if (!app.notification_center_.items.front().rare) return 16112;
    watch.next_at = 0; look();
    if (!answer(old_one + item("NEW", "Night Springs", now))) return 16113;
    pump(80);
    if (cards().size() != 1) return 16114; // Once.
    // The game ends: one more look, a moment later.
    app.game_sessions_.erase(gameKey(epic));
    { std::lock_guard lock(app.game_activity_jobs_->mutex); app.game_activity_jobs_->active.clear(); }
    look();
    if (!app.achievement_watch_.contains(gameKey(epic)) || !app.achievement_watch_.at(gameKey(epic)).ended_at) return 16115;
    app.runtime_started_ = true;
    for (int i = 0; i < 400 && app.plugin_jobs_->jobs.empty(); ++i) pump(20);
    app.runtime_started_ = false;
    if (!answer(old_one + item("NEW", "Night Springs", now) + item("LAST", "The Final Draft", now, 40)) || !wait(2) || cards()[0] != L"The Final Draft") return 16116;
    if (app.achievement_watch_.contains(gameKey(epic))) return 16117;

    // GOG: comet's word at once, with what the list knows of it.
    play(gog); look();
    if (!answer(R"({"id":"GWENT","name":"Card collector","description":"Get every card","achieved":false,"percent":3})")) return 16118;
    app.gogAchievementEarned(L"Card collector");
    if (!wait(3) || cards()[0] != L"Card collector" || app.notification_center_.items.front().subtitle != L"Get every card") return 16119;
    app.gogAchievementEarned(L"Unknown to the list");
    if (!wait(4) || app.notification_center_.items.front().subtitle != L"GOG") return 16120;
    app.settings_.achievement_gog = false; app.gogAchievementEarned(L"Card collector"); pump(60);
    if (cards().size() != 4) return 16121;
    app.settings_.achievement_gog = true;
#ifndef _WIN32
    if (shown.size() != 4 || shown.back().name != L"Unknown to the list" || shown[2].description != L"Get every card" || !shown[2].rare || shown[0].note != achievements_ui::players(4) || shown[1].note != L"3 / 3" || shown[1].rare) return 16122;
#endif

    // The page: only sources this computer has.
    app.openSettings(); app.settings_state_.selectCategory(static_cast<int>(settings_ui::Category::system)); app.openSettingsPage(settings_ui::Page::achievements);
    const auto row = [&](Id id) {
        const auto found = std::find_if(app.settings_rows_.begin(), app.settings_rows_.end(), [&](const auto& one) { return one.id == id; });
        return found == app.settings_rows_.end() ? -1 : static_cast<int>(found - app.settings_rows_.begin());
    };
    if (row(Id::achievement_epic) >= 0 || row(Id::achievement_gog) >= 0 || row(Id::steam_achievement_toasts) < 0 || row(Id::achievement_local) < 0) return 16123;
    app.epic_state_.account = "someone"; app.gog_state_.account = "someone"; app.xbox_state_.account = "someone"; app.settings_.show_emulation = true;
    app.buildSettingsRows();
    for (const auto id : {Id::achievement_cards, Id::achievement_sound, Id::achievement_try, Id::achievement_gog, Id::achievement_epic, Id::achievement_xbox, Id::achievement_retro, Id::achievement_trophies, Id::keep_achievements})
        if (row(id) < 0) return 16124;
    app.settings_state_.enter(static_cast<int>(app.settings_rows_.size())); app.ensureSettingVisible();
    for (int i = 0; i < 40; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); }
    if (!capture(L"achievement-settings.png")) return 16125;
    app.settings_state_.selected[app.settings_state_.category] = static_cast<int>(app.settings_rows_.size()) - 1; app.ensureSettingVisible();
    for (int i = 0; i < 40; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); }
    if (!capture(L"achievement-settings-more.png")) return 16126;
#if defined(_WIN32) || defined(__APPLE__)
    app.settings_state_.choice = static_cast<int>(AppSettings::AchievementPlace::top_left);
    app.settingsChoose(app.settings_rows_[static_cast<size_t>(row(Id::achievement_place))]);
    if (app.settings_.achievement_place != AppSettings::AchievementPlace::top_left) return 16127;
#else
    if (row(Id::achievement_place) >= 0) return 16127;
#endif
    app.settingsToggle(app.settings_rows_[static_cast<size_t>(row(Id::achievement_epic))]);
    if (app.settings_.achievement_epic || app.achievementCardsFor(Source::epic)) return 16128;
    app.settingsToggle(app.settings_rows_[static_cast<size_t>(row(Id::achievement_cards))]);
    app.buildSettingsRows();
    if (app.achievementCardsFor(Source::gog) || row(Id::achievement_gog) >= 0 || row(Id::keep_achievements) < 0) return 16129;
#ifndef _WIN32 // The trial card: shown whatever is switched off, and not among the earned ones.
    shown.clear(); app.testAchievementToast(L"achievement-test");
    if (shown.size() != 1 || shown[0].place != static_cast<int>(card::Place::top_left) || cards().size() != 4) return 16130;
#endif
    app.screen_ = ScreenMode::shelves;

    // The card itself, as Windows draws it over a game: its moments, and at rest.
    wchar_t folder[4096]{};
    if (const auto count = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096); count && count < 4096)
        for (const bool rare : {false, true})
            for (const uint64_t ms : {160, 340, 560, 1000, 2400}) {
                card::View view;
                view.id = rare ? 2 : 1; view.rare = rare; view.place = rare ? card::Place::top_left : card::Place::bottom_right; view.scale = 2;
                view.heading = rare ? tr(L"Rzadkie osiągnięcie") : tr(L"Osiągnięcie zdobyte");
                view.note = rare ? achievements_ui::players(2.1f) : L"12 / 40";
                view.name = L"Night Springs"; view.description = L"Watch every episode";
                if (!rare) view.icon = shareImage(pngFixture(90, 64, 64)); // Without a picture: a cup.
                view.pose = *card::poseAt(ms, rare);
                const auto name = std::wstring(rare ? L"achievement-card-rare-" : L"achievement-card-") + std::to_wstring(ms) + L".png";
                if (!app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.renderer_.paintAchievementToast(view); })) return 16131;
            }
    return 0;
}
