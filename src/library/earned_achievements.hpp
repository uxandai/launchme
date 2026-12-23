#pragma once

#include "steam_achievements.hpp"
#include "steam_stats.hpp"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace achievement_history { struct History; }

// Launchme's own lasting copy of every achievement the player earned, in any game. A store can
// forget them (Steam's file after a reinstall, a local save that was deleted, an emulator's new
// folder); the copy never does, so lists and counts only go forward. It is for showing alone:
// nothing is ever sent to a store or written into its files.
// earned-achievements.tsv in the profile's folder: "[game@account] total stamp", then a line for
// each achievement, "<unix time> <id>" (time 0: unknown). The account is a hash, never the ID.
namespace earned {
class Book {
public:
    // What the file holds joins what was learned already. Without a file yet, `seed` may tell what
    // is known from before (seedFromHistory).
    void open(const std::filesystem::path& file, const std::function<void(Book&)>& seed = {});
    bool save(); // Only when something is new; safe to call from several workers.

    // Remembers the list's earned achievements; whether any was new. `account`: whose they are
    // ("" for games whose achievements belong to nobody's account).
    bool learn(const std::string& game, std::string_view account, const SteamAchievements& list);
    bool learn(const std::string& game, std::string_view account, const std::string& id, uint64_t at);
    // Marks those the list shows as locked though they were earned (SteamAchievement::kept), and
    // corrects its counts; how many there were.
    uint32_t apply(const std::string& game, std::string_view account, SteamAchievements& list) const;
    // Counts alone, where there is no list to go through.
    void counts(const std::string& game, std::string_view account, uint32_t& unlocked, uint32_t& total) const;
    std::map<std::string, uint64_t> of(const std::string& game, std::string_view account) const;

    // The time of the stats file read last, so an unchanged one is not read again.
    uint64_t stamp(const std::string& game, std::string_view account) const;
    void stamp(const std::string& game, std::string_view account, uint64_t value);

    void show(bool on) { shown_ = on; } // Off: the stores' own state is shown; the copy still grows.
    bool shown() const { return shown_; }

private:
    struct Slot {
        std::map<std::string, uint64_t> earned; // Achievement ID → when (0 unknown).
        uint32_t total = 0;                     // The game's number of achievements when last seen.
        uint64_t stamp = 0;
    };
    bool add(Slot& slot, const std::string& id, uint64_t at);
    const Slot* find(const std::string& game, std::string_view account) const;
    void read(std::string_view text);

    mutable std::mutex mutex_;
    std::mutex writing_;
    std::map<std::string, Slot> slots_;
    std::filesystem::path file_;
    bool dirty_ = false;
    std::atomic_bool shown_{true};
};

// The running launcher's copy: the workers that read achievements and the window share it.
Book& book();

std::string steamGame(uint32_t app_id);                          // The game's key: gameKey's for a Steam game.
std::string slot(const std::string& game, std::string_view account); // "steam:620@1f3a…"; the game alone without an account.

// The first copy, from the achievement history Launchme kept before it. The history does not say
// whose they were: Steam's go to `steam_id` (0: more than one account here, so they are left out),
// those of other account stores are left out.
void seedFromHistory(Book& book, const achievement_history::History& history, uint64_t steam_id);

// readSteamStats with the copy's achievements.
SteamStats steamStats(const Book& book, const std::filesystem::path& steam_root, uint64_t steam_id, uint32_t app_id);
// Steam's own files of these games, read where they changed since the last look; whether the copy
// learned anything. Saved by the caller.
bool learnSteam(Book& book, const std::filesystem::path& steam_root, uint64_t steam_id, const std::vector<uint32_t>& apps, const std::function<bool()>& cancelled);
}
