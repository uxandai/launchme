#pragma once
// Recompy's own screen (Launcher::Modal::recomp): a port's page, the installer that takes the player's
// disc or cartridge image, the installation under way and its end. The state is composed by
// src/app/recomps.cpp and drawn by src/ui/recomps_renderer.cpp; the geometry both use is here.
#include "media_relief.hpp"
#include "settings_view.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace recomps_ui {
using settings_ui::Rect;

enum class Stage { game, files, running, done, settings };
enum class Act { none, install, update, setup, play, cancel, hide, page, folder, uninstall, uninstall_yes, back, start, later, retry, version, input, option, root, installer, settings, need, issue, setting, defaults };
// What the console's games came on: the object on the installer's left.
enum class Medium { disc, cartridge, package };
enum class Mark { none, waiting, empty, checking, good, unchecked, bad, on, off };

struct Button { Act act = Act::none; std::wstring label; bool primary = false, danger = false, enabled = true; int index = 0; };
struct Row {
    Act act = Act::none;
    int index = 0;
    std::wstring title, note;
    std::vector<std::wstring> chips; // "Folder", "Opcjonalne".
    Mark mark = Mark::none;
    bool heading = false;
    std::vector<std::wstring> logos; // Consoles' logos at its right (assets/systems).
    bool actionable() const { return act != Act::none && !heading; }
};
struct Step { std::wstring label; int state = 0; wchar_t glyph = 0; }; // 0 waits, 1 runs now, 2 is done.
// The disc's movement between frames. Each place that shows one keeps its own.
struct Motion {
    std::string id; // The game it belongs to.
    std::chrono::steady_clock::time_point at{}; // Real time: the shared clock rests while nobody touches the launcher.
    float present = 0, printed = 0, spin = 0, turn = 0, share = 0;
    float lean_x = 0, lean_y = 0; // Towards the pointer, -1..1; positive: that edge away from the eye.
    float side = -1;              // Where a disc is in its slow turning over (`discAngle`), seconds; -1: not begun.
    bool bare = false;            // It has turned without a print: the one that comes is shown by turning over to it.
    bool scanned = false;         // Its real print is the one shown; taken up only while the data side is towards the eye.
};
// While its game installs a disc shows its data side and its printed one by turns: a rest, half a turn, a rest, half a turn.
inline constexpr float side_rest = 3.4f, side_turn = 1.1f, side_cycle = 2 * (side_rest + side_turn);
inline bool sideResting(float seconds) { return std::fmod(seconds, side_rest + side_turn) < side_rest; }
inline bool sidePrinted(float seconds) { return std::fmod(seconds, side_cycle) >= side_rest + side_turn; }
// 0: the data side, pi: the print, 2 pi: the data side again.
inline float discAngle(float seconds) {
    const float half = std::fmod(seconds, side_rest + side_turn), t = std::clamp((half - side_rest) / side_turn, 0.0f, 1.0f);
    return 3.14159265f * ((sidePrinted(seconds) ? 1.0f : 0.0f) + t * t * (3 - 2 * t));
}
inline bool dataShown(float seconds) { return std::cos(discAngle(seconds)) > 0; }
// What the disc in its ring says: a dashed ring waits for the player's file, a filling one is the
// installation's share, a whole one is done.
struct Medal {
    std::string id;
    Medium medium = Medium::disc;
    uint32_t tone = 0x3A5BA0;
    bool present = true, printed = true, running = false, done = false, failed = false;
    float progress = -1; // As State::progress.
    std::wstring invitation; // Over the empty place.
    media_relief::Shape shape = media_relief::Shape::n64;
};

inline constexpr int focus_back = -1, focus_rows = 100; // 0…: buttons; focus_rows + n: rows; -2: nothing.

struct State {
    bool open = false;
    Stage stage = Stage::game;
    std::string id;
    std::wstring title, eyebrow, subtitle, description, credit;
    std::vector<std::wstring> badges;
    std::vector<std::pair<std::wstring, std::wstring>> facts;
    std::vector<Button> buttons;
    std::vector<Row> rows;
    std::vector<Step> steps;
    std::wstring status;       // One or two lines: the work under way, or what went wrong.
    std::wstring figure, figure_of; // Under the steps: how much is there, large, and of how much. Else the status.
    std::wstring pace;         // Beneath it: the rate and the time left.
    std::wstring caption;      // Under the disc while the work runs; empty: not to close the launcher.
    bool failed = false;
    float progress = -1;       // 0…1; -1: no bar; -2: under way without a share.
    uint32_t tone = 0x3A5BA0;
    Medium medium = Medium::disc;
    media_relief::Shape shape = media_relief::Shape::n64;
    bool brief = false;  // A card whose status is one line, without a bar: the list gets the room.
    bool notice = false; // The status only informs, whatever else is wrong on the screen.
    bool loaded = false;       // The game's file is there: the disc is printed with its cover.
    int focus = 0, hover = -2, first = 0; // first: the first row shown.
    uint32_t shown = 0;        // A new stage: its entrance starts again.

