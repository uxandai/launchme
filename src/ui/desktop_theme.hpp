#pragma once
// The desktop window's colour theme (Ustawienia → Interfejs → Okno desktopowe → Motyw okna): its
// surfaces, from the window's background up to popups, plus a theme-tuned corner glow and soft
// border tint so panels have depth instead of flat grey hairlines.
#include <d2d1.h>

#include <algorithm>
#include <array>
#include <cstdint>

namespace desktop_theme {
struct Surfaces {
    D2D1_COLOR_F app, side, panel, menu, card, popup;
    D2D1_COLOR_F glow;   // Top-left ambient corner gradient tint on desktop panels and cards.
    D2D1_COLOR_F border; // Soft theme-harmonised hairline/specular rim tint.
};
// Indexed like AppSettings::desktop_theme (desktop_themes in settings_view.hpp names them).
inline constexpr int count = 17;
inline Surfaces make(int theme) {
    const auto hex = [](uint32_t c, float a = 1.0f) {
        return D2D1::ColorF(((c >> 16) & 255) / 255.0f, ((c >> 8) & 255) / 255.0f, (c & 255) / 255.0f, a);
    };
    struct Entry {
        uint32_t app, side, panel, menu, card, popup, glow, border;
    };
    constexpr std::array<Entry, count> entries{{
        // Refined classic themes (0..8): clearer layer separation and curated top-left light tint.
        {0x0D0E12, 0x12141A, 0x171A22, 0x1E2026, 0x212530, 0x2A2C31, 0xC4CCD8, 0xD8E2F4}, // 0: Grafit (a neutral light and menus: graphite has no hue)
        {0x080E1E, 0x0D162C, 0x121E3A, 0x182748, 0x1D2E54, 0x243864, 0x5B8EF4, 0xBBD2FA}, // 1: Granat
        {0x08130E, 0x0D1D16, 0x13271E, 0x193227, 0x1F3B2F, 0x264638, 0x4ADE80, 0xBEEAD0}, // 2: Las
        {0x15100B, 0x1F1811, 0x282017, 0x33281E, 0x3B2F23, 0x46382A, 0xF2B866, 0xF2DEC0}, // 3: Piasek
        {0x120B17, 0x1B1122, 0x24172E, 0x2E1E3A, 0x352343, 0x402B50, 0xC98AF7, 0xE2CBF8}, // 4: Śliwka
        {0x071418, 0x0C1E24, 0x122930, 0x18353E, 0x1E3F4A, 0x254C58, 0x38D9D6, 0xB8ECEB}, // 5: Morze
        {0x16090D, 0x210F15, 0x2C151D, 0x381C26, 0x41222D, 0x4D2936, 0xF26B8A, 0xF5C2CE}, // 6: Wino
        {0x0C0A1E, 0x13102D, 0x1A173B, 0x231F4C, 0x292558, 0x322D68, 0x8B7CF6, 0xCCC5FA}, // 7: Indygo
        {0x000000, 0x09090C, 0x101015, 0x16161D, 0x1B1B24, 0x22222C, 0x94A3B8, 0xD0D8E4}, // 8: Czerń (OLED)
        // Catppuccin & modern editor palettes (9..16).
        {0x11111B, 0x181825, 0x1E1E2E, 0x2A2B3D, 0x313244, 0x3B3D52, 0xCBA6F7, 0xCDD6F4}, // 9: Catppuccin Mocha
        {0x181926, 0x1E2030, 0x24273A, 0x30344A, 0x363A4F, 0x41455C, 0xB7BDF8, 0xDCE3FA}, // 10: Catppuccin Macchiato
        {0x232634, 0x292C3C, 0x303446, 0x3B3F54, 0x414559, 0x4B5066, 0x8CAAEE, 0xDAE2FA}, // 11: Catppuccin Frappé
        {0x13141C, 0x1A1B26, 0x1F2335, 0x262B40, 0x2B3148, 0x333A54, 0x7AA2F7, 0xC6CEE8}, // 12: Tokyo Night
        {0x191724, 0x1F1D2E, 0x26233A, 0x2D2944, 0x322E4B, 0x3B3658, 0xEBBCBA, 0xDCC6F5}, // 13: Rosé Pine
        {0x21252E, 0x292E39, 0x2E3440, 0x363D4B, 0x3B4252, 0x434C5E, 0x88C0D0, 0xE5E9F0}, // 14: Nord
        {0x1A1B24, 0x21222C, 0x282A36, 0x313443, 0x373A4B, 0x414458, 0xBD93F9, 0xDCD8F5}, // 15: Dracula
        {0x191B1C, 0x212121, 0x282828, 0x32302F, 0x3C3836, 0x46413E, 0xFABD2F, 0xF5E8C8}, // 16: Gruvbox
    }};
    const auto& e = entries[static_cast<size_t>(std::clamp(theme, 0, count - 1))];
    return {hex(e.app), hex(e.side), hex(e.panel), hex(e.menu), hex(e.card), hex(e.popup), hex(e.glow), hex(e.border)};
}
// The window's dialogs dim what is behind them by this much (Kolekcje, Zidentyfikuj grę, Edytuj metadane...).
inline constexpr float dialog_dim = 0.62f;
// The theme in use (the renderer sets it from the settings); every desktop surface reads it.
inline Surfaces& current() { static Surfaces value = make(0); return value; }
}
