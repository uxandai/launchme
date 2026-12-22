#pragma once
// The interface's light mode (Ustawienia → Interfejs → Kolory). Every screen names its colours once, for the
// dark interface: "text 0.95", "a veil of white at 5%". This turns them into the light one's on their way to
// the screen (Renderer::brush, Renderer::createStops), so no screen keeps two sets of colours:
//   - backgrounds and panels become light, a raised panel (a card, a menu) the lightest,
//   - text, icons and veils of white become dark,
//   - a colour with a hue (an accent, green, a warning) keeps it, only deep enough to read on white.
// Pictures and what lies on them, objects (boxes, discs, controllers, cards) and shadows keep their own
// colours: they are drawn under Renderer::OwnColours.
#include <d2d1.h>
#include <d2d1helper.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace scheme {

// Lightness of a grey in the light interface. Dark's surfaces (up to 0.17: background, panel, card) rise from
// a pale grey to white, as they rise from black there; above them the scale turns over: ink on that white.
inline float gray(float value) {
    struct Point { float dark, light; };
    constexpr std::array<Point, 12> curve{{{0.00f, 0.935f}, {0.03f, 0.945f}, {0.06f, 0.955f}, {0.10f, 0.975f}, {0.145f, 1.0f}, {0.18f, 1.0f},
                                           {0.30f, 0.82f}, {0.45f, 0.60f}, {0.62f, 0.43f}, {0.76f, 0.31f}, {0.95f, 0.11f}, {1.00f, 0.06f}}};
    value = std::clamp(value, 0.0f, 1.0f);
    for (size_t i = 1; i < curve.size(); ++i)
        if (value <= curve[i].dark)
            return curve[i - 1].light + (curve[i].light - curve[i - 1].light) * (value - curve[i - 1].dark) / (curve[i].dark - curve[i - 1].dark);
    return curve.back().light;
}

// WCAG relative luminance of an sRGB colour.
inline float luminance(D2D1_COLOR_F c) {
    const auto linear = [](float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
    return 0.2126f * linear(c.r) + 0.7152f * linear(c.g) + 0.0722f * linear(c.b);
}

// A colour of the dark interface as the light one shows it; its alpha stays.
inline D2D1_COLOR_F light(D2D1_COLOR_F c) {
    const float high = std::max({c.r, c.g, c.b}), low = std::min({c.r, c.g, c.b});
    const float middle = (high + low) * 0.5f, chroma = high - low;
    const float t = std::clamp((chroma - 0.10f) / 0.18f, 0.0f, 1.0f), hue = t * t * (3 - 2 * t);
    // A deep colour is a plate under light text there: a pale one under dark text here. The rest reads on white.
    const float plate = std::clamp((0.30f - middle) / 0.12f, 0.0f, 1.0f);
    const float coloured = std::min(middle, 0.40f) + (0.90f - std::min(middle, 0.40f)) * plate;
    const float target = gray(middle) + (coloured - gray(middle)) * hue;
    // The hue's distance from the grey stays, as much of it as fits between black and white.
    const float room = chroma > 0.001f ? std::min({1.0f, (1 - target) / (high - middle), target / (middle - low)}) : 0.0f;
    const auto channel = [&](float v) { return std::clamp(target + (v - middle) * room, 0.0f, 1.0f); };
    auto result = D2D1::ColorF(channel(c.r), channel(c.g), channel(c.b), c.a);
    // Greens and yellows look lighter than their numbers: as deep as they need to be for 3:1 on white.
    if (const float seen = luminance(result), most = 0.29f; plate < 1 && hue > 0 && seen > most) {
        const float deeper = 1 + (std::pow(most / seen, 1 / 2.2f) - 1) * hue * (1 - plate);
        result.r *= deeper; result.g *= deeper; result.b *= deeper;
    }
    return result;
}

// Dark ink reads better than light ink on this (opaque) colour: the larger WCAG contrast ratio wins.
inline bool darkInkOn(D2D1_COLOR_F c) {
    constexpr float dark = 0.0040f, bright = 0.9387f; // The luminance of the two inks (grey 0.05 and 0.97).
    const float l = luminance(c);
    return (l + 0.05f) / (dark + 0.05f) >= (bright + 0.05f) / (l + 0.05f);
}

} // namespace scheme
