// Big Box (src/ui/big_box_view.hpp), the library's view with the focused game's box in 3D: the pointer it leans to,
// the drag and the right stick that turn it, and what is asked for once a game is looked at (its back and spine,
// src/app/game_manual.cpp).
#include "launcher.hpp"
#include "../ui/showcase_layout.hpp"

#include <algorithm>
#include <cmath>

bool Launcher::libraryBigBox() const { return libraryView() == library_view::View::big_box; }

game_case::Kind Launcher::bigBoxKind() const {
    if (selected_ >= cards_.size()) return {};
    const auto& game = cards_[selected_].game;
    return big_box::kindFor(game, showcaseActive() ? library_view::Box::automatic : library_view::boxOf(libraryPresentation()));
}

bool Launcher::boxShown() const { return showcaseActive() || (screen_ == ScreenMode::library && big_box::shown(libraryPresentation())); }

settings_ui::Rect Launcher::boxPlace() const {
    const auto view = renderer_.viewport();
    if (showcaseActive()) return showcase_layout::Layout{view.width, view.height, settings_.showcase_across}.focused(bigBoxKind(), !showcaseConsole().empty());
    return big_box::place(libraryPresentation(), view.width, view.height, settings_.album_slanted, bigBoxKind());
}

// Discs are wanted: Coverflow's, and the one beside Big Box's box.
bool Launcher::discArt() const {
    return libraryCoverflow() || ((libraryBigBox() || showcaseActive()) && game_case::bareDisc(bigBoxKind()));
}

// The box is on screen with nothing over it.
bool Launcher::bigBoxReachable() const {
    return boxShown() && selected_ < cards_.size() && (isGame(cards_[selected_].game) || showcaseConsoleTurns()) &&
           topModal() == Modal::none && !library_controls_.open() && !menu_open_ && !friends_open_ && !quick_open_ && !category_menu_open_ && !pending_launch_;
}

bool Launcher::bigBoxOver(float x, float y) const {
    return bigBoxReachable() && big_box::over(boxPlace(), x, y);
}

bool Launcher::tickBigBox(float dt) {
    auto& box = big_box_;
    if (!boxShown() || selected_ >= cards_.size()) {
        if (!box.key.empty()) box = {};
        return false;
    }
    const auto& game = cards_[selected_].game;
    if (const auto key = gameKey(game); key != box.key) {
        box = {};
        box.key = key;
        if (settings_.screen_transitions) box.yaw = big_box::rest_yaw - 0.75f; // It comes round to its place.
        // With its scan at once, rather than its poster first and the scan over it.
        box.waiting = isGame(game) && case_scans_done_ != key && boxScansWanted(game);
        if (box.waiting) box.seen = 0;
        box.medium = 0;
    }
    box.shown += dt;
    if (box.waiting && (box.shown >= big_box::scan_wait || (case_scans_done_ == box.key && !renderer_.caseScansDecoding(box.key)))) box.waiting = false;
    const float seen = box.seen;
    const float medium = box.medium;
    if (!box.waiting && box.seen < 1) box.seen = settings_.screen_transitions ? std::min(1.0f, box.seen + dt / big_box::scan_fade) : 1.0f;
    // Its medium after it: two half-seen pictures would show through one another.
    if (box.waiting || box.seen < 1 || detail_ < big_box::solid) box.medium = 0;
    else box.medium = settings_.screen_transitions ? std::min(1.0f, box.medium + dt / big_box::medium_fade) : 1.0f;
    requestConsoleModel();
    if (!box.asked && isGame(game) && (box.shown > 0.075f || caseArtReady(game))) { box.asked = true; requestCaseExtras(game); }
    const bool reachable = bigBoxReachable();
    if (!reachable) { box.stick_x = box.stick_y = 0; if (box.dragging) bigBoxRelease(); }
    const auto before = box;
    if (box.stick_x != 0 || box.stick_y != 0) {
        box.yaw += box.stick_x * big_box::turn_speed * dt;
        box.pitch = std::clamp(box.pitch + box.stick_y * big_box::turn_speed * 0.6f * dt, -big_box::tip_limit, big_box::tip_limit);
        box.goal = big_box::settled(box.yaw);
    } else if (!box.dragging && !box.waiting) {
        box.yaw = big_box::settle(box.yaw, box.goal, dt, 7);
        box.pitch = big_box::settle(box.pitch, 0, dt);
        if (std::abs(box.yaw - box.goal) < 0.0006f) box.yaw = box.goal;
        if (std::abs(box.pitch) < 0.0006f) box.pitch = 0;
        // Whole turns are the same pose: kept small.
        if (const float turns = std::trunc(box.goal / (2 * big_box::pi)) * 2 * big_box::pi; turns != 0 && box.yaw == box.goal) { box.yaw -= turns; box.goal -= turns; }
    }
    // It leans to the pointer over it.
    float to_x = 0, to_y = 0;
    if (reachable && !box.dragging && pointer_last_x_ >= 0 && !pointer_hidden_) {
        const auto view = renderer_.viewport();
        const float x = pointer_last_x_ / view.scale, y = pointer_last_y_ / view.scale;
        if (bigBoxOver(x, y)) {
            const auto r = boxPlace();
            to_x = std::clamp((x - (r.left + r.right) * 0.5f) / (r.right - r.left) * 2, -1.0f, 1.0f);
            to_y = std::clamp(((r.top + r.bottom) * 0.5f - y) / (r.bottom - r.top) * 2, -1.0f, 1.0f);
        }
    }
    box.lean_x = big_box::settle(box.lean_x, to_x, dt, 7); box.lean_y = big_box::settle(box.lean_y, to_y, dt, 7);
    if (std::abs(box.lean_x - to_x) < 0.002f) box.lean_x = to_x;
    if (std::abs(box.lean_y - to_y) < 0.002f) box.lean_y = to_y;
    return box.waiting || box.seen != seen || box.medium != medium || box.yaw != before.yaw || box.pitch != before.pitch || box.lean_x != before.lean_x || box.lean_y != before.lean_y;
}

