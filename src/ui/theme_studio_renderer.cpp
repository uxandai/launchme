// Dostosuj wygląd: the tabs, the options as pictures, the live preview and the saved looks.
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "palette.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <tuple>

using namespace render_detail;
using palette::gray;
using settings_ui::Id;
using theme_ui::Kind;
using theme_ui::Look;

IDWriteTextFormat* Renderer::fontSample(size_t index) {
    index = std::min(index, font_samples_.size() - 1);
    auto& format = font_samples_[index];
    if (!format) { // The same builder as the interface's fonts, for this family.
        const auto keep = font_family_;
        font_family_ = settings_ui::fonts[index];
        font(format, 30, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
        font_family_ = keep;
    }
    return format.Get();
}

namespace {
D2D1_COLOR_F colorOf(uint32_t rgb, float alpha = 1) {
    return D2D1::ColorF(((rgb >> 16) & 255) / 255.0f, ((rgb >> 8) & 255) / 255.0f, (rgb & 255) / 255.0f, alpha);
}
}

// One picture of an option: what the choice looks like, a caption under it.
void Renderer::drawThemeCard(const theme_ui::Option& option, int index, float left, float top, float right, float bottom,
                             bool chosen, bool focused, bool hovered) {
    const auto& card = option.cards[static_cast<size_t>(index)];
    const bool swatch = option.look == Look::swatch;
    const auto frame = corners::rect(D2D1::RectF(left, top, right, bottom), 16, 16);
    if (!swatch) { // The same card as the settings' tiles: a faint panel, the chosen one lighter.
        brush(gray(1, chosen ? 0.12f : hovered ? 0.085f : 0.042f));
        target_->FillRoundedRectangle(frame, solid_.Get());
        brush(gray(1, chosen ? 0.24f : 0.08f));
        target_->DrawRoundedRectangle(frame, solid_.Get(), 1.0f);
    } else if (hovered) {
        brush(gray(1, 0.07f)); target_->FillRoundedRectangle(frame, solid_.Get());
    }
    const float cx = (left + right) * 0.5f;
    const float art_l = left + (swatch ? 8 : 14), art_r = right - (swatch ? 8 : 14), art_t = top + (swatch ? 8 : 12), art_b = bottom - (swatch ? 8 : 34), art_cy = (art_t + art_b) * 0.5f;
    const float art_w = art_r - art_l, art_h = art_b - art_t;
    const auto ink = gray(1, chosen ? 0.95f : 0.6f);
    const auto soft = gray(1, chosen ? 0.35f : 0.2f);
    const int count = static_cast<int>(option.cards.size());
    const float pulse = 0.5f + 0.5f * std::sin(elapsed_ * 3.0f);
    switch (option.look) {
    case Look::layout:
        drawLayoutScene(index, D2D1::RectF(left + 8, top + 8, right - 8, bottom - 32), chosen ? elapsed_ : 0.0f, chosen ? 1.0f : 0.0f);
        break;
    case Look::size: { // Small to large: the same tile growing.
        const float side = (0.42f + 0.58f * (count > 1 ? static_cast<float>(index) / static_cast<float>(count - 1) : 1.0f)) * std::min(art_w, art_h);
        const auto shape = D2D1::RoundedRect(D2D1::RectF(cx - side * 0.5f, art_b - side, cx + side * 0.5f, art_b), side * 0.2f, side * 0.2f);
        brush(soft); target_->FillRoundedRectangle(shape, solid_.Get());
        brush(ink); target_->DrawRoundedRectangle(shape, solid_.Get(), 1.5f);
        break;
    }
    case Look::swatch: {
        const float r = std::min(art_w, art_h) * 0.5f - 1;
        const auto circle = D2D1::Ellipse(D2D1::Point2F(cx, art_cy), r, r);
        if (option.id == Id::accent && card.color == 0) { // Taken from the cover: a pie of colours.
            static constexpr uint32_t pie[4] = {0xE0524D, 0xE8B23A, 0x4DB6AC, 0x6C8EF5};
            for (int slice = 0; slice < 4; ++slice) {
                brush(colorOf(pie[slice]));
                Microsoft::WRL::ComPtr<ID2D1PathGeometry> path; Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
                if (FAILED(factory_->CreatePathGeometry(path.GetAddressOf())) || FAILED(path->Open(sink.GetAddressOf()))) continue;
                const float a0 = slice * std::numbers::pi_v<float> * 0.5f, a1 = (slice + 1) * std::numbers::pi_v<float> * 0.5f;
                sink->BeginFigure(D2D1::Point2F(cx, art_cy), D2D1_FIGURE_BEGIN_FILLED);
                sink->AddLine(D2D1::Point2F(cx + r * std::cos(a0), art_cy + r * std::sin(a0)));
                sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(cx + r * std::cos(a1), art_cy + r * std::sin(a1)), D2D1::SizeF(r, r), 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
                sink->EndFigure(D2D1_FIGURE_END_CLOSED); sink->Close();
                target_->FillGeometry(path.Get(), solid_.Get());
            }
        } else {
            brush((option.id == Id::button_color || option.id == Id::exit_color) && card.color == 0 ? uiAccent() : colorOf(card.color));
            target_->FillEllipse(circle, solid_.Get());
        }
        brush(chosen ? gray(1, 0.95f) : gray(1, 0.3f));
        target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, art_cy), r + 2.5f, r + 2.5f), solid_.Get(), chosen ? 2.0f : 1.0f);
        break;
    }
    case Look::shape: {
        const float side = std::min(art_w, art_h);
        const auto rect = D2D1::RectF(cx - side * 0.5f, art_cy - side * 0.5f, cx + side * 0.5f, art_cy + side * 0.5f);
        if (const auto shape = tileShape(rect, static_cast<AppSettings::TileShape>(std::clamp(index, 0, 2)))) {
            brush(soft); target_->FillGeometry(shape.Get(), solid_.Get());
            brush(ink); target_->DrawGeometry(shape.Get(), solid_.Get(), 1.6f);
        }
        break;
    }
    case Look::entrance: { // Three tiles arriving: growing in turn, rising in turn, or just there.
        const float side = std::min(art_w / 3.6f, art_h * 0.7f);
        for (int tile = 0; tile < 3; ++tile) {
            const float x = cx + (tile - 1) * (side + 5);
            const float scale = index == 0 ? 0.55f + 0.2f * tile : 1.0f;
            const float lift = index == 1 ? (2 - tile) * 7.0f : 0.0f;
            const float s = side * scale;
            brush(index == 2 ? ink : soft);
            target_->FillRoundedRectangle(corners::rect(D2D1::RectF(x - s * 0.5f, art_cy + side * 0.5f - s - lift + 4, x + s * 0.5f, art_cy + side * 0.5f - lift + 4), 5, 5), solid_.Get());
        }
        break;
    }
    case Look::gap: { // The outline and the picture: touching, the outline pushed out, the picture pulled in.
        const float side = std::min(art_w, art_h) * 0.62f;
        const float outset = index == 1 ? 5.0f : 0.0f, inset = index == 2 ? 5.0f : 0.0f;
        const auto picture = D2D1::RectF(cx - side * 0.5f + inset, art_cy - side * 0.5f + inset, cx + side * 0.5f - inset, art_cy + side * 0.5f - inset);
        brush(soft); target_->FillRoundedRectangle(corners::rect(picture, 5, 5), solid_.Get());
        brush(ink);
        target_->DrawRoundedRectangle(corners::rect(D2D1::RectF(cx - side * 0.5f - outset, art_cy - side * 0.5f - outset, cx + side * 0.5f + outset, art_cy + side * 0.5f + outset), 7, 7), solid_.Get(), 2.0f);
        break;
    }
    case Look::motion: { // Still, a pulsing halo, an outline with a travelling bright part.
        const float side = std::min(art_w, art_h) * 0.62f;
        const auto rect = D2D1::RectF(cx - side * 0.5f, art_cy - side * 0.5f, cx + side * 0.5f, art_cy + side * 0.5f);
        brush(soft); target_->FillRoundedRectangle(corners::rect(rect, 6, 6), solid_.Get());
        if (index == 1) {
            brush(uiAccent(0.1f + 0.3f * pulse));
            target_->DrawRoundedRectangle(corners::rect(D2D1::RectF(rect.left - 4, rect.top - 4, rect.right + 4, rect.bottom + 4), 9, 9), solid_.Get(), 5.0f);
        }
        brush(index == 0 ? ink : uiAccent(0.85f));
        target_->DrawRoundedRectangle(corners::rect(rect, 6, 6), solid_.Get(), 1.8f);
        if (index == 2) { // A short bright stretch running round.
            const float t = std::fmod(elapsed_ * 0.6f, 1.0f), perimeter = 4 * side;
            const float at = t * perimeter;
            const auto point = [&](float d) {
                d = std::fmod(d + perimeter, perimeter);
                if (d < side) return D2D1::Point2F(rect.left + d, rect.top);
                if (d < 2 * side) return D2D1::Point2F(rect.right, rect.top + d - side);
                if (d < 3 * side) return D2D1::Point2F(rect.right - (d - 2 * side), rect.bottom);
                return D2D1::Point2F(rect.left, rect.bottom - (d - 3 * side));
            };
            for (int step = 0; step < 8; ++step) { brush(gray(1, 0.9f * (1 - step / 8.0f))); const auto p = point(at - step * 2.5f); target_->FillEllipse(D2D1::Ellipse(p, 2.4f, 2.4f), solid_.Get()); }
        }
        break;
    }
    case Look::grid: { // Dots, horizontal lines, a mesh: the pattern laid over the video.
        const auto rect = D2D1::RectF(cx - art_w * 0.5f, art_t, cx + art_w * 0.5f, art_b);
        brush(gray(1, 0.1f)); target_->FillRoundedRectangle(corners::rect(rect, 6, 6), solid_.Get());
        target_->PushAxisAlignedClip(rect, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        brush(gray(0, 0.75f));
        for (float y = rect.top + 3; y < rect.bottom; y += 6) {
            const int pattern = index - 1; // Card 0 is Brak: the plain picture.
            if (pattern < 0) break;
            if (pattern == 1) target_->FillRectangle(D2D1::RectF(rect.left, y, rect.right, y + 2), solid_.Get());
            else for (float x = rect.left + 3; x < rect.right; x += 6) {
                if (pattern == 0) target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x, y), 1.6f, 1.6f), solid_.Get());
                else { target_->FillRectangle(D2D1::RectF(x - 3, y, x + 3, y + 1), solid_.Get()); target_->FillRectangle(D2D1::RectF(x, y - 3, x + 1, y + 3), solid_.Get()); }
            }
        }
        target_->PopAxisAlignedClip();
        break;
    }
    case Look::font:
        textLine(L"Aa", left, art_cy + 1, right - left, fontSample(static_cast<size_t>(index)), gray(1, chosen ? 1.0f : 0.75f), DWRITE_TEXT_ALIGNMENT_CENTER);
        break;
    case Look::text_size: {
        auto* const sample_font = index == 0 ? settings_body_font_.Get() : index == 1 ? category_font_.Get() : settings_heading_font_.Get();
        textLine(L"Aa", left, art_cy + 1, right - left, sample_font, gray(1, chosen ? 1.0f : 0.75f), DWRITE_TEXT_ALIGNMENT_CENTER);
        break;
    }
    case Look::hint: { // Either 3-card hints preset (Wyłączone / Minimalne / Z tłem) or the key styles, each drawn as itself.
        if (option.id == Id::input_hints) {
            const auto family = index == 0 ? (context_->hint_device == HintDevice::keyboard ? HintDevice::xbox : context_->hint_device)
                              : index == 1 ? HintDevice::xbox : index == 2 ? HintDevice::playstation : HintDevice::nintendo;
            drawHintGlyph({HintButton::accept, {}, {}}, cx - 27, art_cy, 1, family);
            drawHintGlyph({HintButton::back, {}, {}}, cx + 3, art_cy, 1, family);
            break;
        }
        if (option.id == Id::theme_hints_preset) {
            if (index == 0) {
                const auto cap = corners::rect(D2D1::RectF(cx - 18, art_cy - 12, cx + 18, art_cy + 12), 7, 7);
                brush(gray(1, 0.10f)); target_->FillRoundedRectangle(cap, solid_.Get());
                line(cx - 18, art_cy + 12, cx + 18, art_cy - 12, gray(1, 0.55f), 2.0f);
            } else {
                if (index == 2) {
                    const auto pill_r = corners::rect(D2D1::RectF(cx - 42, art_cy - 15, cx + 42, art_cy + 15), 15, 15);
                    brush(gray(1, 0.16f)); target_->FillRoundedRectangle(pill_r, solid_.Get());
                    brush(gray(1, 0.28f)); target_->DrawRoundedRectangle(pill_r, solid_.Get(), 1.0f);
                }
                const auto cap = corners::rect(D2D1::RectF(cx - 32, art_cy - 10, cx - 8, art_cy + 10), 6, 6);
                brush(gray(0.95f, chosen ? 0.96f : 0.72f)); target_->FillRoundedRectangle(cap, solid_.Get());
                textLine(L"A", cx - 32, art_cy, 24, toast_sub_font_.Get(), gray(0.10f), DWRITE_TEXT_ALIGNMENT_CENTER);
                brush(ink);
                target_->FillRoundedRectangle(corners::rect(D2D1::RectF(cx - 2, art_cy - 3, cx + 32, art_cy + 3), 3, 3), solid_.Get());
            }
            break;
        }
        const auto family = context_->hint_device == HintDevice::keyboard ? HintDevice::xbox : context_->hint_device;
        hint_style_shown_ = static_cast<AppSettings::HintStyle>(std::clamp(index, 0, 4));
        drawHintGlyph({HintButton::accept, {}, {}}, cx - 27, art_cy, 1, family);
        drawHintGlyph({HintButton::back, {}, {}}, cx + 3, art_cy, 1, family);
        hint_style_shown_.reset();
        break;
    }
    case Look::art: { // The shape of the search result's picture.
        const float h = std::min(art_h, 44.0f), w = index == 0 ? h * 2.0f / 3.0f : index == 1 ? h : h * 1.78f; // As AppSettings::SearchArt.
        const auto shape = corners::rect(D2D1::RectF(cx - w * 0.5f, art_cy - h * 0.5f, cx + w * 0.5f, art_cy + h * 0.5f), 5, 5);
        {
            const OwnColours own(*this);
            sceneColours(chosen ? 1.0f : 0.0f, light_);
            sceneSlab(shape.rect.left, shape.rect.top, w, h, 5, 1);
        }
        brush(gray(1, chosen ? 0.8f : 0.25f)); target_->DrawRoundedRectangle(shape, solid_.Get(), 1.2f);
        break;
    }
    case Look::finder: { // The field, then rows with a preview or full-width covers.
        const float x0 = left + 14, x1 = right - 14, y0 = top + 14, y1 = bottom - 36;
        const OwnColours own(*this);
        sceneColours(chosen ? 1.0f : 0.0f, light_);
        sceneSlab(x0, y0, x1 - x0, 9, 4.5f, 0.7f);
        const float body = y0 + 15;
        if (index == 0) {
            const float side = (x1 - x0) * 0.40f, split = x1 - side;
            const float h = (y1 - body - 8) / 3;
            for (int i = 0; i < 3; ++i) sceneSlab(x0, body + static_cast<float>(i) * (h + 4), split - x0 - 6, h, 3, i ? 0.55f : 1.0f);
            sceneSlab(split, body, side, y1 - body, 5, 0.8f);
        } else {
            const float w = (x1 - x0 - 12) / 4;
            for (int i = 0; i < 4; ++i) sceneSlab(x0 + static_cast<float>(i) * (w + 4), body, w, y1 - body, 4, i ? 0.6f : 1.0f);
        }
        break;
    }
    case Look::place: { // A row of tiles; the special ones floating, first or last.
        const float side = std::min(art_w / 6.0f, art_h * 0.6f), y = art_cy - side * 0.5f;
        for (int tile = 0; tile < 5; ++tile) {
            const bool special = index == 1 ? tile == 0 : index == 2 ? tile == 4 : false;
            const float x = cx + (tile - 2) * (side + 3) - side * 0.5f;
            brush(special ? uiAccent(0.9f) : soft);
            target_->FillRoundedRectangle(corners::rect(D2D1::RectF(x, y, x + side, y + side), 3, 3), solid_.Get());
        }
        if (index == 0) { brush(uiAccent(0.9f)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(art_r - 6, art_t + 6), 5, 5), solid_.Get()); }
        break;
    }
    case Look::idle: { // The unfocused button next to a focused one.
        const float w = art_w * 0.78f, h = 12;
        const auto rect = D2D1::RectF(cx - w * 0.5f, art_cy - 10, cx + w * 0.5f, art_cy + 2);
        (void)h;
        brush(index == 0 ? gray(1, 0.16f) : index == 1 ? colorOf(button_rgb_ ? button_rgb_ : ui_accent_, 0.3f) : gray(0, 0.6f));
        target_->FillRoundedRectangle(corners::rect(rect, 6, 6), solid_.Get());
        brush(gray(0.96f, 0.95f));
        target_->FillRoundedRectangle(corners::rect(D2D1::RectF(rect.left, rect.bottom + 4, rect.right, rect.bottom + 16), 6, 6), solid_.Get());
        break;
    }
    case Look::overlay: { // The Guide overlay: a row of circles, one white; or the glass bar, FPS at its left.
        const float floor = art_b - 6;
        if (index == 0) {
            for (int dot = 0; dot < 5; ++dot) {
                const float x = cx + (dot - 2) * 26.0f;
                if (dot == 1) { brush(gray(0.96f, chosen ? 1.0f : 0.7f)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x, floor - 10), 10, 10), solid_.Get()); }
                else { brush(ink); target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(x, floor - 10), 6, 6), solid_.Get(), 1.4f); }
            }
        } else {
            const auto bar = corners::rect(D2D1::RectF(art_l, floor - 26, art_r, floor + 2), 10, 10);
            brush(soft); target_->FillRoundedRectangle(bar, solid_.Get());
            brush(gray(1, chosen ? 0.45f : 0.25f)); target_->DrawRoundedRectangle(bar, solid_.Get(), 1);
            textLine(L"60", art_l + 6, floor - 12, 30, label_font_.Get(), ink, DWRITE_TEXT_ALIGNMENT_CENTER);
            line(art_l + 42, floor - 20, art_l + 42, floor - 4, gray(1, 0.3f), 1);
            for (int square = 0; square < 4; ++square) {
                const float x = art_l + 54 + square * 22.0f;
                if (x + 16 > art_r - 4) break;
                const auto r = corners::rect(D2D1::RectF(x, floor - 20, x + 16, floor - 4), 4, 4);
                brush(square == 0 ? gray(0.96f, chosen ? 1.0f : 0.7f) : ink);
                if (square == 0) target_->FillRoundedRectangle(r, solid_.Get()); else target_->DrawRoundedRectangle(r, solid_.Get(), 1.2f);
            }
        }
        break;
    }
    case Look::scheme: { // A small window: half and half as the system has it, dark, light.
        const OwnColours own(*this);
        const float w = std::min(art_w * 0.8f, 84.0f), h = std::min(art_h, 50.0f);
        const auto rect = D2D1::RectF(cx - w * 0.5f, art_cy - h * 0.5f, cx + w * 0.5f, art_cy + h * 0.5f);
        const auto window = [&](bool dark, D2D1_RECT_F clip) {
            target_->PushAxisAlignedClip(clip, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            brush(dark ? gray(0.10f) : gray(0.96f)); target_->FillRoundedRectangle(corners::rect(rect, 7, 7), solid_.Get());
            brush(dark ? gray(0.95f) : gray(0.12f));
            target_->FillRoundedRectangle(corners::rect(D2D1::RectF(rect.left + 8, rect.top + 9, rect.right - 26, rect.top + 13), 2, 2), solid_.Get());
            brush(dark ? gray(0.26f) : gray(0.82f));
            for (int tile = 0; tile < 3; ++tile) {
                const float side = (w - 16 - 10) / 3, x = rect.left + 8 + tile * (side + 5);
                target_->FillRoundedRectangle(corners::rect(D2D1::RectF(x, rect.top + 20, x + side, std::min(rect.bottom - 7, rect.top + 20 + side)), 4, 4), solid_.Get());
            }
            target_->PopAxisAlignedClip();
        };
        window(index != 2, index == 0 ? D2D1::RectF(rect.left, rect.top, cx, rect.bottom) : rect);
        if (index == 0) window(false, D2D1::RectF(cx, rect.top, rect.right, rect.bottom));
        brush(gray(0.5f, 0.55f)); target_->DrawRoundedRectangle(corners::rect(rect, 7, 7), solid_.Get(), 1);
        break;
    }
    case Look::top: { // The top line over a row of tiles: a name and more names, one strip of tabs, nothing.
        const float w = std::min(art_w * 0.86f, 110.0f), x = cx - w * 0.5f;
        if (index == 0) for (int word = 0; word < 3; ++word) { brush(word ? soft : ink); target_->FillRoundedRectangle(corners::rect(D2D1::RectF(x + word * w * 0.3f, art_cy - 20, x + word * w * 0.3f + w * 0.24f, art_cy - 14), 3, 3), solid_.Get()); }
        if (index == 1) {
            brush(soft); target_->FillRoundedRectangle(corners::rect(D2D1::RectF(x + w * 0.14f, art_cy - 24, x + w * 0.86f, art_cy - 11), 6, 6), solid_.Get());
            brush(ink); target_->FillRoundedRectangle(corners::rect(D2D1::RectF(x + w * 0.16f, art_cy - 22, x + w * 0.36f, art_cy - 13), 4, 4), solid_.Get());
        }
        const OwnColours own(*this);
        sceneColours(chosen ? 1.0f : 0.0f, light_);
        for (int tile = 0; tile < 4; ++tile) sceneSlab(x + static_cast<float>(tile) * w * 0.26f, art_cy, w * 0.22f, w * 0.22f, 4, tile ? 0.0f : 1.0f);
        break;
    }
    case Look::backdrop: { // Small screens with a wide picture: fading out below, filled past the sides; "automatic" is a usual screen with the first beside a wide one filled.
        const auto screen = [&](D2D1_RECT_F r, bool filled) {
            const float w = r.right - r.left, h = r.bottom - r.top, low = filled ? r.bottom : r.top + h * 0.72f;
            brush(gray(0, 0.55f)); target_->FillRectangle(r, solid_.Get());
            const auto picture = [&](D2D1_RECT_F p, float strength) { // A sky, a sun and two hills.
                target_->PushAxisAlignedClip(p, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                const float pw = p.right - p.left, ph = p.bottom - p.top, base = p.bottom;
                brush(uiAccent(0.34f * strength)); target_->FillRectangle(p, solid_.Get());
                brush(gray(1, 0.75f * strength)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(p.left + pw * 0.7f, p.top + ph * 0.3f), ph * 0.13f, ph * 0.13f), solid_.Get());
                brush(uiAccent(0.55f * strength)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(p.left + pw * 0.74f, base + ph * 0.12f), pw * 0.34f, ph * 0.52f), solid_.Get());
                brush(uiAccent(0.85f * strength)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(p.left + pw * 0.28f, base + ph * 0.14f), pw * 0.36f, ph * 0.62f), solid_.Get());
                target_->PopAxisAlignedClip();
            };
            const float past = filled && index == 2 ? w * 0.2f : 0;
            if (past) picture(D2D1::RectF(r.left - past, r.top, r.right + past, low), 0.35f); // What the screen's sides cut off.
            if (past) { target_->PushAxisAlignedClip(r, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE); brush(gray(0, 1)); target_->FillRectangle(r, solid_.Get()); }
            picture(D2D1::RectF(r.left - past, r.top, r.right + past, low), 1);
            if (past) target_->PopAxisAlignedClip();
            if (!filled) { // The faded edge.
                constexpr int steps = 10;
                const float from = r.top + h * 0.34f, step = (low - from) / steps;
                for (int i = 0; i < steps; ++i) {
                    brush(gray(0.03f, static_cast<float>(i + 1) / steps));
                    target_->FillRectangle(D2D1::RectF(r.left, from + step * i, r.right, i + 1 == steps ? low + 0.5f : from + step * (i + 1)), solid_.Get());
                }
            }
            brush(ink); target_->DrawRoundedRectangle(corners::rect(r, 2, 2), solid_.Get(), 1.5f);
        };
        const float h = std::min(art_h, 38.0f), top_edge = art_cy - h * 0.5f, usual = h * 16 / 9;
        if (index == 0) {
            const float a = h * 0.72f, w1 = a * 16 / 9, w2 = a * 21 / 9, x = cx - (w1 + 8 + w2) * 0.5f, y = art_cy - a * 0.5f;
            screen(D2D1::RectF(x, y, x + w1, y + a), false);
            screen(D2D1::RectF(x + w1 + 8, y, x + w1 + 8 + w2, y + a), true);
        } else screen(D2D1::RectF(cx - usual * 0.5f, top_edge, cx + usual * 0.5f, top_edge + h), index == 2);
        break;
    }
    case Look::fade: { // Mini screen showing the 4 dark fade directions: bottom, left, diagonal, bottom+left.
        const float h = std::min(art_h, 38.0f), w = h * 16.0f / 9.0f;
        const auto r = D2D1::RectF(cx - w * 0.5f, art_cy - h * 0.5f, cx + w * 0.5f, art_cy + h * 0.5f);
        target_->PushAxisAlignedClip(r, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        brush(uiAccent(0.42f)); target_->FillRectangle(r, solid_.Get());
        brush(gray(1, 0.78f)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(r.left + w * 0.72f, r.top + h * 0.30f), h * 0.13f, h * 0.13f), solid_.Get());
        brush(uiAccent(0.75f)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(r.left + w * 0.74f, r.bottom + h * 0.12f), w * 0.34f, h * 0.52f), solid_.Get());
        brush(uiAccent(0.92f)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(r.left + w * 0.28f, r.bottom + h * 0.14f), w * 0.36f, h * 0.62f), solid_.Get());
        const auto paintFade = [&](D2D1_POINT_2F from, D2D1_POINT_2F to, float peak) {
            Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> stops;
            Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> grad;
            const D2D1_GRADIENT_STOP list[] = {{0.0f, D2D1::ColorF(0.01f, 0.012f, 0.016f, peak)}, {0.55f, D2D1::ColorF(0.01f, 0.012f, 0.016f, peak * 0.45f)}, {1.0f, D2D1::ColorF(0.01f, 0.012f, 0.016f, 0.0f)}};
            if (SUCCEEDED(createStops(list, 3, stops.GetAddressOf())) &&
                SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(from, to), stops.Get(), grad.GetAddressOf())))
                target_->FillRectangle(r, grad.Get());
        };
        if (index == 0 || index == 3) paintFade({r.left, r.bottom}, {r.left, r.top + h * 0.15f}, 0.92f);
        if (index == 1 || index == 3) paintFade({r.left, r.top}, {r.left + w * 0.80f, r.top}, 0.90f);
        if (index == 2) paintFade({r.left, r.bottom}, {r.right, r.top}, 0.94f);
        target_->PopAxisAlignedClip();
        brush(ink); target_->DrawRoundedRectangle(corners::rect(r, 2, 2), solid_.Get(), 1.5f);
        break;
    }
    case Look::menu: // The home with the game's menu: beside the cover, a large window, a column on the right.
        drawMenuScene(index, D2D1::RectF(left + 8, top + 8, right - 8, bottom - 32), chosen ? elapsed_ : 0.0f, chosen ? 1.0f : 0.0f);
        break;
    case Look::panel: // Bottom bar + side drawer vs everything combined in the side panel.
        drawPanelScene(index, D2D1::RectF(left + 8, top + 8, right - 8, bottom - 32), chosen ? elapsed_ : 0.0f, chosen ? 1.0f : 0.0f);
        break;
    case Look::details: // Full-screen game page vs modal card over the home screen.
        drawDetailsScene(index, D2D1::RectF(left + 8, top + 8, right - 8, bottom - 32), chosen ? 1.0f : 0.0f);
        break;
    case Look::corners: { // A button and a list row, in either shape whatever is chosen now.
        const float w = std::min(art_w * 0.8f, 96.0f), x = cx - w * 0.5f, radius = index == 0 ? 1.0f : 0.0f;
        const auto part = [&](float y, float height, float corner) {
            return D2D1::RoundedRect(D2D1::RectF(x, art_cy + y, x + w, art_cy + y + height), corner * radius, corner * radius);
        };
        brush(ink); target_->FillRoundedRectangle(part(-20, 18, 9), solid_.Get());
        brush(soft); target_->FillRoundedRectangle(part(4, 18, 6), solid_.Get());
        break;
    }
    case Look::backdrop_style: { // Vivid game art, dimmed backdrop, or calm wallpaper-only canvas.
        const float h = std::min(art_h, 42.0f), w = h * 16.0f / 9.0f;
        const auto r = D2D1::RectF(cx - w * 0.5f, art_cy - h * 0.5f, cx + w * 0.5f, art_cy + h * 0.5f);
        target_->PushAxisAlignedClip(r, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        if (index == 2) {
            brush(D2D1::ColorF(0.08f, 0.09f, 0.11f, 1.0f)); target_->FillRectangle(r, solid_.Get());
            brush(gray(1, 0.16f));
            for (float gy = r.top + 8; gy < r.bottom; gy += 11)
                for (float gx = r.left + 9; gx < r.right; gx += 12)
                    target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(gx, gy), 1.3f, 1.3f), solid_.Get());
        } else {
            const float bright = index == 0 ? 1.0f : 0.56f;
            brush(uiAccent(0.45f * bright)); target_->FillRectangle(r, solid_.Get());
            brush(gray(1, 0.85f * bright)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(r.left + w * 0.72f, r.top + h * 0.28f), h * 0.13f, h * 0.13f), solid_.Get());
            brush(uiAccent(0.75f * bright)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(r.left + w * 0.74f, r.bottom + h * 0.10f), w * 0.34f, h * 0.52f), solid_.Get());
            brush(uiAccent(0.95f * bright)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(r.left + w * 0.28f, r.bottom + h * 0.14f), w * 0.36f, h * 0.62f), solid_.Get());
            if (index == 1) {
                brush(D2D1::ColorF(0.01f, 0.012f, 0.016f, 0.44f)); target_->FillRectangle(r, solid_.Get());
            }
        }
        for (int t = 0; t < 3; ++t) {
            const float sx = r.left + 8 + t * 18.0f;
            brush(t == 0 ? gray(0.96f, 0.92f) : gray(1, 0.32f));
            target_->FillRoundedRectangle(corners::rect(D2D1::RectF(sx, r.bottom - 13, sx + 13, r.bottom - 3), 2.5f, 2.5f), solid_.Get());
        }
        target_->PopAxisAlignedClip();
        brush(ink); target_->DrawRoundedRectangle(corners::rect(r, 4, 4), solid_.Get(), 1.4f);
        break;
    }
    case Look::glass_preset: { // Flat opaque panel, balanced glass, or airy bright frosted glass.
        const float h = std::min(art_h, 42.0f), w = std::min(art_w * 0.78f, 74.0f);
        const auto back = D2D1::RectF(cx - w * 0.5f, art_cy - h * 0.5f, cx + w * 0.5f, art_cy + h * 0.5f);
        // Colourful accent blob behind the panel so translucency reads at a glance.
        brush(uiAccent(0.72f)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(back.left + w * 0.34f, art_cy), h * 0.38f, h * 0.38f), solid_.Get());
        brush(gray(1, 0.40f)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(back.right - w * 0.28f, art_cy - 4), h * 0.26f, h * 0.26f), solid_.Get());
        const auto pane = corners::rect(D2D1::RectF(back.left + 8, back.top + 4, back.right - 2, back.bottom - 2), 8, 8);
        const float opacity = index == 0 ? 0.96f : index == 1 ? 0.68f : 0.40f;
        brush(D2D1::ColorF(0.08f, 0.09f, 0.11f, opacity)); target_->FillRoundedRectangle(pane, solid_.Get());
        if (index > 0) {
            brush(gray(1, index == 2 ? 0.18f : 0.09f)); target_->FillRoundedRectangle(pane, solid_.Get());
        }
        brush(gray(1, index == 0 ? 0.22f : index == 1 ? 0.42f : 0.72f));
        target_->DrawRoundedRectangle(pane, solid_.Get(), index == 2 ? 1.8f : 1.2f);
        break;
    }
    case Look::focus_preset: { // Clean outline, console trace or pulsing neon halo.
        const float side = std::min(art_w, art_h) * 0.66f;
        const auto rect = D2D1::RectF(cx - side * 0.5f, art_cy - side * 0.5f, cx + side * 0.5f, art_cy + side * 0.5f);
        const auto rr = corners::rect(rect, 7, 7);
        const bool neon = index == 2 || (index == 3 && glow_pulse_);
        const bool trace = index == 1 || (index == 3 && glow_trace_);
        const float halo_strength = moves() && neon ? .5f + .5f * std::sin(elapsed_ * 2.5f) : .5f;
        if (index >= 1) {
            const float spread = neon ? 4.5f + 2.5f * halo_strength : 3.5f;
            brush(uiAccent(neon ? .16f + .36f * halo_strength : .18f));
            target_->DrawRoundedRectangle(corners::rect(D2D1::RectF(rect.left - spread, rect.top - spread, rect.right + spread, rect.bottom + spread), 10, 10),
                                          solid_.Get(), neon ? 7.0f : 4.5f);
        }
        brush(soft); target_->FillRoundedRectangle(rr, solid_.Get());
        if (index >= 1) {
            target_->PushAxisAlignedClip(rect, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            line(rect.left - 4, rect.bottom - 2, rect.right - 2, rect.top - 4, gray(1, index == 2 ? 0.28f : 0.22f), 5.0f);
            target_->PopAxisAlignedClip();
        }
        brush(index == 0 ? ink : uiAccent(0.95f));
        target_->DrawRoundedRectangle(rr, solid_.Get(), index == 0 ? 1.8f : 2.2f);
        if (trace && moves()) {
            const float t = std::fmod(elapsed_ * 0.6f, 1.0f), perimeter = 4 * side, at = t * perimeter;
            const auto point = [&](float d) {
                d = std::fmod(d + perimeter, perimeter);
                if (d < side) return D2D1::Point2F(rect.left + d, rect.top);
                if (d < 2 * side) return D2D1::Point2F(rect.right, rect.top + d - side);
                if (d < 3 * side) return D2D1::Point2F(rect.right - (d - 2 * side), rect.bottom);
                return D2D1::Point2F(rect.left, rect.bottom - (d - 3 * side));
            };
            for (int step = 0; step < 8; ++step) {
                brush(gray(1, 0.92f * (1 - step / 8.0f)));
                target_->FillEllipse(D2D1::Ellipse(point(at - step * 2.5f), 2.4f, 2.4f), solid_.Get());
            }
        }
        break;
    }
    case Look::transition_mode: { // Off (static), Smooth (gliding layers), Curved (lens bow).
        const float h = std::min(art_h, 38.0f), w = h * 1.45f;
        if (index == 0) {
            const auto r = corners::rect(D2D1::RectF(cx - w * 0.5f, art_cy - h * 0.5f, cx + w * 0.5f, art_cy + h * 0.5f), 5, 5);
            brush(soft); target_->FillRoundedRectangle(r, solid_.Get());
            brush(ink); target_->DrawRoundedRectangle(r, solid_.Get(), 1.6f);
        } else if (index == 1) {
            const auto back = corners::rect(D2D1::RectF(cx - w * 0.62f, art_cy - h * 0.44f, cx + w * 0.34f, art_cy + h * 0.44f), 5, 5);
            brush(gray(1, 0.10f)); target_->FillRoundedRectangle(back, solid_.Get());
            brush(gray(1, 0.30f)); target_->DrawRoundedRectangle(back, solid_.Get(), 1.2f);
            const auto front = corners::rect(D2D1::RectF(cx - w * 0.30f, art_cy - h * 0.52f, cx + w * 0.64f, art_cy + h * 0.52f), 5, 5);
            brush(soft); target_->FillRoundedRectangle(front, solid_.Get());
            brush(ink); target_->DrawRoundedRectangle(front, solid_.Get(), 1.7f);
        } else {
            const float x0 = cx - w * 0.56f, x1 = cx + w * 0.56f, y0 = art_cy - h * 0.50f, y1 = art_cy + h * 0.50f;
            Microsoft::WRL::ComPtr<ID2D1PathGeometry> path;
            Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
            if (SUCCEEDED(factory_->CreatePathGeometry(path.GetAddressOf())) && SUCCEEDED(path->Open(sink.GetAddressOf()))) {
                sink->BeginFigure(D2D1::Point2F(x0, y0 + 5), D2D1_FIGURE_BEGIN_FILLED);
                sink->AddQuadraticBezier(D2D1::QuadraticBezierSegment(D2D1::Point2F(cx, y0 - 5), D2D1::Point2F(x1, y0 + 5)));
                sink->AddQuadraticBezier(D2D1::QuadraticBezierSegment(D2D1::Point2F(x1 + 5, art_cy), D2D1::Point2F(x1, y1 - 5)));
                sink->AddQuadraticBezier(D2D1::QuadraticBezierSegment(D2D1::Point2F(cx, y1 + 5), D2D1::Point2F(x0, y1 - 5)));
                sink->AddQuadraticBezier(D2D1::QuadraticBezierSegment(D2D1::Point2F(x0 - 5, art_cy), D2D1::Point2F(x0, y0 + 5)));
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                if (SUCCEEDED(sink->Close())) {
                    brush(soft); target_->FillGeometry(path.Get(), solid_.Get());
                    brush(uiAccent(0.9f)); target_->DrawGeometry(path.Get(), solid_.Get(), 1.8f);
                }
            }
        }
        break;
    }
    case Look::waveform: {
        const float spacing = std::min(8.0f, art_w / 16);
        if (index == 0) { // Silence: a flat line.
            line(cx - spacing * 7, art_cy, cx + spacing * 7, art_cy, chosen ? uiAccent(1) : gray(1, 0.35f), 2.4f);
            break;
        }
        for (int i = -7; i <= 7; ++i) {
            const float amplitude = 0.22f + 0.68f * std::abs(std::sin((i + 9) * (1.45f + index * 0.27f)));
            const float h = art_h * 0.45f * amplitude * (1 - 0.065f * std::abs(i));
            const float x = cx + spacing * i;
            line(x, art_cy - h, x, art_cy + h, chosen ? uiAccent(1) : ink, spacing * 0.48f);
        }
        break;
    }
    case Look::showcase: drawShowcaseOption(option.id, index, D2D1::RectF(art_l, art_t, art_r, art_b), ink, soft); break;
    case Look::text: break;
    }
    if (!swatch) {
        labelLine(card.label, left + 14, bottom - 17, right - left - 24, settings_body_font_.Get(), gray(1, chosen ? 0.97f : 0.6f));
        if (chosen) { // The tick the settings' choices carry, as a badge in the corner.
            const float x = right - 20, y = top + 20;
            brush(gray(0, 0.6f)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x, y), 11, 11), solid_.Get());
            line(x - 5, y, x - 1.5f, y + 3.5f, gray(0.96f), 1.8f); line(x - 1.5f, y + 3.5f, x + 5, y - 4.5f, gray(0.96f), 1.8f);
        }
    }
    if (focused) drawCompanionCardFocus(D2D1::RectF(left, top, right, bottom), 4, 1, swatch ? (bottom - top) * 0.5f : 16.0f);
}

