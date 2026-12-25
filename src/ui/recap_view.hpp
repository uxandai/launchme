#pragma once
// Podsumowanie: a month or a year of play as a short upright film (src/app/recap.cpp builds it, recap_renderer.cpp
// draws it), opened from the profile. The scenes with what they say, their times and the geometry around the stage.
// Pure: the launcher, the renderer, the film's file and the tests share it.
#include "settings_view.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace recap_ui {
using settings_ui::Rect;
inline constexpr float canvas_w = 1080, canvas_h = 1920; // What a phone shows whole.
inline constexpr size_t no_image = static_cast<size_t>(-1);
inline constexpr size_t max_top = 5, max_trophies = 3;

enum class Kind { opening, hours, first, top, trophies, days, facts, closing };
// The coloured cards between the scenes: paper and ink.
struct Paint { float r, g, b, ink; }; // ink: 0 dark, 1 white.
inline constexpr std::array<Paint, 5> paints{{{0.957f, 0.957f, 0.945f, 0}, {0.969f, 0.902f, 0.102f, 0}, {1.0f, 0.290f, 0.180f, 1}, {0.361f, 0.345f, 1.0f, 1}, {0.180f, 0.839f, 0.549f, 0}}};

struct Line {
    std::wstring title, value;
    std::wstring extra;                          // trophies: how many players have it.
    float share = 0;                             // Its bar, of the longest.
    size_t poster = no_image, cover = no_image;  // Pictures: the upright one, else the square one.
};
struct Scene {
    Kind kind = Kind::opening;
    std::wstring card;         // The words on the coloured card before it; empty: no card.
    int paint = 0;             // Of the card.
    std::wstring title, text, note;
    int number = 0;            // hours, trophies: counts up to it.
    std::vector<Line> lines;   // Games, achievements, or numbers with their names.
    std::vector<float> bars;   // days: each one's share of the longest.
    int best = -1;             // The highlighted bar.
};

// Seconds: the quick film's movements, slower.
inline constexpr float card_for = 1.7f, slats_for = 0.42f, gate_for = 0.75f, word_step = 0.09f, word_for = 0.62f;
inline float body(Kind kind) {
    switch (kind) {
    case Kind::opening: return 2.9f;
    case Kind::top: case Kind::facts: return 4.4f;
    case Kind::trophies: return 5.2f;
    case Kind::days: return 4.2f;
    default: return 3.8f;
    }
}
inline float length(const Scene& scene) { return (scene.card.empty() ? 0.0f : card_for) + body(scene.kind); }
inline float total(const std::vector<Scene>& scenes) { float sum = 0; for (const auto& scene : scenes) sum += length(scene); return sum; }
struct Place { size_t scene = 0; float time = 0; }; // Within the scene, its card included.
inline Place place(const std::vector<Scene>& scenes, float time) {
    for (size_t i = 0; i < scenes.size(); ++i) {
        const float long_ = length(scenes[i]);
        if (time < long_ || i + 1 == scenes.size()) return {i, std::clamp(time, 0.0f, long_)};
        time -= long_;
    }
    return {};
}
inline float starts(const std::vector<Scene>& scenes, size_t index) { float sum = 0; for (size_t i = 0; i < index && i < scenes.size(); ++i) sum += length(scenes[i]); return sum; }

inline constexpr int film_fps = 30;
struct State {
    bool open = false, paused = false;
    float alpha = 0, time = 0;
    std::vector<std::wstring> choices; // The months and years there are, newest first.
    int choice = 0;
    std::vector<Scene> scenes;         // Empty: nothing to tell yet.
    float saving = -1;                 // 0…1 while the film is written.
    std::vector<float> film;           // Its moments to be drawn with this frame (Renderer::takeRecapFilm).
};

inline float clamp01(float t) { return std::clamp(t, 0.0f, 1.0f); }
inline float in3(float t) { t = clamp01(t); return t * t * t; }
inline float out3(float t) { return 1 - in3(1 - clamp01(t)); }
inline float out5(float t) { const float u = 1 - clamp01(t); return 1 - u * u * u * u * u; }
inline float smooth(float t) { t = clamp01(t); return t * t * (3 - 2 * t); }
inline float spring(float t, float over = 1.4f) { t = clamp01(t) - 1; return 1 + (over + 1) * t * t * t + over * t * t; }

// Around the stage: the upright film in the middle, the months at its left, the buttons at its right.
struct Layout {
    float width = 1600, height = 900;
    static constexpr float choice_h = 46, choice_gap = 8, choices_shown = 9;
    Rect stage() const { const float h = height - 56, w = h * canvas_w / canvas_h; return {(width - w) * 0.5f, 28, (width + w) * 0.5f, 28 + h}; }
    bool sides() const { return stage().left >= 250; } // Room beside it.
    Rect close() const { return {40, 28, 88, 76}; }
    int first(int choice, int count) const { return std::clamp(choice - 4, 0, std::max(0, count - static_cast<int>(choices_shown))); }
    Rect choice(int row) const {
        const float right = stage().left - 40, left = std::max(40.0f, right - 280), top = 150 + static_cast<float>(row) * (choice_h + choice_gap);
        return {left, top, right, top + choice_h};
    }
    Rect button(int index) const { const float left = stage().right + 40, top = 150 + static_cast<float>(index) * 60; return {left, top, std::min(width - 40, left + 280), top + 52}; }
};
}
