// Renderer: a game card (square cover, poster or platform tile) with its shadow, shade, focus
// outline (steady, pulsing or orbiting) and status (running, suspended, installing), and the
// image fill shared by the layouts.
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "carousel.hpp"
#include "category_rail.hpp"
#include "../store/launchers.hpp"

#include <optional>
#include <d2d1effects.h>

#include <algorithm>
#include <cmath>
#include <numbers>

using Microsoft::WRL::ComPtr;
using namespace render_detail;

D2D1_COLOR_F Renderer::platformTileFill(const Game& game, float alpha) const {
    if (game.kind == GameKind::platform && console_colors_ && !studioPlatform(game.platform)) return platformColor(game.platform, alpha);
    if (launcherTile(game)) // The colour of its tile in the Stores' Launchery tab.
        if (const auto* entry = launchers::find(std::string_view(game.source_id).substr(9)); entry && entry->tone) {
            return D2D1::ColorF(entry->tone, alpha);
        }
    return color(0.045f, 0.05f, 0.06f, alpha);
}

void Renderer::drawSquareShadow(float x, float y, float size, bool selected, float transparency) {
    const OwnColours own(*this);
    // Layers one pixel apart, so the edge fades smoothly: four wide steps showed as bands on bright
    // backgrounds (issue #23). The same reach and darkness as before (16 px focused, 8 px otherwise).
    const auto base = canvasBase();
    target_->SetTransform(base);
    // Efekty wysokiej jakości: a Gaussian shadow of the same reach and darkness, without steps.
    if (drawSoftShadow(D2D1::RectF(x, y, x + size, y + size), size * 0.22f, selected ? 8.0f : 4.5f, 10, (selected ? 0.42f : 0.26f) * transparency)) return;
    const int layers = selected ? 16 : 8;
    const float alpha = shadowAlpha((selected ? 0.012f : 0.014f) * transparency);
    for (int layer = layers; layer >= 1; --layer) {
        const float spread = static_cast<float>(layer);
        target_->SetTransform(D2D1::Matrix3x2F::Scale(size + spread * 2, size + spread * 2) *
                              D2D1::Matrix3x2F::Translation(x - spread, y + 10.0f - spread) * base);
        brush(color(0, 0, 0, alpha));
        fillSquircle(solid_.Get());
    }
    target_->SetTransform(base);
}


