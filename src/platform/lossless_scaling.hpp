#pragma once
// Lossless Scaling (Steam app 993090, Windows), the player's own copy: where it is, which keys switch its scaling, and
// the steps that scale the game in front. Here it is only started (-StartMinimized) and sent its own shortcut, as from
// the keyboard: what is left for the versions whose library is not known (lossless_engine.hpp) and while its own window is
// open. Its settings are only written for the options of a game (lossless_profiles.hpp). The reading of its settings, the
// keys and the steps are pure; the system's side is in Backend, which tests replace, so they never start it nor press a key.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lossless_scaling {

inline constexpr uint32_t steam_app = 993090;
inline constexpr const wchar_t* executable = L"LosslessScaling.exe";

// ---- Its shortcut -------------------------------------------------------------------------------------------
struct Hotkey {
    uint16_t key = 'S'; // A virtual key.
    bool control = true, alt = true, shift = false, windows = false;
    bool operator==(const Hotkey&) const = default;
};
// A key by the name its settings give it (WPF's Key: "S", "D1", "NumPad0", "F10", "OemTilde"); nullopt: none, or unknown.
std::optional<uint16_t> keyOf(std::string_view name);
// <Hotkey> and <HotkeyModifierKeys> of its Settings.xml; what is missing there is its default, Alt Control + S. nullopt:
// a shortcut this cannot press, so none is.
std::optional<Hotkey> parseHotkey(std::string_view settings_xml);
std::wstring hotkeyText(const Hotkey& hotkey); // "Ctrl+Alt+S"
struct Stroke {
    uint16_t key = 0;
    bool down = false, extended = false;
    bool operator==(const Stroke&) const = default;
};
std::vector<Stroke> strokes(const Hotkey& hotkey, bool down); // The modifiers first and the key; up, the other way round.

// ---- Where it is --------------------------------------------------------------------------------------------
// LosslessScaling.exe of the Steam library that has its manifest and its files; empty: not installed.
std::filesystem::path find(const std::filesystem::path& steam_root);

// ---- The steps ----------------------------------------------------------------------------------------------
struct Moment {
    bool running = false;    // Its process is there.
    bool asked = false;      // Launchme started it.
    bool refused = false;    // It would not start.
    bool alive = true;       // The game still runs.
    bool in_front = false;   // The game's window is the one in front.
    bool held = false;       // The player holds Shift, Ctrl, Alt or the Windows key: another shortcut would come out.
    uint64_t waited_ms = 0;  // Since the beginning.
    uint64_t running_ms = 0; // Since its process was seen.
    uint64_t front_ms = 0;   // How long the game has been in front without a break.
};
enum class Step { wait, start, send, game_gone, not_started, not_in_front };
inline constexpr uint64_t start_limit_ms = 20000; // For its process to appear.
inline constexpr uint64_t settle_ms = 2500;       // A program started just now takes its shortcut a moment later.
inline constexpr uint64_t steady_ms = 500;        // The game in front to stay, not a flash between two windows.
inline constexpr uint64_t front_limit_ms = 15000; // For the game to come to the front once the program is ready.
Step next(const Moment& moment);

struct Backend {
    std::function<std::filesystem::path()> program; // Its executable; empty: not installed.
    std::function<std::optional<Hotkey>()> hotkey;
    std::function<bool()> running;
    std::function<bool(const std::filesystem::path&)> start; // Minimized.
    std::function<bool()> held;
    std::function<bool(const std::vector<Stroke>&)> send;
    std::function<uint64_t()> now;
    std::function<void(int ms)> sleep;
    std::function<std::optional<std::string>()> settings;  // Its Settings.xml; nullopt: none yet, or not to be read.
    std::function<bool(const std::string&)> store;         // In its place; the first time the old one is kept beside it.
    std::function<bool()> quit;                            // Its window's X, pressed for the player.
    std::function<std::string(const std::filesystem::path& program)> version; // Its library's (lossless_host.hpp); empty: none.
};
Backend system(); // Other systems: nothing installed.

enum class Result { sent, not_installed, no_hotkey, not_started, game_gone, not_in_front, not_sent, stopped };
struct Game {
    std::function<bool()> alive, in_front;
};
// Scales the game in front, or stops scaling it: the program switches with each press. On a worker; it waits.
Result scale(const Backend& backend, const Game& game, const std::function<bool()>& stop);
// Before the game: started when it is there and does not run. `started` or already running: sent.
Result startBefore(const Backend& backend);

} // namespace lossless_scaling
