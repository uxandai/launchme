#pragma once
#include "../i18n/i18n.hpp"
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace quick_menu {
// Order: Szukaj, Wszystkie gry, the plugins' pages (Sklep), Pobierania, [Zrzuty ekranu], Kontrolery, Dźwięk,
// Widgety, Ustawienia, Zasilanie. The Guide overlay (over a game) has its own, shorter bar: Start, "Przełącz grę",
// "Zamknij grę", Kontrolery, Dźwięk, Widgety, Ustawienia, Zasilanie (no search, library, store or downloads in
// front of a game).
enum class Action { search, library, store, controllers, audio, settings, power, dashboard, close_game, downloads, widgets, switch_game, screenshots };
namespace bar_item {
inline constexpr uint32_t store       = 1u << 0;
inline constexpr uint32_t downloads   = 1u << 1;
inline constexpr uint32_t screenshots = 1u << 2;
inline constexpr uint32_t controllers = 1u << 3;
inline constexpr uint32_t audio       = 1u << 4;
inline constexpr uint32_t widgets     = 1u << 5;
inline constexpr uint32_t all         = store | downloads | screenshots | controllers | audio | widgets;
}
// All store plugins (the "menu" contributions) share ONE entry, always shown when store is enabled.
inline constexpr int store_slots = 1;
inline int prefix(bool guide) { return guide ? 3 : 0; }
inline constexpr int guide_count = 8;
inline uint32_t effectiveMask(bool screenshots, uint32_t mask) {
    return screenshots ? mask : (mask & ~bar_item::screenshots);
}
inline int effectivePlugins(int plugins, uint32_t mask) { return (mask & bar_item::store) ? plugins : 0; }
inline int count(int plugins, bool guide = false, bool screenshots = true, uint32_t mask = bar_item::all) {
    if (guide) return guide_count;
    const uint32_t m = effectiveMask(screenshots, mask);
    int n = 4 + effectivePlugins(plugins, m); // search, library, settings, power + store plugins
    if (m & bar_item::downloads) ++n;
    if (m & bar_item::screenshots) ++n;
    if (m & bar_item::controllers) ++n;
    if (m & bar_item::audio) ++n;
    if (m & bar_item::widgets) ++n;
    return n;
}
inline int pluginIndex(int index, bool guide = false) { return guide ? -1 : index - 2; }
inline Action action(int index, int plugins, bool guide = false, bool screenshots = true, uint32_t mask = bar_item::all) {
    if (guide) {
        if (index == 0) return Action::dashboard;
        if (index == 1) return Action::switch_game;
        if (index == 2) return Action::close_game;
        constexpr std::array rest{Action::controllers, Action::audio, Action::widgets, Action::settings, Action::power};
        return rest[static_cast<size_t>(std::clamp(index - prefix(guide), 0, 4))];
    }
    const uint32_t m = effectiveMask(screenshots, mask);
    const int p = effectivePlugins(plugins, m);
    if (index >= 2 && index < 2 + p) return Action::store; // Generic extension glyph; label comes from its manifest.
    const int base_index = index >= 2 + p ? index - p : index;
    Action list[9]{};
    int len = 0;
    list[len++] = Action::search;
    list[len++] = Action::library;
    if (m & bar_item::downloads) list[len++] = Action::downloads;
    if (m & bar_item::screenshots) list[len++] = Action::screenshots;
    if (m & bar_item::controllers) list[len++] = Action::controllers;
    if (m & bar_item::audio) list[len++] = Action::audio;
    if (m & bar_item::widgets) list[len++] = Action::widgets;
    list[len++] = Action::settings;
    list[len++] = Action::power;
    return list[std::clamp(base_index, 0, len - 1)];
}
inline constexpr float step = 116, guide_gap = 32;
inline float center(float width, int index, int plugins, bool guide = false, bool screenshots = true, uint32_t mask = bar_item::all) {
    return width * 0.5f + (index - (count(plugins, guide, screenshots, mask) - 1) * 0.5f) * step +
        (guide ? (index < prefix(guide) ? -guide_gap * 0.5f : guide_gap * 0.5f) : 0);
}
inline float centerY(float height, float progress, bool guide) {
    const float p = std::clamp(progress, 0.0f, 1.0f);
    return height - 65 + (guide ? (1 - p * p * (3 - 2 * p)) * 72 : 0);
}
inline int hit(float width, float height, float x, float y, int plugins, bool guide, float progress = 1, bool screenshots = true, uint32_t mask = bar_item::all) {
    if (std::abs(y - centerY(height, progress, guide)) > 48) return -1;
    for (int i = 0; i < count(plugins, guide, screenshots, mask); ++i) if (std::abs(x - center(width, i, plugins, guide, screenshots, mask)) < 43) return i;
    return -1;
}
// Przełącz grę: its list rises from the button, the game in front at the bottom (row 0), the others above it.
namespace switcher {
inline constexpr float width = 460, row_height = 96, gap = 8, padding = 12, max_rows = 6;
inline int shown(int rows) { return std::min(rows, static_cast<int>(max_rows)); }
inline float left(float screen_width, float button_x) { return std::clamp(button_x - 60, 24.0f, screen_width - width - 24); }
inline float bottom(float height, float progress) { return centerY(height, progress, true) - 64; }
struct Box { float left, top, right, bottom; bool contains(float x, float y) const { return x >= left && x < right && y >= top && y < bottom; } };
inline Box panel(float screen_width, float height, float button_x, int rows, float progress = 1) {
    const float l = left(screen_width, button_x), b = bottom(height, progress);
    return {l, b - padding * 2 - shown(rows) * row_height - (shown(rows) - 1) * gap, l + width, b};
}
inline Box row(float screen_width, float height, float button_x, int index, float progress = 1) {
    const float l = left(screen_width, button_x) + padding, b = bottom(height, progress) - padding - index * (row_height + gap);
    return {l, b - row_height, l + width - padding * 2, b};
}
inline int hit(float screen_width, float height, float button_x, int rows, float x, float y, float progress = 1) {
    for (int i = 0; i < shown(rows); ++i) if (row(screen_width, height, button_x, i, progress).contains(x, y)) return i;
    return -1;
}
}
inline const wchar_t* caption(Action action) {
    switch (action) {
    case Action::search: return tr(L"Szukaj");
    case Action::library: return tr(L"Wszystkie gry");
    case Action::store: return tr(L"Sklepy");
    case Action::settings: return tr(L"Ustawienia");
    case Action::controllers: return tr(L"Kontrolery");
    case Action::dashboard: return tr(L"Start");
    case Action::close_game: return tr(L"Zamknij grę");
    case Action::switch_game: return tr(L"Przełącz grę");
    case Action::audio: return tr(L"Dźwięk");
    case Action::downloads: return tr(L"Pobierania");
    case Action::screenshots: return tr(L"Zrzuty ekranu");
    case Action::widgets: return tr(L"Widżety");
    default: return tr(L"Zasilanie");
    }
}
}
