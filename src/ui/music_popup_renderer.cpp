// Renderer: Compact mini-player popup anchored over Tryb TV's bottom bar "Muzyka" button
// (matches device_popup_renderer.cpp's frosted glass, shadow, highlight, and slider language).
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "music_player_view.hpp"
#include "../i18n/i18n.hpp"

#include <algorithm>
#include <cmath>

using namespace render_detail;
using namespace music_ui;

namespace {
D2D1_RECT_F toD2D(const Rect& r) { return D2D1::RectF(r.left, r.top, r.right, r.bottom); }
}

void Renderer::drawMusicPopup() {
    if (!context_->music_popup || !context_->music_popup->open) return;
    const float alpha = smoothFade(context_->quick_progress);
    if (alpha < 0.004f) return;

    const auto& pv = *context_->music_popup;
    const PopupLayout layout{viewport_.width, pv.anchor_x, pv.bottom_y};
    const auto p = layout.panel();
    const auto rect = toD2D(p);
    const bool glass = context_->overlay_glass;
    const float radius = glass ? 24.0f : 16.0f;
    const auto panel_rr = D2D1::RoundedRect(rect, radius, radius);

    // Exact same shadow + frosted glass stack as drawDevicePopup().
    tvModalShadow(rect, radius, alpha * 0.8f);
    const auto panel = glassPanel(panel_rr, 24);
    glassFill(panel, color(0.035f, 0.038f, 0.047f, panel.frosted ? 0.66f : 0.92f), alpha);
    if (!glass && panel_borders_) {
        brush(color(1, 1, 1, 0.16f * alpha));
        target_->DrawRoundedRectangle(panel_rr, solid_.Get(), 1.0f);
    }

    const auto white = [&](float a = 1.0f) { return color(0.96f, 0.96f, 0.96f, a * alpha); };
    const auto muted = [&](float a = 1.0f) { return color(0.66f, 0.66f, 0.69f, a * alpha); };

    const auto& np = pv.now;
    const auto cov = layout.cover();
    drawMusicCoverRounded(np.cover_slot, toD2D(cov), 10.0f, alpha);

    const float tx = cov.right + 14.0f;
    const float tw = std::max(60.0f, p.right - tx - 60.0f);
    textLine(np.active ? (np.buffering ? (np.ytdlp_downloading ? tr(L"Pobieranie yt-dlp…") : tr(L"Buforowanie…")) : np.title) : tr(L"Nic nie gra"),
             tx, cov.top + 19.0f, tw, menu_font_.Get(), white(), DWRITE_TEXT_ALIGNMENT_LEADING);
    const std::wstring sub = np.active ? np.album
                           : pv.has_resume ? (std::wstring(tr(L"Ostatnio: ")) + pv.resume_title)
                                           : std::wstring(tr(L"Soundtracki YouTube i Steam OST"));
    textLine(sub, tx, cov.top + 43.0f, tw, toast_sub_font_.Get(), muted(), DWRITE_TEXT_ALIGNMENT_LEADING);

    // Mini 8-bar live visualizer on the right of the header.
    {
        constexpr int bars = 8;
        const float vx = p.right - 20.0f - bars * 4.5f;
        const float cy = (cov.top + cov.bottom) * 0.5f;
        for (int b = 0; b < bars; ++b) {
            const float lvl = np.playing ? std::clamp(np.spectrum[static_cast<size_t>(b * 2)], 0.08f, 1.0f) : 0.08f;
            const float h = 3.0f + lvl * 16.0f;
            brush(uiAccent((np.playing ? 0.92f : 0.28f) * alpha));
            target_->FillRoundedRectangle(D2D1::RoundedRect(
                D2D1::RectF(vx + b * 4.5f, cy - h * 0.5f, vx + b * 4.5f + 2.4f, cy + h * 0.5f), 1.2f, 1.2f), solid_.Get());
        }
    }

    // Progress bar with 36% buffered secondary rail.
    {
        const auto pb = layout.progressBar();
        const float cy = (pb.top + pb.bottom) * 0.5f;
        const float frac = (np.active && np.duration > 0.1) ? static_cast<float>(std::clamp(np.position / np.duration, 0.0, 1.0)) : 0.0f;
        const float buf_frac = (np.active && np.duration > 0.1) ? static_cast<float>(std::clamp(np.buffered / np.duration, static_cast<double>(frac), 1.0)) : 0.0f;
        brush(color(1, 1, 1, 0.16f * alpha));
        target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(pb.left, cy - 2.0f, pb.right, cy + 2.0f), 2.0f, 2.0f), solid_.Get());
        if (buf_frac > frac + 0.002f) {
            brush(color(1, 1, 1, 0.36f * alpha));
            target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(pb.left, cy - 2.0f, pb.left + (pb.right - pb.left) * buf_frac, cy + 2.0f), 2.0f, 2.0f), solid_.Get());
        }
        if (frac > 0.001f) {
            brush(white());
            target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(pb.left, cy - 2.0f, pb.left + (pb.right - pb.left) * frac, cy + 2.0f), 2.0f, 2.0f), solid_.Get());
        }
    }

    // Row 0: Transport buttons (Prev, Play/Pause or buffering spinner, Next, Stop) using native Launchme button fills.
    const wchar_t glyphs[4] = { L'\xE892', np.playing ? L'\xE769' : L'\xE768', L'\xE893', L'\xE71A' };
    for (int i = 0; i < 4; ++i) {
        const auto br = layout.transportButton(i);
        const float cx = (br.left + br.right) * 0.5f, cy = (br.top + br.bottom) * 0.5f, rad = (br.right - br.left) * 0.5f;
        const bool focused = pv.row == 0 && pv.button == i;
        const auto ink = drawButton(toD2D(br), focused ? 1.0f : 0.0f, alpha, false, i == 1);
        if (i == 1 && !focused) {
            brush(color(1, 1, 1, 0.16f * alpha));
            target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rad, rad), solid_.Get(), 1.2f);
        }
        if (i == 1 && np.buffering) {
            const float start_a = std::fmod(elapsed_ * 4.8f, 6.2831853f);
            desktopArc(cx, cy, 8.5f, start_a, 4.4f, ink, 2.2f);
        } else {
            desktopGlyph(glyphs[i], cx, cy, i == 1 ? 16.0f : 14.0f, ink);
        }
    }

    // Row 1: Volume slider (exact same row highlight & knob geometry as drawDevicePopup).
    {
        const auto vr = layout.volumeRow();
        const bool focused = pv.row == 1;
        if (focused) {
            brush(color(0.86f, 0.86f, 0.86f, 0.14f * alpha));
            const float corner = glass ? 14.0f : 10.0f;
            target_->FillRoundedRectangle(D2D1::RoundedRect(toD2D(vr), corner, corner), solid_.Get());
        }
        const float cy = (vr.top + vr.bottom) * 0.5f;
        textLine(tr(L"Głośność"), vr.left + 12, cy, 80, toast_font_.Get(), focused ? white() : muted(), DWRITE_TEXT_ALIGNMENT_LEADING);
        const auto sl = layout.volumeSlider();
        brush(color(1, 1, 1, 0.16f * alpha));
        target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(sl.left, cy - 3.0f, sl.right, cy + 3.0f), 3.0f, 3.0f), solid_.Get());
        const float vx = sl.left + (sl.right - sl.left) * std::clamp(np.volume, 0.0f, 1.0f);
        brush(white());
        target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(sl.left, cy - 3.0f, std::max(sl.left + 6.0f, vx), cy + 3.0f), 3.0f, 3.0f), solid_.Get());
        const float knob = focused ? 8.5f : 6.5f;
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(vx, cy), knob, knob), solid_.Get());
        textLine(std::to_wstring(static_cast<int>(std::lround(np.volume * 100.0f))) + L"%",
                 sl.right + 6, cy, 38, toast_sub_font_.Get(), focused ? white() : muted(), DWRITE_TEXT_ALIGNMENT_TRAILING);
    }

    // Row 2: Open full Soundtracki player (native Launchme pill button).
    {
        const auto fr = layout.openFullRow();
        const bool focused = pv.row == 2;
        const auto ink = drawButton(toD2D(fr), focused ? 1.0f : 0.0f, alpha, false);
        textLine(tr(L"Otwórz odtwarzacz"), fr.left + 12, (fr.top + fr.bottom) * 0.5f, fr.right - fr.left - 24,
                 toast_font_.Get(), ink, DWRITE_TEXT_ALIGNMENT_CENTER);
    }
}
