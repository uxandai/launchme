// The page of the game in play: the side panel's first section, and the first button of the Guide bar. One page for
// both: its header with what the display runs at, the numbers, what is done at once (screenshot, clip, pause), the
// volume, the achievements left, the manual, the frame limit and, last, closing it. Back and Guide return to the game.
#include "launcher.hpp"
#include "launcher_internal.hpp"
#include "../library/earned_achievements.hpp"
#include "../platform/hud_look.hpp"

#include <algorithm>
#include <cmath>

using drawer_page::Id;
using drawer_page::Kind;
using drawer_page::Page;
using drawer_page::Row;
using side_panel::Section;

namespace {
Row& add(std::vector<Row>& rows, Id id, Kind kind, std::wstring title, std::wstring line = {}) {
    Row row; row.id = id; row.kind = kind; row.title = std::move(title); row.text = std::move(line);
    rows.push_back(std::move(row));
    return rows.back();
}
std::wstring achievementName(const SteamAchievement& one) { return one.hidden && !one.achieved ? std::wstring(tr(L"Ukryte osiągnięcie")) : one.name; }
}

// ---- Achievements ------------------------------------------------------------------------------------------
// What this computer already knows, without the network: for the phone's page and this one. On a worker.
SteamAchievements Launcher::achievementsOnDisk(uint64_t account, uint32_t app_id) {
    const auto steam = findSteamRoot();
    auto list = readLocalAchievements(steam, account, app_id, text_encoding::utf8Lenient(i18n::steamLanguage()));
    if (list.items.empty()) list = readCachedAchievements(steam, account, app_id);
    earned::book().apply(earned::steamGame(app_id), std::to_string(account), list);
    return list;
}
// What is left to do first, the likeliest first; then the earned ones, the newest first.
void Launcher::likeliestFirst(SteamAchievements& list) {
    std::stable_sort(list.items.begin(), list.items.end(), [](const SteamAchievement& a, const SteamAchievement& b) {
        return a.achieved != b.achieved ? !a.achieved : a.achieved ? a.unlocked_at > b.unlocked_at : a.global_percent > b.global_percent;
    });
}

void Launcher::panelAchievements() {
    const auto key = panelGameKey();
    if (panel_.achievements_key != key) { panel_.achievements = {}; panel_.achievements_key = key; }
    if (key.empty()) return;
    uint32_t app_id = 0; uint64_t account = 0;
    auto known = phoneKnownAchievements(trackedGame(key), app_id, account);
    if (!known.items.empty()) { likeliestFirst(known); panel_.achievements = std::move(known); return; }
    if (!app_id || !runtime_started_) return;
    runOnWorker([account, app_id] { auto list = achievementsOnDisk(account, app_id); likeliestFirst(list); return list; },
                [key](Launcher& app, std::optional<SteamAchievements> list) {
        if (!list || app.panel_.achievements_key != key) return;
        app.panel_.achievements = std::move(*list);
        if (app.friends_open_ && app.panelSection() == Section::game) app.drawerPageRepaint();
    });
}

