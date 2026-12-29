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
    desktopSwitch({s.right - width, s.y - height * 0.5f, s.right, s.y + height * 0.5f}, s.on, s.locked, s.hover, s.key);
}

void Renderer::draw(const ui::Check& check) {
    const auto fill = toneInk(check.tone, check.alpha);
    brush(fill);
    target_->FillRoundedRectangle(corners::round(D2D1::Point2F(check.x, check.y), check.radius), solid_.Get());
    desktopGlyph(desktop_ui::glyph::check, check.x, check.y, check.radius * 0.92f, inkOn(toneInk(check.tone, 1), check.alpha));
}

namespace {
// The room a chip's lamp or icon takes before its words.
float chipDot(const ui::Chip& chip) { return chip.icon ? std::round(std::max(chip.height, 20.0f) * 0.52f) + 6 : chip.dot ? std::round(std::max(chip.height, 20.0f) * 0.30f) + 5 : 0.0f; }
}

float Renderer::chipWidth(const ui::Chip& chip) {
    auto* const font = chip.font ? chip.font : desktop_style_ ? desktop_small_font_.Get() : friend_status_font_.Get();
    return std::min(chip.max_width, std::ceil(textAdvance(std::wstring(chip.text), font)) + (desktop_style_ ? 18.0f : 22.0f) + chipDot(chip));
}

float Renderer::draw(const ui::Chip& chip) {
    if (chip.text.empty()) return 0;
    auto* const font = chip.font ? chip.font : desktop_style_ ? desktop_small_font_.Get() : friend_status_font_.Get();
    const float width = chipWidth(chip), height = chip.height > 0 ? chip.height : desktop_style_ ? 20.0f : 26.0f;
    const ui::Rect r{chip.left, chip.y - height * 0.5f, chip.left + width, chip.y + height * 0.5f};
    const float radius = height * 0.5f;
    const OwnColours own(*this, own_colours_ || chip.tone == ui::Tone::plate);
    auto ink = toneInk(chip.tone, chip.alpha);
    if (chip.tint) { ink = *chip.tint; ink.a *= chip.alpha; }
    if (chip.tone == ui::Tone::plate) {
        desktopFill(r, radius, D2D1::ColorF(0.04f, 0.05f, 0.06f, 0.76f * chip.alpha));
        ink = gray(0.95f, chip.alpha);
    } else if (chip.solid) {
        desktopFill(r, radius, ink);
        ink = inkOn(toneInk(chip.tone, 1), chip.alpha);
    } else if (chip.outline) {
        desktopStroke(r, radius, gray(1, (0.16f + 0.08f * chip.hover) * chip.alpha));
    } else {
        auto fill = chip.tint ? D2D1_COLOR_F(D2D1::ColorF(chip.tint->r, chip.tint->g, chip.tint->b, 0.16f + 0.12f * chip.hover)) : chip.tone == ui::Tone::neutral ? gray(1, 0.09f + 0.05f * chip.hover) : toneInk(chip.tone, 0.16f + 0.12f * chip.hover);
        fill.a *= chip.alpha;
        desktopFill(r, radius, fill);
    }
    const float lamp = chipDot(chip);
    if (chip.icon) {
        const float size = std::round(std::max(height, 20.0f) * 0.52f);
        desktopGlyph(chip.icon, r.left + (desktop_style_ ? 8.0f : 10.0f) + size * 0.5f, chip.y, size, ink);
    } else if (chip.dot) {
        const float size = std::max(2.8f, height * 0.13f), x = r.left + (desktop_style_ ? 9.0f : 11.0f) + size;
        auto light = *chip.dot; light.a *= chip.alpha;
        brush(light); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x, chip.y), size, size), solid_.Get());
    }
    textLine(std::wstring(chip.text), r.left + 6 + lamp, chip.y, width - 12 - lamp, font, ink, DWRITE_TEXT_ALIGNMENT_CENTER);
    return width;
}

