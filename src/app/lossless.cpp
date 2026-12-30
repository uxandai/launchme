// Lossless Scaling with a game. Where its library is known (src/platform/lossless_engine.hpp) it works without its
// window: with the game when that has its switch (Właściwości gry → Uruchamianie), and from the game's page over it, where
// its options change at once. Else the program (lossless_scaling.hpp) is started before those games, and its shortcut
// pressed for the player from "Skalowanie" on that page.
#include "launcher.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <iterator>
#include <utility>

using lossless_scaling::Result;

namespace {
struct Found { std::filesystem::path program; std::string version; bool open = false; };
Found look(const lossless_scaling::Backend& backend) {
    Found found{backend.program(), {}, false};
    if (found.program.empty()) return found;
    if (backend.version) found.version = backend.version(found.program);
    found.open = backend.running && backend.running();
    return found;
}
constexpr uint64_t look_ms = 60, with_game_ms = 5000; // The second: a launcher or a splash comes before the game itself.
}

// On a worker, until it is found: it may be installed while the launcher runs. `again`: updated or opened since, too.
void Launcher::losslessFind(bool again) {
    auto& state = lossless_;
    if (state.looking || (!state.program.empty() && !again) || !state.backend.program) return;
    state.looking = runOnWorker([backend = state.backend] { return look(backend); }, [](Launcher& app, std::optional<Found> found) {
        app.lossless_.looking = false;
        if (!found) return;
#ifdef _WIN32
        const bool missing = std::exchange(app.lossless_.missing, found->program.empty());
        if (found->program.empty()) {
            if (!missing && app.friends_open_ && app.panelSection() == side_panel::Section::game) app.drawerPageRepaint();
            if (!missing && app.custom_editor_.open) { app.losslessOption(app.custom_editor_); InvalidateRect(app.hwnd_, nullptr, FALSE); }
            return;
        }
#else
        if (found->program.empty()) return;
#endif
        const bool same = app.lossless_.program == found->program && app.lossless_.version == found->version && app.lossless_.window_open == found->open;
        app.lossless_.program = std::move(found->program);
        app.lossless_.version = std::move(found->version);
        app.lossless_.window_open = found->open;
        if (same) return;
        if (app.custom_editor_.open) { app.losslessOption(app.custom_editor_); app.changesRefresh(); }
        if (app.friends_open_ && app.panelSection() == side_panel::Section::game) app.drawerPageRepaint();
        InvalidateRect(app.hwnd_, nullptr, FALSE);
    });
}

// The game's switch, after HDR's; once, and only where the program is there.
void Launcher::losslessOption(custom_game_ui::State& ui) {
    using Kind = custom_game_ui::Option::Kind;
    losslessFind();
    if ((lossless_.program.empty() && !lossless_.missing) || !ui.flags || launch_choices_.game.kind == GameKind::catalog) return;
    const auto at = [&](Kind kind) { return std::find_if(ui.options.begin(), ui.options.end(), [&](const auto& option) { return option.kind == kind; }); };
    const auto hdr = at(Kind::hdr);
    if (hdr == ui.options.end() || at(Kind::lossless) != ui.options.end()) return;
    const auto place = hdr + 1;
    if (const bool offered = at(Kind::lossless_get) != ui.options.end(); lossless_.program.empty()) {
        if (offered) return;
        if (ui.option >= static_cast<int>(place - ui.options.begin())) ++ui.option;
        ui.options.insert(place, {Kind::lossless_get, std::wstring(L"Lossless Scaling · ") + tr(L"Dodatkowe klatki. Wymaga programu ze Steama.")});
        return;
    } else if (offered) { // Installed meanwhile: its switch in the same place.
        *at(Kind::lossless_get) = {Kind::lossless, L"Lossless Scaling", {}, (launchFlags(launch_choices_.game) & launch_flag::lossless) != 0};
        losslessRows(ui);
        return;
    }
    if (ui.option >= static_cast<int>(place - ui.options.begin())) ++ui.option; // The focus stays on its row.
    ui.options.insert(place, {Kind::lossless, L"Lossless Scaling", {}, (launchFlags(launch_choices_.game) & launch_flag::lossless) != 0});
    losslessRows(ui);
}

