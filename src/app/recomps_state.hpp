#pragma once
// Recompy (src/app/recomps.cpp): the Stores' tab with recompiled PC ports, their installer and what is installed.
#include "../library/nxnative.hpp"
#include "../library/recomp_install.hpp"
#include "../ui/image_decoder.hpp"
#include "../ui/recomps_view.hpp"

#include <atomic>
#include <deque>
#include <memory>

namespace launcher_state {
struct RecompSession;
struct Recomps {
    // The catalogue, shared with nobody's worker: replaced whole when a newer one arrives.
    std::shared_ptr<const recomp::Catalog> catalog;
    bool loading = false, failed = false, manual = false;
    uint64_t loaded_at = 0;            // GetTickCount64 of the last answer.
    uint64_t checked_at = 0;           // Unix time the list at hand was last asked for; 0 unknown.
    recomp::Filter filter;
    uint64_t query_at = 0;             // The typed text is applied when it rests until this time.
    recomp::State installed;
    bool installed_read = false;
    // Tile and screen pictures: only what is near the screen, the least recently seen go first.
    struct Picture { ImageBytes bytes; uint64_t seen = 0; };
    std::map<std::string, Picture> pictures;
    std::set<std::string> picture_pending, picture_failed;
    float art_scroll = 0;              // Where the page stood when its pictures were last asked for.

    // One installation at a time, the rest wait.
    struct Job {
        recomp::Request request;
        std::shared_ptr<std::atomic_bool> cancel = std::make_shared<std::atomic_bool>(false);
        recomp::Progress progress;
        uint32_t number = 0;
    };
    std::optional<Job> job;
    std::deque<Job> queue;
    uint32_t next_number = 0;
    std::map<std::string, recomp::Outcome> last; // How each game's last installation ended, until its next.

    // The screen of one game (Modal::recomp).
    recomps_ui::State ui;
    std::optional<recomp::Manifest> manifest;
    std::map<std::string, std::filesystem::path> given;
    std::map<std::string, recomp::Checked> checked;
    std::set<std::string> checking, options;
    std::shared_ptr<std::atomic_bool> check_cancel;
    uint32_t check_number = 0;
    bool confirm = false;              // "Odinstalować?" is asked.

    // The "Switch" tab (src/app/nxnative.cpp; macOS): its own list and filter. Its games are installed,
    // queued and shown with everything above.
    struct Switch {
        std::shared_ptr<const recomp::Catalog> catalog;
        bool loading = false, failed = false, manual = false;
        uint64_t loaded_at = 0;
        recomp::Filter filter;
        nxnative::Machine machine;     // What this Mac has for a build.
        std::map<std::string, nxnative::Owned> owned; // What the player's own folder has (State::switch_folder).
        bool scanning = false, scanned = false, art_loading = false;
        std::vector<nxnative::Setting> settings;      // The open game's, on its settings card.
        bool settings_changed = false;
    } nx;

    // Active Recomp Achievements sessions (src/app/recomp_achievements.cpp): game key → RL_SESSION + ReXGlue watcher.
    std::map<std::string, std::shared_ptr<RecompSession>> sessions;
    uint64_t session_generation = 0;
};
}
