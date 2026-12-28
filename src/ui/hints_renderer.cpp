// Bottom-right button hints (ViewContext::hints): glyph + label pairs on a small frosted pill.
// Pads by position: A/Cross/B(Nintendo) is the bottom face button, the launcher's accept.
#include "renderer.hpp"
#include "../platform/wifi.hpp"

#include <algorithm>
#include <cmath>

namespace {
using palette::gray;
// The pill keeps clear of the screen's edges (TVs crop a few percent with overscan): its bottom
// 15 px above the lower edge, its right 42 px from the right one.
constexpr float glyph_size = 24, gap = 8, spacing = 22, margin = 56, pill_height = 38, center_from_bottom = 34;
}

// Keycap captions for the keyboard; empty: the hint is drawn as a pad glyph.
static std::wstring keyCaption(HintButton button, bool qe) {
    switch (button) {
    case HintButton::accept: return L"Enter";
    case HintButton::back: return L"Esc";
    case HintButton::drawer: return L"Tab";
    case HintButton::home: return L"Home";
    case HintButton::shoulders: return qe ? L"Q E" : L"PgUp PgDn";
    case HintButton::type: return L"A–Z";
    case HintButton::menu: return L"Menu";
    case HintButton::search: return L"F";
    case HintButton::stick_press: return L"O";
    case HintButton::stick_left: return L"Ctrl+Z";
    case HintButton::wifi: case HintButton::battery: break;
    }
    return {};
}

static std::wstring shoulderCaption(HintDevice device) {
    return device == HintDevice::playstation ? L"L1   R1" : device == HintDevice::nintendo ? L"L   R" : L"LB   RB";
}

using Style = AppSettings::HintStyle;
// The buttons' own colours, by family (Xbox, PlayStation, Nintendo) and place: bottom, right, top, left.
constexpr uint32_t strong_colours[][4] = {
    {0x2FA84F, 0xD9382F, 0xF0B400, 0x1F7BDC},
    {0x4B7BEC, 0xE6374C, 0x12A98B, 0xDB4F9E},
    {0xF0B400, 0xD9382F, 0x1F7BDC, 0x2FA84F}
};
// Pixel Museum's shoulder buttons: one cap each, with a lip along the top.
constexpr float museum_shoulder = 31, museum_between = 5;

// The device's state among the hints: the arcs of the Wi-Fi, a battery filled as far as it is charged.
constexpr float wifi_width = 22, battery_width = 28;
static bool deviceState(const InputHint& hint) { return hint.button == HintButton::wifi || hint.button == HintButton::battery; }

float Renderer::drawDeviceState(const InputHint& hint, float x, float cy, float alpha) {
    if (hint.button == HintButton::wifi) {
        const float cx = x + wifi_width * 0.5f, base = cy + 6.5f;
        const int lit = hint.disabled ? 0 : wifi::bars(hint.level);
        if (hint.disabled) alpha = std::min(1.0f, alpha / 0.36f); // The bar dims what is switched off: these arcs are dim already.
        brush(gray(0.92f, alpha));
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, base), 1.8f, 1.8f), solid_.Get());
        for (int arc = 1; arc <= 3; ++arc) {
            // Short chords along the arc: a geometry of its own for three small lines would be a texture more.
            const float radius = 1.5f + 4.2f * static_cast<float>(arc);
            const auto ink = gray(0.92f, alpha * (arc <= lit ? 1.0f : 0.28f));
            constexpr int parts = 8;
            constexpr float from = -0.785f, step = 1.57f / parts;
            for (int i = 0; i < parts; ++i) {
                const float a = from + step * static_cast<float>(i), b = a + step;
                line(cx + std::sin(a) * radius, base - std::cos(a) * radius, cx + std::sin(b) * radius, base - std::cos(b) * radius, ink, 1.8f);
            }
        }
        if (hint.disabled) line(cx - 7, cy + 7, cx + 7, cy - 7, gray(0.92f, alpha), 1.7f); // Off: struck through.
        return wifi_width;
    }
    const auto body = D2D1::RectF(x + 0.8f, cy - 6.5f, x + 24, cy + 6.5f);
    const bool low = hint.level <= 15 && !hint.charging;
    brush(gray(0.92f, alpha * 0.8f));
    target_->DrawRoundedRectangle(D2D1::RoundedRect(body, 3.6f, 3.6f), solid_.Get(), 1.5f);
    target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x + 25.2f, cy - 2.4f, x + 27.4f, cy + 2.4f), 1, 1), solid_.Get());
    const float full = body.right - body.left - 5, width = std::max(2.0f, full * static_cast<float>(std::clamp(hint.level, 0, 100)) / 100.0f);
    brush(low ? palette::dangerStrong(alpha) : hint.charging ? palette::good(alpha) : gray(0.92f, alpha));
    target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(body.left + 2.5f, body.top + 2.5f, body.left + 2.5f + width, body.bottom - 2.5f), 1.6f, 1.6f), solid_.Get());
    if (hint.charging) { // A bolt, dark over the fill and light beside it.
        const float cx = (body.left + body.right) * 0.5f;
        const auto ink = hint.level > 50 ? gray(0.05f, alpha) : gray(0.96f, alpha);
        line(cx + 2.0f, cy - 5.0f, cx - 2.4f, cy + 0.6f, ink, 1.6f); line(cx - 2.4f, cy + 0.6f, cx + 2.4f, cy - 0.6f, ink, 1.6f); line(cx + 2.4f, cy - 0.6f, cx - 2.0f, cy + 5.0f, ink, 1.6f);
    }
    return battery_width;
}

