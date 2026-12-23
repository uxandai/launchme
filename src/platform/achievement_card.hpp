#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

// An achievement over a game where Launchme has no overlay window of its own (Windows has: ui/overlay_window.hpp).
// macOS: a small panel over whatever is in front, full screen too. Linux: the desktop's notifications; without a
// service for them (gamescope alone) nothing is shown.
namespace achievement_card {
struct Card {
    std::wstring heading, name, description;
    std::wstring note;      // Beside the heading: "12 / 40"; may be empty.
    std::shared_ptr<const std::vector<uint8_t>> icon; // Encoded picture; empty: a star.
    bool rare = false;
    int place = 0;          // achievement_toast::Place.
    uint32_t accent = 0;    // 0xRRGGBB.
    bool calm = false;      // Mniej ruchu: it only fades.
    bool square = false;    // Square corners, as the interface has them.
    std::function<void()> shown = {}; // macOS: as it comes up.
};
// macOS: on the main thread; one after another. Linux: on a worker, waits for the service's answer.
bool show(const Card& card);
}