// ---- The rows ----------------------------------------------------------------------------------------------
void Launcher::panelGameRows(std::vector<Row>& rows) {
    const auto key = panelGameKey();
    if (key.empty()) { add(rows, Id::note, Kind::note, {}, tr(L"Żadna gra nie jest uruchomiona.")); return; }
    const auto& earned_list = panel_.achievements;
    const bool known = panel_.achievements_key == key && earned_list.total > 0;
    if (drawer_page_.page == Page::achievements) {
        for (size_t i = 0; known && i < earned_list.items.size(); ++i) {
            const auto& one = earned_list.items[i];
            if (one.achieved) break; // Sorted: only earned ones follow.
            auto& row = add(rows, Id::achievement, Kind::achievement, achievementName(one), one.hidden ? std::wstring{} : one.description);
            row.key = std::to_wstring(i);
            if (one.global_percent >= 0) row.unit = std::to_wstring(static_cast<int>(std::lround(one.global_percent))) + L"%"; else row.unit.clear();
        }
        if (rows.empty()) add(rows, Id::note, Kind::note, {}, tr(L"Masz wszystkie osiągnięcia w tej grze."));
        return;
    }
    const auto session = game_sessions_.find(key);
    const bool frozen = session != game_sessions_.end() && session->second.frozen(), here = overlay_target_.has_value();
    auto& game = add(rows, Id::game, Kind::game, libraryGameName(key), playedText(key));
    if (const auto* art = art_.find(key)) game.images = {art->poster ? art->poster : art->cover};
    if (here && overlay_display_.height > 0) { // What the display runs at, in one line.
        std::wstring line = std::to_wstring(overlay_display_.width) + L"×" + std::to_wstring(overlay_display_.height);
        if (overlay_display_.hz > 0) line += L" · " + std::to_wstring(overlay_display_.hz) + L" Hz";
        if (overlay_display_.hdr) line += L" · HDR";
        if (overlay_display_.vrr == display_mode::Vrr::on) line += L" · VRR";
        game.options = {std::move(line)};
    }
    fullscreenRows(rows, key);
    const bool can_suspend = settings_.quick_resume && !frozen && session != game_sessions_.end();
    size_t first = rows.size(); // Small groups with room between them: the game, what goes with it, Lossless Scaling, the frames.
    const auto group = [&] { if (first && first < rows.size()) rows[first].apart = true; first = rows.size(); };
    if (here) {
        Row numbers; numbers.id = Id::readouts; numbers.kind = Kind::readouts;
        const auto fps = overlayFps();
        const bool rate = fps.status == game_fps::Status::ready && fps.fps > 0;
        if (rate || hud::measured(settings_)) numbers.options.push_back((rate ? std::to_wstring(static_cast<int>(fps.fps + 0.5)) : std::wstring(L"—")) + L"|FPS");
        if (rate && fps.shown > 0) numbers.options.push_back(std::to_wstring(static_cast<int>(fps.shown + 0.5)) + L"|FG"); // With the generated ones.
        if (rate && fps.low > 0) numbers.options.push_back(std::to_wstring(static_cast<int>(fps.low + 0.5)) + L"|1% low");
        if (sensors_.gpu) numbers.options.push_back(std::to_wstring(static_cast<int>(*sensors_.gpu)) + L"°|GPU");
        if (sensors_.cpu) numbers.options.push_back(std::to_wstring(static_cast<int>(*sensors_.cpu)) + L"°|CPU");
        if (!numbers.options.empty()) rows.push_back(std::move(numbers));
        Row tools; tools.id = Id::tools; tools.kind = Kind::tools;
        const auto tool = [&](Id id, const wchar_t* title, wchar_t icon) { tools.actions.push_back(id); tools.options.emplace_back(title); tools.icons.push_back(icon); };
        if (profileAllows(profiles::Action::screenshots)) tool(Id::capture, tr(L"Zrzut"), 0xE722);
        if (clipReady()) tool(Id::clip, clips_.saving ? tr(L"Zapisywanie…") : tr(L"Klip"), 0xE7C8);
        if (can_suspend) tool(Id::suspend, tr(L"Wstrzymaj"), 0xE769);
        tools.danger = drawer_page_asked_ == Id::close;
        tool(Id::close, tools.danger ? tr(L"Na pewno?") : tr(L"Zamknij"), 0xE711);
        tools.chosen = panel_.tool = std::clamp(panel_.tool, 0, static_cast<int>(tools.actions.size()) - 1);
        rows.push_back(std::move(tools));
        first = rows.size();
        if (panel_.devices && panel_.devices->panel == devices::Panel::audio && panel_.devices->data.audio[0].available) {
            auto& slider = add(rows, Id::volume, Kind::slider, tr(L"Głośność"));
            slider.value = static_cast<int>(std::lround(panel_.devices->data.audio[0].volume * 100)); slider.maximum = 100; slider.unit = L"%";
        }
    } else {
        add(rows, Id::resume, Kind::action, tr(L"Wróć do gry")).icon = 0xE768;
        if (can_suspend) add(rows, Id::suspend, Kind::action, tr(L"Wstrzymaj grę")).icon = 0xE769;
        first = rows.size();
    }
    if (known) {
        const auto next = std::find_if(earned_list.items.begin(), earned_list.items.end(), [](const auto& one) { return !one.achieved; });
        auto& row = add(rows, Id::achievements, Kind::progress, tr(L"Osiągnięcia"),
                        next == earned_list.items.end() ? std::wstring(tr(L"Masz wszystkie osiągnięcia w tej grze.")) : tr(L"Dalej: ") + achievementName(*next));
        row.value = static_cast<int>(earned_list.unlocked); row.maximum = static_cast<int>(earned_list.total);
    }
    if (panel_.manual) add(rows, Id::manual, Kind::action, tr(L"Instrukcja")).icon = 0xE82D;
    group();
    if (here) losslessPanelRows(rows, key);
    group();
    if (here) translatorPanelRows(rows, key);
    group();
#ifndef __APPLE__
    if (here && profileAllows(profiles::Action::settings)) {
        auto& limit = add(rows, Id::fps_limit, Kind::choice, tr(L"Limit klatek"));
        const int now_limit = gameFpsLimit(key);
        limit.options = {tr(L"Brak"), L"30", L"60", tr(L"Własny")}; // As panelLimit counts them.
        limit.chosen = panel_.own_limit == key ? 3 : now_limit <= 0 ? 0 : now_limit == 30 ? 1 : now_limit == 60 ? 2 : 3;
        if (limit.chosen == 3) {
            auto& own = add(rows, Id::fps_own, Kind::slider, tr(L"Własny limit"));
            own.value = now_limit; own.unit = L" FPS";
            own.minimum = std::min(20, now_limit); own.maximum = std::max({120, overlay_display_.hz, now_limit});
        }
        auto& counter = add(rows, Id::fps, Kind::choice, tr(L"Licznik wydajności")); // Indexed like AppSettings::HudLevel.
        for (const auto* level : {tr(L"Brak"), L"FPS", tr(L"Pasek"), tr(L"Pełny"), tr(L"Własne")}) counter.options.emplace_back(level);
        counter.chosen = static_cast<int>(settings_.hud_level);
        if (settings_.hud_level == AppSettings::HudLevel::custom) // What it shows, in the counter's own dialog.
            add(rows, Id::counter, Kind::action, tr(L"Opcje licznika"), tr(L"Wskaźniki, układ, rozmiar i limiter.")).icon = 0xE713;
    }
#endif
    group();
    if (here) return; // Zamknij stands with the buttons above.
    auto& close = add(rows, Id::close, Kind::action, drawer_page_asked_ == Id::close ? tr(L"Na pewno? Naciśnij jeszcze raz") : tr(L"Zamknij grę"));
    close.icon = 0xE711; close.danger = true;
    group();
}

