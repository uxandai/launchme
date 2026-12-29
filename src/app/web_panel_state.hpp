#pragma once
// The browser and Discord inside Launchme (src/app/web_panel.cpp).
#include "../net/discord_page.hpp"
#include "../platform/game_overlay_monitor.hpp"
#ifdef _WIN32
#include "../ui/web_window.hpp"
#endif

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace launcher_state {
struct WebPanel {
#ifdef _WIN32
    std::unique_ptr<WebWindow> discord, browser;
#endif
    discord_page::State page;       // What Discord shows, as last read.
    uint64_t quiet_at = 0;          // Discord: when it was last seen or in a call; it ends some time after that.
    uint64_t left_at = 0;           // A window was just left: the same press of Guide does not open something else.
    uint64_t start_at = 0;          // Discord with Launchme: a moment after the start.
    std::optional<GameWindow> game; // What a window was opened over: it comes back to the front.
    std::wstring test_page;         // Tests: served for every address; without it nothing starts.
};
}