float Renderer::drawHintGlyph(const InputHint& hint, float x, float cy, float alpha, std::optional<HintDevice> preview) {
    if (deviceState(hint)) return drawDeviceState(hint, x, cy, alpha);
    const auto device = preview.value_or(context_->hint_device);
    auto ink = keyCapInk(alpha); // Light on glass key caps, dark on white ones.
    // Key caps and pad buttons: pills (circles) of light glass, no outline.
    const auto pill = [&](float width, const std::wstring& caption) {
        drawKeyCap(D2D1::RectF(x, cy - 11.5f, x + width, cy + 11.5f), alpha);
        if (!caption.empty()) textLine(caption, x, cy, width, friend_section_font_.Get(), ink, DWRITE_TEXT_ALIGNMENT_CENTER);
        return width;
    };
    if (device == HintDevice::keyboard) {
        const auto caption = hint.key.empty() ? keyCaption(hint.button, context_->qe_categories) : hint.key;
        return pill(std::max(glyph_size + 6, textAdvance(caption, friend_section_font_.Get()) + 18), caption);
    }
    const auto style = hintStyle();
    if (hint.button == HintButton::shoulders) {
        const auto caption = shoulderCaption(device);
        if (style == Style::museum) {
            const size_t space = caption.find(L' ');
            const std::wstring sides[] = {caption.substr(0, space), caption.substr(caption.find_last_of(L' ') + 1)};
            for (int i = 0; i < 2; ++i) {
                const float left = x + static_cast<float>(i) * (museum_shoulder + museum_between);
                drawKeyCap(D2D1::RectF(left, cy - 9, left + museum_shoulder, cy + 9), alpha);
                line(left + 7, cy - 6.4f, left + museum_shoulder - 7, cy - 6.4f, gray(0.94f, 0.5f * alpha), 1.5f);
                D2D1_MATRIX_3X2_F at{}; target_->GetTransform(&at);
                target_->SetTransform(D2D1::Matrix3x2F::Scale(0.70f, 0.70f, {left + museum_shoulder * 0.5f, cy + 2}) * at);
                textLine(sides[i], left - 8, cy + 2, museum_shoulder + 16, friend_section_font_.Get(), ink, DWRITE_TEXT_ALIGNMENT_CENTER);
                target_->SetTransform(at);
            }
            return 2 * museum_shoulder + museum_between;
        }
        return pill(textAdvance(caption, friend_section_font_.Get()) + 18, caption);
    }
    if (hint.button == HintButton::stick_press || hint.button == HintButton::stick_left) {
        const auto* caption = hint.button == HintButton::stick_left ? L"L3" : L"R3";
        return pill(std::max(glyph_size + 6, textAdvance(caption, friend_section_font_.Get()) + 18), caption);
    }
    const float cx = x + glyph_size * 0.5f, r = glyph_size * 0.5f;
    if (hint.button == HintButton::drawer) {
        // Menu / Options / +: a small pill with three lines (a plus on Nintendo).
        const float width = 30;
        pill(width, {});
        const float mx = x + width * 0.5f;
        if (device == HintDevice::nintendo) { line(mx - 5, cy, mx + 5, cy, ink, 1.8f); line(mx, cy - 5, mx, cy + 5, ink, 1.8f); }
        else for (int bar = -1; bar <= 1; ++bar) line(mx - 6, cy + bar * 4.0f, mx + 6, cy + bar * 4.0f, ink, 1.5f);
        return width;
    }
    const auto round = [&] {
        if (style != Style::museum) { drawKeyCap(D2D1::RectF(cx - r, cy - r, cx + r, cy + r), alpha); return; }
        brush(gray(0, 0.22f * alpha)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), solid_.Get());
        brush(gray(0.94f, 0.75f * alpha)); target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r - 0.7f, r - 0.7f), solid_.Get(), 1.3f);
    };
    if (hint.button == HintButton::home) {
        round();
        // Guide / PS / Home: a small house.
        line(cx - 6, cy, cx, cy - 6, ink, 1.6f); line(cx, cy - 6, cx + 6, cy, ink, 1.6f);
        line(cx - 4, cy - 1, cx - 4, cy + 6, ink, 1.6f); line(cx + 4, cy - 1, cx + 4, cy + 6, ink, 1.6f);
        line(cx - 4, cy + 6, cx + 4, cy + 6, ink, 1.6f);
        return glyph_size;
    }
    // Face buttons by position: bottom accept, right back, top menu, left search.
    const int position = hint.button == HintButton::accept ? 0 : hint.button == HintButton::back ? 1 :
                         hint.button == HintButton::menu ? 2 : 3;
    const int family = device == HintDevice::playstation ? 1 : device == HintDevice::nintendo ? 2 : 0;
    // The strong styles keep the buttons' real colours in the light interface too.
    std::optional<OwnColours> own;
    const bool pale = flipped(); // On a light page.
    if (style == Style::solid || style == Style::outline) {
        own.emplace(*this);
        const auto colour = D2D1::ColorF(strong_colours[family][position], alpha);
        if (style == Style::solid) {
            brush(colour); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), solid_.Get());
            ink = strong_colours[family][position] == 0xF0B400 ? D2D1::ColorF(0x1A1408, alpha) : D2D1::ColorF(0xFFFFFF, alpha);
        } else {
            brush(pale ? D2D1::ColorF(0xFFFFFF, 0.55f * alpha) : D2D1::ColorF(0x000000, 0.30f * alpha)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), solid_.Get());
            const auto light = [pale](float c) { return pale ? c * 0.86f : c + (1 - c) * 0.18f; };
            ink = D2D1::ColorF(light(colour.r), light(colour.g), light(colour.b), alpha);
            brush(ink); target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r - 1.1f, r - 1.1f), solid_.Get(), 2.2f);
        }
    } else round();
    if (!own && context_->hint_colors) {
        // Bottom, right, top, left. Use deeper shades on white key caps.
        static constexpr uint32_t bright[][4] = {
            {0x79EA86, 0xFF8280, 0xFFE064, 0x79BFFF},
            {0x84C3FF, 0xFF848B, 0x72E6BF, 0xFFA0DA},
            {0xFFE064, 0xFF8280, 0x79BFFF, 0x79EA86}
        };
        static constexpr uint32_t dark[][4] = {
            {0x147334, 0xB72428, 0x815600, 0x1854AC},
            {0x1854AC, 0xB72428, 0x006854, 0x9E246B},
            {0x815600, 0xB72428, 0x1854AC, 0x147334}
        };
        if (style == Style::white && pale) own.emplace(*this); // The cap is dark there: the bright ones as they are.
        ink = D2D1::ColorF((style == Style::white && !pale ? dark : bright)[family][position], alpha);
    }
    if (device == HintDevice::playstation) {
        brush(ink);
        if (style != Style::glass && style != Style::white) { // Heavier symbols.
            const float w = 2.6f;
            if (position == 0) { line(cx - 4.4f, cy - 4.4f, cx + 4.4f, cy + 4.4f, ink, w); line(cx + 4.4f, cy - 4.4f, cx - 4.4f, cy + 4.4f, ink, w); }
            else if (position == 1) target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 4.9f, 4.9f), solid_.Get(), w);
            else if (position == 2) {
                line(cx, cy - 5.6f, cx + 5.4f, cy + 3.8f, ink, w); line(cx + 5.4f, cy + 3.8f, cx - 5.4f, cy + 3.8f, ink, w); line(cx - 5.4f, cy + 3.8f, cx, cy - 5.6f, ink, w);
            } else target_->DrawRectangle(D2D1::RectF(cx - 4.4f, cy - 4.4f, cx + 4.4f, cy + 4.4f), solid_.Get(), w);
            return glyph_size;
        }
        if (position == 0) { line(cx - 5, cy - 5, cx + 5, cy + 5, ink, 1.7f); line(cx + 5, cy - 5, cx - 5, cy + 5, ink, 1.7f); }
        else if (position == 1) target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 5.5f, 5.5f), solid_.Get(), 1.7f);
        else if (position == 2) {
            line(cx, cy - 6, cx + 6, cy + 4.5f, ink, 1.6f); line(cx + 6, cy + 4.5f, cx - 6, cy + 4.5f, ink, 1.6f);
            line(cx - 6, cy + 4.5f, cx, cy - 6, ink, 1.6f);
        } else target_->DrawRectangle(D2D1::RectF(cx - 5, cy - 5, cx + 5, cy + 5), solid_.Get(), 1.6f);
        return glyph_size;
    }
    static constexpr const wchar_t* xbox[] = {L"A", L"B", L"Y", L"X"};
    static constexpr const wchar_t* nintendo[] = {L"B", L"A", L"X", L"Y"};
    textLine(device == HintDevice::nintendo ? nintendo[position] : xbox[position], cx - r, cy, glyph_size,
             friend_section_font_.Get(), ink, DWRITE_TEXT_ALIGNMENT_CENTER);
    return glyph_size;
}

