#pragma once
// The FPS reading and the widget over a game outside Windows, where nothing of Launchme's may draw or measure in another
// program: the game itself is started with what the system offers for it. macOS: Metal's performance HUD, told by
// environment variables, which also writes every frame's time to the log once a second
// (https://developer.apple.com/documentation/xcode/monitoring-your-metal-apps-graphics-performance). Linux: MangoHud's
// Vulkan layer, which writes a line for every frame to a file of ours. Either way hidden when only the reading is wanted.
// Not for a game a store's client starts (Steam): it does not get Launchme's variables.
#include "../model/game_fps.hpp"
#include "user_config.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace game_hud {
using Variables = std::vector<std::pair<std::wstring, std::wstring>>;
struct Look {
    bool cpu_load = false, gpu_load = false;
    bool measure = false;     // Widget FPS: the reading (its tile, the Guide overlay).
    bool shown = false;       // Widget w grze.
    std::vector<std::string> pins; // fps, cpu, gpu, ram, vram.
    bool frametime = false, graph = false, strip = false, docked = false, colours = false; // docked: the strip across the whole edge.
    int size = 100;           // Percent, 50..150.
    AppSettings::HudCorner corner = AppSettings::HudCorner::top_left;
    int background = 62;      // Percent (AppSettings::hud_background).
    uint32_t text_rgb = 0;    // 0: the widget's own colours.
    int limit = 0;            // Frames a second at most (MangoHud), 0: none.
    bool smooth = true;       // The limit waits before the frame (even pace), else after it (low delay).
    bool own = false;         // The game's options already show the system's widget, with the user's own settings: it stays as it is.
};
inline bool wanted(const Look& look) { return look.measure || look.shown || look.limit > 0; }
Variables metal(const Look& look);
// `folder`: where the frames' lines go; empty: no reading.
Variables mango(const Look& look, const std::filesystem::path& folder);
// A DXMT_CONFIG value with the frame limit added (macOS, Windows games): Metal paces the frames. One that is already
// there stays, as does the rest of the value (https://github.com/3Shain/dxmt/blob/main/dxmt.conf).
std::string dxmtLimit(std::string config, int limit);
// A DXMT_CONFIG value with the frame limit added (macOS, Windows games): Metal paces the frames. One that is already
// there stays, as does the rest of the value (https://github.com/3Shain/dxmt/blob/main/dxmt.conf).
std::string dxmtLimit(std::string config, int limit);
// This system's; empty when nothing is wanted (or on Windows).
Variables variables(const Look& look);
// Linux: /tmp/launchme-frames-<user> (Steam's and umu's containers share /tmp); empty elsewhere.
std::filesystem::path framesFolder();
// Makes it, ours alone, and drops the last games' files. False: somebody else has that name.
bool prepareFrames();

// The HUD's line in macOS' log, "… name[pid:thread] … metal-HUD: first frame,missed,memory,interval,gpu,interval,gpu…".
struct MetalFrames { uint32_t pid = 0; uint64_t first = 0; std::vector<double> intervals; bool cut = false; }; // Seconds; `cut`: the log shortened the line.
std::optional<MetalFrames> metalFrames(std::string_view line);
// The frames of one process put on a time axis and into the history. `arrived`: seconds on any steady clock.
class MetalClock {
public:
    void add(game_fps::History& history, uint64_t chain, const MetalFrames& frames, double arrived);
    double now() const { return time_; } // Of the last frame, on the history's axis.
    double arrived() const { return arrived_; }
private:
    double time_ = 1, arrived_ = -1;
};
// MangoHud's file: its frames' times from the "elapsed" column (nanoseconds), or added up from "frametime".
class MangoLines {
public:
    void feed(game_fps::History& history, std::string_view text); // Any piece of the file; lines may be cut anywhere.
    void restart() { *this = {}; }
    double now() const { return time_; }
private:
    void line(game_fps::History& history, std::string_view line);
    std::string rest_;
    int elapsed_ = -1, frametime_ = -1;
    bool header_ = false;
    double time_ = 1, first_ = -1;
};
}