void Renderer::drawCard(const GameCard& card, size_t index) {
    // Siatka (and the search results) of posters or landscape capsules: shallower corners than a square.
    if ((context_->screen == ScreenMode::library || context_->screen == ScreenMode::search || context_->screen == ScreenMode::store) &&
        context_->library_mode == library_view::View::grid &&
        context_->library_options.grid_art != library_view::GridArt::squares) {
        const float previous = squircle_corner_; squircle_corner_ = library_view::gridLandscape(context_->library_options) ? 0.4f : 0.2f;
        drawRectangularCard(card, index, 1); squircle_corner_ = previous; return;
    }
    if (context_->xmb && (context_->xmb_posters || context_->xmb_landscape) && isGame(card.game)) {
        const float previous = squircle_corner_;
        if (context_->xmb_landscape) squircle_corner_ = 0.4f;
        drawRectangularCard(card, index, xmbTransparency(index, index == selected_));
        squircle_corner_ = previous;
        return;
    }
    if (context_->mist_top || (context_->shelf_posters && context_->screen == ScreenMode::shelves && std::abs(card.aspect - 1.0f) > 0.01f)) {
        // Shelves of posters: the same fade with distance from the focused card as the squares.
        const bool focused = index == selected_;
        drawRectangularCard(card, index, focused ? 1.0f : std::max(0.42f, 0.91f - 0.105f * std::abs(distance(index))));
        return;
    }
    const float view_width = viewport_.width;
    if (card.opacity < 0.01f || card.x + card.size < -45 || card.x > view_width + 45 ||
        card.y + card.size < -45 || card.y > viewport_.height + 45) return;
    const bool selected = index == selected_ && context_->screen != ScreenMode::details && context_->screen != ScreenMode::crop &&
        !context_->category_rail_focus && context_->band_focus < 0 && context_->catalog_focus < 0 &&
        (!context_->library_controls || context_->library_controls->focus < 0);
    const bool platform_tile = logoTile(card.game);
    const float focus_zoom = selected ? 1.0f + 0.13f * smoothFade(context_->launch_progress) : 1.0f;
    const float size = card.size * focus_zoom;
    const float x = card.x - (size - card.size) * 0.5f;
    const float y = card.y - (size - card.size) * 0.5f;
    const float held = selected ? holdScale(true) : 1.0f;
    const auto base = held < 1 ? D2D1::Matrix3x2F::Scale(held, held, D2D1::Point2F(x + size * 0.5f, y + size * 0.5f)) * canvasBase() : canvasBase();
    struct Restore { Renderer& self; ~Restore() { self.target_->SetTransform(self.canvasBase()); } } restore{*this};
    float rail_alpha = 1;
    bool rail_layer = false;
    if (context_->category_rail) {
        const float clip = category_rail::Layout{viewport_.width, viewport_.height}.contentClip();
        const float fade_end = clip + 32; // The resting selected cover starts here, fully opaque.
        rail_alpha = smoothFade((card.x + card.size - fade_end) / card.size);
        if (rail_alpha < 0.001f) return;
        if (rail_alpha < 0.999f && category_rail_mask_) {
            if (!category_rail_layer_) target_->CreateLayer(category_rail_layer_.GetAddressOf());
            if (category_rail_layer_) {
                // Fade the whole composite (art, shade, outline and shadow), with a soft
                // left edge so the viewport clip is never visible during the slide.
                category_rail_mask_->SetStartPoint(D2D1::Point2F(clip, 0));
                category_rail_mask_->SetEndPoint(D2D1::Point2F(fade_end, 0));
                target_->SetTransform(base);
                target_->PushLayer(D2D1::LayerParameters(D2D1::RectF(x - 20, y - 20, x + size + 20, y + size + 30),
                    nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), rail_alpha,
                    category_rail_mask_.Get()), category_rail_layer_.Get());
                rail_layer = true;
            }
        }
    }
    // PSfive: every tile of its row opaque over the bright background (no fade with distance).
    const float transparency = card.opacity * (rail_layer ? 1.0f : rail_alpha) *
                               (context_->psfive || context_->snitch ? 1.0f :
                               context_->xmb && context_->screen == ScreenMode::shelves ? xmbTransparency(index, selected) :
                               context_->screen == ScreenMode::details || context_->screen == ScreenMode::crop ? 1.0f : context_->screen != ScreenMode::shelves ?
                               (selected ? 1.0f : 0.86f) :
                               selected ? 1.0f : std::max(0.42f, 0.91f - 0.105f * std::abs(distance(index))));
    // Optional TV artwork glow behind the focused tile (Ustawienia → Poświata z okładki).
    if (cover_art_glow_ && selected && !platform_tile && index < covers_.size() && covers_[index].bitmap) {
        const float glow_emphasis = context_->psfive ? card.emphasis :
                                    1.0f - smoothFade(std::max(context_->quick_progress, context_->snitch_profile_progress));
        if (glow_emphasis > 0.004f) {
            target_->SetTransform(base);
            drawArtGlow(covers_[index], D2D1::RectF(x, y, x + size, y + size),
                        glow_emphasis * transparency * std::min(1.0f, (0.55f + 0.35f * glowAlpha()) * (0.88f + 0.12f * glowPulse())));
        }
    }
    // PSfive casts every shadow first, under the whole row (drawPsfive): the focused tile's own
    // must not fall on its neighbours, which sit closer than on the shelves.
    if (!context_->psfive && !context_->snitch) drawSquareShadow(x, y, size, selected, transparency);
    // "Grafika do środka" (focus gap inside): the focused cover shrinks inside its outline, an empty
    // band between them (PSfive keeps its own frame outside the tile). It follows card.emphasis, which
    // eases with the focus: the new cover shrinks in while the previous one grows back to the edge
    // (as the rectangular tiles do) instead of both snapping in one frame.
    const bool may_inset = !context_->psfive && context_->screen != ScreenMode::details && context_->screen != ScreenMode::crop &&
        !context_->category_rail_focus && context_->band_focus < 0 && context_->catalog_focus < 0 && (!context_->library_controls || context_->library_controls->focus < 0);
    const float inner = may_inset ? focusInset(3.2f) * std::clamp(card.emphasis, 0.0f, 1.0f) * (1.0f - smoothFade(std::max(context_->quick_progress, context_->snitch_profile_progress))) : 0.0f;
    if (inner > 0.05f) {
        target_->SetTransform(D2D1::Matrix3x2F::Scale(size, size) * D2D1::Matrix3x2F::Translation(x, y) * base);
        brush(color(0.012f, 0.014f, 0.018f, 0.94f * transparency));
        fillSquircle(solid_.Get());
    }
    target_->SetTransform(D2D1::Matrix3x2F::Scale(size - 2 * inner, size - 2 * inner) *
                          D2D1::Matrix3x2F::Translation(x + inner, y + inner) * base);
    // A picture and a shop's or console's own tile keep their colours; the plain tiles (Ustawienia, a category) are the page's.
    std::optional<OwnColours> own(std::in_place, *this, platform_tile || isGame(card.game) || covers_[index].bitmap != nullptr);
    const int palette = static_cast<int>(card.game.app_id % 4);
    constexpr float background[4][3] = {
        {0.13f, 0.21f, 0.24f}, {0.20f, 0.20f, 0.30f},
        {0.28f, 0.20f, 0.17f}, {0.15f, 0.24f, 0.20f}
    };
    brush(platform_tile ? platformTileFill(card.game, transparency) : isGame(card.game) ?
          color(background[palette][0], background[palette][1], background[palette][2], transparency) :
          color(0.007f, 0.010f, 0.013f, 0.90f * transparency));
    fillSquircle(solid_.Get());
    auto& cover = covers_[index];
    const auto session = sessionOf(card.game);
    const float status_fade = card.game.installation.active() ? 1.0f : statusFade(card.game);
    if (card.game.kind == GameKind::pc_platform && card.game.source == GameSource::gacha && !cover.bitmap) {
        desktopBrand("gacha", 0.5f, 0.5f, 0.52f, color(1.0f, 1.0f, 1.0f, transparency));
    } else if (cover.brush && cover.bitmap) {
        const float cover_opacity = card.cover_opacity * reveal(cover);
        const auto dimensions = cover.bitmap->GetPixelSize();
        if (platform_tile) {
            const auto source = cover.has_ink_bounds ? cover.ink_bounds :
                D2D1::RectF(0, 0, static_cast<float>(dimensions.width), static_cast<float>(dimensions.height));
            const float factor = std::min(0.78f / (source.right - source.left),
                                          0.51f / (source.bottom - source.top));
            const float w = (source.right - source.left) * factor;
            const float h = (source.bottom - source.top) * factor;
            target_->DrawBitmap(cover.bitmap.Get(),
                D2D1::RectF((1 - w) * 0.5f, (1 - h) * 0.5f,
                            (1 + w) * 0.5f, (1 + h) * 0.5f),
                transparency * cover_opacity, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &source);
        } else {
            const float zoom = std::max(1.0f / dimensions.width, 1.0f / dimensions.height);
            const float w = dimensions.width * zoom, h = dimensions.height * zoom;
            // Cover/fill: the bitmap always spans 100% of the square in both axes.
            const float left = std::clamp(0.5f - cover.focus.x * w, 1.0f - w, 0.0f);
            const float top = std::clamp(0.5f - cover.focus.y * h, 1.0f - h, 0.0f);
            // A suspended game is shown in grayscale, like a paused console title.
            auto* fill = session == SessionState::frozen ? grayBrush(cover) : nullptr;
            if (!fill) fill = cover.brush.Get();
            bool upscaled = false;
            const float inner_size = size - 2 * inner;
            if (selected && inner_size > 1.0f) {
                ID2D1Bitmap* bmp = session == SessionState::frozen && cover.gray_bitmap ? cover.gray_bitmap.Get() : cover.bitmap.Get();
                const auto card_box = D2D1::RectF(x + inner, y + inner, x + inner + inner_size, y + inner + inner_size);
                const auto dest = D2D1::RectF(card_box.left + left * inner_size, card_box.top + top * inner_size,
                                              card_box.left + (left + w) * inner_size, card_box.top + (top + h) * inner_size);
                target_->SetTransform(base);
                const auto card_shape = tileShape(card_box, tile_shape_);
                upscaled = bmp && drawCoverUpscaled(bmp, dest, card_box, 0.0f, card_shape.Get(), transparency * cover_opacity);
                target_->SetTransform(D2D1::Matrix3x2F::Scale(inner_size, inner_size) *
                                      D2D1::Matrix3x2F::Translation(x + inner, y + inner) * base);
            }
            if (!upscaled) {
                fill->SetTransform(D2D1::Matrix3x2F::Scale(zoom, zoom) *
                                   D2D1::Matrix3x2F::Translation(left, top));
                fill->SetOpacity(transparency * cover_opacity);
                fillSquircle(fill);
            }
            if (shade_ && !context_->psfive && !context_->snitch) { // Clean artwork in the console rows.
                shade_->SetOpacity((selected ? 0.56f : 0.28f) * cover_opacity);
                fillSquircle(shade_.Get());
            }
            if (session == SessionState::frozen) {
                brush(color(0.015f, 0.018f, 0.022f, 0.34f * transparency * cover_opacity));
                fillSquircle(solid_.Get());
            }
            if (!card.game.installed && card.game.kind != GameKind::catalog && install_vignette_) {
                install_vignette_->SetOpacity(cover_opacity * transparency);
                fillSquircle(install_vignette_.Get());
            }
        }
    } else if (cover.decoding) {
        // Decoding takes a frame or two: keep the plain tile instead of flashing the title text.
    } else {
        // A missing cover is still a usable game, not a permanent loading skeleton.
        // "Wszystkie gry" shows its 2x2 glyph in every layout (a lone dot read as a loading tile).
        if (card.game.kind == GameKind::category || card.game.kind == GameKind::settings ||
            card.game.kind == GameKind::glance || card.game.kind == GameKind::companion || card.game.kind == GameKind::all ||
            card.game.kind == GameKind::add || card.game.kind == GameKind::screenshots ||
            card.game.kind == GameKind::music) {
            drawXmbTileIcon(card, index, x, y, size, transparency);
            target_->SetTransform(D2D1::Matrix3x2F::Scale(size, size) * D2D1::Matrix3x2F::Translation(x, y) * base);
        } else if (card.game.kind == GameKind::back) {
            // Back: a crisp left arrow inside the tile.
            const auto ink = color(0.96f, 0.96f, 0.96f, transparency * 0.88f);
            line(0.36f, 0.50f, 0.64f, 0.50f, ink, 0.045f);
            line(0.36f, 0.50f, 0.48f, 0.38f, ink, 0.045f);
            line(0.36f, 0.50f, 0.48f, 0.62f, ink, 0.045f);
        } else {
            target_->SetTransform(base);
            text(card.game.name, x + 10, y + size * (card.game.kind == GameKind::platform ? 0.34f : 0.42f),
                 size - 20, 55, card.game.kind == GameKind::platform ? category_font_.Get() : button_font_.Get(),
                 color(0.94f, 0.94f, 0.94f, transparency));
            target_->SetTransform(D2D1::Matrix3x2F::Scale(size, size) *
                                  D2D1::Matrix3x2F::Translation(x, y) * base);
        }
    }
    if (card.game.installation.active() || session != SessionState::none) {
        target_->SetTransform(base);
        drawCardStatusShade(x, y, size, size, transparency * status_fade);
        target_->SetTransform(D2D1::Matrix3x2F::Scale(size, size) * D2D1::Matrix3x2F::Translation(x, y) * base);
    }
    if (glass_sweep_ && selected && isGame(card.game) && !context_->snitch) {
        target_->SetTransform(base);
        const auto box = D2D1::RectF(x + inner, y + inner, x + size - inner, y + size - inner);
        const auto shape = tileShape(box, tile_shape_);
        drawGlassSweep(card.game, index, shape.Get(), box, transparency);
    }
    own.reset();
    // The outline and the plain edge follow the tile's own edge again (not the inset picture).
    target_->SetTransform(D2D1::Matrix3x2F::Scale(size, size) * D2D1::Matrix3x2F::Translation(x, y) * base);
    const float pulse = glowPulse();
    const float color_reveal = card.cover_opacity;
    const auto tint = session == SessionState::frozen ? color(0.80f, 0.82f, 0.84f) : cover_accent_ ?
        color(((cover_accent_ >> 16) & 255) / 255.0f,
              ((cover_accent_ >> 8) & 255) / 255.0f,
              (cover_accent_ & 255) / 255.0f) :
        card.game.kind == GameKind::platform && !studioPlatform(card.game.platform) ?
        (card.game.platform == L"PS3" ? color(0.66f, 0.66f, 0.70f) :
         platformColor(card.game.platform)) :
        color(std::lerp(0.94f, cover.accent.r, color_reveal),
              std::lerp(0.96f, cover.accent.g, color_reveal),
              std::lerp(0.97f, cover.accent.b, color_reveal));
    // The quick bar takes the focus: the selected cover keeps its place (its size is the layout's)
    // but its outline fades into the plain edge while the bar is open.
    // PSfive: the eased focus weight, which also lets the outline go while "Graj" / "…" have the focus.
    const float emphasis = (context_->psfive ? (selected ? card.emphasis : 0.0f) :
                            selected ? 1.0f - smoothFade(std::max(context_->quick_progress, context_->snitch_profile_progress)) : 0.0f) * (selected ? holdDim() : 1.0f);
    // Experimental spring focus: the card keeps a plain edge, the outline is drawn on its own rectangle.
    // PSfive frames the focused tile outside its edge instead (drawPsfiveFrame) and has no plain edge.
    const float edge = context_->focus_ring || context_->psfive ? 0.0f : emphasis;
    const float outset = focusOutset(3.2f); // The focus gap: the outline an empty ring away.
    if (edge > 0.004f && (glow_trace_ || outset > 0)) {
        target_->SetTransform(base);
        const auto shape = tileShape(D2D1::RectF(x - outset, y - outset, x + size + outset, y + size + outset), tile_shape_);
        if (glow_trace_) drawOrbitOutline(shape.Get(), tint, edge * transparency);
        else drawCoverOutline(shape.Get(), tint, edge * transparency, true);
        target_->SetTransform(D2D1::Matrix3x2F::Scale(size, size) * D2D1::Matrix3x2F::Translation(x, y) * base);
    } else if (edge > 0.004f) {
        if (glowAlpha() > 0.004f) {
            brush(color(tint.r, tint.g, tint.b, std::min(1.0f, edge * transparency * glowAlpha() * (0.045f + pulse * 0.14f))));
            strokeSquircle(solid_.Get(), glowWidth(13.0f) / size);
            brush(color(tint.r, tint.g, tint.b, std::min(1.0f, edge * transparency * glowAlpha() * (0.145f + pulse * 0.32f))));
            strokeSquircle(solid_.Get(), glowWidth(7.0f) / size);
        }
        brush(color(tint.r, tint.g, tint.b, edge * transparency * std::min(1.0f, 0.665f + pulse * 0.40f)));
        strokeSquircle(solid_.Get(), 3.2f / size);
    }
    if (edge < 0.996f && !context_->psfive) {
        brush(color(1, 1, 1, (1.0f - edge) * 0.30f * transparency));
        strokeSquircle(solid_.Get(), 1.0f / size);
    }
    target_->SetTransform(base);
    if (selected && context_->focus_ring && emphasis > 0.004f) drawFocusRing(tint, emphasis * transparency, focus_zoom, true);
    else if (selected && context_->psfive && emphasis > 0.004f) drawPsfiveFrame(x, y, size, tint, emphasis * transparency);
    if (selected && !context_->focus_ring && context_->enter_hold > 0) {
        const float out = context_->psfive ? psfive_layout::frame_gap + psfive_layout::frame_width * 0.5f : outset;
        if (const auto shape = tileShape(D2D1::RectF(x - out, y - out, x + size + out, y + size + out), tile_shape_)) drawHoldCharge(shape.Get(), transparency);
    }
    own.emplace(*this); // Its state is written on the picture.
    if (card.game.installation.active()) {
        const auto& install = card.game.installation;
        const float radius = std::clamp(size * 0.064f, 11.0f, 22.0f);
        const float cx = x + size - radius - 17, cy = y + radius + 17;
        drawInstallDisc(cx, cy, radius, transparency, install.moving());
        const auto percent = install.percent();
        drawCardStatus(x, y, size, size, transparency, installationText(install), percent ? *percent / 100.0f : 0.0f, uiAccent(transparency));
    } else if (session != SessionState::none) {
        // Same language as a download: a corner badge and text over the bottom fade.
        const bool frozen = session == SessionState::frozen;
        drawCardBadge(x, y, size, size, transparency * status_fade, frozen);
        drawCardStatus(x, y, size, size, transparency * status_fade, frozen ? tr(L"Wstrzymana") : tr(L"W grze"));
    } else if (selected && !card.game.installed && card.game.kind != GameKind::catalog && !context_->snitch && context_->blades.empty())
        textLine(uninstalledBadge(card.game), x + 8, y + size - 21, size - 16,
                 toast_font_.Get(), color(0.95f, 0.95f, 0.95f, transparency), DWRITE_TEXT_ALIGNMENT_CENTER); // 17 px: readable from the sofa.
    if (!card.game.installation.active() && session == SessionState::none && !context_->snitch) drawNativeMark(card.game, {x, y, x + size, y + size}, toast_font_.Get(), 26, transparency);
    if (rail_layer) target_->PopLayer();
}

