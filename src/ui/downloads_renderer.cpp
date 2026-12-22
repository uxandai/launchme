// Pobieranie i instalacja (src/app/downloads.cpp, geometry ui/downloads_view.hpp): the game that installs now
// as a tall row with its disc, steps, live transfer rate and buttons, then the queue and what was just
// installed. Tryb TV (drawDownloads) and the desktop page (drawDesktopDownloadsPage) share its parts.
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "downloads_view.hpp"
#include "install_card.hpp"

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <iterator>

namespace {
using palette::gray;
using render_detail::box;

bool useCommaDecimal() { return i18n::language() != i18n::Language::en; }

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

// Over the rows under the tall one: what they are.
std::wstring Renderer::downloadsHeading(const downloads_ui::State& state) {
    bool waiting = false, done = false;
    for (size_t i = 1; i < state.rows.size(); ++i) (state.rows[i].done ? done : waiting) = true;
    return waiting && done ? tr(L"Następne i ostatnio zainstalowane") : done ? tr(L"Ostatnio zainstalowane") : tr(L"Następne");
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

// The live rate over a bare bar chart: no card, no axes; the newest bar at the right is the brightest.
void Renderer::drawDownloadSpeed(D2D1_RECT_F area, const downloads_ui::Telemetry& telemetry, bool tv, float alpha) {
    const bool comma = useCommaDecimal();
    auto* small = tv ? friend_status_font_.Get() : desktop_small_font_.Get();
    auto* large = tv ? settings_heading_font_.Get() : desktop_heading_font_.Get();
    const float width = area.right - area.left;
    const auto rate = downloads_ui::formatSpeedValue(telemetry.current_bps, comma), unit = downloads_ui::formatSpeedUnit(telemetry.current_bps);
    const float unit_width = std::ceil(textAdvance(unit, small)) + 2, y = area.top + (tv ? 18.0f : 13.0f);
    textLine(unit, area.right - unit_width, y + (tv ? 6.0f : 4.0f), unit_width, small, palette::muted(alpha), DWRITE_TEXT_ALIGNMENT_TRAILING);
    textLine(rate, area.left, y, width - unit_width - 8, large, palette::text(alpha), DWRITE_TEXT_ALIGNMENT_TRAILING);
    const float foot = area.bottom - (tv ? 9.0f : 7.0f);
    textLine(std::wstring(tr(L"Średnia")) + L" " + downloads_ui::formatSpeed(telemetry.avg_bps, comma) + L"  ·  " + tr(L"Szczyt") + L" " + downloads_ui::formatSpeed(telemetry.peak_bps, comma),
             area.left, foot, width, small, palette::muted(alpha), DWRITE_TEXT_ALIGNMENT_TRAILING);

    const float top = area.top + (tv ? 52.0f : 36.0f), bottom = foot - (tv ? 20.0f : 15.0f), height = bottom - top;
    const size_t slots = downloads_ui::Telemetry::sample_count, count = std::min(telemetry.samples.size(), slots);
    if (height < 16 || !count) return;
    const float ceiling = telemetry.scaleCeilingMbps(), gap = tv ? 3.5f : 2.5f;
    const float bar = std::max(1.5f, (width - gap * static_cast<float>(slots - 1)) / static_cast<float>(slots));
    const auto accent = uiAccent();
    for (size_t k = 0; k < slots; ++k) {
        const float x = area.left + static_cast<float>(k) * (bar + gap);
        const float mbps = k + count >= slots ? telemetry.samples[telemetry.samples.size() - count + (k + count - slots)] : 0.0f;
        const float age = static_cast<float>(k) / static_cast<float>(slots - 1);
        const float h = std::max(bar, std::clamp(mbps / ceiling, 0.0f, 1.0f) * height); // A dot where nothing came yet.
        brush(mbps > 0.001f ? blendColor(accent, gray(1.0f), 0.22f * age * age, (0.22f + 0.78f * age) * alpha) : gray(1, 0.10f * alpha));
        target_->FillRoundedRectangle(corners::rect(D2D1::RectF(x, bottom - h, x + bar, bottom), bar * 0.5f, bar * 0.5f), solid_.Get());
    }
}

// The drive the games go to, in one line: its name, what is free, and a hair-thin bar with the share the
// queue will take. Red only when the queue does not fit.
float Renderer::drawDownloadStorage(float right, float cy, const downloads_ui::State& state, bool tv) {
    const auto& drive = state.storage;
    if (!drive.valid()) return right;
    const bool comma = useCommaDecimal(), short_of = drive.queued > drive.free;
    auto* font = tv ? friend_status_font_.Get() : desktop_small_font_.Get();
    std::wstring name = drive.label.empty() ? drive.root : drive.label;
    if (name.size() > 24) name = name.substr(0, 23) + L"…";
    const auto text = name + L"  ·  " + (short_of ? std::wstring(tr(L"Brakuje")) + L" " + downloads_ui::formatStorageSize(drive.queued - drive.free, comma)
                                                  : downloads_ui::formatStorageSize(drive.free, comma) + L" " + tr(L"wolne"));
    const float width = std::max(tv ? 260.0f : 190.0f, std::ceil(textAdvance(text, font)) + 2), left = right - width;
    textLine(text, left, cy - (tv ? 8.0f : 6.0f), width, font, short_of ? palette::danger() : palette::muted(), DWRITE_TEXT_ALIGNMENT_TRAILING);
    const float y = cy + (tv ? 9.0f : 8.0f), h = 3;
    // The disc as one thin line: all of it, what is taken, what the queue will take.
    const auto part = [&](float from, float to, D2D1_COLOR_F ink) {
        brush(ink);
        target_->FillRoundedRectangle(corners::rect(D2D1::RectF(left + width * from, y, left + width * to, y + h), h * 0.5f, h * 0.5f), solid_.Get());
    };
    const float used = drive.usedShare(), queued = drive.queued ? std::max(drive.queuedShare(), 0.012f) : 0.0f;
    part(0, 1, gray(1, 0.12f));
    part(0, used, gray(1, 0.42f));
    if (queued > 0) part(std::min(used, 1 - queued), std::min(1.0f, used + queued), short_of ? palette::dangerStrong() : uiAccent());
    return left;
}

// A row's buttons (downloads_ui::buttonRect): Tryb TV's pills or the window's buttons.
void Renderer::drawDownloadButtons(const downloads_ui::Row& row, D2D1_RECT_F box, bool hero, bool tv, int focused, int hovered, uint64_t key, float alpha) {
    const settings_ui::Rect place{box.left, box.top, box.right, box.bottom};
    for (int i = 0; i < static_cast<int>(row.buttons.size()); ++i) {
        const auto& button = row.buttons[static_cast<size_t>(i)];
        const auto r = downloads_ui::buttonRect(row, i, place, hero, tv);
        const float cy = (r.top + r.bottom) * 0.5f;
        if (!tv) {
            desktopButton(r, button.primary ? 2 : 1, smoothHover(key + static_cast<uint64_t>(i), hovered == i), false, true, 0, button.danger ? std::wstring{} : button.label);
            if (button.danger) textLine(button.label, r.left + 6, cy, r.right - r.left - 12, desktop_button_font_.Get(), palette::danger(alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
            if (focused == i) desktopFocusRing(r, 8);
            continue;
        }
        const D2D1_RECT_F shape = D2D1::RectF(r.left, r.top, r.right, r.bottom);
        auto ink = drawButton(shape, focused == i ? 1.0f : 0.0f, alpha, false, hovered == i);
        if (button.danger && focused != i) ink = palette::danger(alpha);
        textLine(button.label, r.left + 14, cy, r.right - r.left - 28, hero ? action_font_.Get() : settings_body_font_.Get(), ink, DWRITE_TEXT_ALIGNMENT_CENTER);
    }
}

// The tall row: the disc in its ring, what happens to the game step by step, and the live rate at the right.
void Renderer::drawDownloadHero(const downloads_ui::State& state, size_t index, D2D1_RECT_F area, bool tv, bool focused, float alpha) {
    const auto& row = state.rows[index];
    const downloads_ui::Hero hero{{area.left, area.top, area.right, area.bottom}, tv};
    const bool comma = useCommaDecimal(), done = row.done || row.finishing, samples = row.moving && state.telemetry.samples.size() > 1;
    const float corner = tv ? 22.0f : 12.0f;
    if (tv) {
        brush(flipped() ? cardFill(alpha) : gray(1, 0.05f * alpha)); target_->FillRoundedRectangle(corners::rect(area, corner, corner), solid_.Get());
        brush(gray(1, 0.10f * alpha)); target_->DrawRoundedRectangle(corners::rect(area, corner, corner), solid_.Get(), 1);
    } else desktopCard({area.left, area.top, area.right, area.bottom}, corner, 0, 0.55f * alpha);
    const std::optional<float> share = row.fraction ? std::optional<float>(state.bar(index, row)) : std::nullopt;
    const auto name = cards_ && index < cards_->size() ? (*cards_)[index].game.name : row.store;
    recomps_ui::Medal medal{cards_ && index < cards_->size() ? gameKey((*cards_)[index].game) : std::string{}, recomps_ui::Medium::disc, row.tone, true, true, row.moving, done, false,
                            share ? *share : row.moving ? -2.0f : -1.0f, {}};
    target_->PushAxisAlignedClip(area, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE); // Its light stays on the card.
    drawInstallMedal(medal, hero.centre(), (area.top + area.bottom) * 0.5f, hero.radius(), download_motion_, index < covers_.size() && covers_[index].bitmap ? &covers_[index] : nullptr, alpha,
                     index < discs_.size() && discs_[index].bitmap ? &discs_[index] : nullptr);
    target_->PopAxisAlignedClip();

    const float x = hero.textLeft(), right = hero.textRight(samples), width = right - x;
    auto* small = tv ? settings_body_font_.Get() : desktop_small_font_.Get();
    auto* title = tv ? settings_heading_font_.Get() : desktop_heading_font_.Get();
    auto* strong = tv ? category_font_.Get() : desktop_title_font_.Get();
    float y = area.top + (tv ? 42.0f : 30.0f);
    textLine(row.store + (row.status.empty() ? L"" : L"  ·  " + row.status), x, y, width, small, done ? palette::good(alpha) : palette::muted(alpha));
    y += tv ? 40.0f : 28.0f;
    fadingLine(name, x, y, width, title, palette::text(alpha), focused);
    y += tv ? 52.0f : 38.0f;
    if (row.step >= 0 || row.finishing) { drawInstallSteps(install_card::steps(row.finishing ? 4 : row.step), x, right, y, tv, alpha); y += tv ? 66.0f : 50.0f; }
    else if (!row.destination.empty()) { fadingLine(row.destination, x, y, width, small, palette::muted(alpha), false); y += tv ? 40.0f : 30.0f; }
    if (!done && (row.moving || share)) {
        drawDownloadProgressBar(x, right, y, tv ? 9.0f : 6.0f, share, row.moving, static_cast<int>(index), alpha);
        y += tv ? 30.0f : 22.0f;
        const auto percent = share ? std::to_wstring(static_cast<int>(std::floor(*share * 100 + 0.001f))) + L"%" : std::wstring{};
        const float taken = percent.empty() ? 0 : std::ceil(textAdvance(percent, strong)) + (tv ? 18.0f : 12.0f);
        if (!percent.empty()) textLine(percent, x, y, taken, strong, palette::text(alpha));
        auto shown = row;
        if (hero.chart(samples)) shown.speed_bps = 0; // The chart says it.
        textLine(rowMetricsLine(shown, comma), x + taken, y, width - taken, small, palette::muted(alpha));
    }
    if (hero.chart(samples)) { const auto c = hero.chartBox(); drawDownloadSpeed(D2D1::RectF(c.left, c.top, c.right, c.bottom), state.telemetry, tv, alpha); }
}

void Renderer::drawDownloadProgressBar(float left, float right, float cy, float height, std::optional<float> fraction, bool moving, int row_index, float alpha) {
    if (right <= left + 1.0f || alpha <= 0.004f) return;
    const float half = height * 0.5f;
    const float bar_top = cy - half, bar_bottom = cy + half;
    brush(gray(1, 0.075f * alpha));
    target_->FillRoundedRectangle(corners::rect(D2D1::RectF(left, bar_top, right, bar_bottom), half, half), solid_.Get());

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
    const auto fill_rect = corners::rect(D2D1::RectF(begin, bar_top, end, bar_bottom), half, half);
    // The fill itself says how far it is; the PS5-style sweep over it is only a light, never read as its end.
    if (moving) brush(D2D1::ColorF(accent.r, accent.g, accent.b, 0.66f * alpha));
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
            const auto sweep_rr = corners::rect(D2D1::RectF(begin, bar_top, sweep_end, bar_bottom), half, half);
            Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> stops;
            Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> fill_sweep;
            const D2D1_GRADIENT_STOP s[] = {
                {0.00f, D2D1::ColorF(accent.r, accent.g, accent.b, 0.10f * env)},
                {0.52f, D2D1::ColorF(accent.r, accent.g, accent.b, 0.76f * env)},
                {0.84f, blendColor(accent, white, 0.55f, 0.94f * env)},
                {1.00f, blendColor(accent, white, 0.96f, 1.00f * env)}
            };
            if (SUCCEEDED(createStops(s, 4, stops.GetAddressOf())) &&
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
            if (SUCCEEDED(createStops(gs, 3, gstops.GetAddressOf())) &&
                SUCCEEDED(target_->CreateLinearGradientBrush(
                    D2D1::LinearGradientBrushProperties(D2D1::Point2F(sweep_end - glint_w, cy), D2D1::Point2F(sweep_end + 4.0f, cy)),
                    gstops.Get(), glint.GetAddressOf()))) {
                target_->FillRoundedRectangle(fill_rect, glint.Get());
            }
        }
    }
}

void Renderer::drawDownloads() {
    target_->Clear(shown(D2D1::ColorF(0.022f, 0.024f, 0.030f)));
    drawBackground();
    drawFrostedBackdrop(1);
    if (!context_->downloads) return;
    const auto& state = *context_->downloads;
    const bool comma = useCommaDecimal();
    const downloads_ui::Layout layout{viewport_.width, viewport_.height};
    const int count = static_cast<int>(std::min(state.rows.size(), cards_ ? cards_->size() : 0));
    const bool on_back = state.back || !count;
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
        const auto s = corners::rect(box(back), rad, rad);
        brush(gray(1, 0.09f * bh)); target_->FillRoundedRectangle(s, solid_.Get());
        brush(gray(1, 0.26f * bh)); target_->DrawRoundedRectangle(s, solid_.Get(), 1.25f);
    }
    if (on_back) drawButtonFocus(glide(back));
    drawBackArrow(box(back), buttonInk(on_back ? 1.0f : 0.0f));
    const float head_cy = (back.top + back.bottom) * 0.5f;
    const float storage_left = drawDownloadStorage(layout.right(), head_cy, state, true);
    textLine(tr(L"Pobieranie i instalacja"), back.right + 26, head_cy, storage_left - back.right - 60, settings_heading_font_.Get(), gray(0.96f));

    if (!count) { // Nothing under way: the tall row's place says so, with a sad little cloud.
        const auto area = box(layout.hero());
        const float cx = (area.left + area.right) * 0.5f, cy = (area.top + area.bottom) * 0.5f - 24;
        brush(gray(1, 0.05f)); // As in the desktop window: no panel under it.
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 44, 44), solid_.Get());
        desktopGlyph(desktop_ui::glyph::download, cx, cy, 32, gray(0.62f));
        textLine(tr(L"Nic się teraz nie pobiera"), area.left + 40, cy + 72, area.right - area.left - 80, category_font_.Get(), gray(0.80f), DWRITE_TEXT_ALIGNMENT_CENTER);
        textLine(tr(L"Instalacje ze sklepów pojawią się tutaj."), area.left + 40, cy + 106, area.right - area.left - 80, settings_body_font_.Get(), palette::muted(), DWRITE_TEXT_ALIGNMENT_CENTER);
        return;
    }
    {
        const auto& first = state.rows[0];
        const bool here = !on_back && selected_ == 0;
        const float vis = std::max(0.0f, first.exitAlpha());
        drawDownloadHero(state, 0, box(layout.hero()), true, here, vis);
        drawDownloadButtons(first, box(layout.hero()), true, true, here ? state.button : -1, context_->downloads_hover == 0 ? state.hover_button : -1, 0x7340u, vis);
    }
    if (count > 1) textLine(downloadsHeading(state), layout.left + 2.0f, layout.section_top + 8.0f, 700.0f, friend_section_font_.Get(), palette::muted());