void Renderer::draw(const ui::Pick& pick) {
    const auto& r = pick.r;
    const float radius = (r.bottom - r.top) * 0.5f, alpha = pick.alpha * (pick.available ? 1.0f : 0.45f);
    auto* const font = pick.font ? pick.font : desktop_style_ ? desktop_small_font_.Get() : settings_body_font_.Get();
    D2D1_COLOR_F ink = gray(std::lerp(0.80f, 0.96f, pick.hover), alpha);
    if (pick.focused && !desktop_style_) ink = drawButton(D2D1::RectF(r.left, r.top, r.right, r.bottom), 1, pick.alpha, false, false, pick.available);
    else if (pick.selected) {
        auto fill = toneInk(pick.tone, 1);
        ink = inkOn(fill, alpha);
        fill.a = alpha * (0.92f + 0.08f * pick.hover);
        desktopFill(r, radius, fill);
    } else {
        desktopFill(r, radius, gray(1, (0.06f + 0.06f * pick.hover) * alpha));
        desktopStroke(r, radius, gray(1, (0.10f + 0.06f * pick.hover) * alpha));
    }
    if (pick.focused && desktop_style_) desktopFocusRing(r, radius);
    const float y = (r.top + r.bottom) * 0.5f, glyph = desktop_style_ ? 13.0f : 17.0f;
    float left = r.left + 8, right = r.right - 8;
    if (pick.icon) { // The picture and the words in the middle together.
        const std::wstring words(pick.text);
        const float words_width = words.empty() ? 0 : std::min(textAdvance(words, font), right - left - glyph - 8);
        const float start = (r.left + r.right - glyph - (words.empty() ? 0 : 8 + words_width)) * 0.5f;
        desktopGlyph(pick.icon, start + glyph * 0.5f, y, glyph, ink);
        left = start + glyph + 8; right = left + words_width + 2;
        if (!words.empty()) labelLine(words, left, y, right - left, font, ink); // As wide as they are, unless the pick is narrower.
        return;
    }
    labelLine(std::wstring(pick.text), left, y, right - left, font, ink, DWRITE_TEXT_ALIGNMENT_CENTER);
}

D2D1_COLOR_F Renderer::draw(const ui::Entry& entry) {
    const auto& r = entry.r;
    const float radius = desktop_style_ ? 8.0f : (r.bottom - r.top) * 0.5f, alpha = entry.alpha;
    if (entry.focused && !entry.plate && !desktop_style_) {
        desktopFill(r, radius, focusFill(gray(0.95f, alpha)));
        return focusInk(gray(0.08f, alpha));
    }
    if (entry.danger) desktopFill(r, radius, palette::danger(0.16f * alpha));
    else {
        const float rest = entry.plate ? 0.036f : 0.0f;
        const float level = entry.focused ? (desktop_style_ ? 0.085f : 0.12f) : entry.current ? (desktop_style_ ? 0.085f : 0.07f) : std::lerp(rest, rest + 0.045f, entry.hover);
        if (level > 0.002f) desktopFill(r, radius, gray(1, level * alpha));
    }
    return gray(entry.focused || entry.current ? 0.96f : std::lerp(entry.plate ? 0.93f : desktop_style_ ? 0.80f : 0.62f, 0.96f, entry.hover), alpha);
}

void Renderer::draw(const ui::Field& field) {
    const auto& r = field.r;
    const auto around = [&](float by) { return ui::Rect{r.left - by, r.top - by, r.right + by, r.bottom + by}; };
    const float radius = desktop_style_ ? 9.0f : (r.bottom - r.top) * 0.5f;
    desktopFill(r, radius, gray(1, (field.focused ? 0.075f : 0.045f + 0.02f * field.hover) * field.alpha));
    if (field.focused) {
        desktopStroke(around(2.5f), radius + 2.5f, uiAccent(0.22f * field.alpha), 2.5f);
        desktopStroke(around(1), radius + 1, uiAccent(0.9f * field.alpha), 1.5f);
    } else if (desktop_style_) desktopSpecularRim(r, radius, (0.55f + 0.40f * field.hover) * field.alpha);
}

void Renderer::draw(const ui::Plate& plate) {
    desktopFill(plate.r, plate.radius, cardLift(0.036f, 1, plate.available ? plate.hover : 0.0f, 0.035f));
    if (plate.rim) desktopSpecularRim(plate.r, plate.radius, plate.available ? 0.50f + 0.45f * plate.hover : 0.25f);
}

void Renderer::draw(const ui::Popover& popover) {
    auto surface = desktop_theme::current().popup;
    surface.a = 1; // What is beneath (switches, sliders, bars) never shows through.
    desktopShadow(popover.r, popover.radius, 1.0f);
    desktopFill(popover.r, popover.radius, surface);
    if (desktopSeamless()) { desktopCornerGlow(popover.r, popover.radius, 0.6f); desktopSpecularRim(popover.r, popover.radius, 0.8f); }
    else desktopStroke(popover.r, popover.radius, gray(1, 0.11f));
}

