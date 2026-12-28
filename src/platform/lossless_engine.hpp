#pragma once
// Lossless Scaling's own engine (Lossless.dll of the player's copy) without its window: frames and scaling switched on
// and changed from the panel over the game. The library runs in a small process of its own (lossless_host.hpp), so
// whatever happens in there never reaches the launcher or the game; nothing of it comes with Launchme. How it is called
// changes between its versions and a wrong call would crash it: only the versions known() has are, the others keep the
// program with its shortcut (lossless_scaling.hpp). The order of the calls follows Aster's (GPL-3.0-or-later).
// Everything here is pure: what the library is asked for, and when.
#include "lossless_profiles.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace lossless_scaling {

// ---- What it is asked for -----------------------------------------------------------------------------------
bool known(std::string_view version);                // "3.3.0.0": its ApplySettings is the one below.
const char* generatorOf(std::string_view version);   // The newest frame generation it has.

// ApplySettings, in its order. Numbers as the library has them.
struct EngineSettings {
    int mode = 0, fit = 0, type = 0, subtype = 0;
    float factor = 1.5f;
    bool resize_before = false;
    int sharpness = 5;
    bool vrs = false;
    int frames = 0, size = 0, frame_mode = 0;
    float multiplier = 2, target = 60;
    int flow = 100;
    bool clip_cursor = true, cursor_speed = false, hide_cursor = false, scale_cursor = false;
    int sync = 1, latency = 3;
    bool gsync = true, hdr = false;
    int capture = 0, queue = 1; // capture: always Windows Graphics Capture; the other two let go of the game.
    bool fps = false; // Its own counter: never, the launcher's shows both numbers (Seen::pid).
    int gpu = 0, display = 0, left = 0, top = 0, right = 0, bottom = 0;
    bool multi_display = false;
    int setup = 0;
    bool operator==(const EngineSettings&) const = default;
};
// The game's profile there (else the default one) with everything the player set in its window, and `profile` on top.
EngineSettings engineSettings(std::string_view settings_xml, const ProfileGame& game, const Profile& profile);
// One line for the process, and back; nullopt: not all of it.
std::string engineLine(const EngineSettings& settings);
std::optional<EngineSettings> parseEngineLine(std::string_view line);

// ---- When ---------------------------------------------------------------------------------------------------
struct Seen {
    enum class Process { none, starting, ready, closing } process = Process::none;
    bool failed = false;       // The last start did not work: no library, another version, not this Windows.
    int status = 0;            // What the library says: 0 off, 1 set aside (the game is not in front), 2 on, 3 about to be.
    int error = 0;
    uint32_t pid = 0;          // Its process: what it presents is what the player sees.
    uintptr_t window = 0;      // The one it was asked for.
    bool picture = false;      // Its window is over the game. It says 2 before it has captured anything.
    int from_width = 0, from_height = 0, to_width = 0, to_height = 0;
};
struct Engine { // None of these wait.
    std::function<void()> open;                                         // The process, with the library ready and idle.
    std::function<void(const EngineSettings&)> apply;                   // Taken as it comes back to the game.
    std::function<void(uintptr_t window, const EngineSettings&)> scale; // Only while it is off: asked twice, it lets go.
    std::function<void()> close;
    std::function<Seen()> seen;
    std::function<void()> below;                                        // Its picture under the launcher's own windows.
};

// Keeps one game scaled from the moment it is asked until it ends, over every trip to the panel and back.
class Session {
public:
    enum class Problem { none, not_started, not_taken };
    struct Look {
        bool alive = true;     // The game runs, or is still starting.
        uintptr_t window = 0;  // The game's, when it is the one in front; else 0.
        bool aside = false;    // The launcher's panel is over the game.
    };
    explicit Session(Engine engine = {}) : engine_(std::move(engine)) {}
    void want(const EngineSettings& settings, uint64_t delay_ms); // delay: how long the game stays in front first.
    void change(const EngineSettings& settings);
    void stop();
    void tick(const Look& look, uint64_t now);
    bool wanted() const { return wanted_; }
    bool on() const { return wanted_ && on_; }
    bool generates() const { return wanted_ && settings_.frames != 0; } // Frames of its own, not only a larger picture.
    Problem takeProblem() { return std::exchange(problem_, Problem::none); } // Why it stopped by itself.
    Seen seen() const { return engine_.seen ? engine_.seen() : Seen{}; }
private:
    void retry(uint64_t now);
    void giveUp(Problem why);
    void again(); // Closed, to be asked anew.
    Engine engine_;
    EngineSettings settings_;
    bool wanted_ = false, on_ = false, changed_ = false;
    Problem problem_ = Problem::none;
    uintptr_t window_ = 0;
    uint64_t settle_ = 0, changed_at_ = 0, front_at_ = 0, asked_at_ = 0, behind_at_ = 0, blank_at_ = 0;
    int tries_ = 0;
};

} // namespace lossless_scaling
