// Renderer: Built-in Soundtrack Player (TV full screen, Desktop docked page, and Desktop Spotify-style bottom bar).
// Uses Launchme's native backdrop, frosted glass panels, pill buttons, vector Back arrow, desktopCard/specular rim,
// and CropFocus-aware square cover art so both Tryb TV and Desktop feel 100% native.
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "desktop_render_internal.hpp"
#include "music_player_view.hpp"
#include "../i18n/i18n.hpp"

#include <algorithm>
#include <cmath>

using namespace render_detail;
using namespace music_ui;

namespace {

constexpr wchar_t glyph_shuffle  = 0xE8B1;
constexpr wchar_t glyph_prev     = 0xE892;
constexpr wchar_t glyph_play     = 0xE768;
constexpr wchar_t glyph_pause    = 0xE769;
constexpr wchar_t glyph_next     = 0xE893;
constexpr wchar_t glyph_repeat   = 0xE8EE;
constexpr wchar_t glyph_repeat1  = 0xE8ED;
constexpr wchar_t glyph_stop     = 0xE71A;
constexpr wchar_t glyph_volume   = 0xE767;
constexpr wchar_t glyph_mute     = 0xE74F;
constexpr wchar_t glyph_search   = 0xE721;
constexpr wchar_t glyph_star_on  = 0xE735;
constexpr wchar_t glyph_star_off = 0xE734;
constexpr wchar_t glyph_switch   = 0xE8AB;
constexpr wchar_t glyph_game     = 0xE7FC;
constexpr wchar_t glyph_close    = 0xE711;
constexpr wchar_t glyph_music    = 0xE8D6;
constexpr wchar_t glyph_download = 0xE896;
constexpr wchar_t glyph_sort     = 0xE8CB;

D2D1_RECT_F toD2D(const Rect& r) { return D2D1::RectF(r.left, r.top, r.right, r.bottom); }

} // namespace