D2D1_COLOR_F Renderer::draw(const ui::Select& select) {
    const auto& r = select.r;
    const float y = (r.top + r.bottom) * 0.5f, hover = select.available ? select.hover : 0.0f;
    if (select.on) desktopFill(r, 8, uiAccent(0.16f + 0.06f * hover));
    else desktopFill(r, 8, gray(1, select.available ? 0.045f + 0.04f * hover : 0.025f));
    if (select.open) desktopStroke({r.left - 1, r.top - 1, r.right + 1, r.bottom + 1}, 9, uiAccent(0.9f), 1.5f);
    else if (select.on) desktopStroke(r, 8, uiAccent(0.75f + 0.18f * hover));
    else desktopSpecularRim(r, 8, select.available ? 0.58f + 0.38f * hover : 0.30f);
    const auto ink = select.available ? gray(0.91f + 0.06f * hover) : palette::muted();
    float left = r.left + 12;
    if (select.icon) {
        desktopGlyph(select.icon, r.left + 16, y, 13, select.on ? uiAccent() : gray(0.72f + 0.16f * hover));
        left = r.left + 32;
    }
    if (!select.value.empty()) textLine(std::wstring(select.value), left, y, r.right - left - 28, desktop_font_.Get(), ink);
    desktopGlyph(desktop_ui::glyph::chevron_down, r.right - 15, y + 1, 9, select.available ? gray(0.65f + 0.15f * hover) : palette::muted());
    return ink;
}

void Renderer::draw(const ui::Tab& tab) {
    const auto& r = tab.r;
    const float radius = (r.bottom - r.top) * 0.5f;
    if (tab.current && tab.pill) {
        desktopFill(r, radius, uiAccent(0.14f));
        desktopFill(r, radius, gray(1, 0.05f));
        desktopSpecularRim(r, radius, 0.55f);
    } else if (!tab.current && tab.hover > 0.005f) desktopFill(r, radius, gray(1, 0.055f * tab.hover));
    if (!tab.text.empty())
        textLine(std::wstring(tab.text), r.left + 14, (r.top + r.bottom) * 0.5f, r.right - r.left - 24, tab.current ? desktop_strong_font_.Get() : desktop_font_.Get(),
                 tab.current ? palette::text() : gray(0.72f + 0.22f * tab.hover));
}

void Renderer::draw(const ui::IconButton& button) {
    const auto& r = button.r;
    const float level = button.active ? 0.14f : button.pressed ? 0.11f : (button.plate ? 0.04f : 0.0f) + 0.075f * button.hover;
    const float radius = std::min(8.0f, (r.bottom - r.top) * 0.25f);
    if (level > 0.002f) desktopFill(r, radius, gray(1, level * button.alpha));
    if (button.active) desktopStroke(r, radius, uiAccent(button.alpha), 1.5f);
    if (button.pressed && context_ && context_->press_seconds >= 0 && context_->press_seconds < .16f) {
        const float fade = 1 - context_->press_seconds / .16f;
        desktopFill(r, radius, gray(1, .26f * button.alpha * fade * fade));
        ui_animating_ = true;
    }
    if (!button.icon) return; // Its caller draws the picture.
    auto ink = button.ink ? *button.ink : button.active ? uiAccent() : gray(std::lerp(0.70f, 0.96f, button.hover));
    ink.a *= button.alpha;
    desktopGlyph(button.icon, (r.left + r.right) * 0.5f, (r.top + r.bottom) * 0.5f, button.size, ink, button.turn);
}

void Renderer::draw(const ui::IconTile& tile) {
    const auto& r = tile.r;
    desktopFill(r, tile.radius, gray(1, 0.055f));
    desktopStroke(r, tile.radius, gray(1, 0.11f));
    const float cx = (r.left + r.right) * 0.5f, cy = (r.top + r.bottom) * 0.5f, size = (r.right - r.left) * 0.46f;
    if (tile.glance) drawGlanceGlyph(cx, cy, size * 1.15f, gray(0.88f, 0.9f));
    else desktopGlyph(tile.icon, cx, cy, size, gray(0.88f, 0.9f));
}

void Renderer::draw(const ui::Scrollbar& bar) {
    const float length = bar.bottom - bar.top;
    if (bar.range <= 0.001f || length <= 8 || bar.alpha <= 0.003f) return;
    const float page = bar.page > 0 ? bar.page : length;
    const float thumb = std::clamp(length * page / (page + bar.range), std::min(length, 28.0f), length);
    const float y = bar.top + (length - thumb) * std::clamp(bar.offset / bar.range, 0.0f, 1.0f);
    desktopFill({bar.x, y, bar.x + 4, y + thumb}, 2, gray(1, (bar.hover ? 0.42f : 0.24f) * bar.alpha));
}
