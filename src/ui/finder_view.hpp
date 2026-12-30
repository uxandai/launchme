#pragma once
// Szukaj (1.2.0): one search over everything, with what can be done with each thing found. A field, the groups as
// chips and either a list with a preview or a full-width grid of covers.
// The launcher, the renderer and the tests share this geometry.
#include "settings_view.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace finder {
using settings_ui::Rect;
enum { everything, games, collections, places, settings, people, stores, group_count }; // The chips.
enum class Act { open, play, details, collection, favourite };
using Picture = std::shared_ptr<const std::vector<uint8_t>>;
struct Action { std::wstring title; wchar_t icon = 0; bool on = false; };
struct Row {
    std::wstring title, text; // text: right under the title.
    std::wstring kind;        // What it is, when not a game: Kolekcja, Ustawienie, Znajomy… A game: why it was found.
    wchar_t icon = 0;         // Without a picture.
    Picture picture;          // A cover (2:3).
    bool round = false;       // A face.
    int card = -1;            // A game: the renderer has its picture.
    uint64_t person = 0;      // A friend: the renderer has the face.
};
struct Group { std::wstring title; int count = 0; bool more = false; }; // more: than the list holds.
struct Preview {
    std::wstring title, facts, text; // facts: right under the title.
    Picture picture, logo;
    std::vector<Action> actions;
    wchar_t icon = 0; // What is not a game.
    int card = -1;
    uint64_t person = 0;
};
struct State {
    std::wstring query, placeholder;
    size_t caret = std::wstring::npos; // npos: at the end.
    bool back = false;     // The focus is on Back.
    bool installed_only = false;  // Quick 1-click "Tylko zainstalowane" toggle.
    bool installed_focus = false; // The focus is on the installed-only toggle.
    float aspect = 2.0f / 3.0f; // Of the games' pictures.
    int covers = -1;            // Okładki: how many of the first rows are large covers; -1: the list.
    std::vector<Group> groups;
    int group = 0;
    std::vector<Row> rows;
    int focus = 0;         // The row; -1: the field.
    int action = -1;       // >= 0: the focus is on the preview's actions.
    float scroll = 0;
    Preview preview;
};
struct Layout {
    float width = 1600, height = 900;
    int covers = -1;     // As in State: the first rows stand as large covers, the others under them.
    float aspect = 1;    // Of those covers.
    static constexpr float margin = 57, row_gap = 12, foot = 84, cover_gap = 30, cover_title = 40, cover_foot = 24;
    bool grid() const { return covers >= 0; }
    bool hasPreview() const { return !grid() && width >= 1180; }
    float previewWidth() const { return std::clamp(width * 0.36f, 420.0f, 640.0f); }
    float room() const { return listBottom() - listTop(); }
    // As tall as lets whole rows of them, titles too, stand on the screen: two of posters or squares, three of wide ones.
    float widestCover() const {
        const float target = aspect < 0.9f ? 206.0f : aspect < 1.2f ? 256.0f : 344.0f;
        const float rows = std::max(1.0f, std::round((room() + cover_foot) / (target / aspect + cover_title + cover_foot)));
        return std::max(90.0f, (room() + cover_foot) / rows - cover_title - cover_foot) * aspect;
    }
    int columns() const { return std::max(2, static_cast<int>((listRight() - margin + cover_gap) / (widestCover() + cover_gap) + 0.35f)); }
    float coverWidth() const { const auto n = static_cast<float>(columns()); return std::min(widestCover(), (listRight() - margin - (n - 1) * cover_gap) / n); }
    float coverGap() const { const auto n = static_cast<float>(columns()); return (listRight() - margin - n * coverWidth()) / (n - 1); } // What is left goes between them.
    // The list alone: whole rows down to its foot.
    float rowHeight() const { return grid() ? 84.0f : (room() + row_gap) / std::max(1.0f, std::round((room() + row_gap) / (84 + row_gap))) - row_gap; }
    float coverStep() const { return coverWidth() / aspect + cover_title + cover_foot; } // From row to row.
    int coverRows() const { return grid() ? (covers + columns() - 1) / columns() : 0; }
    float coversHeight() const { return covers > 0 ? static_cast<float>(coverRows()) * coverStep() + 10 : 0.0f; }
    bool cover(int index) const { return index >= 0 && index < covers; }
    Rect back() const { return {margin, 40, margin + 44, 84}; }
    Rect installedToggle() const { return {width - margin - 208, 34, width - margin, 90}; }
    Rect field() const { return {margin + 62, 34, installedToggle().left - 14, 90}; }
    float listTop() const { return 176; }
    float listBottom() const { return height - foot; }
    float listRight() const { return hasPreview() ? width - margin - previewWidth() - 32 : width - margin; }
    Rect row(int index, float scroll) const {
        if (cover(index)) {
            const float w = coverWidth(), x = margin + static_cast<float>(index % columns()) * (w + coverGap()), top = listTop() + static_cast<float>(index / columns()) * coverStep() - scroll;
            return {x, top, x + w, top + w / aspect + cover_title};
        }
        const float y = listTop() + coversHeight() + static_cast<float>(index - std::max(0, covers)) * (rowHeight() + row_gap) - scroll;
        return {margin, y, listRight(), y + rowHeight()};
    }
    // The picture at the row's left; the words start in one column whatever its shape.
    Rect art(int index, float scroll, float shape, float column) const { // In the middle of a column that wide.
        const auto r = row(index, scroll);
        if (cover(index)) return {r.left, r.top, r.right, r.bottom - cover_title};
        const float side = rowHeight() - 16;
        const float left = r.left + 14 + side * (std::max(column, shape) - shape) * 0.5f;
        return {left, r.top + 8, left + side * shape, r.top + 8 + side};
    }
    float maxScroll(int count) const {
        const int rows = count - std::max(0, covers);
        return std::max(0.0f, (rows > 0 ? coversHeight() + static_cast<float>(rows) * (rowHeight() + row_gap) - row_gap : static_cast<float>(coverRows()) * coverStep() - cover_foot) - room());
    }
    // The least scroll with this row whole on the screen.
    float reveal(int index, int count, float scroll) const {
        const auto r = row(index, 0);
        const float top = std::max(0.0f, r.top - listTop()), bottom = r.bottom - listTop(); // The glow has its own room past both ends.
        if (top < scroll) scroll = top;
        else if (bottom > scroll + room()) scroll = cover(index) ? std::ceil((bottom - room()) / coverStep() - 0.01f) * coverStep() : bottom - room(); // Covers: from a whole row.
        return std::clamp(scroll, 0.0f, maxScroll(count));
    }
    Rect preview() const { return {width - margin - previewWidth(), listTop(), width - margin, listBottom()}; }
    Rect picture() const { const auto p = preview(); return {p.left, p.top, p.right, p.top + (p.right - p.left) * 9.0f / 16.0f}; }
    // The actions under the picture: two in a row, as many rows as they need, from the foot up.
    Rect action(int index, int count) const {
        const auto p = preview();
        constexpr float h = 54, gap = 10, pad = 20;
        const float w = (p.right - p.left - 2 * pad - gap) * 0.5f;
        const int rows = (count + 1) / 2;
        const float x = p.left + pad + static_cast<float>(index % 2) * (w + gap), y = p.bottom - pad - static_cast<float>(rows - index / 2) * (h + gap) + gap;
        return {x, y, x + w, y + h};
    }
    int hitRow(float x, float y, int count, float scroll) const {
        if (y < listTop() || y > listBottom()) return -1;
        for (int i = 0; i < count; ++i) if (row(i, scroll).contains(x, y)) return i;
        return -1;
    }
    int hitAction(float x, float y, int count) const {
        if (!hasPreview()) return -1;
        for (int i = 0; i < count; ++i) if (action(i, count).contains(x, y)) return i;
        return -1;
    }
};
}