// ---- What they do ------------------------------------------------------------------------------------------
// The page over the widgets or straight from the Guide bar: what it shows is read as it opens.
void Launcher::openGamePage(bool from_bar) {
    panelDevices(Section::game);
    panelGames();
    openDrawerPage(Page::game, true);
    panel_.from_bar = from_bar;
}

// The list of what is left: Back returns to the game's page, on the row it was opened from.
void Launcher::panelAchievementsBack() {
    openDrawerPage(Page::game, true);
    for (size_t i = 0; i < drawer_page_.rows.size(); ++i) if (drawer_page_.rows[i].id == Id::achievements) drawer_page_.focus = static_cast<int>(i);
    drawer_page_.scroll = drawer_page::Layout{drawer_page_, 0, drawerViewport().height}.ensureVisible();
    audio_.navigate();
}

// Its pages are the launcher's: shown there, and the game comes back after them (pollOverlayReturn).
void Launcher::panelManual() {
    const auto game = trackedGame(panelGameKey());
    const auto target = overlay_target_;
    if (gameOverlayOpen()) overlayDashboard(); else closeFriends();
    openGameManual(game);
    if (target && manual_.open) overlay_return_ = target;
}

// Kontrolery and Dźwięk from their widgets over a game: a page of the drawer, the game stays in front.
void Launcher::overlayDevicesPage(devices::Panel panel) {
    const auto section = panel == devices::Panel::audio ? Section::audio : Section::controllers;
    if (panelCombined()) { panelShow(section); audio_.context(); return; }
    panelDevices(section);
    openDrawerPage(panel == devices::Panel::audio ? Page::audio : Page::controllers);
}
