#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "grid_layout.hpp"
#include "strips_layout.hpp"

#include <algorithm>
#include <cmath>

using namespace render_detail;
using Microsoft::WRL::ComPtr;
using palette::gray;

namespace {
D2D1_COLOR_F faded(D2D1_COLOR_F c, float alpha) { c.a = alpha; return c; }
}

void Renderer::drawStrips() {
    const float width = viewport_.width, height = viewport_.height;
    brush(D2D1::ColorF(0.02f, 0.022f, 0.026f));
    target_->FillRectangle(D2D1::RectF(0, 0, width, height), solid_.Get());
    for (size_t i = 0; i < cards_->size(); ++i) if (i != selected_) drawStrip((*cards_)[i], i);
    if (const float launch = smoothFade(context_->launch_progress); launch > 0.001f) {
        brush(D2D1::ColorF(0.008f, 0.012f, 0.016f, launch * 0.82f));
        target_->FillRectangle(D2D1::RectF(0, 0, width, height), solid_.Get());
    }
    drawStrip((*cards_)[selected_], selected_);
    // The category tabs above and the button hints below read over any picture.
    const auto shade = [&](float from, float to, float strength) {
        ComPtr<ID2D1GradientStopCollection> stops;
        ComPtr<ID2D1LinearGradientBrush> gradient;
        const D2D1_GRADIENT_STOP list[] = {{0, D2D1::ColorF(0, 0, 0, strength)}, {1, D2D1::ColorF(0, 0, 0, 0)}};
        if (SUCCEEDED(createStops(list, 2, stops.GetAddressOf())) &&
            SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, from), D2D1::Point2F(0, to)), stops.Get(), gradient.GetAddressOf())))
            target_->FillRectangle(D2D1::RectF(0, std::min(from, to), width, std::max(from, to)), gradient.Get());
    };
    shade(0, 180, 0.78f);
    shade(height, height - 90, 0.5f);
    beginScreenForeground();
}

