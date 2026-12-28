#include "renderer.hpp"
#include "desktop_theme.hpp"
#include "renderer_internal.hpp"
#include "tour_view.hpp"
#include "ui_motion.hpp"

#include <algorithm>
#include <array>
#include <cmath>

// Home layouts as tiles: Settings → Interfejs and the last step of the walkthrough (their pictures: picture_scenes_renderer.cpp).

void Renderer::drawLayoutTile(int option, D2D1_RECT_F box, bool active, bool focus, float time, const std::wstring& description, bool card) {
    using settings_ui::home_layouts;
    const bool large = !description.empty();
    const float radius = large ? 14.0f : 10.0f;
    if (card) {
        // A card as the companions' in Settings: the interface's tile shape and a faint edge; the
        // focus frame glides over the cards on its own (drawSettingsLayouts).
        if (const auto shape = companionCardShape(box)) {
            brush(D2D1::ColorF(1, 1, 1, focus ? 0.085f : active ? 0.06f : 0.04f));
            target_->FillGeometry(shape.Get(), solid_.Get());
            if (!focus) { brush(D2D1::ColorF(1, 1, 1, 0.08f)); target_->DrawGeometry(shape.Get(), solid_.Get(), 1); }
        }
    } else {
        brush(D2D1::ColorF(1, 1, 1, focus ? 0.065f : active ? 0.045f : 0.02f));
        target_->FillRoundedRectangle(corners::rect(box, radius, radius), solid_.Get());
        brush(focus || active ? uiAccent(focus ? 0.9f : 0.5f) : D2D1::ColorF(1, 1, 1, 0.14f));
        target_->DrawRoundedRectangle(corners::rect(box, radius, radius), solid_.Get(), focus ? 1.8f : 1.0f);
    }
    const float side = large ? 16.0f : 12.0f;
    const float caption = large ? tour::Layout::tile_caption : 38.0f;
    drawLayoutScene(option, D2D1::RectF(box.left + side, box.top + (large ? 16.0f : 10.0f), box.right - side, box.bottom - caption),
                    time, focus || active ? 1.0f : 0.0f);
    float check_y = box.bottom - 18;
    if (large) {
        const float caps = box.bottom - caption + 22;
        textGroup(tr(home_layouts[option]), description, box.left + side + 2, caps, box.right - box.left - 2 * side - 44,
                  category_font_.Get(), D2D1::ColorF(0.94f, 0.94f, 0.94f), settings_body_font_.Get(), D2D1::ColorF(0.58f, 0.58f, 0.58f), 2, true);
        check_y = caps + 8;
    } else textLine(tr(home_layouts[option]), box.left + 14, check_y, box.right - box.left - 54,
                    settings_body_font_.Get(), D2D1::ColorF(0.88f, 0.88f, 0.88f));
    if (active) {
        const float x = box.right - (large ? 30.0f : 24.0f);
        line(x - 6, check_y, x - 1, check_y + 5, uiAccent(), 2);
        line(x - 1, check_y + 5, x + 8, check_y - 5, uiAccent(), 2);
    }
}

// The layout slider's leftmost slot glides to its new place, like the tiles of a shelf, instead of
// jumping (Settings and the walkthrough; one is drawn at a time).
float Renderer::glideLayoutStrip(float first) {
    const float dt = elapsed_ - layout_strip_time_;
    if (layout_strip_time_ < 0 || dt < 0 || dt > 0.2f || screen_changed_) layout_strip_first_ = first;
    else layout_strip_first_ += (first - layout_strip_first_) * ui_motion::share(std::min(dt, 0.05f), 13.0f);
    if (std::abs(layout_strip_first_ - first) < 0.002f) layout_strip_first_ = first;
    layout_strip_time_ = elapsed_;
    return layout_strip_first_;
}

