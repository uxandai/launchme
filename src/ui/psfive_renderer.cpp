// PSfive home layout (src/app/psfive.cpp, geometry in psfive_layout.hpp), after the PS5 home
// screen: the focused game's background over the whole screen, the top bar (categories, Menu, the
// clock), the row of square covers (drawn as the shelves' cards), its platform badge (black on
// white) and name beside the focused tile, and low on the left the game's logo over frosted
// "Graj" and "…" buttons.
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "psfive_layout.hpp"
#include "desktop_view.hpp"
#include "../i18n/i18n.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace {
using palette::gray;
using render_detail::box;
using render_detail::smoothFade;
}

void Renderer::drawPsfiveBackdrop(float opened) {
    const float width = viewport_.width, height = viewport_.height;
    depth_zoom_ = 1.0f + 0.03f * opened; // Deeper in the details: the picture a little closer…
    drawBackground();
    depth_zoom_ = 1;
    if (opened > 0.01f) { // …and blurred, as the PS5's game hub does as it scrolls.
        Microsoft::WRL::ComPtr<ID2D1RectangleGeometry> all;
        if (SUCCEEDED(factory_->CreateRectangleGeometry(D2D1::RectF(0, 0, width, height), all.GetAddressOf())) && frostCapture(all.Get(), 18))
            frostDraw(all.Get(), opened);
    }
    const bool custom_fade = context_->psfive && backdrop_fade_mode_ != AppSettings::BackdropFade::bottom;
    // The left side darker, under the logo and buttons: legible over any picture.
    if (!custom_fade || backdrop_fade_mode_ == AppSettings::BackdropFade::both) {
        Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> stops;
        Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> side;
        const D2D1_GRADIENT_STOP side_stops[] = {{0, D2D1::ColorF(0.01f, 0.012f, 0.016f, 0.55f)}, {0.45f, D2D1::ColorF(0.01f, 0.012f, 0.016f, 0.22f)},
                                                 {1, D2D1::ColorF(0.01f, 0.012f, 0.016f, 0)}};
        if (SUCCEEDED(createStops(side_stops, 3, stops.GetAddressOf())) &&
            SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(width * 0.55f, 0)),
                                                         stops.Get(), side.GetAddressOf()))) {
            side->SetOpacity(artworkShade());
            target_->FillRectangle(D2D1::RectF(0, 0, width * 0.55f, height), side.Get());
        }
    }
    if (psfive_shade_) {
        const float bottom_mult = custom_fade && backdrop_fade_mode_ != AppSettings::BackdropFade::both ? 0.55f : 1.0f;
        psfive_shade_->SetEndPoint(D2D1::Point2F(0, height));
        psfive_shade_->SetOpacity(artworkShade() * bottom_mult);
        target_->FillRectangle(D2D1::RectF(0, 0, width, height), psfive_shade_.Get());
    }
    if (custom_fade) drawBackdropDirectionFade(artworkShade());
    if (context_->psfive_dim > 0.003f) { // Settings → PSfive → Przyciemnienie tła.
        brush(D2D1::ColorF(0.008f, 0.012f, 0.016f, context_->psfive_dim * 0.8f));
        target_->FillRectangle(D2D1::RectF(0, 0, width, height), solid_.Get());
    }
}