// The look as it is now, in miniature: the layout in motion, tiles in their shape with the focus outline and
// halo, buttons, a switch and a slider in the accent, the font, the glass. All of it drawn from the applied settings.
void Renderer::drawThemePreview(float left, float top, float right, float bottom) {
    const auto frame = corners::rect(D2D1::RectF(left, top, right, bottom), 18, 18);
    target_->PushAxisAlignedClip(D2D1::RectF(left, top, right, bottom), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    brush(D2D1::ColorF(0.03f, 0.036f, 0.045f)); target_->FillRoundedRectangle(frame, solid_.Get());
    if (drawWallpaperBackdrop(0.95f)) { brush(gray(0, 0.35f)); target_->FillRectangle(D2D1::RectF(left, top, right, bottom), solid_.Get()); }
    const float w = right - left, pad = 22;
    // 1. The layout, in its own scene.
    const float scene_h = std::min((bottom - top) * 0.40f, (w - 2 * pad) * 9 / 16);
    drawLayoutScene(context_->theme_studio ? context_->theme_studio->layout : 0, D2D1::RectF(left + pad, top + pad, right - pad, top + pad + scene_h), elapsed_ * 0.6f, 1.0f);
    // 2. Tiles in the chosen shape; the third is focused.
    const float tiles_top = top + pad + scene_h + 20;
    const float side = std::min(88.0f, (w - 2 * pad - 4 * 14) / 5.0f);
    const float gap = (w - 2 * pad - 5 * side) / 4.0f;
    static constexpr uint32_t hues[5] = {0x3E5C76, 0x7D4E57, 0x4F772D, 0x6B4E9B, 0x9C6644};
    for (int i = 0; i < 5; ++i) {
        const float x = left + pad + i * (side + gap);
        const bool focused = i == 2;
        const float inset = focused ? focusInset(4) + 4 : 0;
        const auto rect = D2D1::RectF(x + inset, tiles_top + inset, x + side - inset, tiles_top + side - inset);
        const auto shape = tileShape(rect, tile_shape_);
        if (!shape) continue;
        brush(colorOf(hues[i], 1)); target_->FillGeometry(shape.Get(), solid_.Get());
        brush(gray(1, 0.14f)); target_->FillRectangle(D2D1::RectF(rect.left, rect.bottom - (rect.bottom - rect.top) * 0.28f, rect.right, rect.bottom), solid_.Get());
        if (!focused) continue;
        const auto accent = cover_accent_ ? colorOf(cover_accent_) : D2D1::ColorF(0.9f, 0.9f, 0.9f);
        const float lift = focusOutset(4);
        const auto outline = tileShape(D2D1::RectF(x - lift, tiles_top - lift, x + side + lift, tiles_top + side + lift), tile_shape_);
        if (!outline) continue;
        if (glow_level_ > 0.01f) {
            auto halo = accent; halo.a = std::min(0.6f, (0.14f + (glow_pulse_ ? 0.18f * (0.5f + 0.5f * std::sin(elapsed_ * 2.5f)) : 0.1f)) * glow_level_);
            brush(halo); target_->DrawGeometry(outline.Get(), solid_.Get(), 9.0f);
        }
        brush(accent); target_->DrawGeometry(outline.Get(), solid_.Get(), 2.5f);
        if (glow_trace_) {
            const float t = std::fmod(elapsed_ * 0.5f, 1.0f), perimeter = 4 * side, at = t * perimeter;
            const auto point = [&](float d) {
                d = std::fmod(d + perimeter, perimeter);
                if (d < side) return D2D1::Point2F(x + d, tiles_top);
                if (d < 2 * side) return D2D1::Point2F(x + side, tiles_top + d - side);
                if (d < 3 * side) return D2D1::Point2F(x + side - (d - 2 * side), tiles_top + side);
                return D2D1::Point2F(x, tiles_top + side - (d - 3 * side));
            };
            for (int step = 0; step < 10; ++step) { brush(gray(1, 0.9f * (1 - step / 10.0f))); target_->FillEllipse(D2D1::Ellipse(point(at - step * 3.0f), 3.2f, 3.2f), solid_.Get()); }
        }
    }
    // 3. A glass panel: the font, buttons, a switch and a slider.
    const float panel_top = tiles_top + side + 22;
    if (panel_top + 96 < bottom - 10) {
        const auto panel = corners::rect(D2D1::RectF(left + pad, panel_top, right - pad, bottom - pad), 16, 16);
        const auto glass = glassPanel(panel, 12);
        glassFill(glass, D2D1::ColorF(0.05f, 0.055f, 0.07f, 0.55f + 0.4f * (1 - glass_level_)));
        if (panel_borders_) { brush(gray(1, 0.18f)); target_->DrawRoundedRectangle(panel, solid_.Get(), 1); }
        const float px = left + pad + 20, pw = right - left - 2 * pad - 40, py = panel_top + 24;
        textLine(L"Aa  Launchme", px, py, pw, settings_heading_font_.Get(), gray(0.96f));
        const float row_y = py + 48;
        const auto focused_button = D2D1::RectF(px, row_y, px + 118, row_y + 38);
        const auto idle_button = D2D1::RectF(px + 130, row_y, px + 248, row_y + 38);
        const auto ink = drawButton(focused_button, 1.0f, 1.0f, false, false);
        textLine(tr(L"Graj"), focused_button.left, row_y + 19, 118, button_font_.Get(), ink, DWRITE_TEXT_ALIGNMENT_CENTER);
        const auto idle_ink = drawButton(idle_button, 0.0f, 1.0f, false, false);
        textLine(tr(L"Opcje"), idle_button.left, row_y + 19, 118, button_font_.Get(), idle_ink, DWRITE_TEXT_ALIGNMENT_CENTER);
        // A switch and a slider in the interface accent.
        const float sx = px + 276;
        if (sx + 120 < px + pw) {
            brush(uiAccent(0.9f)); target_->FillRoundedRectangle(corners::rect(D2D1::RectF(sx, row_y + 6, sx + 52, row_y + 32), 13, 13), solid_.Get());
            brush(gray(0.08f)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(sx + 39, row_y + 19), 9, 9), solid_.Get());
            const float tx = sx + 70, tw = std::max(40.0f, px + pw - tx);
            brush(gray(1, 0.18f)); target_->FillRoundedRectangle(corners::rect(D2D1::RectF(tx, row_y + 15, tx + tw, row_y + 23), 4, 4), solid_.Get());
            brush(uiAccent(0.95f)); target_->FillRoundedRectangle(corners::rect(D2D1::RectF(tx, row_y + 15, tx + tw * 0.62f, row_y + 23), 4, 4), solid_.Get());
            target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(tx + tw * 0.62f, row_y + 19), 8, 8), solid_.Get());
        }
    }
    target_->PopAxisAlignedClip();
    brush(gray(1, 0.14f)); target_->DrawRoundedRectangle(frame, solid_.Get(), 1);
}

