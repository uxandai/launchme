#pragma once
// The desktop window's colour theme (Ustawienia → Interfejs → Okno desktopowe → Motyw okna), dark and light: its
// surfaces, from the window's background up to popups, plus a theme-tuned corner glow and soft
// border tint so panels have depth instead of flat grey hairlines.
#include <d2d1.h>

#include <algorithm>
#include <array>
#include <cmath>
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
        {0x0E0E10, 0x131316, 0x18181C, 0x1F1F23, 0x242428, 0x2C2C30, 0xD4D4D8, 0xE4E4E8}, // 0: Grafit (truly neutral graphite: no blue hue)
        {0x080E1E, 0x0D162C, 0x121E3A, 0x182748, 0x1D2E54, 0x243864, 0x5B8EF4, 0xBBD2FA}, // 1: Granat
        {0x08130E, 0x0D1D16, 0x13271E, 0x193227, 0x1F3B2F, 0x264638, 0x4ADE80, 0xBEEAD0}, // 2: Las
        {0x15100B, 0x1F1811, 0x282017, 0x33281E, 0x3B2F23, 0x46382A, 0xF2B866, 0xF2DEC0}, // 3: Piasek
        {0x120B17, 0x1B1122, 0x24172E, 0x2E1E3A, 0x352343, 0x402B50, 0xC98AF7, 0xE2CBF8}, // 4: Śliwka
        {0x071418, 0x0C1E24, 0x122930, 0x18353E, 0x1E3F4A, 0x254C58, 0x38D9D6, 0xB8ECEB}, // 5: Morze
        {0x16090D, 0x210F15, 0x2C151D, 0x381C26, 0x41222D, 0x4D2936, 0xF26B8A, 0xF5C2CE}, // 6: Wino
        {0x0C0A1E, 0x13102D, 0x1A173B, 0x231F4C, 0x292558, 0x322D68, 0x8B7CF6, 0xCCC5FA}, // 7: Indygo
        {0x000000, 0x09090A, 0x101012, 0x171719, 0x1C1C1F, 0x232326, 0xB8B8BE, 0xDCDCE0}, // 8: Czerń (OLED)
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
// The same themes in the light interface (scheme.hpp): each one's own light palette, not its dark one turned over.
inline Surfaces makeLight(int theme) {
    const auto hex = [](uint32_t c) { return D2D1::ColorF(((c >> 16) & 255) / 255.0f, ((c >> 8) & 255) / 255.0f, (c & 255) / 255.0f, 1); };
    struct Entry { uint32_t app, side, panel, menu, card, popup, glow, border; };
    constexpr std::array<Entry, count> entries{{
        {0xF4F4F5, 0xEAEAEC, 0xF9F9FA, 0xFFFFFF, 0xFFFFFF, 0xFFFFFF, 0x71717A, 0x27272A}, // 0: Grafit
        {0xEFF4FC, 0xE1EAF8, 0xF6F9FE, 0xFFFFFF, 0xFFFFFF, 0xFFFFFF, 0x3B6FE0, 0x1E3A6E}, // 1: Granat
        {0xEFF6F1, 0xDFECE4, 0xF6FAF7, 0xFFFFFF, 0xFFFFFF, 0xFFFFFF, 0x16A34A, 0x14532D}, // 2: Las
        {0xF8F3EA, 0xEEE5D5, 0xFCF9F3, 0xFFFEFB, 0xFFFEFB, 0xFFFFFF, 0xC2853A, 0x5C4420}, // 3: Piasek
        {0xF7F1FA, 0xEBDFF3, 0xFBF8FD, 0xFFFFFF, 0xFFFFFF, 0xFFFFFF, 0x9D4EDD, 0x4A2462}, // 4: Śliwka
        {0xECF6F7, 0xDAECEE, 0xF5FAFB, 0xFFFFFF, 0xFFFFFF, 0xFFFFFF, 0x0E9AA0, 0x134E57}, // 5: Morze
        {0xFBF1F3, 0xF2DFE5, 0xFDF8F9, 0xFFFFFF, 0xFFFFFF, 0xFFFFFF, 0xD0406A, 0x6B1D33}, // 6: Wino
        {0xF2F1FC, 0xE4E1F8, 0xF8F8FE, 0xFFFFFF, 0xFFFFFF, 0xFFFFFF, 0x6455E8, 0x312A80}, // 7: Indygo
        {0xFFFFFF, 0xF4F4F5, 0xFAFAFA, 0xFFFFFF, 0xF7F7F8, 0xFFFFFF, 0x8A8A90, 0x000000}, // 8: Czerń's white
        {0xEFF1F5, 0xE4E7EE, 0xF6F7FA, 0xFFFFFF, 0xFFFFFF, 0xFFFFFF, 0x8839EF, 0x4C4F69}, // 9: Catppuccin Latte, mauve
        {0xF0F1F8, 0xE5E7F2, 0xF7F8FC, 0xFFFFFF, 0xFFFFFF, 0xFFFFFF, 0x7287FD, 0x4C4F69}, // 10: Latte, lavender
        {0xEDF1F8, 0xE0E6F0, 0xF5F8FC, 0xFFFFFF, 0xFFFFFF, 0xFFFFFF, 0x1E66F5, 0x4C4F69}, // 11: Latte, blue
        {0xE9EAEF, 0xDCDEE6, 0xF2F3F7, 0xFBFBFD, 0xFBFBFD, 0xFFFFFF, 0x2E7DE9, 0x343B58}, // 12: Tokyo Night Day
        {0xFAF4ED, 0xF0E6DD, 0xFDF8F2, 0xFFFCF8, 0xFFFCF8, 0xFFFEFB, 0xD7827E, 0x575279}, // 13: Rosé Pine Dawn
        {0xECEFF4, 0xDEE4ED, 0xF4F6F9, 0xFFFFFF, 0xFFFFFF, 0xFFFFFF, 0x5E81AC, 0x2E3440}, // 14: Nord's Snow Storm
        {0xFFFBEB, 0xF3EEDC, 0xFFFDF4, 0xFFFFFF, 0xFFFFFF, 0xFFFFFF, 0x7C4DDB, 0x36313F}, // 15: Dracula's Alucard
        {0xFBF1C7, 0xEFE0B5, 0xFDF6DA, 0xFFFBE8, 0xFFFBE8, 0xFFFDF0, 0xB57614, 0x3C3836}, // 16: Gruvbox light
    }};
    const auto& e = entries[static_cast<size_t>(std::clamp(theme, 0, count - 1))];
    return {hex(e.app), hex(e.side), hex(e.panel), hex(e.menu), hex(e.card), hex(e.popup), hex(e.glow), hex(e.border)};
}
// The window's dialogs dim what is behind them by this much (Kolekcje, Zidentyfikuj grę, Edytuj metadane...).
inline constexpr float dialog_dim = 0.62f;
// The theme in use (the renderer sets it from the settings); every desktop surface reads it.
inline Surfaces& current() { static Surfaces value = make(0); return value; }
// The theme in use as the light interface shows it, and the light colour of one of its surfaces (any alpha).
inline Surfaces& currentLight() { static Surfaces value = makeLight(0); return value; }
inline bool lightSurface(D2D1_COLOR_F& c) {
    const auto& dark = current(); const auto& light = currentLight();
    for (const auto member : {&Surfaces::app, &Surfaces::side, &Surfaces::panel, &Surfaces::menu, &Surfaces::card, &Surfaces::popup, &Surfaces::glow, &Surfaces::border}) {
        const auto& from = dark.*member;
        if (std::abs(from.r - c.r) + std::abs(from.g - c.g) + std::abs(from.b - c.b) > 0.0015f) continue;
        const auto& to = light.*member;
        c.r = to.r; c.g = to.g; c.b = to.b;
        return true;
    }
    return false;
}
}