// One strip: a game's background (its poster where there is none) or a platform's colour with its logo; the name at the
// foot. It is one picture at one size, narrow or wide: a strip that opens only uncovers more of it.
void Renderer::drawStrip(const GameCard& card, size_t index) {
    const strips_layout::Layout layout{viewport_.width, viewport_.height, context_->strips_slanted};
    const float h = viewport_.height, w = card.width(), x = card.x, tilt = layout.tilt(), alpha = card.opacity;
    if (alpha < 0.01f || x - tilt * 0.5f > viewport_.width || x + w + tilt * 0.5f < 0) return;
    ComPtr<ID2D1PathGeometry> shape;
    ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(factory_->CreatePathGeometry(shape.GetAddressOf())) || FAILED(shape->Open(sink.GetAddressOf()))) return;
    sink->BeginFigure(D2D1::Point2F(x + tilt * 0.5f, 0), D2D1_FIGURE_BEGIN_FILLED);
    sink->AddLine(D2D1::Point2F(x + w + tilt * 0.5f, 0));
    sink->AddLine(D2D1::Point2F(x + w - tilt * 0.5f, h));
    sink->AddLine(D2D1::Point2F(x - tilt * 0.5f, h));
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    if (FAILED(sink->Close())) return;
    const OwnColours own(*this); // Words on pictures: the same in the light interface.
    const auto& game = card.game;
    const bool focused = index == selected_, played = isGame(game);
    const float narrow = layout.narrow(), wide = layout.wide(cards_->size());
    const float open = std::clamp((w - narrow) / std::max(1.0f, wide - narrow), 0.0f, 1.0f);
    const auto frame = D2D1::RectF(x - tilt * 0.5f, 0, x + w + tilt * 0.5f, h);
    const float centre = x + w * 0.5f, across = wide + tilt;
    const auto whole = D2D1::RectF(centre - across * 0.5f, 0, centre + across * 0.5f, h); // The picture's place, as on the wide strip.
    const bool still_game = sessionOf(game) == SessionState::frozen;
    const float bright = 0.82f + 0.18f * open;
    const auto imageOf = [&](CoverSlots& images) -> Cover* { return index < images.size() && images[index].bitmap ? &images[index] : nullptr; };
    Cover* hero = imageOf(heroes_);
    Cover* poster = imageOf(posters_);
    Cover* cover = imageOf(covers_);
    const bool logo_tile = logoTile(game);
    D2D1_COLOR_F tone = pictureTone(index, 0.085f);
    if (logo_tile) {
        const auto own_colour = platformColor(game.platform);
        tone = D2D1::ColorF(own_colour.r * 0.55f, own_colour.g * 0.55f, own_colour.b * 0.55f);
    } else if (!played && !hero && !poster && !cover) tone = D2D1::ColorF(0.075f, 0.082f, 0.095f);

    target_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), shape.Get()), nullptr);
    brush(faded(tone, alpha));
    target_->FillRectangle(frame, solid_.Get());
    const float shown = hero ? reveal(*hero) : 0.0f;
    float foot = h;
    if (!logo_tile) if (Cover* still = poster ? poster : cover; still && shown < 0.999f)
        fillImage(*still, whole, 0, alpha * reveal(*still) * bright, still_game);
    if (hero && shown > 0.001f) {
        const auto pixels = hero->bitmap->GetSize();
        foot = std::clamp(pixels.width > 0 ? across * pixels.height / pixels.width : h, h * 0.74f, h);
        if (foot < h) { brush(faded(tone, alpha * shown)); target_->FillRectangle(frame, solid_.Get()); }
        fillImage(*hero, D2D1::RectF(whole.left, 0, whole.right, foot), 0, alpha * shown * (logo_tile ? 0.45f + 0.35f * open : bright), still_game);
    }
    // Every picture goes down into its own colour, where the words are.
    ComPtr<ID2D1GradientStopCollection> stops;
    ComPtr<ID2D1LinearGradientBrush> shade;
    const auto deep = D2D1::ColorF(tone.r * 0.72f, tone.g * 0.72f, tone.b * 0.72f);
    const D2D1_GRADIENT_STOP list[] = {{0, faded(deep, 0)}, {0.55f, faded(deep, 0.6f * alpha)}, {0.97f, faded(deep, alpha)}, {1, faded(deep, alpha)}};
    if (SUCCEEDED(createStops(list, 4, stops.GetAddressOf())) &&
        SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, foot * 0.42f), D2D1::Point2F(0, foot)), stops.Get(), shade.GetAddressOf())))
        target_->FillRectangle(frame, shade.Get());
    if (!focused) { brush(D2D1::ColorF(0, 0, 0, 0.26f * (1 - open) * alpha)); target_->FillRectangle(frame, solid_.Get()); }

    // What a strip without a picture is: the store's or console's logo, or the special tile's glyph.
    const float middle = x + layout.lean(h * 0.42f), room = std::min(w, wide);
    if (logo_tile && cover) {
        const auto pixels = cover->bitmap->GetPixelSize();
        const auto source = cover->has_ink_bounds ? cover->ink_bounds : D2D1::RectF(0, 0, static_cast<float>(pixels.width), static_cast<float>(pixels.height));
        const float ink_w = source.right - source.left, ink_h = source.bottom - source.top;
        if (ink_w > 0 && ink_h > 0) {
            const float scale = std::min(std::min(room * 0.66f, 420.0f) / ink_w, h * 0.16f / ink_h), lw = ink_w * scale, lh = ink_h * scale;
            const float cx = middle + w * 0.5f, cy = h * 0.42f;
            target_->DrawBitmap(cover->bitmap.Get(), D2D1::RectF(cx - lw * 0.5f, cy - lh * 0.5f, cx + lw * 0.5f, cy + lh * 0.5f),
                                alpha * reveal(*cover) * (focused ? 1.0f : 0.8f), D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &source);
        }
    } else if (!played && !logo_tile) {
        const float side = std::min(narrow * 0.72f, 170.0f);
        if (game.kind == GameKind::all || game.kind == GameKind::category) {
            const float cx = middle + w * 0.5f, cy = h * 0.42f, cell = side * 0.2f, gap = cell * 0.3f;
            brush(gray(0.94f, 0.9f * alpha));
            for (int tile = 0; tile < 4; ++tile) {
                const float left = tile % 2 ? cx + gap * 0.5f : cx - gap * 0.5f - cell, top = tile / 2 ? cy + gap * 0.5f : cy - gap * 0.5f - cell;
                target_->DrawRoundedRectangle(corners::rect(D2D1::RectF(left, top, left + cell, top + cell), cell * 0.25f, cell * 0.25f), solid_.Get(), 2.4f);
            }
        } else drawXmbTileIcon(card, index, middle + (w - side) * 0.5f, h * 0.42f - side * 0.5f, side, alpha);
    }

    // The words: a narrow strip its name, small; the wide one the logo (or the name, large) and the facts.
    const float base = h - strips_layout::foot;
    if (const float small_words = alpha * (1 - smoothFade(open * 2.5f)); small_words > 0.01f && !(logo_tile && cover)) {
        const float left = x + layout.lean(base) + 14, room_for = narrow - 28;
        const float height = paragraph(game.name, left, 0, room_for, menu_font_.Get(), gray(0.96f, small_words), 2, false);
        paragraph(game.name, left, base - height, room_for, menu_font_.Get(), gray(0.96f, small_words), 2);
    }
    if (const float words = focused ? alpha * smoothFade((open - 0.4f) / 0.6f) * smoothFade(detail_) : 0.0f; words > 0.01f) {
        const float lift = 8 * (1 - smoothFade(detail_)), left = std::max(x + layout.lean(base) + 46, 57.0f);
        const float right = std::min(x + w - tilt * 0.5f - 24, viewport_.width - 57), span = right - left;
        const std::wstring facts = context_->strips_facts;
        float bottom = base;
        if (played) { drawGameFacts(game, facts, left, bottom - 11, span, words); bottom -= 40; }
        const float room_for = std::min(h * 0.2f, 210.0f);
        if (played) drawLogoOrName(game, D2D1::RectF(left, bottom - room_for + lift, left + std::min(520.0f, span * 0.72f), bottom + lift), words);
        else {
            const float height = paragraph(game.name, left, 0, span, hero_font_.Get(), gray(0.98f, words), 2, false);
            paragraph(game.name, left, bottom - height + lift, span, hero_font_.Get(), gray(0.98f, words), 2);
        }
    }
    target_->PopLayer();
    // The seam between strips, then the focus along the wide one's edges.
    brush(D2D1::ColorF(0, 0, 0, 0.75f * alpha));
    target_->DrawGeometry(shape.Get(), solid_.Get(), 3.0f);
    if (const float emphasis = focused ? card.emphasis * alpha : 0.0f; emphasis > 0.004f) {
        const auto accent = uiAccent();
        for (const float side : {x, x + w}) {
            if (glowAlpha() > 0.004f) line(side + tilt * 0.5f, 0, side - tilt * 0.5f, h, faded(accent, emphasis * glowAlpha() * (0.05f + glowPulse() * 0.12f)), glowWidth(13.0f));
            line(side + tilt * 0.5f, 0, side - tilt * 0.5f, h, faded(accent, emphasis * 0.95f), 3.2f);
        }
    }
    if (game.installation.active()) {
        const auto percent = game.installation.percent();
        const float left = x + layout.lean(h * 0.5f) + 12;
        drawCardStatus(left, h * 0.5f - 60, std::max(60.0f, w - 24), 120, alpha, installationText(game.installation), percent ? *percent / 100.0f : 0.0f, uiAccent(alpha));
    }
}