void Renderer::drawMusicPlayer() {
    drawBackground();
    if (!context_->music || !context_->music->open) return;

    const float alpha = smoothFade(context_->screen_transition);
    if (alpha < 0.004f) return;

    const Rect full{0.0f, 0.0f, viewport_.width, viewport_.height};
    const auto& v = *context_->music;
    const float va = alpha * smoothFade(v.view_fade);
    // Game hero artwork as ambient backdrop with smooth cross-fade behind the soundtrack screen.
    const float bf = smoothFade(v.backdrop_fade);
    const bool has_backdrop = v.backdrop_slot >= 0 || (v.prev_backdrop_slot >= 0 && bf < 0.999f);
    if (v.prev_backdrop_slot >= 0 && v.prev_backdrop_slot != v.backdrop_slot && bf < 0.999f) {
        drawMusicBackdrop(v.prev_backdrop_slot, toD2D(full), 0.78f * (1.0f - bf) * alpha);
    }
    if (v.backdrop_slot >= 0) {
        drawMusicBackdrop(v.backdrop_slot, toD2D(full), 0.78f * bf * alpha);
    }
    {
        const D2D1_GRADIENT_STOP stops[] = {
            {0.0f, color(0.035f, 0.038f, 0.045f, (has_backdrop ? 0.56f : 0.64f) * alpha)},
            {0.55f, color(0.032f, 0.035f, 0.042f, (has_backdrop ? 0.72f : 0.68f) * alpha)},
            {1.0f, color(0.025f, 0.027f, 0.032f, (has_backdrop ? 0.88f : 0.74f) * alpha)},
        };
        Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> coll;
        Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> grad;
        if (SUCCEEDED(target_->CreateGradientStopCollection(stops, 3, &coll)) &&
            SUCCEEDED(target_->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(0, viewport_.height)),
                coll.Get(), &grad))) {
            target_->FillRectangle(toD2D(full), grad.Get());
        } else {
            brush(color(0.03f, 0.033f, 0.04f, 0.68f * alpha));
            target_->FillRectangle(toD2D(full), solid_.Get());
        }
    }

    const ScreenLayout layout{full, false};
    const auto coverAccentOf = [&](int slot) -> D2D1_COLOR_F {
        if (cover_accent_) {
            return color(((cover_accent_ >> 16) & 255) / 255.0f,
                         ((cover_accent_ >> 8) & 255) / 255.0f,
                         (cover_accent_ & 255) / 255.0f);
        }
        if (slot >= 0 && static_cast<size_t>(slot) < music_covers_.size() && music_covers_[static_cast<size_t>(slot)].bitmap)
            return music_covers_[static_cast<size_t>(slot)].accent;
        return color(0.94f, 0.96f, 0.97f);
    };
    const auto scaledRectD2D = [](D2D1_RECT_F r, float sc) -> D2D1_RECT_F {
        const float cx = (r.left + r.right) * 0.5f, cy = (r.top + r.bottom) * 0.5f;
        const float hw = (r.right - r.left) * 0.5f * sc, hh = (r.bottom - r.top) * 0.5f * sc;
        return D2D1::RectF(cx - hw, cy - hh, cx + hw, cy + hh);
    };

    const auto drawFocusFrame = [&](D2D1_RECT_F r, float radius) {
        const auto outer = D2D1::RoundedRect(D2D1::RectF(r.left - 2.0f, r.top - 2.0f, r.right + 2.0f, r.bottom + 2.0f), radius + 2.0f, radius + 2.0f);
        brush(uiAccent(0.28f * alpha));
        target_->DrawRoundedRectangle(outer, solid_.Get(), 3.5f);
        brush(color(0.97f, 0.97f, 0.98f, 0.95f * alpha));
        target_->DrawRoundedRectangle(D2D1::RoundedRect(r, radius, radius), solid_.Get(), 2.0f);
    };

    // ---- Top Header (Row 1: Native Back pill + Title + Wide global Search bar) -----------------
    {
        const auto bk = layout.backButton();
        const bool bk_focused = v.focus == FocusZone::back;
        const auto bk_ink = drawButton(toD2D(bk), bk_focused ? 1.0f : 0.0f, alpha, true);
        drawBackArrow(toD2D(bk), bk_ink, 7.5f);

        const float cy = (bk.top + bk.bottom) * 0.5f;
        textLine(tr(L"Muzyka"), layout.titleLeft(), cy, 132.0f, category_font_.Get(), palette::gray(0.97f, alpha), DWRITE_TEXT_ALIGNMENT_LEADING);
    }

    // Wide pill search field (always global; horizontal navigation never switches filters).
    {
        const auto sr = layout.searchRect();
        const bool active = v.search_focused || v.focus == FocusZone::search;
        const auto srr = D2D1::RoundedRect(toD2D(sr), 22.0f, 22.0f);
        drawButtonGlass(toD2D(sr), alpha, true, active);
        if (active) drawFocusFrame(toD2D(sr), 22.0f);
        else {
            brush(color(1, 1, 1, (panel_borders_ ? 0.14f : 0.09f) * alpha));
            target_->DrawRoundedRectangle(srr, solid_.Get(), 1.0f);
        }
        const float cy = (sr.top + sr.bottom) * 0.5f;
        desktopGlyph(glyph_search, sr.left + 22.0f, cy, 15.0f, palette::gray(active ? 0.92f : 0.62f, alpha));
        const float tx = sr.left + 44.0f;
        const float text_end = v.query.empty() ? sr.right - 16.0f : layout.searchClearRect().left - 6.0f;
        const float tw = std::max(40.0f, text_end - tx);
        if (v.query.empty()) {
            textLine(tr(L"Szukaj gry, soundtracku lub wklej link YouTube…"), tx, cy, tw, settings_body_font_.Get(),
                     palette::gray(0.60f, alpha), DWRITE_TEXT_ALIGNMENT_LEADING);
        } else {
            const std::wstring shown = v.search_focused && v.caret_on ? (v.query + L"│") : v.query;
            textLine(shown, tx, cy, tw, settings_body_font_.Get(), palette::gray(0.96f, alpha), DWRITE_TEXT_ALIGNMENT_LEADING);
            const auto cr = layout.searchClearRect();
            brush(color(1, 1, 1, 0.10f * alpha));
            target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F((cr.left + cr.right) * 0.5f, cy), 12.0f, 12.0f), solid_.Get());
            desktopGlyph(glyph_close, (cr.left + cr.right) * 0.5f, cy, 10.0f, palette::gray(0.82f, alpha));
        }
    }

    // ---- Left Column (Open, frameless canvas — zero outer box around the catalog!) --------------
    const auto lp = layout.leftPane();
    const bool tv_pane_fading = v.view_fade < 0.999f;
    if (tv_pane_fading) {
        const auto lb = D2D1::RectF(lp.left - 32.0f, lp.top - 32.0f, lp.right + 32.0f, lp.bottom + 32.0f);
        target_->PushLayer(D2D1::LayerParameters(lb, nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                                 D2D1::IdentityMatrix(), smoothFade(v.view_fade)), nullptr);
    }

    if (v.in_album) {
        // Compact album header: small square cover (for browsing album X while playing Y) + title/subtitle + icon actions.
        const bool steam_inst = v.album_steam_installable;
        const bool can_switch_yt = v.album_can_switch_yt;
        const auto cov = layout.albumCover();
        drawMusicCoverRounded(v.album_cover_slot, toD2D(cov), 10.0f, alpha);
        brush(color(1, 1, 1, 0.10f * alpha));
        target_->DrawRoundedRectangle(D2D1::RoundedRect(toD2D(cov), 10.0f, 10.0f), solid_.Get(), 1.0f);

        const auto fav_r = layout.albumFavoriteBtn(can_switch_yt);
        const float action_left = v.album_has_game ? layout.albumGameBtn(can_switch_yt).left : fav_r.left;
        const float tx = cov.right + 16.0f;
        const float tw = std::max(100.0f, action_left - 14.0f - tx);

        textLine(v.album_title, tx, cov.top + 22.0f, tw, category_font_.Get(), palette::gray(0.97f, alpha), DWRITE_TEXT_ALIGNMENT_LEADING);
        std::wstring sub = v.album_subtitle;
        if (steam_inst) {
            if (!sub.empty()) sub += L" · ";
            sub += tr(L"Do instalacji");
        } else if (!v.tracks.empty()) {
            if (!sub.empty()) sub += L" · ";
            sub += std::to_wstring(v.tracks.size()) + L" " + std::wstring(tr(L"utworów"));
        }
        textLine(sub, tx, cov.top + 50.0f, tw, settings_body_font_.Get(), palette::gray(0.66f, alpha), DWRITE_TEXT_ALIGNMENT_LEADING);

        // Compact header actions on the right: [Game] + [Star] + [Źródło].
        if (v.album_has_game) {
            const auto game_r = layout.albumGameBtn(can_switch_yt);
            const bool game_focused = v.focus == FocusZone::album_actions && (steam_inst ? v.album_action == 2 : v.album_action == 0);
            const bool game_hover = v.hover_part == 7 && v.hover_index == 24;
            const auto ink = drawButton(toD2D(game_r), game_focused ? 1.0f : 0.0f, alpha, false, game_hover);
            desktopGlyph(glyph_game, (game_r.left + game_r.right) * 0.5f, (game_r.top + game_r.bottom) * 0.5f, 16.0f,
                         game_focused ? ink : palette::gray(0.90f, alpha));
        }
        {
            const int fav_idx = steam_inst ? (v.album_has_game ? 3 : 2) : (v.album_has_game ? 1 : 0);
            const bool fav_focused = v.focus == FocusZone::album_actions && v.album_action == fav_idx;
            const bool fav_hover = v.hover_part == 7 && v.hover_index == 21;
            const auto ink = drawButton(toD2D(fav_r), fav_focused ? 1.0f : 0.0f, alpha, false, v.album_favorite || fav_hover);
            desktopGlyph(v.album_favorite ? glyph_star_on : glyph_star_off,
                         (fav_r.left + fav_r.right) * 0.5f, (fav_r.top + fav_r.bottom) * 0.5f, 16.0f,
                         fav_focused ? ink : (v.album_favorite ? color(1.0f, 0.84f, 0.30f, alpha) : palette::gray(0.88f, alpha)));
        }
        if (can_switch_yt) {
            const int src_idx = v.album_has_game ? 2 : 1;
            const auto src_r = layout.albumSourceBtn();
            const bool src_focused = v.focus == FocusZone::album_actions && v.album_action == src_idx;
            const bool src_hover = v.hover_part == 7 && v.hover_index == 22;
            const auto ink = drawButton(toD2D(src_r), src_focused ? 1.0f : 0.0f, alpha, true, src_hover);
            const float cy = (src_r.top + src_r.bottom) * 0.5f;
            desktopGlyph(glyph_switch, src_r.left + 19.0f, cy, 13.5f, src_focused ? ink : palette::gray(0.84f, alpha));
            textLine(tr(L"Źródło"), src_r.left + 32.0f, cy, src_r.right - src_r.left - 42.0f,
                     toast_font_.Get(), src_focused ? ink : palette::gray(0.92f, alpha), DWRITE_TEXT_ALIGNMENT_LEADING);
        }

        // Owned-but-uninstalled Steam OST: show the two needed install / stream actions cleanly below subtitle.
        if (steam_inst) {
            const wchar_t* install_labels[2] = { tr(L"Zainstaluj ze Steam"), tr(L"Słuchaj z YouTube") };
            for (int i = 0; i < 2; ++i) {
                const auto br = layout.albumInstallBtn(i);
                const bool focused = v.focus == FocusZone::album_actions && v.album_action == i;
                const bool primary = (i == 0);
                const auto ink = drawButton(toD2D(br), focused ? 1.0f : 0.0f, alpha, false, primary);
                if (primary && !focused) {
                    const float r = (br.bottom - br.top) * 0.5f;
                    brush(uiAccent(0.88f * alpha));
                    target_->FillRoundedRectangle(D2D1::RoundedRect(toD2D(br), r, r), solid_.Get());
                }
                const auto label_ink = focused ? ink : (primary ? buttonInk(1.0f, true, alpha) : palette::gray(0.95f, alpha));
                textLine(install_labels[i], br.left + 10, (br.top + br.bottom) * 0.5f,
                         br.right - br.left - 20, toast_font_.Get(), label_ink, DWRITE_TEXT_ALIGNMENT_CENTER);
            }
        }

        // Hairline separator above tracklist.
        const auto area = layout.trackListArea(steam_inst);
        brush(color(1, 1, 1, 0.08f * alpha));
        target_->FillRectangle(D2D1::RectF(lp.left, area.top - 7.0f, lp.right, area.top - 6.0f), solid_.Get());

        const D2D1_RECT_F track_clip = D2D1::RectF(area.left - 6.0f, area.top - 6.0f, area.right + 6.0f, area.bottom);
        target_->PushAxisAlignedClip(track_clip, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        if (v.album_loading) {
            desktopArc(area.left + 16.0f, area.top + 32.0f, 9.0f, std::fmod(elapsed_ * 4.8f, 6.2831853f), 4.4f, uiAccent(alpha), 2.2f);
            textLine(v.status.empty() ? std::wstring(tr(L"Wczytywanie listy utworów…")) : v.status,
                     area.left + 36, area.top + 32, area.right - area.left - 48, settings_body_font_.Get(),
                     palette::gray(0.74f, alpha), DWRITE_TEXT_ALIGNMENT_LEADING);
        } else if (v.tracks.empty()) {
            textLine(v.status.empty() ? std::wstring(tr(L"Brak utworów do wyświetlenia.")) : v.status,
                     area.left + 4, area.top + 32, area.right - area.left - 16, settings_body_font_.Get(),
                     v.status_error ? palette::danger(alpha) : palette::gray(0.72f, alpha), DWRITE_TEXT_ALIGNMENT_LEADING);
        } else {
            for (size_t i = 0; i < v.tracks.size(); ++i) {
                const auto r = layout.trackRow(i, v.track_scroll, steam_inst);
                if (r.bottom < area.top || r.top > area.bottom) continue;
                const auto& t = v.tracks[i];
                const bool focused = v.focus == FocusZone::tracks && v.track_selected == static_cast<int>(i);
                const bool hovered = v.hover_part == 2 && v.hover_index == static_cast<int>(i);
                const auto row_rect = D2D1::RectF(r.left, r.top + 1, r.right, r.bottom - 1);
                const auto rr = D2D1::RoundedRect(row_rect, 10.0f, 10.0f);
                if (focused || hovered || t.playing || t.loading) {
                    brush((t.playing || t.loading) ? uiAccent((focused ? 0.24f : 0.16f) * alpha) : color(1, 1, 1, (focused ? 0.13f : 0.06f) * alpha));
                    target_->FillRoundedRectangle(rr, solid_.Get());
                }
                if (focused) drawFocusFrame(row_rect, 10.0f);
                const float cy = (r.top + r.bottom) * 0.5f;
                if (t.loading) {
                    desktopArc(r.left + 22.0f, cy, 7.5f, std::fmod(elapsed_ * 5.2f, 6.2831853f), 4.3f, uiAccent(alpha), 2.1f);
                } else if (t.playing) {
                    for (int b = 0; b < 3; ++b) {
                        const float lvl = 0.25f + 0.75f * std::max(0.1f, v.now.spectrum[static_cast<size_t>(b * 4 + 2)]);
                        const float h = 4.0f + lvl * 12.0f;
                        brush(uiAccent(0.95f * alpha));
                        target_->FillRoundedRectangle(D2D1::RoundedRect(
                            D2D1::RectF(r.left + 14 + b * 5.0f, cy + 7.0f - h, r.left + 17 + b * 5.0f, cy + 7.0f), 1.5f, 1.5f), solid_.Get());
                    }
                } else {
                    textLine(std::to_wstring(i + 1), r.left + 8, cy, 28, toast_sub_font_.Get(), palette::gray(0.58f, alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
                }
                const float dur_w = 64.0f;
                textLine(t.title, r.left + 44, cy, std::max(80.0f, r.right - r.left - 60 - dur_w),
                         menu_font_.Get(), t.playing ? uiAccent(alpha) : palette::gray(0.95f, alpha), DWRITE_TEXT_ALIGNMENT_LEADING);
                if (!t.duration_text.empty())
                    textLine(t.duration_text, r.right - dur_w - 10, cy, dur_w, toast_sub_font_.Get(), palette::gray(0.60f, alpha), DWRITE_TEXT_ALIGNMENT_TRAILING);
            }
        }
        target_->PopAxisAlignedClip();
    } else {
        // Row 2: Library-style Filter chips + Sort button right above the catalog grid.
        if (!v.showing_yt_results) {
            for (int i = 0; i < filter_count; ++i) {
                const auto r = layout.filterChipRect(i);
                const bool selected = static_cast<int>(v.filter) == i;
                const bool focused = v.focus == FocusZone::filters && static_cast<int>(v.filter) == i;
                const bool hovered = v.hover_part == 3 && v.hover_index == i;
                const auto rr = toD2D(r);
                const float rad = (r.bottom - r.top) * 0.5f;
                const auto ink = drawButton(rr, focused ? 1.0f : 0.0f, alpha, true, selected);
                if (selected && !focused) {
                    brush(uiAccent(0.22f * alpha));
                    target_->FillRoundedRectangle(D2D1::RoundedRect(rr, rad, rad), solid_.Get());
                    brush(uiAccent(0.68f * alpha));
                    target_->DrawRoundedRectangle(D2D1::RoundedRect(rr, rad, rad), solid_.Get(), 1.2f);
                } else if (hovered && !focused) {
                    brush(color(1, 1, 1, 0.08f * alpha));
                    target_->FillRoundedRectangle(D2D1::RoundedRect(rr, rad, rad), solid_.Get());
                }
                textLine(filterLabel(static_cast<Filter>(i)), r.left + 8, (r.top + r.bottom) * 0.5f, r.right - r.left - 16,
                         toast_font_.Get(), focused ? ink : (selected ? palette::gray(0.98f, alpha) : palette::gray(0.76f, alpha)),
                         DWRITE_TEXT_ALIGNMENT_CENTER);
            }
            const bool has_sort = v.filter == Filter::all || v.filter == Filter::steam_ost;
            if (has_sort) {
                const auto sbr = layout.sortButtonRect(true);
                if (sbr.right > sbr.left) {
                    const bool s_focused = v.focus == FocusZone::sort;
                    const auto s_ink = drawButton(toD2D(sbr), s_focused ? 1.0f : 0.0f, alpha, true);
                    const float cy = (sbr.top + sbr.bottom) * 0.5f;
                    desktopGlyph(glyph_sort, sbr.left + 18.0f, cy, 13.5f, s_focused ? s_ink : palette::gray(0.76f, alpha));
                    textLine(sortLabel(v.sort_mode), sbr.left + 34.0f, cy, sbr.right - sbr.left - 44.0f,
                             toast_font_.Get(), s_focused ? s_ink : palette::gray(0.90f, alpha), DWRITE_TEXT_ALIGNMENT_LEADING);
                }
            }
        }

        const auto area = v.showing_yt_results ? lp : layout.gridArea();
        const D2D1_RECT_F clip_r = D2D1::RectF(area.left - 14.0f, area.top - 14.0f, area.right + 14.0f, area.bottom);
        target_->PushAxisAlignedClip(clip_r, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        if (v.showing_yt_results) {
            const auto bk = layout.ytResultsBackRect();
            drawButtonGlass(toD2D(bk), alpha, false, false);
            drawBackArrow(D2D1::RectF(bk.left + 8, bk.top, bk.left + 32, bk.bottom), palette::gray(0.92f, alpha), 5.5f);
            textLine(tr(L"Wróć do katalogu"), bk.left + 36, (bk.top + bk.bottom) * 0.5f, bk.right - bk.left - 44,
                     toast_font_.Get(), palette::gray(0.92f, alpha), DWRITE_TEXT_ALIGNMENT_LEADING);
        }
        if (v.searching_yt) {
            const float sy = v.showing_yt_results ? layout.ytResultsBackRect().bottom + 36.0f : area.top + 32.0f;
            desktopArc(area.left + 16.0f, sy, 9.5f, std::fmod(elapsed_ * 4.8f, 6.2831853f), 4.4f, uiAccent(alpha), 2.2f);
            textLine(v.ytdlp_downloading ? tr(L"Pobieranie yt-dlp…") : tr(L"Szukanie na YouTube…"), area.left + 36.0f, sy, area.right - area.left - 48.0f,
                     settings_body_font_.Get(), palette::gray(0.76f, alpha), DWRITE_TEXT_ALIGNMENT_LEADING);
        } else if (v.catalog_count == 0) {
            const std::wstring msg = !v.status.empty() ? v.status :
                                     v.filter == Filter::steam_ost ? std::wstring(tr(L"Nie znaleziono soundtracków Steam na tym komputerze.")) :
                                     v.filter == Filter::favorites ? std::wstring(tr(L"Brak ulubionych soundtracków. Dodaj gwiazdkę przy wybranym OST.")) :
                                     v.filter == Filter::recent_listened ? std::wstring(tr(L"Brak ostatnio słuchanych soundtracków.")) :
                                     std::wstring(tr(L"Brak gier pasujących do filtra."));
            const float my = v.showing_yt_results ? layout.ytResultsBackRect().bottom + 34.0f : area.top + 26.0f;
            textLine(msg, area.left + 4, my, area.right - area.left - 16, settings_body_font_.Get(),
                     v.status_error ? palette::danger(alpha) : palette::gray(0.68f, alpha), DWRITE_TEXT_ALIGNMENT_LEADING);
        } else if (v.showing_yt_results) {
            for (size_t i = v.catalog_first; i < v.catalog_first + v.catalog.size(); ++i) {
                const auto r = layout.searchResultRow(i, v.catalog_scroll);
                if (r.bottom < clip_r.top || r.top > clip_r.bottom) continue;
                const auto& item = v.catalog[i - v.catalog_first];
                const bool focused = v.focus == FocusZone::list && v.catalog_selected == static_cast<int>(i);
                const bool hovered = v.hover_part == 1 && v.hover_index == static_cast<int>(i);
                const auto row_rect = toD2D(r);
                const auto rr = D2D1::RoundedRect(row_rect, 12.0f, 12.0f);
                brush(color(1, 1, 1, (focused ? 0.14f : hovered ? 0.08f : 0.045f) * alpha));
                target_->FillRoundedRectangle(rr, solid_.Get());
                if (focused) drawFocusFrame(row_rect, 12.0f);
                const float cy = (r.top + r.bottom) * 0.5f;
                desktopGlyph(glyph_music, r.left + 26, cy, 18, item.is_playlist ? uiAccent(0.95f * alpha) : palette::gray(0.62f, alpha));
                textLine(item.title, r.left + 50, cy - 10, r.right - r.left - 140, menu_font_.Get(), palette::gray(0.96f, alpha), DWRITE_TEXT_ALIGNMENT_LEADING);
                textLine(item.subtitle, r.left + 50, cy + 12, r.right - r.left - 140, toast_sub_font_.Get(), palette::gray(0.64f, alpha), DWRITE_TEXT_ALIGNMENT_LEADING);
                if (item.is_playlist) {
                    const D2D1_RECT_F badge = D2D1::RectF(r.right - 76, cy - 11, r.right - 14, cy + 11);
                    brush(uiAccent(0.22f * alpha));
                    target_->FillRoundedRectangle(D2D1::RoundedRect(badge, 11.0f, 11.0f), solid_.Get());
                    textLine(L"OST", badge.left, cy, badge.right - badge.left, toast_sub_font_.Get(), palette::gray(0.96f, alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
                }
            }
        } else {
            // Library-style square cover tiles: same native art glow + cover outline (orbit/pulse/accent),
            // computed via direct scaled rects (zero D2D transform shadow-cache churn) and multi-top pass (zero flicker!).
            auto drawTile = [&](size_t i) {
                const auto r = layout.catalogCard(i, v.catalog_scroll);
                if (r.bottom < clip_r.top || r.top > clip_r.bottom) return;
                const auto& item = v.catalog[i - v.catalog_first];
                const bool focused = v.focus == FocusZone::list && v.catalog_selected == static_cast<int>(i);
                const bool hovered = v.hover_part == 1 && v.hover_index == static_cast<int>(i);
                const float hv = smoothHover(0x6D0100u + static_cast<uint64_t>(i), focused || hovered);
                const float side = r.right - r.left;
                const auto base_cov = D2D1::RectF(r.left, r.top, r.left + side, r.top + side);
                const float sc = 1.0f + 0.045f * hv;
                const auto cov_r = hv > 0.004f ? scaledRectD2D(base_cov, sc) : base_cov;
                const bool installable = item.steam_ost && !item.steam_installed;

                // Same native cover art glow behind focused/hovered covers as Library tiles!
                if (cover_art_glow_ && hv > 0.004f && item.cover_slot >= 0 &&
                    static_cast<size_t>(item.cover_slot) < music_covers_.size() &&
                    music_covers_[static_cast<size_t>(item.cover_slot)].bitmap) {
                    drawArtGlow(music_covers_[static_cast<size_t>(item.cover_slot)], cov_r,
                                hv * va * std::min(1.0f, (0.55f + 0.35f * glowAlpha()) * (0.88f + 0.12f * glowPulse())));
                }
                if (hv > 0.004f) tvModalShadow(cov_r, 12.0f, 0.72f * hv * va);
                drawMusicCoverRounded(item.cover_slot, cov_r, 12.0f, installable ? 0.72f * va : va);
                if (hv > 0.004f) {
                    brush(color(1, 1, 1, 0.045f * hv * va));
                    target_->FillRoundedRectangle(D2D1::RoundedRect(cov_r, 12.0f, 12.0f), solid_.Get());
                }
                if (focused) {
                    const float out = focusOutset(3.2f);
                    const auto fr = D2D1::RectF(cov_r.left - out, cov_r.top - out, cov_r.right + out, cov_r.bottom + out);
                    Microsoft::WRL::ComPtr<ID2D1RoundedRectangleGeometry> shape;
                    if (factory_ && SUCCEEDED(factory_->CreateRoundedRectangleGeometry(D2D1::RoundedRect(fr, 12.0f + out, 12.0f + out), &shape))) {
                        drawCoverOutline(shape.Get(), coverAccentOf(item.cover_slot), va, true);
                    } else {
                        drawFocusFrame(cov_r, 12.0f);
                    }
                } else if (item.playing_now) {
                    brush(uiAccent(0.88f * va));
                    target_->DrawRoundedRectangle(D2D1::RoundedRect(cov_r, 12.0f, 12.0f), solid_.Get(), 2.0f);
                } else {
                    brush(color(1, 1, 1, (0.10f + 0.30f * hv) * va));
                    target_->DrawRoundedRectangle(D2D1::RoundedRect(cov_r, 12.0f, 12.0f), solid_.Get(), 1.0f + 0.8f * hv);
                }
                if (item.steam_ost) {
                    const std::wstring badge_lbl = installable ? std::wstring(tr(L"Do instalacji")) : std::wstring(L"Steam OST");
                    const float bw = std::min(side - 24.0f, std::ceil(textAdvance(badge_lbl, toast_sub_font_.Get())) + 32.0f);
                    const auto b = D2D1::RectF(cov_r.left + 8, cov_r.top + 8, cov_r.left + 8 + bw, cov_r.top + 28);
                    brush(color(0.03f, 0.04f, 0.06f, 0.86f * va));
                    target_->FillRoundedRectangle(D2D1::RoundedRect(b, 10.0f, 10.0f), solid_.Get());
                    desktopGlyph(installable ? glyph_download : glyph_music, b.left + 12.0f, (b.top + b.bottom) * 0.5f, 10.5f,
                                 installable ? palette::gray(0.92f, va) : uiAccent(va));
                    textLine(badge_lbl, b.left + 22.0f, (b.top + b.bottom) * 0.5f, b.right - b.left - 28.0f,
                             toast_sub_font_.Get(), installable ? palette::gray(0.92f, va) : palette::gray(0.97f, va), DWRITE_TEXT_ALIGNMENT_LEADING);
                }
                if (item.favorite)
                    desktopGlyph(glyph_star_on, cov_r.right - 15, cov_r.top + 15, 13, color(1.0f, 0.84f, 0.30f, 0.95f * va));
                textLine(item.title, r.left + 2.0f, base_cov.bottom + 17.0f + 4.0f * hv, side - 4.0f, toast_font_.Get(),
                         item.playing_now ? uiAccent(va) : palette::gray(std::lerp(0.93f, 1.0f, hv), va), DWRITE_TEXT_ALIGNMENT_LEADING);
                textLine(item.subtitle, r.left + 2.0f, base_cov.bottom + 36.0f + 4.0f * hv, side - 4.0f, toast_sub_font_.Get(),
                         palette::gray(0.62f, va), DWRITE_TEXT_ALIGNMENT_LEADING);
            };
            // Draw resting tiles first, then BOTH hovered and focused tiles on top so neither ever vanishes!
            int focused_tile = -1, hovered_tile = -1;
            for (size_t i = v.catalog_first; i < v.catalog_first + v.catalog.size(); ++i) {
                const bool is_foc = v.focus == FocusZone::list && v.catalog_selected == static_cast<int>(i);
                const bool is_hov = v.hover_part == 1 && v.hover_index == static_cast<int>(i);
                if (is_foc) { focused_tile = static_cast<int>(i); continue; }
                if (is_hov) { hovered_tile = static_cast<int>(i); continue; }
                drawTile(i);
            }
            if (hovered_tile >= 0) drawTile(static_cast<size_t>(hovered_tile));
            if (focused_tile >= 0) drawTile(static_cast<size_t>(focused_tile));
        }
        if (!v.showing_yt_results && !v.searching_yt && !v.query.empty()) {
            const auto bn = layout.ytSearchBannerRect(v.catalog_count, v.catalog_scroll);
            if (bn.bottom >= clip_r.top && bn.top <= clip_r.bottom) {
                brush(uiAccent(0.14f * alpha));
                target_->FillRoundedRectangle(D2D1::RoundedRect(toD2D(bn), 12.0f, 12.0f), solid_.Get());
                brush(uiAccent(0.45f * alpha));
                target_->DrawRoundedRectangle(D2D1::RoundedRect(toD2D(bn), 12.0f, 12.0f), solid_.Get(), 1.0f);
                const float cy = (bn.top + bn.bottom) * 0.5f;
                desktopGlyph(glyph_search, bn.left + 22.0f, cy, 14.0f, uiAccent(alpha));
                textLine(std::wstring(tr(L"Szukaj na YouTube: ")) + L"„" + v.query + L"”", bn.left + 40.0f, cy,
                         bn.right - bn.left - 56.0f, toast_font_.Get(), palette::gray(0.95f, alpha), DWRITE_TEXT_ALIGNMENT_LEADING);
            }
        }
        target_->PopAxisAlignedClip();
    }
    if (tv_pane_fading) target_->PopLayer();

    // ---- Right Pane: Now Playing + 20-Band Visualizer + Transport + Volume + Up Next ------------
    const auto rp = layout.rightPane();
    {
        const auto rr = D2D1::RoundedRect(toD2D(rp), 20.0f, 20.0f);
        const auto glass = glassPanel(rr, 22);
        glassFill(glass, color(0.042f, 0.048f, 0.062f, glass.frosted ? 0.62f : 0.84f), alpha);
        brush(color(1, 1, 1, (panel_borders_ ? 0.16f : 0.09f) * alpha));
        target_->DrawRoundedRectangle(rr, solid_.Get(), 1.0f);
    }

    const auto& np = v.now;
    const auto nc = layout.nowCover();
    if (cover_art_glow_ && np.active && np.cover_slot >= 0 &&
        static_cast<size_t>(np.cover_slot) < music_covers_.size() &&
        music_covers_[static_cast<size_t>(np.cover_slot)].bitmap) {
        drawArtGlow(music_covers_[static_cast<size_t>(np.cover_slot)], toD2D(nc),
                    alpha * std::min(0.85f, (0.45f + 0.30f * glowAlpha()) * (0.90f + 0.10f * glowPulse())));
    }
    tvModalShadow(toD2D(nc), 16.0f, alpha * 0.55f);
    drawMusicCoverRounded(np.cover_slot, toD2D(nc), 16.0f, alpha);

    // 24-band symmetrical live visualizer with generous height and subtle active glow.
    {
        const auto vr = layout.visualizerRect();
        constexpr int bars = 24;
        const float w = vr.right - vr.left;
        const float step = w / static_cast<float>(bars);
        const float bar_w = std::max(4.0f, step * 0.52f);
        const float cy = (vr.top + vr.bottom) * 0.5f;
        const float max_half = (vr.bottom - vr.top) * 0.48f;
        for (int i = 0; i < bars; ++i) {
            const float dist = std::abs((static_cast<float>(i) + 0.5f) / static_cast<float>(bars) - 0.5f) * 2.0f;
            const float fidx = dist * 19.0f;
            const int lo = std::clamp(static_cast<int>(fidx), 0, 19);
            const int hi = std::clamp(lo + 1, 0, 19);
            const float t = fidx - static_cast<float>(lo);
            const float raw = std::lerp(np.spectrum[static_cast<size_t>(lo)], np.spectrum[static_cast<size_t>(hi)], t);
            const float lvl = np.playing ? std::clamp(raw, 0.05f, 1.0f) : 0.055f;
            const float half_h = std::max(2.5f, lvl * max_half);
            const float bx = vr.left + static_cast<float>(i) * step + (step - bar_w) * 0.5f;
            if (np.playing && lvl > 0.16f) {
                brush(uiAccent(0.16f * lvl * alpha));
                target_->FillRoundedRectangle(D2D1::RoundedRect(
                    D2D1::RectF(bx - 2.0f, cy - half_h - 3.0f, bx + bar_w + 2.0f, cy + half_h + 3.0f),
                    (bar_w + 4.0f) * 0.5f, (bar_w + 4.0f) * 0.5f), solid_.Get());
            }
            brush(uiAccent((np.playing ? (0.42f + 0.58f * lvl) : 0.22f) * alpha));
            target_->FillRoundedRectangle(D2D1::RoundedRect(
                D2D1::RectF(bx, cy - half_h, bx + bar_w, cy + half_h), bar_w * 0.5f, bar_w * 0.5f), solid_.Get());
        }
    }

    const float ty = layout.titleTop();
    const float rx = rp.left + 22.0f, rw = rp.right - rp.left - 44.0f;
    textLine(np.active ? (np.buffering ? (np.ytdlp_downloading ? tr(L"Pobieranie yt-dlp…") : tr(L"Buforowanie strumienia…")) : np.title) : tr(L"Wybierz soundtrack"),
             rx, ty + 14.0f, rw, category_font_.Get(), palette::gray(0.97f, alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
    std::wstring np_sub = np.album;
    if (!np.source_label.empty()) {
        if (!np_sub.empty()) np_sub += L" · ";
        np_sub += np.source_label;
    }
    textLine(np.active ? np_sub : tr(L"YouTube OST · Steam Soundtracks"),
             rx, ty + 38.0f, rw, toast_sub_font_.Get(), palette::gray(0.66f, alpha), DWRITE_TEXT_ALIGNMENT_CENTER);

    // Seek bar (with gamepad FocusZone::seek + 36% buffered progress rail) + timestamps.
    {
        const auto pb = layout.progressBar();
        const float cy = (pb.top + pb.bottom) * 0.5f;
        const bool seek_focused = v.focus == FocusZone::seek;
        const float frac = (np.active && np.duration > 0.1) ? static_cast<float>(std::clamp(np.position / np.duration, 0.0, 1.0)) : 0.0f;
        const float buf_frac = (np.active && np.duration > 0.1) ? static_cast<float>(std::clamp(np.buffered / np.duration, static_cast<double>(frac), 1.0)) : 0.0f;
        if (seek_focused) {
            const auto pill = D2D1::RectF(pb.left - 8.0f, pb.top - 2.0f, pb.right + 8.0f, pb.bottom + 2.0f);
            brush(uiAccent(0.14f * alpha));
            target_->FillRoundedRectangle(D2D1::RoundedRect(pill, 10.0f, 10.0f), solid_.Get());
            brush(uiAccent(0.75f * alpha));
            target_->DrawRoundedRectangle(D2D1::RoundedRect(pill, 10.0f, 10.0f), solid_.Get(), 1.6f);
        }
        const float hh = seek_focused ? 3.2f : 2.5f;
        brush(color(1, 1, 1, (seek_focused ? 0.22f : 0.15f) * alpha));
        target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(pb.left, cy - hh, pb.right, cy + hh), hh, hh), solid_.Get());
        if (buf_frac > frac + 0.002f) {
            const float bx = pb.left + (pb.right - pb.left) * buf_frac;
            brush(color(1, 1, 1, 0.36f * alpha));
            target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(pb.left, cy - hh, bx, cy + hh), hh, hh), solid_.Get());
        }
        if (frac > 0.001f || seek_focused) {
            const float px = pb.left + (pb.right - pb.left) * frac;
            brush(seek_focused ? uiAccent(alpha) : palette::gray(0.96f, alpha));
            if (frac > 0.001f)
                target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(pb.left, cy - hh, px, cy + hh), hh, hh), solid_.Get());
            target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(px, cy), seek_focused ? 7.5f : 5.5f, seek_focused ? 7.5f : 5.5f), solid_.Get());
        }
        textLine(formatTime(np.position), pb.left, pb.bottom + 9, 64, toast_sub_font_.Get(), palette::gray(seek_focused ? 0.94f : 0.64f, alpha), DWRITE_TEXT_ALIGNMENT_LEADING);
        textLine(np.duration > 0.0 ? formatTime(np.duration) : L"--:--", pb.right - 64, pb.bottom + 9, 64,
                 toast_sub_font_.Get(), palette::gray(seek_focused ? 0.94f : 0.64f, alpha), DWRITE_TEXT_ALIGNMENT_TRAILING);
    }

    // Transport buttons using Launchme's native drawButton fills.
    {
        const wchar_t glyphs[6] = {
            glyph_shuffle, glyph_prev, np.playing ? glyph_pause : glyph_play,
            glyph_next, np.repeat == 2 ? glyph_repeat1 : glyph_repeat, glyph_stop
        };
        for (int i = 0; i < 6; ++i) {
            const auto br = layout.controlButton(i);
            const float cx = (br.left + br.right) * 0.5f, cy = (br.top + br.bottom) * 0.5f, rad = (br.right - br.left) * 0.5f;
            const bool focused = v.focus == FocusZone::controls && v.control_index == i;
            const bool active_toggle = (i == 0 && np.shuffle) || (i == 4 && np.repeat > 0);
            if (i == 2) {
                const auto ink = drawButton(toD2D(br), 1.0f, alpha, false);
                if (focused) {
                    brush(uiAccent(0.95f * alpha));
                    target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rad + 3.5f, rad + 3.5f), solid_.Get(), 2.2f);
                }
                if (np.buffering) desktopArc(cx, cy, 9.5f, std::fmod(elapsed_ * 4.8f, 6.2831853f), 4.4f, ink, 2.3f);
                else desktopGlyph(glyphs[i], cx, cy, 18.0f, ink);
            } else {
                const auto ink = drawButton(toD2D(br), focused ? 1.0f : 0.0f, alpha, false, active_toggle);
                desktopGlyph(glyphs[i], cx, cy, 14.0f, focused ? ink : (active_toggle ? uiAccent(alpha) : palette::gray(0.92f, alpha)));
            }
        }
    }

    // Volume slider.
    {
        const auto vb = layout.volumeBar();
        const float cy = (vb.top + vb.bottom) * 0.5f;
        const bool focused = v.focus == FocusZone::volume;
        desktopGlyph(np.volume <= 0.001f ? glyph_mute : glyph_volume, vb.left - 22, cy, 15,
                     focused ? palette::gray(0.98f, alpha) : palette::gray(0.64f, alpha));
        brush(color(1, 1, 1, (focused ? 0.22f : 0.14f) * alpha));
        target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(vb.left, cy - 3.0f, vb.right, cy + 3.0f), 3.0f, 3.0f), solid_.Get());
        const float vx = vb.left + (vb.right - vb.left) * std::clamp(np.volume, 0.0f, 1.0f);
        brush(focused ? uiAccent(alpha) : palette::gray(0.92f, alpha));
        target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(vb.left, cy - 3.0f, std::max(vb.left + 6.0f, vx), cy + 3.0f), 3.0f, 3.0f), solid_.Get());
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(vx, cy), focused ? 7.5f : 5.5f, focused ? 7.5f : 5.5f), solid_.Get());
    }
}

