#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "xmb_layout.hpp"
#include "occlusion_mask.hpp"

#include <d2d1effects.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace {
using palette::gray;
using render_detail::smoothFade;
}

void Renderer::drawXmb() {
    const auto& cards = *cards_;
    const size_t top = std::min(context_->xmb_top, cards.size());
    const auto bounds = D2D1::RectF(0, 0, viewport_.width, viewport_.height);
    std::vector<Microsoft::WRL::ComPtr<ID2D1Geometry>> tiles;
    if (top < cards.size()) for (size_t i = 0; i < top; ++i) {
        const auto& card = cards[i];
        if (card.opacity < 0.01f || card.size <= 0 || card.x > viewport_.width + 45 || card.x + card.width() < -45) continue;
        const float zoom = i == selected_ ? 1 + 0.13f * smoothFade(context_->launch_progress) : 1;
        const float dx = card.width() * (zoom - 1) * 0.5f, dy = card.size * (zoom - 1) * 0.5f;
        const float previous = squircle_corner_;
        if (context_->xmb_landscape && isGame(card.game)) squircle_corner_ = 0.4f;
        tiles.push_back(tileShape(D2D1::RectF(card.x - dx, card.y - dy, card.x + card.width() + dx, card.y + card.size + dy), tile_shape_));
        squircle_corner_ = previous;
    }
    const auto mask = occlusionMask(factory_.Get(), bounds, tiles);
    // The column fades out towards the bottom edge (and the hints there) instead of being cut by it.
    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> bottom_fade;
    {
        Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> stops;
        const D2D1_GRADIENT_STOP fade_stops[] = {{0, D2D1::ColorF(0, 0, 0, 1)}, {1, D2D1::ColorF(0, 0, 0, 0)}};
        if (SUCCEEDED(createStops(fade_stops, 2, stops.GetAddressOf())))
            target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, viewport_.height - 140),
                D2D1::Point2F(0, viewport_.height - 36)), stops.Get(), bottom_fade.GetAddressOf());
    }
    if (bottom_fade) target_->PushLayer(D2D1::LayerParameters(bounds, nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
        D2D1::IdentityMatrix(), 1.0f, bottom_fade.Get()), nullptr);
    // Column cards, labels and the moving focus outline travel behind the whole top row.
    // Its translucent tile fills must not let the scrolling artwork bleed through.
    if (mask) target_->PushLayer(D2D1::LayerParameters(bounds, mask.Get()), nullptr);
    for (size_t i = top; i < cards.size(); ++i) if (i != selected_) drawCard(cards[i], i);
    drawXmbLabels();
    if (mask) target_->PopLayer();
    if (bottom_fade) target_->PopLayer();
    for (size_t i = 0; i < top; ++i) if (i != selected_) drawCard(cards[i], i);
    drawXmbCaption();
    drawXmbLogo();
    const float focus = smoothFade(context_->launch_progress);
    if (focus > 0.001f) {
        brush(D2D1::ColorF(0.008f, 0.012f, 0.016f, focus * 0.82f));
        target_->FillRectangle(bounds, solid_.Get());
    }
    if (selected_ < cards.size()) {
        if (mask && selected_ >= top) target_->PushLayer(D2D1::LayerParameters(bounds, mask.Get()), nullptr);
        drawCard(cards[selected_], selected_);
        if (mask && selected_ >= top) target_->PopLayer();
    }
    // Her line beside her tile of the row (right of it: the focused tile and its caption sit left).
    if (context_->companion && focus < 0.001f)
        for (size_t i = 0; i < top; ++i) {
            const auto& card = cards[i];
            if (card.game.kind != GameKind::companion || card.opacity < 0.01f || card.x + card.size < 0 || card.x > viewport_.width) continue;
            const auto rect = D2D1::RectF(card.x, card.y, card.x + card.size, card.y + card.size);
            drawCompanionTileBubble(rect, card.y + card.size * 1.06f - card.size * 1.04f * 0.44f, card.opacity, false);
        }
}

float Renderer::xmbTransparency(size_t index, bool selected) const {
    if (selected) return 1.0f;
    const size_t top = context_->xmb_top;
    if (index < top && context_->xmb_icons_only && index != context_->xmb_column) return 0.38f;
    return 1.0f;
}

