// Renderer: the shared parts of every screen (components.hpp), in Tryb TV's and the desktop window's sizes.
#include "components.hpp"
#include "desktop_view.hpp"
#include "renderer.hpp"

#include <algorithm>
#include <cmath>

using palette::gray;

D2D1_COLOR_F Renderer::toneInk(ui::Tone tone, float alpha) const {
    switch (tone) {
    case ui::Tone::accent: return uiAccent(alpha);
    case ui::Tone::good: return palette::good(alpha);
    case ui::Tone::gold: return palette::gold(alpha);
    case ui::Tone::danger: return palette::danger(alpha);
    default: return gray(0.80f, alpha);
    }
}

// The dark interface lifts a card with a veil of white; the light one's page is grey and its cards white.
D2D1_COLOR_F Renderer::cardFill(float alpha) const {
    return flipped() ? gray(0.16f, 0.72f * alpha) : gray(1, 0.036f * alpha);
}

D2D1_COLOR_F Renderer::cardLift(float veil, float alpha, float hover, float lift) const {
    return flipped() ? cardFill(alpha * (1 - 0.55f * hover)) : gray(1, (veil + lift * hover) * alpha);
}

void Renderer::draw(const ui::Card& card) {
    if (card.alpha <= 0.003f) return;
    desktopFill(card.r, card.radius, cardFill(card.alpha));
    if (flipped()) desktopStroke(card.r, card.radius, gray(1, 0.07f * card.alpha));
    if (card.lit > 0.003f) desktopFill(card.r, card.radius, gray(1, (flipped() ? 0.07f : 0.10f) * card.lit * card.alpha));
}

void Renderer::draw(const ui::Bar& bar) {
    if (bar.right <= bar.left + 1 || bar.alpha <= 0.003f) return;
    const float half = bar.height * 0.5f, width = bar.right - bar.left;
    desktopFill({bar.left, bar.y - half, bar.right, bar.y + half}, half, gray(1, (bar.faint ? 0.06f : 0.14f) * bar.alpha));
    if (bar.faint) return;
    float from = bar.left, to = bar.left + width * std::clamp(bar.value, 0.0f, 1.0f);
    if (bar.value < 0) {
        const float light = width * 0.26f;
        from = bar.left + (width - light) * (0.5f + 0.5f * std::sin(elapsed_ * 2.2f));
        to = from + light;
        ui_animating_ = true;
    } else if (bar.value > 0) to = std::max(to, bar.left + bar.height); // A little is not nothing.
    if (to <= from) return;
    auto ink = bar.ink.value_or(uiAccent());
    ink.a *= bar.alpha;
    desktopFill({from, bar.y - half, to, bar.y + half}, half, ink);
}

void Renderer::draw(const ui::Slider& slider) {
    const float half = slider.focused && !desktop_style_ ? 3.0f : 2.0f, level = std::clamp(slider.level, 0.0f, 1.0f);
    draw(ui::Bar{.left = slider.left, .right = slider.right, .y = slider.y, .value = level, .height = 2 * half, .alpha = slider.alpha,
                 .ink = slider.muted ? gray(0.47f) : uiAccent(), .faint = !slider.available});
    if (!slider.available) return;
    for (int step = 0; slider.steps > 1 && step < slider.steps; ++step) {
        const float x = std::lerp(slider.left, slider.right, static_cast<float>(step) / static_cast<float>(slider.steps - 1));
        desktopFill({x - 1, slider.y - 5, x + 1, slider.y + 5}, 1, gray(0.7f, slider.alpha));
    }
    const float x = std::lerp(slider.left, slider.right, level), radius = slider.focused ? 8.5f : desktop_style_ ? 7.0f : 6.0f;
    if (flipped()) { // A white knob with an edge, as every light system has it.
        const OwnColours own(*this);
        brush(gray(0, 0.16f * slider.alpha)); target_->FillRoundedRectangle(corners::round(D2D1::Point2F(x, slider.y + 1), radius + 1), solid_.Get());
    }
    brush(flipped() ? gray(0.16f, slider.alpha) : gray(0.96f, slider.alpha));
    target_->FillRoundedRectangle(corners::round(D2D1::Point2F(x, slider.y), radius), solid_.Get());
}