void Renderer::drawOrbitOutline(ID2D1Geometry* shape, D2D1_COLOR_F tint, float alpha, float width) {
    const OwnColours own(*this, false);
    if (!shape || alpha < 0.004f) return;
    brush(color(tint.r, tint.g, tint.b, 0.16f * alpha));
    target_->DrawGeometry(shape, solid_.Get(), width * 0.45f);
    float perimeter = 0;
    if (FAILED(shape->ComputeLength(nullptr, &perimeter)) || perimeter <= 0) return;
    // A long, continuously tapered ribbon instead of stacked dashes with visible opacity steps.
    // Sampling by arc length keeps the motion and taper smooth through corners and the seam.
    constexpr float span = 0.44f, period = 12.0f;
    const float phase = std::fmod(elapsed_ / period, 1.0f);
    constexpr int samples = 128;
    std::array<D2D1_POINT_2F, samples + 1> outside{}, inside{};
    for (int i = 0; i <= samples; ++i) {
        const float t = static_cast<float>(i) / samples;
        const float at = std::fmod(phase + 1.0f - span + span * t, 1.0f) * perimeter;
        D2D1_POINT_2F point{}, tangent{};
        if (FAILED(shape->ComputePointAtLength(at, nullptr, &point, &tangent))) return;
        const float half = width * 0.95f * smoothFade(t / 0.7f) * smoothFade((1.0f - t) / 0.2f);
        outside[i] = D2D1::Point2F(point.x - tangent.y * half, point.y + tangent.x * half);
        inside[i] = D2D1::Point2F(point.x + tangent.y * half, point.y - tangent.x * half);
    }
    ComPtr<ID2D1PathGeometry> ribbon;
    ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(factory_->CreatePathGeometry(ribbon.GetAddressOf())) || FAILED(ribbon->Open(sink.GetAddressOf()))) return;
    sink->BeginFigure(outside[0], D2D1_FIGURE_BEGIN_FILLED);
    for (int i = 1; i <= samples; ++i) sink->AddLine(outside[i]);
    for (int i = samples; i >= 0; --i) sink->AddLine(inside[i]);
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    if (FAILED(sink->Close())) return;
    D2D1_RECT_F bounds{};
    if (FAILED(shape->GetBounds(nullptr, &bounds))) return;
    // The crest catches more light as it turns a corner, then settles along a straight side.
    // Position-based smooth falloff also works for square tiles, whose tangent changes abruptly.
    constexpr int crest = samples * 3 / 4;
    const float cx = (outside[crest].x + inside[crest].x) * 0.5f;
    const float cy = (outside[crest].y + inside[crest].y) * 0.5f;
    const float dx = std::min(std::abs(cx - bounds.left), std::abs(bounds.right - cx));
    const float dy = std::min(std::abs(cy - bounds.top), std::abs(bounds.bottom - cy));
    const float reach = std::max(1.0f, std::min(bounds.right - bounds.left, bounds.bottom - bounds.top) * 0.42f);
    const float corner = smoothFade(1.0f - std::hypot(dx, dy) / reach);
    const float brightness = 0.82f + 0.46f * corner;
    const float white = 0.5f + 0.18f * corner;
    const auto light = color(std::lerp(tint.r, 1.0f, white), std::lerp(tint.g, 1.0f, white), std::lerp(tint.b, 1.0f, white),
                             std::min(1.0f, 0.86f * alpha * brightness));
    const auto fallback = [&] { brush(light); target_->FillGeometry(ribbon.Get(), solid_.Get()); };
    if (!realizer_) { fallback(); return; }

    // Render only the light into a reusable transparent surface, then apply actual Gaussian
    // blur. The separate target also works while the main scene has a tile/row clip pushed.
    constexpr float padding = 32;
    const auto origin = D2D1::Point2F(std::floor(bounds.left - padding), std::floor(bounds.top - padding));
    const float needed_w = std::ceil((bounds.right + padding - origin.x) / 64) * 64;
    const float needed_h = std::ceil((bounds.bottom + padding - origin.y) / 64) * 64;
    const auto available = orbit_target_ ? orbit_target_->GetSize() : D2D1::SizeF(0, 0);
    if (available.width < needed_w || available.height < needed_h) {
        orbit_ink_.Reset(); orbit_target_.Reset();
        if (FAILED(target_->CreateCompatibleRenderTarget(D2D1::SizeF(std::max(available.width, needed_w),
                std::max(available.height, needed_h)), orbit_target_.GetAddressOf()))) { fallback(); return; }
    }
    if (!orbit_ink_ && FAILED(orbit_target_->CreateSolidColorBrush(light, orbit_ink_.GetAddressOf()))) { fallback(); return; }
    if (!orbit_blur_ && FAILED(realizer_->CreateEffect(CLSID_D2D1GaussianBlur, orbit_blur_.GetAddressOf()))) { fallback(); return; }
    orbit_ink_->SetColor(shown(light));
    orbit_target_->BeginDraw();
    orbit_target_->Clear(color(0, 0, 0, 0));
    orbit_target_->SetTransform(D2D1::Matrix3x2F::Translation(-origin.x, -origin.y));
    orbit_target_->FillGeometry(ribbon.Get(), orbit_ink_.Get());
    const auto rendered = orbit_target_->EndDraw();
    ComPtr<ID2D1Bitmap> bitmap;
    if (FAILED(rendered) || FAILED(orbit_target_->GetBitmap(bitmap.GetAddressOf()))) { fallback(); return; }
    orbit_blur_->SetInput(0, bitmap.Get());
    orbit_blur_->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_BORDER_MODE_SOFT);
    if (glowAlpha() > 0.004f) {
        orbit_blur_->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, 7.0f);
        realizer_->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
            D2D1::IdentityMatrix(), std::min(1.0f, glowAlpha() * 0.6f)), nullptr);
        realizer_->DrawImage(orbit_blur_.Get(), origin);
        realizer_->PopLayer();
    }
    orbit_blur_->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, 2.0f);
    realizer_->DrawImage(orbit_blur_.Get(), origin);
    orbit_blur_->SetInput(0, nullptr);
    // A thin, antialiased core gives the soft ribbon definition. It shares the continuous
    // taper and centreline, so it never turns into a hard-ended dash or a second offset rim.
    ComPtr<ID2D1PathGeometry> core;
    ComPtr<ID2D1GeometrySink> core_sink;
    if (FAILED(factory_->CreatePathGeometry(core.GetAddressOf())) || FAILED(core->Open(core_sink.GetAddressOf()))) return;
    const auto inset = [&](int i, float mix) {
        return D2D1::Point2F(std::lerp(outside[i].x, inside[i].x, mix), std::lerp(outside[i].y, inside[i].y, mix));
    };
    core_sink->BeginFigure(inset(0, 0.35f), D2D1_FIGURE_BEGIN_FILLED);
    for (int i = 1; i <= samples; ++i) core_sink->AddLine(inset(i, 0.35f));
    for (int i = samples; i >= 0; --i) core_sink->AddLine(inset(i, 0.65f));
    core_sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    if (FAILED(core_sink->Close())) return;
    const float core_white = 0.7f + 0.13f * corner;
    brush(color(std::lerp(tint.r, 1.0f, core_white), std::lerp(tint.g, 1.0f, core_white), std::lerp(tint.b, 1.0f, core_white),
                std::min(1.0f, 0.64f * alpha * brightness)));
    target_->FillGeometry(core.Get(), solid_.Get());
}