    bool wide = false; // A page led by a 16:9 picture with the facts under it (a plugin's, plugin_catalogue.cpp).

    std::vector<std::wstring> rail; // A wizard: its steps at the card's left, in the disc's place.
    int rail_at = 0;

    bool panel() const { return stage != Stage::game; }
};

inline uint32_t consoleTone(std::string_view origin) {
    struct Tone { std::string_view id; uint32_t rgb; };
    static constexpr Tone tones[]{{"n64", 0x1F6B3A}, {"x360", 0x4E8C1E}, {"xbox", 0x2F7D32}, {"xone", 0x107C10}, {"xseries", 0x107C10}, {"ps1", 0x5B6472}, {"ps2", 0x23408E},
        {"ps3", 0x2B2F3A}, {"ps4", 0x1C4FA0}, {"ps5", 0x3C5A99}, {"psp", 0x39424E}, {"vita", 0x2C5C8A}, {"gc", 0x4B3F92}, {"wii", 0x3A8FB0}, {"wiiu", 0x1E88A8}, {"switch", 0xB3262E},
        {"switch2", 0xA32030}, {"snes", 0x6A5AA0}, {"nes", 0x9A2F2F}, {"gb", 0x6B7F2A}, {"gbc", 0x7A3F9A}, {"gba", 0x4A3FA6}, {"ds", 0x5A6B7A}, {"3ds", 0xA83244}, {"dc", 0xC2662A},
        {"saturn", 0x3F4E86}, {"genesis", 0x303848}, {"s32x", 0x3A3A44}, {"gg", 0x2D5B8C}, {"arcade", 0x96329A}, {"pc", 0x3A5568}, {"mobile", 0x2F7A6A}, {"amiga", 0xA8482C}};
    for (const auto& tone : tones) if (tone.id == origin) return tone.rgb;
    return 0x3E4654;
}
// What an old console's game came on; the Mega Drive's is near enough for the ones not drawn.
inline media_relief::Shape consoleShape(std::string_view origin) {
    using media_relief::Shape;
    struct Entry { std::string_view id; Shape shape; };
    static constexpr Entry entries[]{{"n64", Shape::n64}, {"snes", Shape::snes}, {"nes", Shape::nes}, {"gb", Shape::gameboy}, {"gbc", Shape::gbc}, {"gba", Shape::gba}, {"amiga", Shape::floppy35},
        {"ds", Shape::ds}, {"3ds", Shape::n3ds}, {"atari2600", Shape::atari}, {"pce", Shape::hucard}, {"psp", Shape::umd}, {"switch", Shape::card}, {"switch2", Shape::card}, {"vita", Shape::vita}};
    for (const auto& entry : entries) if (entry.id == origin) return entry.shape;
    return Shape::mega;
}
inline Medium consoleMedium(std::string_view origin) {
    for (const std::string_view id : {"n64", "snes", "nes", "gb", "gbc", "gba", "ds", "3ds", "vb", "genesis", "s32x", "gg", "atari2600", "switch", "switch2", "vita", "psp", "pce", "amiga"})
        if (id == origin) return Medium::cartridge;
    for (const std::string_view id : {"pc", "mobile", "arcade", "other"}) if (id == origin) return Medium::package;
    return Medium::disc;
}

struct Layout {
    float width = 1600, height = 900;
    float side = 0.40f; // The left part of the card.
    bool wide = false;  // State::wide.

    static constexpr float button_height = 50, button_gap = 12, row_gap = 8;
    float margin() const { return std::clamp(width * 0.07f, 40.0f, 124.0f); }

    // ---- The game's page ----
    Rect poster() const {
        if (wide) { const float w = std::min(560.0f, std::round(width * 0.36f)); return {margin(), 116, margin() + w, 116 + std::round(w * 9 / 16)}; }
        const float h = std::clamp(height - 290.0f, 240.0f, 500.0f), w = std::round(h / 1.5f);
        return {margin(), 116, margin() + w, 116 + h};
    }
    float contentLeft() const { return poster().right + 52; }
    float contentRight() const { return width - margin(); }
    bool sideFacts() const { return !wide && contentRight() - contentLeft() > 860; }
    float textRight() const { return sideFacts() ? contentRight() - 356 : contentRight(); }
    // The height a text needs at this width, by its length (the drawing trims what still would not fit).
    static float textHeight(const std::wstring& text, float width, float character, float line, int most) {
        int lines = 0;
        for (size_t at = 0; at <= text.size();) {
            const auto end = std::min(text.find(L'\n', at), text.size());
            lines += std::max(1, static_cast<int>(std::ceil(static_cast<float>(end - at) * character / std::max(1.0f, width))));
            at = end + 1;
        }
        return text.empty() ? 0 : static_cast<float>(std::min(lines, most)) * line;
    }
    float titleTop() const { return poster().top; }
    float buttonsTop() const { return titleTop() + 196; }