void Renderer::drawDesktopMusicPlayer() {
    if (!context_->music || !context_->music->open || !context_->desktop_sheet) return;
    const auto& view = *context_->desktop_sheet;
    desktop_hotspots_.clear();
    const auto sheet = desktop_ui::artworkSheet(viewport_.width, viewport_.height, sheetDock());
    drawDesktopSheetFrame(sheet, view, tr(L"Soundtracki"), false);
    desktopHot({desktop_ui::SheetHit::Kind::close}, sheet.close());

    const auto p = sheet.panel();
    const auto h = sheet.header();
    const float bottom = std::min(p.bottom, viewport_.height - (context_->music_bar.shown ? context_->music_bar.height : 0.0f));
    const Rect area{p.left, h.bottom, p.right, bottom};

    // Match Desktop Library's clean neutral dark canvas + subtle ambient game hero backdrop (zero blue tint!).
    const auto& v = *context_->music;
    if (!desktopSeamless()) {
        brush(desktop_draw::app_bg);
        target_->FillRectangle(D2D1::RectF(p.left, h.bottom, p.right, bottom), solid_.Get());
    }

    target_->PushAxisAlignedClip(toD2D(area), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    const float bf = smoothFade(v.backdrop_fade);
    const float va = smoothFade(v.view_fade);
    const bool has_backdrop = v.backdrop_slot >= 0 || (v.prev_backdrop_slot >= 0 && bf < 0.999f);
    if (v.prev_backdrop_slot >= 0 && v.prev_backdrop_slot != v.backdrop_slot && bf < 0.999f) {
        drawMusicBackdrop(v.prev_backdrop_slot, toD2D(area), 0.28f * (1.0f - bf));
    }
    if (v.backdrop_slot >= 0) {
        drawMusicBackdrop(v.backdrop_slot, toD2D(area), 0.28f * bf);
    }
    if (has_backdrop) {
        const auto bg = desktop_draw::app_bg;
        const D2D1_GRADIENT_STOP stops[] = {
            {0.0f, D2D1::ColorF(bg.r, bg.g, bg.b, 0.42f)},
            {0.48f, D2D1::ColorF(bg.r, bg.g, bg.b, 0.78f)},
            {1.0f, D2D1::ColorF(bg.r, bg.g, bg.b, 0.96f)},
        };
        Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> coll;
        Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> grad;
        if (SUCCEEDED(target_->CreateGradientStopCollection(stops, 3, &coll)) &&
            SUCCEEDED(target_->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, area.top), D2D1::Point2F(0, area.bottom)),
                coll.Get(), &grad))) {
            target_->FillRectangle(toD2D(area), grad.Get());
        }
    }
    const ScreenLayout layout{area, true};
    const auto scaledRect = [](Rect r, float sc) -> Rect {
        const float cx = (r.left + r.right) * 0.5f, cy = (r.top + r.bottom) * 0.5f;
        const float hw = (r.right - r.left) * 0.5f * sc, hh = (r.bottom - r.top) * 0.5f * sc;
        return {cx - hw, cy - hh, cx + hw, cy + hh};
    };

    // Row 1: Clean neutral search bar aligned with the left catalog column (zero blue rim).
    {
        const auto sr = layout.searchRect();
        desktopFill(sr, 8, palette::gray(1, v.search_focused ? 0.075f : 0.042f));
        if (v.search_focused) {
            desktopStroke(sr, 8, uiAccent(0.85f), 1.4f);
        } else {
            desktopStroke(sr, 8, palette::gray(1, 0.09f), 1.0f);
        }
        const float cy = (sr.top + sr.bottom) * 0.5f;
        desktopGlyph(glyph_search, sr.left + 17.0f, cy, 13.5f, palette::muted());
        const float tx = sr.left + 36.0f;
        const float text_end = v.query.empty() ? sr.right - 12.0f : layout.searchClearRect().left - 4.0f;
        const float tw = std::max(40.0f, text_end - tx);
        if (v.query.empty()) {
            textLine(tr(L"Szukaj gry, soundtracku lub wklej link YouTube…"), tx, cy, tw, desktop_font_.Get(),
                     palette::muted(0.85f), DWRITE_TEXT_ALIGNMENT_LEADING);
        } else {
            textLine(v.search_focused && v.caret_on ? (v.query + L"│") : v.query, tx, cy, tw, desktop_font_.Get(),
                     palette::text(), DWRITE_TEXT_ALIGNMENT_LEADING);
            const auto cr = layout.searchClearRect();
            desktopFill(cr, 6, palette::gray(1, 0.07f));
            desktopGlyph(glyph_close, (cr.left + cr.right) * 0.5f, cy, 10.0f, palette::muted());
        }
    }

    // Left Column: Clean frameless canvas (matches Desktop Library & Screenshots — no outer box around the grid!).
    const auto lp = layout.leftPane();
    const bool desk_pane_fading = v.view_fade < 0.999f;
    if (desk_pane_fading) {
        const auto lb = D2D1::RectF(lp.left - 24.0f, lp.top - 24.0f, lp.right + 24.0f, lp.bottom + 24.0f);
        target_->PushLayer(D2D1::LayerParameters(lb, nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                                 D2D1::IdentityMatrix(), smoothFade(v.view_fade)), nullptr);
    }

    if (v.in_album) {
        // Compact album header: Back arrow + small square cover + title/subtitle + compact icon actions.
        const bool steam_inst = v.album_steam_installable;
        const bool can_switch_yt = v.album_can_switch_yt;
        const auto back_r = layout.albumBackBtn();
        const float back_hv = smoothHover(0x6D0600u, v.hover_part == 7 && v.hover_index == 20);
        desktopFill(back_r, 8, palette::gray(1, 0.05f + 0.05f * back_hv));
        desktopStroke(back_r, 8, palette::gray(1, 0.08f + 0.08f * back_hv), 1.0f);
        drawBackArrow(toD2D(back_r), palette::text(), 6.0f);

        const auto cov = layout.albumCover();
        drawMusicCoverRounded(v.album_cover_slot, toD2D(cov), 8.0f);
        desktopStroke(cov, 8.0f, palette::gray(1, 0.09f), 1.0f);

        const auto fav_r = layout.albumFavoriteBtn(can_switch_yt);
        const float action_left = v.album_has_game ? layout.albumGameBtn(can_switch_yt).left : fav_r.left;
        const float tx = cov.right + 14.0f;
        const float tw = std::max(80.0f, action_left - 14.0f - tx);
        textLine(v.album_title, tx, cov.top + 20.0f, tw, desktop_title_font_.Get(), palette::text(), DWRITE_TEXT_ALIGNMENT_LEADING);
        std::wstring sub = v.album_subtitle;
        if (steam_inst) {
            if (!sub.empty()) sub += L" · ";
            sub += tr(L"Do instalacji");
        } else if (!v.tracks.empty()) {
            if (!sub.empty()) sub += L" · ";
            sub += std::to_wstring(v.tracks.size()) + L" " + std::wstring(tr(L"utworów"));
        }
        textLine(sub, tx, cov.top + 44.0f, tw, desktop_font_.Get(), palette::muted(), DWRITE_TEXT_ALIGNMENT_LEADING);

        // Compact header actions on the right: [Game] + [Star] + [Źródło].
        if (v.album_has_game) {
            const auto game_r = layout.albumGameBtn(can_switch_yt);
            const float hv = smoothHover(0x6D0603u, v.hover_part == 7 && v.hover_index == 24);
            desktopFill(game_r, 8, palette::gray(1, 0.05f + 0.055f * hv));
            desktopStroke(game_r, 8, palette::gray(1, 0.08f + 0.08f * hv), 1.0f);
            desktopGlyph(glyph_game, (game_r.left + game_r.right) * 0.5f, (game_r.top + game_r.bottom) * 0.5f, 14.0f,
                         palette::text(0.85f + 0.15f * hv));
        }
        {
            const float hv = smoothHover(0x6D0601u, v.hover_part == 7 && v.hover_index == 21);
            desktopFill(fav_r, 8, palette::gray(1, 0.05f + 0.055f * hv));
            desktopStroke(fav_r, 8, palette::gray(1, 0.08f + 0.08f * hv), 1.0f);
            desktopGlyph(v.album_favorite ? glyph_star_on : glyph_star_off,
                         (fav_r.left + fav_r.right) * 0.5f, (fav_r.top + fav_r.bottom) * 0.5f, 14.0f,
                         v.album_favorite ? color(1.0f, 0.84f, 0.30f, 0.96f) : palette::text(0.85f + 0.15f * hv));
        }
        if (can_switch_yt) {
            const auto src_r = layout.albumSourceBtn();
            const float hv = smoothHover(0x6D0602u, v.hover_part == 7 && v.hover_index == 22);
            desktopFill(src_r, 8, palette::gray(1, 0.05f + 0.055f * hv));
            desktopStroke(src_r, 8, palette::gray(1, 0.08f + 0.08f * hv), 1.0f);
            const float cy = (src_r.top + src_r.bottom) * 0.5f;
            desktopGlyph(glyph_switch, src_r.left + 16.0f, cy, 12.0f, palette::text(0.82f + 0.18f * hv));
            textLine(tr(L"Źródło"), src_r.left + 28.0f, cy, src_r.right - src_r.left - 34.0f,
                     desktop_small_font_.Get(), palette::text(0.90f + 0.10f * hv), DWRITE_TEXT_ALIGNMENT_LEADING);
        }
        if (steam_inst) {
            const wchar_t* install_labels[2] = { tr(L"Zainstaluj ze Steam"), tr(L"Słuchaj z YouTube") };
            for (int i = 0; i < 2; ++i) {
                const auto br = layout.albumInstallBtn(i);
                const bool primary = (i == 0);
                desktopFill(br, 8, primary ? uiAccent(0.92f) : palette::gray(1, 0.055f));
                if (!primary) desktopStroke(br, 8, palette::gray(1, 0.09f), 1.0f);
                textLine(install_labels[i], br.left + 8, (br.top + br.bottom) * 0.5f,
                         br.right - br.left - 16, desktop_button_font_.Get(),
                         primary ? buttonInk(1.0f, true, 1.0f) : palette::text(), DWRITE_TEXT_ALIGNMENT_CENTER);
            }
        }

        const auto t_area = layout.trackListArea(steam_inst);
        brush(palette::gray(1, 0.07f));
        target_->FillRectangle(D2D1::RectF(lp.left, t_area.top - 7.0f, lp.right, t_area.top - 6.0f), solid_.Get());

        target_->PushAxisAlignedClip(toD2D(t_area), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        if (v.album_loading) {
            desktopArc(t_area.left + 14.0f, t_area.top + 26.0f, 8.0f, std::fmod(elapsed_ * 4.8f, 6.2831853f), 4.4f, uiAccent(1.0f), 2.0f);
            textLine(v.status.empty() ? std::wstring(tr(L"Wczytywanie…")) : v.status,
                     t_area.left + 32, t_area.top + 26, t_area.right - t_area.left - 44, desktop_font_.Get(),
                     palette::muted(), DWRITE_TEXT_ALIGNMENT_LEADING);
        } else if (v.tracks.empty()) {
            textLine(v.status.empty() ? std::wstring(tr(L"Brak utworów do wyświetlenia.")) : v.status,
                     t_area.left + 4, t_area.top + 26, t_area.right - t_area.left - 12, desktop_font_.Get(),
                     v.status_error ? palette::danger() : palette::muted(), DWRITE_TEXT_ALIGNMENT_LEADING);
        } else {
            for (size_t i = 0; i < v.tracks.size(); ++i) {
                const auto r = layout.trackRow(i, v.track_scroll, steam_inst);
                if (r.bottom < t_area.top || r.top > t_area.bottom) continue;
                const auto& t = v.tracks[i];
                const bool hovered = v.hover_part == 2 && v.hover_index == static_cast<int>(i);
                const Rect row_r{r.left, r.top + 1, r.right, r.bottom - 1};
                if (hovered || t.playing || t.loading) desktopFill(row_r, 8, (t.playing || t.loading) ? uiAccent(0.14f) : palette::gray(1, 0.055f));
                const float cy = (r.top + r.bottom) * 0.5f;
                if (t.loading) {
                    desktopArc(r.left + 21.0f, cy, 6.8f, std::fmod(elapsed_ * 5.2f, 6.2831853f), 4.3f, uiAccent(1.0f), 1.9f);
                } else if (t.playing) {
                    for (int b = 0; b < 3; ++b) {
                        const float lvl = 0.25f + 0.75f * std::max(0.1f, v.now.spectrum[static_cast<size_t>(b * 4 + 2)]);
                        const float bar_h = 4.0f + lvl * 11.0f;
                        brush(uiAccent(0.95f));
                        target_->FillRoundedRectangle(D2D1::RoundedRect(
                            D2D1::RectF(r.left + 13 + b * 4.5f, cy + 6.5f - bar_h, r.left + 15.8f + b * 4.5f, cy + 6.5f), 1.4f, 1.4f), solid_.Get());
                    }
                } else {
                    textLine(std::to_wstring(i + 1), r.left + 8, cy, 26, desktop_small_font_.Get(), palette::muted(), DWRITE_TEXT_ALIGNMENT_CENTER);
                }
                textLine(t.title, r.left + 40, cy, std::max(60.0f, r.right - r.left - 110),
                         desktop_font_.Get(), t.playing ? uiAccent(1.0f) : palette::text(), DWRITE_TEXT_ALIGNMENT_LEADING);
                if (!t.duration_text.empty())
                    textLine(t.duration_text, r.right - 62, cy, 54, desktop_small_font_.Get(), palette::muted(), DWRITE_TEXT_ALIGNMENT_TRAILING);
            }
        }
        target_->PopAxisAlignedClip();
    } else {
        // Row 2: Neutral Library-style filter chips + sort pill right above the grid (zero blue tint!).
        if (!v.showing_yt_results) {
            for (int i = 0; i < filter_count; ++i) {
                const auto r = layout.filterChipRect(i);
                const bool selected = static_cast<int>(v.filter) == i;
                const bool hovered = v.hover_part == 3 && v.hover_index == i;
                const float rad = (r.bottom - r.top) * 0.5f;
                if (selected) {
                    desktopFill(r, rad, uiAccent(0.16f));
                    desktopStroke(r, rad, uiAccent(0.62f), 1.1f);
                } else {
                    desktopFill(r, rad, palette::gray(1, hovered ? 0.08f : 0.042f));
                    desktopStroke(r, rad, palette::gray(1, hovered ? 0.14f : 0.08f), 1.0f);
                }
                textLine(filterLabel(static_cast<Filter>(i)), r.left + 8, (r.top + r.bottom) * 0.5f, r.right - r.left - 16,
                         desktop_small_font_.Get(), selected ? palette::text() : palette::muted(hovered ? 1.0f : 0.90f), DWRITE_TEXT_ALIGNMENT_CENTER);
            }
            const bool has_sort = v.filter == Filter::all || v.filter == Filter::steam_ost;
            if (has_sort) {
                const auto sbr = layout.sortButtonRect(true);
                if (sbr.right > sbr.left) {
                    const bool s_hovered = v.hover_part == 4;
                    desktopFill(sbr, 8, palette::gray(1, s_hovered ? 0.08f : 0.042f));
                    desktopStroke(sbr, 8, palette::gray(1, s_hovered ? 0.14f : 0.08f), 1.0f);
                    const float cy = (sbr.top + sbr.bottom) * 0.5f;
                    desktopGlyph(glyph_sort, sbr.left + 15.0f, cy, 12.0f, palette::muted(s_hovered ? 1.0f : 0.85f));
                    textLine(sortLabel(v.sort_mode), sbr.left + 29.0f, cy, sbr.right - sbr.left - 37.0f,
                             desktop_small_font_.Get(), palette::text(), DWRITE_TEXT_ALIGNMENT_LEADING);
                }
            }
        }

        const auto g_area = v.showing_yt_results ? lp : layout.gridArea();
        const D2D1_RECT_F clip_r = D2D1::RectF(g_area.left - 12.0f, g_area.top - 12.0f, g_area.right + 12.0f, g_area.bottom);
        target_->PushAxisAlignedClip(clip_r, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        if (v.showing_yt_results) {
            const auto bk = layout.ytResultsBackRect();
            desktopFill(bk, 8, palette::gray(1, 0.055f));
            desktopStroke(bk, 8, palette::gray(1, 0.09f), 1.0f);
            drawBackArrow(D2D1::RectF(bk.left + 6, bk.top, bk.left + 28, bk.bottom), palette::text(), 5.0f);
            textLine(tr(L"Wróć do katalogu"), bk.left + 32, (bk.top + bk.bottom) * 0.5f, bk.right - bk.left - 38,
                     desktop_button_font_.Get(), palette::text(), DWRITE_TEXT_ALIGNMENT_LEADING);
        }
        if (v.searching_yt) {
            const float sy = v.showing_yt_results ? layout.ytResultsBackRect().bottom + 30.0f : g_area.top + 26.0f;
            desktopArc(g_area.left + 14.0f, sy, 8.0f, std::fmod(elapsed_ * 4.8f, 6.2831853f), 4.4f, uiAccent(1.0f), 2.0f);
            textLine(v.ytdlp_downloading ? tr(L"Pobieranie yt-dlp…") : tr(L"Szukanie na YouTube…"), g_area.left + 32.0f, sy, g_area.right - g_area.left - 44.0f,
                     desktop_font_.Get(), palette::muted(), DWRITE_TEXT_ALIGNMENT_LEADING);
        } else if (v.catalog_count == 0) {
            const std::wstring msg = !v.status.empty() ? v.status :
                                     v.filter == Filter::steam_ost ? std::wstring(tr(L"Nie znaleziono soundtracków Steam na tym komputerze.")) :
                                     v.filter == Filter::favorites ? std::wstring(tr(L"Brak ulubionych soundtracków. Dodaj gwiazdkę przy wybranym OST.")) :
                                     v.filter == Filter::recent_listened ? std::wstring(tr(L"Brak ostatnio słuchanych soundtracków.")) :
                                     std::wstring(tr(L"Brak gier pasujących do filtra."));
            const float my = v.showing_yt_results ? layout.ytResultsBackRect().bottom + 28.0f : g_area.top + 22.0f;
            textLine(msg, g_area.left + 4, my, g_area.right - g_area.left - 12, desktop_font_.Get(), palette::muted(), DWRITE_TEXT_ALIGNMENT_LEADING);
        } else if (v.showing_yt_results) {
            for (size_t i = v.catalog_first; i < v.catalog_first + v.catalog.size(); ++i) {
                const auto r = layout.searchResultRow(i, v.catalog_scroll);
                if (r.bottom < clip_r.top || r.top > clip_r.bottom) continue;
                const auto& item = v.catalog[i - v.catalog_first];
                const bool hovered = v.hover_part == 1 && v.hover_index == static_cast<int>(i);
                desktopFill(r, 10, palette::gray(1, hovered ? 0.075f : 0.03f));
                if (hovered) desktopStroke(r, 10, palette::gray(1, 0.12f), 1.0f);
                const float cy = (r.top + r.bottom) * 0.5f;
                desktopGlyph(glyph_music, r.left + 22, cy, 15, item.is_playlist ? uiAccent(0.95f) : palette::muted());
                textLine(item.title, r.left + 44, cy - 9, r.right - r.left - 110, desktop_strong_font_.Get(), palette::text(), DWRITE_TEXT_ALIGNMENT_LEADING);
                textLine(item.subtitle, r.left + 44, cy + 10, r.right - r.left - 110, desktop_small_font_.Get(), palette::muted(), DWRITE_TEXT_ALIGNMENT_LEADING);
                if (item.is_playlist) {
                    const Rect badge{r.right - 56, cy - 10, r.right - 12, cy + 10};
                    desktopFill(badge, 10, uiAccent(0.20f));
                    textLine(L"OST", badge.left, cy, badge.right - badge.left, desktop_small_font_.Get(), palette::text(), DWRITE_TEXT_ALIGNMENT_CENTER);
                }
            }
        } else {
            // Library-style square cover tiles: direct scaled rect (zero shadow-cache flicker!) + native glow!
            auto drawDesktopTile = [&](size_t i) {
                const auto r = layout.catalogCard(i, v.catalog_scroll);
                if (r.bottom < clip_r.top || r.top > clip_r.bottom) return;
                const auto& item = v.catalog[i - v.catalog_first];
                const bool hovered = v.hover_part == 1 && v.hover_index == static_cast<int>(i);
                const float hv = smoothHover(0x6D0200u + static_cast<uint64_t>(i), hovered);
                const float side = r.right - r.left;
                const Rect base_rect{r.left, r.top, r.left + side, r.top + side};
                const Rect cov_rect = hv > 0.004f ? scaledRect(base_rect, 1.0f + 0.032f * hv) : base_rect;
                const bool installable = item.steam_ost && !item.steam_installed;

                if (cover_art_glow_ && hv > 0.004f && item.cover_slot >= 0 &&
                    static_cast<size_t>(item.cover_slot) < music_covers_.size() &&
                    music_covers_[static_cast<size_t>(item.cover_slot)].bitmap) {
                    drawArtGlow(music_covers_[static_cast<size_t>(item.cover_slot)], toD2D(cov_rect),
                                hv * va * std::min(0.75f, 0.40f + 0.30f * glowAlpha()));
                }
                if (hv > 0.004f) desktopShadow(cov_rect, 10.0f, 0.85f * hv * va);
                drawMusicCoverRounded(item.cover_slot, toD2D(cov_rect), 10.0f, (installable ? 0.72f : 1.0f) * va);
                if (hv > 0.004f) {
                    desktopFill(cov_rect, 10.0f, color(1, 1, 1, 0.045f * hv * va));
                    desktopCornerGlow(cov_rect, 10.0f, hv * va);
                }
                if (item.playing_now) {
                    desktopStroke(cov_rect, 10.0f, uiAccent(0.88f * va), 1.8f);
                } else if (hv > 0.004f) {
                    desktopStroke(cov_rect, 10.0f, palette::gray(1, (0.10f + 0.30f * hv) * va), 1.0f + 0.6f * hv);
                } else {
                    desktopStroke(cov_rect, 10.0f, palette::gray(1, 0.08f * va), 1.0f);
                }
                if (item.steam_ost) {
                    const std::wstring badge_lbl = installable ? std::wstring(tr(L"Do instalacji")) : std::wstring(L"Steam OST");
                    const float bw = std::min(side - 14.0f, std::ceil(textAdvance(badge_lbl, desktop_small_font_.Get())) + 28.0f);
                    const Rect b{cov_rect.left + 7, cov_rect.top + 7, cov_rect.left + 7 + bw, cov_rect.top + 25};
                    desktopFill(b, 9, color(0.03f, 0.035f, 0.045f, 0.86f * va));
                    desktopGlyph(installable ? glyph_download : glyph_music, b.left + 11.0f, (b.top + b.bottom) * 0.5f, 9.5f,
                                 installable ? palette::gray(0.92f, va) : uiAccent(va));
                    textLine(badge_lbl, b.left + 20.0f, (b.top + b.bottom) * 0.5f, b.right - b.left - 24.0f,
                             desktop_small_font_.Get(), installable ? palette::gray(0.92f, va) : palette::gray(0.97f, va), DWRITE_TEXT_ALIGNMENT_LEADING);
                }
                if (item.favorite)
                    desktopGlyph(glyph_star_on, cov_rect.right - 13, cov_rect.top + 13, 12, color(1.0f, 0.84f, 0.30f, 0.95f * va));
                textLine(item.title, r.left + 1.0f, base_rect.bottom + 15.0f + 3.0f * hv, side - 2.0f, desktop_strong_font_.Get(),
                         item.playing_now ? uiAccent(va) : palette::text(va), DWRITE_TEXT_ALIGNMENT_LEADING);
                textLine(item.subtitle, r.left + 1.0f, base_rect.bottom + 33.0f + 3.0f * hv, side - 2.0f, desktop_small_font_.Get(),
                         palette::muted(va), DWRITE_TEXT_ALIGNMENT_LEADING);
            };
            int top_tile = -1;
            for (size_t i = v.catalog_first; i < v.catalog_first + v.catalog.size(); ++i) {
                if (v.hover_part == 1 && v.hover_index == static_cast<int>(i)) { top_tile = static_cast<int>(i); continue; }
                drawDesktopTile(i);
            }
            if (top_tile >= 0) drawDesktopTile(static_cast<size_t>(top_tile));
        }
        if (!v.showing_yt_results && !v.searching_yt && !v.query.empty()) {
            const auto bn = layout.ytSearchBannerRect(v.catalog_count, v.catalog_scroll);
            if (bn.bottom >= clip_r.top && bn.top <= clip_r.bottom) {
                desktopFill(bn, 9, uiAccent(0.14f));
                desktopStroke(bn, 9, uiAccent(0.45f), 1.0f);
                const float cy = (bn.top + bn.bottom) * 0.5f;
                desktopGlyph(glyph_search, bn.left + 18.0f, cy, 13.0f, uiAccent(1.0f));
                textLine(std::wstring(tr(L"Szukaj na YouTube: ")) + L"„" + v.query + L"”", bn.left + 34.0f, cy,
                         bn.right - bn.left - 48.0f, desktop_button_font_.Get(), palette::text(), DWRITE_TEXT_ALIGNMENT_LEADING);
            }
        }
        target_->PopAxisAlignedClip();
    }
    if (desk_pane_fading) target_->PopLayer();

    // Right pane (Docked Spotify / desktop_pane_renderer style — clean 1px hairline divider, ZERO blue card box!).
    const auto rp = layout.rightPane();
    if (!desktopSeamless()) {
        brush(palette::gray(1, 0.018f));
        target_->FillRectangle(toD2D(rp), solid_.Get());
    }
    brush(palette::gray(1, 0.07f));
    target_->FillRectangle(D2D1::RectF(rp.left, rp.top, rp.left + 1.0f, rp.bottom), solid_.Get());

    const auto& np = v.now;
    const auto nc = layout.nowCover();
    const float nc_hv = smoothHover(0x6D0604u, np.active && v.hover_part == 7 && v.hover_index == 25);
    if (cover_art_glow_ && np.active && np.cover_slot >= 0 &&
        static_cast<size_t>(np.cover_slot) < music_covers_.size() &&
        music_covers_[static_cast<size_t>(np.cover_slot)].bitmap) {
        drawArtGlow(music_covers_[static_cast<size_t>(np.cover_slot)], toD2D(nc),
                    std::min(0.65f, 0.32f + 0.25f * glowAlpha() + 0.12f * nc_hv));
    }
    desktopShadow(nc, 12.0f, 0.70f + 0.25f * nc_hv);
    drawMusicCoverRounded(np.cover_slot, toD2D(nc), 12.0f);
    desktopStroke(nc, 12.0f, palette::gray(1, 0.08f + 0.20f * nc_hv), 1.0f + 0.4f * nc_hv);

    // 24-band live visualizer with generous height and subtle active glow.
    {
        const auto vr = layout.visualizerRect();
        constexpr int bars = 24;
        const float step = (vr.right - vr.left) / static_cast<float>(bars);
        const float bar_w = std::max(3.0f, step * 0.50f);
        const float cy = (vr.top + vr.bottom) * 0.5f;
        const float max_half = (vr.bottom - vr.top) * 0.48f;
        for (int i = 0; i < bars; ++i) {
            const float dist = std::abs((static_cast<float>(i) + 0.5f) / static_cast<float>(bars) - 0.5f) * 2.0f;
            const float fidx = dist * 19.0f;
            const int lo = std::clamp(static_cast<int>(fidx), 0, 19);
            const int hi = std::clamp(lo + 1, 0, 19);
            const float t = fidx - static_cast<float>(lo);
            const float raw = std::lerp(np.spectrum[static_cast<size_t>(lo)], np.spectrum[static_cast<size_t>(hi)], t);
            const float lvl = np.playing ? std::clamp(raw, 0.05f, 1.0f) : 0.055f;
            const float half_h = std::max(2.0f, lvl * max_half);
            const float bx = vr.left + static_cast<float>(i) * step + (step - bar_w) * 0.5f;
            if (np.playing && lvl > 0.16f) {
                brush(uiAccent(0.14f * lvl));
                target_->FillRoundedRectangle(D2D1::RoundedRect(
                    D2D1::RectF(bx - 1.5f, cy - half_h - 2.5f, bx + bar_w + 1.5f, cy + half_h + 2.5f),
                    (bar_w + 3.0f) * 0.5f, (bar_w + 3.0f) * 0.5f), solid_.Get());
            }
            brush(uiAccent(np.playing ? (0.42f + 0.58f * lvl) : 0.20f));
            target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(bx, cy - half_h, bx + bar_w, cy + half_h), bar_w * 0.5f, bar_w * 0.5f), solid_.Get());
        }
    }

    const float ty = layout.titleTop(), rx = rp.left + 20.0f, rw = rp.right - rp.left - 40.0f;
    textLine(np.active ? (np.buffering ? (np.ytdlp_downloading ? tr(L"Pobieranie yt-dlp…") : tr(L"Buforowanie strumienia…")) : np.title) : tr(L"Wybierz soundtrack"),
             rx, ty + 12.0f, rw, desktop_title_font_.Get(), palette::text(), DWRITE_TEXT_ALIGNMENT_CENTER);
    std::wstring np_sub = np.album;
    if (!np.source_label.empty()) {
        if (!np_sub.empty()) np_sub += L" · ";
        np_sub += np.source_label;
    }
    textLine(np.active ? np_sub : tr(L"YouTube OST · Steam Soundtracks"),
             rx, ty + 35.0f, rw, desktop_small_font_.Get(), palette::muted(), DWRITE_TEXT_ALIGNMENT_CENTER);

    {
        const auto pb = layout.progressBar();
        const float cy = (pb.top + pb.bottom) * 0.5f;
        const bool seek_focused = v.focus == FocusZone::seek;
        const float frac = (np.active && np.duration > 0.1) ? static_cast<float>(std::clamp(np.position / np.duration, 0.0, 1.0)) : 0.0f;
        const float buf_frac = (np.active && np.duration > 0.1) ? static_cast<float>(std::clamp(np.buffered / np.duration, static_cast<double>(frac), 1.0)) : 0.0f;
        if (seek_focused) {
            const Rect pill{pb.left - 7.0f, pb.top - 1.0f, pb.right + 7.0f, pb.bottom + 1.0f};
            desktopFill(pill, 9.0f, uiAccent(0.12f));
            desktopStroke(pill, 9.0f, uiAccent(0.70f), 1.4f);
        }
        const float hh = seek_focused ? 2.6f : 2.0f;
        brush(color(1, 1, 1, seek_focused ? 0.20f : 0.13f));
        target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(pb.left, cy - hh, pb.right, cy + hh), hh, hh), solid_.Get());
        if (buf_frac > frac + 0.002f) {
            const float bx = pb.left + (pb.right - pb.left) * buf_frac;
            brush(color(1, 1, 1, 0.36f));
            target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(pb.left, cy - hh, bx, cy + hh), hh, hh), solid_.Get());
        }
        if (frac > 0.001f || seek_focused) {
            const float px = pb.left + (pb.right - pb.left) * frac;
            brush(seek_focused ? uiAccent(1.0f) : palette::gray(0.95f));
            if (frac > 0.001f)
                target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(pb.left, cy - hh, px, cy + hh), hh, hh), solid_.Get());
            target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(px, cy), seek_focused ? 6.0f : 4.5f, seek_focused ? 6.0f : 4.5f), solid_.Get());
        }
        textLine(formatTime(np.position), pb.left, pb.bottom + 8, 56, desktop_small_font_.Get(), seek_focused ? palette::text() : palette::muted(), DWRITE_TEXT_ALIGNMENT_LEADING);
        textLine(np.duration > 0.0 ? formatTime(np.duration) : L"--:--", pb.right - 56, pb.bottom + 8, 56, desktop_small_font_.Get(), seek_focused ? palette::text() : palette::muted(), DWRITE_TEXT_ALIGNMENT_TRAILING);
    }

    // Clean Spotify-style transport: solid light Play circle; secondary controls stay frameless at rest with hover plate!
    const wchar_t glyphs[6] = { glyph_shuffle, glyph_prev, np.playing ? glyph_pause : glyph_play, glyph_next, np.repeat == 2 ? glyph_repeat1 : glyph_repeat, glyph_stop };
    for (int i = 0; i < 6; ++i) {
        const auto br = layout.controlButton(i);
        const float cx = (br.left + br.right) * 0.5f, cy = (br.top + br.bottom) * 0.5f, rad = (br.right - br.left) * 0.5f;
        const bool active_toggle = (i == 0 && np.shuffle) || (i == 4 && np.repeat > 0);
        const float hv = smoothHover(0x6D0700u + static_cast<uint64_t>(i), v.hover_part == 7 && v.hover_index == i);
        if (i == 2) {
            brush(palette::gray(0.95f + 0.05f * hv));
            target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rad + 1.0f * hv, rad + 1.0f * hv), solid_.Get());
            const auto ink = palette::gray(0.06f);
            if (np.buffering) desktopArc(cx, cy, 8.0f, std::fmod(elapsed_ * 4.8f, 6.2831853f), 4.4f, ink, 2.0f);
            else desktopGlyph(glyphs[i], cx, cy, 15.0f, ink);
        } else {
            if (active_toggle || hv > 0.004f) {
                brush(active_toggle ? uiAccent(0.14f + 0.08f * hv) : color(1, 1, 1, 0.09f * hv));
                target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rad, rad), solid_.Get());
            }
            desktopGlyph(glyphs[i], cx, cy, 13.5f, active_toggle ? uiAccent(1.0f) : palette::text(0.82f + 0.18f * hv));
        }
    }

    {
        const auto vb = layout.volumeBar();
        const float cy = (vb.top + vb.bottom) * 0.5f;
        desktopGlyph(np.volume <= 0.001f ? glyph_mute : glyph_volume, vb.left - 20, cy, 13, palette::muted());
        brush(color(1, 1, 1, 0.13f));
        target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(vb.left, cy - 2.0f, vb.right, cy + 2.0f), 2.0f, 2.0f), solid_.Get());
        const float vx = vb.left + (vb.right - vb.left) * std::clamp(np.volume, 0.0f, 1.0f);
        brush(palette::gray(0.92f));
        target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(vb.left, cy - 2.0f, vx, cy + 2.0f), 2.0f, 2.0f), solid_.Get());
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(vx, cy), 4.2f, 4.2f), solid_.Get());
    }

    target_->PopAxisAlignedClip();
}