void Renderer::drawPsfive() {
    const auto& cards = *cards_;
    const float width = viewport_.width, height = viewport_.height;
    // The buttons and the logo rise over the quick bar while it opens.
    const float lift = smoothFade(context_->quick_progress);
    // The hub (the focus on "Graj" / "…"): the row leaves upwards and fades, the focused cover
    // settles small at the top left corner; the logo and buttons stand context_->psfive_raise higher.
    const float hub = psfive_layout::hubEase(context_->psfive_corner);
    const float opened = context_->psfive_details ? std::clamp(context_->psfive_details->progress, 0.0f, 1.0f) : 0.0f;
    const auto placed = [&](size_t i) {
        GameCard card = cards[i];
        if (hub <= 0.001f) return card;
        if (i == selected_) {
            const auto corner = psfive_layout::corner();
            card.x = std::lerp(card.x, corner.left, hub);
            card.y = std::lerp(card.y, corner.top, hub);
            // The size a little ahead of the way: it reads as one shrinking move, not a large tile sliding.
            const float shrink = 1.0f - (1.0f - hub) * (1.0f - hub);
            card.size = std::lerp(card.size, corner.right - corner.left, shrink);
        } else {
            // Tiles farther from the focused one lag a little: the row leaves and comes back one after
            // another, the nearest first on the way back.
            const float distance = std::abs(static_cast<float>(i) - static_cast<float>(selected_));
            const float own = std::clamp(hub * (1.0f + 0.12f * std::min(distance, 6.0f)), 0.0f, 1.0f);
            card.y -= psfive_layout::row_leave * own;
            card.opacity *= std::clamp(1.0f - 1.6f * own, 0.0f, 1.0f);
        }
        return card;
    };
    drawPsfiveBackdrop(opened);
    beginScreenForeground();
    drawPsfiveTopBar();
    drawPsfiveDetailsVeil(); // Under the logo and buttons: they stand over the sheet's veil.
    // The start-up intro (psfive_layout::intro): the logo and buttons fade in after the row, without
    // their frosted glass meanwhile (it copies the target, which a pushed layer does not allow).
    // They fade out the same way as the details scroll over them.
    const float chrome = std::clamp(context_->psfive_intro, 0.0f, 1.0f) * (1.0f - opened);
    if (chrome >= 0.999f) {
        drawPsfiveLogo(lift);
        drawPsfiveSummary(lift);
        drawPsfiveButtons(); // Last before the shade: its glass blurs everything drawn so far.
    } else if (chrome > 0.004f) {
        target_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                                 D2D1::IdentityMatrix(), chrome), nullptr);
        drawPsfiveLogo(lift);
        drawPsfiveSummary(lift);
        drawPsfiveButtons(false);
        target_->PopLayer();
    }
    drawQuickShade();
    // Every shadow first: the tiles sit close, so none may fall over a neighbour (the focused
    // tile, drawn last, would darken the edges of the tiles beside it).
    for (size_t i = 0; i < cards.size(); ++i) {
        const auto card = placed(i);
        if (card.opacity < 0.01f || card.size <= 0 || card.x > width + 45 || card.x + card.size < -45) continue;
        const bool focused = i == selected_;
        const float zoom = focused ? 1.0f + 0.13f * smoothFade(context_->launch_progress) : 1.0f;
        const float size = card.size * zoom;
        drawSquareShadow(card.x - (size - card.size) * 0.5f, card.y - (size - card.size) * 0.5f, size, focused, card.opacity);
    }
    for (size_t i = 0; i < cards.size(); ++i) if (i != selected_) {
        if (hub <= 0.001f) drawCard(cards[i], i);
        else if (const auto card = placed(i); card.opacity >= 0.01f) drawCard(card, i);
    }
    drawPsfiveDetails(); // Szczegóły pod rzędem: the sheet peeking or risen (psfive_details_renderer.cpp).
    if (selected_ < cards.size()) drawPsfiveLabel(cards[selected_], placed(selected_));
    const float launch = smoothFade(context_->launch_progress);
    if (launch > 0.001f) {
        brush(D2D1::ColorF(0.008f, 0.012f, 0.016f, launch * 0.82f));
        target_->FillRectangle(D2D1::RectF(0, 0, width, height), solid_.Get());
    }
    if (selected_ < cards.size()) drawCard(placed(selected_), selected_);
    if (context_->psfive_details && context_->psfive_details->viewer)
        drawShotViewer(context_->psfive_details->shot, context_->psfive_details->shots);
    if (context_->psfive_details && (context_->psfive_details->card_modal > 0 || context_->psfive_details->text_view) && selected_ < cards.size())
        drawPsfiveCardModal(cards[selected_].game.name, *context_->psfive_details);
}

