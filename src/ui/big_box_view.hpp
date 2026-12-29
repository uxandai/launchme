#pragma once
// Big Box, a view of the library: the titles in a narrow column on the left, the focused game's box large beside
// them, in 3D, with what the game came on (a disc, a cartridge, a card, a diskette) next to it, then its logo,
// facts, buttons and description. The box leans to the pointer; a drag or the right stick turns it, and let go it
// settles with its front and spine to the viewer, or its back and spine. A click (R3, F2) turns it round.
// Shared by drawing (src/ui/big_box_renderer.cpp) and input (src/app/big_box.cpp).
#include "game_case_view.hpp"
#include "library_buttons.hpp"
#include "settings_view.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>

namespace big_box {
// A console's games in the box they came in; a PC game in the cardboard box PC games used to come in.
inline game_case::Kind kindOf(std::wstring_view platform, const std::filesystem::path& rom = {}) {
    auto kind = game_case::kindOf(platform, rom);
    if (kind.style == game_case::Style::plain && kind.media == game_case::Media::disc) {
        kind.package = game_case::Package::big_box;
        kind.style = game_case::Style::big_box;
    }
    return kind;
}
inline game_case::Kind kindOf(std::wstring_view platform, const std::filesystem::path& rom, library_view::Box box) { return game_case::packed(kindOf(platform, rom), box); }
inline game_case::Kind kindFor(const Game& game, library_view::Box box) {
    return kindOf(game_case::platformOf(game), game.rom, game_case::boxFor(game, box));
}
// The box's real thickness, of its height (the shelf draws plastic cases slimmer than life).
inline float thickness(const game_case::Kind& kind) {
    return (kind.package == game_case::Package::big_box ? game_case::depth(kind) : game_case::depth(kind) / 0.62f) * game_case::aspect(kind);
}

constexpr float pi = 3.14159265f;
constexpr float rest_yaw = 0.42f;                       // At rest: the front, and the spine beside it.
constexpr float turn_speed = 3.4f, tip_limit = 0.55f;   // Radians a second at full stick; how far it tips.
inline float back(float yaw) { return std::abs(std::remainder(yaw - (pi - rest_yaw), 2 * pi)); }
inline float front(float yaw) { return std::abs(std::remainder(yaw - rest_yaw, 2 * pi)); }
inline bool showsBack(float yaw) { return back(yaw) < front(yaw); }
// The nearest pose it rests in.
inline float settled(float yaw) {
    const float pose = showsBack(yaw) ? pi - rest_yaw : rest_yaw;
    return yaw - std::remainder(yaw - pose, 2 * pi);
}
// One step of a spring towards `goal`, the same at any frame rate.
inline float settle(float value, float goal, float dt, float rate = 9.0f) { return goal + (value - goal) * std::exp(-rate * dt); }

struct State {
    std::string key;                  // The game whose box it is; another one's stands as at rest.
    float yaw = rest_yaw, pitch = 0;  // Positive yaw: the spine towards the viewer; positive pitch: the top away.
    float goal = rest_yaw;
    float lean_x = 0, lean_y = 0;     // Towards the pointer, -1..1.
    float stick_x = 0, stick_y = 0;   // The right stick, its dead zone removed.
    float shown = 0;                  // Seconds this game has been looked at.
    bool asked = false;               // Its back and spine have been asked for.
    bool waiting = false;             // Not drawn yet: its scan may be a moment away.
    float seen = 1;                   // 0..1 as it comes in after that.
    int year = 0;                     // The game came out then (0 unknown): an old carton is worn more.
    bool dragging = false, moved = false;
    float drag_x = 0, drag_y = 0, drag_yaw = 0, drag_pitch = 0;
    float shownYaw() const { return yaw + lean_x * 0.24f; }
    float shownPitch() const { return pitch + lean_y * 0.13f; }
};

constexpr float scan_wait = 0.7f, scan_fade = 0.22f; // The longest it waits for its scan, and how fast it then comes, in seconds.
// How worn a carton is: a game of 1988 or older the most, one of this year hardly at all.
inline float wear(int year, int now) {
    constexpr int oldest = 1988;
    constexpr float most = 1.0f, least = 0.04f, unknown = 0.5f;
    if (year <= 0) return unknown;
    return std::lerp(least, most, std::clamp(static_cast<float>(now - year) / static_cast<float>(std::max(1, now - oldest)), 0.0f, 1.0f));
}

inline float listRight(float width) { return std::clamp(width * 0.27f, 340.0f, 470.0f); }
struct Layout {
    float width, height;
    static constexpr float top = 190, foot = 92;
    float left() const { return listRight(width) + 48; }
    float right() const { return width - 68; }
    float infoLeft() const { return left() + (right() - left()) * 0.58f; }
    float infoWidth() const { return right() - infoLeft(); }
    // The room the box turns in, what the game came on beside its foot included.
    settings_ui::Rect stage() const { return {left(), top - 30, infoLeft() - 24, height - foot + 30}; }
    // Its front, as if it faced the viewer; smaller packages stay a little smaller here too.
    // `shown`: its scan's own proportions (0: the kind's).
    settings_ui::Rect box(const game_case::Kind& kind, float shown = 0) const {
        const auto room = stage();
        const float aspect = shown > 0 ? shown : game_case::aspect(kind), size = 0.70f + 0.30f * game_case::height(kind);
        const float h = std::max(140.0f, std::min((height - foot - top) * 0.90f * size, (room.right - room.left) * 0.72f / aspect));
        const float w = h * aspect, cx = room.left + (room.right - room.left) * 0.42f, cy = (top + height - foot) * 0.5f;
        return {cx - w * 0.5f, cy - h * 0.5f, cx + w * 0.5f, cy + h * 0.5f};
    }
    settings_ui::Rect logo() const { return {infoLeft(), top, infoLeft() + std::min(infoWidth(), 460.0f), top + std::clamp(height * 0.14f, 90.0f, 130.0f)}; }
    float factsCenter() const { return logo().bottom + 30; }
    settings_ui::Rect action(int index) const {
        return library_buttons::rect(index, infoLeft(), logo().bottom + 58, infoWidth(), 260, 160, 56, 56, 12);
    }
    settings_ui::Rect description() const { return {infoLeft(), action(0).bottom + 34, right(), height - foot - 20}; }
};
inline bool over(const settings_ui::Rect& r, float x, float y) {
    const float pad = (r.bottom - r.top) * 0.07f;
    return x >= r.left - 2 * pad && x <= r.right + pad && y >= r.top - pad && y <= r.bottom + pad;
}
}
