#pragma once
// Szukaj (1.2.0): one search over everything, with what can be done with each thing found. A field, the groups as
// chips, the list, and beside it the focused thing with its actions. Pure state and geometry: the launcher, the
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
    std::wstring kind;        // What it is, when not a game: Kolekcja, Ustawienie, Znajomy…
    wchar_t icon = 0;         // Without a picture.
    Picture picture;          // A cover (2:3).
    bool round = false;       // A face.
    int card = -1;            // A game: the renderer has its picture.
    uint64_t person = 0;      // A friend: the renderer has the face.
};
struct Group { std::wstring title; int count = 0; };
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
    float aspect = 2.0f / 3.0f; // Of the games' pictures.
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
    static constexpr float margin = 57, row_height = 84, row_gap = 8, foot = 84;
    bool wide() const { return width >= 1180; } // Room for the preview.
    float previewWidth() const { return std::clamp(width * 0.36f, 420.0f, 640.0f); }
    Rect back() const { return {margin, 40, margin + 44, 84}; }
    Rect field() const { return {margin + 62, 34, width - margin, 90}; }
    float listTop() const { return 168; }
    float listBottom() const { return height - foot; }
    float listRight() const { return wide() ? width - margin - previewWidth() - 32 : width - margin; }
    Rect row(int index, float scroll) const {
        const float y = listTop() + static_cast<float>(index) * (row_height + row_gap) - scroll;
        return {margin, y, listRight(), y + row_height};
    }
    // The picture at the row's left; the words start in one column whatever its shape.
    Rect art(int index, float scroll, float aspect, float column) const { // In the middle of a column that wide.
        const auto r = row(index, scroll);
        const float side = row_height - 16;
        const float left = r.left + 14 + side * (std::max(column, aspect) - aspect) * 0.5f;
        return {left, r.top + 8, left + side * aspect, r.top + 8 + side};
    }
    float maxScroll(int count) const { return std::max(0.0f, static_cast<float>(count) * (row_height + row_gap) - row_gap - (listBottom() - listTop())); }
    // The least scroll with this row whole on the screen.
    float reveal(int index, int count, float scroll) const {
        const float top = static_cast<float>(index) * (row_height + row_gap), room = listBottom() - listTop();
        if (top < scroll) scroll = top;
        else if (top + row_height > scroll + room) scroll = top + row_height - room;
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
        for (int i = 0; wide() && i < count; ++i) if (action(i, count).contains(x, y)) return i;
        return -1;
    }
};
}