float Renderer::drawPsfiveBadge(const std::wstring& platform, float x, float center_y, float alpha, bool draw) {
    constexpr float pad = 10, ink_height = 16, ink_width = 84;
    if (platform == L"DRM-free") {
        constexpr float side = 15.0f, badge_width = side + 2 * pad;
        if (!draw) return badge_width;
        const float half = psfive_layout::badge_height * 0.5f;
        brush(gray(0.97f, alpha));
        target_->FillRoundedRectangle(corners::rect(D2D1::RectF(x, center_y - half, x + badge_width, center_y + half), 5, 5), solid_.Get());
        brush(D2D1::ColorF(0.02f, 0.022f, 0.026f, alpha));
        constexpr float gap = 1.8f, pane = (side - gap) * 0.5f, rad = 1.0f;
        const float left = x + pad, top = center_y - side * 0.5f;
        for (int r = 0; r < 2; ++r) {
            for (int c = 0; c < 2; ++c) {
                const float px = left + static_cast<float>(c) * (pane + gap);
                const float py = top + static_cast<float>(r) * (pane + gap);
                target_->FillRoundedRectangle(corners::rect(D2D1::RectF(px, py, px + pane, py + pane), rad, rad), solid_.Get());
            }
        }
        return badge_width;
    }
    if (platform == L"Epic Games") { // Its picture is a filled shield with light words: as ink only a black patch. The mark has them cut out.
        constexpr float side = 20.0f, badge_width = side + 2 * pad;
        if (!draw) return badge_width;
        const float half = psfive_layout::badge_height * 0.5f;
        brush(gray(0.97f, alpha));
        target_->FillRoundedRectangle(corners::rect(D2D1::RectF(x, center_y - half, x + badge_width, center_y + half), 5, 5), solid_.Get());
        desktopBrand("epic", x + badge_width * 0.5f, center_y, side, D2D1::ColorF(0.02f, 0.022f, 0.026f, alpha));
        return badge_width;
    }
    const auto found = platform_badges_.find(platform);
    const Cover* logo = found != platform_badges_.end() && found->second.bitmap && !render_detail::wordOnlyBadge(platform) ? &found->second : nullptr;
    D2D1_RECT_F source{};
    float w = 0, h = 0;
    if (logo) {
        const auto pixels = logo->bitmap->GetPixelSize();
        source = logo->has_ink_bounds ? logo->ink_bounds : D2D1::RectF(0, 0, static_cast<float>(pixels.width), static_cast<float>(pixels.height));
        const float ink_w = source.right - source.left, ink_h = source.bottom - source.top;
        if (ink_w < 1 || ink_h < 1) logo = nullptr;
        else {
            const float factor = std::min(ink_width / ink_w, ink_height / ink_h);
            w = ink_w * factor; h = ink_h * factor;
        }
    }
    if (!logo) w = std::min(150.0f, textAdvance(platform, button_font_.Get()));
    const float half = psfive_layout::badge_height * 0.5f, badge_width = w + 2 * pad;
    if (!draw) return badge_width;
    brush(gray(0.97f, alpha));
    target_->FillRoundedRectangle(corners::rect(D2D1::RectF(x, center_y - half, x + badge_width, center_y + half), 5, 5), solid_.Get());
    const auto ink = D2D1::ColorF(0.02f, 0.022f, 0.026f, alpha);
    if (!logo) {
        textLine(platform, x, center_y, badge_width, button_font_.Get(), ink);
        return badge_width;
    }
    // The monochrome logo's alpha as the ink: black on the white badge. FillOpacityMask needs
    // aliased drawing; the mask keeps its own smooth edges.
    const auto mode = target_->GetAntialiasMode();
    target_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
    brush(D2D1::ColorF(ink.r, ink.g, ink.b, alpha * reveal(*logo)));
    const auto destination = D2D1::RectF(x + pad, center_y - h * 0.5f, x + pad + w, center_y + h * 0.5f);
    target_->FillOpacityMask(logo->bitmap.Get(), solid_.Get(), D2D1_OPACITY_MASK_CONTENT_GRAPHICS, &destination, &source);
    target_->SetAntialiasMode(mode);
    return badge_width;
}

// Beside the focused tile, under the small ones: the platform badge and the game's name (the
// library: its number of games; a category's "Wszystkie": the category). It follows the tile
// while the row glides and fades in with every new focus.
// In the hub (`placed`: the tile at the corner) it stands beside the small cover, centred on it.
void Renderer::drawPsfiveLabel(const GameCard& card, const GameCard& placed) {
    const auto& game = card.game;
    const float alpha = smoothFade(detail_ * 2.5f) * card.opacity * std::clamp(context_->psfive_intro, 0.0f, 1.0f);
    if (alpha < 0.01f || !psfive_name_font_) return;
    const float hub = psfive_layout::hubEase(context_->psfive_corner);
    const float center = std::lerp(psfive_layout::labelCenter(context_->psfive_scale) + (card.y - psfive_layout::row_top),
                                   placed.y + placed.size * 0.5f, hub);
    const float right = viewport_.width - psfive_layout::bar_margin;
    // Where the next tile starts; at the corner, a little after the cover.
    float x = placed.x + placed.size + std::lerp(psfive_layout::focus_gap * context_->psfive_scale, 20.0f, hub);
    // The badge leaves as the cover heads for the corner; the name slides into its place.
    if (const float badge = psfive_layout::hubBadge(context_->psfive_corner); isGame(game) && !context_->hide_meta && badge > 0) {
        const auto platform = activePlatformName(game);
        if (!platform.empty()) {
            const float w = drawPsfiveBadge(platform, x, center, alpha * badge, badge > 0.01f);
            x += (w + 14) * smoothFade(badge);
        }
    }
    const std::wstring name = game.kind == GameKind::all ? std::wstring(tr(L"Biblioteka")) : game.name.get();
    // With every new focus the name slides in a little from the left as it fades in (as on the PS5).
    x -= 12.0f * (1.0f - smoothFade(detail_ * 2.5f)) * (1.0f - hub);
    // A soft dark copy under the light name keeps it legible over a bright full-screen picture.
    textLine(name, x + 1, center + 1.5f, std::max(40.0f, right - x), psfive_name_font_.Get(), D2D1::ColorF(0, 0, 0, 0.6f * alpha));
    textLine(name, x, center, std::max(40.0f, right - x), psfive_name_font_.Get(), gray(0.98f, alpha));
    if (isGame(game) || context_->psfive_caption.empty()) return; // Library, categories, consoles: how many games.
    const float after = x + textAdvance(name, psfive_name_font_.Get()) + 16;
    if (after < right - 40) textLine(context_->psfive_caption, after, center, right - after, menu_font_.Get(), gray(0.72f, alpha));
}