void Renderer::drawFocusRing(D2D1_COLOR_F tint, float transparency, float zoom, bool middle_glow) {
    const auto& ring = *context_->focus_ring;
    const float out = focusOutset(3.2f); // The focus gap: an empty ring between the outline and the tile.
    const float w = ring.width * zoom + 2 * out, h = ring.height * zoom + 2 * out;
    if (w < 4 || h < 4 || transparency < 0.004f) return;
    const float x = ring.x - (w - ring.width) * 0.5f, y = ring.y - (h - ring.height) * 0.5f;
    const auto shape = tileShape(D2D1::RectF(x, y, x + w, y + h), tile_shape_);
    if (!shape) return;
    if (ring.glow > 0.004f && ring.glow_direction) {
        // Inner glow from the side of the hit edge, fading a third of the way in; the gradient
        // clamps to transparent, so filling the whole shape clips it to the outline.
        const float depth_x = w * 0.34f, depth_y = h * 0.34f;
        D2D1_POINT_2F from{}, to{};
        switch (ring.glow_direction) {
        case 1: from = {x + w, y}; to = {x + w - depth_x, y}; break;
        case -1: from = {x, y}; to = {x + depth_x, y}; break;
        case 2: from = {x, y + h}; to = {x, y + h - depth_y}; break;
        default: from = {x, y}; to = {x, y + depth_y}; break;
        }
        const float strength = smoothFade(ring.glow) * transparency;
        const auto light = color(std::lerp(tint.r, 1.0f, 0.5f), std::lerp(tint.g, 1.0f, 0.5f), std::lerp(tint.b, 1.0f, 0.5f));
        const D2D1_GRADIENT_STOP stops[] = {{0.0f, color(light.r, light.g, light.b, 0.78f * strength)},
                                            {0.45f, color(light.r, light.g, light.b, 0.2f * strength)},
                                            {1.0f, color(light.r, light.g, light.b, 0.0f)}};
        ComPtr<ID2D1GradientStopCollection> collection;
        ComPtr<ID2D1LinearGradientBrush> glow;
        if (SUCCEEDED(createStops(stops, 3, collection.GetAddressOf())) &&
            SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(from, to), collection.Get(), glow.GetAddressOf())))
            target_->FillGeometry(shape.Get(), glow.Get());
    }
    drawCoverOutline(shape.Get(), tint, transparency, middle_glow);
    if (context_->enter_hold > 0) drawHoldCharge(shape.Get(), std::min(1.0f, transparency / holdDim()));
}