float Renderer::hintGlyphWidth(const InputHint& hint) {
    if (deviceState(hint)) return hint.button == HintButton::wifi ? wifi_width : battery_width;
    if (context_->hint_device == HintDevice::keyboard) {
        const auto caption = hint.key.empty() ? keyCaption(hint.button, context_->qe_categories) : hint.key;
        return std::max(glyph_size + 6, textAdvance(caption, friend_section_font_.Get()) + 18);
    }
    if (hint.button == HintButton::shoulders && hintStyle() == Style::museum) return 2 * museum_shoulder + museum_between;
    if (hint.button == HintButton::shoulders) return textAdvance(shoulderCaption(context_->hint_device), friend_section_font_.Get()) + 18;
    if (hint.button == HintButton::stick_press || hint.button == HintButton::stick_left)
        return std::max(glyph_size + 6, textAdvance(hint.button == HintButton::stick_left ? L"L3" : L"R3", friend_section_font_.Get()) + 18);
    if (hint.button == HintButton::drawer) return 30;
    return glyph_size;
}

float Renderer::hintRowWidth(const std::vector<InputHint>& hints) {
    float total = hints.empty() ? 0 : -spacing;
    for (const auto& hint : hints) total += hintGlyphWidth(hint) + gap + std::ceil(textAdvance(hint.label, settings_body_font_.Get())) + spacing;
    return total;
}