// Before a game with its switch on.
void Launcher::losslessBefore(const Game& game) {
    if (!lossless_.backend.program) return;
    // Options just chosen for a game go in first: it reads them as it starts.
    std::optional<std::pair<lossless_scaling::ProfileGame, lossless_scaling::Profile>> chosen;
    if (std::exchange(lossless_.save_at, 0) && lossless_.profile) chosen.emplace(lossless_.game, *lossless_.profile);
    runOnWorker([backend = lossless_.backend, chosen, turn = lossless_.turn] {
                    std::lock_guard lock(*turn);
                    if (chosen) lossless_scaling::apply(backend, chosen->first, chosen->second);
                    auto found = look(backend);
                    const bool alone = lossless_scaling::known(found.version) && !found.open; // Its library, without the program.
                    return std::pair{std::move(found), alone ? Result::sent : lossless_scaling::startBefore(backend)};
                },
                [game, key = gameKey(game), name = std::wstring(game.name)](Launcher& app, std::optional<std::pair<Found, Result>> done) {
        const auto result = done ? done->second : Result::not_started;
        if (done && !done->first.program.empty()) {
            app.lossless_.program = done->first.program; app.lossless_.version = done->first.version;
            app.lossless_.window_open = done->first.open;
            if (app.losslessEngine()) {
                app.launchFlagsNote(key, L"Lossless Scaling: with the game, without its window");
                app.losslessWant(game, with_game_ms);
                return;
            }
            app.lossless_.window_open = result == Result::sent;
        }
        if (result == Result::sent) { app.launchFlagsNote(key, L"Lossless Scaling: running"); return; }
        app.launchFlagsNote(key, L"Lossless Scaling: not started");
        app.showNotification(NotificationKind::error, tr(L"Nie uruchomiono Lossless Scaling"),
                             result == Result::not_installed ? name + L" · " + tr(L"Program nie jest zainstalowany.") : name);
    });
}

// "Skalowanie" over a game: Guide goes, and once the game is in front the program gets its shortcut.
void Launcher::losslessScale() {
    if (!overlay_target_ || lossless_.busy || !lossless_.backend.program) { navigationBoundary(); return; }
    const auto target = *overlay_target_;
    const lossless_scaling::Game game{[valid = overlay_backend_.valid, target] { return valid(target); },
                                      [front = overlay_backend_.foreground, target, overlay = game_overlay_ ? game_overlay_->handle() : nullptr] {
#ifdef _WIN32 // It may have kept the focus under Guide: that has to be gone too.
        if (overlay && IsWindowVisible(overlay)) return false;
#endif
        return front() == target.window;
    }};
    lossless_.busy = runOnWorker([backend = lossless_.backend, game, alive = alive_] { return lossless_scaling::scale(backend, game, [alive] { return !alive->load(); }); },
                                 [](Launcher& app, std::optional<Result> result) {
        app.lossless_.busy = false;
        const auto why = [&]() -> const wchar_t* {
            switch (result.value_or(Result::not_sent)) {
            case Result::sent: case Result::stopped: case Result::game_gone: return nullptr;
            case Result::not_installed: return tr(L"Program nie jest zainstalowany.");
            case Result::no_hotkey: return tr(L"Nie udało się odczytać jego skrótu.");
            case Result::not_started: return tr(L"Program się nie uruchomił.");
            case Result::not_in_front: return tr(L"Gra nie wróciła na pierwszy plan.");
            default: return tr(L"Windows nie przyjął skrótu.");
            }
        }();
        if (why) app.showNotification(NotificationKind::error, tr(L"Skalowanie bez zmian"), std::wstring(L"Lossless Scaling · ") + why);
    });
    audio_.context();
    dismissGameOverlay();
}

// ---- Over the game, without its window ----------------------------------------------------------------------
// The game's profile in the program's settings, once per game; without one the library starts from its usual values.
void Launcher::losslessLoad(const Game& game) {
    auto& state = lossless_;
    const auto key = gameKey(game);
    if (state.key == key) return;
    if (state.save_at) losslessSave();
    state.key = key;
    state.game = {game.name, game.rom.empty() ? gameFolder(game) : std::filesystem::path{}, {}};
    if (game.source == GameSource::custom && game.executable.is_absolute()) state.game.program = game.executable;
    auto xml = state.backend.settings ? state.backend.settings() : std::nullopt;
    state.settings = xml ? std::move(*xml) : std::string{};
    state.profile = game.rom.empty() ? lossless_scaling::profileOf(state.settings, state.game) : std::nullopt;
}