void Renderer::drawXmbTileIcon(const GameCard& card, size_t index, float x, float y, float size, float transparency, D2D1_COLOR_F tone) {
    const auto base = D2D1::Matrix3x2F::Scale(viewport_.scale, viewport_.scale);
    const auto toned = [&](float alpha) -> D2D1_COLOR_F { return D2D1::ColorF(tone.r, tone.g, tone.b, alpha * transparency); };
    if (card.game.kind == GameKind::back) { // A row opened in place (home_inside.cpp): the way out of it.
        target_->SetTransform(base);
        const float cx = x + size * 0.5f, cy = y + size * 0.5f, reach = size * 0.15f, stroke = std::max(2.0f, size * 0.03f);
        const auto ink = toned(0.88f);
        line(cx - reach, cy, cx + reach, cy, ink, stroke);
        line(cx - reach, cy, cx - reach * 0.2f, cy - reach * 0.8f, ink, stroke);
        line(cx - reach, cy, cx - reach * 0.2f, cy + reach * 0.8f, ink, stroke);
        return;
    }
    if (card.game.kind == GameKind::category) {
        if (const auto it = context_->collection_logos.find(card.game.app_id); it != context_->collection_logos.end()) {
            target_->SetTransform(base);
            const float p = size * 0.09f;
            if (drawCollectionLogo(it->second, D2D1::RectF(x + p, y + p, x + size - p, y + size - p), transparency)) return;
        }
        if (card.game.source_id == "xmb:clock" || card.game.source_id == "xmb:star") {
            target_->SetTransform(base);
            const float cx = x + size * 0.5f, cy = y + size * 0.5f;
            const float stroke = std::max(1.6f, size * 0.018f);
            const auto ink = toned(0.9f);
            if (!controller_art_stroke_)
                factory_->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
                                                                        D2D1_LINE_JOIN_ROUND), nullptr, 0, controller_art_stroke_.GetAddressOf());
            if (card.game.source_id == "xmb:clock") {
                desktopGlyph(desktop_ui::glyph::history, cx, cy, size * 0.48f, ink);
                return;
            }
            Microsoft::WRL::ComPtr<ID2D1PathGeometry> star;
            Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
            if (SUCCEEDED(factory_->CreatePathGeometry(star.GetAddressOf())) && SUCCEEDED(star->Open(sink.GetAddressOf()))) {
                const float sy = cy + size * 0.018f, outer = size * 0.215f, inner = size * 0.095f;
                for (int k = 0; k < 10; ++k) {
                    const float angle = -std::numbers::pi_v<float> * 0.5f + k * std::numbers::pi_v<float> * 0.2f;
                    const float r = (k % 2) ? inner : outer;
                    const auto pt = D2D1::Point2F(cx + std::cos(angle) * r, sy + std::sin(angle) * r);
                    if (k == 0) sink->BeginFigure(pt, D2D1_FIGURE_BEGIN_FILLED);
                    else sink->AddLine(pt);
                }
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                if (SUCCEEDED(sink->Close())) {
                    brush(toned(0.12f));
                    target_->FillGeometry(star.Get(), solid_.Get());
                    brush(ink);
                    target_->DrawGeometry(star.Get(), solid_.Get(), stroke * 1.05f, controller_art_stroke_.Get());
                }
            }
            return;
        }
        // 2x2 preview of the collection's first covers, in unit tile space like the cover fill.
        target_->SetTransform(D2D1::Matrix3x2F::Scale(size, size) * D2D1::Matrix3x2F::Translation(x, y) * base);
        constexpr float pad = 0.1f, gap = 0.05f, cell = (1.0f - 2 * pad - gap) / 2;
        for (int slot = 0; slot < 4; ++slot) {
            const float left = pad + (slot % 2) * (cell + gap), top = pad + (slot / 2) * (cell + gap);
            const auto shape = tileShape(D2D1::RectF(left, top, left + cell, top + cell), tile_shape_);
            if (!shape) continue;
            const Cover* thumbnail = index < tile_thumbnails_.size() ? &tile_thumbnails_[index][slot] : nullptr;
            if (thumbnail && thumbnail->bitmap && thumbnail->brush) {
                const auto pixels = thumbnail->bitmap->GetPixelSize();
                const float zoom = cell / static_cast<float>(std::max(1u, std::min(pixels.width, pixels.height)));
                const float w = pixels.width * zoom, h = pixels.height * zoom;
                const float offset_x = left + std::clamp(cell * 0.5f - thumbnail->focus.x * w, cell - w, 0.0f);
                const float offset_y = top + std::clamp(cell * 0.5f - thumbnail->focus.y * h, cell - h, 0.0f);
                thumbnail->brush->SetTransform(D2D1::Matrix3x2F::Scale(zoom, zoom) * D2D1::Matrix3x2F::Translation(offset_x, offset_y));
                thumbnail->brush->SetOpacity(transparency);
                target_->FillGeometry(shape.Get(), thumbnail->brush.Get());
            } else {
                brush(gray(1, 0.07f * transparency));
                target_->FillGeometry(shape.Get(), solid_.Get());
            }
        }
        if (const auto icon = context_->collection_icons.find(card.game.source_id); icon != context_->collection_icons.end()) {
            target_->SetTransform(base);
            const float disc = size * 0.17f, mid_x = x + size * 0.5f, mid_y = y + size * 0.5f;
            brush(D2D1::ColorF(0.04f, 0.05f, 0.06f, 0.86f * transparency));
            target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(mid_x, mid_y), disc, disc), solid_.Get());
            desktopGlyph(icon->second, mid_x, mid_y, disc, D2D1::ColorF(0.96f, 0.96f, 0.96f, transparency));
        }
        return;
    }
    target_->SetTransform(base);
    const float cx = x + size * 0.5f, cy = y + size * 0.5f;
    const float stroke = std::max(1.6f, size * 0.018f);
    const auto ink = toned(0.9f);
    if (card.game.kind == GameKind::companion) {
        // Towarzyszka: her close-up in the tile, over a dark graphite (opaque on bright backgrounds too).
        if (!context_->companion) return;
        if (const auto shape = tileShape(D2D1::RectF(x, y, x + size, y + size), tile_shape_)) {
            brush(D2D1::ColorF(0.075f, 0.075f, 0.082f, 0.96f * transparency)); target_->FillGeometry(shape.Get(), solid_.Get());
            drawCompanionInTile(shape.Get(), cx, y + size * 1.06f, size * 1.04f, transparency);
        }
        return;
    }
    if (card.game.kind == GameKind::glance) {
        // Glance: its glyph over a cool blue tint.
        if (const auto shape = tileShape(D2D1::RectF(x, y, x + size, y + size), tile_shape_)) {
            brush(D2D1::ColorF(0.26f, 0.57f, 0.92f, 0.22f * transparency)); target_->FillGeometry(shape.Get(), solid_.Get());
        }
        drawGlanceGlyph(cx, cy, size * 0.36f, ink);
        return;
    }
    if (card.game.kind == GameKind::screenshots) {
        drawScreenshotGlyph(cx, cy, size * 0.42f, ink);
        return;
    }
    if (card.game.kind == GameKind::music) {
        if (context_->music_playing) {
            if (const auto shape = tileShape(D2D1::RectF(x, y, x + size, y + size), tile_shape_)) {
                brush(uiAccent(0.14f * transparency));
                target_->FillGeometry(shape.Get(), solid_.Get());
            }
            if (context_->media_cover_slot >= 0) {
                drawMusicCoverRounded(context_->media_cover_slot, D2D1::RectF(x, y, x + size, y + size), 18.0f, 0.82f * transparency);
                brush(D2D1::ColorF(0.03f, 0.04f, 0.06f, 0.36f * transparency));
                target_->FillRoundedRectangle(corners::rect(D2D1::RectF(x, y, x + size, y + size), 18.0f, 18.0f), solid_.Get());
            }
        }
        desktopGlyph(0xE8D6, cx, cy, size * 0.36f, context_->music_playing ? uiAccent(transparency) : ink);
        return;
    }
    if (card.game.kind == GameKind::stores) { desktopGlyph(desktop_ui::glyph::shop, cx, cy, size * 0.42f, ink); return; }
    if (card.game.kind == GameKind::add) {
        // Dodaj grę: a plus in a ring.
        brush(ink);
        target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), size * 0.2f, size * 0.2f), solid_.Get(), stroke);
        line(cx - size * 0.09f, cy, cx + size * 0.09f, cy, ink, stroke * 1.3f);
        line(cx, cy - size * 0.09f, cx, cy + size * 0.09f, ink, stroke * 1.3f);
        return;
    }
    const bool settings = card.game.kind == GameKind::settings;
    desktopGlyph(settings ? desktop_ui::glyph::settings : desktop_ui::glyph::library,
                 cx, cy, size * (settings ? 0.48f : 0.43f), ink);
}