// A bare row of hints (no pill) ending at `right`, e.g. over the screensaver.
void Renderer::drawHintRow(const std::vector<InputHint>& hints, float right, float cy, float alpha) {
    if (hints.empty() || alpha < 0.01f) return;
    const auto label_font = settings_body_font_.Get();
    float x = right - hintRowWidth(hints);
    for (const auto& hint : hints) {
        x += drawHintGlyph(hint, x, cy, alpha) + gap;
        const float label = std::ceil(textAdvance(hint.label, label_font));
        textLine(hint.label, x + 1, cy + 1, label + 4, label_font, D2D1::ColorF(0, 0, 0, 0.55f * alpha));
        textLine(hint.label, x, cy, label + 4, label_font, gray(0.9f, alpha));
        x += label + spacing;
    }
}

float Renderer::hintsWidth(std::vector<float>* glyph_widths, std::vector<float>* label_widths) {
    const auto label_font = settings_body_font_.Get();
    std::vector<float> glyphs, labels;
    float total = 0;
    for (const auto& hint : context_->hints) {
        const float glyph = hintGlyphWidth(hint);
        const float label = std::ceil(textAdvance(hint.label, label_font));
        glyphs.push_back(glyph); labels.push_back(label);
        total += glyph + gap + label;
    }
    total += spacing * static_cast<float>(context_->hints.size() - 1);
    if (glyph_widths) *glyph_widths = std::move(glyphs);
    if (label_widths) *label_widths = std::move(labels);
    return total;
}

