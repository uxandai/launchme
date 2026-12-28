#pragma once
#include "../i18n/i18n.hpp"
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace quick_menu {
// Order: Szukaj, Wszystkie gry, the plugins' pages (Sklep), Pobierania, [Zrzuty ekranu], Kontrolery, Dźwięk,
// Muzyka, Znajomi, Widgety, Ustawienia, Zasilanie. The Guide overlay (over a game) has its own, shorter bar: Gra, "Przełącz grę",
// "Zamknij grę", Start, Kontrolery, Dźwięk, Widgety, Ustawienia, Zasilanie (no search, library, store or downloads in
// front of a game).
enum class Action { search, library, store, controllers, audio, settings, power, dashboard, close_game, downloads, widgets, switch_game, screenshots, music, friends, more, less, game };
namespace bar_item {
inline constexpr uint32_t store       = 1u << 0;
inline constexpr uint32_t downloads   = 1u << 1;
inline constexpr uint32_t screenshots = 1u << 2;
inline constexpr uint32_t controllers = 1u << 3;
inline constexpr uint32_t audio       = 1u << 4;
inline constexpr uint32_t widgets     = 1u << 5;
inline constexpr uint32_t music       = 1u << 6;
inline constexpr uint32_t friends     = 1u << 7;
// Not items: `fold` puts what does not fit in six under Więcej, `rest` shows those instead (Wstecz first).
inline constexpr uint32_t fold        = 1u << 8;
inline constexpr uint32_t rest        = 1u << 9;
inline constexpr uint32_t all         = store | downloads | screenshots | controllers | audio | widgets | music | friends;
}
// All store plugins (the "menu" contributions) share ONE entry, always shown when store is enabled.
inline constexpr int store_slots = 1;
inline int prefix(bool guide) { return guide ? 3 : 0; }
inline constexpr int guide_count = 9;
inline uint32_t effectiveMask(bool screenshots, uint32_t mask) {
    return screenshots ? mask : (mask & ~bar_item::screenshots);
}
inline int effectivePlugins(int plugins, uint32_t mask) { return (mask & bar_item::store) ? plugins : 0; }
inline constexpr int folded_items = 6;
struct Items {
    std::array<Action, 24> list{};
    int count = 0;
    constexpr void add(Action action) { if (count < static_cast<int>(list.size())) list[static_cast<size_t>(count++)] = action; }
};
inline Items items(int plugins, bool screenshots, uint32_t mask) {
    const uint32_t m = effectiveMask(screenshots, mask);
    Items all;
    all.add(Action::search);
    all.add(Action::library);
    for (int i = 0; i < effectivePlugins(plugins, m); ++i) all.add(Action::store); // Generic extension glyph; label comes from its manifest.
    if (m & bar_item::downloads) all.add(Action::downloads);
    if (m & bar_item::screenshots) all.add(Action::screenshots);
    if (m & bar_item::controllers) all.add(Action::controllers);
    if (m & bar_item::audio) all.add(Action::audio);
    if (m & bar_item::music) all.add(Action::music);
    if (m & bar_item::friends) all.add(Action::friends);
    if (m & bar_item::widgets) all.add(Action::widgets);
    all.add(Action::settings);
    all.add(Action::power);
    if (!(m & bar_item::fold) || all.count <= folded_items) return all;
    // The first four, Więcej, then Ustawienia and Zasilanie; or, on Więcej, the ones between.
    constexpr int head = folded_items - 2;
    Items shown;
    if (m & bar_item::rest) {
        shown.add(Action::less);
        for (int i = head; i < all.count - 2; ++i) shown.add(all.list[static_cast<size_t>(i)]);
        return shown;
    }
    for (int i = 0; i < head; ++i) shown.add(all.list[static_cast<size_t>(i)]);
    shown.add(Action::more);
    shown.add(Action::settings);
    shown.add(Action::power);
    return shown;
}
inline int count(int plugins, bool guide = false, bool screenshots = true, uint32_t mask = bar_item::all) {
    return guide ? guide_count : items(plugins, screenshots, mask).count;
}
inline int pluginIndex(int index, bool guide = false) { return guide ? -1 : index - 2; }
inline Action action(int index, int plugins, bool guide = false, bool screenshots = true, uint32_t mask = bar_item::all) {
    if (guide) {
        if (index == 0) return Action::game;
        if (index == 1) return Action::switch_game;
        if (index == 2) return Action::close_game;
        constexpr std::array rest{Action::dashboard, Action::controllers, Action::audio, Action::widgets, Action::settings, Action::power};
        return rest[static_cast<size_t>(std::clamp(index - prefix(guide), 0, 5))];
    }
    const auto shown = items(plugins, screenshots, mask);
    return shown.list[static_cast<size_t>(std::clamp(index, 0, shown.count - 1))];
}
// The bar as a gaming TV's game bar (AppSettings::OverlayStyle::glass), the launcher's own and the Guide overlay's:
// one frosted panel low on the screen, the readouts (FPS, the display's mode) as small widget cards at its left, then
// the icons, each in a squircle cell (over a game Gra, Przełącz grę and Zamknij grę a little apart). A narrow
// screen drops the readouts first. `pad` is the panel's inset around the cards and cells on every side.
namespace glass {
inline constexpr float step = 84, box = 70, readouts = 450, divider = 20, group_gap = 14, bar_h = 96, margin = 40, pad = 13;
// The readout cards, left to right: FPS, the resolution and refresh rate, HDR, VRR (8 apart).
inline constexpr float card_gap = 8, fps_w = 132, mode_w = 150, hdr_w = 64, vrr_w = 80;
inline float spacing(float width, int count, bool guide) {
    return std::min(width <= 1320 ? 72.0f : step, (width - 2 * pad - 48 - (guide ? group_gap : 0)) / std::max(1, count));
}
inline float icons(int count, bool guide, float width = 1600) { return count * spacing(width, count, guide) + (guide ? group_gap : 0); }
// Only over a game: the home's bar has no game to measure and no use for the display's mode.
inline float readoutWidth(float width, int count = guide_count, bool guide = true) {
    if (!guide) return 0;
    return width - icons(count, guide, width) - 2 * pad - divider - 48 >= readouts ? readouts : 0;
}
inline float panelWidth(float width, int count = guide_count, bool guide = true) {
    const float r = readoutWidth(width, count, guide);
    return 2 * pad + (r > 0 ? r + divider : 0) + icons(count, guide, width);
}
inline float left(float width, int count = guide_count, bool guide = true) { return width * 0.5f - panelWidth(width, count, guide) * 0.5f; }
inline float center(float width, int index, int count = guide_count, bool guide = true) {
    const float r = readoutWidth(width, count, guide);
    return left(width, count, guide) + pad + (r > 0 ? r + divider : 0) + (index + 0.5f) * spacing(width, count, guide) + (guide && index >= prefix(true) ? group_gap : 0);
}
// The FPS card (the first readout): its middle, and whether a point is on it. None on a screen without readouts.
inline float fpsCenter(float width, int count = guide_count, bool guide = true) { return left(width, count, guide) + pad + fps_w * 0.5f; }
// Rises from below the screen's edge as the bar comes in.
inline float centerY(float height, float progress) {
    const float p = std::clamp(progress, 0.0f, 1.0f);
    return height - margin - bar_h * 0.5f + (1 - p * p * (3 - 2 * p)) * (bar_h + margin + 24);
}
}
// The bar's geometry; `glass_bar`: the glass game bar instead of the circles.
inline constexpr float step = 116, guide_gap = 32;
inline float spacing(float width, int count, bool guide) {
    return std::min(width <= 1320 ? 90.0f : step, (width - 72 - (guide ? guide_gap : 0)) / std::max(1, count));
}
inline float center(float width, int index, int plugins, bool guide = false, bool screenshots = true, uint32_t mask = bar_item::all, bool glass_bar = false) {
    if (glass_bar) return glass::center(width, index, count(plugins, guide, screenshots, mask), guide);
    return width * 0.5f + (index - (count(plugins, guide, screenshots, mask) - 1) * 0.5f) * spacing(width, count(plugins, guide, screenshots, mask), guide) +
        (guide ? (index < prefix(guide) ? -guide_gap * 0.5f : guide_gap * 0.5f) : 0);
}
inline float centerY(float height, float progress, bool guide, bool glass_bar = false) {
    if (glass_bar) return glass::centerY(height, progress);
    const float p = std::clamp(progress, 0.0f, 1.0f);
    return height - 65 + (guide ? (1 - p * p * (3 - 2 * p)) * 72 : 0);
}
inline int hit(float width, float height, float x, float y, int plugins, bool guide, float progress = 1, bool screenshots = true, uint32_t mask = bar_item::all,
               bool glass_bar = false) {
    const float reach_y = glass_bar ? glass::box * 0.5f + 8 : 48, reach_x = glass_bar ?
        glass::spacing(width, count(plugins, guide, screenshots, mask), guide) * 0.5f :
        std::min(43.0f, spacing(width, count(plugins, guide, screenshots, mask), guide) * 0.5f);
    if (std::abs(y - centerY(height, progress, guide, glass_bar)) > reach_y) return -1;
    for (int i = 0; i < count(plugins, guide, screenshots, mask); ++i)
        if (std::abs(x - center(width, i, plugins, guide, screenshots, mask, glass_bar)) < reach_x) return i;
    return -1;
}
// The Guide overlay's bar in either look.
inline float guideCenter(float width, int index, bool glass_bar) { return center(width, index, store_slots, true, true, bar_item::all, glass_bar); }
inline float guideCenterY(float height, float progress, bool glass_bar) { return centerY(height, progress, true, glass_bar); }
inline int guideHit(float width, float height, float x, float y, float progress, bool glass_bar) {
    return hit(width, height, x, y, store_slots, true, progress, true, bar_item::all, glass_bar);
}
// Przełącz grę: its list rises from the button, the game in front at the bottom (row 0), the others above it.
namespace switcher {
inline constexpr float width = 520, row_height = 96, gap = 8, padding = 12, max_rows = 6;
inline int shown(int rows) { return std::min(rows, static_cast<int>(max_rows)); }
inline float left(float screen_width, float button_x) { return std::clamp(button_x - 60, 24.0f, screen_width - width - 24); }
inline float bottom(float height, float progress, bool glass_bar = false) {
    return glass_bar ? glass::centerY(height, progress) - glass::bar_h * 0.5f - 16 : centerY(height, progress, true) - 64;
}
struct Box { float left, top, right, bottom; bool contains(float x, float y) const { return x >= left && x < right && y >= top && y < bottom; } };
inline Box panel(float screen_width, float height, float button_x, int rows, float progress = 1, bool glass_bar = false) {
    const float l = left(screen_width, button_x), b = bottom(height, progress, glass_bar);
    return {l, b - padding * 2 - shown(rows) * row_height - (shown(rows) - 1) * gap, l + width, b};
}
inline Box row(float screen_width, float height, float button_x, int index, float progress = 1, bool glass_bar = false) {
    const float l = left(screen_width, button_x) + padding, b = bottom(height, progress, glass_bar) - padding - index * (row_height + gap);
    return {l, b - row_height, l + width - padding * 2, b};
}
inline int hit(float screen_width, float height, float button_x, int rows, float x, float y, float progress = 1, bool glass_bar = false) {
    for (int i = 0; i < shown(rows); ++i) if (row(screen_width, height, button_x, i, progress, glass_bar).contains(x, y)) return i;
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
    case Action::game: return tr(L"Gra");
    case Action::close_game: return tr(L"Zamknij grę");
    case Action::switch_game: return tr(L"Przełącz grę");
    case Action::audio: return tr(L"Dźwięk");
    case Action::downloads: return tr(L"Pobierania");
    case Action::screenshots: return tr(L"Zrzuty ekranu");
    case Action::music: return tr(L"Muzyka");
    case Action::friends: return tr(L"Znajomi");
    case Action::widgets: return tr(L"Widżety");
    case Action::more: return tr(L"Więcej");
    case Action::less: return tr(L"Wstecz");
    default: return tr(L"Zasilanie");
    }
}
// A line about each item: the tour and the page behind Więcej (main_tabs.hpp).
inline const wchar_t* description(Action action) {
    switch (action) {
    case Action::search: return tr(L"Szukanie po tytule we wszystkich bibliotekach.");
    case Action::library: return tr(L"Cała biblioteka w wybranym widoku, z sortowaniem i filtrami.");
    case Action::store: return tr(L"Pluginy sklepów w jednym miejscu: zakładki przełączają sklepy.");
    case Action::downloads: return tr(L"Pobierania i aktualizacje gier ze Steam, GOG, Epic i Battle.net.");
    case Action::screenshots: return tr(L"Galeria zrzutów ekranu ze Steam i własnych zrzutów z gier.");
    case Action::controllers: return tr(L"Podłączone kontrolery, baterie i parowanie Bluetooth.");
    case Action::audio: return tr(L"Wyjście i wejście dźwięku oraz ich głośność.");
    case Action::music: return tr(L"Odtwarzacz soundtracków z gier.");
    case Action::friends: return tr(L"Kto gra i kto jest dostępny: rozmowa albo dołączenie do gry.");
    case Action::widgets: return tr(L"Zegar, znajomi, Discord, temperatury i widgety pluginów.");
    case Action::more: return tr(L"Pozostałe przyciski paska.");
    case Action::settings: return tr(L"Interfejs, biblioteka i platformy, media, dźwięk, kontrolery, pluginy i system.");
    default: return tr(L"Zamknięcie launchera, uśpienie, ponowne uruchomienie i wyłączenie komputera.");
    }
}
}