void Renderer::drawXmbGlowText(const std::wstring& value, float x, float y, float width, float height,
                               IDWriteTextFormat* format, D2D1_COLOR_F ink, float glow_alpha,
                               std::optional<DWRITE_TEXT_ALIGNMENT> alignment) {
    if (value.empty() || width <= 0 || height <= 0 || !format) return;
    const auto adjust = [&](IDWriteTextLayout* layout) {
        if (alignment) {
            layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
            layout->SetTextAlignment(*alignment);
        }
    };
    const uint32_t variant = alignment ? text_variant_line + 1 + static_cast<uint32_t>(*alignment) : 0;
    Microsoft::WRL::ComPtr<IDWriteTextLayout> created;
    auto* layout = text_layouts_.get(dwrite_.Get(), value, format, width, height, variant, adjust);
    if (!layout) {
        if (FAILED(dwrite_->CreateTextLayout(value.c_str(), static_cast<UINT32>(value.size()), format, width, height,
                                             created.GetAddressOf()))) return;
        adjust(created.Get()); layout = created.Get();
    }
    if (glow_alpha > 0.004f && realizer_) {
        DWRITE_TEXT_METRICS metrics{};
        if (SUCCEEDED(layout->GetMetrics(&metrics)) && metrics.widthIncludingTrailingWhitespace > 0.5f) {
            const float ink_left = x + std::max(0.0f, metrics.left);
            const float ink_right = std::min(x + width, ink_left + metrics.widthIncludingTrailingWhitespace + 4.0f);
            constexpr float pad = 20.0f;
            const auto origin = D2D1::Point2F(std::floor(ink_left - pad), std::floor(y - pad));
            const float needed_w = std::ceil((ink_right + pad - origin.x) / 64.0f) * 64.0f;
            const float needed_h = std::ceil((y + height + pad - origin.y) / 64.0f) * 64.0f;
            const auto available = orbit_target_ ? orbit_target_->GetSize() : D2D1::SizeF(0, 0);
            if (available.width < needed_w || available.height < needed_h) {
                orbit_ink_.Reset(); orbit_target_.Reset();
                target_->CreateCompatibleRenderTarget(D2D1::SizeF(std::max(available.width, needed_w),
                    std::max(available.height, needed_h)), orbit_target_.GetAddressOf());
            }
            if (orbit_target_) {
                if (!orbit_ink_) orbit_target_->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), orbit_ink_.GetAddressOf());
                if (!orbit_blur_) realizer_->CreateEffect(CLSID_D2D1GaussianBlur, orbit_blur_.GetAddressOf());
                if (orbit_ink_ && orbit_blur_) {
                    const float pulse = 0.5f + 0.5f * std::sin(elapsed_ * 2.4f);
                    // Light around the words in the light interface too: a dark one there would be a smudge.
                    orbit_ink_->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, std::min(1.0f, (0.185f + 0.315f * pulse) * glow_alpha)));
                    orbit_target_->BeginDraw();
                    orbit_target_->Clear(D2D1::ColorF(0, 0, 0, 0));
                    orbit_target_->SetTransform(D2D1::Matrix3x2F::Translation(-origin.x, -origin.y));
                    orbit_target_->DrawTextLayout(D2D1::Point2F(x, y), layout, orbit_ink_.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
                    const auto rendered = orbit_target_->EndDraw();
                    Microsoft::WRL::ComPtr<ID2D1Bitmap> bitmap;
                    if (SUCCEEDED(rendered) && SUCCEEDED(orbit_target_->GetBitmap(bitmap.GetAddressOf()))) {
                        orbit_blur_->SetInput(0, bitmap.Get());
                        orbit_blur_->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_BORDER_MODE_SOFT);
                        orbit_blur_->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, 6.2f);
                        realizer_->DrawImage(orbit_blur_.Get(), origin);
                        orbit_blur_->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, 2.4f);
                        realizer_->DrawImage(orbit_blur_.Get(), origin);
                        orbit_blur_->SetInput(0, nullptr);
                    }
                }
            }
        }
    }
    brush(ink);
    target_->DrawTextLayout(D2D1::Point2F(x, y), layout, solid_.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

void Renderer::drawXmbCaption() {
    const auto& cards = *cards_;
    const size_t top = context_->xmb_top;
    if (context_->xmb_column >= top || context_->xmb_column >= cards.size()) return;
    const auto& column_tile = cards[context_->xmb_column];
    const float center = column_tile.x + column_tile.width() * 0.5f;
    const float caption_alpha = context_->xmb_row < 0 ? 1.0f : 0.72f;
    const float caption_y = column_tile.y + column_tile.size + 10;
    // 17 px over 16 px (15 px was too small from the sofa); the band to the column holds both.
    const float glow = context_->xmb_title_glow && context_->xmb_row < 0 && isGame(column_tile.game) ?
        caption_alpha * (1.0f - smoothFade(context_->quick_progress)) : 0.0f;
    if (glow > 0.004f && toast_font_) {
        const auto tm = typeMetrics(toast_font_.Get());
        drawXmbGlowText(context_->xmb_caption, center - 180, caption_y + 11 - (tm.baseline - tm.cap * 0.5f), 360, tm.line,
                        toast_font_.Get(), gray(0.96f, caption_alpha), glow, DWRITE_TEXT_ALIGNMENT_CENTER);
    } else textLine(context_->xmb_caption, center - 180, caption_y + 11, 360, toast_font_.Get(), gray(0.96f, caption_alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
    if (!context_->xmb_subcaption_platform.empty()) {
        if (!context_->hide_meta) drawXmbPlatform(context_->xmb_subcaption_platform, center - 180, caption_y + 41, 360, caption_alpha, true);
    } else if (!context_->xmb_subcaption.empty())
        textLine(context_->xmb_subcaption, center - 180, caption_y + 33, 360, settings_body_font_.Get(), gray(0.64f, caption_alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
}

void Renderer::drawXmbPlatform(const std::wstring& platform, float x, float y, float width, float alpha, bool centered) {
    const bool progress = context_->xmb_progress >= 0 && (!centered || context_->xmb_row < 0);
    const bool badge = context_->xmb_platform_badge && !platform.empty();
    const float gap = progress && !platform.empty() ? 16.0f : 0.0f;
    const float label = badge ? drawPsfiveBadge(platform, 0, 0, alpha, false) :
        std::min(textAdvance(platform, settings_body_font_.Get()) + 4, width - (progress ? 76 : 0));
    const float bar = progress ? std::min(centered ? 160.0f : 190.0f, width - label - gap) : 0;
    if (centered) x += (width - label - gap - bar) * 0.5f;
    if (badge) drawPsfiveBadge(platform, x, y, alpha);
    else textLine(platform, x, y, label, settings_body_font_.Get(), gray(0.64f, alpha));
    if (bar >= 85) drawXmbProgress(x + label + gap, y, bar, alpha);
    else if (progress) textLine(std::to_wstring(context_->xmb_progress) + L"%", x + label + gap, y, 56, settings_body_font_.Get(), gray(0.90f, alpha));
}

void Renderer::drawXmbProgress(float x, float y, float width, float alpha) {
    const float track = width - 58;
    const auto bar = [&](float w, float opacity) {
        brush(gray(0.98f, opacity * alpha));
        target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, y - 2, x + w, y + 2), 2, 2), solid_.Get());
    };
    bar(track, 0.24f);
    if (context_->xmb_progress > 0) bar(track * context_->xmb_progress / 100.0f, 0.95f);
    textLine(std::to_wstring(context_->xmb_progress) + L"%", x + track + 8, y, 52, settings_body_font_.Get(), gray(0.90f, alpha));
}

void Renderer::drawXmbLabels() {
    using namespace xmb_layout;
    const auto& cards = *cards_;
    const size_t top = context_->xmb_top;
    const Art column_art = context_->xmb_landscape ? Art::landscape : context_->xmb_posters ? Art::poster : Art::square;
    const float label_x = labelLeft(column_art, context_->xmb_scale);
    const float full_width = std::max(120.0f, viewport_.width - label_x - 80);
    const auto logo = xmbLogoRect(); // Labels beside the corner logo stop short of it.
    for (size_t i = top; i < cards.size(); ++i) {
        const auto& card = cards[i];
        if (card.opacity < 0.01f || card.y > viewport_.height || card.y + card.size < 0) continue;
        const bool focus = i == selected_;
        const float alpha = card.opacity * xmbTransparency(i, focus);
        const float middle = card.y + card.size * 0.5f;
        const bool beside_logo = logo && middle + 32 > logo->top && middle - 32 < logo->bottom;
        const float width = beside_logo ? std::max(120.0f, std::min(full_width, logo->left - 28 - label_x)) : full_width;
        if (!focus) {
            text(card.game.name, label_x, middle - 13, width, 28, menu_font_.Get(), gray(0.86f, alpha));
            continue;
        }
        const auto& game = card.game;
        const auto session = sessionOf(game);
        const bool platform_line = game.kind != GameKind::all && session == SessionState::none && !game.installation.active() && game.installed;
        const std::wstring status = game.kind == GameKind::all ? game.platform : // A PC platform's "Zobacz wszystkie": how many games.
                                    session == SessionState::frozen ? std::wstring(tr(L"Wstrzymana")) : session == SessionState::running ? std::wstring(tr(L"W grze")) :
                                    game.installation.active() ? std::wstring(primaryActionLabel(game)) :
                                    !game.installed ? std::wstring(localFileGame(game.source) ? missingFileLabel(game) : tr(L"Do instalacji")) : activePlatformName(game);
        const float glow = context_->xmb_title_glow && isGame(game) ? alpha * (1.0f - smoothFade(context_->quick_progress)) : 0.0f;
        if (glow > 0.004f) drawXmbGlowText(game.name, label_x, middle - 31, width, 32, category_font_.Get(), gray(0.97f, alpha), glow);
        else text(game.name, label_x, middle - 31, width, 32, category_font_.Get(), gray(0.97f, alpha));
        if (identifyingGame(game)) identifyingMark(game, label_x + std::min(width, textAdvance(game.name, category_font_.Get())) + 12, middle - 15, 7, gray(0.97f, alpha));
        if (platform_line && context_->hide_meta) continue;
        if (platform_line) drawXmbPlatform(status, label_x, middle + 17, width, alpha, false);
        else text(status, label_x, middle + 5, width, 24, settings_body_font_.Get(), gray(0.62f, alpha));
    }
}

// The focused game's logo in the bottom-right corner (XMB: right-aligned with the platform badge
// and just above it; PSfive: on the buttons' bottom line). The ink bounds trim transparent or
// matte margins, so every logo sits on the same edges.
std::optional<D2D1_RECT_F> Renderer::cornerLogoRect(float max_width, float max_height, float right, float bottom) const {
    if (!cards_ || selected_ >= cards_->size() || selected_ >= logos_.size() || !isGame((*cards_)[selected_].game)) return std::nullopt;
    const auto& logo = logos_[selected_];
    if (!logo.bitmap) return std::nullopt;
    const auto pixels = logo.bitmap->GetPixelSize();
    const auto source = logo.has_ink_bounds ? logo.ink_bounds : D2D1::RectF(0, 0, static_cast<float>(pixels.width), static_cast<float>(pixels.height));
    const float ink_w = source.right - source.left, ink_h = source.bottom - source.top;
    if (ink_w < 1 || ink_h < 1) return std::nullopt;
    const float factor = std::min(max_width / ink_w, max_height / ink_h);
    return D2D1::RectF(right - ink_w * factor, bottom - ink_h * factor, right, bottom);
}

std::optional<D2D1_RECT_F> Renderer::xmbLogoRect() const {
    if (context_->title_text) return std::nullopt;
    const float scale = context_->xmb_scale;
    // Button hints along the bottom edge lift the logo with the platform badge under it.
    return cornerLogoRect(std::min(400.0f * scale, viewport_.width * 0.3f), 118.0f * scale, viewport_.width - 57,
                          viewport_.height - 82 - (context_->hints.empty() ? 0.0f : 30.0f));
}

void Renderer::drawCornerLogo(std::optional<D2D1_RECT_F> box) {
    if (!box) return;
    const auto& logo = logos_[selected_];
    // Fades and rises in after a focus change; the quick bar dims it with the rest of the screen.
    const float fade = smoothFade(detail_);
    const float alpha = fade * reveal(logo) * (1.0f - smoothFade(context_->quick_progress));
    if (alpha < 0.004f) return;
    const auto pixels = logo.bitmap->GetPixelSize();
    const auto source = logo.has_ink_bounds ? logo.ink_bounds : D2D1::RectF(0, 0, static_cast<float>(pixels.width), static_cast<float>(pixels.height));
    const float rise = (1.0f - fade) * 10.0f;
    drawLogo(logo, D2D1::RectF(box->left, box->top + rise, box->right, box->bottom + rise),
                        0.96f * alpha, source);
}