void Renderer::drawCoverOutline(ID2D1Geometry* shape, D2D1_COLOR_F tint, float transparency, bool middle_glow) {
    const OwnColours own(*this, false);
    if (!shape) return;
    if (glow_trace_) { drawOrbitOutline(shape, tint, transparency); return; }
    const float pulse = glowPulse(), halo = glowAlpha() * haloStrength(tint);
    // Efekty wysokiej jakości: the halo is the outline itself, blurred (no stacked bands).
    if (halo > 0.004f && drawBlurredStroke(shape, color(tint.r, tint.g, tint.b, 1), glowWidth(5.0f), glowWidth(8.0f),
                                                  std::min(1.0f, transparency * halo * (0.42f + pulse * 0.6f)),
                                                  middle_glow ? 3.0f : 0.0f, std::min(1.0f, transparency * halo * (0.38f + pulse * 0.5f)))) {}
    else if (halo > 0.004f) {
        brush(color(tint.r, tint.g, tint.b, std::min(1.0f, transparency * halo * (0.045f + pulse * 0.14f))));
        target_->DrawGeometry(shape, solid_.Get(), glowWidth(13.0f));
        if (middle_glow) {
            brush(color(tint.r, tint.g, tint.b, std::min(1.0f, transparency * halo * (0.145f + pulse * 0.32f))));
            target_->DrawGeometry(shape, solid_.Get(), glowWidth(7.0f));
        }
    }
    brush(color(tint.r, tint.g, tint.b, transparency * std::min(1.0f, 0.665f + pulse * 0.40f)));
    target_->DrawGeometry(shape, solid_.Get(), 3.2f);
}

