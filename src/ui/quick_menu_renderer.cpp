// Renderer: the quick bar (Home/Guide) and the shade it casts over the home.
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "quick_menu.hpp"
#include "snitch_layout.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

using Microsoft::WRL::ComPtr;
using namespace render_detail;

void Renderer::drawQuickShade() {
    if (context_->snitch) return;
    const float alpha = smoothFade(context_->quick_progress);
    if (alpha < 0.004f) return;
    brush(color(0, 0, 0, (context_->overlay_glass ? 0.38f : 0.73f) * alpha)); // The glass bar dims the home less.
    target_->FillRectangle(D2D1::RectF(0, 0, viewport_.width, viewport_.height), solid_.Get());
}

void Renderer::drawQuickPanel() {
    if (context_->overlay_glass && !(context_->snitch && !context_->guide_overlay)) { drawGlassBar(); return; }
    const bool snitch = context_->snitch && !context_->guide_overlay;
    const float focus_alpha = smoothFade(context_->quick_progress);
    const float alpha = snitch ? 1.0f : focus_alpha;
    if (alpha < 0.004f) return;
    const float cy = quick_menu::centerY(viewport_.height, context_->quick_progress, context_->guide_overlay);
    const float width = viewport_.width;
    const int store = static_cast<int>(context_->plugin_menu.size());
    const bool home = context_->guide_overlay;
    const bool shots = context_->screenshots_bar;
    const uint32_t mask = context_->quick_bar_mask;
    const auto screen = D2D1::Matrix3x2F::Scale(viewport_.scale, viewport_.scale);
    const float compact = snitch ? snitch_layout::dockScale(width, store, shots, mask) : 1.0f;
    const auto base = snitch ? D2D1::Matrix3x2F::Scale(compact, compact) *
        D2D1::Matrix3x2F::Translation(width * (1 - compact) * 0.5f, snitch_layout::dockY(viewport_.height) - cy * compact) * screen : screen;
    target_->SetTransform(base);
    // Snitch's dock discs: grey, or (Opcje układu → Kolorowe ikony) a few in the real Switch's colours.
    const auto disc = [&](quick_menu::Action action) {
        if (context_->snitch_colour_icons) switch (action) {
        case quick_menu::Action::search: return color(0.90f, 0.10f, 0.22f);      // News red.
        case quick_menu::Action::store: return color(1.00f, 0.47f, 0.00f);       // eShop orange.
        case quick_menu::Action::screenshots: return color(0.15f, 0.62f, 0.90f); // Album blue.
        case quick_menu::Action::music: return color(0.18f, 0.80f, 0.46f);       // Soundtrack emerald.
        case quick_menu::Action::library: return shots ? color(0.31f, 0.31f, 0.31f) : color(0.15f, 0.62f, 0.90f);
        case quick_menu::Action::controllers: return color(0.00f, 0.76f, 0.86f); // Controllers cyan.
        default: break;
        }
        return color(0.31f, 0.31f, 0.31f);
    };
    if (snitch) for (int i = 0; i < quick_menu::count(store, false, shots, mask); ++i) {
        brush(disc(quick_menu::action(i, store, false, shots, mask)));
        target_->FillRoundedRectangle(corners::round(D2D1::Point2F(quick_menu::center(width, i, store, false, shots, mask), cy), 44), solid_.Get());
    }
    if (quick_fade_ && !snitch) {
        // Black rising from the bottom edge over the tiles still under the icons (Flix: the next
        // row), above the cards and below the bar. It grows a little while the bar comes in.
        constexpr float reach = 240;
        const float top = viewport_.height - reach * (0.6f + 0.4f * alpha);
        quick_fade_->SetStartPoint(D2D1::Point2F(0, viewport_.height));
        quick_fade_->SetEndPoint(D2D1::Point2F(0, top));
        quick_fade_->SetOpacity(alpha);
        target_->FillRectangle(D2D1::RectF(0, top, width, viewport_.height), quick_fade_.Get());
    }
    // The focus circle glides between icons (src/app/focus_motion.cpp): translucent while it
    // travels, white once it rests on the selection, where the icon turns dark.
    const float target_x = quick_menu::center(width, context_->quick_selected, store, home, shots, mask);
    const float circle_x = context_->quick_circle_x.value_or(target_x);
    const float solid = 1.0f - 0.72f * smoothFade(std::abs(circle_x - target_x) / 58.0f);
    // As on the PS5: a thin ring around the focused circle, a small dark gap away from it. The
    // ring stays; its opacity travels - a brighter stretch slowly circles it clockwise.
    const auto ring = [&](float radius, float stroke, float opacity) {
        if (opacity < 0.004f) return;
        const auto shape = corners::round(D2D1::Point2F(circle_x, cy), radius);
        if (!quick_ring_) {
            brush(color(0.93f, 0.93f, 0.93f, 0.85f * opacity));
            target_->DrawRoundedRectangle(shape, solid_.Get(), stroke);
            return;
        }
        constexpr float period = 4.0f; // Seconds per lap.
        const float pi = std::numbers::pi_v<float>;
        const float angle = std::fmod(std::max(0.0f, context_->quick_ring_time) / period, 1.0f) * 2 * pi - pi * 0.5f;
        const float dx = std::cos(angle) * radius, dy = std::sin(angle) * radius;
        quick_ring_->SetStartPoint(D2D1::Point2F(circle_x + dx, cy + dy));
        quick_ring_->SetEndPoint(D2D1::Point2F(circle_x - dx, cy - dy));
        quick_ring_->SetOpacity(opacity);
        target_->DrawRoundedRectangle(shape, quick_ring_.Get(), stroke);
    };
    if (snitch) ring(48, 2.5f, solid * focus_alpha); // Around the dock's 44 discs.
    else {
        brush(color(0.93f, 0.93f, 0.93f, solid * focus_alpha));
        target_->FillRoundedRectangle(corners::round(D2D1::Point2F(circle_x, cy), 36), solid_.Get());
        // Only once the circle rests on an icon: a 3 px gap, then a 2 px ring.
        ring(36 + 3 + 1, 2.0f, smoothFade((solid - 0.28f) / 0.72f) * focus_alpha);
    }
    const auto glyph = [&](quick_menu::Action action, float x, D2D1_COLOR_F ink, int index) { drawQuickGlyph(action, x, cy, ink, index, home); };
    const int count = quick_menu::count(store, home, shots, mask);
    for (int i = 0; i < count; ++i) {
        const float x = quick_menu::center(width, i, store, home, shots, mask);
        const float lit = std::clamp(1.0f - std::abs(x - circle_x) / 116.0f, 0.0f, 1.0f);
        glyph(quick_menu::action(i, store, home, shots, mask), x, color(0.94f, 0.94f, 0.94f, (snitch ? 1.0f : std::lerp(0.67f, 0.99f, lit)) * alpha), i);
    }
    // The same icons in dark, clipped to the circle: they flip exactly under its edge.
    ComPtr<ID2D1RoundedRectangleGeometry> circle;
    if (!quick_layer_) target_->CreateLayer(quick_layer_.GetAddressOf());
    if (!snitch && quick_layer_ && SUCCEEDED(factory_->CreateRoundedRectangleGeometry(corners::round(D2D1::Point2F(circle_x, cy), 36), circle.GetAddressOf()))) {
        target_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), circle.Get()), quick_layer_.Get());
        for (int i = 0; i < count; ++i) {
            const float x = quick_menu::center(width, i, store, home, shots, mask);
            if (std::abs(x - circle_x) < 36 + 26) glyph(quick_menu::action(i, store, home, shots, mask), x, color(0.07f, 0.075f, 0.085f, solid * alpha), i);
        }
        target_->PopLayer();
    }
    // Pobierania: how many games are transferring now, in an accent dot at the icon's corner.
    if (context_->downloads_moving > 0) for (int i = 0; i < count; ++i) {
        if (quick_menu::action(i, store, home, shots, mask) != quick_menu::Action::downloads) continue;
        const float bx = quick_menu::center(width, i, store, home, shots, mask) + 19, by = cy - 19;
        brush(uiAccent(alpha)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(bx, by), 10, 10), solid_.Get());
        const auto accent = uiAccent();
        const bool light = accent.r * 0.3f + accent.g * 0.59f + accent.b * 0.11f > 0.6f;
        textLine(std::to_wstring(std::min(context_->downloads_moving, 9)), bx - 10, by, 20, friend_section_font_.Get(),
                 light ? color(0.05f, 0.05f, 0.06f, alpha) : color(0.98f, 0.98f, 0.98f, alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    const float lit = std::clamp(1.0f - std::abs(target_x - circle_x) / 116.0f, 0.0f, 1.0f);
    const auto action = quick_menu::action(context_->quick_selected, store, home, shots, mask);
    // Readable from the sofa: 17 px under the bar; the dock is drawn scaled down, so a larger face
    // there lands at about the same size on screen.
    const float caption_width = (action == quick_menu::Action::dashboard ? 180.0f : 150.0f) * (snitch ? 1.3f : 1.0f);
    textLine(action == quick_menu::Action::store ? context_->plugin_menu[quick_menu::pluginIndex(context_->quick_selected, home)] : std::wstring(quick_menu::caption(action)),
             target_x - caption_width * 0.5f, cy + (snitch ? 70 : 51), caption_width, snitch ? category_font_.Get() : toast_font_.Get(),
             color(0.9f, 0.9f, 0.9f, focus_alpha * smoothFade(lit)), DWRITE_TEXT_ALIGNMENT_CENTER);
    target_->SetTransform(screen);
}

// The bar as a gaming TV's game bar (the launcher's own and the Guide overlay's), in the language of the drawer's
// widgets: one frosted panel (the scene behind it blurred; over a game, where nothing is behind the layered window
// to blur, a plain translucent panel), no rim and no dividers. At its left
// the readouts as small widget cards: FPS large, the display's resolution and refresh rate, HDR and VRR (faded when
// off); then the icons, the focused one in a white squircle with its icon dark, its name under the panel.
void Renderer::drawGlassBar() {
    namespace gb = quick_menu::glass;
    const float alpha = smoothFade(context_->quick_progress);
    if (alpha < 0.004f) return;
    const bool guide = context_->guide_overlay;
    const int store = static_cast<int>(context_->plugin_menu.size());
    const bool shots = context_->screenshots_bar;
    const uint32_t mask = context_->quick_bar_mask;
    const int count = quick_menu::count(store, guide, shots, mask);
    const float width = viewport_.width, cy = gb::centerY(viewport_.height, context_->quick_progress);
    const float left = gb::left(width, count, guide), right = left + gb::panelWidth(width, count, guide);
    const auto rect = D2D1::RectF(left, cy - gb::bar_h * 0.5f, right, cy + gb::bar_h * 0.5f);
    // Almost a pill, as the drawer's widgets and the hints, its corners concentric with the cards inside (as far
    // from them as the bar's padding).
    constexpr float card_radius = 22, radius = card_radius + gb::pad; // Concentric: the cards' corners plus the padding.
    const auto panel = corners::rect(rect, radius, radius);
    // Squircles as the drawer's tiles: `corner` of the shorter side (0.5: the app-icon shape).
    const auto squircle = [&](D2D1_RECT_F box, float corner) {
        const float keep = squircle_corner_;
        squircle_corner_ = corner;
        auto shape = tileShape(box, AppSettings::TileShape::squircle);
        squircle_corner_ = keep;
        return shape;
    };
    const auto glass = glassPanel(panel, 24);
    glassFill(glass, color(0.035f, 0.038f, 0.047f, glass.frosted ? 0.58f : guide ? 0.80f : 0.86f), alpha);

    // The icons; the white squircle glides between them (as the circle does) and the icons under it turn dark.
    const auto at = [&](int i) { return quick_menu::center(width, i, store, guide, shots, mask, true); };
    const auto act = [&](int i) { return quick_menu::action(i, store, guide, shots, mask); };
    const float target_x = context_->quick_fps_focus ? gb::fpsCenter(width, count, guide) : at(context_->quick_selected);
    const float cell_x = context_->quick_circle_x.value_or(target_x);
    const float solid = 1.0f - 0.72f * smoothFade(std::abs(cell_x - target_x) / 50.0f);
    const float half = gb::box * 0.5f;
    const auto card = [&](float x, float w, float fill) {
        brush(color(1, 1, 1, fill * alpha));
        target_->FillRoundedRectangle(corners::rect(D2D1::RectF(x, cy - gb::box * 0.5f, x + w, cy + gb::box * 0.5f), card_radius, card_radius), solid_.Get());
    };
    const float readouts = gb::readoutWidth(width, count, guide);
    if (readouts > 0) {
        const auto& fps = context_->game_fps;
        const auto& display = context_->overlay_display;
        float x = left + gb::pad;
        // FPS: the number large, its unit small under it; "—" faded while nothing is measured.
        // Focused (Left from the first icon over a game): white, its text dark, as a focused icon.
        const bool rate = fps.status == game_fps::Status::ready;
        const float lit_card = context_->quick_fps_focus ? smoothFade(1.0f - std::abs(cell_x - gb::fpsCenter(width, count, guide)) / gb::step) : 0.0f;
        card(x, gb::fps_w, std::lerp(0.075f, 0.96f, lit_card));
        const auto ink = [&](float light, float a) { const float v = std::lerp(light, 0.07f, lit_card); return color(v, v, v * 1.02f, std::lerp(a, 1.0f, lit_card) * alpha); };
        textLine(rate ? std::to_wstring(static_cast<int>(fps.fps + 0.5)) : std::wstring(L"—"), x, cy - 7, gb::fps_w, metro_tab_font_.Get(),
                 ink(0.97f, rate ? 1.0f : 0.4f), DWRITE_TEXT_ALIGNMENT_CENTER);
        textLine(L"FPS", x, cy + 22, gb::fps_w, label_font_.Get(), ink(0.75f, rate ? 1.0f : 0.5f), DWRITE_TEXT_ALIGNMENT_CENTER);
        x += gb::fps_w + gb::card_gap;
        // The display's mode: the resolution, the refresh rate under it.
        card(x, gb::mode_w, 0.055f);
        textLine(display.width ? std::to_wstring(display.width) + L" × " + std::to_wstring(display.height) : std::wstring(L"—"), x + 16, cy - 10,
                 gb::mode_w - 24, menu_font_.Get(), color(0.96f, 0.96f, 0.96f, alpha));
        if (display.hz) textLine(std::to_wstring(display.hz) + L" Hz", x + 16, cy + 14, gb::mode_w - 24, toast_font_.Get(), color(0.72f, 0.72f, 0.75f, alpha));
        x += gb::mode_w + gb::card_gap;
        // HDR and VRR: bright when on, faded when off or unknown; the VRR range under it when the monitor gives one.
        const auto lamp = [&](const wchar_t* name, float w, bool on, const std::wstring& note) {
            card(x, w, on ? 0.10f : 0.035f);
            const float ink = on ? 0.98f : 0.34f;
            textLine(name, x, note.empty() ? cy : cy - 9, w, toast_font_.Get(), color(ink, ink, ink, alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
            if (!note.empty()) textLine(note, x, cy + 14, w, toast_sub_font_.Get(), color(0.72f, 0.72f, 0.75f, (on ? 1.0f : 0.5f) * alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
            x += w + gb::card_gap;
        };
        lamp(L"HDR", gb::hdr_w, display.hdr, {});
        std::wstring range;
        if (display.vrr_range.max > 0) range = std::to_wstring(display.vrr_range.min) + L"–" + std::to_wstring(display.vrr_range.max);
        lamp(L"VRR", gb::vrr_w, display.vrr == display_mode::Vrr::on, range);
    }

    // The icons; the white squircle glides between them (as the circle does) and the icons under it turn dark. On the
    // FPS card it is gone: the card itself is lit.
    const float cell_alpha = context_->quick_fps_focus ? std::clamp((std::abs(cell_x - target_x) - gb::fps_w * 0.5f) / 40.0f, 0.0f, 1.0f) * 0.28f : solid;
    const auto cell = squircle(D2D1::RectF(cell_x - half, cy - half, cell_x + half, cy + half), 0.5f);
    if (cell) { brush(color(0.96f, 0.96f, 0.96f, cell_alpha * alpha)); target_->FillGeometry(cell.Get(), solid_.Get()); }
    for (int i = 0; i < count; ++i) {
        const float x = at(i);
        const float lit = std::clamp(1.0f - std::abs(x - cell_x) / gb::step, 0.0f, 1.0f);
        drawQuickGlyph(act(i), x, cy, color(0.95f, 0.95f, 0.95f, std::lerp(0.72f, 1.0f, lit) * alpha), i, guide);
    }
    if (!quick_layer_) target_->CreateLayer(quick_layer_.GetAddressOf());
    if (cell && quick_layer_) {
        target_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), cell.Get()), quick_layer_.Get());
        for (int i = 0; i < count; ++i) {
            const float x = at(i);
            if (std::abs(x - cell_x) < half + 26) drawQuickGlyph(act(i), x, cy, color(0.07f, 0.075f, 0.085f, cell_alpha * alpha), i, guide);
        }
        target_->PopLayer();
    }
    // Pobierania: how many games are transferring now, in an accent dot at the icon's corner.
    if (context_->downloads_moving > 0) for (int i = 0; i < count; ++i) {
        if (act(i) != quick_menu::Action::downloads) continue;
        const float bx = at(i) + 22, by = cy - 22;
        brush(uiAccent(alpha)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(bx, by), 10, 10), solid_.Get());
        const auto accent = uiAccent();
        const bool light = accent.r * 0.3f + accent.g * 0.59f + accent.b * 0.11f > 0.6f;
        textLine(std::to_wstring(std::min(context_->downloads_moving, 9)), bx - 10, by, 20, friend_section_font_.Get(),
                 light ? color(0.05f, 0.05f, 0.06f, alpha) : color(0.98f, 0.98f, 0.98f, alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    const float lit = std::clamp(1.0f - std::abs(target_x - cell_x) / gb::step, 0.0f, 1.0f);
    const auto action = act(context_->quick_selected);
    const std::wstring caption = context_->quick_fps_focus ? std::wstring(tr(L"Widget w grze")) : action == quick_menu::Action::store && !guide
        ? context_->plugin_menu[static_cast<size_t>(quick_menu::pluginIndex(context_->quick_selected, guide))] : std::wstring(quick_menu::caption(action));
    textLine(caption, target_x - 90, rect.bottom + 20, 180, toast_font_.Get(), color(0.94f, 0.94f, 0.94f, alpha * smoothFade(lit)), DWRITE_TEXT_ALIGNMENT_CENTER);
}

// Dostosuj wygląd → Nakładka: the overlay in its chosen look over the preview's home, as over a game: the faint
// scrim, the bar on Start. FPS stands at the display's refresh rate here (no game is measured).
void Renderer::drawThemeOverlayPreview() {
    const float shown = context_->theme_overlay;
    if (shown < 0.004f) return;
    ViewContext preview = *context_;
    preview.guide_overlay = true; preview.snitch = false;
    preview.quick_progress = shown; preview.quick_selected = 0; preview.quick_circle_x.reset();
    preview.game_switcher.clear();
    if (preview.overlay_display.hz > 0) { preview.game_fps.status = game_fps::Status::ready; preview.game_fps.fps = preview.overlay_display.hz; }
    brush(color(0, 0, 0, 0.30f * smoothFade(shown)));
    target_->FillRectangle(D2D1::RectF(0, 0, viewport_.width, viewport_.height), solid_.Get());
    const auto* home = context_;
    context_ = &preview;
    drawQuickPanel();
    context_ = home;
}

// Guide's Przełącz grę: a glass panel rising from its button, one row per running or suspended game: its
// cover, its name and what it is doing; the chosen row lit. Covers decode in this window's own renderer.
void Renderer::drawGameSwitcher() {
    const auto& rows = context_->game_switcher;
    if (rows.empty()) { if (!switcher_covers_.empty()) switcher_covers_.clear(); return; }
    const float alpha = smoothFade(context_->quick_progress);
    if (alpha < 0.004f) return;
    namespace sw = quick_menu::switcher;
    const int count = sw::shown(static_cast<int>(rows.size()));
    if (switcher_covers_.size() != static_cast<size_t>(count)) switcher_covers_.resize(static_cast<size_t>(count));
    const bool glass = context_->overlay_glass;
    const float button_x = quick_menu::guideCenter(viewport_.width, 1, glass);
    const auto p = sw::panel(viewport_.width, viewport_.height, button_x, count, context_->quick_progress, glass);
    const auto p_rect = D2D1::RectF(p.left, p.top, p.right, p.bottom);
    tvModalShadow(p_rect, 16, alpha);
    const auto panel = corners::rect(p_rect, 16, 16);
    brush(color(0.055f, 0.06f, 0.07f, 0.94f * alpha)); target_->FillRoundedRectangle(panel, solid_.Get());
    if (panel_borders_) { brush(color(1, 1, 1, 0.16f * alpha)); target_->DrawRoundedRectangle(panel, solid_.Get(), 1); }
    // A small notch pointing down at the button.
    brush(color(0.07f, 0.075f, 0.085f, 0.94f * alpha));
    {
        ComPtr<ID2D1PathGeometry> path; ComPtr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(factory_->CreatePathGeometry(path.GetAddressOf())) && SUCCEEDED(path->Open(sink.GetAddressOf()))) {
            sink->BeginFigure(D2D1::Point2F(button_x - 10, p.bottom - 1), D2D1_FIGURE_BEGIN_FILLED);
            sink->AddLine(D2D1::Point2F(button_x + 10, p.bottom - 1)); sink->AddLine(D2D1::Point2F(button_x, p.bottom + 9));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            if (SUCCEEDED(sink->Close())) target_->FillGeometry(path.Get(), solid_.Get());
        }
    }
    // The highlight springs between the rows (rows stand one step apart, so a fractional row is a position).
    if (context_->game_switcher_selected >= 0) {
        const float at = std::clamp(context_->game_switcher_glide.value_or(static_cast<float>(context_->game_switcher_selected)), 0.0f, static_cast<float>(count - 1));
        const auto base = sw::row(viewport_.width, viewport_.height, button_x, 0, context_->quick_progress, glass);
        const float shift = at * (sw::row_height + sw::gap);
        brush(color(1, 1, 1, 0.13f * alpha));
        target_->FillRoundedRectangle(corners::rect(D2D1::RectF(base.left, base.top - shift, base.right, base.bottom - shift), 12, 12), solid_.Get());
    }
    for (int i = 0; i < count; ++i) {
        const auto& item = rows[static_cast<size_t>(i)];
        const auto r = sw::row(viewport_.width, viewport_.height, button_x, i, context_->quick_progress, glass);
        const bool chosen = context_->game_switcher_selected == i;
        // The cover: a square tile at the left, its art cropped to fill it.
        const auto art = D2D1::RectF(r.left + 8, r.top + 8, r.left + 8 + (r.bottom - r.top - 16), r.bottom - 8);
        if (auto* shown = dialogImage(switcher_covers_[static_cast<size_t>(i)], item.cover)) {
            fillImage(*shown, art, 8, reveal(*shown) * alpha, item.frozen); // A suspended game in grey, as its tile.
        } else {
            brush(color(1, 1, 1, 0.07f * alpha)); target_->FillRoundedRectangle(corners::rect(art, 8, 8), solid_.Get());
            const auto initial = item.name.empty() ? std::wstring(L"?") : item.name.substr(0, 1);
            textLine(initial, art.left, (art.top + art.bottom) * 0.5f, art.right - art.left, category_font_.Get(), color(0.8f, 0.8f, 0.8f, alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
        }
        if (chosen) { brush(color(0.96f, 0.96f, 0.96f, alpha)); target_->DrawRoundedRectangle(corners::rect(art, 8, 8), solid_.Get(), 2); }
        const float text_left = art.right + 16, text_width = r.right - text_left - 16, mid = (r.top + r.bottom) * 0.5f;
        textLine(item.name, text_left, mid - 12, text_width, menu_font_.Get(), color(0.96f, 0.96f, 0.96f, alpha));
        // Teraz grasz: a play mark; Wstrzymana: a pause mark; the status after it.
        const auto ink = item.current ? uiAccent(alpha) : color(0.65f, 0.65f, 0.65f, alpha);
        float status_left = text_left;
        if (item.current || item.frozen) {
            const float cy = mid + 15, x = text_left + 1;
            brush(ink);
            if (item.current) {
                ComPtr<ID2D1PathGeometry> path; ComPtr<ID2D1GeometrySink> sink;
                if (SUCCEEDED(factory_->CreatePathGeometry(path.GetAddressOf())) && SUCCEEDED(path->Open(sink.GetAddressOf()))) {
                    sink->BeginFigure(D2D1::Point2F(x, cy - 6), D2D1_FIGURE_BEGIN_FILLED);
                    sink->AddLine(D2D1::Point2F(x + 10, cy)); sink->AddLine(D2D1::Point2F(x, cy + 6));
                    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                    if (SUCCEEDED(sink->Close())) target_->FillGeometry(path.Get(), solid_.Get());
                }
            } else {
                target_->FillRoundedRectangle(corners::rect(D2D1::RectF(x, cy - 6, x + 3.5f, cy + 6), 1, 1), solid_.Get());
                target_->FillRoundedRectangle(corners::rect(D2D1::RectF(x + 6.5f, cy - 6, x + 10, cy + 6), 1, 1), solid_.Get());
            }
            status_left += 18;
        }
        textLine(item.status, status_left, mid + 15, text_width - (status_left - text_left), toast_sub_font_.Get(), ink);
    }
}

// One quick-bar icon centred on (x, cy), about 44 px across: the bar and the Guide overlay's bar.
void Renderer::drawQuickGlyph(quick_menu::Action action, float x, float cy, D2D1_COLOR_F ink, int index, bool home) {
    // The bar's icons in both styles: the launcher's line set (Phosphor, as desktopGlyph draws everywhere else).
    // A plugin's own mark (server-download) keeps its drawing below.
    const auto phosphor = [&]() -> wchar_t {
        using A = quick_menu::Action;
        switch (action) {
        case A::dashboard: return 0xE80F;    // house
        case A::close_game: return 0xE711;   // x
        case A::switch_game: return 0xE7C4;  // cards: another game behind this one
        case A::search: return 0xE721;
        case A::library: return 0xE8F1;      // squares-four, as in the library sidebar
        case A::downloads: return 0xE896;
        case A::screenshots: return 0xE91B;  // images: the gallery
        case A::music: return 0xE8D6;        // music-notes: soundtrack player
        case A::widgets: return 0xE7B3;      // asymmetric dashboard
        case A::controllers: return 0xE7FC;
        case A::settings: return 0xE713;
        case A::power: return 0xE7E8;
        case A::audio: {
            const float level = context_->volume_level;
            if (context_->volume_muted || (level >= 0 && level < 0.005f)) return 0xE74F; // speaker-x
            return level >= 0 && level < 0.5f ? 0xE993 : 0xE767;                        // speaker-low, speaker-high
        }
        case A::store: {
            const auto plugin = static_cast<size_t>(quick_menu::pluginIndex(index, home));
            const bool server = plugin < context_->plugin_menu_glyphs.size() && context_->plugin_menu_glyphs[plugin] == "server-download";
            return server ? 0 : 0xE719; // storefront
        }
        }
        return 0;
    }();
    if (phosphor) {
        desktopGlyph(phosphor, x, cy, 40, ink);
        if (action == quick_menu::Action::music && context_->music_playing) {
            // Clear of the notes, whose stem reaches the glyph's top right corner, and still inside the focus circle,
            // where a light accent would vanish: there the dot takes the icon's dark ink.
            const auto accent = uiAccent(ink.a);
            const bool light = accent.r * 0.3f + accent.g * 0.59f + accent.b * 0.11f > 0.6f;
            brush(ink.r < 0.5f && light ? ink : accent);
            target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + 23.0f, cy - 21.0f), 4.0f, 4.0f), solid_.Get());
        }
        return;
    }
    brush(ink);
    if (action == quick_menu::Action::dashboard) {
        line(x - 20, cy - 2, x, cy - 20, ink, 2.6f);
        line(x, cy - 20, x + 20, cy - 2, ink, 2.6f);
        line(x - 14, cy - 4, x - 14, cy + 18, ink, 2.6f);
        line(x + 14, cy - 4, x + 14, cy + 18, ink, 2.6f);
        line(x - 14, cy + 18, x + 14, cy + 18, ink, 2.6f);
        target_->DrawRectangle(D2D1::RectF(x - 5, cy + 5, x + 5, cy + 18), solid_.Get(), 2.3f);
    } else if (action == quick_menu::Action::close_game) {
        line(x - 13, cy - 13, x + 13, cy + 13, ink, 2.8f);
        line(x + 13, cy - 13, x - 13, cy + 13, ink, 2.8f);
    } else if (action == quick_menu::Action::switch_game) {
        // Two game cases, the back one offset up and to the right: another game behind this one.
        target_->DrawRoundedRectangle(corners::rect(D2D1::RectF(x - 6, cy - 21, x + 18, cy + 11), 3.5f, 3.5f), solid_.Get(), 2.3f);
        target_->DrawRoundedRectangle(corners::rect(D2D1::RectF(x - 18, cy - 11, x + 6, cy + 21), 3.5f, 3.5f), solid_.Get(), 2.3f);
        line(x - 11, cy + 5, x - 1, cy + 5, ink, 2.3f); line(x - 5, cy, x - 1, cy + 5, ink, 2.3f); line(x - 5, cy + 10, x - 1, cy + 5, ink, 2.3f);
    } else if (action == quick_menu::Action::search) {
        target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(x - 4, cy - 4), 12, 12), solid_.Get(), 2.7f);
        line(x + 5, cy + 5, x + 18, cy + 18, ink, 3);
    } else if (action == quick_menu::Action::library) {
        // 2x2 tile grid: the same destination as the "Wszystkie gry" shelf tile.
        for (int tile = 0; tile < 4; ++tile) {
            const float tx = x + (tile % 2 ? 3.0f : -17.0f), ty = cy + (tile / 2 ? 3.0f : -17.0f);
            target_->DrawRoundedRectangle(corners::rect(D2D1::RectF(tx, ty, tx + 14, ty + 14), 3.5f, 3.5f), solid_.Get(), 2.3f);
        }
    } else if (action == quick_menu::Action::store) {
        const auto plugin = static_cast<size_t>(quick_menu::pluginIndex(index, home));
        if (plugin < context_->plugin_menu_glyphs.size() && context_->plugin_menu_glyphs[plugin] == "server-download") {
            // Two server bays and a downward transfer arrow, distinct from the Store bag.
            for (int bay = 0; bay < 2; ++bay) {
                const float top = cy - 17 + bay * 18.0f;
                target_->DrawRoundedRectangle(corners::rect(D2D1::RectF(x - 23, top, x + 1, top + 13), 3, 3), solid_.Get(), 2.4f);
                target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x - 16, top + 6.5f), 1.7f, 1.7f), solid_.Get());
            }
            line(x + 15, cy - 17, x + 15, cy + 15, ink, 2.5f);
            line(x + 7, cy + 7, x + 15, cy + 15, ink, 2.5f);
            line(x + 23, cy + 7, x + 15, cy + 15, ink, 2.5f);
        } else {
            target_->DrawRoundedRectangle(corners::rect(D2D1::RectF(x - 16, cy - 10, x + 16, cy + 17), 4, 4), solid_.Get(), 2.4f);
            target_->DrawRoundedRectangle(corners::rect(D2D1::RectF(x - 8, cy - 20, x + 8, cy - 2), 7, 7), solid_.Get(), 2.4f);
        }
    } else if (action == quick_menu::Action::downloads) {
        drawDownloadGlyph(x, cy, 1, ink);
    } else if (action == quick_menu::Action::screenshots) {
        drawScreenshotGlyph(x, cy, 42.0f, ink);
    } else if (action == quick_menu::Action::music) {
        desktopGlyph(0xE8D6, x, cy, 26.0f, ink);
        if (context_->music_playing) {
            brush(uiAccent(ink.a));
            target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + 15.0f, cy - 13.0f), 4.0f, 4.0f), solid_.Get());
        }
    } else if (action == quick_menu::Action::friends) {
        desktopGlyph(desktop_ui::glyph::people, x, cy, 27.0f, ink);
    } else if (action == quick_menu::Action::widgets) {
        // The same asymmetric widget layout as the PSfive drawer icon.
        target_->DrawRoundedRectangle(corners::rect(D2D1::RectF(x - 19, cy - 17, x - 3, cy + 17), 3.5f, 3.5f), solid_.Get(), 2.4f);
        for (int row = 0; row < 2; ++row) {
            const float top = cy - 17 + row * 20.0f;
            target_->DrawRoundedRectangle(corners::rect(D2D1::RectF(x + 4, top, x + 19, top + 14), 3, 3), solid_.Get(), 2.4f);
        }
    } else if (action == quick_menu::Action::controllers) {
        target_->DrawRoundedRectangle(corners::rect(D2D1::RectF(x - 22, cy - 13, x + 22, cy + 15), 10, 10), solid_.Get(), 2.4f);
        line(x - 16, cy, x - 4, cy, ink, 2.4f); line(x - 10, cy - 6, x - 10, cy + 6, ink, 2.4f);
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + 9, cy - 4), 2.5f, 2.5f), solid_.Get());
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + 15, cy + 3), 2.5f, 2.5f), solid_.Get());
    } else if (action == quick_menu::Action::audio) {
        // Speaker with the system volume: x when muted or silent, then ), )) and ))).
        const float dx = -4;
        target_->DrawRectangle(D2D1::RectF(x + dx - 18, cy - 6, x + dx - 9, cy + 6), solid_.Get(), 2.3f);
        line(x + dx - 9, cy - 6, x + dx + 1, cy - 16, ink, 2.3f); line(x + dx + 1, cy - 16, x + dx + 1, cy + 16, ink, 2.3f);
        line(x + dx + 1, cy + 16, x + dx - 9, cy + 6, ink, 2.3f);
        const float level = context_->volume_level;
        if (context_->volume_muted || (level >= 0 && level < 0.005f)) {
            line(x + dx + 8, cy - 6, x + dx + 19, cy + 6, ink, 2.3f);
            line(x + dx + 8, cy + 6, x + dx + 19, cy - 6, ink, 2.3f);
        } else {
            // Sound waves as round arcs around the speaker's mouth.
            if (!tarot_stroke_)
                factory_->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
                                                                        D2D1_LINE_JOIN_ROUND), nullptr, 0, tarot_stroke_.GetAddressOf());
            const int waves = level < 0 ? 1 : level < 0.34f ? 1 : level < 0.67f ? 2 : 3;
            const float centre = x + dx + 1;
            for (int wave = 0; wave < waves; ++wave) {
                const float radius = 9.0f + wave * 6.0f, half = 0.82f;
                ComPtr<ID2D1PathGeometry> path;
                ComPtr<ID2D1GeometrySink> sink;
                if (FAILED(factory_->CreatePathGeometry(path.GetAddressOf())) || FAILED(path->Open(sink.GetAddressOf()))) break;
                sink->BeginFigure(D2D1::Point2F(centre + std::cos(-half) * radius, cy + std::sin(-half) * radius), D2D1_FIGURE_BEGIN_HOLLOW);
                sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(centre + std::cos(half) * radius, cy + std::sin(half) * radius), D2D1::SizeF(radius, radius), 0,
                                              D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
                sink->EndFigure(D2D1_FIGURE_END_OPEN);
                if (FAILED(sink->Close())) break;
                target_->DrawGeometry(path.Get(), solid_.Get(), 2.3f, tarot_stroke_.Get());
            }
        }
    } else if (action == quick_menu::Action::settings) {
        target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(x, cy), 12, 12), solid_.Get(), 2.3f);
        target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(x, cy), 4.3f, 4.3f), solid_.Get(), 2.0f);
        for (int spoke = 0; spoke < 8; ++spoke) {
            const float angle = spoke * std::numbers::pi_v<float> / 4;
            line(x + std::cos(angle) * 14, cy + std::sin(angle) * 14,
                 x + std::cos(angle) * 20, cy + std::sin(angle) * 20, ink, 2.8f);
        }
    } else {
        // Power: an open ring (no cut-out painted over it, so it works on the white circle too).
        if (!power_arc_) {
            constexpr float r = 16, gap = 0.72f; // Half the opening at the top, radians.
            const float half_pi = std::numbers::pi_v<float> * 0.5f;
            ComPtr<ID2D1GeometrySink> sink;
            if (SUCCEEDED(factory_->CreatePathGeometry(power_arc_.GetAddressOf())) && SUCCEEDED(power_arc_->Open(sink.GetAddressOf()))) {
                sink->BeginFigure(D2D1::Point2F(r * std::cos(-half_pi + gap), r * std::sin(-half_pi + gap)), D2D1_FIGURE_BEGIN_HOLLOW);
                sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(r * std::cos(-half_pi - gap), r * std::sin(-half_pi - gap)), D2D1::SizeF(r, r), 0,
                                              D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_LARGE));
                sink->EndFigure(D2D1_FIGURE_END_OPEN);
                if (FAILED(sink->Close())) power_arc_.Reset();
            } else power_arc_.Reset();
        }
        if (power_arc_) {
            D2D1_MATRIX_3X2_F base{};
            target_->GetTransform(&base);
            target_->SetTransform(D2D1::Matrix3x2F::Translation(x, cy + 2) * base);
            target_->DrawGeometry(power_arc_.Get(), solid_.Get(), 2.5f);
            target_->SetTransform(base);
        }
        line(x, cy - 21, x, cy - 1, ink, 2.9f);
    }
}