// Right to left: the clock (optional), Menu (the quick bar) and Widgets (the right drawer).
void Renderer::drawPsfiveTopBar() {
    using namespace psfive_layout;
    const float width = viewport_.width;
    const float opacity = context_->psfive_top_opacity * std::clamp(context_->psfive_intro, 0.0f, 1.0f) * hubBar(context_->psfive_corner);
    const bool with_clock = context_->psfive_clock_shown;
    if (opacity < 0.01f) { psfive_tab_rects_.clear(); return; } // Gone with the hub: nothing to click either.
    // One opacity for the whole row. Only the focused tab is bold while navigating;
    // otherwise the shown category is bold, including a named overflow category.
    // "Pasek kategorii": the library's strip in the middle (drawHomeTabs) instead of these tabs.
    static const std::vector<std::wstring> none;
    const auto& tabs = context_->home_tabs.empty() ? context_->psfive_tabs : none;
    psfive_tab_rects_.assign(tabs.size(), {});
    float x = tabs_left;
    const float available = (top_count > 0 ? topItem(0, width, with_clock).left : with_clock ? clock(width).left - clock_gap : width - bar_margin) - 48 - tabs_left;
    const float max_tab = tabs.empty() ? 0 : std::max(40.0f, (available - (tabs.size() - 1) * tab_gap) / tabs.size());
    // Measure tab rectangles first so the gliding glass pill can animate smoothly across tabs.
    std::vector<float> tab_x(tabs.size()), tab_w(tabs.size());
    int bold_index = -1;
    bool bold_focused = false;
    for (size_t i = 0; i < tabs.size() && psfive_tab_font_ && psfive_tab_idle_font_; ++i) {
        const bool shown = static_cast<int>(i) == context_->psfive_tab;
        const bool focused = static_cast<int>(i) == context_->psfive_tab_focus;
        const bool bold = context_->psfive_tab_focus >= 0 ? focused : shown;
        const wchar_t icon = i < context_->psfive_tab_glyphs.size() ? context_->psfive_tab_glyphs[i] : 0;
        const float w = icon ? 34.0f : std::min(max_tab, textAdvance(tabs[i], psfive_tab_font_.Get()));
        tab_x[i] = x;
        tab_w[i] = w;
        psfive_tab_rects_[i] = {x - 16, top_center - 25, x + w + 16, top_center + 25};
        if (bold) { bold_index = static_cast<int>(i); bold_focused = focused; }
        x += w + tab_gap;
    }
    if (bold_index >= 0) {
        auto pill_rect = D2D1::RectF(tab_x[static_cast<size_t>(bold_index)] - 16, top_center - 22,
                                     tab_x[static_cast<size_t>(bold_index)] + tab_w[static_cast<size_t>(bold_index)] + 16, top_center + 22);
        if (context_->psfive_tab_glide) {
            const auto& g = *context_->psfive_tab_glide;
            pill_rect = D2D1::RectF(g.left, top_center - 22, g.right, top_center + 22);
        }
        const auto shape = corners::rect(pill_rect, 22, 22);
        glassFill(glassPanel(shape, 12), D2D1::ColorF(0.16f, 0.17f, 0.19f, 0.78f), opacity);
        if (bold_focused) {
            Microsoft::WRL::ComPtr<ID2D1RoundedRectangleGeometry> outline;
            if (SUCCEEDED(factory_->CreateRoundedRectangleGeometry(shape, outline.GetAddressOf())))
                drawCoverOutline(outline.Get(), D2D1::ColorF(0.94f, 0.96f, 0.97f), opacity, true);
        }
    }
    for (size_t i = 0; i < tabs.size() && psfive_tab_font_ && psfive_tab_idle_font_; ++i) {
        const bool bold = static_cast<int>(i) == bold_index;
        auto* font = bold ? psfive_tab_font_.Get() : psfive_tab_idle_font_.Get();
        const wchar_t icon = i < context_->psfive_tab_glyphs.size() ? context_->psfive_tab_glyphs[i] : 0;
        const float tx = tab_x[i], w = tab_w[i];
        if (icon) { // Ikony zamiast nazw: the bold one in full, the others dimmed as the idle weight reads.
            desktopGlyph(icon, tx + w * 0.5f, top_center, 28.0f, gray(0.97f, opacity * (bold ? 1.0f : 0.62f)));
        } else {
            const auto ink = gray(0.97f, opacity * (bold ? 1.0f : 0.66f));
            if (i == context_->psfive_visible_tabs && textAdvance(tabs[i], font) > w) {
                // Keep the overflow affordance visible even when a long category name is clipped.
                const float dots = textAdvance(L"...", font);
                textLine(tabs[i].substr(0, tabs[i].size() - 3), tx, top_center, w - dots, font, ink);
                textLine(L"...", tx + w - dots, top_center, dots + 4, font, ink);
            } else textLine(tabs[i], tx, top_center, w + 4, font, ink);
        }
    }
    if (with_clock && !context_->psfive_clock.empty() && psfive_clock_font_) {
        const auto r = clock(width);
        textLine(context_->psfive_clock, r.left, top_center, r.right - r.left, psfive_clock_font_.Get(), gray(0.96f, opacity), DWRITE_TEXT_ALIGNMENT_TRAILING);
    }
    if (context_->main_top) return; // The tabs hold what these icons open.
    // Gliding white circle across Search, Notifications & Settings icons.
    if (context_->psfive_top >= 0) {
        const float at = std::clamp(context_->psfive_top_glide.value_or(static_cast<float>(context_->psfive_top)), 0.0f, static_cast<float>(top_count - 1));
        const int lo = static_cast<int>(std::floor(at));
        const int hi = std::min(top_count - 1, lo + 1);
        const auto r0 = topItem(lo, width, with_clock), r1 = topItem(hi, width, with_clock);
        const float cx = std::lerp((r0.left + r0.right) * 0.5f, (r1.left + r1.right) * 0.5f, at - static_cast<float>(lo));
        const float cy = (r0.top + r0.bottom) * 0.5f;
        brush(buttonFill(opacity));
        target_->FillRoundedRectangle(corners::round(D2D1::Point2F(cx, cy), icon_radius), solid_.Get());
    }
    for (int i = 0; i < top_count; ++i) {
        const auto r = topItem(i, width, with_clock);
        const float cx = (r.left + r.right) * 0.5f, cy = (r.top + r.bottom) * 0.5f;
        const float focus_weight = context_->psfive_top >= 0
            ? std::clamp(1.0f - std::abs(static_cast<float>(i) - context_->psfive_top_glide.value_or(static_cast<float>(context_->psfive_top))), 0.0f, 1.0f)
            : 0.0f;
        const auto ink = buttonInk(focus_weight, true, opacity);
        const wchar_t glyph = i == top_search ? L'\xE721' : i == top_notifications ? L'\xEA8F' : L'\xE713';
        desktopGlyph(glyph, cx, cy, 22.0f, ink);
        if (i == top_notifications && (context_->notifications_unread > 0 || context_->notifications_dnd)) {
            const auto dot_ink = context_->notifications_unread > 0 ? uiAccent(opacity) : D2D1::ColorF(0.96f, 0.72f, 0.24f, opacity);
            brush(dot_ink);
            target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx + 11.0f, cy - 11.0f), 4.5f, 4.5f), solid_.Get());
        }
    }
}