namespace {
// Switched on it does something: with neither chosen yet, twice the frames.
bool idle(const lossless_scaling::Profile& profile) { return profile.frames == "Off" && profile.scaling == "Off"; }
void wake(lossless_scaling::Profile& profile, const std::string& version) {
    profile.frames = lossless_scaling::generatorOf(version);
    profile.adaptive = false;
    profile.multiplier = 2;
}
}

void Launcher::losslessWant(const Game& game, uint64_t delay_ms) {
    auto& state = lossless_;
    losslessLoad(game);
    auto profile = state.profile.value_or(lossless_scaling::Profile{});
    if (idle(profile)) {
        wake(profile, state.version);
        if (state.profile && profileAllows(profiles::Action::game_properties)) { state.profile = profile; state.save_at = GetTickCount64() + 800; }
    }
    if (state.scaled != state.key) state.session.stop();
    state.scaled = state.key;
    state.session.want(lossless_scaling::engineSettings(state.settings, state.game, profile), delay_ms);
    configureGameOverlay(); // It has to know which window is the game's.
}

void Launcher::losslessToggle() {
    if (!overlay_target_) { navigationBoundary(); return; }
    auto& state = lossless_;
    if (state.session.wanted() && state.scaled == overlay_target_->key) { state.session.stop(); state.scaled.clear(); }
    else losslessWant(trackedGame(overlay_target_->key), 0);
    audio_.context();
    drawerPageRepaint();
}

// Chosen in the panel or in the game's properties: over the game as soon as it is back in front.
void Launcher::losslessChanged() {
    auto& state = lossless_;
    if (!state.profile) return;
    state.save_at = GetTickCount64() + 800; // Stepping through the values writes the last one.
    if (state.session.wanted() && state.scaled == state.key) state.session.change(lossless_scaling::engineSettings(state.settings, state.game, *state.profile));
}

void Launcher::pollLossless() {
    auto& state = lossless_;
    const auto now = GetTickCount64();
    if (state.save_at && now >= state.save_at) losslessSave();
    if (!state.session.wanted()) overlay_monitor_.scaler(0);
    if (!state.session.wanted() || now < state.next_look) return;
    state.next_look = now + look_ms;
    const auto* target = overlay_target_ ? &*overlay_target_ : overlay_snapshot_.target ? &*overlay_snapshot_.target : nullptr;
    if (target && target->key != state.scaled) target = nullptr;
    lossless_scaling::Session::Look look;
    look.alive = launch_runs_.contains(state.scaled) || game_sessions_.contains(state.scaled) || (target && overlay_backend_.valid(*target));
    look.window = target && overlayFront() == target->window ? reinterpret_cast<uintptr_t>(target->window) : 0;
    look.aside = gameOverlayOpen();
    state.session.tick(look, now);
    const auto seen = state.session.seen();
    overlay_monitor_.scaler(seen.picture ? seen.pid : 0);
    const auto problem = state.session.takeProblem();
    if (problem != lossless_scaling::Session::Problem::none) {
        showNotification(NotificationKind::error, tr(L"Skalowanie wyłączone"),
                         problem == lossless_scaling::Session::Problem::not_started ? tr(L"Biblioteka Lossless Scaling się nie uruchomiła.")
                                                                                    : tr(L"Lossless Scaling nie przejął gry. Ustaw w niej okno bez ramki."));
        diagnostics::log("warning", problem == lossless_scaling::Session::Problem::not_started ? L"Lossless Scaling: its library did not start"
                                                                                               : L"Lossless Scaling: it did not take the game");
    }
    const int shown = !state.session.wanted() ? 0 : state.session.on() ? 2 : 1;
    if (!shown) state.scaled.clear();
    if (shown != 2 || !look.window) state.note_at = 0;
    else if (!state.note_at) state.note_at = now + 4000;
    else if (state.note_at != UINT64_MAX && now >= state.note_at) { state.note_at = UINT64_MAX; losslessNote(); }
    if (std::exchange(state.shown, shown) != shown && friends_open_ && panelSection() == side_panel::Section::game) drawerPageRepaint();
}

