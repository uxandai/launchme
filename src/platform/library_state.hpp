#pragma once
#include "cooling.hpp"
#include "../library/view_options.hpp"
#include "../library/organization.hpp"
#include "../model/launch_sets.hpp"
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

enum class LibraryPlace { shelves, library, platform };
struct LibraryBookmark {
    uint64_t account = 0;
    LibraryPlace place = LibraryPlace::shelves;
    std::string category, selection, source;
    std::wstring platform;
    float scroll = 0;
    std::string gog_account;
    std::string epic_account;
    bool operator==(const LibraryBookmark&) const = default;
};
// A game's switches in Opcje uruchamiania: its launches logged (logs/games/<slug>), HDR on while it runs (Windows),
// Aurelia's own output of its launches and syncs logged (<time>.aurelia.log beside them), and suspending the game
// when its bound NFC card is removed (requires Quick Resume).
// dualsense_off: "Pełna obsługa DualSense po BT" switched off for this game (on by default while the bridge is
// on): the bridge stops for the game's run, e.g. for anti-cheat that refuses virtual pads.
// lossless: Lossless Scaling started before it (Windows).
namespace launch_flag { inline constexpr unsigned log = 1, hdr = 2, aurelia_log = 4, nfc_suspend = 8, dualsense_off = 16, lossless = 32,
                        all = log | hdr | aurelia_log | nfc_suspend | dualsense_off | lossless; }
