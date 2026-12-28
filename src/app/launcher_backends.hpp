#pragma once
// The injectable backends of Launcher: UI tests replace them, so they never touch real processes,
// a real Discord client or the user's foreground window.
#include "../model/frozen_games.hpp"
#include "../model/game.hpp"
#include "../platform/discord.hpp"
#include "../platform/game_activity.hpp"
#include "../platform/game_overlay_monitor.hpp"
#include "../platform/hdr_display.hpp"
#include "../platform/game_memory.hpp"
#include "../platform/game_pause.hpp"
#include "../platform/overlay_keys.hpp"
#include "../platform/process_freeze.hpp"
#include "../ui/overlay_window.hpp"

#include <filesystem>
#include <functional>
#include <optional>
#include <vector>

// Experimental quick resume. Injectable, so UI tests never touch real processes.
struct QuickResumeBackend {
    std::function<std::vector<GameProcess>(const Game&)> find = findGameProcesses;
    std::function<process_freeze::Result(std::vector<GameProcess>&)> suspend = process_freeze::suspend;
    std::function<process_freeze::Result(const std::vector<GameProcess>&)> resume = process_freeze::resume;
    std::function<process_freeze::Result(const std::vector<GameProcess>&)> terminate = process_freeze::terminate;
    std::function<bool(const std::vector<GameProcess>&)> alive = process_freeze::alive;
    std::function<bool(const std::vector<GameProcess>&)> focus = process_freeze::focus;
    std::function<bool(const std::filesystem::path&, const std::vector<FrozenGame>&)> save = process_freeze::save;
    std::function<bool(const Game&)> protected_alive = hasProtectedGameProcess;
    std::function<uint64_t(const std::vector<GameProcess>&)> memory = process_freeze::memory;
    std::function<bool(const std::vector<GameProcess>&)> trim = process_freeze::trim;
#ifdef LAUNCHME_UI_TEST // The whole system's.
    std::function<void(bool)> expect_still = [](bool) {};
#else
    std::function<void(bool)> expect_still = process_freeze::expectStill;
#endif
    std::function<std::vector<game_memory::Usage>(const std::vector<std::vector<GameProcess>>&)> usage = game_memory::of;
    std::function<game_memory::Card()> card = game_memory::card;
};

// Windows HDR for the games that switch it on (Opcje uruchamiania). UI tests replace it: they never
// change a real display.
struct HdrBackend {
#ifdef LAUNCHME_UI_TEST
    std::function<std::optional<hdr_display::State>(HWND)> query = [](HWND) { return std::optional<hdr_display::State>{}; };
    std::function<bool(const std::wstring&, bool)> set = [](const std::wstring&, bool) { return false; };
#else
    std::function<std::optional<hdr_display::State>(HWND)> query = [](HWND window) { return hdr_display::query(window); };
    std::function<bool(const std::wstring&, bool)> set = hdr_display::set;
#endif
};

// Discord dashboard tile: launch/focus only. Injectable, so UI tests never touch a real client.
// `running` is called on the dashboard worker; `focus` and `locate` on the UI thread.
struct DiscordBackend {
    // The chosen client (AppSettings::discord_program), empty: Discord's own.
    std::function<bool(const std::filesystem::path&)> running = discord::running;
    std::function<bool(const std::filesystem::path&)> focus = discord::focus;
    std::function<std::optional<GameAction>()> locate = discord::launchAction;
};

// Window actions are injectable: UI regression tests never steal the user's
// foreground, activate a real game, or start performance tracing.
struct GameOverlayBackend {
    GameOverlayBackend();
    std::function<bool(const GameWindow&)> valid;
    std::function<HWND()> foreground;
    std::function<bool(OverlayWindow&, const RECT&)> show;
    std::function<void(HWND)> focus;
    std::function<GameOverlayMonitor::Snapshot()> read;
#ifdef LAUNCHME_UI_TEST // The tests' windows have invented process IDs: nothing real may be held.
    std::function<std::unique_ptr<game_pause::Pause>(game_pause::Request)> pause;
#else
    std::function<std::unique_ptr<game_pause::Pause>(game_pause::Request)> pause = game_pause::begin;
#endif
    std::function<bool(const GameWindow&)> minimized;
    // The keyboard while the game keeps the focus. Never in the tests: it is the whole system's.
    std::function<std::unique_ptr<overlay_keyboard::Capture>(HWND overlay, HWND game, overlay_keyboard::Chord)> keys;
    std::function<std::wstring(const GameWindow&)> program; // The full path of the game's program.
};