namespace { constexpr float status_fade_seconds = 0.28f; }

SessionState Renderer::sessionOf(const Game& game) const {
    if (!isGame(game)) return SessionState::none;
    const bool any = context_->sessions && !context_->sessions->empty();
    if (!any && status_fades_.empty()) return SessionState::none;
    const auto key = gameKey(game);
    auto state = any ? sessionState(*context_->sessions, key) : SessionState::none;
    if (context_->sessions_frozen_only && state != SessionState::frozen) state = SessionState::none;
    const auto found = status_fades_.find(key);
    if (found == status_fades_.end()) {
        if (state != SessionState::none) status_fades_[key] = {1.0f, state, elapsed_}; // Already so when first seen: no fade.
        return state;
    }
    auto& fade = found->second;
    const float step = std::clamp(elapsed_ - fade.stamp, 0.0f, 0.1f) / status_fade_seconds;
    fade.stamp = elapsed_;
    if (state != SessionState::none) {
        fade.session = state;
        if (fade.alpha < 1.0f) { fade.alpha = std::min(1.0f, fade.alpha + step); status_fading_ = true; }
        return state;
    }
    if (fade.alpha <= 0.0f) return SessionState::none;
    fade.alpha = std::max(0.0f, fade.alpha - step);
    status_fading_ = true;
    return fade.alpha > 0.0f ? fade.session : SessionState::none; // Lingers while it fades out.
}

float Renderer::statusFade(const Game& game) const {
    if (!isGame(game) || status_fades_.empty()) return 1.0f;
    const auto found = status_fades_.find(gameKey(game));
    if (found == status_fades_.end()) return 1.0f;
    const float t = std::clamp(found->second.alpha, 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}

// A dark disc with a state glyph: pulsing emerald ring + play while running, white pause bars while suspended.
void Renderer::drawGlassSweep(const Game& game, size_t index, ID2D1Geometry* shape, D2D1_RECT_F rect, float alpha) {
    const OwnColours own(*this);
    if (!glass_sweep_ || !shape || alpha < 0.02f) return;
    // It passes shortly after the tile gets the focus, then again every few seconds.
    constexpr float wait = 0.22f, pass = 1.05f, period = 7.0f;
    const size_t tile = std::hash<std::wstring>{}(game.name) ^ (index * 0x9E3779B1u);
    if (tile != glass_sweep_tile_ || elapsed_ < glass_sweep_from_) { glass_sweep_tile_ = tile; glass_sweep_from_ = elapsed_; }
    const float time = std::fmod(elapsed_ - glass_sweep_from_, period) - wait;
    if (time <= 0 || time >= pass) return;
    const float share = smoothFade(time / pass), w = rect.right - rect.left, h = rect.bottom - rect.top;
    // A slanted band, its axis 20 degrees below the horizontal; it starts and ends outside the tile.
    constexpr float ax = 0.94f, ay = 0.34f;
    const float half = std::max(60.0f, 0.36f * std::min(w, h)), reach = (w * ax + h * ay) * 0.5f + half;
    const float at = std::lerp(-reach, reach, share), cx = (rect.left + rect.right) * 0.5f + ax * at, cy = (rect.top + rect.bottom) * 0.5f + ay * at;
    const D2D1_GRADIENT_STOP light[] = {{0, color(1, 1, 1, 0)}, {0.34f, color(1, 1, 1, 0.07f)}, {0.47f, color(1, 1, 1, 0.24f)}, {0.52f, color(1, 1, 1, 0.34f)},
                                        {0.57f, color(1, 1, 1, 0.12f)}, {0.70f, color(1, 1, 1, 0.16f)}, {0.76f, color(1, 1, 1, 0.04f)}, {1, color(1, 1, 1, 0)}};
    Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> stops;
    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> band;
    if (FAILED(createStops(light, static_cast<UINT32>(std::size(light)), stops.GetAddressOf())) ||
        FAILED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(cx - ax * half, cy - ay * half), D2D1::Point2F(cx + ax * half, cy + ay * half)),
                                                  stops.Get(), band.GetAddressOf()))) return;
    const float strength = alpha * std::min(1.0f, std::min(time, pass - time) * 8);
    band->SetOpacity(strength);
    target_->FillGeometry(shape, band.Get());
    target_->DrawGeometry(shape, band.Get(), 2.0f); // The rim catches it brighter.
}

