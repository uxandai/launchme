// Lossless Scaling with a game (src/platform/lossless_scaling.hpp): started just before the games that have its switch
// (Właściwości gry → Uruchamianie), and its shortcut pressed for the player from "Skalowanie" on the game's page.
#include "launcher.hpp"

#include <algorithm>

using lossless_scaling::Result;

// On a worker, until it is found: it may be installed while the launcher runs.
void Launcher::losslessFind() {
    auto& state = lossless_;
    if (state.looking || !state.program.empty() || !state.backend.program) return;
    state.looking = runOnWorker([find = state.backend.program] { return find(); }, [](Launcher& app, std::optional<std::filesystem::path> program) {
        app.lossless_.looking = false;
        if (!program || program->empty()) return;
        app.lossless_.program = std::move(*program);
        if (app.custom_editor_.open) { app.losslessOption(app.custom_editor_); app.changesRefresh(); }
        if (app.friends_open_ && app.panelSection() == side_panel::Section::game) app.drawerPageRepaint();
        InvalidateRect(app.hwnd_, nullptr, FALSE);
    });
}

// The game's switch, after HDR's; once, and only where the program is there.
void Launcher::losslessOption(custom_game_ui::State& ui) {
    using Kind = custom_game_ui::Option::Kind;
    losslessFind();
    if (lossless_.program.empty() || !ui.flags || launch_choices_.game.kind == GameKind::catalog) return;
    const auto at = [&](Kind kind) { return std::find_if(ui.options.begin(), ui.options.end(), [&](const auto& option) { return option.kind == kind; }); };
    const auto hdr = at(Kind::hdr);
    if (hdr == ui.options.end() || at(Kind::lossless) != ui.options.end()) return;
    const auto place = hdr + 1;
    if (ui.option >= static_cast<int>(place - ui.options.begin())) ++ui.option; // The focus stays on its row.
    ui.options.insert(place, {Kind::lossless, L"Lossless Scaling", {}, (launchFlags(launch_choices_.game) & launch_flag::lossless) != 0});
}

// Before a game with its switch on.
void Launcher::losslessBefore(const Game& game) {
    if (!lossless_.backend.program) return;
    runOnWorker([backend = lossless_.backend] { return lossless_scaling::startBefore(backend); },
                [key = gameKey(game), name = std::wstring(game.name)](Launcher& app, std::optional<Result> result) {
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
                                      [front = overlay_backend_.foreground, target] { return front() == target.window; }};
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
