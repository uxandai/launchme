#pragma once
#include <cstdint>
#include <memory>
#include <atomic>
#include <string>

// Steam's "Uruchamianie…" ("Launching…") window: when a game starts, steamwebhelper shows a small caption window
// (class SDL_app, about 600 x 286) for about three seconds, a moment before the game's own window. This finds it
// and hides it after launchme starts a Steam game, only if the caption identifies the progress window.
namespace steam_launch_window {

struct Candidate {
    std::wstring window_class;
    std::wstring image;      // The owning process's file name, e.g. "steamwebhelper.exe".
    int width = 0, height = 0; // In 96-dpi units (the window's pixels scaled by its DPI): 600 x 286 at any scaling.
    bool visible = true, caption = true; // WS_VISIBLE; WS_CAPTION (the dialog has a title bar).
    std::wstring title;
};

// Steam also uses SDL_app for interactive dialogs. Leave ambiguous windows visible.
bool isLaunchDialog(const Candidate& window);

// Hides at most one matching window. Windows only (elsewhere 0).
int hideNow();

// Watches until the first match, timeout or shutdown.
void watch(uint32_t milliseconds, std::shared_ptr<std::atomic<bool>> alive);

}
