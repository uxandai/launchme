#pragma once

#include <algorithm>
#include <cmath>

// How launchme leaves (AppSettings::ExitStyle, src/ui/exit_renderer.cpp): the numbers each effect follows,
// all of them for one second, t = 0..1.
namespace exit_effects {

inline float ease(float value) { const float t = std::clamp(value, 0.0f, 1.0f); return t * t * (3 - 2 * t); }

// Rozmazanie: the picture is wiped down as wet paint, each column a little earlier or later.
struct Smear { float front, pull, fade; }; // Where the wipe is (0 top, 1 bottom), how far the rest has slipped, how much is left.
inline float grain(float x) { // 0..1, smooth, the same every time.
    return 0.5f + 0.22f * std::sin(x * 9.1f + 1.3f) + 0.16f * std::sin(x * 23.7f + 4.1f) + 0.12f * std::sin(x * 57.3f + 0.6f);
}
inline Smear smear(float x, float t) {
    const float g = grain(x), late = g * 0.26f;
    const float go = std::clamp((t - late * 0.55f) / 0.74f, 0.0f, 1.0f);
    return {-0.06f + 1.14f * go * go * (1.6f - 0.6f * go), 0.16f * ease(t * 1.4f) * (0.35f + g), 1 - ease((t - 0.56f) / 0.40f)};
}

// Telewizor: the picture closes to a bright line, the line to a dot, the dot goes out.
struct Tube { float width, height, white, alpha; };
inline Tube tube(float t) {
    const float close = std::pow(std::clamp(t / 0.34f, 0.0f, 1.0f), 2.2f), draw = ease((t - 0.36f) / 0.26f);
    return {std::lerp(1.0f, 0.004f, draw), std::lerp(1.0f, 0.004f, close), ease((t - 0.10f) / 0.24f), 1 - ease((t - 0.66f) / 0.24f)};
}

// Kafle: the picture breaks into tiles that shrink away in a wave from the top left corner.
inline constexpr int tile_columns = 24, tile_rows = 14;
inline float tileLeft(int column, int row, float t) { // 1 whole, 0 gone.
    const float place = (static_cast<float>(column) / tile_columns + static_cast<float>(row) / tile_rows) * 0.5f;
    const float jitter = 0.07f * std::sin(static_cast<float>(column * 7 + row * 13));
    return 1 - ease((t - 0.50f * place - 0.04f - jitter * 0.5f) / 0.36f);
}

} // namespace exit_effects