    // ---- The installer's card ----
    Rect panel() const {
        const float w = std::min(1220.0f, width - 64), h = std::min(700.0f, height - 72);
        return {(width - w) * 0.5f, (height - h) * 0.5f, (width + w) * 0.5f, (height + h) * 0.5f};
    }
    Rect stage() const { const auto p = panel(); return {p.left, p.top, p.left + std::round((p.right - p.left) * side), p.bottom}; } // The disc's half.
    float formLeft() const { return stage().right + 36; }
    float formRight() const { return panel().right - 36; }

    Rect back(const State& state) const {
        if (state.panel()) { const auto p = panel(); return {p.right - 64, p.top + 20, p.right - 20, p.top + 64}; }
        return {margin(), 40, margin() + 48, 88};
    }

    static float buttonWidth(const Button& button) { return std::clamp(58.0f + static_cast<float>(button.label.size()) * 10.4f, 128.0f, 360.0f); }
    Rect button(const State& state, int index) const {
        const bool panel_stage = state.panel();
        const float left = panel_stage ? formLeft() : contentLeft(), right = panel_stage ? formRight() : textRight();
        float x = left; int line = 0;
        Rect box{};
        for (int i = 0; i <= index && i < static_cast<int>(state.buttons.size()); ++i) {
            const float w = std::min(buttonWidth(state.buttons[static_cast<size_t>(i)]), right - left);
            if (i && x + w > right) { x = left; ++line; }
            box = {x, static_cast<float>(line) * (button_height + button_gap), x + w, 0};
            x += w + button_gap;
        }
        const float top = panel_stage ? panel().bottom - 32 - buttonsHeight(state) : buttonsTop();
        box.top += top; box.bottom = box.top + button_height;
        return box;
    }
    float buttonsHeight(const State& state) const {
        const float left = state.panel() ? formLeft() : contentLeft(), right = state.panel() ? formRight() : textRight();
        float x = left; int lines = state.buttons.empty() ? 0 : 1;
        for (size_t i = 0; i < state.buttons.size(); ++i) {
            const float w = std::min(buttonWidth(state.buttons[i]), right - left);
            if (i && x + w > right) { x = left; ++lines; }
            x += w + button_gap;
        }
        return lines ? static_cast<float>(lines) * (button_height + button_gap) - button_gap : 0;
    }

    // Status and progress bar: beneath the page's buttons, or as a compact card directly under the panel's rows.
    float statusHeight(const State& state) const {
        if (!state.panel()) return textHeight(state.status, textRight() - contentLeft(), 7.6f, 22, 3) + (state.progress != -1 ? 24.0f : 2.0f);
        if (state.progress != -1) return 74.0f;
        if (state.brief) return 44.0f;
        const float lines = textHeight(state.status, formRight() - formLeft() - 64, 7.8f, 22, 2);
        return std::clamp(lines + 26.0f, 48.0f, 68.0f);
    }
    Rect status(const State& state) const {
        if (state.panel()) {
            const float h = statusHeight(state);
            const float limit = panel().bottom - 32 - buttonsHeight(state) - 16;
            const float rows_end = state.rows.empty() ? panel().top + 126
                : panel().top + 126 + static_cast<float>(state.rows.size()) * (rowHeight(state) + row_gap) - row_gap;
            const float top = std::min(rows_end + 12.0f, limit - h);
            return {formLeft(), top, formRight(), top + h};
        }
        const float top = buttonsTop() + buttonsHeight(state) + 18;
        return {contentLeft(), top, textRight(), top + statusHeight(state)};
    }
    // With its steps on it the card says all of this under them.
    bool hasStatus(const State& state) const { return !(state.panel() && !state.steps.empty()) && (!state.status.empty() || state.progress != -1); }
    Rect description(const State& state) const {
        const float top = hasStatus(state) ? status(state).bottom + 14 : buttonsTop() + buttonsHeight(state) + 26;
        return {contentLeft(), top, textRight(), std::min(top + textHeight(state.description, textRight() - contentLeft(), 8.6f, 25, state.rows.empty() ? 12 : 6), height - 60)};
    }
    static constexpr float fact_line = 40;
    Rect facts(const State& state) const {
        if (wide) { const auto p = poster(); return {p.left, p.bottom + 24, p.right, p.bottom + 24 + 20 + fact_line * static_cast<float>(state.facts.size())}; }
        const float top = poster().top;
        return {contentRight() - 320, top, contentRight(), std::min(height - 56, top + 28 + 50 * static_cast<float>(state.facts.size()))};
    }