void Renderer::drawPsfiveMoreMenu() {
    if (!context_->categories || context_->categories->size() <= context_->psfive_visible_tabs) return;
    const float alpha = smoothFade(context_->category_menu_progress);
    if (alpha < 0.004f) return;
    const auto layout = psfiveMoreMenu(context_->categories->size(), context_->psfive_visible_tabs);
    const auto r = layout.revealed(context_->category_menu_progress);
    const auto shape = corners::rect(D2D1::RectF(r.left, r.top, r.right, r.bottom), 18, 18);
    const auto glass = glassPanel(shape);
    glassFill(glass, D2D1::ColorF(0.08f, 0.085f, 0.10f, 0.94f), alpha);
    const float bottom = r.bottom - layout.padding;
    target_->PushAxisAlignedClip(D2D1::RectF(r.left + 6, layout.top(), r.right - 6, bottom), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    const float selected = std::clamp(context_->psfive_menu_glide.value_or(static_cast<float>(context_->category_cursor)),
        static_cast<float>(context_->psfive_visible_tabs), static_cast<float>(context_->categories->size() - 1));
    const float highlight = layout.top() + (selected - static_cast<float>(context_->psfive_visible_tabs)) * layout.row_height - context_->category_scroll;
    brush(gray(1, 0.16f * alpha));
    target_->FillRoundedRectangle(pill(D2D1::RectF(r.left + 8, highlight + 2, r.right - 8, highlight + layout.row_height - 2)), solid_.Get());
    for (size_t i = context_->psfive_visible_tabs; i < context_->categories->size(); ++i) {
        const float y = layout.rowTop(static_cast<int>(i), context_->category_scroll);
        if (y + layout.row_height <= layout.top() || y >= bottom) continue;
        const bool focused = static_cast<int>(i) == context_->category_cursor;
        if (i == context_->active_category) {
            brush(uiAccent(alpha));
            target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(r.left + 18, y + layout.row_height * 0.5f), 3, 3), solid_.Get());
        }
        textLine((*context_->categories)[i], r.left + 30, y + layout.row_height * 0.5f, r.right - r.left - 48,
                 menu_font_.Get(), gray(focused ? 0.98f : 0.76f, alpha));
    }
    target_->PopAxisAlignedClip();
    // More above or below: an arrow in the middle of the free strip at that end.
    const float cx = (r.left + r.right) * 0.5f, strip = layout.padding * 0.5f;
    const auto arrow = [&](float y, float point) {
        line(cx - 7, y - point, cx, y + point, gray(0.9f, alpha), 1.8f);
        line(cx, y + point, cx + 7, y - point, gray(0.9f, alpha), 1.8f);
    };
    if (context_->category_scroll > 0.5f) arrow(r.top + strip, -2.0f);
    if (alpha > 0.98f && context_->category_scroll < layout.maxScroll() - 0.5f) arrow(r.bottom - strip, 2.0f);
}