// Spotify-style bottom Now Playing bar across the foot of the Desktop window (clean solid dark bar, no TV glass tint).
void Renderer::drawDesktopMusicBar() {
    const auto& bar = context_->music_bar;
    if (!bar.shown) return;
    const DesktopBarLayout layout{{0.0f, viewport_.height - bar.height, viewport_.width, viewport_.height}};
    const auto& np = bar.now;

    // Clean, solid neutral dark bar (never frosted TV glass or blue-tinted border).
    brush(desktop_draw::app_bg);
    target_->FillRectangle(toD2D(layout.bounds), solid_.Get());
    brush(palette::gray(1, 0.025f));
    target_->FillRectangle(toD2D(layout.bounds), solid_.Get());
    brush(palette::gray(1, 0.09f));
    target_->FillRectangle(D2D1::RectF(0.0f, layout.bounds.top, viewport_.width, layout.bounds.top + 1.0f), solid_.Get());

    // Left: Cover + Title + Album + mini 6-bar visualizer.
    const auto cov = layout.coverArea();
    drawMusicCoverRounded(np.cover_slot, toD2D(cov), 7.0f);
    const auto info = layout.infoArea();
    const float tx = cov.right + 12.0f;
    const float tw = std::max(60.0f, info.right - tx - 48.0f);
    textLine(np.buffering ? (np.ytdlp_downloading ? tr(L"Pobieranie yt-dlp…") : tr(L"Buforowanie…")) : np.title, tx, layout.bounds.top + 23.0f, tw, desktop_strong_font_.Get(), palette::text(), DWRITE_TEXT_ALIGNMENT_LEADING);
    textLine(np.album, tx, layout.bounds.top + 43.0f, tw, desktop_small_font_.Get(), palette::muted(), DWRITE_TEXT_ALIGNMENT_LEADING);
    if (np.playing) {
        const float vx0 = info.right - 36.0f, vy = layout.bounds.top + 34.0f;
        for (int b = 0; b < 6; ++b) {
            const float lvl = std::clamp(np.spectrum[static_cast<size_t>(b * 3)], 0.08f, 1.0f);
            const float h = 3.0f + lvl * 13.0f;
            brush(uiAccent(0.85f));
            target_->FillRoundedRectangle(D2D1::RoundedRect(
                D2D1::RectF(vx0 + b * 4.5f, vy - h * 0.5f, vx0 + b * 4.5f + 2.4f, vy + h * 0.5f), 1.2f, 1.2f), solid_.Get());
        }
    }

    // Center: Transport buttons + Seek bar.
    const wchar_t glyphs[5] = { glyph_shuffle, glyph_prev, np.playing ? glyph_pause : glyph_play, glyph_next, np.repeat == 2 ? glyph_repeat1 : glyph_repeat };
    for (int i = 0; i < 5; ++i) {
        const auto br = layout.transportButton(i);
        const float cx = (br.left + br.right) * 0.5f, cy = (br.top + br.bottom) * 0.5f, rad = (br.right - br.left) * 0.5f;
        const bool hovered = bar.hover_button == i;
        const bool active_t = (i == 0 && np.shuffle) || (i == 4 && np.repeat > 0);
        if (i == 2) {
            brush(uiAccent(hovered ? 1.0f : 0.92f));
            target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rad, rad), solid_.Get());
            const auto ink = buttonInk(1.0f, true, 1.0f);
            if (np.buffering) desktopArc(cx, cy, 6.8f, std::fmod(elapsed_ * 4.8f, 6.2831853f), 4.4f, ink, 1.9f);
            else desktopGlyph(glyphs[i], cx, cy, 13, ink);
        } else {
            if (hovered) {
                brush(color(1, 1, 1, 0.10f));
                target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rad, rad), solid_.Get());
            }
            desktopGlyph(glyphs[i], cx, cy, 12, active_t ? uiAccent(1.0f) : palette::text(hovered ? 1.0f : 0.78f));
        }
    }
    {
        const auto sb = layout.seekBar();
        const float cy = (sb.top + sb.bottom) * 0.5f;
        const float frac = np.duration > 0.1 ? static_cast<float>(std::clamp(np.position / np.duration, 0.0, 1.0)) : 0.0f;
        const float buf_frac = np.duration > 0.1 ? static_cast<float>(std::clamp(np.buffered / np.duration, static_cast<double>(frac), 1.0)) : 0.0f;
        brush(color(1, 1, 1, 0.15f));
        target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(sb.left, cy - 2, sb.right, cy + 2), 2, 2), solid_.Get());
        if (buf_frac > frac + 0.002f) {
            const float bx = sb.left + (sb.right - sb.left) * buf_frac;
            brush(color(1, 1, 1, 0.36f));
            target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(sb.left, cy - 2, bx, cy + 2), 2, 2), solid_.Get());
        }
        if (frac > 0.001f) {
            const float px = sb.left + (sb.right - sb.left) * frac;
            brush(uiAccent(0.95f));
            target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(sb.left, cy - 2, px, cy + 2), 2, 2), solid_.Get());
            if (bar.hover_button == 6) target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(px, cy), 4.5f, 4.5f), solid_.Get());
        }
        textLine(formatTime(np.position), sb.left - 44, cy, 38, desktop_small_font_.Get(), palette::muted(), DWRITE_TEXT_ALIGNMENT_TRAILING);
        textLine(np.duration > 0.0 ? formatTime(np.duration) : L"--:--", sb.right + 6, cy, 42, desktop_small_font_.Get(), palette::muted(), DWRITE_TEXT_ALIGNMENT_LEADING);
    }

    // Right: Volume slider + Close/Stop button.
    {
        const auto vb = layout.volumeBar();
        const float cy = (vb.top + vb.bottom) * 0.5f;
        desktopGlyph(np.volume <= 0.001f ? glyph_mute : glyph_volume, vb.left - 18, cy, 13, palette::muted());
        brush(color(1, 1, 1, 0.15f));
        target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(vb.left, cy - 2, vb.right, cy + 2), 2, 2), solid_.Get());
        const float vx = vb.left + (vb.right - vb.left) * std::clamp(np.volume, 0.0f, 1.0f);
        brush(uiAccent(0.9f));
        target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(vb.left, cy - 2, vx, cy + 2), 2, 2), solid_.Get());
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(vx, cy), 4.0f, 4.0f), solid_.Get());

        const auto cb = layout.closeButton();
        if (bar.hover_button == 8) desktopFill(cb, 6, color(1, 1, 1, 0.10f));
        desktopGlyph(glyph_close, (cb.left + cb.right) * 0.5f, (cb.top + cb.bottom) * 0.5f, 11, palette::muted());
    }
}
