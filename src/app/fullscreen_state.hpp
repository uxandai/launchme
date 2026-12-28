#pragma once
// Games in true exclusive fullscreen (src/app/fullscreen.cpp): which were seen, and what was said of them in this run.
#include "../platform/fullscreen_compat.hpp"

#include <cstdint>
#include <map>
#include <set>
#include <string>

namespace launcher_state {
struct FullscreenGames {
#ifdef LAUNCHME_UI_TEST
    fullscreen_compat::Layers layers; // The tests' own: never the real registry.
#else
    fullscreen_compat::Layers layers = fullscreen_compat::windowsLayers();
#endif
    struct Seen {
        uint32_t pid = 0;
        std::wstring program;   // Its full path; empty: not to be read.
        bool exclusive = false; // Over it nothing of ours shows.
        bool changed = false;   // Its Windows setting was changed while it runs: that takes a new start.
    };
    std::map<std::string, Seen> games; // By key, as last seen in front.
    std::set<std::string> told;        // In this run ("Później" is asked again in the next one).
    std::string asked;                 // PromptKind::fullscreen: whose question it is.
};
} // namespace launcher_state
