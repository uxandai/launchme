// Pobierania (src/app/downloads.cpp, geometry ui/downloads_view.hpp): live transfer-rate bar chart,
// target-drive storage breakdown, and the list of games being downloaded or queued across stores.
// Both Tryb TV (drawDownloads) and the desktop page (drawDesktopDownloadsPage) share the dashboard cards.
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "downloads_view.hpp"

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <iterator>

namespace {
using palette::gray;
using render_detail::box;

bool useCommaDecimal() { return i18n::language() != i18n::Language::en; }

std::wstring formatAxisTick(float mbps, bool comma) {
    wchar_t buf[24]{};
    if (std::abs(mbps - std::round(mbps)) < 0.05f) std::swprintf(buf, std::size(buf), L"%.0f", std::round(mbps));
    else std::swprintf(buf, std::size(buf), L"%.1f", mbps);
    return downloads_ui::applyDecimalSeparator(buf, comma);
}

D2D1_COLOR_F blendColor(D2D1_COLOR_F a, D2D1_COLOR_F b, float t, float alpha) {
    t = std::clamp(t, 0.0f, 1.0f);
    return D2D1::ColorF(a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, alpha);
}

std::wstring rowMetricsLine(const downloads_ui::Row& row, bool comma) {
    std::wstring meta = row.amount;
    if (row.moving && row.speed_bps > 1024.0) {
        if (!meta.empty()) meta += L"  ·  ";
        meta += downloads_ui::formatSpeed(row.speed_bps, comma);
    }
    if (row.moving && row.eta_seconds && *row.eta_seconds > 0) {
        if (!meta.empty()) meta += L"  ·  ";
        meta += std::wstring(tr(L"pozostało ")) + downloads_ui::formatEta(*row.eta_seconds);
    }
    return meta;
}
}

void Renderer::drawDownloadGlyph(float x, float cy, float scale, D2D1_COLOR_F ink) {
    const float s = scale, stroke = 2.6f * std::max(0.6f, s);
    // An arrow down into an open tray.
    line(x, cy - 19 * s, x, cy + 5 * s, ink, stroke);
    line(x - 9 * s, cy - 4 * s, x, cy + 5 * s, ink, stroke);
    line(x + 9 * s, cy - 4 * s, x, cy + 5 * s, ink, stroke);
    line(x - 17 * s, cy + 8 * s, x - 17 * s, cy + 17 * s, ink, stroke);
    line(x - 17 * s, cy + 17 * s, x + 17 * s, cy + 17 * s, ink, stroke);
    line(x + 17 * s, cy + 17 * s, x + 17 * s, cy + 8 * s, ink, stroke);
}

// The dashboard's card: Tryb TV's faint panel; the desktop window's card (its theme, Szkło's glass), as
// the queue's rows below it.
void Renderer::downloadCardSurface(D2D1_RECT_F card, float radius, bool tv) {
    if (!tv) { desktopCard({card.left, card.top, card.right, card.bottom}, radius, 0.0f, 0.55f); return; }
    brush(gray(1, 0.055f));
    target_->FillRoundedRectangle(D2D1::RoundedRect(card, radius, radius), solid_.Get());
    brush(gray(1, 0.11f));
    target_->DrawRoundedRectangle(D2D1::RoundedRect(card, radius, radius), solid_.Get(), 1.0f);
}

