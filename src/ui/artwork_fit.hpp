#pragma once
#include <algorithm>

// How a game's background meets a screen of another shape (Ustawienia → Interfejs → Tło i szkło → Tła gier).
namespace artwork_fit {
inline constexpr float store_picture = 3840.0f / 1240.0f; // The wide background Steam and SteamGridDB keep.
// Filling the screen cuts at most a third of the picture off. Shapes are width / height.
inline bool fills(float picture, float screen) { return std::min(picture, screen) >= std::max(picture, screen) * 0.67f; }
}