void Renderer::drawSettingsLayouts(const settings_ui::Layout& layout, int row, float scroll, bool focused) {
    const auto& item = (*context_->settings_rows)[row];
    // A slider of tiles: the one cut at an edge says there are more; the chosen one stays in view.
    const float first = glideLayoutStrip(layout.layoutFirstOf(row, item.choice));
    const auto band = layout.layoutBand(row, scroll);
    target_->PushAxisAlignedClip(D2D1::RectF(band.left, band.top, band.right, band.bottom), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    int framed = -1;
    for (int option = 0; option < settings_ui::home_layout_count; ++option) {
        const auto tile = layout.layoutOption(row, scroll, option, first);
        const bool active = item.choice == option;
        const bool preview = context_->settings_preview_option == option;
        const bool focus = preview || (focused && active && context_->settings_preview_option < 0);
        if (focus || (framed < 0 && active)) framed = option;
        if (tile.right <= band.left || tile.left >= band.right) continue; // Out of view.
        drawLayoutTile(option, D2D1::RectF(tile.left, tile.top, tile.right, tile.bottom), active, focus,
                       preview ? context_->settings_preview_seconds : 0, {}, true);
    }
    // One frame, as on the companions' cards: it glides to the layout under the focus (the chosen one
    // without it, fainter).
    if (framed >= 0) {
        const auto tile = layout.layoutOption(row, scroll, framed, first);
        drawCompanionCardFocus(D2D1::RectF(tile.left, tile.top, tile.right, tile.bottom), 3, focused ? 1.0f : 0.75f);
    }
    target_->PopAxisAlignedClip();
}

// Desktop window style miniature (Klasyczny vs Szkło): mirrors the active desktop theme palette
// so the user immediately sees flat panels vs frosted glass, corner glow and specular rims.
void Renderer::drawDesktopStyleScene(bool glass, D2D1_RECT_F picture, float emphasis) {
    const float w = picture.right - picture.left, h = picture.bottom - picture.top;
    if (w < 8 || h < 8) return;
    const auto& theme = desktop_theme::current();
    // The chosen one in colour, the other in greys, as the pictures of layouts.
    const auto toned = [&](D2D1_COLOR_F c) {
        const float grey = c.r * 0.3f + c.g * 0.59f + c.b * 0.11f;
        return D2D1::ColorF(std::lerp(grey, c.r, emphasis), std::lerp(grey, c.g, emphasis), std::lerp(grey, c.b, emphasis), c.a);
    };
    const auto accent = toned(uiAccent());
    const auto rgb = [](float r, float g, float b, float a = 1.0f) { return D2D1::ColorF(r, g, b, a); };
    const auto rrect = [](float l, float t, float r, float b, float rad) {
        return corners::rect(D2D1::RectF(l, t, r, b), rad, rad);
    };

    sceneColours(emphasis, light_);
    target_->PushAxisAlignedClip(picture, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    // Base app surface.
    brush(theme.app);
    target_->FillRoundedRectangle(rrect(picture.left, picture.top, picture.right, picture.bottom, 7.0f), solid_.Get());

    // Top titlebar and left sidebar.
    const float bar_h = h * 0.17f;
    const float side_w = w * 0.27f;
    brush(theme.side);
    target_->FillRectangle(D2D1::RectF(picture.left, picture.top, picture.right, picture.top + bar_h), solid_.Get());
    target_->FillRectangle(D2D1::RectF(picture.left, picture.top + bar_h, picture.left + side_w, picture.bottom), solid_.Get());

    if (glass) {
        // Theme-tinted ambient corner glow in top-left (sidebar & titlebar) and main area.
        Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> stops;
        Microsoft::WRL::ComPtr<ID2D1RadialGradientBrush> radial;
        const auto g = toned(D2D1::ColorF(theme.glow.r, theme.glow.g, theme.glow.b));
        const float boost = 0.85f + 0.25f * emphasis;
        const D2D1_GRADIENT_STOP gs[] = {
            {0.0f, rgb(g.r, g.g, g.b, 0.34f * boost)},
            {0.52f, rgb(g.r, g.g, g.b, 0.11f * boost)},
            {1.0f, rgb(g.r, g.g, g.b, 0.0f)}
        };
        if (SUCCEEDED(createStops(gs, 3, stops.GetAddressOf())) &&
            SUCCEEDED(target_->CreateRadialGradientBrush(
                D2D1::RadialGradientBrushProperties(D2D1::Point2F(picture.left, picture.top), {}, w * 0.65f, h * 0.72f),
                stops.Get(), radial.GetAddressOf()))) {
            target_->FillRectangle(picture, radial.Get());
        }
    }

    // Hairline dividers between chrome and content.
    brush(glass ? rgb(theme.border.r, theme.border.g, theme.border.b, 0.16f) : rgb(1, 1, 1, 0.08f));
    target_->FillRectangle(D2D1::RectF(picture.left, picture.top + bar_h - 1.0f, picture.right, picture.top + bar_h), solid_.Get());
    target_->FillRectangle(D2D1::RectF(picture.left + side_w - 1.0f, picture.top + bar_h, picture.left + side_w, picture.bottom), solid_.Get());

    // Mini search pill in titlebar.
    const float sr_l = picture.left + side_w + 8.0f, sr_r = picture.left + w * 0.72f;
    brush(rgb(1, 1, 1, glass ? 0.08f : 0.06f));
    target_->FillRoundedRectangle(rrect(sr_l, picture.top + bar_h * 0.24f, sr_r, picture.top + bar_h * 0.76f, 3.0f), solid_.Get());

    // Sidebar items: first item active with accent pill and indicator bar.
    const float sx = picture.left + 6.0f, sw = side_w - 12.0f;
    float sy = picture.top + bar_h + 8.0f;
    for (int i = 0; i < 4; ++i) {
        const float ih = 11.0f;
        if (i == 0) {
            brush(rgb(accent.r, accent.g, accent.b, glass ? 0.22f : 0.16f));
            target_->FillRoundedRectangle(rrect(sx, sy, sx + sw, sy + ih, 3.0f), solid_.Get());
            brush(accent);
            target_->FillRoundedRectangle(rrect(sx, sy + 2.0f, sx + 2.0f, sy + ih - 2.0f, 1.0f), solid_.Get());
            brush(rgb(0.95f, 0.96f, 0.98f, 0.85f));
            target_->FillRoundedRectangle(rrect(sx + 6.0f, sy + 4.0f, sx + sw * 0.72f, sy + 7.0f, 1.5f), solid_.Get());
        } else {
            brush(rgb(1, 1, 1, 0.20f));
            target_->FillRoundedRectangle(rrect(sx + 6.0f, sy + 4.0f, sx + sw * (i == 2 ? 0.56f : 0.68f), sy + 7.0f, 1.5f), solid_.Get());
        }
        sy += ih + 4.5f;
    }

    // Content area: 3 miniature game poster cards behind/beside a floating panel.
    const float content_l = picture.left + side_w + 9.0f;
    const float content_t = picture.top + bar_h + 10.0f;
    const float content_w = picture.right - content_l - 9.0f;
    const float card_gap = 6.0f;
    const float card_w = (content_w - card_gap * 2.0f) / 3.0f;
    const float card_h = h - bar_h - 20.0f;
    for (int c = 0; c < 3; ++c) {
        const float cx0 = content_l + static_cast<float>(c) * (card_w + card_gap);
        const D2D1_RECT_F cr = D2D1::RectF(cx0, content_t, cx0 + card_w, content_t + card_h);
        brush(rgb(theme.card.r, theme.card.g, theme.card.b, glass ? 0.86f : 1.0f));
        target_->FillRoundedRectangle(corners::rect(cr, 5.0f, 5.0f), solid_.Get());
        sceneSlab(cr.left, cr.top, card_w, card_h - 15.0f, 5.0f, c == 0 ? 1.0f : 0.0f);
        brush(rgb(1, 1, 1, 0.22f));
        target_->FillRoundedRectangle(rrect(cr.left + 4.0f, cr.bottom - 11.0f, cr.left + card_w * 0.68f, cr.bottom - 8.0f, 1.5f), solid_.Get());
        brush(glass ? rgb(theme.border.r, theme.border.g, theme.border.b, 0.26f) : rgb(1, 1, 1, 0.09f));
        target_->DrawRoundedRectangle(corners::rect(cr, 5.0f, 5.0f), solid_.Get(), 1.0f);
    }

    // Floating overlay panel on the right half: shows frosted glass + sheen + specular rim vs flat matte panel.
    const float pan_l = picture.left + w * 0.56f, pan_t = picture.top + bar_h + 5.0f;
    const float pan_r = picture.right - 6.0f, pan_b = picture.bottom - 6.0f;
    const auto pan_rr = rrect(pan_l, pan_t, pan_r, pan_b, 6.0f);
    // Soft drop shadow behind panel.
    brush(rgb(0, 0, 0, 0.34f));
    target_->FillRoundedRectangle(rrect(pan_l - 2.0f, pan_t + 2.0f, pan_r + 2.0f, pan_b + 4.0f, 8.0f), solid_.Get());
    // Panel body: translucent frosted look when glass=true, solid matte when glass=false.
    brush(rgb(theme.popup.r, theme.popup.g, theme.popup.b, glass ? 0.76f : 0.99f));
    target_->FillRoundedRectangle(pan_rr, solid_.Get());
    if (glass) {
        // Top glass sheen & corner glow on the floating panel.
        Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> sstops;
        Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> sheen;
        const D2D1_GRADIENT_STOP sgrad[] = {
            {0.0f, rgb(1, 1, 1, 0.16f)},
            {0.55f, rgb(theme.glow.r, theme.glow.g, theme.glow.b, 0.07f)},
            {1.0f, rgb(1, 1, 1, 0.0f)}
        };
        if (SUCCEEDED(createStops(sgrad, 3, sstops.GetAddressOf())) &&
            SUCCEEDED(target_->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(D2D1::Point2F(pan_l, pan_t), D2D1::Point2F(pan_l, pan_b)),
                sstops.Get(), sheen.GetAddressOf()))) {
            target_->FillRoundedRectangle(pan_rr, sheen.Get());
        }
        // Bright specular rim fading top-to-bottom.
        Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> rstops;
        Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> rim;
        const D2D1_GRADIENT_STOP rgrad[] = {
            {0.0f, rgb(theme.border.r, theme.border.g, theme.border.b, 0.56f)},
            {0.45f, rgb(theme.border.r, theme.border.g, theme.border.b, 0.22f)},
            {1.0f, rgb(theme.border.r, theme.border.g, theme.border.b, 0.09f)}
        };
        if (SUCCEEDED(createStops(rgrad, 3, rstops.GetAddressOf())) &&
            SUCCEEDED(target_->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, pan_t), D2D1::Point2F(0, pan_b)),
                rstops.Get(), rim.GetAddressOf()))) {
            target_->DrawRoundedRectangle(pan_rr, rim.Get(), 1.15f);
        }
    } else {
        brush(rgb(1, 1, 1, 0.11f));
        target_->DrawRoundedRectangle(pan_rr, solid_.Get(), 1.0f);
    }
    // Mini header + accent CTA button inside the panel.
    const float pw = pan_r - pan_l;
    brush(rgb(0.95f, 0.96f, 0.98f, 0.72f));
    target_->FillRoundedRectangle(rrect(pan_l + 8.0f, pan_t + 10.0f, pan_l + pw * 0.62f, pan_t + 14.0f, 1.5f), solid_.Get());
    brush(rgb(1, 1, 1, 0.22f));
    target_->FillRoundedRectangle(rrect(pan_l + 8.0f, pan_t + 20.0f, pan_r - 10.0f, pan_t + 23.0f, 1.5f), solid_.Get());
    target_->FillRoundedRectangle(rrect(pan_l + 8.0f, pan_t + 27.0f, pan_l + pw * 0.74f, pan_t + 30.0f, 1.5f), solid_.Get());
    brush(accent);
    target_->FillRoundedRectangle(rrect(pan_l + 8.0f, pan_b - 18.0f, pan_l + pw * 0.52f, pan_b - 8.0f, 3.5f), solid_.Get());

    target_->PopAxisAlignedClip();
}