void Renderer::drawDownloadSpeedCard(D2D1_RECT_F card, const downloads_ui::Telemetry& telemetry, bool moving, bool tv) {
    const bool comma = useCommaDecimal();
    const float radius = tv ? 18.0f : 12.0f;
    const float pad = tv ? 24.0f : 20.0f;
    downloadCardSurface(card, radius, tv);

    auto* label_font = tv ? friend_status_font_.Get() : desktop_small_font_.Get();
    auto* value_font = tv ? settings_heading_font_.Get() : desktop_heading_font_.Get();
    auto* unit_font = tv ? settings_body_font_.Get() : desktop_small_font_.Get();
    auto* stat_font = tv ? settings_body_font_.Get() : desktop_strong_font_.Get();
    auto* axis_font = tv ? friend_status_font_.Get() : desktop_label_font_.Get();

    const float left = card.left + pad, right = card.right - pad;
    // Header: "Prędkość pobierania" and big live rate on the left; Peak & Avg KPIs on the right.
    const float header_y = card.top + (tv ? 26.0f : 22.0f);
    textLine(tr(L"Prędkość pobierania"), left, header_y, 260.0f, label_font, palette::muted());
    const double shown_bps = moving ? telemetry.current_bps : 0.0;
    const std::wstring rate_num = downloads_ui::formatSpeedValue(shown_bps, comma);
    const std::wstring rate_unit = downloads_ui::formatSpeedUnit(shown_bps);
    const float rate_y = card.top + (tv ? 60.0f : 52.0f);
    const float num_w = std::ceil(textAdvance(rate_num, value_font));
    textLine(rate_num, left, rate_y, num_w + 4.0f, value_font, moving && shown_bps > 0 ? gray(0.97f) : gray(0.68f));
    textLine(rate_unit, left + num_w + 6.0f, rate_y + (tv ? 5.0f : 4.0f), 80.0f, unit_font, palette::muted());

    const std::wstring avg_val = downloads_ui::formatSpeed(telemetry.avg_bps, comma);
    const std::wstring peak_val = downloads_ui::formatSpeed(telemetry.peak_bps, comma);
    const float avg_w = std::max(std::ceil(textAdvance(avg_val, stat_font)), std::ceil(textAdvance(tr(L"Średnia"), label_font))) + 4.0f;
    const float peak_w = std::max(std::ceil(textAdvance(peak_val, stat_font)), std::ceil(textAdvance(tr(L"Szczyt"), label_font))) + 4.0f;
    const float kpi_gap = tv ? 28.0f : 24.0f;
    const float avg_left = right - avg_w;
    const float peak_left = avg_left - kpi_gap - peak_w;
    if (peak_left > left + num_w + 80.0f) {
        const float kpi_val_y = card.top + (tv ? 54.0f : 46.0f);
        textLine(tr(L"Szczyt"), peak_left, header_y, peak_w, label_font, palette::muted(), DWRITE_TEXT_ALIGNMENT_TRAILING);
        textLine(peak_val, peak_left, kpi_val_y, peak_w, stat_font,
                 telemetry.peak_bps > 0 ? gray(0.92f) : gray(0.55f), DWRITE_TEXT_ALIGNMENT_TRAILING);
        textLine(tr(L"Średnia"), avg_left, header_y, avg_w, label_font, palette::muted(), DWRITE_TEXT_ALIGNMENT_TRAILING);
        textLine(avg_val, avg_left, kpi_val_y, avg_w, stat_font,
                 telemetry.avg_bps > 0 ? gray(0.92f) : gray(0.55f), DWRITE_TEXT_ALIGNMENT_TRAILING);
    }

    // Plot area: horizontal gridlines + right-aligned Y-axis ticks + right-aligned growing bar chart.
    const float axis_w = tv ? 38.0f : 32.0f;
    const float plot_left = left;
    const float plot_right = right - axis_w - 6.0f;
    const float plot_top = card.top + (tv ? 98.0f : 84.0f);
    const float plot_bottom = card.bottom - (tv ? 22.0f : 18.0f);
    const float plot_w = plot_right - plot_left;
    const float plot_h = plot_bottom - plot_top;
    if (plot_w <= 24.0f || plot_h <= 20.0f) return;

    const float ceil_mbps = telemetry.scaleCeilingMbps();
    const float mid_y = std::round(plot_top + plot_h * 0.5f) + 0.5f;
    const float top_y = std::round(plot_top) + 0.5f;
    const float bot_y = std::round(plot_bottom) + 0.5f;

    line(plot_left, top_y, plot_right, top_y, gray(1, 0.06f), 1.0f);
    if (!telemetry.samples.empty()) line(plot_left, mid_y, plot_right, mid_y, gray(1, 0.06f), 1.0f);
    line(plot_left, bot_y, plot_right, bot_y, gray(1, 0.11f), 1.0f);

    const auto top_tick = formatAxisTick(ceil_mbps, comma);
    const auto mid_tick = formatAxisTick(ceil_mbps * 0.5f, comma);
    textLine(top_tick, plot_right + 4.0f, top_y, axis_w, axis_font, gray(1, 0.36f), DWRITE_TEXT_ALIGNMENT_TRAILING);
    if (!telemetry.samples.empty()) textLine(mid_tick, plot_right + 4.0f, mid_y, axis_w, axis_font, gray(1, 0.36f), DWRITE_TEXT_ALIGNMENT_TRAILING);

    if (telemetry.samples.empty()) {
        textLine(tr(L"Wykres pojawi się podczas pobierania"), plot_left, (plot_top + plot_bottom) * 0.5f, plot_w,
                 label_font, gray(1, 0.30f), DWRITE_TEXT_ALIGNMENT_CENTER);
        return;
    }

    const size_t slots = downloads_ui::Telemetry::sample_count;
    const size_t n = std::min(telemetry.samples.size(), slots);
    const float gap = tv ? 4.0f : 3.0f;
    const float slot_w = std::max(2.0f, (plot_w - gap * static_cast<float>(slots - 1)) / static_cast<float>(slots));
    const auto accent = uiAccent();
    const auto white = gray(1.0f);

    target_->PushAxisAlignedClip(D2D1::RectF(plot_left, plot_top, plot_right + 1.0f, plot_bottom), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    for (size_t k = 0; k < n; ++k) {
        const float mbps = telemetry.samples[telemetry.samples.size() - n + k];
        if (mbps <= 0.001f) continue;
        const size_t slot = (slots - n) + k;
        const float x0 = plot_left + static_cast<float>(slot) * (slot_w + gap);
        const float x1 = std::min(plot_right, x0 + slot_w);
        const float norm = std::clamp(mbps / ceil_mbps, 0.0f, 1.0f);
        const float h = std::max(3.0f, norm * plot_h);
        const float y0 = plot_bottom - h;
        const float age = n > 1 ? static_cast<float>(k) / static_cast<float>(n - 1) : 1.0f;
        const float alpha = 0.34f + 0.60f * age;
        const float lift = 0.24f * age * age;
        brush(blendColor(accent, white, lift, alpha));
        const float bar_r = std::min(3.5f, (x1 - x0) * 0.35f);
        // Extend slightly below plot_bottom (clipped at plot_bottom) so only the top corners are rounded.
        target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x0, y0, x1, plot_bottom + bar_r), bar_r, bar_r), solid_.Get());
    }
    target_->PopAxisAlignedClip();
}

