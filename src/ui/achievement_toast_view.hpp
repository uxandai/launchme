#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// An achievement just unlocked in a game, over it: the picture's tile springs up at an edge of the game's screen, the
// card unrolls from it, light passes over the glass; a few seconds later it folds back into the tile and is gone.
// Everything here is only times and places, shared by the Windows card (achievement_toast_renderer.cpp, shown by
// src/app/achievement_toasts.cpp) and the macOS one (src/mac/achievement_card_mac.mm). Linux has the desktop's notification.
namespace achievement_toast {
// The card in DIPs; the window is the card with its margin all round (the shadow, the ring and the sparks need it),
// scaled to the screen (View::scale).
inline constexpr float card_width = 432, card_height = 96, margin = 28, radius = 22;
inline constexpr float icon = 64, icon_pad = (card_height - icon) / 2, icon_radius = 12;
// The lines' middles from the card's: the description keeps to the name it describes, the heading stands apart.
inline constexpr float line_heading = -25, line_name = 2, line_description = 21;
// It comes, stays, goes (milliseconds). The sound's notes fall on the tile and on the card's opening (jingles.hpp).
inline constexpr uint64_t come_ms = 900, stay_ms = 4600, go_ms = 460, whole_ms = come_ms + stay_ms + go_ms;

// Where on the screen; indexed like AppSettings::AchievementPlace.
enum class Place { bottom_right, bottom, bottom_left, top_right, top, top_left };
constexpr bool atTop(Place place) { return place >= Place::top_right; }
constexpr bool centred(Place place) { return place == Place::bottom || place == Place::top; }
constexpr bool atLeft(Place place) { return place == Place::bottom_left || place == Place::top_left; }
inline constexpr float window_width = card_width + 2 * margin, window_height = card_height + 2 * margin;
struct Point { float x, y; };
struct Box { float left, top, right, bottom; };
// The window's top left on a screen of this size, all in one unit.
constexpr Point windowAt(Place place, float width, float height, float scale) {
    const float w = window_width * scale;
    return {atLeft(place) ? 0 : centred(place) ? (width - w) / 2 : width - w, atTop(place) ? 0 : height - window_height * scale};
}

inline float part(double at, double from, double to) { return static_cast<float>(std::clamp((at - from) / (to - from), 0.0, 1.0)); }
inline float easeOut(float t) { return 1 - (1 - t) * (1 - t) * (1 - t); }
inline float easeIn(float t) { return t * t * t; }
// Past the end and back: the tile's spring.
inline float spring(float t) { constexpr float c = 1.9f; const float u = t - 1; return 1 + (c + 1) * u * u * u + c * u * u; }

// How the card stands `elapsed` ms after it was shown.
struct Pose {
    float seen = 1;     // Opacity of it all.
    float edge = 0; // DIPs still to go from the nearest edge.
    float pop = 1;      // The picture's size.
    float open = 1;     // 0 the tile alone, 1 the whole card.
    float words = 1;    // Its lines, one after another (line).
    float ring = -1;    // 0..1 a ring of light leaving the picture; < 0 none.
    float sweep = -1;   // 0..1 a band of light crossing the card; < 0 none.
    float spark = -1;   // 0..1 sparks leaving the picture (rare ones); < 0 none.
    // The heading, the name, the description: 0, 1, 2.
    float line(int index) const { return std::clamp(words * 1.5f - static_cast<float>(index) * 0.25f, 0.0f, 1.0f); }
};
// calm: Mniej ruchu, only fades. Nothing: it is over.
inline std::optional<Pose> poseAt(uint64_t elapsed, bool rare, bool calm = false) {
    if (elapsed >= whole_ms) return std::nullopt;
    const auto t = static_cast<double>(elapsed), leaves = static_cast<double>(come_ms + stay_ms);
    Pose pose;
    if (calm) { pose.seen = part(t, 0, 220) * (1 - part(t, leaves, leaves + 260)); return pose; }
    const auto during = [&](double from, double to) { return t >= from && t < to ? part(t, from, to) : -1.0f; };
    if (t < leaves) {
        pose.seen = part(t, 0, 140);
        pose.edge = 26 * (1 - easeOut(part(t, 0, 320)));
        pose.pop = 0.4f + 0.6f * spring(part(t, 0, 380));
        pose.open = easeOut(part(t, 260, 760));
        pose.words = part(t, 430, 880);
        pose.ring = during(120, 760);
        pose.sweep = during(720, 1500);
        if (rare) {
            pose.spark = during(140, 1500);
            if (pose.sweep < 0) pose.sweep = during(2900, 3800); // Gold shines again.
        }
        return pose;
    }
    pose.words = 1 - part(t, leaves, leaves + 130);
    pose.open = 1 - easeIn(part(t, leaves + 30, leaves + 300));
    pose.pop = 1 - 0.5f * easeIn(part(t, leaves + 260, leaves + 460));
    pose.seen = 1 - part(t, leaves + 290, leaves + 460);
    return pose;
}
// Whether the picture changes at this moment: a resting card is not drawn anew.
inline bool moving(uint64_t elapsed, bool rare, bool calm = false) {
    if (elapsed >= come_ms + stay_ms) return true;
    if (calm) return elapsed < 280;
    return elapsed < 1560 || (rare && elapsed >= 2880 && elapsed < 3860);
}

// The card inside its window: it unrolls away from its edge, in the middle both ways.
inline Box cardBox(Place place, const Pose& pose) {
    const float width = card_height + (card_width - card_height) * pose.open;
    const float left = atLeft(place) ? margin : centred(place) ? margin + (card_width - width) / 2 : margin + card_width - width;
    const float x = centred(place) ? 0 : atLeft(place) ? -pose.edge : pose.edge;
    const float y = !centred(place) ? 0 : atTop(place) ? -pose.edge : pose.edge;
    return {left + x, margin + y, left + x + width, margin + y + card_height};
}
inline Box iconBox(const Box& card, const Pose& pose) {
    const float x = card.left + icon_pad + icon / 2, y = card.top + card_height / 2, half = icon / 2 * std::max(0.0f, pose.pop);
    return {x - half, y - half, x + half, y + half};
}
// The rare one's sparks: four-pointed stars flying off the picture and going out.
inline constexpr int spark_count = 12;
struct Spark { float x, y, size, alpha; };
inline Spark sparkAt(int index, float t) {
    const auto n = static_cast<float>(index);
    const float turn = n * 2.399963f + 0.4f, late = std::fmod(n * 0.37f, 0.35f);
    const float life = std::clamp((t - late) / (1 - late), 0.0f, 1.0f), reach = 14 + 20 * std::fmod(n * 0.61f, 1.0f);
    const float away = 34 + reach * easeOut(life); // From the picture's rim.
    const float bright = life <= 0 ? 0 : std::min(1.0f, life * 6) * (1 - life);
    return {std::cos(turn) * away, std::sin(turn) * away * 0.92f + 7 * life * life, 3.6f + 4.0f * std::fmod(n * 0.29f, 1.0f), bright};
}

struct View {
    uint64_t id = 0;                                   // A new toast (the icon is decoded again).
    std::wstring heading;                              // "Osiągnięcie zdobyte".
    std::wstring name, description;
    std::wstring note;                                 // At the heading's end: "12 / 40", "2,1% graczy"; may be empty.
    std::shared_ptr<const std::vector<uint8_t>> icon;  // Encoded picture; empty: a cup is drawn.
    bool call = false;                                 // A call on Discord, not an achievement: its mark instead of the cup.
    bool rare = false;                                 // Global unlock share < 10%: gold, with sparks.
    Place place = Place::bottom_right;
    float scale = 1;                                   // DIPs to pixels for this screen.
    Pose pose;
    // The screen under the window, blurred and shrunk (BGRA, opaque): drawn stretched over
    // `backdrop_rect` (pixels, from the window's top left) inside the card, as frosted glass.
    std::shared_ptr<const std::vector<uint8_t>> backdrop;
    uint32_t backdrop_width = 0, backdrop_height = 0;
    float backdrop_left = 0, backdrop_top = 0, backdrop_right = 0, backdrop_bottom = 0;
};
} // namespace achievement_toast