    // ---- Rows ----
    float rowHeight(const State& state) const { return state.stage == Stage::files || state.stage == Stage::settings ? 78.0f : 60.0f; }
    Rect list(const State& state) const {
        if (state.panel()) {
            const float limit = panel().bottom - 32 - buttonsHeight(state) - 16 - (hasStatus(state) ? statusHeight(state) + 12 : 0);
            return {formLeft(), panel().top + 126, formRight(), limit};
        }
        const auto d = description(state);
        return {d.left, d.bottom + 22, d.right, height - 76}; // Clear of the button hints.
    }
    int visible(const State& state) const {
        const auto r = list(state);
        return std::max(1, static_cast<int>((r.bottom - r.top + row_gap) / (rowHeight(state) + row_gap)));
    }
    int lastFirst(const State& state) const { return std::max(0, static_cast<int>(state.rows.size()) - visible(state)); }
    bool shown(const State& state, int row) const { return row >= state.first && row < state.first + visible(state) && row < static_cast<int>(state.rows.size()); }
    Rect row(const State& state, int index) const {
        const auto r = list(state);
        const float y = r.top + static_cast<float>(index - state.first) * (rowHeight(state) + row_gap);
        return {r.left, y, r.right, y + rowHeight(state)};
    }

    int hit(const State& state, float x, float y) const {
        if (back(state).contains(x, y)) return focus_back;
        for (int i = 0; i < static_cast<int>(state.buttons.size()); ++i) if (button(state, i).contains(x, y)) return i;
        for (int i = 0; i < static_cast<int>(state.rows.size()); ++i)
            if (shown(state, i) && state.rows[static_cast<size_t>(i)].actionable() && row(state, i).contains(x, y)) return focus_rows + i;
        return -2;
    }

    // Where the focus goes from here; the same place when there is nothing that way.
    int step(const State& state, int dx, int dy) const {
        const int buttons = static_cast<int>(state.buttons.size()), rows = static_cast<int>(state.rows.size());
        const auto row_from = [&](int at, int direction) { for (int i = at; i >= 0 && i < rows; i += direction) if (state.rows[static_cast<size_t>(i)].actionable()) return i; return -1; };
        const int current = state.focus;
        if (current >= focus_rows) {
            if (!dy) return dx < 0 && !state.panel() ? focus_back : current;
            if (const int next = row_from(current - focus_rows + dy, dy); next >= 0) return focus_rows + next;
            const bool to_buttons = state.panel() ? dy > 0 : dy < 0; // The card's buttons are under its rows, the page's above.
            return to_buttons && buttons ? 0 : to_buttons ? focus_back : state.panel() ? focus_back : current;
        }
        if (current == focus_back) {
            if (dy > 0 || (dx && !state.panel())) {
                if (state.panel()) if (const int next = row_from(0, 1); next >= 0) return focus_rows + next;
                return buttons ? 0 : current;
            }
            return current;
        }
        if (dx) {
            const int next = current + (dx < 0 ? -1 : 1);
            return next < 0 ? (state.panel() ? current : focus_back) : next < buttons ? next : current;
        }
        // Between the lines of buttons first.
        const auto here = button(state, current);
        int beside = -1; float nearest = 1e9f;
        for (int i = 0; i < buttons; ++i) {
            const auto box = button(state, i);
            if (dy > 0 ? box.top <= here.top : box.top >= here.top) continue;
            const float distance = std::abs((box.left + box.right) - (here.left + here.right)) + std::abs(box.top - here.top) * 4;
            if (distance < nearest) { nearest = distance; beside = i; }
        }
        if (beside >= 0) return beside;
        if (state.panel() == (dy < 0)) if (const int next = row_from(state.panel() ? rows - 1 : 0, state.panel() ? -1 : 1); next >= 0) return focus_rows + next;
        return dy < 0 ? focus_back : current;
    }
    void reveal(State& state) const { // The focused row inside the list.
        if (state.focus >= focus_rows) {
            const int row = state.focus - focus_rows, count = visible(state);
            if (row < state.first) state.first = row;
            if (row >= state.first + count) state.first = row - count + 1;
            if (row > 0 && row == state.first && state.rows[static_cast<size_t>(row - 1)].heading && count > 1) --state.first;
        }
        state.first = std::clamp(state.first, 0, lastFirst(state));
    }
};
}
