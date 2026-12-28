#pragma once
// What the counter over a game shows at each level (AppSettings::hud_level). Every place that measures, draws or
// describes it asks here, so the detailed settings (game_fps, hud_pins, fps_graph…) act at the custom level alone.
#include "user_config.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace hud {
using Level = AppSettings::HudLevel;

struct Look {
    bool measure = false;          // The game's frames are timed (the drawer's FPS tile follows it too).
    bool shown = false;            // Something may stand on the game's screen.
    std::vector<std::string> pins; // The lines: fps, cpu, gpu, ram, vram.
    bool low = false, frametime = false, spike = false, graph = false;
    bool strip = false;            // One line instead of a list.
    bool colours = false;          // Coloured labels.
    bool loads = false;            // CPU and GPU load beside their temperatures.
    bool badges = false;           // LIMIT / SMOOTH, while the limiter works.
    bool gaps = false;             // A sensor without a reading keeps its line, with a dash.
};

inline bool measured(const AppSettings& settings) {
    return settings.hud_level == Level::custom ? settings.game_fps : settings.hud_level != Level::off;
}

inline Look look(const AppSettings& settings) {
    Look one;
    one.measure = measured(settings);
    switch (settings.hud_level) {
    case Level::off: return one;
    case Level::fps: one.pins = {"fps"}; one.strip = true; break;
    case Level::compact: one.pins = {"fps", "cpu", "gpu"}; one.low = one.strip = one.badges = true; break;
    case Level::graph: one.pins = {"fps"}; one.frametime = one.spike = one.graph = one.badges = true; break;
    case Level::full:
        one.pins = {"fps", "cpu", "gpu", "ram", "vram"};
        one.low = one.frametime = one.spike = one.graph = one.loads = one.badges = true;
        break;
    case Level::custom:
        one.shown = settings.hud_enabled;
        one.pins = settings.hud_pins;
        one.low = settings.game_fps_low; one.frametime = settings.fps_frametime; one.spike = settings.fps_frametime_spike;
        one.graph = settings.fps_graph; one.strip = settings.hud_layout == 1; one.colours = settings.hud_label_colors;
        one.badges = one.gaps = true;
        return one;
    }
    one.shown = true;
    return one;
}

// A reading other than the frames': the temperatures, the memory, the loads.
inline bool sensors(const Look& look) {
    return look.loads || std::any_of(look.pins.begin(), look.pins.end(), [](const std::string& pin) { return pin != "fps"; });
}
}