void Renderer::drawDownloadStorageCard(D2D1_RECT_F card, const downloads_ui::State& state, bool tv) {
    const bool comma = useCommaDecimal();
    const float radius = tv ? 18.0f : 12.0f;
    const float pad = tv ? 24.0f : 20.0f;
    downloadCardSurface(card, radius, tv);

    auto* label_font = tv ? friend_status_font_.Get() : desktop_small_font_.Get();
    auto* strong_font = tv ? settings_body_font_.Get() : desktop_strong_font_.Get();

    const float left = card.left + pad, right = card.right - pad;
    const float header_y = card.top + (tv ? 26.0f : 22.0f);
    textLine(tr(L"Miejsce na dysku"), left, header_y, 200.0f, label_font, palette::muted());

    // Compact legend: ● Zajęte  ● W kolejce
    const std::wstring queued_lbl = tr(L"W kolejce");
    const std::wstring used_lbl = tr(L"Zajęte");
    const float queued_w = std::ceil(textAdvance(queued_lbl, label_font));
    const float used_w = std::ceil(textAdvance(used_lbl, label_font));
    const float dot_r = tv ? 3.5f : 3.0f;
    const float q_text_x = right - queued_w;
    const float q_dot_x = q_text_x - 7.0f - dot_r;
    const float u_text_x = q_dot_x - 14.0f - used_w;
    const float u_dot_x = u_text_x - 7.0f - dot_r;
    if (u_dot_x > left + 130.0f) {
        brush(gray(1, 0.36f));
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(u_dot_x, header_y), dot_r, dot_r), solid_.Get());
        textLine(used_lbl, u_text_x, header_y, used_w + 2.0f, label_font, palette::muted());
        brush(uiAccent());
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(q_dot_x, header_y), dot_r, dot_r), solid_.Get());
        textLine(queued_lbl, q_text_x, header_y, queued_w + 2.0f, label_font, palette::muted());
    }

    std::vector<downloads_ui::StorageSummary> drives;
    if (!state.storage_drives.empty()) {
        for (const auto& d : state.storage_drives) if (d.valid()) drives.push_back(d);
    } else if (state.storage.valid()) {
        drives.push_back(state.storage);
    }
    if (drives.empty()) {
        textLine(tr(L"Brak danych o dysku"), left, (card.top + card.bottom) * 0.5f, right - left, label_font, gray(1, 0.36f));
        return;
    }

    const auto drawBar = [&](const downloads_ui::StorageSummary& d, float bar_top, float bar_h) {
        const float bar_bottom = bar_top + bar_h;
        const float bar_r = bar_h * 0.5f;
        const float bar_w = right - left;
        brush(gray(1, 0.08f));
        target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(left, bar_top, right, bar_bottom), bar_r, bar_r), solid_.Get());
        const float used_w_px = bar_w * d.usedShare();
        float queued_w_px = bar_w * d.queuedShare();
        if (d.queued > 0 && queued_w_px < 5.0f) queued_w_px = std::min(5.0f, std::max(0.0f, bar_w - used_w_px));
        if (used_w_px > 0.5f) {
            brush(gray(1, 0.30f));
            target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(left, bar_top, left + used_w_px, bar_bottom), bar_r, bar_r), solid_.Get());
            if (queued_w_px > 0.5f && used_w_px > bar_r)
                target_->FillRectangle(D2D1::RectF(left + used_w_px - bar_r, bar_top, left + used_w_px, bar_bottom), solid_.Get());
        }
        if (queued_w_px > 0.5f) {
            const float q0 = std::min(right - queued_w_px, left + used_w_px);
            const float q1 = std::min(right, q0 + queued_w_px);
            brush(uiAccent());
            if (used_w_px > 0.5f && q1 - q0 > bar_r) {
                target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(q0, bar_top, q1, bar_bottom), bar_r, bar_r), solid_.Get());
                target_->FillRectangle(D2D1::RectF(q0, bar_top, q0 + bar_r, bar_bottom), solid_.Get());
            } else if (used_w_px > 0.5f) {
                target_->FillRectangle(D2D1::RectF(q0, bar_top, q1, bar_bottom), solid_.Get());
            } else {
                target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(q0, bar_top, q1, bar_bottom), bar_r, bar_r), solid_.Get());
            }
        }
    };

    if (drives.size() == 1) {
        const auto& storage = drives.front();
        const float mid_y = card.top + (card.bottom - card.top) * 0.44f;
        std::wstring drive_title = storage.label.empty() ? storage.root : (storage.label + L"  (" + storage.root + L")");
        const std::wstring free_text = downloads_ui::formatStorageSize(storage.free, comma) + L" / " +
            downloads_ui::formatStorageSize(storage.capacity, comma) + L" " + tr(L"wolne");
        const float free_w = std::ceil(textAdvance(free_text, label_font)) + 4.0f;
        textLine(drive_title, left, mid_y, std::max(40.0f, right - left - free_w - 12.0f), strong_font, gray(0.95f));
        textLine(free_text, right - free_w, mid_y, free_w, label_font, gray(0.84f), DWRITE_TEXT_ALIGNMENT_TRAILING);
        drawBar(storage, mid_y + (tv ? 22.0f : 18.0f), tv ? 11.0f : 9.0f);

        const float foot_y = card.bottom - (tv ? 24.0f : 20.0f);
        const std::wstring left_foot = storage.queued > 0
            ? downloads_ui::formatStorageSize(storage.queued, comma) + L" " + tr(L"w kolejce")
            : tr(L"Brak danych w kolejce");
        const std::wstring right_foot = std::to_wstring(storage.freePercentAfter()) + L"% " +
            (storage.queued > 0 ? tr(L"wolne po pobraniu") : tr(L"wolne"));
        const float rf_w = std::ceil(textAdvance(right_foot, label_font)) + 4.0f;
        textLine(left_foot, left, foot_y, std::max(40.0f, right - left - rf_w - 12.0f), label_font, palette::muted());
        textLine(right_foot, right - rf_w, foot_y, rf_w, label_font, gray(0.84f), DWRITE_TEXT_ALIGNMENT_TRAILING);
        return;
    }

    // Multiple library drives: show compact bars for up to 3 drives (active download drive first).
    const size_t shown = std::min<size_t>(drives.size(), 3);
    const float body_top = header_y + (tv ? 32.0f : 28.0f);
    const float foot_y = card.bottom - (tv ? 22.0f : 18.0f);
    const float avail_h = std::max(60.0f, foot_y - (tv ? 22.0f : 18.0f) - body_top);
    const float row_h = avail_h / static_cast<float>(shown);
    const float bar_h = tv ? 8.0f : 7.0f;
    uint64_t total_queued = 0;
    for (const auto& d : drives) total_queued += d.queued;

    for (size_t i = 0; i < shown; ++i) {
        const auto& d = drives[i];
        const float ry = body_top + static_cast<float>(i) * row_h + row_h * 0.28f;
        std::wstring title = d.label.empty() ? d.root : (d.label + L" (" + d.root + L")");
        const std::wstring free_text = downloads_ui::formatStorageSize(d.free, comma) + L" " + tr(L"wolne") +
            L" · " + std::to_wstring(d.freePercentAfter()) + L"%";
        const float fw = std::ceil(textAdvance(free_text, label_font)) + 4.0f;
        textLine(title, left, ry, std::max(40.0f, right - left - fw - 10.0f), label_font, i == 0 && d.queued > 0 ? gray(0.97f) : gray(0.90f));
        textLine(free_text, right - fw, ry, fw, label_font, gray(0.78f), DWRITE_TEXT_ALIGNMENT_TRAILING);
        drawBar(d, ry + (tv ? 16.0f : 14.0f), bar_h);
    }

    const std::wstring left_foot = total_queued > 0
        ? downloads_ui::formatStorageSize(total_queued, comma) + L" " + tr(L"w kolejce")
        : tr(L"Brak danych w kolejce");
    const std::wstring right_foot = drives.size() > shown
        ? L"+" + std::to_wstring(drives.size() - shown) + L" " + tr(L"więcej")
        : (std::to_wstring(drives.size()) + L" " + tr(L"dyski"));
    const float rf_w = std::ceil(textAdvance(right_foot, label_font)) + 4.0f;
    textLine(left_foot, left, foot_y, std::max(40.0f, right - left - rf_w - 12.0f), label_font, palette::muted());
    textLine(right_foot, right - rf_w, foot_y, rf_w, label_font, gray(0.72f), DWRITE_TEXT_ALIGNMENT_TRAILING);
}