float Renderer::hintsCenterY() const { return viewport_.height - center_from_bottom; }

// The pill's left edge (the screen's right edge without hints): text on its line stops before it.
float Renderer::hintsLeft() {
    if (context_->hints.empty() || context_->launch_animation_seconds >= 0) return viewport_.width;
    return viewport_.width - margin - (hintsWidth(nullptr, nullptr) + 14) * context_->hint_scale;
}

void Renderer::drawHints() {
    if (context_->hints.empty() || context_->launch_animation_seconds >= 0) return;
    // The bottom bar (including its closing animation) and dialogs leave the list empty.
    const float alpha = modalEntrance(12, 0.14f);
    const auto label_font = settings_body_font_.Get();
    // Measure right to left, then glide the pill's width smoothly instead of jumping on context changes.
    std::vector<float> glyphs, labels;
    const float total = hintsWidth(&glyphs, &labels);
    const float drawn_width = smoothHintsWidth(total);
    const float cy = viewport_.height - center_from_bottom, scale = context_->hint_scale;
    const float right = viewport_.width - margin - context_->hints_inset, pill_left = right - drawn_width;
    const auto pill_rect = D2D1::RectF(right - (drawn_width + 14) * scale, cy - pill_height * 0.5f * scale, right + 14 * scale, cy + pill_height * 0.5f * scale);
    const auto shape = corners::rect(pill_rect, pill_height * 0.5f * scale, pill_height * 0.5f * scale);
    const bool clean = context_->hints_clean; // A shadow under the labels in place of the pill, as in drawHintRow().
    if (!clean) glassFill(glassPanel(shape, 14), D2D1::ColorF(0.04f, 0.045f, 0.055f, flipped() ? 0.86f : 0.62f), alpha);
    D2D1_MATRIX_3X2_F at{}; target_->GetTransform(&at);
    if (scale != 1) target_->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale, {right, cy}) * at); // Larger towards the middle of the screen.
    target_->PushAxisAlignedClip(D2D1::RectF(pill_left - 6, cy - pill_height * 0.5f, right + 6, cy + pill_height * 0.5f), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    float x = right - total;
    for (size_t i = 0; i < context_->hints.size(); ++i) {
        const float item_alpha = context_->hints[i].disabled ? alpha * 0.36f : alpha;
        drawHintGlyph(context_->hints[i], x, cy, item_alpha);
        x += glyphs[i] + gap;
        if (clean) textLine(context_->hints[i].label, x + 1, cy + 1, labels[i] + 4, label_font, D2D1::ColorF(0, 0, 0, (flipped() ? 0.0f : 0.55f) * item_alpha));
        textLine(context_->hints[i].label, x, cy, labels[i] + 4, label_font, gray(clean ? 0.92f : 0.86f, item_alpha));
        x += labels[i] + spacing;
    }
    target_->PopAxisAlignedClip();
    target_->SetTransform(at);
}