// What the counter has once it works, for a report that it shows nothing.
void Launcher::losslessNote() {
#ifdef _WIN32
    const auto& fps = overlay_snapshot_.fps;
    bool covered = false;
    if (hud_window_ && hud_visible_)
        for (HWND above = GetWindow(hud_window_->handle(), GW_HWNDPREV); above && !covered; above = GetWindow(above, GW_HWNDPREV)) {
            wchar_t name[32]{};
            GetClassNameW(above, name, 32);
            covered = IsWindowVisible(above) && std::wstring_view(name) == L"LosslessScaling";
        }
    diagnostics::log("info", L"Lossless Scaling: counter " + std::wstring(!hud_visible_ ? L"hidden" : covered ? L"covered" : L"visible") + L", status " +
                     std::to_wstring(static_cast<int>(fps.status)) + L", game " + std::to_wstring(static_cast<int>(fps.fps + 0.5)) + L" FPS, shown " +
                     std::to_wstring(static_cast<int>(fps.shown + 0.5)));
#endif
}

// ---- Its options for one game -------------------------------------------------------------------------------
namespace {
using lossless_scaling::Profile;
bool ownGenerator(const std::string& frames) { return frames == "LSFG3" || frames == "LSFG4"; }

std::vector<Profile> frameChoices(const Profile& now, const std::string& version) {
    const char* generator = lossless_scaling::generatorOf(version);
    std::vector<Profile> list;
    const auto add = [&](const char* frames, bool adaptive, int multiplier, int target) {
        auto one = now;
        one.frames = frames; one.adaptive = adaptive;
        if (multiplier) one.multiplier = multiplier;
        if (target) one.target = target;
        list.push_back(std::move(one));
    };
    add("Off", now.adaptive, 0, 0);
    for (const int times : {2, 3, 4}) add(generator, false, times, 0);
    for (const int target : {60, 90, 120, 144, 165, 240}) add(generator, true, 0, target);
    if (std::find(list.begin(), list.end(), now) == list.end()) { // Set in its own window: beside its like of the newer generator.
        const auto like = std::find_if(list.begin() + 1, list.end(), [&](const auto& one) { return one.adaptive == now.adaptive && (now.adaptive ? one.target == now.target : one.multiplier == now.multiplier); });
        list.insert(like, now);
    }
    return list;
}
std::wstring frameLabel(const Profile& one) {
    if (one.frames == "Off") return tr(L"Wyłączone");
    if (!ownGenerator(one.frames)) return text_encoding::wideLenient(one.frames);
    const std::wstring name = one.frames == "LSFG4" ? L"LSFG 4 · " : L"LSFG 3 · ";
    return one.adaptive ? name + tr(L"do") + L" " + std::to_wstring(one.target) + L" FPS" : name + L"×" + std::to_wstring(one.multiplier);
}
std::vector<std::string> scalingChoices(const Profile& now) {
    std::vector<std::string> list;
    for (const auto& type : lossless_scaling::scaling_types) list.emplace_back(type.value);
    if (std::find(list.begin(), list.end(), now.scaling) == list.end()) list.push_back(now.scaling);
    return list;
}
std::wstring scalingLabel(const std::string& value) {
    if (value == "Off") return tr(L"Wyłączone");
    for (const auto& type : lossless_scaling::scaling_types) if (value == type.value) return type.name;
    return text_encoding::wideLenient(value);
}
int syncIndex(const std::string& value) {
    const auto& modes = lossless_scaling::sync_modes;
    const auto found = std::find(std::begin(modes), std::end(modes), value);
    return found == std::end(modes) ? 1 : static_cast<int>(found - std::begin(modes));
}
std::wstring syncLabel(const std::string& value) {
    const int at = syncIndex(value);
    return at == 0 ? tr(L"Wyłączona") : at == 1 ? tr(L"Domyślna") : L"1/" + std::to_wstring(at - 1);
}
bool ours(custom_game_ui::Option::Kind kind) {
    using Kind = custom_game_ui::Option::Kind;
    return kind == Kind::lossless_frames || kind == Kind::lossless_scaling || kind == Kind::lossless_auto;
}
}