// Over "Graj" / "…", left-aligned with them: the game's logo, or its title in large type when it
// has none. It rises with the buttons over the quick bar and fades with a new focus.
void Renderer::drawPsfiveLogo(float lift) {
    if (selected_ >= cards_->size() || !isGame((*cards_)[selected_].game)) return;
    const float width = viewport_.width, scale = context_->psfive_scale;
    const float left = psfive_layout::anchorX(scale);
    float bottom = psfive_layout::logoBottom(viewport_.height, lift, context_->psfive_raise, context_->psfive_summary_shown, scale);
    if (const auto* resume = context_->save_resume && !context_->save_resume->empty() ? context_->save_resume : nullptr) {
        const float sum_w = std::min(psfive_layout::summary_width, width - left - 64);
        const float resume_h = drawSaveResume(*resume, left, 0, sum_w, 1.0f, true, true, false);
        const float btn_top = psfive_layout::action(0, viewport_.height, scale, lift, context_->psfive_raise).top;
        bottom = std::min(bottom, btn_top - resume_h - 34.0f - 28.0f);
    }
    const float tile_clear = context_->psfive_raise < 1.0f ? psfive_layout::row_top + psfive_layout::focus_tile * scale + (scale > 1.01f ? 76.0f : 56.0f) : 0.0f;
    const float max_h = tile_clear > 0.0f ? std::min(psfive_layout::logo_height, std::max(72.0f, bottom - tile_clear)) : psfive_layout::logo_height;
    const float fade = smoothFade(detail_) * (1.0f - smoothFade(context_->quick_progress));
    if (auto box = cornerLogoRect(std::min(psfive_layout::logo_width, width * 0.4f), max_h, left, bottom); !context_->title_text && box) {
        const float w = box->right - box->left;
        const float shift = (1.0f - fade) * 8.0f;
        drawCornerLogo(D2D1::RectF(left, box->top + shift, left + w, box->bottom + shift)); // Left-aligned instead of right.
        return;
    }
    const auto& logo = logos_[selected_];
    if (!context_->title_text && (logo.bitmap || logo.decoding || context_->logo_pending)) return; // Wait for the lookup and the decode.
    if (fade < 0.01f) return;
    text((*cards_)[selected_].game.name, left, bottom - 76 + (1.0f - fade) * 10.0f, std::min(width * 0.5f, width - left - 64), 76,
         hero_font_.Get(), gray(0.97f, fade));
}

std::wstring Renderer::shortSummary(const std::wstring& description, float width, IDWriteTextFormat* font, int lines) {
    if (description.empty() || !font || width <= 0) return {};
    if (summary_fit_.font == font && summary_fit_.width == width && summary_fit_.source == description) return summary_fit_.text;
    // One line of text: the whitespace and line breaks of a store page collapsed.
    std::wstring flat;
    for (const wchar_t c : description) {
        const bool space = c == L' ' || c == L'\n' || c == L'\r' || c == L'\t' || c == 0xA0;
        if (space) { if (!flat.empty() && flat.back() != L' ') flat += L' '; }
        else flat += c;
    }
    while (!flat.empty() && flat.back() == L' ') flat.pop_back();
    // Its first sentences while they stay short (the first one always).
    std::wstring text;
    for (size_t at = 0; at < flat.size();) {
        size_t end = flat.find_first_of(L".!?", at);
        while (end != std::wstring::npos && end + 1 < flat.size() && flat[end + 1] != L' ') end = flat.find_first_of(L".!?", end + 1);
        const size_t stop = end == std::wstring::npos ? flat.size() : end + 1;
        if (!text.empty() && stop > 170) break;
        text = flat.substr(0, stop);
        at = stop;
        while (at < flat.size() && flat[at] == L' ') ++at;
    }
    // Then cut word by word to the lines it has, ending in "…".
    const float line = typeMetrics(font).line;
    const auto fits = [&](const std::wstring& value) { return paragraph(value, 0, 0, width, font, {}, lines + 1, false) <= line * lines + 0.5f; };
    if (!fits(text)) {
        std::wstring cut = text;
        while (!cut.empty()) {
            const size_t space = cut.find_last_of(L' ');
            cut.erase(space == std::wstring::npos ? 0 : space);
            while (!cut.empty() && (cut.back() == L',' || cut.back() == L';' || cut.back() == L':' || cut.back() == L' ')) cut.pop_back();
            if (cut.empty() || fits(cut + L"…")) break;
        }
        text = cut.empty() ? std::wstring{} : cut + L"…";
    }
    summary_fit_ = {description, width, font, text};
    return text;
}