void Renderer::drawDownloadProgressBar(float left, float right, float cy, float height, std::optional<float> fraction, bool moving, int row_index, float alpha) {
    if (right <= left + 1.0f || alpha <= 0.004f) return;
    const float half = height * 0.5f;
    const float bar_top = cy - half, bar_bottom = cy + half;
    brush(gray(1, 0.075f * alpha));
    target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(left, bar_top, right, bar_bottom), half, half), solid_.Get());

    float begin = left, end = left;
    if (fraction) {
        end = left + (right - left) * std::clamp(*fraction, 0.0f, 1.0f);
    } else if (moving) {
        const float span = (right - left) * 0.22f;
        const float phase = std::fmod(elapsed_ * 0.55f + static_cast<float>(row_index) * 0.19f, 1.0f);
        const float x0 = left + (right - left + span) * phase - span;
        begin = std::max(left, x0);
        end = std::min(right, x0 + span);
    }
    if (end <= begin + 0.5f) return;

    const auto accent = uiAccent();
    const auto white = gray(1.0f);
    const auto fill_rect = D2D1::RoundedRect(D2D1::RectF(begin, bar_top, end, bar_bottom), half, half);
    // Translucent base fill so the PS5-style sweep reads clearly as a richer bar-on-bar.
    if (moving) brush(D2D1::ColorF(accent.r, accent.g, accent.b, 0.34f * alpha));
    else brush(fraction && *fraction >= 0.999f ? D2D1::ColorF(accent.r, accent.g, accent.b, 0.78f * alpha) : gray(0.62f, 0.36f * alpha));
    target_->FillRoundedRectangle(fill_rect, solid_.Get());

    if (!moving) return;

    // Fast, even PS5-style sweep: a stronger accent bar-on-bar with a crisp white sheen travelling left to right.
    const float span = end - begin;
