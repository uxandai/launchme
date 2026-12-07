// Glassy home layout renderer (src/app/glassy.cpp, geometry in src/ui/glassy_layout.hpp):
// - Far-left vertical Netflix-style glass icon rail (3 sections + floating right-side tooltip).
// - Left column: LB/RB category header + clean uniform game list (cover + title; optional meta).
// - Center column: fixed-size poster/cover showcase (identical frame across all games) + 2x2 metrics.
// - Right column: pure logo / trailer card (with refined typographic wordmark fallback) above a
//   Details-inspired platform + studio/year header, description, and centered action pills.
// - Bottom-left glass pill (aligned with bottom-right input hints): clock + miniature visualizer.
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "glassy_layout.hpp"
#include "../i18n/i18n.hpp"

#include <algorithm>
#include <cmath>

using Microsoft::WRL::ComPtr;
using namespace render_detail;

namespace {
using palette::gray;

D2D1_COLOR_F accentFromRgb(uint32_t rgb, float alpha = 1.0f) {
    return D2D1::ColorF(((rgb >> 16) & 255) / 255.0f, ((rgb >> 8) & 255) / 255.0f, (rgb & 255) / 255.0f, alpha);
}

D2D1_COLOR_F liftedAccent(D2D1_COLOR_F c, float alpha = 1.0f) {
    const float luma = 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b;
    if (luma < 0.50f) {
        const float t = std::clamp((0.50f - luma) / 0.50f, 0.0f, 1.0f) * 0.65f;
        c.r = std::lerp(c.r, 1.0f, t);
        c.g = std::lerp(c.g, 1.0f, t);
        c.b = std::lerp(c.b, 1.0f, t);
    }
    c.a = alpha;
    return c;
}

const wchar_t* shoulderCaptionText(HintDevice device, bool next, bool qe) {
    if (device == HintDevice::keyboard) return qe ? (next ? L"E" : L"Q") : (next ? L"PgDn" : L"PgUp");
    if (device == HintDevice::playstation) return next ? L"R1" : L"L1";
    if (device == HintDevice::nintendo) return next ? L"R" : L"L";
    return next ? L"RB" : L"LB";
}
} // namespace

