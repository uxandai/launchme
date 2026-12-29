#pragma once
// The browser and Discord inside Launchme (src/app/web_panel.cpp).
#include "../net/discord_page.hpp"
#include "../net/discord_presence.hpp"
#include "../platform/game_overlay_monitor.hpp"
#ifdef _WIN32
#include "../ui/web_window.hpp"
#endif

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace launcher_state {
struct WebPanel {
#ifdef _WIN32
    std::unique_ptr<WebWindow> discord, browser;
#endif
    discord_page::State page;       // What Discord shows, as last read.
    std::map<std::wstring, std::shared_ptr<const std::vector<uint8_t>>> pictures; // Of its section's rows, by address; null: asked for, or there is none.
    bool docked = false;            // Discord's page is the desktop window's page now, in the library's place.
    uint64_t quiet_at = 0;          // Discord: when it was last seen or in a call; it ends some time after that.
    uint64_t left_at = 0;           // A window was just left: the same press of Guide does not open something else.
    uint64_t start_at = 0;          // Discord with Launchme: a moment after the start.
    std::optional<GameWindow> game; // What a window was opened over: it comes back to the front.
    // The game on the player's Discord profile: its connection while the setting is on, and the next look at what is played.
    std::unique_ptr<discord_presence::Presence> presence;
    std::string presence_application{discord_presence::application_id};
    std::optional<discord_presence::Activity> presence_shown;
    uint64_t presence_next = 0;
    std::wstring test_page;         // Tests: served for every address; without it nothing starts.
};
}
