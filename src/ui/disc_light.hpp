#pragma once
// What light does on a disc: a pixel shader's work, done on the processor into a small picture, so that the disc is
// the same through Direct2D, Impeller and Metal. A disc is a diffraction grating of circular grooves: a groove
// sends light back only across itself, which makes the two opposite fans, and splits it by wavelength, which makes
// their colours (Jos Stam, "Diffraction Shaders", 1999). Both follow from the angle between the light, the disc and
// the eye alone. The grooves are circles: turning the disc changes nothing, tilting it changes everything.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace disc_light {
struct Vec { float x = 0, y = 0, z = 0; };
inline float dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec unit(Vec v) {
    const float length = std::sqrt(std::max(1e-9f, dot(v, v)));
    return {v.x / length, v.y / length, v.z / length};
}
struct Rgb { float r = 0, g = 0, b = 0; };
// A wavelength in nanometres as the eye sees it, near enough: three bumps.
inline Rgb seen(float nm) {
    const auto bump = [&](float centre, float width) { const float d = (nm - centre) / width; return std::max(0.0f, 1 - d * d); };
    return {bump(610, 75) + 0.30f * bump(425, 35), bump(540, 68), bump(460, 58)};
}

// The bare side, opaque, and the lacquer over a print, light only (premultiplied). Both side * side BGRA pixels over
// the disc's square; the disc itself is cut out when they are drawn.
struct Sheet { std::vector<uint8_t> bare, gloss; };

// `tilt`: how far the disc leans, -1..1 each way; positive x lowers its right edge away from the eye.
inline void bake(Sheet& sheet, int side, float tilt_x, float tilt_y) {
    const auto count = static_cast<size_t>(side) * static_cast<size_t>(side) * 4;
    sheet.bare.resize(count); sheet.gloss.resize(count);
    const Vec normal = unit({tilt_x * 0.34f, tilt_y * 0.34f, 1});
    constexpr Vec eye{0, 0, 3.4f}, lamp{-1.5f, -2.3f, 2.7f}; // Above the left shoulder.
    constexpr float groove = 1600; // nm between a CD's grooves.
    const auto byte = [](float value) { return static_cast<uint8_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255)); };
    for (int row = 0; row < side; ++row) for (int column = 0; column < side; ++column) {
        const float x = (static_cast<float>(column) + 0.5f) / static_cast<float>(side) * 2 - 1, y = (static_cast<float>(row) + 0.5f) / static_cast<float>(side) * 2 - 1;
        const float distance = std::max(0.02f, std::sqrt(x * x + y * y)), c = x / distance, s = y / distance;
        const float z = -(normal.x * x + normal.y * y) / normal.z;
        const Vec at{x, y, z};
        // Across the groove and along it, on the leaning disc.
        const Vec across = unit({c, s, z / distance}), along = unit({-s, c, (normal.x * s - normal.y * c) / normal.z});
        const Vec light = unit({lamp.x - at.x, lamp.y - at.y, lamp.z - at.z}), view = unit({eye.x - at.x, eye.y - at.y, eye.z - at.z});
        const Vec both{light.x + view.x, light.y + view.y, light.z + view.z};
        const float u = std::abs(dot(both, across)), v = dot(both, along);
        // Constructive where groove * u is a whole number of wavelengths; every order adds its colour, fainter.
        Rgb split;
        for (int order = 1; order <= 5; ++order) {
            const auto part = seen(groove * u / static_cast<float>(order));
            const float share = 1.0f / (0.6f + 0.4f * static_cast<float>(order));
            split.r += part.r * share; split.g += part.g * share; split.b += part.b * share;
        }
        const float fan = std::exp(-v * v / 0.055f), halo = std::exp(-v * v / 0.42f);
        // The plain mirror under the grooves: a soft window of light where the disc faces halfway to the lamp.
        const float facing = std::max(0.0f, dot(unit(both), normal));
        const float glare = std::pow(facing, 150.0f), sky = 0.5f + 0.5f * (normal.x * -0.45f + normal.y * -0.9f) - 0.10f * y;
        const float metal = 0.60f + 0.20f * sky + 0.10f * halo;
        const auto mixed = [&](float base, float colour) { return base * (1 - 0.30f * fan) + colour * (0.62f * fan + 0.13f * halo) + 0.34f * glare; };
        const size_t i = (static_cast<size_t>(row) * static_cast<size_t>(side) + static_cast<size_t>(column)) * 4;
        sheet.bare[i] = byte(mixed(metal * 1.04f, split.b)); sheet.bare[i + 1] = byte(mixed(metal * 1.01f, split.g));
        sheet.bare[i + 2] = byte(mixed(metal, split.r)); sheet.bare[i + 3] = 255;
        // Lacquer: a narrow white streak along the fans, the lamp's soft spot, a breath of colour.
        const float streak = 0.16f * std::exp(-v * v / 0.03f) + 0.30f * glare + 0.05f * halo, tint = 0.07f * fan;
        const float red = streak + tint * split.r, green = streak + tint * split.g, blue = streak + tint * split.b;
        sheet.gloss[i] = byte(blue); sheet.gloss[i + 1] = byte(green); sheet.gloss[i + 2] = byte(red);
        sheet.gloss[i + 3] = byte(std::max({red, green, blue}));
    }
}
}