// Under the switch, while it is on and the program's settings can be read.
void Launcher::losslessRows(custom_game_ui::State& ui) {
    using Kind = custom_game_ui::Option::Kind;
    auto& state = lossless_;
    const auto place = [&] { return std::find_if(ui.options.begin(), ui.options.end(), [](const auto& option) { return option.kind == Kind::lossless; }); };
    const int before = static_cast<int>(std::count_if(ui.options.begin(), ui.options.end(), [](const auto& option) { return ours(option.kind); }));
    std::erase_if(ui.options, [](const auto& option) { return ours(option.kind); });
    const auto own = place();
    if (own == ui.options.end()) return;
    const int row = static_cast<int>(own - ui.options.begin());
    std::vector<custom_game_ui::Option> rows;
    if (own->on) {
        losslessLoad(launch_choices_.game);
        if (state.profile) {
            const std::wstring whose = L" · Lossless Scaling";
            rows = {{Kind::lossless_frames, tr(L"Generowanie klatek") + whose}, {Kind::lossless_scaling, tr(L"Skalowanie") + whose}};
            // Its library starts with the game by itself; only the program waits for its shortcut.
            if (!losslessEngine()) rows.push_back({Kind::lossless_auto, tr(L"Skaluj od razu po starcie") + whose, {}, state.profile->automatic});
        }
    }
    if (ui.option > row) ui.option = std::max(row, ui.option + static_cast<int>(rows.size()) - before); // The focus stays on its row.
    ui.options.insert(own + 1, std::make_move_iterator(rows.begin()), std::make_move_iterator(rows.end()));
    losslessShow(ui);
}

void Launcher::losslessShow(custom_game_ui::State& ui) const {
    if (!lossless_.profile || lossless_.key != gameKey(launch_choices_.game)) return;
    for (auto& option : ui.options) {
        if (option.kind == custom_game_ui::Option::Kind::lossless_frames) option.value = frameLabel(*lossless_.profile);
        else if (option.kind == custom_game_ui::Option::Kind::lossless_scaling) option.value = scalingLabel(lossless_.profile->scaling);
        else if (option.kind == custom_game_ui::Option::Kind::lossless_auto) option.on = lossless_.profile->automatic;
    }
}

std::vector<std::wstring> Launcher::losslessChoices(custom_game_ui::Option::Kind kind, int& chosen) const {
    std::vector<std::wstring> labels;
    if (!lossless_.profile) return labels;
    const auto& now = *lossless_.profile;
    if (kind == custom_game_ui::Option::Kind::lossless_frames) {
        const auto list = frameChoices(now, lossless_.version);
        // "Off" keeps what was set under it: any profile without frames is that row.
        chosen = now.frames == "Off" ? 0 : static_cast<int>(std::find(list.begin(), list.end(), now) - list.begin());
        for (const auto& one : list) labels.push_back(frameLabel(one));
    } else {
        const auto list = scalingChoices(now);
        chosen = static_cast<int>(std::find(list.begin(), list.end(), now.scaling) - list.begin());
        for (const auto& one : list) labels.push_back(scalingLabel(one));
    }
    return labels;
}

void Launcher::losslessChoose(custom_game_ui::Option::Kind kind, int item) {
    if (custom_editor_.open && !gameOverlayOpen()) losslessLoad(launch_choices_.game); // The panel may have been over another game.
    if (!lossless_.profile || item < 0) return;
    auto& now = *lossless_.profile;
    if (kind == custom_game_ui::Option::Kind::lossless_frames) {
        const auto list = frameChoices(now, lossless_.version);
        if (item < static_cast<int>(list.size())) now = list[static_cast<size_t>(item)];
    } else {
        const auto list = scalingChoices(now);
        if (item < static_cast<int>(list.size())) now.scaling = list[static_cast<size_t>(item)];
    }
    losslessChanged();
}

