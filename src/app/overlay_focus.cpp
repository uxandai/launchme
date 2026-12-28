// The in-game overlay over a game that minimizes itself as soon as it loses the focus, also in "windowed fullscreen" (art
// of rally, among other Unity games): the overlay took it, the game was gone and the launcher stood behind the panel.
// Seen once, the game is brought back and the overlay stays over it without the focus, then and every time after. The game
// is held meanwhile (game_pause.hpp), as it would go on reading the pad, and the keyboard is taken on its way
// (overlay_keys.hpp).
#include "launcher.hpp"

namespace {
constexpr uint64_t seen_ms = 3000;   // Minimized this soon after the overlay opened: by its opening.
constexpr uint64_t return_ms = 700;  // The game drawn again before it is held, or a black screen would stay.
}

void Launcher::overlayWithoutFocus(const GameWindow& target) {
    overlay_quiet_ = true;
    game_overlay_->keepsFocus(true);
    if (!overlay_backend_.keys) return;
    const auto key = settings_.overlay_key;
    using Key = AppSettings::OverlayKey;
    overlay_keyboard::Chord chord; // As overlayChord has them; those with Ctrl are never taken.
    if (key == Key::shift_tab) chord = {true, false, VK_TAB};
    else if (key == Key::shift_f1) chord = {true, false, VK_F1};
    overlay_keys_.reset(); // The last one first: there is one keyboard.
    overlay_keys_ = overlay_backend_.keys(game_overlay_->handle(), target.window, chord);
}

// Each frame of the overlay.
void Launcher::overlayKeepGame(uint64_t now) {
    if (overlay_pause_at_ && now >= overlay_pause_at_ && !overlay_closing_) {
        overlay_pause_at_ = 0;
        pauseUnderOverlay(*overlay_target_);
    }
    if (overlay_quiet_ || overlay_closing_ || now - overlay_opened_at_ > seen_ms || !overlay_backend_.minimized || !overlay_backend_.minimized(*overlay_target_)) return;
    const auto target = *overlay_target_;
    diagnostics::log("info", L"Minimizes itself without the focus: " + libraryGameName(target.key));
    if (settings_.overlay_keeps_focus.insert(target.key).second) settingsChanged();
    overlay_pause_.reset();
    overlayWithoutFocus(target);
    overlay_opened_at_ = now; // Its return may change the display's mode as well.
    overlay_backend_.focus(target.window);
    overlay_pause_at_ = now + return_ms;
}

// The button that closed the overlay is still down: the game, in front all the time, would take it for its own.
bool Launcher::overlayWaitsForPad(uint64_t now) const { return overlay_quiet_ && controller_buttons_ && now < overlay_close_by_; }

void Launcher::overlayFocusOver() {
    overlay_quiet_ = false;
    overlay_pause_at_ = 0;
    if (game_overlay_) game_overlay_->keepsFocus(false);
    if (overlay_keys_) overlay_keys_->close(); // It goes once the last key it took is up (pollGameOverlay).
}