#ifdef LAUNCHME_UI_TEST
    const float cycle = 0.65f;
#else
    const float cycle = std::fmod(elapsed_ * 1.15f + static_cast<float>(row_index) * 0.21f, 1.35f);
    ui_animating_ = true;
#endif
    const float t = std::clamp(cycle, 0.0f, 1.0f);
    const float fade_in = std::clamp(t / 0.06f, 0.0f, 1.0f);
    const float fade_out = t <= 0.80f ? 1.0f : 1.0f - std::clamp((t - 0.80f) / 0.20f, 0.0f, 1.0f);
    const float env = fade_in * fade_out * alpha;
    if (span > 6.0f && env > 0.004f) {
        const float sweep_end = begin + span * t;
        if (sweep_end > begin + 1.0f) {
            const auto sweep_rr = D2D1::RoundedRect(D2D1::RectF(begin, bar_top, sweep_end, bar_bottom), half, half);
            Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> stops;
            Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> fill_sweep;
            const D2D1_GRADIENT_STOP s[] = {
                {0.00f, D2D1::ColorF(accent.r, accent.g, accent.b, 0.10f * env)},
                {0.52f, D2D1::ColorF(accent.r, accent.g, accent.b, 0.76f * env)},
                {0.84f, blendColor(accent, white, 0.55f, 0.94f * env)},
                {1.00f, blendColor(accent, white, 0.96f, 1.00f * env)}
            };
            if (SUCCEEDED(target_->CreateGradientStopCollection(s, 4, stops.GetAddressOf())) &&
                SUCCEEDED(target_->CreateLinearGradientBrush(
                    D2D1::LinearGradientBrushProperties(D2D1::Point2F(begin, cy), D2D1::Point2F(sweep_end, cy)),
                    stops.Get(), fill_sweep.GetAddressOf()))) {
                target_->FillRoundedRectangle(sweep_rr, fill_sweep.Get());
            }
            // Crisp white glint band riding the leading edge, clipped strictly inside the filled bar.
            const float glint_w = std::min(span * 0.28f, 44.0f);
            Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> gstops;
            Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> glint;
            const D2D1_GRADIENT_STOP gs[] = {
                {0.0f, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.0f)},
                {0.78f, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.65f * env)},
                {1.0f, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.0f)}
            };
            if (SUCCEEDED(target_->CreateGradientStopCollection(gs, 3, gstops.GetAddressOf())) &&
                SUCCEEDED(target_->CreateLinearGradientBrush(
                    D2D1::LinearGradientBrushProperties(D2D1::Point2F(sweep_end - glint_w, cy), D2D1::Point2F(sweep_end + 4.0f, cy)),
                    gstops.Get(), glint.GetAddressOf()))) {
                target_->FillRoundedRectangle(fill_rect, glint.Get());
            }
        }
    }
}