// Krótki opis (Ustawienia → PSfive): between the logo, standing higher, and the buttons, as on the PS5.
// Replaced by "Gdzie skończyłeś" when save progress is available (even when Krótki opis is off).
void Renderer::drawPsfiveSummary(float lift) {
    const auto* resume = context_->save_resume && !context_->save_resume->empty() ? context_->save_resume : nullptr;
    if ((!context_->psfive_summary_shown && !resume) || (!resume && context_->psfive_summary.empty()) ||
        selected_ >= cards_->size() || !isGame((*cards_)[selected_].game)) return;
    const float fade = smoothFade(detail_) * (1.0f - smoothFade(context_->quick_progress));
    if (fade < 0.01f) return;
    const float left = psfive_layout::anchorX(context_->psfive_scale);
    const float width = std::min(psfive_layout::summary_width, viewport_.width - left - 64);
    const float top = psfive_layout::summaryTop(viewport_.height, lift, context_->psfive_raise, context_->psfive_scale) + (1.0f - fade) * 8.0f;
    if (resume) {
        const float block_h = drawSaveResume(*resume, left, 0, width, fade, true, true, false);
        const float btn_top = psfive_layout::action(0, viewport_.height, context_->psfive_scale, lift, context_->psfive_raise).top;
        const float draw_top = std::min(top - 22.0f, btn_top - block_h - 34.0f) + (1.0f - fade) * 8.0f;
        drawSaveResume(*resume, left, draw_top, width, fade, true, true, true);
        return;
    }
    const auto summary = shortSummary(context_->psfive_summary, width, psfive_summary_font_.Get(), 2);
    paragraph(summary, left + 1, top + 1.5f, width, psfive_summary_font_.Get(), D2D1::ColorF(0, 0, 0, 0.55f * fade), 2);
    paragraph(summary, left, top, width, psfive_summary_font_.Get(), gray(0.97f, fade), 2);
}

