#pragma once
// Szukaj (1.2.0): one search over everything, with what can be done with each thing found. A field, the groups as
// chips, the list, and beside it the focused thing with its actions; or (Układ: Okładki) the games as large covers
// with the actions as a list at the right. Pure state and geometry: the launcher, the
// renderer and the tests share it.
#include "settings_view.hpp"

#include <algorithm>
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
    std::wstring note; // Why it was found, when the title does not say.
};
struct State {
    std::wstring query, placeholder;
    size_t caret = std::wstring::npos; // npos: at the end.
    bool back = false;     // The focus is on Back.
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
    static constexpr float margin = 57, row_height = 84, row_gap = 8, foot = 84, cover_gap = 22, cover_title = 40;
    bool grid() const { return covers >= 0; }
    bool wide() const { return width >= 1180; } // Room for the preview.
    float previewWidth() const { return grid() ? std::clamp(width * 0.23f, 330.0f, 420.0f) : std::clamp(width * 0.36f, 420.0f, 640.0f); }
    // Upright posters stand five in a row on a TV, squares four, wide pictures three.
    int columns() const {
        const float target = aspect < 0.9f ? 206.0f : aspect < 1.2f ? 256.0f : 344.0f;
        return std::max(2, static_cast<int>((listRight() - margin + cover_gap) / (target + cover_gap) + 0.35f));
    }
    float coverWidth() const { const auto n = static_cast<float>(columns()); return (listRight() - margin - (n - 1) * cover_gap) / n; }
    float coverStep() const { return coverWidth() / aspect + cover_title + 14; } // From row to row.
    int coverRows() const { return grid() ? (covers + columns() - 1) / columns() : 0; }
    float coversHeight() const { return covers > 0 ? static_cast<float>(coverRows()) * coverStep() + 10 : 0.0f; }
    bool cover(int index) const { return index >= 0 && index < covers; }
    Rect back() const { return {margin, 40, margin + 44, 84}; }
    Rect field() const { return {margin + 62, 34, width - margin, 90}; }
    float listTop() const { return 168; }
    float listBottom() const { return height - foot; }
    float listRight() const { return wide() ? width - margin - previewWidth() - 32 : width - margin; }
    Rect row(int index, float scroll) const {
        if (cover(index)) {
            const float w = coverWidth(), x = margin + static_cast<float>(index % columns()) * (w + cover_gap), top = listTop() + static_cast<float>(index / columns()) * coverStep() - scroll;
            return {x, top, x + w, top + w / aspect + cover_title};
        }
        const float y = listTop() + coversHeight() + static_cast<float>(index - std::max(0, covers)) * (row_height + row_gap) - scroll;
        return {margin, y, listRight(), y + row_height};
    }
    // The picture at the row's left; the words start in one column whatever its shape.
    Rect art(int index, float scroll, float shape, float column) const { // In the middle of a column that wide.
        const auto r = row(index, scroll);
        if (cover(index)) return {r.left, r.top, r.right, r.bottom - cover_title};
        const float side = row_height - 16;
        const float left = r.left + 14 + side * (std::max(column, shape) - shape) * 0.5f;
        return {left, r.top + 8, left + side * shape, r.top + 8 + side};
    }
    float maxScroll(int count) const {
        const int rows = count - std::max(0, covers);
        return std::max(0.0f, coversHeight() + (rows > 0 ? static_cast<float>(rows) * (row_height + row_gap) - row_gap : 0.0f) - (listBottom() - listTop()));
    }
    // The least scroll with this row whole on the screen.
    float reveal(int index, int count, float scroll) const {
        const auto r = row(index, 0);
        const float room = listBottom() - listTop(), lift = cover(index) ? 14.0f : 0.0f; // The focused cover grows a little.
        const float top = std::max(0.0f, r.top - listTop() - (index < columns() ? 0.0f : lift)), bottom = r.bottom - listTop();
        if (top < scroll) scroll = top;
        else if (bottom > scroll + room) scroll = bottom - room;
        return std::clamp(scroll, 0.0f, maxScroll(count));
    }
    static constexpr float actions_top = 96; // Okładki: the list of actions in its panel.
    Rect preview() const { return {width - margin - previewWidth(), listTop(), width - margin, listBottom()}; }
    Rect picture() const { const auto p = preview(); return {p.left, p.top, p.right, p.top + (p.right - p.left) * 9.0f / 16.0f}; }
    // The actions under the picture: two in a row, as many rows as they need, from the foot up.
    Rect action(int index, int count) const {
        const auto p = preview();
        constexpr float h = 54, gap = 10, pad = 20;
        if (grid()) { // One under another, below the words.
            const float top = p.top + actions_top + static_cast<float>(index) * (h + 8);
            return {p.left + 14, top, p.right - 14, top + h};
        }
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
        for (int i = 0; wide() && i < count; ++i) if (action(i, count).contains(x, y)) return i;
        return -1;
    }
};
}