struct LibraryState {
    std::optional<LibraryBookmark> bookmark;
    std::map<std::string, library_view::Options> options;
    std::map<std::string, uint64_t> first_seen;
    std::map<std::string, uint64_t> last_played;
    CollectionEdits collections;
    std::map<std::string, uint64_t> playtime_ms;
    std::map<std::string, std::string> preferred_versions;
    // Połącz z inną grą…: a game joined by hand to another (its gameKey -> the other's), one tile with
    // Zmień wersję whatever their titles (versions::Links). Row: merged-game "<key>" "<key>".
    std::map<std::string, std::string> merged_games;
    // Games hidden in Launchme (Szczegóły → "…" → "Ukryj"), by gameKey; Steam uses
    // "steam-user:<account>/<gameKey>". They join "Ukryte". Row: hidden "<key>".
    std::set<std::string> hidden;
    std::set<std::string> dismissed_mod_tips;
    // Durable pending native Steam hide/show operations; false must survive a client outage too.
    std::map<std::string, bool> steam_hidden_pending;
    // Durable pending native Steam private/unprivate operations (AccountPrivateApps.ToggleAppPrivacy).
    std::map<std::string, bool> steam_private_pending;
    // Steam edits that Steam itself cannot apply (an app it has no record of: a removed demo, an ended
    // playtest). The edit stays in Launchme only and is not sent again while its value is unchanged.
    // Key: steam_sync::unsyncedKey. Row: steam-unsynced "<key>" <0|1>.
    std::map<std::string, bool> steam_unsynced;
    // Wyklucz grę (any store, scanned DRM-free and emulated games, Steam shortcuts): never joins Ctrl+H.
    // Titles are kept for restoring even offline (Biblioteka → Co pokazywać → Wykluczone gry).
    std::map<std::string, std::wstring> excluded_games;
    // Emulator per gra: a game's own emulator by gameKey, a catalogue id ("ryujinx") or its own program.
    // Row: game-emulator "<key>" "<id>" "<program>" (one of them empty).
    struct GameEmulator { std::string id; std::wstring program; bool operator==(const GameEmulator&) const = default; };
    std::map<std::string, GameEmulator> game_emulators;
    // A Steam game's own launch options ("Opcje uruchamiania…"), by gameKey; passed through
    // steam.exe -applaunch. Row: launch-arguments "<key>" "<options>".
    std::map<std::string, std::wstring> launch_arguments;
    // A store game's custom executable override ("Właściwości gry → Uruchamianie → Plik wykonywalny"),
    // by gameKey: starts this file directly instead of the store client. Row: launch-program "<key>" "<program>".
    std::map<std::string, std::wstring> launch_programs;
    // Opcje uruchamiania → Wersje, by gameKey. Rows: launch-sets "<key>" "<the original's name>" <last>, then
    // launch-set "<key>" "<name>" "<options>" "<program>" for each.
    std::map<std::string, launch_sets::Sets> game_sets;
    // Opcje uruchamiania's switches of any game, by gameKey: launch_flag bits (never 0).
    // Row: launch-flags "<key>" <bits>.
    std::map<std::string, unsigned> launch_flags;
    // Opcje uruchamiania → Skrypty of any game, by gameKey (src/platform/launch_scripts.hpp): commands
    // run before the game, after it has started and after it has exited; empty: none.
    // Row: launch-scripts "<key>" "<before>" "<started>" "<exited>" (never all three empty).
    struct LaunchScripts {
        std::wstring before, started, exited;
        bool empty() const { return before.empty() && started.empty() && exited.empty(); }
        bool operator==(const LaunchScripts&) const = default;
    };
    std::map<std::string, LaunchScripts> launch_scripts;
    // Właściwości gry → Dodatki: the graphics card's profile for the time of a game, by gameKey, and the one after
    // it (src/platform/gpu_profiles.hpp; `after` empty: what was on, or nothing). Row: gpu-profile "<key>" "<during>" "<after>".
    struct GpuProfile { std::string during, after; bool operator==(const GpuProfile&) const = default; };
    std::map<std::string, GpuProfile> gpu_profiles;
    // The drawer's Zasilanie → Tylko dla tej gry: the power mode (power_plan::key, empty: as it is) and the TDP for the
    // time of a game, by gameKey; watts 0: the firmware's own, -1: as it is. Row: game-power "<key>" "<mode>" <watts>.
    struct GamePower {
        std::string mode; int watts = -1;
        cooling::Choice fan;
        bool empty() const { return mode.empty() && watts < 0 && fan.during.empty(); }
        bool operator==(const GamePower&) const = default;
    };
    std::map<std::string, GamePower> game_power;
    // Opcje uruchamiania → Mody: the folder a game's mods go into when it is not its program's own, by
    // gameKey (src/library/game_mods.hpp). Row: mod-folder "<key>" "<folder>".
    std::map<std::string, std::wstring> mod_folders;
    // Opcje uruchamiania → NFC: physical NFC tag UID ("04:A2:...") mapped to gameKey (src/app/nfc.cpp).
    // Row: nfc-tag "<uid>" "<key>".
    std::map<std::string, std::string> nfc_tags;
    // Usuń z ostatnio granych, by gameKey: the game stays out of the recent rows until it is played
    // after this time (Steam's own play dates are never touched). Row: recent-hidden "<key>" <time>.
    std::map<std::string, uint64_t> recent_hidden;
    // Właściwości → Uruchamianie → "Pokazuj jako" (display platform override by gameKey, e.g.
    // "Switch", "N64", "PS2", "PC") for DRM-free, custom PC games and Steam shortcuts.
    // Row: display-platform "<key>" "<platform>".
    std::map<std::string, std::wstring> display_platform;
    bool operator==(const LibraryState&) const = default;
};
inline constexpr size_t max_library_state_bytes = 32u * 1024 * 1024;
// Missing file = empty state; I/O, format or size failure = nullopt. A caller
// must not replace a state it could not read with freshly collected history.
std::optional<LibraryState> loadLibraryState(const std::filesystem::path& file);
// After loadLibraryState() refused a readable file (damaged rows, a newer version): every row
// this build understands. nullopt only when the file cannot be read at all (locked, I/O).
struct SalvagedLibraryState { LibraryState state; size_t skipped_rows = 0; };
std::optional<SalvagedLibraryState> salvageLibraryState(const std::filesystem::path& file);
bool saveLibraryState(const LibraryState& state, const std::filesystem::path& file);

// Latest-wins snapshots keep file flush/rename latency off the frame loop.
// Destruction drains the last snapshot so normal shutdown preserves the view.
class LibraryStateWriter {
public:
    explicit LibraryStateWriter(std::filesystem::path file);
    ~LibraryStateWriter();
    LibraryStateWriter(const LibraryStateWriter&) = delete;
    LibraryStateWriter& operator=(const LibraryStateWriter&) = delete;
    void save(const LibraryState& state);
    // Blocks until the latest snapshot is on disk (Windows is ending the session: the process
    // may be gone as soon as the message handler returns). False after `timeout`.
    bool flush(std::chrono::milliseconds timeout);
    std::optional<bool> takeResult();
private:
    std::filesystem::path file_;
    std::mutex mutex_;
    std::condition_variable wake_, idle_;
    std::optional<LibraryState> pending_;
    std::atomic_int result_{0};
    bool stopping_ = false, busy_ = false;
    std::thread worker_;
};
