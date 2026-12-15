// Notification Center right slide-out drawer renderer (Centrum powiadomień, src/ui/notification_center_view.hpp).
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "desktop_theme.hpp"
#include "../i18n/i18n.hpp"

#include <algorithm>

using namespace render_detail;

void Renderer::drawNotificationCenter() {
    if (!context_ || !context_->notification_center) return;
    const auto& state = *context_->notification_center;
    const float progress = smoothFade(context_->notifications_progress);
    if (progress < 0.004f) return;

    // The desktop window's library or page: below its top bar (Launcher::notificationsLayout).
    const bool docked = desktop_style_ && (context_->desktop || context_->desktop_sheet);
    const float top = docked ? desktop_ui::title_h * desktopViewport().scale / viewport_.scale : 0.0f;
    const auto layout = notifications_ui::Layout::of(viewport_.width, viewport_.height, state.items.size(), progress, top, docked);
    const float width = layout.panel.right - layout.panel.left;
    const float x = layout.panel.left;
    const float height = viewport_.height;

    if (desktop_style_) {
        brush(D2D1::ColorF(0.01f, 0.012f, 0.016f, 0.14f * progress));
        target_->FillRectangle(D2D1::RectF(0, top, viewport_.width, height), solid_.Get());
        const auto pane = D2D1::RectF(x, top, viewport_.width, height);
        if (desktopSeamless()) desktopGlassPanel({pane.left, pane.top, pane.right + 2, pane.bottom + 2}, 0, desktop_theme::current().menu, 22.0f, 0.8f, progress);
        else {
            brush(desktop_theme::current().menu);
            target_->FillRectangle(pane, solid_.Get());
        }
        brush(D2D1::ColorF(1, 1, 1, 0.08f));
        target_->FillRectangle(D2D1::RectF(x, top, x + 1, height), solid_.Get());
    } else if (const bool frosted = frostPane(D2D1::RectF(x, 0, viewport_.width, height), progress); friends_backdrop_) {
        const float edge = viewport_.width - width;
        friends_backdrop_->SetStartPoint(D2D1::Point2F(edge - viewport_.width * drawer_style_.fade_fraction, 0));
        friends_backdrop_->SetEndPoint(D2D1::Point2F(edge, 0));
        friends_backdrop_->SetOpacity(progress * drawer_style_.opacity * (frosted ? 1.0f - 0.3f * glass_level_ : 1.0f));
        target_->FillRectangle(D2D1::RectF(0, 0, viewport_.width, height), friends_backdrop_.Get());
    } else {
        brush(D2D1::ColorF(0.03f, 0.035f, 0.045f, 0.94f * progress));
        target_->FillRectangle(D2D1::RectF(x, 0, viewport_.width, height), solid_.Get());
    }

    // Header title (full width beside only the compact close button).
    const float pad = 24.0f;
    const bool desktop = context_->desktop_window;
    // Read from the couch (Tryb TV) or on the window's compact canvas (0.86): bigger than the toasts' own.
    auto* heading_font = desktop && desktop_heading_font_ ? desktop_heading_font_.Get() : sidebar_font_ ? sidebar_font_.Get() : category_font_.Get();
    auto* title_font = desktop ? toast_font_.Get() : friend_name_font_.Get();
    auto* sub_font = desktop ? desktop_body_font_.Get() : settings_body_font_.Get();
    if (!title_font) title_font = settings_body_font_.Get();
    if (!sub_font) sub_font = settings_body_font_.Get();

    textLine(tr(L"Centrum powiadomień"), layout.panel.left + pad, layout.close_button.top + 17.0f,
             std::max(80.0f, layout.close_button.left - layout.panel.left - pad - 14.0f),
             heading_font, color(0.96f, 0.97f, 0.99f));

    // Action pills under the title + Close button on top-right.
    const auto drawHeaderPill = [&](int index, const notifications_ui::Rect& r, const std::wstring& label, bool active, bool enabled) {
        const bool focused = state.header_focus == index;
        const bool hovered = state.hover_button == index && enabled;
        const float hv = smoothHover(0x9C10u + static_cast<uint64_t>(index), hovered);
        const auto rr = D2D1::RoundedRect(box(r), 10.0f, 10.0f);
        if (active) brush(uiAccent(enabled ? (0.24f + 0.10f * hv) : 0.12f));
        else brush(color(1, 1, 1, enabled ? (0.07f + 0.08f * hv) : 0.03f));
        target_->FillRoundedRectangle(rr, solid_.Get());
        brush(focused ? uiAccent(0.95f) : active ? uiAccent(0.55f) : color(1, 1, 1, hovered ? 0.24f : 0.12f));
        target_->DrawRoundedRectangle(rr, solid_.Get(), focused ? 2.0f : 1.0f);
        const auto ink = !enabled ? color(0.60f, 0.64f, 0.70f, 0.45f)
                         : active ? uiAccent(0.98f)
                                  : color(0.92f, 0.94f, 0.97f, 0.92f);
        textLine(label, r.left + 8.0f, (r.top + r.bottom) * 0.5f, std::max(0.0f, (r.right - r.left) - 16.0f),
                 sub_font, ink, DWRITE_TEXT_ALIGNMENT_CENTER);
    };

    const std::wstring dnd_label = state.dnd
        ? std::wstring(tr(L"Nie przeszkadzać: Wł."))
        : std::wstring(tr(L"Nie przeszkadzać"));
    drawHeaderPill(0, layout.dnd_button, dnd_label, state.dnd, true);
    drawHeaderPill(1, layout.clear_button, tr(L"Wyczyść"), false, !state.items.empty());
    drawHeaderPill(2, layout.close_button, L"×", false, true);

    line(layout.panel.left + pad, layout.divider_y, layout.panel.right - pad, layout.divider_y,
         color(1, 1, 1, 0.09f), 1.0f);

    if (state.items.empty()) {
        const float cy = (layout.list.top + layout.list.bottom) * 0.5f;
        const float lw = layout.list.right - layout.list.left;
        textLine(tr(L"Brak powiadomień"), layout.list.left, cy - 20.0f, lw,
                 title_font, color(0.86f, 0.89f, 0.94f, 0.78f), DWRITE_TEXT_ALIGNMENT_CENTER);
        const std::wstring hint = state.dnd
            ? std::wstring(tr(L"Tryb Nie przeszkadzać zapisze tutaj cicho toasty i osiągnięcia podczas gry."))
            : std::wstring(tr(L"Pojawią się tu powiadomienia o pobraniach, osiągnięciach, urządzeniach i błędach."));
        if (dwrite_ && sub_font) {
            Microsoft::WRL::ComPtr<IDWriteTextLayout> tl;
            if (SUCCEEDED(dwrite_->CreateTextLayout(hint.c_str(), static_cast<UINT32>(hint.size()), sub_font,
                                                    std::max(40.0f, lw - 24.0f), 96.0f, tl.GetAddressOf()))) {
                tl->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
                tl->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                brush(color(0.70f, 0.74f, 0.80f, 0.65f));
                target_->DrawTextLayout(D2D1::Point2F(layout.list.left + 12.0f, cy + 4.0f), tl.Get(), solid_.Get());
            }
        }
        return;
    }

    const auto clip = D2D1::RectF(layout.list.left - 2.0f, layout.list.top - 2.0f, layout.list.right + 2.0f, layout.list.bottom + 2.0f);
    target_->PushAxisAlignedClip(clip, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    for (int i = 0; i < static_cast<int>(state.items.size()); ++i) {
        const auto r = layout.rowRect(i, state.scroll);
        if (r.bottom < layout.list.top - 8.0f || r.top > layout.list.bottom + 8.0f) continue;
        const auto& item = state.items[static_cast<size_t>(i)];
        const bool focused = state.header_focus < 0 && state.selected == i;
        const bool hovered = state.hover_row == i;
        const float hv = smoothHover(0x9C40u + static_cast<uint64_t>(i), hovered);
        const auto rr = D2D1::RoundedRect(box(r), 12.0f, 12.0f);

        brush(color(1, 1, 1, focused ? 0.11f : 0.055f + 0.055f * hv));
        target_->FillRoundedRectangle(rr, solid_.Get());
        brush(focused ? uiAccent(0.85f) : color(1, 1, 1, hovered ? 0.18f : 0.08f));
        target_->DrawRoundedRectangle(rr, solid_.Get(), focused ? 1.8f : 1.0f);

        D2D1_COLOR_F dot = uiAccent(0.95f);
        if (item.kind == NotificationKind::error) dot = color(0.96f, 0.34f, 0.34f, 0.95f);
        else if (item.achievement && item.rare) dot = color(0.98f, 0.78f, 0.24f, 0.98f);
        else if (item.achievement) dot = color(0.36f, 0.88f, 0.56f, 0.95f);
        else if (item.kind == NotificationKind::controller || item.kind == NotificationKind::headphones)
            dot = color(0.45f, 0.76f, 0.98f, 0.95f);

        brush(dot);
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(r.left + 20.0f, (r.top + r.bottom) * 0.5f), 5.0f, 5.0f), solid_.Get());

        const float text_x = r.left + 34.0f;
        using Action = NoticeTarget::Action;
        const auto action = item.target.action;
        const auto* label = action == Action::details ? tr(L"Szczegóły") :
            action == Action::screenshots ? tr(L"Galeria") : action == Action::downloads ? tr(L"Pobierania") :
            action == Action::launch_options ? tr(L"Opcje") : action == Action::emulation || action == Action::plugins || action == Action::updates ? tr(L"Ustawienia") : nullptr;
        const float time_w = label ? (desktop ? 112.0f : 160.0f) : (desktop ? 82.0f : 104.0f);
        const float line1 = r.top + layout.row_height * 0.34f, line2 = r.top + layout.row_height * 0.68f;
        const float text_w = std::max(40.0f, r.right - text_x - time_w - 14.0f);
        if (!item.time_text.empty()) {
            textLine(item.time_text, r.right - time_w - 14.0f, line1, time_w,
                     sub_font, color(0.70f, 0.74f, 0.80f, 0.72f), DWRITE_TEXT_ALIGNMENT_TRAILING);
        }
        if (label) {
            textLine(std::wstring(label) + L"  ›", r.right - time_w - 14.0f, line2, time_w,
                     sub_font, uiAccent(0.98f), DWRITE_TEXT_ALIGNMENT_TRAILING);
        } else if (item.muted_by_dnd) {
            textLine(tr(L"Wyciszone"), r.right - time_w - 14.0f, line2, time_w,
                     sub_font, uiAccent(0.82f), DWRITE_TEXT_ALIGNMENT_TRAILING);
        }

        const float title_y = item.subtitle.empty() ? (r.top + r.bottom) * 0.5f : line1;
        textLine(item.title, text_x, title_y, text_w, title_font, color(0.95f, 0.96f, 0.98f));
        if (!item.subtitle.empty()) {
            textLine(item.subtitle, text_x, line2, text_w, sub_font, color(0.76f, 0.80f, 0.86f, 0.82f));
        }
    }
    target_->PopAxisAlignedClip();

    if (layout.max_scroll > 1.0f) {
        const float track_h = layout.list.bottom - layout.list.top;
        const float thumb_h = std::max(28.0f, track_h * (track_h / layout.content_height));
        const float frac = state.scroll / layout.max_scroll;
        const float thumb_y = layout.list.top + (track_h - thumb_h) * frac;
        const float sx = layout.panel.right - 10.0f;
        brush(color(1, 1, 1, 0.24f));
        target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(sx, thumb_y, sx + 4.0f, thumb_y + thumb_h), 2.0f, 2.0f), solid_.Get());
    }
}