// The home screen is drawn into a target of its own (the chain in Renderer::paint), then shown in the preview.
bool Renderer::beginThemeScene() {
    if (main_target_ || theme_main_target_) return false;
    const auto pixels = target_->GetPixelSize();
    if (!theme_scene_target_ || theme_scene_target_->GetPixelSize().width != pixels.width ||
        theme_scene_target_->GetPixelSize().height != pixels.height) {
        theme_scene_target_.Reset();
        const auto format = D2D1::PixelFormat(target_->GetPixelFormat().format, D2D1_ALPHA_MODE_PREMULTIPLIED);
        if (FAILED(target_->CreateCompatibleRenderTarget(target_->GetSize(), pixels, format,
            D2D1_COMPATIBLE_RENDER_TARGET_OPTIONS_NONE, theme_scene_target_.GetAddressOf()))) return false;
    }
    theme_main_target_ = target_;
    theme_main_realizer_ = realizer_;
    target_ = theme_scene_target_;
    realizer_.Reset();
    target_.As(&realizer_);
    target_->BeginDraw();
    target_->SetTransform(D2D1::Matrix3x2F::Scale(viewport_.scale, viewport_.scale));
    target_->Clear(shown(D2D1::ColorF(0.025f, 0.030f, 0.036f)));
    return true;
}

