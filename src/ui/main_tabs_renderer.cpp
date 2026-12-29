// Renderer: the main tabs at the top (main_tabs.hpp) and the page behind Więcej.
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "main_tabs.hpp"

#include <algorithm>
#include <cmath>

using Microsoft::WRL::ComPtr;
using namespace render_detail;
using palette::gray;

void Renderer::drawMainTabs(float shown) {
    const auto& tabs = context_->main_tabs;
    const float alpha = shown * context_->main_tabs_alpha * (context_->screen == ScreenMode::library ? libraryBarAlpha() : 1.0f);
    if (tabs.empty() || alpha < 0.01f) return;
    const main_tabs::Layout layout{viewport_.width, static_cast<int>(tabs.size()), context_->main_tabs_taken,
                                   context_->main_tabs_top, context_->screen != ScreenMode::library, context_->strip_hints};
    constexpr float radius = main_tabs::Layout::height * 0.5f;
    const float cy = layout.top + radius;
    const auto strip = layout.strip();
    glassFill(glassPanel(corners::rect(box(strip), radius, radius), 12), D2D1::ColorF(0.10f, 0.105f, 0.12f, 0.62f), alpha);
    if (context_->strip_hints) {
        const float last = static_cast<float>(tabs.size() - 1);
        drawShoulderHint(false, strip.left - 8, cy, alpha * std::lerp(0.4f, 1.0f, std::clamp(context_->main_tab, 0.0f, 1.0f)));
        drawShoulderHint(true, strip.right + 8, cy, alpha * std::lerp(0.4f, 1.0f, std::clamp(last - context_->main_tab, 0.0f, 1.0f)));
    }
    // The shown tab on a pill that glides between them; white with dark words while a tab has the focus.
    const int focus = context_->main_tabs_focus;
    const bool lit = focus >= 0 && focus != main_tabs::search_focus;
    const auto pill = box(layout.tab(context_->main_tab));
    const auto shape = corners::rect(D2D1::RectF(pill.left, pill.top + 3, pill.right, pill.bottom - 3), radius - 3, radius - 3);
    if (context_->main_tab < static_cast<float>(tabs.size()) - 0.98f) { // A page without a tab (a child's Ustawienia) has none.
        brush(lit ? buttonFill(alpha) : gray(1, 0.16f * alpha));
        target_->FillRoundedRectangle(shape, solid_.Get());
    }
    for (size_t i = 0; i < tabs.size(); ++i) {
        const auto r = layout.tab(static_cast<float>(i));
        const float on = std::clamp(1.0f - std::abs(static_cast<float>(i) - context_->main_tab), 0.0f, 1.0f);
        textLine(tabs[i], r.left + 4, cy, r.right - r.left - 8, friend_section_font_.Get(),
                 lit && on > 0.5f ? buttonInk(1, true, alpha) : gray(std::lerp(0.72f, 0.98f, on), alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    // Quick search glass circle beside the strip on Start / Ustawienia / Więcej (Library has its own search icon).
    if (context_->screen != ScreenMode::library) {
        const auto sr = layout.searchButton(context_->strip_hints);
        const bool search_focused = focus == main_tabs::search_focus;
        const auto circle = corners::rect(box(sr), radius, radius);
        if (search_focused) { brush(buttonFill(alpha)); target_->FillRoundedRectangle(circle, solid_.Get()); }
        else glassFill(glassPanel(circle, 12), D2D1::ColorF(0.10f, 0.105f, 0.12f, 0.62f), alpha);
        const auto search_ink = search_focused ? buttonInk(1, true, alpha) : gray(0.94f, alpha);
        desktopGlyph(desktop_ui::glyph::search, (sr.left + sr.right) * 0.5f, cy, 17.0f, search_ink);
    }
    // The category: on the home a button for the list of them, in the library a filter with arrows.
    if (context_->main_category.empty()) return;
    const auto r = layout.picker();
    if (r.right - r.left < 110) return;
    const bool focused = focus == main_tabs::picker_focus, steps = context_->screen == ScreenMode::library;
    const auto field = corners::rect(box(r), radius, radius);
    if (focused) { brush(buttonFill(alpha)); target_->FillRoundedRectangle(field, solid_.Get()); }
    else glassFill(glassPanel(field, 12), D2D1::ColorF(0.10f, 0.105f, 0.12f, 0.62f), alpha);
    const auto ink = focused ? buttonInk(1, true, alpha) : gray(0.94f, alpha);
    const auto arrow = [&](float x, int way, bool more) {
        auto c = ink; if (!more) c.a *= 0.3f;
        line(x - 3.0f * way, cy - 5, x + 2.0f * way, cy, c, 1.7f); line(x + 2.0f * way, cy, x - 3.0f * way, cy + 5, c, 1.7f);
    };
    if (steps) { arrow(r.left + 20, -1, context_->main_category_back); arrow(r.right - 20, 1, context_->main_category_next); }
    else { line(r.right - 27, cy - 3, r.right - 21, cy + 3, ink, 1.7f); line(r.right - 21, cy + 3, r.right - 15, cy - 3, ink, 1.7f); }
    textLine(context_->main_category, r.left + (steps ? 36 : 20), cy, r.right - r.left - (steps ? 72 : 58), friend_section_font_.Get(), ink,
             steps ? DWRITE_TEXT_ALIGNMENT_CENTER : DWRITE_TEXT_ALIGNMENT_LEADING);
}

void Renderer::drawMainMore() {
    const float alpha = smoothFade(context_->quick_progress);
    if (alpha < 0.004f) return;
    const main_tabs::More layout{viewport_.width, viewport_.height};
    drawFrostedBackdrop(alpha);
    const int selected = context_->main_more, focus = context_->main_tabs_focus;
    const bool here = focus == main_tabs::no_focus;
    const float rise = (1 - alpha) * 26;
    const auto placed = [&](settings_ui::Rect r) { auto b = box(r); b.top += rise; b.bottom += rise; return b; };
    // Backdrop is already frosted once above: draw lightweight translucent glass tiles without 10 redundant blur passes.
    for (int i = 0; i < layout.count; ++i) {
        const auto tile_r = placed(layout.tile(i));
        const auto rr = corners::rect(tile_r, 22, 22);
        brush(D2D1::ColorF(0.15f, 0.158f, 0.178f, 0.56f * alpha));
        target_->FillRoundedRectangle(rr, solid_.Get());
        ComPtr<ID2D1RoundedRectangleGeometry> rim;
        if (SUCCEEDED(factory_->CreateRoundedRectangleGeometry(rr, rim.GetAddressOf()))) glassRim(rim.Get(), alpha * 0.7f);
    }
    const float column = context_->main_more_column.value_or(static_cast<float>(selected % layout.columns));
    const float row = context_->main_more_row.value_or(static_cast<float>(selected / layout.columns));
    const auto light = placed(layout.cell(column, row));
    if (here) { brush(buttonFill(alpha)); target_->FillRoundedRectangle(corners::rect(light, 22, 22), solid_.Get()); }
    const auto screen = D2D1::Matrix3x2F::Scale(viewport_.scale, viewport_.scale);
    for (int i = 0; i < layout.count; ++i) {
        const auto action = main_tabs::more_items[static_cast<size_t>(i)];
        const auto r = placed(layout.tile(i));
        const float w = r.right - r.left, h = r.bottom - r.top;
        const float cx = (r.left + r.right) * 0.5f, cy = r.top + h * 0.42f;
        const float on = here ? std::clamp(1.0f - std::max(std::abs(column - static_cast<float>(i % layout.columns)), std::abs(row - static_cast<float>(i / layout.columns))), 0.0f, 1.0f) : 0.0f;
        const auto ink = buttonInk(on, true, alpha);
        target_->SetTransform(D2D1::Matrix3x2F::Scale(1.55f, 1.55f, D2D1::Point2F(cx, cy)) * screen);
        drawQuickGlyph(action, cx, cy, ink, 2, false);
        target_->SetTransform(screen);
        textLine(quick_menu::caption(action), r.left + 16, r.top + h * 0.72f, w - 32, category_font_.Get(), ink, DWRITE_TEXT_ALIGNMENT_CENTER);
        if (action == quick_menu::Action::downloads && context_->downloads_moving > 0) {
            const float bx = r.right - 30, by = r.top + 30;
            brush(uiAccent(alpha)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(bx, by), 14, 14), solid_.Get());
            const auto accent = uiAccent();
            const bool bright = accent.r * 0.3f + accent.g * 0.59f + accent.b * 0.11f > 0.6f;
            textLine(std::to_wstring(std::min(context_->downloads_moving, 99)), bx - 14, by, 28, friend_section_font_.Get(), gray(bright ? 0.05f : 0.98f, alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
        }
    }
    drawMainTabs(alpha);
}