void Launcher::bigBoxStick(int16_t x, int16_t y) {
    // A dead zone (XInput's right stick's), the rest rescaled to the full range.
    const auto axis = [](int16_t raw) {
        constexpr float dead = 8689.0f / 32767.0f;
        const float value = std::clamp(raw / 32767.0f, -1.0f, 1.0f);
        return std::abs(value) < dead ? 0.0f : std::copysign((std::abs(value) - dead) / (1 - dead), value);
    };
    auto& box = big_box_;
    const float sx = bigBoxReachable() ? axis(x) : 0.0f, sy = bigBoxReachable() ? axis(y) : 0.0f;
    if (sx == box.stick_x && sy == box.stick_y) return;
    box.stick_x = sx; box.stick_y = sy;
    if (sx != 0 || sy != 0) { noteUserInput(); InvalidateRect(hwnd_, nullptr, FALSE); }
}

// Half a turn: its back, or its front again.
void Launcher::bigBoxTurn() {
    if (!bigBoxReachable()) return;
    auto& box = big_box_;
    box.goal = big_box::settled(big_box::settled(box.goal) + big_box::pi);
    if (box.goal < box.yaw) box.goal += 2 * big_box::pi; // Always on the same way round.
    if (!settings_.screen_transitions) box.yaw = box.goal;
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool Launcher::bigBoxPress(float x, float y) {
    if (!bigBoxOver(x, y)) return false;
    auto& box = big_box_;
    box.dragging = true; box.moved = false;
    box.drag_x = x; box.drag_y = y; box.drag_yaw = box.yaw; box.drag_pitch = box.pitch;
    SetCapture(hwnd_);
    return true;
}

void Launcher::bigBoxDrag(float x, float y) {
    auto& box = big_box_;
    // A drag right across the box turns it about half way round; up tips its top away.
    const auto r = boxPlace();
    const float h = std::max(1.0f, r.bottom - r.top);
    if (std::abs(x - box.drag_x) + std::abs(y - box.drag_y) > 6) box.moved = true;
    if (!box.moved) return;
    box.yaw = box.drag_yaw + (x - box.drag_x) / h * 2.6f;
    box.pitch = std::clamp(box.drag_pitch - (y - box.drag_y) / h * 1.6f, -big_box::tip_limit, big_box::tip_limit);
    box.goal = big_box::settled(box.yaw);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::bigBoxRelease(bool cancelled) {
    auto& box = big_box_;
    if (!box.dragging) return;
    box.dragging = false;
    if (GetCapture() == hwnd_) ReleaseCapture();
    if (!box.moved && !cancelled) bigBoxTurn(); // A click.
    InvalidateRect(hwnd_, nullptr, FALSE);
}
