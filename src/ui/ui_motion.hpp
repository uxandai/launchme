#pragma once
// How far a moving thing gets this frame, in one place, so "Mniej ruchu" (AppSettings::less_motion) reaches all of them:
// springs (spring.hpp), panels, dialogs, hovers and scrolling then arrive at once.
#include <cmath>

namespace ui_motion {
inline bool reduced = false; // The UI thread's; Launcher::tick and the Guide overlay's tick set it from the settings.
// The share of the remaining way covered in `seconds` at `speed` (per second): never overshoots, the same at any frame rate.
inline float share(float seconds, float speed) { return reduced ? 1.0f : 1.0f - std::exp(-seconds * speed); }
// The part of a movement lasting `duration` seconds that passes in `seconds`.
inline float part(float seconds, float duration) { return reduced ? 1.0f : seconds / duration; }
}