void Renderer::drawDownloads() {
    target_->Clear(D2D1::ColorF(0.022f, 0.024f, 0.030f));
    drawBackground();
    drawFrostedBackdrop(1);
    if (!context_->downloads) return;
    const auto& state = *context_->downloads;
    const bool comma = useCommaDecimal();
    const downloads_ui::Layout layout{viewport_.width, viewport_.height};
    const int count = static_cast<int>(std::min(state.rows.size(), cards_ ? cards_->size() : 0));
    const bool on_back = state.back || !count;
    int moving_count = 0;
    for (int i = 0; i < count; ++i) if (state.rows[static_cast<size_t>(i)].moving) ++moving_count;
    const int queued_count = count - moving_count;
    const auto glide = [&](settings_ui::Rect target) {
        if (!context_->downloads_glide) return box(target);
        const auto& g = *context_->downloads_glide;
        return D2D1::RectF(g.left, g.top, g.right, g.bottom);
    };
    // Back and the heading beside it.
    const auto back = layout.back();
    drawButtonGlass(box(back), 1, false);
    if (const float bh = smoothHover(0x7300u, context_->downloads_hover == -1 && !on_back); bh > 0.003f) {
        const float rad = (back.bottom - back.top) * 0.5f;
        const auto s = D2D1::RoundedRect(box(back), rad, rad);
        brush(gray(1, 0.09f * bh)); target_->FillRoundedRectangle(s, solid_.Get());
        brush(gray(1, 0.26f * bh)); target_->DrawRoundedRectangle(s, solid_.Get(), 1.25f);
    }
    if (on_back) drawButtonFocus(glide(back));
    drawBackArrow(box(back), buttonInk(on_back ? 1.0f : 0.0f));
    const float head_cy = (back.top + back.bottom) * 0.5f;
    textLine(tr(L"Pobierania"), back.right + 26, head_cy, 360.0f, settings_heading_font_.Get(), gray(0.96f));
    // Status pill aligned to the right of the header.
    {
        std::wstring status_text;
        if (moving_count > 0) status_text = std::wstring(tr(L"Pobieranie")) + L"  ·  " + downloads_ui::formatSpeed(state.telemetry.current_bps, comma);
        else if (queued_count > 0) status_text = std::wstring(tr(L"W kolejce: ")) + std::to_wstring(queued_count);
        else status_text = tr(L"Brak aktywnych pobrań");
        const float sw = std::ceil(textAdvance(status_text, settings_body_font_.Get())) + 4.0f;
        const float tx = layout.right() - sw;
        brush(moving_count > 0 ? uiAccent() : gray(0.50f));
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(tx - 12.0f, head_cy), 4.0f, 4.0f), solid_.Get());
        textLine(status_text, tx, head_cy, sw, settings_body_font_.Get(), moving_count > 0 ? gray(0.92f) : palette::muted(),
                 DWRITE_TEXT_ALIGNMENT_TRAILING);
    }

    // Dashboard cards: live transfer-rate bar chart (left) + storage breakdown (right).
    drawDownloadSpeedCard(box(layout.chartCard()), state.telemetry, moving_count > 0, true);
    drawDownloadStorageCard(box(layout.storageCard()), state, true);

    if (!count) {
        // Nothing downloading: a sad little cloud and one line, centred in the space under the dashboard.
        const float cx = viewport_.width * 0.5f, cy = (layout.top + layout.bottom()) * 0.5f - 22;
        const float scale = 3.6f;
        D2D1_MATRIX_3X2_F outer{};
        target_->GetTransform(&outer);
        target_->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale, D2D1::Point2F(cx, cy)) * outer);
        drawCloudGlyph(cx, cy, gray(0.34f), std::nullopt);
        const auto face = gray(0.10f);
        brush(face);
        for (const float dx : {-4.0f, 3.0f}) target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx + dx, cy - 3.2f), 1.0f, 1.0f), solid_.Get());
        const D2D1_POINT_2F frown[] = {{cx - 3.5f, cy + 3.4f}, {cx - 2.2f, cy + 2.1f}, {cx - 0.5f, cy + 1.7f}, {cx + 1.2f, cy + 2.1f}, {cx + 2.5f, cy + 3.4f}};
        for (size_t i = 0; i + 1 < std::size(frown); ++i) line(frown[i].x, frown[i].y, frown[i + 1].x, frown[i + 1].y, face, 0.9f);
        target_->SetTransform(outer);
        const float text_width = std::min(layout.right() - layout.left, 720.0f);
        textLine(tr(L"Nic się nie pobiera."), cx - text_width * 0.5f, cy + 66, text_width, category_font_.Get(), gray(0.72f), DWRITE_TEXT_ALIGNMENT_CENTER);
        return;
    }

    // Section header above the queue rows.
    textLine(tr(L"KOLEJKA POBIERANIA"), layout.left + 2.0f, layout.section_top + 6.0f, 360.0f, friend_section_font_.Get(), palette::muted());
    {
        std::wstring summary = std::wstring(tr(L"Aktywne: ")) + std::to_wstring(moving_count);
        if (queued_count > 0) summary += L"  ·  " + std::wstring(tr(L"W kolejce: ")) + std::to_wstring(queued_count);
        const float sw = std::ceil(textAdvance(summary, friend_status_font_.Get())) + 4.0f;
        textLine(summary, layout.right() - sw, layout.section_top + 6.0f, sw, friend_status_font_.Get(), palette::muted(), DWRITE_TEXT_ALIGNMENT_TRAILING);
    }

    const float scroll = context_->downloads_scroll_glide.value_or(state.scroll);
    target_->PushAxisAlignedClip(D2D1::RectF(layout.left - 4, layout.top - 4, layout.right() + 4, layout.bottom()), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    // The focused row: a lighter card gliding between the rows (and in from Back).
    if (!on_back) {
        const auto r = glide(layout.row(static_cast<int>(selected_), scroll));
        brush(gray(1, 0.10f));
        target_->FillRoundedRectangle(D2D1::RoundedRect(r, 18, 18), solid_.Get());
    }
    float cur_y = layout.top - scroll;
    for (int i = 0; i < count; ++i) {
        const auto& row = state.rows[static_cast<size_t>(i)];
        const float vis = row.exitAlpha();
        const settings_ui::Rect r{layout.left, cur_y, layout.right(), cur_y + layout.row_height};
        cur_y += layout.step * vis;
        if (vis <= 0.005f || r.bottom < layout.top - 4 || r.top > layout.bottom()) continue;
        const auto& game = (*cards_)[static_cast<size_t>(i)].game;
        const bool is_sel = !on_back && static_cast<int>(selected_) == i && !row.finishing;
        const float hv = smoothHover(0x7301u + static_cast<uint32_t>(i), context_->downloads_hover == i && !is_sel && !row.finishing);
        const bool collapsing = row.finishing && vis < 0.999f;
        if (collapsing) {
            target_->PushAxisAlignedClip(D2D1::RectF(r.left, r.top, r.right, r.top + layout.row_height * vis), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        }
        brush(gray(1, (0.04f + 0.045f * hv) * vis));
        target_->FillRoundedRectangle(D2D1::RoundedRect(box(r), 18, 18), solid_.Get());
        if (hv > 0.003f) {
            brush(gray(1, 0.22f * hv * vis));
            target_->DrawRoundedRectangle(D2D1::RoundedRect(box(r), 18, 18), solid_.Get(), 1.25f);
        }
        // The cover.
        const float size = r.bottom - r.top - 28;
        const auto cover = D2D1::RectF(r.left + 14, r.top + 14, r.left + 14 + size, r.top + 14 + size);
        if (const auto shape = tileShape(cover, tile_shape_)) {
            brush(D2D1::ColorF(0.13f, 0.17f, 0.2f, vis));
            target_->FillGeometry(shape.Get(), solid_.Get());
            if (static_cast<size_t>(i) < covers_.size()) fillImage(covers_[i], cover, 12, reveal(covers_[i]) * vis, false, shape.Get());
        }
        const float text_left = cover.right + 24, right = r.right - 28;
        // Name and the share done on the first line; store, state, bytes, speed and ETA on the second.
        const std::wstring percent = row.fraction ? std::to_wstring(static_cast<int>(std::lround(*row.fraction * 100))) + L"%" : L"";
        const float percent_width = percent.empty() ? 0 : std::ceil(textAdvance(percent, category_font_.Get())) + 4;
        textLine(game.name, text_left, r.top + 32, right - text_left - percent_width - 24, category_font_.Get(), gray(0.97f, vis));
        if (!percent.empty()) textLine(percent, right - percent_width, r.top + 32, percent_width, category_font_.Get(),
                                       row.moving || row.finishing ? gray(0.97f, vis) : gray(0.62f, vis), DWRITE_TEXT_ALIGNMENT_TRAILING);
        const std::wstring metrics = rowMetricsLine(row, comma);
        const float metrics_width = metrics.empty() ? 0 : std::ceil(textAdvance(metrics, settings_body_font_.Get())) + 4;
        textLine(row.store + L"  ·  " + row.status, text_left, r.top + 68, right - text_left - metrics_width - 24, settings_body_font_.Get(),
                 row.finishing ? uiAccent(vis) : palette::muted(vis));
        if (!metrics.empty()) textLine(metrics, right - metrics_width, r.top + 68, metrics_width, settings_body_font_.Get(), palette::muted(vis),
                                       DWRITE_TEXT_ALIGNMENT_TRAILING);
        if (!row.destination.empty()) textLine(row.destination, text_left, r.top + 98, right - text_left - 44,
                                               friend_status_font_.Get(), palette::muted(vis));
        if (is_sel) {
            const float dot_y = r.top + 98, dot_x = right - 18;
            brush(gray(0.88f, 0.85f * vis));
            for (int d = -1; d <= 1; ++d) target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(dot_x + d * 7.0f, dot_y), 2.3f, 2.3f), solid_.Get());
        }
        // The bar: PS5-style translucent bar with sweeping accent + white glow.
        const std::optional<float> bar_share = row.fraction ? std::optional<float>(state.bar(static_cast<size_t>(i), row)) : std::nullopt;
        drawDownloadProgressBar(text_left, right, r.bottom - 22.0f, 7.0f, bar_share, row.moving, i, vis);
        if (collapsing) target_->PopAxisAlignedClip();
    }
    target_->PopAxisAlignedClip();
}
