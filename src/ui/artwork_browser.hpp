#pragma once
#include "settings_view.hpp"
#include "../artwork/artwork_sources.hpp"
#include <algorithm>
#include <array>
#include <unordered_set>

namespace artwork_ui {
// Rail order. Poster (600x900) and wide tile (920x430 / 460x215) are the Flix rows' artwork
// (and the screensaver's boxes); cover is the square card image.
inline constexpr std::array<ArtworkKind, 7> kinds{ArtworkKind::cover, ArtworkKind::hero, ArtworkKind::logo,
                                                   ArtworkKind::poster, ArtworkKind::landscape, ArtworkKind::disc, ArtworkKind::scan};
inline constexpr std::array<const wchar_t*, 7> names{trKey(L"Kwadrat"), trKey(L"Tło"), trKey(L"Logo"),
                                                      trKey(L"Plakat"), trKey(L"Kafel poziomy"), trKey(L"Płyta"), trKey(L"Skan")};
// The wallpaper picker (Interfejs → Tapeta) in the same screen: pictures, videos, then the ones chosen lately.
inline constexpr std::array<const wchar_t*, 3> wallpaper_names{trKey(L"Zdjęcia"), trKey(L"Animowane"), trKey(L"Ostatnie")};
// The startup video picker (Interfejs → Start → Wideo startowe): SteamDeckRepo + local collection.
inline constexpr std::array<const wchar_t*, 4> boot_video_names{trKey(L"Popularne"), trKey(L"Na czasie"),
                                                                trKey(L"Krótkie"), trKey(L"Pobrane")};
// Skan's first tile: no scan for this game (the drawn box instead).
inline constexpr uint32_t no_scan_id = 0x6fffffffu;
inline const wchar_t* providerName(ArtworkProvider provider) { return artwork_sources::name(provider); }
inline int category(ArtworkKind kind) {
    for (int i = 0; i < static_cast<int>(kinds.size()); ++i) if (kinds[i] == kind) return i;
    return 0;
}
struct Layout;
struct State {
    Game game;
    int category = 0, page = 0;
    size_t selected = 0;
    float scroll = 0;
    bool gallery = false, loading = false, applying = false, more = false;
    // The gallery goes on by itself: the source's next page is added under the pictures as the focus or the scroll nears them.
    bool loading_more = false;
    int last_page = 0;
    uint32_t applied_id = 0;
    std::wstring status;
    GridSource source;
    std::vector<GridAsset> assets;
    std::unordered_set<uint32_t> requested, missing; // Thumbnails asked for; those that no source had.
    std::wstring query;
    bool search_focus = false, query_selected = false, results_mode = false;
    // SteamGridDB matched no game by the title: its search ran once by itself (the games it finds are listed).
    bool auto_searched = false;
    std::vector<GridGame> games;
    GridSource override_source;
    // "Z dysku…" under the rail, then its panel: the artwork type (local_kind) and "Wskaż plik…".
    bool local_focus = false, local_open = false;
    int local_kind = 0;
    int local_row = 0; // Focused panel row: a type (0..kinds-1) or local_pick_row.
    static constexpr int local_pick_row = static_cast<int>(kinds.size());
    // "Źródło: …" right of the search: the sources of this game switched on in Media i dane →
    // Źródła grafik (choices), or the wallpaper sources of the type in view.
    // Right from the field focuses it; A opens its list (provider_row), A again picks one.
    ArtworkProvider provider = ArtworkProvider::steamgriddb;
    std::vector<ArtworkProvider> choices;
    bool provider_focus = false, provider_open = false;
    int provider_row = 0;
    // "Kadruj" right of "Szukaj" (square artwork and backgrounds); Back is the top-left circle.
    bool crop_focus = false, back_focus = false;
    // Interfejs → Tapeta / Start → Wideo startowe: the same screen picks a wallpaper or startup video.
    std::string tile_key;
    ArtworkKind tile_kind = ArtworkKind::hero;
    bool wallpaper = false;
    bool boot_video = false;
    bool picker() const { return wallpaper || boot_video; }
    // The rail has the focus on one of its buttons rather than on a type.
    bool railButton() const { return local_focus || back_focus; }
    // Neither the gallery nor the search row (field, "Kadruj" or "Źródło") has the focus: the rail has it.
    bool railFocus() const { return !gallery && !search_focus && !provider_focus && !crop_focus; }
    bool emulated() const { return game.kind == GameKind::nonsteam && game.platform != L"PC"; }
    int railCount() const {
        if (!tile_key.empty()) return 1;
        return boot_video ? static_cast<int>(boot_video_names.size()) :
               wallpaper ? static_cast<int>(wallpaper_names.size()) : static_cast<int>(kinds.size());
    }
    const wchar_t* railName(int index) const {
        if (!tile_key.empty()) return names[static_cast<size_t>(artwork_ui::category(tile_kind))];
        return boot_video ? boot_video_names[static_cast<size_t>(std::clamp(index, 0, 3))] :
               wallpaper ? wallpaper_names[static_cast<size_t>(std::clamp(index, 0, 2))] :
                           names[static_cast<size_t>(std::clamp(index, 0, static_cast<int>(names.size()) - 1))];
    }
    ArtworkKind kind() const { return !tile_key.empty() ? tile_kind : picker() ? ArtworkKind::hero : kinds[static_cast<size_t>(std::clamp(category, 0, static_cast<int>(kinds.size()) - 1))]; }
    // The first scan rather than the tile before it that takes them off, unless they are off.
    void selectScan() { if (!picker() && kind() == ArtworkKind::scan && !selected && assets.size() > 1 && applied_id != no_scan_id) selected = 1; }
    bool recentWallpapers() const { return wallpaper && category == 2; }
    bool videoWallpapers() const { return (wallpaper && category != 0) || boot_video; } // Tiles that can play.
    // The types the player has set an artwork for (a filled dot on the list and on the "Z dysku" board, else an empty one).
    std::array<bool, 7> custom{};
    bool hasLocal() const { return std::find(choices.begin(), choices.end(), ArtworkProvider::local) != choices.end(); }
    // The sources offered for the type in view: Płyta has ScreenScraper (and the player's own files); Skan uses box_scans directly.
    std::vector<ArtworkProvider> shown() const {
        if (boot_video) return {category == 3 ? ArtworkProvider::local : ArtworkProvider::steamdeckrepo};
        if (!wallpaper && kind() == ArtworkKind::scan) return {ArtworkProvider::local};
        if (wallpaper || kind() != ArtworkKind::disc) return choices;
        std::vector<ArtworkProvider> list{ArtworkProvider::screenscraper};
        if (hasLocal()) list.push_back(ArtworkProvider::local);
        return list;
    }
    bool providerChoice() const { return shown().size() > 1; }
    // The gallery's source: Płyta always ScreenScraper; Skan always box_scans; otherwise the chosen one while it is offered.
    ArtworkProvider activeProvider() const {
        if (boot_video) return category == 3 ? ArtworkProvider::local : ArtworkProvider::steamdeckrepo;
        if (!wallpaper && kind() == ArtworkKind::scan) return ArtworkProvider::local;
        if (!wallpaper && kind() == ArtworkKind::disc) return provider == ArtworkProvider::local && hasLocal() ? ArtworkProvider::local : ArtworkProvider::screenscraper;
        if (std::find(choices.begin(), choices.end(), provider) != choices.end()) return provider;
        return choices.empty() ? ArtworkProvider::steamgriddb : choices.front();
    }
    // "Kadruj": the cover's square or the background's crop focus (src/app/crop.cpp).
    bool whole_backgrounds = false;
    bool croppable() const { return tile_key.empty() && !picker() && (kind() == ArtworkKind::cover || kind() == ArtworkKind::hero); }
    Layout layout(float width, float height) const;
};
struct Layout {
    float width, height;
    ArtworkKind kind;
    bool providers = false; // The "Źródło" dropdown is shown (State::providerChoice()).
    int provider_count = 3; // Rows of its list (State::choices).
    int rail_count = static_cast<int>(kinds.size()); // Rail entries above "Z dysku…" (State::railCount()).
    bool crop = true;       // "Kadruj" is shown (State::croppable()); off in the wallpaper picker.
    static constexpr float provider_width = 320, provider_gap = 12, provider_row_step = 54, crop_width = 150;
    bool cropping() const { return crop && (kind == ArtworkKind::cover || kind == ArtworkKind::hero); } // State::croppable().
    settings_ui::Layout base() const { return {width, height}; }
    float left() const { return base().contentLeft(); }
    float right() const { return base().contentRight(); }
    static constexpr float top = 260, gap = 18;
    // The search field starts level with the first rail tab.
    // Then "Szukaj", "Kadruj" (covers and backgrounds) and, for emulated games, the "Źródło: …" dropdown at the row's right end.
    float providerWidth() const { return std::clamp((right() - left()) * 0.30f, 160.0f, provider_width); }
    float cropWidth() const { return std::clamp((right() - left()) * 0.15f, 104.0f, crop_width); }
    float searchRight() const {
        return right() - (providers ? providerWidth() + provider_gap : 0.0f) - (cropping() ? cropWidth() + provider_gap : 0.0f);
    }
    settings_ui::Rect cropButton() const { return {searchRight() + provider_gap, settings_ui::Layout::rail_top, searchRight() + provider_gap + cropWidth(), settings_ui::Layout::rail_top + 55}; }
    settings_ui::Rect searchBox() const { return {left(), settings_ui::Layout::rail_top, searchRight() - 124, settings_ui::Layout::rail_top + 55}; }
    settings_ui::Rect searchButton() const { return {searchRight() - 112, settings_ui::Layout::rail_top, searchRight(), settings_ui::Layout::rail_top + 55}; }
    settings_ui::Rect providerButton() const { return {right() - providerWidth(), settings_ui::Layout::rail_top, right(), settings_ui::Layout::rail_top + 55}; }
    // Its open list under it: one row per offered source (State::choices order).
    settings_ui::Rect providerList() const {
        const auto b = providerButton();
        return {b.left, b.bottom + 8, b.right, b.bottom + 8 + 12 + static_cast<float>(provider_count) * provider_row_step};
    }
    settings_ui::Rect providerRow(int index) const {
        const auto l = providerList();
        return {l.left + 6, l.top + 6 + index * provider_row_step, l.right - 6, l.top + 6 + index * provider_row_step + 48};
    }
    int hitProvider(float x, float y) const {
        for (int i = 0; i < provider_count; ++i) if (providerRow(i).contains(x, y)) return i;
        return -1;
    }
    // "Wyczyść" inside the field's right end, shown while it holds text.
    settings_ui::Rect clearButton() const { const auto s = searchBox(); return {s.right - (s.right - s.left < 390 ? 48.f : 112.f), s.top + 9, s.right - 9, s.bottom - 9}; }
    settings_ui::Rect gameRow(size_t index, float scroll) const { return {left(), top + index * 58 - scroll, right(), top + index * 58 + 50 - scroll}; }
    float bottom() const { return height - 78; }
    int columns() const {
        switch (kind) {
        case ArtworkKind::cover: case ArtworkKind::disc: case ArtworkKind::scan: return 4;
        case ArtworkKind::hero: return 2;
        case ArtworkKind::poster: return 5;
        default: return 3; // Logo, wide tile.
        }
    }
    float cellWidth() const { return (right() - left() - (columns() - 1) * gap) / columns(); }
    float imageHeight() const {
        switch (kind) {
        case ArtworkKind::cover: case ArtworkKind::disc: return cellWidth();
        case ArtworkKind::poster: return cellWidth() * 1.5f;
        case ArtworkKind::scan: return cellWidth() * 1.35f;
        case ArtworkKind::landscape: return cellWidth() * 430.0f / 920.0f;
        default: return cellWidth() * 0.5625f;
        }
    }
    float step() const { return imageHeight() + 44; }
    settings_ui::Rect cell(size_t index, float scroll) const {
        const float x = left() + (index % columns()) * (cellWidth() + gap);
        const float y = top + (index / columns()) * step() - scroll;
        return {x, y, x + cellWidth(), y + imageHeight()};
    }
    int hit(float x, float y, size_t count, float scroll) const {
        if (y < top || y >= bottom()) return -1;
        for (size_t i = 0; i < count; ++i) if (cell(i, scroll).contains(x, y)) return static_cast<int>(i);
        return -1;
    }
    float maxScroll(size_t count) const {
        if (!count) return 0;
        return std::max(0.0f, ((count + columns() - 1) / columns()) * step() - 8 - (bottom() - top));
    }
    float ensureVisible(size_t selected, size_t count, float scroll) const {
        const auto r = cell(selected, scroll);
        if (r.top < top) scroll -= top - r.top;
        else if (r.bottom + 28 > bottom()) scroll += r.bottom + 28 - bottom();
        return std::clamp(scroll, 0.0f, maxScroll(count));
    }
    // Directly under the last type, a little more compact than the types: "Z dysku…".
    settings_ui::Rect railButton(int index) const {
        const auto first = base().rail(rail_count);
        const float y = first.top + index * 62;
        return {first.left, y, first.right, y + 52};
    }
    settings_ui::Rect localButton() const { return railButton(0); }
    // Back: the small glass circle with a dot at the top left, as on Szczegóły, Osiągnięcia and Kadr
    // (game_details_layout.hpp); its hit rectangle is the circle.
    settings_ui::Rect backButton() const { return {56, 82, 100, 126}; } // On the heading's line, as in Ustawienia.
    // Whether the gallery's end is near: `selected` in its last two rows, or that end within a row of the screen.
    bool nearEnd(size_t selected, size_t count, float scroll) const {
        const size_t per = static_cast<size_t>(columns());
        return !count || selected / per + 2 >= (count + per - 1) / per || cell(count - 1, scroll).top < bottom() + step();
    }
    // The rows a page key moves by.
    int pageRows() const { return std::max(1, static_cast<int>((bottom() - top) / step())); }
    // Panel: a board of the seven types as small illustrations (4 x 2), then "Wskaż plik…".
    static constexpr int board_columns = 4;
    static constexpr float tile_h = 150, tile_gap = 14;
    settings_ui::Rect localPanel() const {
        const float w = std::min(820.0f, width - 96), h = 83 + 2 * tile_h + tile_gap + 22 + 44 + 28;
        return {(width - w) * 0.5f, (height - h) * 0.5f, (width + w) * 0.5f, (height + h) * 0.5f};
    }
    settings_ui::Rect localChoice(int index) const {
        const auto p = localPanel();
        const float tile_w = (p.right - p.left - 36 - (board_columns - 1) * tile_gap) / board_columns;
        const float x = p.left + 18 + (index % board_columns) * (tile_w + tile_gap), y = p.top + 83 + (index / board_columns) * (tile_h + tile_gap);
        return {x, y, x + tile_w, y + tile_h};
    }
    settings_ui::Rect localPick() const {
        const auto p = localPanel();
        return {p.left + 18, p.bottom - 72, p.right - 18, p.bottom - 28};
    }
    // Panel row under the pointer: a type, State::local_pick_row, or -1.
    int hitLocal(float x, float y) const {
        for (int i = 0; i < static_cast<int>(kinds.size()); ++i) if (localChoice(i).contains(x, y)) return i;
        return localPick().contains(x, y) ? State::local_pick_row : -1;
    }
};
inline Layout State::layout(float width, float height) const {
    return {width, height, kind(), providerChoice(), static_cast<int>(shown().size()), railCount(),
            tile_key.empty() && !picker() && !(kind() == ArtworkKind::hero && whole_backgrounds)};
}
}
