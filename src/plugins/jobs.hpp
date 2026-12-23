#pragma once
#include "manager.hpp"
#include "downloads.hpp"
#include "../library/emulator_saves.hpp"
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>

namespace plugins {
struct Job {
    enum class Kind { initialize, install, enable, setting, remove, search, command, widget, details, playtime, library, downloads, achievements, launch, badges } kind = Kind::initialize;
    std::string plugin, key;
    json::Value value;
    std::filesystem::path file;
    Game game;
    uint32_t epoch = 0, generation = 0;
    std::string locale = "en";
    uint64_t account = 0;
    std::optional<uint64_t> session_started, playtime_seconds;
    bool active_game = false;
    bool refresh = false;    // command: F5 or a page's periodic refresh (params.refresh).
    bool background = false; // command: the periodic refresh, which does not block other commands;
                             // achievements: the desktop pane's selection, replaced by the next one.
    // command, SDK 2: the emulated game's emulator (its title ID and the plugin's mods are read on the worker), whether it
    // runs now, and how many times the plugin has asked for requests.
    std::optional<emulator_saves::GameQuery> emulated;
    bool playing = false;
    int round = 0;
    bool management() const { return kind <= Kind::remove; }
};
struct Queue {
    std::mutex mutex;
    std::condition_variable wake;
    std::deque<Job> jobs;
};
struct Result {
    Job job;
    Snapshot snapshot;
    json::Value response;
    json::Value asked; // command: its params, kept only when the answer carries `requests`.
    enum class ModOutcome { none, done, playing, no_place, taken, failed } mod = ModOutcome::none;
    std::string error;
};
}
