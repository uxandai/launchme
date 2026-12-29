#pragma once
// "Kto gra?": the people of this Launchme and their PIN (src/app/profiles_sign_in.cpp, src/ui/profiles_renderer.cpp).
// Tryb TV fills the screen with it; the desktop window shows a panel. Drawing and hit testing share the geometry.
#include "settings_view.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace sign_in {
// The PIN pad, as a phone's: 1-9, then erase (back when nothing is typed), 0, done.
inline constexpr int key_count = 12, key_erase = 9, key_zero = 10, key_accept = 11, longest_pin = 8;
inline constexpr int power_hit = 1000; // Launcher::signInHit: "Zasilanie".
inline int digitOf(int key) { return key >= 0 && key < 9 ? key + 1 : key == key_zero ? 0 : -1; }

struct Person { std::wstring name, note; std::string avatar; bool pin = false; };

struct View {
    std::vector<Person> people;
    std::wstring title, message, clock;
    int selected = 0, hover = -1;
    int length = 0;
    bool manual = true;
    bool pin = false;    // The chosen person's PIN is being typed.
    int typed = 0, key = 0, hover_key = -1;
    bool tv = false;     // The whole screen.
    bool opaque = false; // At the start: nothing of the last person's launcher shows through.
    float alpha = 1, pick = 0; // pick: 0 the row of people … 1 the PIN pad.
    float time = 0;
    int pressed_key = -1;
    float key_flash = 0;
    float ring_x = 0, ring_y = 0;
    bool ring_valid = false;
    std::vector<float> person_focus;
    float wrong = -1;    // Seconds since a wrong PIN.
    int wrong_dots = 0;  // How many digits it had.
    bool refused = false; // The message says that the PIN was not taken.
    bool still = false;  // Without animations: red, no shake.
    float backdrop = 0;  // The pointed person's own wallpaper (Renderer::setSignInImage, or the preview video), 0..1.
    float focus_x = 0.5f, focus_y = 0.5f; // The part of it at the screen's centre, as they chose for the game's background.
    bool video = false;
    uint32_t accent = 0; // Their colour; 0: this interface's.
    bool power = false, power_focused = false, power_hover = false; // "Zasilanie": sleep, restart or turn the computer off without coming in.
};

struct Layout {
    float width = 0, height = 0;
    int people = 1, selected = 0;
    bool tv = false, pin = false, manual = true;
    bool offers_power = false;

    // "Zasilanie" in the bottom left corner, on the line of the key hints.
    settings_ui::Rect power() const {
        if (!offers_power) return {};
        const float w = tv ? 176.0f : 140.0f, h = tv ? 48.0f : 36.0f, edge = tv ? 48.0f : 24.0f, below = tv ? 11.0f : 24.0f;
        return {edge, height - below - h, edge + w, height - below};
    }
    float disc() const { return tv ? 168.0f : 96.0f; }
    float pitch() const { return disc() + (tv ? 64.0f : 36.0f); }
    int columns() const {
        const float room = (tv ? width - 160 : panelWidth() - 64) + (pitch() - disc());
        return std::max(1, std::min(people, static_cast<int>(room / pitch())));
    }
    int rows() const { return (std::max(1, people) + columns() - 1) / columns(); }
    float rowPitch() const { return disc() + (tv ? 96.0f : 72.0f); }
    float panelWidth() const { return std::min(620.0f, width - 40); }
    float panelHeight() const { return std::min(pin ? 440.0f : 122 + rowPitch() * static_cast<float>(rows()), height - 40); }
    settings_ui::Rect panel() const {
        if (tv) return {0, 0, width, height};
        const float left = (width - panelWidth()) * 0.5f, top = (height - panelHeight()) * 0.5f;
        return {left, top, left + panelWidth(), top + panelHeight()};
    }
    float titleY() const { return tv ? height * 0.2f : panel().top + 46; }
    settings_ui::Rect person(int index) const {
        const int per_row = columns(), row = index / per_row, column = index % per_row;
        const int in_row = row == rows() - 1 ? std::max(1, people - row * per_row) : per_row;
        const float total = static_cast<float>(in_row) * pitch() - (pitch() - disc());
        const float left = (width - total) * 0.5f + static_cast<float>(column) * pitch();
        const float block = rowPitch() * static_cast<float>(rows());
        const float first = tv ? std::max(titleY() + 70, (height - block) * 0.5f) : panel().top + 96;
        const float top = first + static_cast<float>(row) * rowPitch();
        return {left, top, left + disc(), top + disc()};
    }
    // The PIN step: the person above, dots, and the pad.
    float keySize() const { return tv ? 72.0f : 50.0f; }
    float keyGap() const { return tv ? 14.0f : 10.0f; }
    float padTop() const { return tv ? height * 0.5f - 40 : panel().top + 190; }
    settings_ui::Rect face() const {
        const float size = tv ? 132.0f : 72.0f, top = tv ? height * 0.5f - 300 : panel().top + 30;
        return {(width - size) * 0.5f, top, (width + size) * 0.5f, top + size};
    }
    float dotsY() const { return padTop() - (tv ? 48.0f : 28.0f); }
    settings_ui::Rect key(int index) const {
        const float size = keySize(), gap = keyGap(), left = (width - 3 * size - 2 * gap) * 0.5f;
        const float x = left + static_cast<float>(index % 3) * (size + gap), y = padTop() + static_cast<float>(index / 3) * (size + gap);
        return {x, y, x + size, y + size};
    }
    int hitPerson(float x, float y) const {
        for (int i = 0; i < people; ++i) {
            auto r = person(i);
            r.bottom += tv ? 64 : 48; // Its name is part of it.
            if (r.contains(x, y)) return i;
        }
        return -1;
    }
    int hitKey(float x, float y) const {
        for (int i = 0; i < (manual ? key_count : key_accept); ++i) if (key(i).contains(x, y)) return i;
        return -1;
    }
};
inline Layout layoutOf(float width, float height, const View& view) {
    return {width, height, std::max(1, static_cast<int>(view.people.size())), view.selected, view.tv, view.pin, view.manual, view.power};
}
} // namespace sign_in