HRESULT Renderer::endThemeScene() {
    if (!theme_main_target_) return S_OK;
    const auto result = target_->EndDraw();
    target_ = std::move(theme_main_target_);
    realizer_ = std::move(theme_main_realizer_);
    if (FAILED(result)) return result;
    return theme_scene_target_->GetBitmap(theme_scene_bitmap_.ReleaseAndGetAddressOf());
}

void Renderer::drawThemeStudio() {
    const auto* view = context_->theme_studio;
    if (!view) return;
    const auto& state = *view;
    const theme_ui::Layout layout{viewport_.width, viewport_.height};
    const float base = viewport_.scale;
    const float appear = smoothFade(state.appear), fade = smoothFade(state.tab_fade);
    const bool scene = context_->theme_scene && theme_scene_bitmap_;
    // A screen of its own, like Ustawienia: the last game's background frosted behind it.
    if (scene) { target_->Clear(shown(D2D1::ColorF(0.022f, 0.024f, 0.030f))); drawBackground(); drawFrostedBackdrop(1); }
    else { brush(D2D1::ColorF(0.022f, 0.024f, 0.030f)); target_->FillRectangle(D2D1::RectF(0, 0, viewport_.width, viewport_.height), solid_.Get()); }
    target_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), appear), nullptr);
    const float lift = (1.0f - appear) * 18.0f;
    const auto place = [&](float dy) { target_->SetTransform(D2D1::Matrix3x2F::Translation(0, dy) * D2D1::Matrix3x2F::Scale(base, base)); };
    place(lift);
    const auto fill = [&](const theme_ui::Rect& r, D2D1_COLOR_F ink, float radius) {
        brush(ink); target_->FillRoundedRectangle(corners::rect(box(r), radius, radius), solid_.Get());
    };
    const auto outline = [&](const theme_ui::Rect& r, D2D1_COLOR_F ink, float thickness, float radius) {
        brush(ink); target_->DrawRoundedRectangle(corners::rect(box(r), radius, radius), solid_.Get(), thickness);
    };
    const auto middle = [](const theme_ui::Rect& r) { return (r.top + r.bottom) * 0.5f; };

    // Heading: the back dot, the title, the tabs between LB and RB.
    {
        const auto back = layout.backGlass();
        drawButtonGlass(box(back), 1, false);
        if (state.hover.kind == theme_ui::Hit::close) fill(back, gray(1, 0.14f), 18);
        drawBackArrow(render_detail::box(back), gray(0.96f, 0.92f));
        const auto title = layout.title();
        const float room = title.right - title.left;
        const wchar_t* name = tr(L"Wygląd trybu TV");
        labelLine(name, title.left, 106, room, textAdvance(name, settings_heading_font_.Get()) > room ? menu_font_.Get() : settings_heading_font_.Get(), gray(0.96f)); // Smaller beside many tabs.
    }
    {
        const float tab_w = layout.tabWidth(), x = layout.tabsLeft() + state.tab_pos * tab_w;
        const auto first = layout.tab(0);
        fill({x + 2, first.top, x + tab_w - 2, first.bottom}, gray(0.96f), 20);
        for (int i = 0; i < theme_ui::tab_count; ++i) {
            const auto r = layout.tab(i);
            const bool hovered = state.hover.kind == theme_ui::Hit::tab && state.hover.index == i && i != state.tab;
            if (hovered) fill({r.left + 2, r.top, r.right - 2, r.bottom}, gray(1, 0.1f), 20);
            const float away = std::clamp(std::abs(static_cast<float>(i) - state.tab_pos), 0.0f, 1.0f);
            labelLine(tr(theme_ui::tab_names[i]), r.left + 7, middle(r), r.right - r.left - 14, friend_status_font_.Get(), // Semi-bold, as the other tabs.
                     gray(std::lerp(0.08f, 0.72f, away)), DWRITE_TEXT_ALIGNMENT_CENTER);
        }
        const float cy = middle(first);
        drawShoulderHint(false, layout.tab(0).left - 8, cy, state.tab > 0 ? 1.0f : 0.4f);
        drawShoulderHint(true, layout.tab(theme_ui::tab_count - 1).right + 8, cy, state.tab + 1 < theme_ui::tab_count ? 1.0f : 0.4f);
    }

    // Options: a new tab's arrive rising and fading in; the column scrolls smoothly.
    const auto list = layout.list();
    const float scroll = state.shown_scroll;
    target_->PushAxisAlignedClip(box(layout.listClip()), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    target_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), fade), nullptr);
    place(lift + (1.0f - fade) * 16.0f);
    for (int i = 0; i < static_cast<int>(state.options.size()); ++i) {
        const auto& o = state.options[static_cast<size_t>(i)];
        const auto r = layout.option(state.options, i, scroll);
        if (r.bottom < list.top - 20 || r.top - layout.headingHeight(o) > list.bottom + 20) continue;
        if (!o.section.empty()) {
            // Sit closer to the controls below than the ones above (Gestalt proximity) for clear section breaks.
            const float y = r.top - 22.0f;
            const float left = r.left + 5;
            textLine(o.section, left, y, r.right - left, settings_body_font_.Get(), gray(1, 0.78f));
            const float rule = left + textAdvance(o.section, settings_body_font_.Get()) + 16;
            if (rule < r.right) line(rule, y, r.right - 4, y, gray(1, 0.18f), 1.0f);
        }
        const bool focused = state.row == i;
        const auto name_ink = gray(1, focused ? 0.97f : 0.85f);
        const auto row_panel = [&](bool hovered) {
            draw(ui::Card{.r = r, .lit = focused ? 1.0f : hovered ? 0.4f : 0.0f});
        };
        switch (o.kind) {
        case Kind::cards:
            labelLine(o.title, r.left + 4, r.top + 12, r.right - r.left - 8, settings_body_font_.Get(), gray(1, 0.55f));
            for (int c = 0; c < static_cast<int>(o.cards.size()); ++c) {
                const auto cr = layout.card(state.options, i, c, scroll);
                if (cr.right < layout.listClip().left || cr.left > layout.listClip().right) continue;
                const bool hovered = state.hover.kind == theme_ui::Hit::card && state.hover.index == i && state.hover.slot == c;
                drawThemeCard(o, c, cr.left, cr.top, cr.right, cr.bottom, c == o.current, focused && c == o.current, hovered);
            }
            break;
        case Kind::toggle: {
            row_panel(!o.locked && state.hover.index == i && state.hover.kind == theme_ui::Hit::toggle);
            const float y = middle(r), right = r.right - 22;
            const auto* label = (!o.locked && o.on) ? tr(L"Włączone") : tr(L"Wyłączone");
            const float label_width = std::max(textAdvance(tr(L"Włączone"), settings_body_font_.Get()),
                                               textAdvance(tr(L"Wyłączone"), settings_body_font_.Get())) + 4;
            const float room = right - 52 - 16 - (r.left + 22);
            const bool show_label = textAdvance(o.title, settings_body_font_.Get()) + label_width + 16 <= room;
            const auto title_ink = o.locked ? gray(1, 0.36f) : name_ink;
            if (!o.note.empty()) {
                const float text_w = show_label ? room - label_width - 16 : room;
                textLine(o.title, r.left + 22, y - 10, text_w, settings_body_font_.Get(), title_ink);
                textLine(o.note, r.left + 22, y + 12, room, toast_sub_font_.Get(), gray(1, o.locked ? 0.32f : 0.54f));
            } else {
                textLine(o.title, r.left + 22, y, show_label ? room - label_width - 16 : room, settings_body_font_.Get(), title_ink);
            }
            if (show_label) textLine(label, right - 52 - 16 - label_width, y, label_width, settings_body_font_.Get(),
                                     palette::stateLabel(o.locked, o.locked ? 0.48f : 1.0f), DWRITE_TEXT_ALIGNMENT_TRAILING);
            draw(ui::Switch{.right = right, .y = y, .on = o.locked ? 0.0f : o.on_shown, .locked = o.locked});
            break;
        }
        case Kind::slider: {
            row_panel(false);
            const float text_y = r.top + theme_ui::Layout::slider_text;
            labelLine(o.title, r.left + 22, text_y, r.right - r.left - 130, settings_body_font_.Get(), name_ink);
            const auto t = layout.track(r), m = layout.minus(r), p = layout.plus(r);
            for (const auto* button : {&m, &p}) {
                const bool hovered = state.hover.index == i && state.hover.kind == (button == &m ? theme_ui::Hit::minus : theme_ui::Hit::plus);
                const float bx = (button->left + button->right) * 0.5f, by = middle(*button);
                brush(gray(1, hovered ? 0.2f : 0.1f)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(bx, by), 17, 17), solid_.Get());
                line(bx - 6, by, bx + 6, by, gray(1, 0.9f), 2);
                if (button == &p) line(bx, by - 6, bx, by + 6, gray(1, 0.9f), 2);
            }
            draw(ui::Slider{.left = t.left, .right = t.right, .y = middle(t), .level = o.level_shown, .focused = focused});
            textLine(o.value, r.right - 102, text_y, 80, settings_body_font_.Get(), gray(1, 0.6f), DWRITE_TEXT_ALIGNMENT_TRAILING);
            break;
        }
        case Kind::action: {
            row_panel(false);
            labelLine(o.title, r.left + 22, middle(r), r.right - r.left - 260, settings_body_font_.Get(), name_ink);
            const auto b = box(layout.actionButton(r));
            const bool hovered = state.hover.index == i && state.hover.kind == theme_ui::Hit::action;
            const bool bin_focus = focused && o.trash && state.card == 1;
            const auto ink = drawButton(b, focused && !bin_focus ? 1.0f : 0.0f, 1, false, hovered);
            labelLine(o.value, b.left, (b.top + b.bottom) * 0.5f, b.right - b.left, settings_body_font_.Get(), ink, DWRITE_TEXT_ALIGNMENT_CENTER);
            if (o.trash) { // A bin beside it: red under the pointer.
                const auto t = layout.trashButton(r);
                const bool over = state.hover.index == i && state.hover.kind == theme_ui::Hit::trash;
                const float tx = (t.left + t.right) * 0.5f, ty = middle(t);
                {
                    const OwnColours own(*this, own_colours_ || over || bin_focus); // White on red in the light interface too.
                    fill(t, over || bin_focus ? palette::dangerFill() : gray(1, 0.1f), 21);
                    const auto glyph = gray(1, over || bin_focus ? 0.98f : 0.8f);
                    line(tx - 8, ty - 6, tx + 8, ty - 6, glyph, 1.8f); line(tx - 3, ty - 6, tx - 3, ty - 9.5f, glyph, 1.8f);
                    line(tx + 3, ty - 6, tx + 3, ty - 9.5f, glyph, 1.8f); line(tx - 3, ty - 9.5f, tx + 3, ty - 9.5f, glyph, 1.8f);
                    brush(glyph); target_->DrawRoundedRectangle(corners::rect(D2D1::RectF(tx - 6, ty - 3, tx + 6, ty + 9), 2.5f, 2.5f), solid_.Get(), 1.8f);
                    line(tx - 2, ty - 0.5f, tx - 2, ty + 6, glyph, 1.4f); line(tx + 2, ty - 0.5f, tx + 2, ty + 6, glyph, 1.4f);
                }
                if (bin_focus) drawCompanionCardFocus(box(t), 4, 1, (t.bottom - t.top) * 0.5f);
            }
            break;
        }
        case Kind::fold: {
            const bool hovered = state.hover.index == i && state.hover.kind == theme_ui::Hit::fold;
            draw(ui::Card{.r = r, .lit = focused ? 1.0f : hovered ? 0.45f : o.on ? 0.25f : 0.0f});
            const float y = middle(r);
            const float room = r.right - r.left - 130;
            if (!o.note.empty()) {
                textLine(o.title, r.left + 22, y - 9, room, settings_body_font_.Get(), name_ink);
                textLine(o.note, r.left + 22, y + 11, room, toast_sub_font_.Get(), gray(1, 0.50f));
            } else {
                textLine(o.title, r.left + 22, y, room, settings_body_font_.Get(), name_ink);
            }
            textLine(o.on ? tr(L"Ukryj") : tr(L"Pokaż"), r.right - 114, y, 70, toast_sub_font_.Get(),
                     o.on ? uiAccent(0.92f) : gray(1, focused ? 0.85f : 0.48f), DWRITE_TEXT_ALIGNMENT_TRAILING);
            const float cx = r.right - 28;
            const auto chev = o.on ? uiAccent(0.95f) : gray(1, focused ? 0.95f : 0.65f);
            if (o.on) {
                line(cx - 6, y - 2.5f, cx, y + 3.5f, chev, 2.0f);
                line(cx, y + 3.5f, cx + 6, y - 2.5f, chev, 2.0f);
            } else {
                line(cx - 2.5f, y - 6, cx + 3.5f, y, chev, 2.0f);
                line(cx + 3.5f, y, cx - 2.5f, y + 6, chev, 2.0f);
            }
            break;
        }
        }
    }
    // Wyglądy: Cofnij zmiany and Zapisz wygląd, the saved looks under them as rows; or the name field while naming.
    if (state.current() == theme_ui::Tab::looks) {
        const auto sc = state.shown_scroll;
        if (state.naming) {
            const auto field = layout.nameField(sc);
            fill(field, gray(1, 0.07f), 22);
            outline(field, uiAccent(0.9f), 1.5f, 22);
            textLine(tr(L"Nazwa:"), field.left + 18, middle(field), 70, settings_body_font_.Get(), gray(1, 0.55f));
            const float tx = field.left + 84;
            textLine(state.name, tx, middle(field), field.right - tx - 14, settings_body_font_.Get(), gray(0.97f));
            const float cursor = tx + textAdvance(state.name, settings_body_font_.Get()) + 2;
            if ((GetTickCount64() / 530) % 2 == 0) { brush(gray(0.97f)); target_->FillRectangle(D2D1::RectF(cursor, field.top + 12, cursor + 1.5f, field.bottom - 12), solid_.Get()); }
            for (const auto& [rect, caption, hit, primary] : {std::tuple{layout.nameOk(sc), tr(L"Zapisz"), theme_ui::Hit::name_ok, true},
                                                             std::tuple{layout.nameCancel(sc), tr(L"Anuluj"), theme_ui::Hit::name_cancel, false}}) {
                const auto b = box(rect);
                const auto ink = primary ? drawPrimary(b, 0, 1, state.hover.kind == hit) : drawButton(b, 0, 1, false, state.hover.kind == hit);
                textLine(caption, b.left, (b.top + b.bottom) * 0.5f, b.right - b.left, settings_body_font_.Get(), ink, DWRITE_TEXT_ALIGNMENT_CENTER);
            }
        } else {
            const auto u = box(layout.undo(sc)), sv = box(layout.saveButton(sc));
            const auto undo_ink = drawButton(u, state.item == theme_ui::State::undo_item ? 1.0f : 0.0f, 1, false, state.hover.kind == theme_ui::Hit::revert);
            textLine(tr(L"Cofnij zmiany"), u.left, (u.top + u.bottom) * 0.5f, u.right - u.left, settings_body_font_.Get(), undo_ink, DWRITE_TEXT_ALIGNMENT_CENTER);
            const auto save_ink = drawButton(sv, state.item == theme_ui::State::save_item ? 1.0f : 0.0f, 1, false, state.hover.kind == theme_ui::Hit::save);
            textLine(tr(L"Zapisz styl z dźwiękiem…"), sv.left, (sv.top + sv.bottom) * 0.5f, sv.right - sv.left, settings_body_font_.Get(), save_ink, DWRITE_TEXT_ALIGNMENT_CENTER);
        }
        const auto drawLookSection = [&](const wchar_t* heading, float y) {
            if (y < list.top - 24 || y > list.bottom + 24) return;
            const float left = list.left + 5;
            textLine(heading, left, y, list.right - left, settings_body_font_.Get(), gray(1, 0.78f));
            const float rule = left + textAdvance(heading, settings_body_font_.Get()) + 16;
            if (rule < list.right) line(rule, y, list.right - 4, y, gray(1, 0.18f), 1.0f);
        };
        if (state.builtins > 0) drawLookSection(tr(L"Gotowe style"), layout.chip(0, sc, state.builtins).top - 20.0f);
        if (static_cast<int>(state.saved.size()) > state.builtins && state.builtins > 0)
            drawLookSection(tr(L"Twoje style"), layout.chip(state.builtins, sc, state.builtins).top - 20.0f);
        for (int i = 0; i < static_cast<int>(state.saved.size()); ++i) {
            const auto r = layout.chip(i, sc, state.builtins);
            if (r.bottom < list.top - 20 || r.top > list.bottom + 20) continue;
            const bool focused = state.item == theme_ui::State::first_saved + i;
            const bool hovered = (state.hover.kind == theme_ui::Hit::chip || state.hover.kind == theme_ui::Hit::chip_delete) && state.hover.index == i;
            const bool active = state.active == i;
            fill(r, gray(1, active ? 0.14f : hovered || focused ? 0.1f : 0.045f), 16);
            outline(r, gray(1, active ? 0.24f : 0.08f), 1.0f, 16);
            const bool ready = i < state.builtins; // Ready-made: no bin, a "gotowy" tag instead.
            const bool delete_visible = !ready && (focused || hovered);
            const auto art = theme_ui::Layout::chipPicture(r);
            const auto sample = static_cast<size_t>(i) < state.samples.size() ? state.samples[static_cast<size_t>(i)] : theme_ui::State::Sample{};
            drawLayoutScene(sample.layout, box(art), active ? elapsed_ : 0.0f, active ? 1.0f : 0.0f);
            const float dot = art.right + 26, text_left = dot + 20; // Its accent; the look in use wears a ring round it.
            brush(sample.accent ? D2D1::ColorF(sample.accent) : uiAccent());
            target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(dot, middle(r)), 5.5f, 5.5f), solid_.Get());
            if (active) { brush(gray(1, 0.9f)); target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(dot, middle(r)), 9.5f, 9.5f), solid_.Get(), 1.8f); }
            if (ready) textLine(tr(L"gotowy"), r.right - 140, middle(r), 122, settings_body_font_.Get(), gray(1, 0.42f), DWRITE_TEXT_ALIGNMENT_TRAILING);
            textLine(state.saved[static_cast<size_t>(i)], text_left, middle(r), r.right - text_left - (delete_visible ? 60 : ready ? 150 : 20), settings_body_font_.Get(), gray(1, active || focused ? 0.97f : 0.75f));
            if (delete_visible) {
                const auto d = layout.chipDelete(r);
                const float dx = (d.left + d.right) * 0.5f, dy = middle(d);
                const bool over = state.hover.kind == theme_ui::Hit::chip_delete && state.hover.index == i;
                const bool red = over || (state.delete_armed && focused);
                const OwnColours own(*this, own_colours_ || red);
                brush(red ? palette::dangerFill() : gray(1, 0.14f)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(dx, dy), 13, 13), solid_.Get());
                line(dx - 4, dy - 4, dx + 4, dy + 4, gray(1, 0.95f), 1.6f); line(dx + 4, dy - 4, dx - 4, dy + 4, gray(1, 0.95f), 1.6f);
            }
            if (focused) drawCompanionCardFocus(box(r), 4, 1, 16);
        }
    }
    target_->PopLayer();
    place(lift);
    target_->PopAxisAlignedClip();
    if (const float total = state.current() == theme_ui::Tab::looks ? layout.looksTotal(state) : layout.total(state.options), room = list.bottom - list.top, overflow = total - room; overflow > 0) { // A scroll thumb.
        draw(ui::Scrollbar{.x = layout.listClip().right + 8, .top = list.top, .bottom = list.bottom, .offset = scroll, .range = overflow});
    }

    // The preview: the real home screen, live, in the screen's own proportions.
    const auto pv = layout.preview();
    if (state.current() == theme_ui::Tab::audio) {
        const auto find = [&](Id id) -> const theme_ui::Option* {
            for (const auto& option : state.options) if (option.id == id) return &option;
            return nullptr;
        };
        const float gap = 14, inset = 28, left = pv.left + inset, right = pv.right - inset;
        const auto channel = [&](Id source, Id volume, float top, float bottom, bool muted) {
            const auto* choice = find(source);
            if (!choice || choice->current < 0 || choice->current >= static_cast<int>(choice->cards.size())) return;
            const auto* slider = find(volume);
            const auto& focus = state.options[static_cast<size_t>(state.row)];
            const bool active = focus.id == source || focus.id == volume ||
                (source == Id::music_theme && focus.id == Id::theme_music_file) ||
                (source == Id::ui_sound && (focus.id == Id::ui_muted || focus.id == Id::sound_themes));
            const theme_ui::Rect panel{pv.left, top, pv.right, bottom};
            fill(panel, gray(1, active ? 0.095f : 0.05f), 18);
            outline(panel, active ? uiAccent(0.55f) : gray(1, 0.12f), 1.5f, 18);
            const float h = bottom - top;
            labelLine(choice->section, left, top + h * .23f, right - left - 140, settings_body_font_.Get(), gray(1, .7f));
            labelLine(choice->cards[static_cast<size_t>(choice->current)].label, left, top + h * .51f,
                      right - left, settings_heading_font_.Get(), gray(.96f));
            if (!slider) return;
            labelLine(muted ? std::wstring(tr(L"Wyciszone")) : slider->value, right - 140, top + h * .23f,
                      140, settings_body_font_.Get(), gray(.96f), DWRITE_TEXT_ALIGNMENT_TRAILING);
            const float y = top + h * .79f;
            fill({left, y - 4, right, y + 4}, gray(1, .14f), 4);
            const float length = (right - left) * std::clamp(slider->level_shown, 0.f, 1.f);
            if (length > 0) fill({left, y - 4, left + length, y + 4}, muted ? gray(1, .3f) : uiAccent(), 4);
        };
        const auto* mute = find(Id::ui_muted);
        channel(Id::ui_sound, Id::ui_volume, pv.top, middle(pv) - gap / 2, mute && mute->on);
        const auto* volume = find(Id::ui_volume);
        if (volume && volume->level > 0 && !(mute && mute->on) && state.status.empty() &&
            state.options[static_cast<size_t>(state.row)].id == Id::ui_sound) {
            const auto bar = layout.statusLine();
            const float x = bar.left + drawHintGlyph({HintButton::accept, {}, {}}, bar.left, middle(bar), 1) + 10;
            labelLine(tr(L"Odsłuchaj zestaw"), x, middle(bar), bar.right - x, settings_body_font_.Get(), gray(1, .72f));
        }
        channel(Id::music_theme, Id::music, middle(pv) + gap / 2, pv.bottom, false);
    } else if (scene) {
        const auto rect = corners::rect(box(pv), 18, 18);
        Microsoft::WRL::ComPtr<ID2D1RoundedRectangleGeometry> mask;
        if (SUCCEEDED(factory_->CreateRoundedRectangleGeometry(rect, mask.GetAddressOf()))) {
            target_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), mask.Get()), nullptr);
            target_->DrawBitmap(theme_scene_bitmap_.Get(), rect.rect, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
            if (state.scene_in < 1.0f) { brush(D2D1::ColorF(0.01f, 0.012f, 0.016f, 1.0f - smoothFade(std::clamp((state.scene_in - 0.2f) / 0.8f, 0.0f, 1.0f)))); target_->FillRectangle(rect.rect, solid_.Get()); }
            if (state.current() == theme_ui::Tab::startup && !state.bar && state.row >= 0 && state.row < static_cast<int>(state.options.size())) {
                const auto& focused_opt = state.options[static_cast<size_t>(state.row)];
                if (focused_opt.id == Id::exit_color || (focused_opt.id == Id::exit_animation && focused_opt.current > 0))
                    drawExitPreview(rect.rect);
            }
            target_->PopLayer();
        }
        brush(gray(1, 0.14f)); target_->DrawRoundedRectangle(rect, solid_.Get(), 1.0f);
    } else drawThemePreview(pv.left, pv.top, pv.right, pv.bottom);

    // Under it: what just happened, or the focused option's name; and what that option does.
    const auto caption = layout.statusLine();
    const theme_ui::Option* focused = !state.bar && state.row >= 0 && state.row < static_cast<int>(state.options.size()) ?
        &state.options[static_cast<size_t>(state.row)] : nullptr;
    if (!state.status.empty())
        textLine(state.status, caption.left + 4, middle(caption), caption.right - caption.left - 8, settings_body_font_.Get(), gray(1, 0.8f));
    else if (focused && !focused->help.empty() && focused->id != Id::ui_sound)
        labelLine(focused->title, caption.left + 4, middle(caption), caption.right - caption.left - 8, settings_body_font_.Get(), gray(1, 0.92f));
    if (focused && !focused->help.empty()) {
        const auto r = layout.helpText();
        paragraph(focused->help, r.left + 4, r.top, r.right - r.left - 4, settings_body_font_.Get(), gray(1, 0.6f), 3);
    }
    target_->PopLayer();
    target_->SetTransform(D2D1::Matrix3x2F::Scale(base, base));
}