void Renderer::drawNativeMark(const Game& game, settings_ui::Rect cover, IDWriteTextFormat* font, float height, float alpha) {
    const OwnColours own(*this);
    if (game.mac_build != MacBuild::apple_silicon || alpha < 0.02f) return;
    const std::wstring label = tr(L"Natywna");
    const float gap = height * 0.4f, dot = height * 0.22f, width = textAdvance(label, font) + height * 1.15f + dot * 2;
    if (width + 2 * gap > cover.right - cover.left) return;
    const D2D1_RECT_F pill{cover.left + gap, cover.bottom - gap - height, cover.left + gap + width, cover.bottom - gap};
    const auto shape = corners::rect(pill, height * 0.5f, height * 0.5f);
    brush(color(0.04f, 0.05f, 0.06f, 0.72f * alpha)); target_->FillRoundedRectangle(shape, solid_.Get());
    brush(color(1, 1, 1, 0.18f * alpha)); target_->DrawRoundedRectangle(shape, solid_.Get(), 1);
    const float middle = (pill.top + pill.bottom) * 0.5f;
    brush(color(0.45f, 0.82f, 0.56f, alpha)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(pill.left + height * 0.42f + dot, middle), dot, dot), solid_.Get());
    textLine(label, pill.left + height * 0.62f + dot * 2, middle, width, font, color(0.96f, 0.96f, 0.96f, alpha));
}

void Renderer::drawCardBadge(float x, float y, float width, float height, float transparency, bool frozen) {
    const OwnColours own(*this);
    const float radius = std::clamp(std::min(width, height) * 0.064f, 11.0f, 22.0f);
    const float cx = x + width - radius - 17, cy = y + radius + 17;
    if (!frozen) {
#ifdef LAUNCHME_UI_TEST
        const float pulse = 0.5f;
#else
        const float pulse = 0.5f + 0.5f * std::sin(elapsed_ * 3.4f);
#endif
        const float halo = radius + 6.5f + 2.5f * pulse;
        brush(color(0.24f, 0.88f, 0.52f, transparency * (0.28f - 0.14f * pulse)));
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), halo, halo), solid_.Get());
    }
    brush(color(0.015f, 0.02f, 0.03f, transparency * 0.86f));
    target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), radius + 5, radius + 5), solid_.Get());
    if (!frozen) {
        brush(color(0.32f, 0.90f, 0.56f, transparency * 0.85f));
        target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), radius + 4.5f, radius + 4.5f), solid_.Get(), 1.6f);
    }
    brush(frozen ? color(0.96f, 0.96f, 0.96f, transparency) : color(0.42f, 0.94f, 0.64f, transparency));
    if (frozen) {
        const float bar = radius * 0.2f, gap = radius * 0.14f, half = radius * 0.42f;
        for (const float left : {cx - gap - bar, cx + gap})
            target_->FillRoundedRectangle(corners::rect(D2D1::RectF(left, cy - half, left + bar, cy + half),
                                                            bar * 0.3f, bar * 0.3f), solid_.Get());
        return;
    }
    if (!play_glyph_) return;
    const auto previous = [&] { D2D1_MATRIX_3X2_F matrix; target_->GetTransform(&matrix); return matrix; }();
    target_->SetTransform(D2D1::Matrix3x2F::Scale(radius * 0.84f, radius * 0.84f) * D2D1::Matrix3x2F::Translation(cx, cy) * previous);
    target_->FillGeometry(play_glyph_.Get(), solid_.Get());
    target_->SetTransform(previous);
}

void Renderer::drawCardStatusShade(float x, float y, float width, float height, float transparency, ID2D1Geometry* shape) {
    const OwnColours own(*this);
    if (!status_shade_ || width <= 0 || height <= 0) return;
    const auto owned_shape = shape ? ComPtr<ID2D1Geometry>{} : tileShape(D2D1::RectF(x, y, x + width, y + height), tile_shape_);
    if (!shape) shape = owned_shape.Get();
    if (!shape) return;
    // A minimum reach keeps the caption readable on small cards; the upper art
    // of a tall poster stays clear. Fill the actual cover shape, never its bounds.
    const float reach = std::min(height, std::clamp(height * 0.55f, 116.0f, 180.0f));
    status_shade_->SetStartPoint(D2D1::Point2F(x, y + height - reach));
    status_shade_->SetEndPoint(D2D1::Point2F(x, y + height));
    status_shade_->SetOpacity(transparency);
    target_->FillGeometry(shape, status_shade_.Get());
}

// Without a fraction this is a plain caption: no progress track, text centred.
void Renderer::drawCardStatus(float x, float y, float width, float height, float transparency, const std::wstring& label,
                              std::optional<float> fraction, D2D1_COLOR_F bar) {
    const OwnColours own(*this);
    const float left = x + 17, right = x + width - 17, bottom = y + height - 17;
    labelLine(label, left, bottom - (fraction ? 33.0f : 19.0f), right - left, toast_font_.Get(), color(0.96f, 0.96f, 0.96f, transparency),
             DWRITE_TEXT_ALIGNMENT_CENTER);
    if (!fraction) return;
    line(left, bottom - 3, right, bottom - 3, color(1, 1, 1, 0.20f * transparency), 4);
    if (*fraction > 0) line(left, bottom - 3, left + (right - left) * std::min(*fraction, 1.0f), bottom - 3, bar, 4);
}

