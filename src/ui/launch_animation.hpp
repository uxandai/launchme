#pragma once
#include <algorithm>
#include <cmath>
#include <numbers>

// Starting a game: a cinematic full-screen launch stage with slow Ken Burns background motion,
// breathing game-coloured volumetric aurora glow, rising bokeh embers, an anamorphic light flare
// reveal behind the logo (or title), a multi-ring orbital loader with sonar pulse, and a frosted
// status pill. Once the game's window takes the foreground it rests behind it and fades out cleanly.
namespace launch_animation {
inline constexpr float seconds = 10.0f;      // The shortest run in front of the user.
inline constexpr float longest = 120.0f;     // A game that never shows (the session's start-up limit).
inline constexpr float bounce_seconds = 1.1f; // Kept for compatibility with any caller referencing it.
inline constexpr float fade_in = 0.50f, fade_out = 0.72f;
inline constexpr float dismiss_after = 0.6f; // The press that started the game is not a Back.
inline constexpr float dim = 0.36f;          // Base darken over the background before radial vignette.

inline float ease(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

inline float easeOutCubic(float t) {
    t = 1.0f - std::clamp(t, 0.0f, 1.0f);
    return 1.0f - t * t * t;
}

inline float easeOutQuint(float t) {
    t = 1.0f - std::clamp(t, 0.0f, 1.0f);
    return 1.0f - t * t * t * t * t;
}

// Overall stage opacity: smooth fade-in, smooth fade-out once `ending >= 0`.
inline float opacity(float age, float ending = -1.0f) {
    return ease(age / fade_in) * (ending < 0 ? 1.0f : ease((fade_out - ending) / fade_out));
}

// Exit progress [0..1] when fading out (0 while staying).
inline float exitProgress(float ending) {
    return ending < 0 ? 0.0f : ease(ending / fade_out);
}

// Background Ken Burns scale: settles from 1.09 -> 1.015 on entry, then gently breathes.
inline float backdropScale(float age, float ending = -1.0f) {
    const float a = std::max(0.0f, age);
    const float settle = 1.09f - 0.075f * easeOutCubic(a / 1.25f);
    const float breath = 0.022f * (0.5f - 0.5f * std::cos(a * 0.22f));
    return settle + breath + 0.04f * exitProgress(ending);
}

// Subtle horizontal drift of the background in pixels.
inline float backdropDriftX(float age) {
    return std::sin(std::max(0.0f, age) * 0.18f) * 8.0f;
}

// Logo / title reveal: enters slightly after the backdrop, floats up and scales cleanly into place.
inline float logo(float age) { return easeOutCubic((age - 0.16f) / 0.72f); }

inline float logoScale(float age, float ending = -1.0f) {
    return 0.88f + 0.12f * logo(age) + 0.045f * exitProgress(ending);
}

inline float logoOffsetY(float age, float ending = -1.0f) {
    const float entry = 22.0f * (1.0f - easeOutQuint((age - 0.14f) / 0.85f));
    const float float_y = std::sin(std::max(0.0f, age - 0.5f) * 1.15f) * 2.5f * logo(age);
    const float exit_y = -14.0f * exitProgress(ending);
    return entry + float_y + exit_y;
}

// Anamorphic horizontal light sweep across the center: peaks on intro and repeats gently.
inline float flarePhase(float age) {
    if (age < 0.28f) return -1.0f;
    const float intro = (age - 0.28f) / 1.25f;
    if (intro <= 1.0f) return intro;
    const float cycle = std::fmod(age - 1.53f, 5.6f);
    if (cycle >= 4.2f) return (cycle - 4.2f) / 1.4f;
    return -1.0f;
}

// Sonar ripple progress [0..1] radiating from the orbital loader every 2.4s.
inline float ripple(float age) {
    const float a = std::max(0.0f, age - 0.4f);
    return std::fmod(a, 2.4f) / 2.4f;
}

// Kept for compatibility with any caller/test inspecting dot().
struct Dot { float x, y; };
inline Dot dot(float age) {
    constexpr float turn = 2.399963f;
    const float flights = std::max(0.0f, age) / bounce_seconds;
    const float whole = std::floor(flights), t = flights - whole;
    const float from = whole * turn, to = (whole + 1) * turn;
    return {std::cos(from) * (1 - t) + std::cos(to) * t, std::sin(from) * (1 - t) + std::sin(to) * t};
}
}
