#pragma once
// The people who use this Launchme, in Launcher (src/app/profiles.cpp, profiles_sign_in.cpp).
#include "../library/collections.hpp"
#include "../platform/profiles.hpp"

#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace launcher_state {
struct ProfilesState {
    profiles::Store store = profiles::initial();
    std::string current = "owner"; // Whose data this process runs on; it never changes while it runs.
    bool damaged = false;          // profiles.json could not be read: only the owner is there, and it is not written over.

    bool owners_unreadable = false; // A child's start could not read which games are hidden.
    std::vector<std::pair<std::string, SteamCollection>> allowed; // A child's collections, found at each buildShelves().
    bool settings_open = false;     // An administrator's PIN opened Settings, until they close.
    bool leave_approved = false;

    // A child's day (play-today.txt in their folder): counted while a game runs, whatever store it is from.
    profiles::Today today;
    double unsaved_seconds = 0;
    int warned = -1; // The last notice of the day: 10, 2 or 0 minutes.

    // "Kto gra?" over everything (src/ui/profiles_view.hpp).
    struct SignIn {
        bool open = false;
        bool start = false;    // Before anybody came in: opaque, cannot be closed, and nothing else may be done.
        bool pin = false;      // The chosen person's PIN is being typed.
        bool leaving = false;  // Somebody was let in: the process restarts on their data.
        int selected = 0, hover = -1, key = 0, hover_key = -1;
        bool on_power = false, hover_power = false; // "Zasilanie" in the corner.
        std::string typed;
        std::wstring message;
        std::function<void()> approved; // An administrator's PIN is asked for this instead of a person.
        float alpha = 0, time = 0;
        int pressed_key = -1;
        float key_flash = 0;
        float ring_x = 0, ring_y = 0;
        bool ring_valid = false, ring_pin = false;
        std::vector<float> person_focus;
        float wrong = -1;       // Seconds since a wrong PIN: its dots shake, red, and go.
        int wrong_dots = 0;
        std::wstring refused;   // What was said then: that message is red, others are not.
        // Each person's own wallpaper (their settings): the pointed one's is behind them. One at a time: it goes
        // dark, then the next one comes up.
        struct Backdrop { bool video = false; std::filesystem::path file; uint32_t accent = 0; float focus_x = 0.5f, focus_y = 0.5f; };
        std::vector<Backdrop> backdrops;
        int backdrop = -1;       // Whose is shown.
        float backdrop_mix = 0;
    } sign_in;
    // Without a wallpaper the background of the game last played is behind a person: which one is kept beside
    // their data (Launcher::rememberSignInArt), looked at again after the library changed.
    bool art_due = false;
    uint64_t art_next = 0;
};
} // namespace launcher_state