bool Renderer::drawInstallProgress(const Game& game, D2D1_RECT_F button, D2D1_COLOR_F ink, D2D1_COLOR_F track, IDWriteTextFormat* font) {
    const auto session = sessionOf(game);
    if (!game.installation.active() || session == SessionState::running || session == SessionState::frozen) return false;
    const auto& install = game.installation;
    const auto percent = install.percent();
    // The same words as on the tiles ("Pobieranie · 37%").
    std::wstring status = install.playable ? std::wstring(tr(L"Graj")) :
        game.openbnet_managed && install.phase == InstallPhase::paused ? std::wstring(tr(L"Wznów")) : installationText(install);
    if (install.playable && percent) status += L" · " + std::to_wstring(*percent) + L"%";
    if (!percent && install.moving()) status += L"...";
    const float h = button.bottom - button.top;
    const float pad = std::clamp(h * 0.37f, 14.0f, 22.0f);
    const float left = button.left + pad, right = button.right - pad;
    const float bar_height = h >= 56 ? 6.0f : 4.0f;
    const float top = button.top + h * 0.63f;
    textLine(status, left, button.top + h * 0.34f, right - left, font, ink);
    brush(track);
    target_->FillRoundedRectangle(corners::rect(D2D1::RectF(left, top, right, top + bar_height), bar_height * 0.5f, bar_height * 0.5f), solid_.Get());
    float begin = left, end = left;
    if (percent) end += (right - left) * static_cast<float>(*percent) / 100.0f;
    else if (install.moving()) {
        // No byte totals yet (Steam's first seconds): activity without an invented share.
        const float segment = (right - left) * 0.22f;
        begin += (right - left - segment) * (0.5f + 0.5f * std::sin(elapsed_ * 2.5f));
        end = begin + segment;
    }
    if (end > begin) {
        brush(ink);
        target_->FillRoundedRectangle(corners::rect(D2D1::RectF(begin, top, end, top + bar_height), bar_height * 0.5f, bar_height * 0.5f), solid_.Get());
    }
    return true;
}

void Renderer::fillImage(Cover& image, D2D1_RECT_F box, float radius, float opacity, bool gray, ID2D1Geometry* clip, bool contain,
                         ID2D1GeometryRealization* realized) {
    if (!image.bitmap || !image.brush || opacity <= 0.001f) return;
    ID2D1BitmapBrush* fill = gray ? grayBrush(image) : nullptr;
    if (!fill) fill = image.brush.Get();
    const auto pixels = image.bitmap->GetPixelSize();
    const float w = box.right - box.left, h = box.bottom - box.top;
    const float sx = w / static_cast<float>(pixels.width), sy = h / static_cast<float>(pixels.height);
    const float zoom = contain ? std::min(sx, sy) : std::max(sx, sy);
    const float image_w = pixels.width * zoom, image_h = pixels.height * zoom;
    if (low_memory_) { // Drawn larger than decoded (low memory caps covers at their usual size): decode it at this size.
        D2D1_MATRIX_3X2_F transform{};
        target_->GetTransform(&transform);
        wantEdge(image, zoom * std::sqrt(std::abs(transform._11 * transform._22 - transform._12 * transform._21)));
    }
    // Rounding can leave w - image_w a hair above 0: clamp's bounds must stay ordered.
    const float left = box.left + (contain ? (w - image_w) * 0.5f : std::clamp(w * 0.5f - image.focus.x * image_w, std::min(w - image_w, 0.0f), 0.0f));
    const float top = box.top + (contain ? (h - image_h) * 0.5f : std::clamp(h * 0.5f - image.focus.y * image_h, std::min(h - image_h, 0.0f), 0.0f));
    const auto dest = D2D1::RectF(left, top, left + image_w, top + image_h);
    ID2D1Bitmap* upscaled_bmp = gray && image.gray_bitmap ? image.gray_bitmap.Get() : image.bitmap.Get();
    if (upscaled_bmp && drawCoverUpscaled(upscaled_bmp, dest, contain ? dest : box, contain ? 0.0f : radius, clip, opacity)) return;
    fill->SetTransform(D2D1::Matrix3x2F::Scale(zoom, zoom) * D2D1::Matrix3x2F::Translation(left, top));
    fill->SetOpacity(opacity);
    // Bitmap brushes clamp their edge pixels; restrict the fill to the fitted image so
    // differing source proportions leave clean margins rather than stretched edge bands.
    if (contain) target_->PushAxisAlignedClip(D2D1::RectF(left, top, left + image_w, top + image_h), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    if (realized && realizer_) realizer_->DrawGeometryRealization(realized, fill);
    else if (clip) target_->FillGeometry(clip, fill);
    else target_->FillRoundedRectangle(corners::rect(box, radius, radius), fill);
    if (contain) target_->PopAxisAlignedClip();
}

void Renderer::fillPoster(Cover& image, D2D1_RECT_F box, float radius, float opacity, bool gray, ID2D1Geometry* clip) {
    if (!image.bitmap) return;
    const auto pixels = image.bitmap->GetPixelSize();
    const float ratio = static_cast<float>(pixels.width) / static_cast<float>(std::max(1u, pixels.height));
    const float frame = (box.right - box.left) / std::max(1.0f, box.bottom - box.top);
    fillImage(image, box, radius, opacity, gray, clip);
    if (std::abs(ratio / frame - 1) < 0.25f) return;
    brush(color(0.008f, 0.011f, 0.015f, 0.62f * opacity));
    if (clip) target_->FillGeometry(clip, solid_.Get());
    else target_->FillRoundedRectangle(corners::rect(box, radius, radius), solid_.Get());
    fillImage(image, box, radius, opacity, gray, clip, true);
}

std::optional<uint32_t> Renderer::focusAccent() const {
    const Cover* image = selected_ < covers_.size() && covers_[selected_].loaded() ? &covers_[selected_] :
        selected_ < posters_.size() && posters_[selected_].loaded() ? &posters_[selected_] : nullptr;
    if (!image) return std::nullopt;
    const auto channel = [](float value) { return static_cast<uint32_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f); };
    return (channel(image->accent.r) << 16) | (channel(image->accent.g) << 8) | channel(image->accent.b);
}