// "Graj" (the game's primary action) and "…" (its menu) on grey frosted glass: the background
// under them blurred and greyed. The focused one is white with dark ink, the white pill gliding
// between them (ViewContext::psfive_action_glide). Both rise over the quick bar while it is open.
void Renderer::drawPsfiveButtons(bool frost) {
    if (selected_ >= cards_->size()) return;
    const auto& game = (*cards_)[selected_].game;
    if (!isGame(game) || game.kind == GameKind::catalog) return;
    const float height = viewport_.height, scale = context_->psfive_scale;
    const float lift = smoothFade(context_->quick_progress), raise = context_->psfive_raise;
    // The quick bar takes the focus: the white pill fades while it is open (and returns after).
    const int focus = lift < 0.5f ? context_->psfive_action : -1;
    const float pill_alpha = 1.0f - lift;
    const auto& extra = context_->psfive_pill;
    const int count = psfive_layout::action_count + (extra.width > 0 ? 1 : 0);
    // One copy and blur for both (a second copy would already hold the first button's glass).
    std::array<D2D1_ROUNDED_RECT, psfive_layout::action_count + 1> pills{};
    for (int i = 0; i < count; ++i) pills[static_cast<size_t>(i)] = pill(box(psfive_layout::action(i, height, scale, lift, raise, extra.width)));
    std::array<Microsoft::WRL::ComPtr<ID2D1RoundedRectangleGeometry>, psfive_layout::action_count + 1> glass;
    std::array<ID2D1Geometry*, psfive_layout::action_count + 1> shapes{};
    Microsoft::WRL::ComPtr<ID2D1GeometryGroup> both;
    bool made = frost && glass_level_ > 0.01f;
    for (size_t i = 0; made && i < static_cast<size_t>(count); ++i) {
        made = SUCCEEDED(factory_->CreateRoundedRectangleGeometry(pills[i], glass[i].GetAddressOf()));
        shapes[i] = glass[i].Get();
    }
    if (made) {
        if (SUCCEEDED(factory_->CreateGeometryGroup(D2D1_FILL_MODE_WINDING, shapes.data(), static_cast<UINT32>(count), both.GetAddressOf())) && frostCapture(both.Get(), 12))
            frostDraw(both.Get());
    }
    for (int i = 0; i < count; ++i) {
        // Respects ButtonIdle setting (neutral, tinted, dark) and enabled contrast.
        const bool enabled = i != 0 || context_->primary_enabled;
        brush(flipped() ? cardFill(enabled ? 1.0f : 0.6f) : buttonIdleTint(false, enabled, 1.0f));
        const auto& shape = pills[static_cast<size_t>(i)];
        target_->FillRoundedRectangle(shape, solid_.Get());
        if (flipped()) { brush(gray(1, 0.13f)); target_->DrawRoundedRectangle(shape, solid_.Get(), 1); }
    }
    if (context_->psfive_action >= 0 && pill_alpha > 0.004f) {
        auto r = psfive_layout::action(context_->psfive_action, height, scale, lift, raise, extra.width);
        if (context_->psfive_action_glide) {
            const auto& glide = *context_->psfive_action_glide;
            r = {glide.left, r.top, glide.right, r.bottom}; // It glides sideways only: the height is the buttons' own.
        }
        // The focused pill a touch larger (as on the PS5), pressed in for a moment as the game starts.
        const float press = std::sin(std::clamp(context_->launch_progress * 5.0f, 0.0f, 1.0f) * 3.14159265f);
        const float grow = 1.035f - 0.07f * press;
        const float cx = (r.left + r.right) * 0.5f, cy = (r.top + r.bottom) * 0.5f;
        const float hw = (r.right - r.left) * 0.5f * grow, hh = (r.bottom - r.top) * 0.5f * grow;
        r = {cx - hw, cy - hh, cx + hw, cy + hh};
        drawButtonFocus(box(r), pill_alpha);
    }
    const auto ink = [&](int i, bool enabled) {
        return buttonInk(focus == i ? 1.0f : 0.0f, enabled, 1.0f);
    };
    const auto play = psfive_layout::action(0, height, scale, lift, raise);
    // In place of the large "Pobieranie w Steam" label: a small status above a thin track.
    if (!drawInstallProgress(game, box(play), ink(0, true), focus == 0 ? gray(0.05f, 0.15f) : gray(1, 0.20f), settings_body_font_.Get()))
        text(context_->primary_action, play.left + 18, play.top, play.right - play.left - 36, play.bottom - play.top,
             psfive_button_font_.Get(), ink(0, context_->primary_enabled));
    const auto more = psfive_layout::action(1, height, scale, lift, raise);
    brush(ink(1, true));
    const float cx = (more.left + more.right) * 0.5f, cy = (more.top + more.bottom) * 0.5f;
    for (int dot = -1; dot <= 1; ++dot)
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx + dot * 14.0f, cy), 3.3f, 3.3f), solid_.Get());
    if (count > psfive_layout::action_count) { // Icon when idle; expands on focus or hover to show status + list arrow.
        const auto r = psfive_layout::action(psfive_layout::action_count, height, scale, lift, raise, extra.width);
        const auto tint = ink(psfive_layout::action_count, true);
        const float y = (r.top + r.bottom) * 0.5f;
        if (extra.icon && extra.expand < 0.02f) {
            desktopGlyph(extra.icon, (r.left + r.right) * 0.5f, y, 21, tint);
        } else {
            const float text_alpha = extra.icon ? smoothFade((extra.expand - 0.15f) / 0.85f) : 1.0f;
            const float icon_x = std::lerp(r.left + (r.bottom - r.top) * 0.5f, r.left + 31.0f, extra.expand);
            target_->PushAxisAlignedClip(box(r), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            if (extra.icon) desktopGlyph(extra.icon, icon_x, y, 21, tint);
            if (text_alpha > 0.01f) {
                auto faded = tint;
                faded.a *= text_alpha;
                textLine(extra.text, r.left + (extra.icon ? 50 : 22), y, std::max(1.0f, r.right - r.left - (extra.icon ? 90 : 62)), action_font_.Get(), faded);
                desktopGlyph(desktop_ui::glyph::chevron_down, r.right - 28, y, 15, faded);
            }
            target_->PopAxisAlignedClip();
        }
    }
}

void Renderer::drawPsfiveFrame(float x, float y, float size, D2D1_COLOR_F tint, float alpha) {
    const float out = psfive_layout::frame_gap + psfive_layout::frame_width * 0.5f;
    const auto shape = tileShape(D2D1::RectF(x - out, y - out, x + size + out, y + size + out), tile_shape_);
    if (!shape) return;
    // Nearly white, with a touch of the cover's colour.
    if (glow_trace_) {
        drawOrbitOutline(shape.Get(), D2D1::ColorF(std::lerp(tint.r, 1.0f, 0.7f), std::lerp(tint.g, 1.0f, 0.7f), std::lerp(tint.b, 1.0f, 0.7f)), alpha, psfive_layout::frame_width);
        return;
    }
    brush(D2D1::ColorF(std::lerp(tint.r, 1.0f, 0.7f), std::lerp(tint.g, 1.0f, 0.7f), std::lerp(tint.b, 1.0f, 0.7f), 0.95f * alpha));
    target_->DrawGeometry(shape.Get(), solid_.Get(), psfive_layout::frame_width);
}