void Renderer::drawGlassy() {
    if (!context_->glassy_view) return;
    const auto& g = *context_->glassy_view;
    const auto& cards = *cards_;
    const float width = viewport_.width, height = viewport_.height;

    // 1. Darkened full-screen backdrop (still hero / wallpaper; trailers play inside top-right card).
    drawBackground();
    {
        const float dim = std::clamp(0.24f + g.dim * 0.62f, 0.12f, 0.90f);
        brush(D2D1::ColorF(0.007f, 0.009f, 0.014f, dim));
        target_->FillRectangle(D2D1::RectF(0, 0, width, height), solid_.Get());
    }
    beginScreenForeground();

    // Accent colour: cover accent (or explicit cover_accent_ override), lifted for dark glass legibility.
    D2D1_COLOR_F accent = accentFromRgb(ui_accent_, 1.0f);
    if (cover_accent_) accent = accentFromRgb(cover_accent_, 1.0f);
    else if (selected_ < posters_.size() && posters_[selected_].loaded()) accent = posters_[selected_].accent;
    else if (selected_ < covers_.size() && covers_[selected_].loaded()) accent = covers_[selected_].accent;
    const D2D1_COLOR_F bright_accent = liftedAccent(accent, 1.0f);

    // Rich smoked frosted-glass tint that lets blurred hero colours glow through cleanly.
    D2D1_COLOR_F panel_tint = D2D1::ColorF(0.045f, 0.052f, 0.068f, 0.58f); // Dark smoked glass
    if (g.tint == 1) panel_tint = D2D1::ColorF(0.115f, 0.125f, 0.150f, 0.44f); // Neutral glass
    else if (g.tint == 2) {
        panel_tint = D2D1::ColorF(
            std::lerp(0.042f, accent.r * 0.34f, 0.55f),
            std::lerp(0.048f, accent.g * 0.34f, 0.55f),
            std::lerp(0.062f, accent.b * 0.34f, 0.55f),
            0.54f);
    }

    const auto rail_r = glassy_layout::railPanel(width, height);
    const auto left_r = glassy_layout::leftPanel(width, height);
    const auto center_r = glassy_layout::centerPanel(width, height);
    const auto rt_r = glassy_layout::rightTopPanel(width, height);
    const auto rb_r = glassy_layout::rightBottomPanel(width, height);

    const auto drawGlassBox = [&](const settings_ui::Rect& r) -> Glass {
        auto panel = glassPanel(D2D1::RoundedRect(box(r), glassy_layout::radius, glassy_layout::radius), 34.0f);
        glassFill(panel, panel_tint, 1.0f);
        if (!panel.frosted && panel.shape) {
            brush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.09f));
            target_->DrawGeometry(panel.shape.Get(), solid_.Get(), 1.0f);
        }
        return panel;
    };

    // Draw all 5 non-overlapping frosted-glass panels (rail + 4 cards), zero shadows underneath.
    drawGlassBox(rail_r);
    drawGlassBox(left_r);
    drawGlassBox(center_r);
    const auto rt_glass = drawGlassBox(rt_r);
    drawGlassBox(rb_r);

    // =========================================================================
    // LEFT COLUMN: LB/RB Category Header + Clean Uniform Game List
    // =========================================================================
    {
        // Enlarged centered collection header: [LB/PgUp]   (Centered Logo or Title)   [RB/PgDn]  Count
        const auto ch = glassy_layout::categoryHeader(width, height);
        const float ch_cy = (ch.top + ch.bottom) * 0.5f;
        const bool multi_cat = g.has_prev_category || g.has_next_category;

        float title_l = ch.left;
        if (multi_cat) {
            const wchar_t* prev_txt = shoulderCaptionText(context_->hint_device, false, context_->qe_categories);
            const float prev_w = std::max(32.0f, std::ceil(textAdvance(prev_txt, friend_section_font_.Get())) + 18.0f);
            drawShoulderHint(false, ch.left + prev_w, ch_cy, g.has_prev_category ? 0.92f : 0.28f);
            title_l = ch.left + prev_w + 10.0f;
        }
        const std::wstring count_str = std::to_wstring(g.category_count);
        const float count_w = std::max(28.0f, std::ceil(textAdvance(count_str, friend_status_font_.Get())) + 6.0f);
        textLine(count_str, ch.right - count_w, ch_cy, count_w, friend_status_font_.Get(), gray(0.55f), DWRITE_TEXT_ALIGNMENT_TRAILING);

        float title_r = ch.right - count_w - 8.0f;
        if (multi_cat) {
            const wchar_t* next_txt = shoulderCaptionText(context_->hint_device, true, context_->qe_categories);
            const float next_w = std::max(32.0f, std::ceil(textAdvance(next_txt, friend_section_font_.Get())) + 18.0f);
            const float rb_edge = ch.right - count_w - 10.0f - next_w;
            drawShoulderHint(true, rb_edge, ch_cy, g.has_next_category ? 0.92f : 0.28f);
            title_r = rb_edge - 10.0f;
        }
        const float center_w = std::max(60.0f, title_r - title_l);
        const float center_x = (title_l + title_r) * 0.5f;
        if (!g.category_logo.empty() && hasPlatformMark(g.category_logo)) {
            const float mw = platformMarkWidth(g.category_logo, 26.0f, center_w - 12.0f);
            drawPlatformMark(g.category_logo, center_x - mw * 0.5f, ch_cy, 26.0f, center_w - 12.0f, 0.96f, category_font_.Get());
        } else {
            textLine(g.category_title, title_l, ch_cy, center_w,
                     category_font_.Get(), gray(0.97f), DWRITE_TEXT_ALIGNMENT_CENTER);
        }

        line(left_r.left + 16.0f, left_r.top + 70.0f, left_r.right - 16.0f, left_r.top + 70.0f, D2D1::ColorF(1, 1, 1, 0.08f), 1.0f);

        const auto list = glassy_layout::listRect(width, height);
        if (scanning_ || cards.empty()) {
            textLine(scanning_ ? tr(L"Wczytywanie biblioteki…") : tr(L"Brak gier"),
                     list.left + 12.0f, list.top + 48.0f, list.right - list.left - 24.0f,
                     desktop_body_font_.Get(), gray(0.60f), DWRITE_TEXT_ALIGNMENT_CENTER);
        } else {
            target_->PushAxisAlignedClip(box(list), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

            const bool large = g.large_tiles;
            const float rh = glassy_layout::rowHeight(large);
            const float rs = glassy_layout::rowStep(large);
            const float ts = glassy_layout::thumbSize(large);

            // Clean gliding highlight pill (NO left accent bar!).
            const bool list_focused = g.top_focus < 0 && g.action_focus < 0;
            const float focus_idx = g.row_glide.value_or(static_cast<float>(selected_));
            const float sel_y = list.top + focus_idx * rs - g.scroll;
            const auto sel_rect = D2D1::RectF(list.left + 2.0f, sel_y, list.right - 10.0f, sel_y + rh);
            if (sel_rect.bottom >= list.top - 10.0f && sel_rect.top <= list.bottom + 10.0f) {
                const float strength = list_focused ? 1.0f : 0.46f;
                brush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.115f * strength));
                target_->FillRoundedRectangle(D2D1::RoundedRect(sel_rect, large ? 14.0f : 12.0f, large ? 14.0f : 12.0f), solid_.Get());
                brush(D2D1::ColorF(1.0f, 1.0f, 1.0f, list_focused ? 0.19f : 0.09f));
                target_->DrawRoundedRectangle(D2D1::RoundedRect(sel_rect, large ? 14.0f : 12.0f, large ? 14.0f : 12.0f), solid_.Get(), 1.0f);
            }

            const size_t first_row = g.scroll > rs ? static_cast<size_t>((g.scroll - rs) / rs) : 0;
            const size_t vis_count = static_cast<size_t>((list.bottom - list.top) / rs) + 3;
            const size_t end_row = std::min(cards.size(), first_row + vis_count);

            for (size_t i = first_row; i < end_row; ++i) {
                const auto rr = glassy_layout::rowRect(i, g.scroll, width, height, large);
                if (rr.bottom < list.top || rr.top > list.bottom) continue;
                const bool is_sel = i == selected_;
                const bool is_hov = static_cast<int>(i) == g.row_hover && !is_sel;
                if (is_hov) {
                    brush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.055f));
                    target_->FillRoundedRectangle(D2D1::RoundedRect(box(rr), large ? 14.0f : 12.0f, large ? 14.0f : 12.0f), solid_.Get());
                }

                const auto& game = cards[i].game;
                const float thumb_x = rr.left + 10.0f;
                const float thumb_y = rr.top + (rh - ts) * 0.5f;
                const auto thumb_r = D2D1::RectF(thumb_x, thumb_y, thumb_x + ts, thumb_y + ts);
                const float thumb_rad = large ? 10.0f : 8.0f;

                const bool special = !isGame(game);
                if (!special && i < covers_.size() && covers_[i].bitmap) {
                    const float thumb_alpha = game.installed ? 1.0f : 0.70f;
                    fillImage(covers_[i], thumb_r, thumb_rad, thumb_alpha * reveal(covers_[i]));
                    brush(D2D1::ColorF(1, 1, 1, is_sel ? 0.16f : 0.07f));
                    target_->DrawRoundedRectangle(D2D1::RoundedRect(thumb_r, thumb_rad, thumb_rad), solid_.Get(), 1.0f);
                } else {
                    brush(D2D1::ColorF(1.0f, 1.0f, 1.0f, is_sel ? 0.12f : 0.06f));
                    target_->FillRoundedRectangle(D2D1::RoundedRect(thumb_r, thumb_rad, thumb_rad), solid_.Get());
                    if (i < covers_.size() && covers_[i].bitmap) {
                        fillImage(covers_[i], thumb_r, thumb_rad, reveal(covers_[i]), false, nullptr, true);
                    } else {
                        const std::wstring initial = game.name.empty() ? L"?" : game.name.substr(0, 1);
                        textLine(initial, thumb_r.left, (thumb_r.top + thumb_r.bottom) * 0.5f, ts,
                                 desktop_strong_font_.Get(), gray(0.75f), DWRITE_TEXT_ALIGNMENT_CENTER);
                    }
                }

                const auto meta_it = g.rows.find(i);
                const float text_x = thumb_r.right + (large ? 14.0f : 12.0f);
                const float status_space = 22.0f;
                const float text_w = std::max(40.0f, rr.right - status_space - text_x);
                const bool has_sub = meta_it != g.rows.end() && !meta_it->second.sub.empty();

                if (large) {
                    auto* title_font = menu_font_.Get();
                    const float th = paragraph(game.name, text_x, 0, text_w, title_font, gray(1.0f), 2, false);
                    const float total_h = has_sub ? th + 24.0f : th;
                    const float ty = (rr.top + rr.bottom - total_h) * 0.5f;
                    paragraph(game.name, text_x, ty, text_w, title_font, gray(is_sel ? 0.99f : 0.87f), 2);
                    if (has_sub) {
                        const auto& m = meta_it->second;
                        D2D1_COLOR_F sub_ink = gray(is_sel ? 0.68f : 0.50f);
                        if (m.running) sub_ink = D2D1::ColorF(0.45f, 0.92f, 0.62f, 0.95f);
                        else if (m.frozen) sub_ink = D2D1::ColorF(0.50f, 0.78f, 1.0f, 0.92f);
                        else if (m.installing) sub_ink = bright_accent;
                        textLine(m.sub, text_x, ty + th + 13.0f, text_w, friend_status_font_.Get(), sub_ink, DWRITE_TEXT_ALIGNMENT_LEADING);
                    }
                } else {
                    textLine(game.name, text_x, has_sub ? rr.top + 23.0f : (rr.top + rr.bottom) * 0.5f,
                             text_w, friend_name_font_.Get(), gray(is_sel ? 0.98f : 0.85f), DWRITE_TEXT_ALIGNMENT_LEADING);
                    if (has_sub) {
                        const auto& m = meta_it->second;
                        D2D1_COLOR_F sub_ink = gray(is_sel ? 0.66f : 0.48f);
                        if (m.running) sub_ink = D2D1::ColorF(0.45f, 0.92f, 0.62f, 0.95f);
                        else if (m.frozen) sub_ink = D2D1::ColorF(0.50f, 0.78f, 1.0f, 0.92f);
                        else if (m.installing) sub_ink = bright_accent;
                        textLine(m.sub, text_x, rr.top + 46.0f, text_w, friend_status_font_.Get(), sub_ink, DWRITE_TEXT_ALIGNMENT_LEADING);
                    }
                }

                if (isGame(game) && meta_it != g.rows.end()) {
                    const auto& m = meta_it->second;
                    const float dx = rr.right - 12.0f, dy = (rr.top + rr.bottom) * 0.5f;
                    if (m.running) {
                        brush(D2D1::ColorF(0.36f, 0.90f, 0.55f, 0.95f));
                        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(dx, dy), 3.5f, 3.5f), solid_.Get());
                    } else if (m.frozen) {
                        brush(D2D1::ColorF(0.42f, 0.75f, 1.0f, 0.92f));
                        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(dx, dy), 3.5f, 3.5f), solid_.Get());
                    } else if (m.installing) {
                        brush(bright_accent);
                        target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(dx, dy), 3.8f, 3.8f), solid_.Get(), 1.5f);
                    } else if (!m.installed) {
                        brush(gray(0.50f, 0.48f));
                        target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(dx, dy), 2.6f, 2.6f), solid_.Get(), 1.2f);
                    }
                }
            }

            target_->PopAxisAlignedClip();

            const float max_scroll = glassy_layout::maxListScroll(cards.size(), width, height, g.large_tiles);
            if (max_scroll > 1.0f) {
                const float track_h = list.bottom - list.top - 12.0f;
                const float total_h = static_cast<float>(cards.size()) * glassy_layout::rowStep(g.large_tiles);
                const float thumb_h = std::max(32.0f, track_h * ((list.bottom - list.top) / total_h));
                const float ratio = std::clamp(g.scroll / max_scroll, 0.0f, 1.0f);
                const float ty = list.top + 6.0f + ratio * (track_h - thumb_h);
                brush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.18f));
                target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(list.right - 3.5f, ty, list.right - 0.5f, ty + thumb_h), 1.5f, 1.5f), solid_.Get());
            }
        }
    }

    // =========================================================================
    // CENTER & RIGHT COLUMNS (Focused Game Showcase)
    // =========================================================================
    if (!scanning_ && !cards.empty() && selected_ < cards.size()) {
        const auto& focused_game = cards[selected_].game;
        const bool real_game = isGame(focused_game);
        const float content_alpha = 0.72f + 0.28f * smoothFade(detail_);

        // ---------------------------------------------------------------------
        // CENTER PANEL: Equal Top/Side Padded 2:3 Poster + Optional Title + 2x2 Metrics
        // ---------------------------------------------------------------------
        {
            const float cx = (center_r.left + center_r.right) * 0.5f;
            const float panel_w = center_r.right - center_r.left;
            const float panel_h = center_r.bottom - center_r.top;

            const bool has_poster = selected_ < posters_.size() && posters_[selected_].bitmap;
            const bool has_cover = selected_ < covers_.size() && covers_[selected_].bitmap;

            // Always vertical 2:3 poster with equal top, left, and right padding.
            const float pad = 24.0f;
            const bool show_title_block = g.show_title || !real_game;
            const float min_lower = real_game ? (show_title_block ? 202.0f : 158.0f) : 96.0f;
            float art_w = std::max(120.0f, panel_w - pad * 2.0f);
            float art_h = std::round(art_w * 1.5f);
            const float max_art_h = std::max(150.0f, panel_h - pad - min_lower);
            if (art_h > max_art_h) {
                art_h = std::round(max_art_h);
                art_w = std::round(art_h * (2.0f / 3.0f));
            }
            const float art_y = center_r.top + pad;
            const auto art_rect = D2D1::RectF(cx - art_w * 0.5f, art_y, cx + art_w * 0.5f, art_y + art_h);

            // Soft ambient cover glow only (no dark drop shadow!).
            if (has_poster) drawArtGlow(posters_[selected_], art_rect, 0.40f * content_alpha);
            else if (has_cover) drawArtGlow(covers_[selected_], art_rect, 0.36f * content_alpha);

            if (has_poster) {
                fillPoster(posters_[selected_], art_rect, 12.0f, reveal(posters_[selected_]), false, nullptr);
            } else if (has_cover) {
                fillPoster(covers_[selected_], art_rect, 12.0f, reveal(covers_[selected_]), false, nullptr);
            } else {
                brush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.06f));
                target_->FillRoundedRectangle(D2D1::RoundedRect(art_rect, 12.0f, 12.0f), solid_.Get());
            }
            brush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.11f));
            target_->DrawRoundedRectangle(D2D1::RoundedRect(art_rect, 12.0f, 12.0f), solid_.Get(), 1.0f);

            float lower_top = art_rect.bottom;
            // Optional title below the poster (off by default; toggle in Glassy options).
            if (show_title_block && category_font_) {
                const auto prev_align = category_font_->GetTextAlignment();
                category_font_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                const float th = paragraph(g.title, center_r.left + pad, art_rect.bottom + 14.0f, panel_w - 2 * pad,
                                           category_font_.Get(), gray(0.97f, content_alpha), 2);
                category_font_->SetTextAlignment(prev_align);
                lower_top = art_rect.bottom + 14.0f + th;
            }

            // 2x2 metrics grid cleanly distributed across the remaining space below the poster (no horizontal divider).
            if (real_game) {
                const float lower_avail = std::max(126.0f, (center_r.bottom - 14.0f) - lower_top);
                const float row_h = std::clamp((lower_avail - 20.0f) * 0.5f, 52.0f, 70.0f);
                const float grid_h = row_h * 2.0f + 4.0f;
                const float grid_top = std::round(lower_top + (lower_avail - grid_h) * 0.5f + 2.0f);

                const float half_w = (panel_w - pad * 1.5f) * 0.5f;
                const float left_col = center_r.left + pad * 0.75f;
                const float right_col = cx + 2.0f;

                line(cx, grid_top + 4.0f, cx, grid_top + grid_h - 6.0f, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.07f), 1.0f);
                line(center_r.left + pad, grid_top + row_h, center_r.right - pad, grid_top + row_h, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.06f), 1.0f);

                const auto drawStat = [&](float x, float y, const wchar_t* label_key, const std::wstring& val) {
                    const bool missing = val.empty() || val == L"-";
                    const float label_y = y + row_h * 0.25f;
                    const float val_y = y + row_h * 0.66f;
                    capsLine(tr(label_key), x, label_y, half_w - 6.0f, gray(0.50f, content_alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
                    textLine(missing ? L"-" : val, x, val_y, half_w - 6.0f,
                             menu_font_.Get(), gray(missing ? 0.40f : 0.96f, content_alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
                };
                drawStat(left_col, grid_top, L"CZAS GRY", g.stat_playtime);
                drawStat(right_col, grid_top, L"OSTATNIO GRANE", g.stat_last_played);
                drawStat(left_col, grid_top + row_h + 4.0f, L"OCENA", g.stat_rating);
                drawStat(right_col, grid_top + row_h + 4.0f, L"OSIĄGNIĘCIA", g.stat_achievements);
            }
        }

        // ---------------------------------------------------------------------
        // RIGHT TOP PANEL: Pure Game Logo / Bespoke Wordmark / Optional Trailer
        // ---------------------------------------------------------------------
        {
            const bool showing_video = g.video_in_card && videoShown() && rt_glass.shape;
            const float vfade = showing_video ? videoFade() : 0.0f;
            if (showing_video) {
                drawVideoIn(box(rt_r), rt_glass.shape.Get(), 1.0f);
                brush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.14f));
                target_->DrawGeometry(rt_glass.shape.Get(), solid_.Get(), 1.0f);
            }

            // Optional top-left Glance & Companion compact glass chips.
            if (g.glance_chip) {
                const auto r = glassy_layout::widgetChip(glassy_layout::chip_glance, width, height, g.glance_chip, g.companion_chip);
                const bool hov = g.chip_hover == glassy_layout::chip_glance;
                brush(D2D1::ColorF(1.0f, 1.0f, 1.0f, hov ? 0.16f : 0.075f));
                target_->FillRoundedRectangle(D2D1::RoundedRect(box(r), 13.0f, 13.0f), solid_.Get());
                brush(D2D1::ColorF(1.0f, 1.0f, 1.0f, hov ? 0.25f : 0.12f));
                target_->DrawRoundedRectangle(D2D1::RoundedRect(box(r), 13.0f, 13.0f), solid_.Get(), 1.0f);
                drawGlanceGlyph(r.left + 14.0f, (r.top + r.bottom) * 0.5f, 11.0f, gray(0.93f));
                textLine(L"Glance", r.left + 25.0f, (r.top + r.bottom) * 0.5f, r.right - r.left - 30.0f,
                         desktop_small_font_.Get(), gray(0.90f), DWRITE_TEXT_ALIGNMENT_LEADING);
            }
            if (g.companion_chip) {
                const auto r = glassy_layout::widgetChip(glassy_layout::chip_companion, width, height, g.glance_chip, g.companion_chip);
                const bool hov = g.chip_hover == glassy_layout::chip_companion;
                brush(D2D1::ColorF(1.0f, 1.0f, 1.0f, hov ? 0.16f : 0.075f));
                target_->FillRoundedRectangle(D2D1::RoundedRect(box(r), 13.0f, 13.0f), solid_.Get());
                brush(D2D1::ColorF(1.0f, 1.0f, 1.0f, hov ? 0.25f : 0.12f));
                target_->DrawRoundedRectangle(D2D1::RoundedRect(box(r), 13.0f, 13.0f), solid_.Get(), 1.0f);
                const float cy = (r.top + r.bottom) * 0.5f;
                if (context_->companion)
                    drawCompanionFace(context_->companion->look, context_->companion->pose, r.left + 13.0f, cy, 8.5f, 1.0f, context_->companion->costume);
                textLine(g.companion_name, r.left + 26.0f, cy, r.right - r.left - 32.0f,
                         desktop_small_font_.Get(), gray(0.90f), DWRITE_TEXT_ALIGNMENT_LEADING);
            }

            // Pure centered game logo (fast fadeout as soon as the in-card trailer appears).
            const float logo_alpha = content_alpha * std::clamp(1.0f - vfade * 2.5f, 0.0f, 1.0f);
            if (logo_alpha > 0.004f) {
                const float logo_pad_x = 34.0f;
                const float logo_top = rt_r.top + ((g.glance_chip || g.companion_chip) ? 46.0f : 26.0f);
                const float logo_bottom = rt_r.bottom - 24.0f;
                const float logo_box_w = std::max(80.0f, (rt_r.right - rt_r.left) - 2 * logo_pad_x);
                const float logo_box_h = std::max(44.0f, logo_bottom - logo_top);
                const float rt_cx = (rt_r.left + rt_r.right) * 0.5f;
                const float rt_cy = (logo_top + logo_bottom) * 0.5f;

                bool logo_drawn = false;
                if (real_game && selected_ < logos_.size() && logos_[selected_].bitmap) {
                    const auto& logo = logos_[selected_];
                    const auto px = logo.bitmap->GetPixelSize();
                    const auto src = logo.has_ink_bounds ? logo.ink_bounds : D2D1::RectF(0, 0, static_cast<float>(px.width), static_cast<float>(px.height));
                    const float sw = src.right - src.left, sh = src.bottom - src.top;
                    if (sw > 1.0f && sh > 1.0f) {
                        const float sc = std::min(logo_box_w / sw, logo_box_h / sh);
                        const float dw = sw * sc, dh = sh * sc;
                        const auto dst = D2D1::RectF(rt_cx - dw * 0.5f, rt_cy - dh * 0.5f, rt_cx + dw * 0.5f, rt_cy + dh * 0.5f);
                        target_->DrawBitmap(logo.bitmap.Get(), dst, logo_alpha * reveal(logo), D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &src);
                        logo_drawn = true;
                    }
                }
                if (!logo_drawn && !context_->logo_pending) {
                    // Refined typographic wordmark: soft ambient cover-accent glow + large light title + accent rule.
                    if (rt_glass.shape) {
                        ComPtr<ID2D1GradientStopCollection> wstops;
                        ComPtr<ID2D1RadialGradientBrush> wglow;
                        const D2D1_GRADIENT_STOP stops[] = {
                            {0.0f, D2D1::ColorF(bright_accent.r, bright_accent.g, bright_accent.b, 0.18f * logo_alpha)},
                            {0.65f, D2D1::ColorF(bright_accent.r, bright_accent.g, bright_accent.b, 0.05f * logo_alpha)},
                            {1.0f, D2D1::ColorF(bright_accent.r, bright_accent.g, bright_accent.b, 0.0f)},
                        };
                        if (SUCCEEDED(target_->CreateGradientStopCollection(stops, 3, wstops.GetAddressOf())) &&
                            SUCCEEDED(target_->CreateRadialGradientBrush(
                                D2D1::RadialGradientBrushProperties(D2D1::Point2F(rt_cx, rt_cy), D2D1::Point2F(0, 0),
                                                                    logo_box_w * 0.55f, logo_box_h * 0.55f),
                                wstops.Get(), wglow.GetAddressOf())))
                            target_->FillGeometry(rt_glass.shape.Get(), wglow.Get());
                    }
                    IDWriteTextFormat* word_font = g.title.size() <= 24 && category_active_font_ ? category_active_font_.Get()
                                                                                                  : desktop_heading_font_.Get();
                    if (word_font) {
                        const auto prev = word_font->GetTextAlignment();
                        word_font->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                        const float th = paragraph(g.title, rt_r.left + logo_pad_x, 0, logo_box_w, word_font, gray(0.98f), 2, false);
                        const float ty = rt_cy - th * 0.5f - 6.0f;
                        paragraph(g.title, rt_r.left + logo_pad_x, ty + 1.5f, logo_box_w, word_font, D2D1::ColorF(0, 0, 0, 0.35f * logo_alpha), 2);
                        paragraph(g.title, rt_r.left + logo_pad_x, ty, logo_box_w, word_font, gray(0.98f, logo_alpha), 2);
                        word_font->SetTextAlignment(prev);
                        const float rule_y = ty + th + 12.0f;
                        brush(D2D1::ColorF(bright_accent.r, bright_accent.g, bright_accent.b, 0.70f * logo_alpha));
                        target_->FillRoundedRectangle(
                            D2D1::RoundedRect(D2D1::RectF(rt_cx - 24.0f, rule_y, rt_cx + 24.0f, rule_y + 2.5f), 1.25f, 1.25f),
                            solid_.Get());
                    }
                }
            }
        }

        // ---------------------------------------------------------------------
        // RIGHT BOTTOM PANEL: Details-Inspired Platform + Studio/Year Header, Description, Actions
        // ---------------------------------------------------------------------
        {
            // Top metadata row inspired by Szczegóły: monochrome platform mark + Developer · Year + optional status pill.
            const float meta_cy = rb_r.top + 34.0f;
            float mx = rb_r.left + 22.0f;
            float meta_right = rb_r.right - 22.0f;

            // Quiet status badge on the far right when non-default (W grze / Wstrzymana / Do instalacji).
            if (real_game && !g.status.empty()) {
                const float sw = std::min(168.0f, std::ceil(textAdvance(g.status, friend_status_font_.Get())) + 24.0f);
                const auto sp = D2D1::RectF(meta_right - sw, meta_cy - 13.0f, meta_right, meta_cy + 13.0f);
                brush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.08f));
                target_->FillRoundedRectangle(D2D1::RoundedRect(sp, 13.0f, 13.0f), solid_.Get());
                brush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.16f));
                target_->DrawRoundedRectangle(D2D1::RoundedRect(sp, 13.0f, 13.0f), solid_.Get(), 1.0f);
                textLine(g.status, sp.left + 8.0f, meta_cy, sw - 16.0f, friend_status_font_.Get(), gray(0.86f, content_alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
                meta_right = sp.left - 12.0f;
            }

            if (real_game && !g.platform.empty()) {
                const float pw = drawPlatformMark(g.platform, mx, meta_cy, 22.0f, 136.0f, 0.94f * content_alpha, menu_font_.Get());
                mx += pw;
                if (!g.subtitle.empty()) {
                    textLine(L"·", mx + 8.0f, meta_cy, 14.0f, menu_font_.Get(), gray(0.45f, content_alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
                    mx += 28.0f;
                }
            }
            if (!g.subtitle.empty() && meta_right > mx + 20.0f) {
                textLine(g.subtitle, mx, meta_cy, meta_right - mx, menu_font_.Get(), gray(0.82f, content_alpha), DWRITE_TEXT_ALIGNMENT_LEADING);
            }

            // Hairline below metadata header.
            line(rb_r.left + 22.0f, rb_r.top + 60.0f, rb_r.right - 22.0f, rb_r.top + 60.0f, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.08f), 1.0f);

            const auto desc_r = glassy_layout::descriptionRect(width, height);
            const bool has_desc = !g.description.empty();
            capsLine(has_desc || g.description_loading ? tr(L"OPIS") : tr(L"INFORMACJE"),
                     desc_r.left, rb_r.top + 78.0f, desc_r.right - desc_r.left, gray(0.50f, content_alpha));

            target_->PushAxisAlignedClip(box(desc_r), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            if (has_desc) {
                const float dw = desc_r.right - desc_r.left;
                paragraph(g.description, desc_r.left, desc_r.top - g.desc_scroll, dw,
                          details_body_font_.Get(), gray(0.88f, content_alpha), 36);
            } else if (g.description_loading) {
                drawSpinner(desc_r.left + 14.0f, desc_r.top + 18.0f, 9.0f, gray(0.70f, 0.8f));
            } else if (!g.facts.empty()) {
                float fy = desc_r.top + 6.0f;
                const float dw = desc_r.right - desc_r.left;
                for (const auto& [label, val] : g.facts) {
                    if (fy > desc_r.bottom - 18.0f) break;
                    textLine(label, desc_r.left, fy + 11.0f, dw * 0.36f, friend_status_font_.Get(), gray(0.52f, content_alpha), DWRITE_TEXT_ALIGNMENT_LEADING);
                    textLine(val, desc_r.left + dw * 0.38f, fy + 11.0f, dw * 0.62f, details_body_font_.Get(), gray(0.90f, content_alpha), DWRITE_TEXT_ALIGNMENT_LEADING);
                    fy += 34.0f;
                }
            } else {
                textLine(tr(L"Brak opisu tej gry."), desc_r.left, desc_r.top + 14.0f, desc_r.right - desc_r.left,
                         details_body_font_.Get(), gray(0.52f, content_alpha));
            }
            target_->PopAxisAlignedClip();

            // Action buttons: Play/Install, Details, "..." (no divider line above them).
            const int btn_count = real_game ? glassy_layout::action_count : 1;
            for (int i = 0; i < btn_count; ++i) {
                const auto br = glassy_layout::actionRect(i, width, height, real_game);
                const bool hovered = g.action_hover == i;
                const bool enabled = i != 0 || context_->primary_enabled || !real_game;
                drawButtonGlass(box(br), 1.0f, false, hovered, enabled);
            }

            if (g.action_focus >= 0 && g.action_focus < btn_count) {
                auto r = glassy_layout::actionRect(g.action_focus, width, height, real_game);
                if (g.action_glide_valid)
                    r = {g.action_glide_left, g.action_glide_top, g.action_glide_right, g.action_glide_bottom};
                const float press = std::sin(std::clamp(context_->launch_progress * 5.0f, 0.0f, 1.0f) * 3.14159265f);
                const float grow = 1.025f - 0.06f * press;
                const float bcx = (r.left + r.right) * 0.5f, bcy = (r.top + r.bottom) * 0.5f;
                const float hw = (r.right - r.left) * 0.5f * grow, hh = (r.bottom - r.top) * 0.5f * grow;
                drawButtonFocus(D2D1::RectF(bcx - hw, bcy - hh, bcx + hw, bcy + hh), 1.0f);
            }

            for (int i = 0; i < btn_count; ++i) {
                const auto br = glassy_layout::actionRect(i, width, height, real_game);
                const bool focused = g.action_focus == i;
                const bool enabled = i != 0 || context_->primary_enabled || !real_game;
                const D2D1_COLOR_F ink = buttonInk(focused ? 1.0f : 0.0f, enabled, 1.0f);
                const float bcy = (br.top + br.bottom) * 0.5f;
                if (i == glassy_layout::action_play) {
                    if (real_game && drawInstallProgress(focused_game, box(br), ink, focused ? gray(0.05f, 0.16f) : gray(1.0f, 0.20f), friend_status_font_.Get()))
                        continue;
                    const std::wstring caption = real_game ? context_->primary_action : std::wstring(tr(L"Otwórz"));
                    textLine(caption, br.left + 12.0f, bcy, br.right - br.left - 24.0f,
                             action_font_.Get(), ink, DWRITE_TEXT_ALIGNMENT_CENTER);
                } else if (i == glassy_layout::action_details) {
                    textLine(tr(L"Szczegóły"), br.left + 10.0f, bcy, br.right - br.left - 20.0f,
                             action_font_.Get(), ink, DWRITE_TEXT_ALIGNMENT_CENTER);
                } else if (i == glassy_layout::action_more) {
                    brush(ink);
                    const float mcx = (br.left + br.right) * 0.5f;
                    for (int dot = -1; dot <= 1; ++dot)
                        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(mcx + dot * 8.5f, bcy), 2.5f, 2.5f), solid_.Get());
                }
            }
        }
    }

    // =========================================================================
    // FAR-LEFT NETFLIX-STYLE ICON RAIL + BOTTOM-LEFT CLOCK/VISUALIZER PILL
    // =========================================================================
    float clock_pill_right = glassy_layout::rail_left + 152.0f;
    {
        const float btn_rad = 13.0f;

        // Section dividers inside the rail.
        const float d1 = glassy_layout::railDivider1Y(width, height);
        const float d2 = glassy_layout::railDivider2Y(width, height);
        line(rail_r.left + 14.0f, d1, rail_r.right - 14.0f, d1, D2D1::ColorF(1, 1, 1, 0.10f), 1.0f);
        line(rail_r.left + 14.0f, d2, rail_r.right - 14.0f, d2, D2D1::ColorF(1, 1, 1, 0.10f), 1.0f);

        // Gliding vertical focus pill (for rail icons 0..top_power).
        if (g.top_focus >= 0 && g.top_focus < glassy_layout::top_clock) {
            const auto target_r = glassy_layout::topItem(g.top_focus, width, height);
            const float gy = g.top_glide.value_or(target_r.top);
            const auto gr = D2D1::RectF(target_r.left, gy, target_r.right, gy + glassy_layout::rail_btn_size);
            brush(g.top_focus == glassy_layout::top_power ? D2D1::ColorF(0.86f, 0.24f, 0.24f, 0.95f) : buttonFill(0.95f));
            target_->FillRoundedRectangle(D2D1::RoundedRect(gr, btn_rad, btn_rad), solid_.Get());
        }

        for (int i = 0; i < glassy_layout::top_clock; ++i) {
            const auto ir = glassy_layout::topItem(i, width, height);
            const bool focused = g.top_focus == i;
            const bool hovered = g.top_hover == i && !focused;
            const bool power = i == glassy_layout::top_power;
            if (!focused && hovered) {
                brush(power ? D2D1::ColorF(0.85f, 0.22f, 0.22f, 0.26f) : D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.13f));
                target_->FillRoundedRectangle(D2D1::RoundedRect(box(ir), btn_rad, btn_rad), solid_.Get());
                brush(power ? D2D1::ColorF(0.95f, 0.38f, 0.38f, 0.40f) : D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.20f));
                target_->DrawRoundedRectangle(D2D1::RoundedRect(box(ir), btn_rad, btn_rad), solid_.Get(), 1.0f);
            }
            const float cx = (ir.left + ir.right) * 0.5f, cy = (ir.top + ir.bottom) * 0.5f;
            const D2D1_COLOR_F ink = focused ? (power ? gray(0.99f) : buttonInk(1.0f, true, 1.0f))
                                             : (power && hovered ? D2D1::ColorF(1.0f, 0.58f, 0.58f, 1.0f) : gray(hovered ? 0.98f : 0.78f));
            switch (i) {
            case glassy_layout::top_search:
                drawSearchGlyph(cx, cy, 6.2f, ink, 1.8f);
                break;
            case glassy_layout::top_library: { // 2x2 grid icon
                brush(ink);
                constexpr float sq = 5.4f, sp = 2.6f;
                for (int r = 0; r < 2; ++r)
                    for (int c = 0; c < 2; ++c) {
                        const float sx = cx - sq - sp * 0.5f + c * (sq + sp);
                        const float sy = cy - sq - sp * 0.5f + r * (sq + sp);
                        target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(sx, sy, sx + sq, sy + sq), 1.6f, 1.6f), solid_.Get());
                    }
                break;
            }
            case glassy_layout::top_add: // "+" icon
                line(cx - 6.2f, cy, cx + 6.2f, cy, ink, 1.9f);
                line(cx, cy - 6.2f, cx, cy + 6.2f, ink, 1.9f);
                break;
            case glassy_layout::top_downloads: // Crisp 13x13 download icon matching neighbours
                line(cx, cy - 6.2f, cx, cy + 2.2f, ink, 1.85f);
                line(cx - 3.8f, cy - 1.2f, cx, cy + 2.6f, ink, 1.85f);
                line(cx + 3.8f, cy - 1.2f, cx, cy + 2.6f, ink, 1.85f);
                line(cx - 6.0f, cy + 5.6f, cx + 6.0f, cy + 5.6f, ink, 1.85f);
                line(cx - 6.0f, cy + 3.0f, cx - 6.0f, cy + 5.6f, ink, 1.85f);
                line(cx + 6.0f, cy + 3.0f, cx + 6.0f, cy + 5.6f, ink, 1.85f);
                if (context_->downloads_moving > 0) {
                    brush(bright_accent);
                    target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(ir.right - 7.0f, ir.top + 7.0f), 3.4f, 3.4f), solid_.Get());
                }
                break;
            case glassy_layout::top_notifications: { // Bell + unread dot
                brush(ink);
                target_->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - 5.2f, cy - 6.2f, cx + 5.2f, cy + 3.2f), 4.8f, 4.8f), solid_.Get(), 1.7f);
                line(cx - 7.0f, cy + 3.2f, cx + 7.0f, cy + 3.2f, ink, 1.7f);
                target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy + 6.2f), 1.7f, 1.7f), solid_.Get());
                if (context_->notifications_unread > 0) {
                    brush(bright_accent);
                    target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(ir.right - 7.0f, ir.top + 7.0f), 3.4f, 3.4f), solid_.Get());
                }
                break;
            }
            case glassy_layout::top_customize: { // 3 crisp horizontal sliders ("Dostosuj wygląd")
                brush(ink);
                const float offsets[3] = {-5.0f, 0.0f, 5.0f};
                const float knobs[3] = {-2.2f, 2.8f, -1.0f};
                for (int s = 0; s < 3; ++s) {
                    const float sy = cy + offsets[s];
                    line(cx - 7.0f, sy, cx + 7.0f, sy, ink, 1.6f);
                    target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx + knobs[s], sy), 2.3f, 2.3f), solid_.Get());
                }
                break;
            }
            case glassy_layout::top_settings: { // Gear
                brush(ink);
                target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 4.0f, 4.0f), solid_.Get(), 1.7f);
                for (int k = 0; k < 6; ++k) {
                    const float a = static_cast<float>(k) * 1.04719755f;
                    line(cx + std::cos(a) * 5.2f, cy + std::sin(a) * 5.2f,
                         cx + std::cos(a) * 7.5f, cy + std::sin(a) * 7.5f, ink, 1.8f);
                }
                break;
            }
            case glassy_layout::top_power: { // Power symbol (ring + top stem)
                brush(ink);
                target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy + 0.8f), 6.0f, 6.0f), solid_.Get(), 1.7f);
                brush(focused ? D2D1::ColorF(0.86f, 0.24f, 0.24f, 1.0f) : D2D1::ColorF(0.05f, 0.06f, 0.08f, 0.95f));
                target_->FillRectangle(D2D1::RectF(cx - 2.8f, cy - 7.2f, cx + 2.8f, cy - 2.0f), solid_.Get());
                line(cx, cy - 7.0f, cx, cy - 0.8f, ink, 1.9f);
                break;
            }
            default: break;
            }
        }
    }

    // =========================================================================
    // BOTTOM-LEFT PILL (focusable via Down past Power): Clock + Miniature Audio Visualizer
    // =========================================================================
    {
        const bool show_clk = g.clock_shown && !g.clock.empty();
        const bool preview_viz = context_->theme_scene && g.visualizer_enabled;
        const bool show_viz = g.visualizer_enabled;
        if (show_clk || show_viz) {
            const float cy = hintsCenterY();
            constexpr float pill_h = 38.0f;
            constexpr int bars = 8;
            constexpr float bar_w = 2.4f, bar_gap = 2.6f, max_h = 15.0f;
            const float clk_w = show_clk ? std::ceil(textAdvance(g.clock, menu_font_.Get())) : 0.0f;
            const float viz_w = show_viz ? (bars * bar_w + (bars - 1) * bar_gap) : 0.0f;
            const float gap_cv = (show_clk && show_viz) ? 12.0f : 0.0f;
            const float pad_x = 18.0f;
            const float pill_w = pad_x * 2.0f + clk_w + gap_cv + viz_w;
            const auto pr = D2D1::RectF(glassy_layout::rail_left, cy - pill_h * 0.5f,
                                        glassy_layout::rail_left + pill_w, cy + pill_h * 0.5f);
            clock_pill_right = pr.right;
            const bool focused = g.top_focus == glassy_layout::top_clock;
            const bool hovered = g.top_hover == glassy_layout::top_clock && !focused;

            if (focused) {
                brush(buttonFill(0.95f));
                target_->FillRoundedRectangle(D2D1::RoundedRect(pr, pill_h * 0.5f, pill_h * 0.5f), solid_.Get());
            } else {
                const auto pill_glass = glassPanel(D2D1::RoundedRect(pr, pill_h * 0.5f, pill_h * 0.5f), 20.0f);
                glassFill(pill_glass, panel_tint, 1.0f);
                if (hovered) {
                    brush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.10f));
                    target_->FillRoundedRectangle(D2D1::RoundedRect(pr, pill_h * 0.5f, pill_h * 0.5f), solid_.Get());
                }
                if (!pill_glass.frosted || hovered) {
                    brush(D2D1::ColorF(1.0f, 1.0f, 1.0f, hovered ? 0.28f : 0.10f));
                    target_->DrawRoundedRectangle(D2D1::RoundedRect(pr, pill_h * 0.5f, pill_h * 0.5f), solid_.Get(), 1.0f);
                }
            }

            const D2D1_COLOR_F clk_ink = focused ? buttonInk(1.0f, true, 1.0f) : gray(0.95f);
            float x = pr.left + pad_x;
            if (show_clk) {
                textLine(g.clock, x, cy, clk_w + 4.0f, menu_font_.Get(), clk_ink, DWRITE_TEXT_ALIGNMENT_LEADING);
                x += clk_w + gap_cv;
            }
            if (show_viz) {
                const float live_a = preview_viz ? 1.0f : g.visualizer_alpha;
                const bool active = live_a > 0.004f;
                const D2D1_COLOR_F col = focused ? buttonInk(1.0f, true, 1.0f)
                    : D2D1::ColorF(std::lerp(1.0f, bright_accent.r, 0.35f),
                                   std::lerp(1.0f, bright_accent.g, 0.35f),
                                   std::lerp(1.0f, bright_accent.b, 0.35f),
                                   active ? 0.86f * live_a : 0.38f);
                for (int b = 0; b < bars; ++b) {
                    float lvl = 0.0f;
                    if (preview_viz) {
                        // Simulated lively multi-harmonic spectrum in Theme Studio preview.
                        const float t = elapsed_;
                        const float fb = static_cast<float>(b);
                        const float w1 = 0.5f + 0.5f * std::sin(t * 4.2f + fb * 0.85f);
                        const float w2 = 0.5f + 0.5f * std::sin(t * 7.1f - fb * 1.35f + 1.1f);
                        const float w3 = 0.5f + 0.5f * std::cos(t * 2.6f + fb * 0.45f);
                        lvl = std::clamp(0.18f + 0.48f * w1 * w2 + 0.28f * w3, 0.12f, 0.96f);
                    } else if (active) {
                        const size_t i0 = static_cast<size_t>(b * 2);
                        const size_t i1 = std::min(g.spectrum.size() - 1, i0 + 2);
                        float sum = 0.0f;
                        for (size_t k = i0; k <= i1; ++k) sum += g.spectrum[k];
                        lvl = std::clamp(sum / static_cast<float>(i1 - i0 + 1), 0.0f, 1.0f);
                    }
                    const float h = active ? (2.8f + lvl * max_h) : 3.2f;
                    const float bx = x + static_cast<float>(b) * (bar_w + bar_gap);
                    brush(D2D1::ColorF(col.r, col.g, col.b, col.a * (active ? (0.55f + 0.45f * lvl) : 1.0f)));
                    target_->FillRoundedRectangle(
                        D2D1::RoundedRect(D2D1::RectF(bx, cy - h * 0.5f, bx + bar_w, cy + h * 0.5f), bar_w * 0.5f, bar_w * 0.5f),
                        solid_.Get());
                }
            }
        }
    }

    // =========================================================================
    // SPRING-ANIMATED LARGER TOOLTIP PILL (floats cleanly above panels & clock pill)
    // =========================================================================
    if (g.tip_alpha > 0.005f && g.tip_item >= 0 && g.tip_item < glassy_layout::top_count) {
        static constexpr const wchar_t* labels[glassy_layout::top_count] = {
            L"Szukaj", L"Wszystkie gry", L"Dodaj grę", L"Pobierania",
            L"Powiadomienia", L"Dostosuj wygląd", L"Ustawienia", L"Zasilanie", L"Visualizer muzyki"
        };
        const std::wstring tip = tr(labels[g.tip_item]);
        const float a = std::clamp(g.tip_alpha, 0.0f, 1.0f);
        const float tw = std::ceil(textAdvance(tip, menu_font_.Get())) + 36.0f;
        const float th = 40.0f;
        const float base_x = (g.tip_item == glassy_layout::top_clock ? clock_pill_right : rail_r.right) + 12.0f;
        const float tx = base_x - (1.0f - a) * 10.0f;
        const float tcy = g.tip_y;
        const auto tr_box = D2D1::RectF(tx, tcy - th * 0.5f, tx + tw, tcy + th * 0.5f);
        brush(D2D1::ColorF(0.045f, 0.052f, 0.068f, 0.94f * a));
        target_->FillRoundedRectangle(D2D1::RoundedRect(tr_box, 12.0f, 12.0f), solid_.Get());
        brush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.18f * a));
        target_->DrawRoundedRectangle(D2D1::RoundedRect(tr_box, 12.0f, 12.0f), solid_.Get(), 1.1f);
        textLine(tip, tr_box.left, tcy, tw, menu_font_.Get(), gray(0.97f, a), DWRITE_TEXT_ALIGNMENT_CENTER);
    }

    drawQuickShade();
}