    const float scroll = context_->downloads_scroll_glide.value_or(state.scroll);
    target_->PushAxisAlignedClip(D2D1::RectF(layout.left - 4, layout.top - 4, layout.right() + 4, layout.bottom()), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    // The focused row: a lighter card gliding between the rows (and in from Back).
    if (!on_back && selected_ > 0) {
        const auto r = glide(layout.row(static_cast<int>(selected_), scroll));
        brush(gray(1, 0.10f));
        target_->FillRoundedRectangle(corners::rect(r, 18, 18), solid_.Get());
    }
    float cur_y = layout.top - scroll;
    for (int i = 1; i < count; ++i) {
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
        if (flipped() && !is_sel) { brush(cardFill(vis)); target_->FillRoundedRectangle(corners::rect(box(r), 18, 18), solid_.Get()); }
        brush(gray(1, (flipped() ? 0.03f * hv : 0.04f + 0.045f * hv) * vis));
        target_->FillRoundedRectangle(corners::rect(box(r), 18, 18), solid_.Get());
        if (hv > 0.003f) {
            brush(gray(1, 0.22f * hv * vis));
            target_->DrawRoundedRectangle(corners::rect(box(r), 18, 18), solid_.Get(), 1.25f);
        }
        // The cover.
        const float size = r.bottom - r.top - 20;
        const auto cover = D2D1::RectF(r.left + 10, r.top + 10, r.left + 10 + size, r.top + 10 + size);
        if (const auto shape = tileShape(cover, tile_shape_)) {
            brush(flipped() ? gray(1, 0.10f * vis) : D2D1::ColorF(0.13f, 0.17f, 0.2f, vis));
            target_->FillGeometry(shape.Get(), solid_.Get());
            if (static_cast<size_t>(i) < covers_.size()) fillImage(covers_[i], cover, 12, reveal(covers_[i]) * vis, false, shape.Get());
        }
        // Its buttons while it is focused or under the pointer, else its share or its check mark.
        const bool acting = is_sel || context_->downloads_hover == i;
        float text_right = r.right - 28;
        if (acting && !row.buttons.empty()) {
            text_right = downloads_ui::buttonRect(row, 0, r, false, true).left - 24;
            drawDownloadButtons(row, box(r), false, true, is_sel ? state.button : -1, context_->downloads_hover == i ? state.hover_button : -1, 0x7350u + static_cast<uint64_t>(i) * 8, vis);
        } else if (row.done) {
            const float cx = r.right - 42, cy = (r.top + r.bottom) * 0.5f;
            draw(ui::Check{.x = cx, .y = cy, .radius = 13, .tone = ui::Tone::good, .alpha = vis});
            text_right = cx - 40;
        } else if (row.fraction) {
            const auto percent = std::to_wstring(static_cast<int>(std::floor(*row.fraction * 100 + 0.001f))) + L"%";
            const float w = std::ceil(textAdvance(percent, category_font_.Get())) + 4;
            textLine(percent, r.right - 28 - w, (r.top + r.bottom) * 0.5f, w, category_font_.Get(), row.moving || row.finishing ? gray(0.97f, vis) : gray(0.62f, vis), DWRITE_TEXT_ALIGNMENT_TRAILING);
            text_right -= w + 24;
        }
        const float text_left = cover.right + 22, text_width = text_right - text_left;
        const bool bar = row.moving && !row.finishing;
        fadingLine(game.name, text_left, r.top + (bar ? 27.0f : 34.0f), text_width, category_font_.Get(), gray(0.97f, vis), is_sel);
        const auto metrics = rowMetricsLine(row, comma);
        fadingLine(row.store + L"  ·  " + row.status + (metrics.empty() ? L"" : L"  ·  " + metrics), text_left, r.top + (bar ? 54.0f : 62.0f), text_width, settings_body_font_.Get(),
                   row.finishing ? palette::good(vis) : palette::muted(vis), false);
        if (bar) drawDownloadProgressBar(text_left, text_right, r.bottom - 17.0f, 5.0f, row.fraction ? std::optional<float>(state.bar(static_cast<size_t>(i), row)) : std::nullopt, true, i, vis);
        if (collapsing) target_->PopAxisAlignedClip();
    }
    target_->PopAxisAlignedClip();
}