// Over the game: the switch and, while it is on, what it does. Else the program's shortcut.
void Launcher::losslessPanelRows(std::vector<drawer_page::Row>& rows, const std::string& key) {
    using namespace drawer_page;
    auto& state = lossless_;
#ifdef _WIN32
    if (state.program.empty()) { // Said where its switch would be, so the function can be found.
        if (!state.missing) return;
        Row row; row.id = Id::scaling; row.kind = Kind::toggle; row.title = L"Lossless Scaling"; row.enabled = false;
        row.text = tr(L"Wymaga zainstalowania ze Steama.");
        rows.push_back(std::move(row));
        return;
    }
#else
    if (state.program.empty()) return;
#endif
    const auto add = [&](Id id, Kind kind, std::wstring title, std::wstring line) -> Row& {
        Row row; row.id = id; row.kind = kind; row.title = std::move(title); row.text = std::move(line);
        rows.push_back(std::move(row));
        return rows.back();
    };
    if (!losslessEngine()) {
        add(Id::scaling, Kind::action, tr(L"Skalowanie"), tr(L"Włącza lub wyłącza Lossless Scaling.")).icon = 0xE740;
        return;
    }
    const bool on = state.session.wanted() && state.scaled == key;
    std::wstring line = on ? tr(L"Działa, gdy gra jest na wierzchu.") : tr(L"Więcej klatek i skalowanie obrazu.");
    if (on) if (const auto seen = state.session.seen(); state.session.on() && seen.from_width > 0 && seen.to_width > seen.from_width)
        line = std::to_wstring(seen.from_width) + L"×" + std::to_wstring(seen.from_height) + L" → " + std::to_wstring(seen.to_width) + L"×" + std::to_wstring(seen.to_height);
    add(Id::scaling, Kind::toggle, L"Lossless Scaling", std::move(line)).on = on;
    if (!on || !profileAllows(profiles::Action::game_properties)) return;
    losslessLoad(trackedGame(key));
    if (!state.profile) return;
    using Option = custom_game_ui::Option::Kind; // Left and Right step through them; Left from the first leaves the page.
    auto& frames = add(Id::lossless_frames, Kind::action, tr(L"Generowanie klatek"), frameLabel(*state.profile));
    frames.icon = 0xE916; losslessChoices(Option::lossless_frames, frames.chosen);
    auto& type = add(Id::lossless_type, Kind::action, tr(L"Skalowanie"), scalingLabel(state.profile->scaling));
    type.icon = 0xE740; losslessChoices(Option::lossless_scaling, type.chosen);
    const auto& now = *state.profile;
    add(Id::lossless_more, Kind::action, tr(L"Zaawansowane"), state.more ? L"" : tr(L"Tryb klatek, optical flow, synchronizacja")).icon = state.more ? 0xE70E : 0xE70D;
    if (!state.more) return;
    const auto slider = [&](Id id, std::wstring title, int value, int low, int high, std::wstring unit) {
        auto& row = add(id, Kind::slider, std::move(title), {});
        row.value = value; row.minimum = std::min(low, value); row.maximum = std::max(high, value); row.unit = std::move(unit);
    };
    if (ownGenerator(now.frames)) {
        auto& mode = add(Id::lossless_mode, Kind::choice, tr(L"Tryb klatek"), {});
        mode.options = {tr(L"Stały"), tr(L"Adaptacyjny")}; mode.chosen = now.adaptive;
        if (now.adaptive) slider(Id::lossless_amount, tr(L"Docelowe klatki"), now.target, 30, std::max(240, overlay_display_.hz), L" FPS");
        else slider(Id::lossless_amount, tr(L"Mnożnik klatek"), now.multiplier, 2, 10, L"×");
        slider(Id::lossless_flow, L"Optical flow", now.flow, 25, 100, L"%");
        add(Id::lossless_light, Kind::toggle, tr(L"Tryb wydajności"), tr(L"Lżejszy dla karty graficznej, mniej dokładny.")).on = now.light;
    }
    auto& sync = add(Id::lossless_sync, Kind::action, tr(L"Synchronizacja pionowa"), syncLabel(now.sync));
    sync.icon = 0xE895; sync.chosen = syncIndex(now.sync);
    slider(Id::lossless_latency, tr(L"Klatki w kolejce"), now.latency, 1, 8, L"");
}

bool Launcher::losslessPanelSet(drawer_page::Id id, int value) {
    using drawer_page::Id;
    if (id < Id::lossless_mode || id > Id::lossless_latency) return false;
    if (!overlay_target_ || !profileAllows(profiles::Action::game_properties)) return true;
    losslessLoad(trackedGame(overlay_target_->key));
    if (!lossless_.profile) return true;
    auto now = *lossless_.profile;
    switch (id) {
    case Id::lossless_mode: now.adaptive = value != 0; break;
    case Id::lossless_amount: (now.adaptive ? now.target : now.multiplier) = value; break;
    case Id::lossless_flow: now.flow = std::clamp((value + 2) / 5 * 5, 25, 100); break;
    case Id::lossless_light: now.light = value != 0; break;
    case Id::lossless_sync: now.sync = lossless_scaling::sync_modes[std::clamp(value, 0, static_cast<int>(std::size(lossless_scaling::sync_modes)) - 1)]; break;
    default: now.latency = std::clamp(value, 1, 16); break;
    }
    if (now == *lossless_.profile) return true;
    lossless_.profile = std::move(now);
    losslessChanged();
    drawerPageRepaint();
    return true;
}

