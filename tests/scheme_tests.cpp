// The light interface's colours (src/ui/scheme.hpp) and the light palettes of the window's themes: readable, and
// each colour still the one it was.
#include "../src/ui/desktop_theme.hpp"
#include "../src/ui/scheme.hpp"

#include <iostream>

namespace {
float contrast(D2D1_COLOR_F a, D2D1_COLOR_F b) {
    const float x = scheme::luminance(a), y = scheme::luminance(b);
    return (std::max(x, y) + 0.05f) / (std::min(x, y) + 0.05f);
}
D2D1_COLOR_F gray(float v, float a = 1) { return D2D1::ColorF(v, v, v, a); }
D2D1_COLOR_F hex(uint32_t c) { return D2D1::ColorF(((c >> 16) & 255) / 255.0f, ((c >> 8) & 255) / 255.0f, (c & 255) / 255.0f, 1); }
int fail(const char* what, int which = 0) { std::cerr << what << " (" << which << ")\n"; return 1; }
}

int main() {
    // Surfaces rise towards white, inks go down to black, never crossing back.
    for (int i = 0; i < 100; ++i) {
        const float a = scheme::gray(i / 100.0f), b = scheme::gray((i + 1) / 100.0f);
        if (i < 14 ? b < a - 0.0001f : i >= 18 && b > a + 0.0001f) return fail("The grey curve turned back", i);
    }
    if (scheme::light(gray(1, 0.25f)).a != 0.25f) return fail("The alpha changed");
    for (int theme = 0; theme < desktop_theme::count; ++theme) {
        const auto light = desktop_theme::makeLight(theme), dark = desktop_theme::make(theme);
        for (const auto& surface : {light.app, light.side, light.panel, light.menu, light.card, light.popup}) {
            if (scheme::luminance(surface) < 0.6f) return fail("A light theme's surface is dark", theme);
            if (contrast(scheme::light(gray(0.95f)), surface) < 10) return fail("Text on a light theme is weak", theme);
            if (contrast(scheme::light(gray(0.62f)), surface) < 3) return fail("Secondary text on a light theme is lost", theme);
        }
        if (scheme::luminance(dark.app) > 0.05f) return fail("A dark theme is not dark", theme);
        if (light.app.r == light.card.r && light.app.b == light.card.b) return fail("A light theme's cards do not stand out", theme);
    }
    // Accents, the brands' and the warnings keep their hue and can be read on white.
    int index = 0;
    for (const uint32_t c : {0x52B043u, 0x0070D1u, 0xE60012u, 0x34BEEDu, 0xB4BEFEu, 0xCBA6F7u, 0xFAB387u, 0x89DCEBu, 0xFF8A2Au, 0x3DDC84u, 0xF5C542u, 0xFF4F8Bu}) {
        const auto before = hex(c), after = scheme::light(before);
        if (contrast(after, gray(1)) < 3) return fail("An accent is too pale on white", index);
        const auto top = [](D2D1_COLOR_F v) { return v.r >= v.g && v.r >= v.b ? 0 : v.g >= v.b ? 1 : 2; };
        if (top(before) != top(after)) return fail("An accent changed its hue", index);
        ++index;
    }
    if (!scheme::darkInkOn(gray(0.95f)) || scheme::darkInkOn(gray(0.1f)) || scheme::darkInkOn(hex(0x0070D1))) return fail("The ink on a filled button is wrong");
    return 0;
}