void Renderer::draw(const ui::Switch& s) {
    const float height = desktop_style_ ? 20.0f : 28.0f, width = desktop_style_ ? 36.0f : 52.0f;
    desktopSwitch({s.right - width, s.y - height * 0.5f, s.right, s.y + height * 0.5f}, s.on, s.locked, s.hover);
}

void Renderer::draw(const ui::Check& check) {
    const auto fill = toneInk(check.tone, check.alpha);
    brush(fill);
    target_->FillRoundedRectangle(corners::round(D2D1::Point2F(check.x, check.y), check.radius), solid_.Get());
    desktopGlyph(desktop_ui::glyph::check, check.x, check.y, check.radius * 0.92f, inkOn(toneInk(check.tone, 1), check.alpha));
}

float Renderer::chipWidth(const ui::Chip& chip) {
    auto* const font = chip.font ? chip.font : desktop_style_ ? desktop_small_font_.Get() : friend_status_font_.Get();
    return std::min(chip.max_width, std::ceil(textAdvance(std::wstring(chip.text), font)) + (desktop_style_ ? 18.0f : 22.0f));
}

float Renderer::draw(const ui::Chip& chip) {
    if (chip.text.empty()) return 0;
    auto* const font = chip.font ? chip.font : desktop_style_ ? desktop_small_font_.Get() : friend_status_font_.Get();
    const float width = chipWidth(chip), height = chip.height > 0 ? chip.height : desktop_style_ ? 20.0f : 26.0f;
    const ui::Rect r{chip.left, chip.y - height * 0.5f, chip.left + width, chip.y + height * 0.5f};
    const float radius = height * 0.5f;
    const std::optional<OwnColours> own = chip.tone == ui::Tone::plate ? std::optional<OwnColours>(std::in_place, *this) : std::nullopt;
    auto ink = toneInk(chip.tone, chip.alpha);
    if (chip.tone == ui::Tone::plate) {
        desktopFill(r, radius, D2D1::ColorF(0.04f, 0.05f, 0.06f, 0.76f * chip.alpha));
        ink = gray(0.95f, chip.alpha);
    } else if (chip.solid) {
        desktopFill(r, radius, ink);
        ink = inkOn(toneInk(chip.tone, 1), chip.alpha);
    } else if (chip.outline) {
        desktopStroke(r, radius, gray(1, (0.16f + 0.08f * chip.hover) * chip.alpha));
    } else {
        auto fill = chip.tone == ui::Tone::neutral ? gray(1, 0.09f + 0.05f * chip.hover) : toneInk(chip.tone, 0.16f + 0.12f * chip.hover);
        fill.a *= chip.alpha;
        desktopFill(r, radius, fill);
    }
    textLine(std::wstring(chip.text), r.left + 6, chip.y, width - 12, font, ink, DWRITE_TEXT_ALIGNMENT_CENTER);
    return width;
}

void Renderer::draw(const ui::Scrollbar& bar) {
    const float length = bar.bottom - bar.top;
    if (bar.range <= 0.001f || length <= 8 || bar.alpha <= 0.003f) return;
    const float page = bar.page > 0 ? bar.page : length;
    const float thumb = std::clamp(length * page / (page + bar.range), std::min(length, 28.0f), length);
    const float y = bar.top + (length - thumb) * std::clamp(bar.offset / bar.range, 0.0f, 1.0f);
    desktopFill({bar.x, y, bar.x + 4, y + thumb}, 2, gray(1, (bar.hover ? 0.42f : 0.24f) * bar.alpha));
}