bool Launcher::losslessPanelStep(const drawer_page::Row& row, int by) {
    if (!profileAllows(profiles::Action::game_properties)) return false;
    using drawer_page::Id;
    if (row.id == Id::lossless_more) {
        if (by) return false;
        lossless_.more = !lossless_.more;
        audio_.context(); drawerPageRepaint();
        return true;
    }
    if (row.id >= Id::lossless_mode && row.id <= Id::lossless_latency) {
        int next = row.value + by, low = row.minimum, high = row.maximum;
        if (row.id == Id::lossless_light) { if (by) return false; next = !row.on; low = 0; high = 1; }
        else if (row.id == Id::lossless_mode || row.id == Id::lossless_sync) {
            low = 0; high = row.id == Id::lossless_mode ? 1 : static_cast<int>(std::size(lossless_scaling::sync_modes)) - 1;
            next = by ? row.chosen + by : (row.chosen + 1) % (high + 1);
        } else if (!by) return true; // A slider: Left and Right.
        else if (row.id == Id::lossless_flow || (row.id == Id::lossless_amount && row.unit == L" FPS")) next = std::clamp(row.value + by * 5, low, high);
        if (next < low || next > high || (row.kind == drawer_page::Kind::slider && next == row.value)) { navigationBoundary(); return true; }
        losslessPanelSet(row.id, next);
        audio_.navigate();
        return true;
    }
    const bool frames = row.id == drawer_page::Id::lossless_frames;
    if ((!frames && row.id != drawer_page::Id::lossless_type) || !overlay_target_) return false;
    using Kind = custom_game_ui::Option::Kind;
    losslessLoad(trackedGame(overlay_target_->key));
    int chosen = 0;
    const int count = static_cast<int>(losslessChoices(frames ? Kind::lossless_frames : Kind::lossless_scaling, chosen).size());
    const int next = by ? chosen + by : (chosen + 1) % std::max(1, count);
    if (next < 0 || next >= count) { navigationBoundary(); return true; }
    losslessChoose(frames ? Kind::lossless_frames : Kind::lossless_scaling, next);
    audio_.navigate();
    drawerPageRepaint();
    return true;
}

void Launcher::losslessTouched(custom_game_ui::Option::Kind kind) {
    using Kind = custom_game_ui::Option::Kind;
    if (kind == Kind::lossless) {
        losslessRows(custom_editor_);
        if (losslessEngine() && custom_editor_.switchOn(Kind::lossless) && lossless_.profile && idle(*lossless_.profile)) {
            wake(*lossless_.profile, lossless_.version);
            losslessChanged(); losslessShow(custom_editor_);
        }
    } else if (kind == Kind::lossless_auto && lossless_.profile) {
        lossless_.profile->automatic = custom_editor_.switchOn(Kind::lossless_auto);
        lossless_.save_at = GetTickCount64() + 800;
    }
}

void Launcher::losslessSave() {
    lossless_.save_at = 0;
    if (!lossless_.profile) return;
    runOnWorker([backend = lossless_.backend, game = lossless_.game, profile = *lossless_.profile, turn = lossless_.turn] {
        std::lock_guard lock(*turn);
        return lossless_scaling::apply(backend, game, profile);
    }, [](Launcher& app, std::optional<lossless_scaling::Applied> result) { app.losslessRefused(result.value_or(lossless_scaling::Applied::not_written)); });
}

void Launcher::losslessRefused(lossless_scaling::Applied why) {
    using lossless_scaling::Applied;
    if (why == Applied::done) return;
    const auto* reason = why == Applied::running ? tr(L"Zamknij Lossless Scaling i spróbuj jeszcze raz.") :
                         why == Applied::not_started ? tr(L"Program się nie uruchomił.") : tr(L"Nie udało się zapisać jego ustawień.");
    showNotification(NotificationKind::error, tr(L"Opcje Lossless Scaling bez zmian"), reason);
    // Back to what it really has.
    if (lossless_.save_at) return; // Another change is on its way.
    lossless_.key.clear(); lossless_.profile.reset();
    if (custom_editor_.open) { losslessRows(custom_editor_); InvalidateRect(hwnd_, nullptr, FALSE); }
}
