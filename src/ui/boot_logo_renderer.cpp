// launchme's logo at the start of Tryb TV (boot_logo.hpp has its times): the arch is drawn by a point of
// light, the threshold slides in, the letters come one by one; then it goes to black and the screen behind
// comes out of it.
#include "renderer.hpp"
#include "boot_logo.hpp"
#include "exit_effects.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

using Microsoft::WRL::ComPtr;
using exit_effects::ease;

namespace {
constexpr float pi_f = std::numbers::pi_v<float>;
// The symbol in res/launchme_logo.svg's units: legs 56 wide on a line of radius 72 about (128, 128).
constexpr float leg_left = 56, leg_right = 200, foot = 228, arc_y = 128, arc_r = 72, leg = foot - arc_y, line_width = 56;
constexpr float arch_length = leg + pi_f * arc_r + leg;
D2D1_POINT_2F along(float distance) {
    if (distance <= leg) return {leg_left, foot - distance};
    if (distance >= arch_length - leg) return {leg_right, arc_y + (distance - (arch_length - leg))};
    const float angle = pi_f - (distance - leg) / arc_r;
    return {128 + arc_r * std::cos(angle), arc_y - arc_r * std::sin(angle)};
}
// Each letter's own stretch of the name, in the same units.
constexpr std::pair<float, float> letters[] = {{286, 316}, {321, 412}, {417, 512}, {516, 611}, {614, 711}, {714, 809}, {814, 956}, {959, 1058}};
}

void Renderer::drawBootLogo(float seconds) {
    const OwnColours own(*this);
    namespace b = boot_logo;
    if (seconds >= b::total) return;
    const auto screen = D2D1::Matrix3x2F::Scale(viewport_.scale, viewport_.scale);
    target_->SetTransform(screen);
    const float width = viewport_.width, height = viewport_.height;
    // Black, and out of it: nothing of the logo is left by then.
    if (seconds >= b::opens) {
        brush(D2D1::ColorF(0, 0, 0, 1 - ease((seconds - b::opens) / (b::total - b::opens))));
        target_->FillRectangle(D2D1::RectF(0, 0, width, height), solid_.Get());
        return;
    }
    // The symbol alone in the middle, then the whole logo (28..1053 units).
    const float unit = std::min(height * 0.17f / 200, width * 0.6f / 1025);
    const float named = ease((seconds - b::letters + 0.06f) / 0.36f);
    const float middle = std::lerp(128.0f, 540.0f, named);
    const float x = width * 0.5f - middle * unit, y = height * 0.5f - 128 * unit;
    const auto placed = D2D1::Matrix3x2F::Scale(unit, unit) * D2D1::Matrix3x2F::Translation(x, y) * screen;

    brush(D2D1::ColorF(0.020f, 0.022f, 0.030f));
    target_->FillRectangle(D2D1::RectF(0, 0, width, height), solid_.Get());

    // The arch, as far as the light has come.
    target_->SetTransform(placed);
    const float drawn = arch_length * ease(seconds / b::arch);
    const auto accent = uiAccent();
    // The soft light of the point that draws it, under the shape.
    const auto light = [&](D2D1_POINT_2F at, float radius, float strength, float white) {
        if (strength <= 0.004f) return;
        const auto shade = [&](float alpha) {
            return D2D1::ColorF(std::lerp(accent.r, 1.0f, white), std::lerp(accent.g, 1.0f, white), std::lerp(accent.b, 1.0f, white), alpha * strength);
        };
        const D2D1_GRADIENT_STOP data[] = {{0, shade(1)}, {0.18f, shade(0.62f)}, {0.40f, shade(0.25f)}, {0.68f, shade(0.06f)}, {1, shade(0)}};
        ComPtr<ID2D1GradientStopCollection> stops;
        ComPtr<ID2D1RadialGradientBrush> glow;
        if (SUCCEEDED(createStops(data, 5, stops.GetAddressOf())) &&
            SUCCEEDED(target_->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties(at, {}, radius, radius), stops.Get(), glow.GetAddressOf())))
            target_->FillEllipse(D2D1::Ellipse(at, radius, radius), glow.Get());
    };
    const float lit = ease(seconds / 0.12f) * (1 - ease((seconds - b::arch) / 0.35f));
    light(along(drawn), 170, 0.55f * lit, 0.45f);
    const auto ink = D2D1::ColorF(0.965f, 0.970f, 0.980f);
    if (drawn > 1) {
        ComPtr<ID2D1PathGeometry> path;
        ComPtr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(factory_->CreatePathGeometry(path.GetAddressOf())) && SUCCEEDED(path->Open(sink.GetAddressOf()))) {
            // Its two edges, outer there and inner back: a filled shape, whole from the first step.
            const auto edge = [&](float distance, float side) {
                const auto p = along(distance);
                if (distance <= leg) return D2D1::Point2F(p.x - side, p.y);
                if (distance >= arch_length - leg) return D2D1::Point2F(p.x + side, p.y);
                const float angle = pi_f - (distance - leg) / arc_r;
                return D2D1::Point2F(p.x + side * std::cos(angle), p.y - side * std::sin(angle));
            };
            constexpr int steps = 96;
            sink->BeginFigure(edge(0, line_width * 0.5f), D2D1_FIGURE_BEGIN_FILLED);
            for (int i = 1; i <= steps; ++i) sink->AddLine(edge(drawn * static_cast<float>(i) / steps, line_width * 0.5f));
            for (int i = steps; i >= 0; --i) sink->AddLine(edge(drawn * static_cast<float>(i) / steps, -line_width * 0.5f));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            if (SUCCEEDED(sink->Close())) { brush(ink); target_->FillGeometry(path.Get(), solid_.Get()); }
        }
        if (const float slid = ease((seconds - b::threshold) / b::threshold_for); slid > 0) {
            brush(ink);
            target_->FillRectangle(D2D1::RectF(83, 172, 84 + 44 * slid, foot), solid_.Get());
        }
        light(along(drawn), 62, 0.95f * lit, 1); // The point itself, over the shape's end.
    }

    // The name, letter by letter.
    target_->SetTransform(screen);
    if (seconds > b::letters) {
        int index = 0;
        for (const auto& [from, to] : letters) {
            const float come = ease((seconds - b::letters - b::letter_step * static_cast<float>(index++)) / b::letter_for);
            const float alpha = come;
            if (alpha <= 0.004f) continue;
            const float drop = (1 - come) * 34 * unit;
            target_->PushAxisAlignedClip(D2D1::RectF(x + from * unit, y, x + to * unit, y + 256 * unit), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            drawLaunchmeLogo(x + 28 * unit, y + 128 * unit + drop, 200 * unit, D2D1::ColorF(ink.r, ink.g, ink.b, alpha), false);
            target_->PopAxisAlignedClip();
        }
    }
    // Away, all of it at once: its parts overlap, so none is drawn see-through.
    target_->SetTransform(screen);
    if (const float leaving = ease((seconds - b::leaves) / b::leaves_for); leaving > 0) {
        brush(D2D1::ColorF(0, 0, 0, leaving));
        target_->FillRectangle(D2D1::RectF(0, 0, width, height), solid_.Get());
    }
}
