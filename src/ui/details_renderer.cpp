// The game's page (Szczegóły), after the PS5 game hub: its picture over the whole screen under a
// shade, its logo (or title) with a line of facts and the rating, one row of pill buttons with a
// white pill gliding to the focus, and frosted cards at the bottom (description, facts,
// achievements, the plugin's comparison). Geometry: ui/game_details_layout.hpp.
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "game_details_layout.hpp"
#include "../library/steam_stats.hpp"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <initializer_list>
#include <numbers>
#include <optional>

using Microsoft::WRL::ComPtr;

namespace {
using palette::gray;
using render_detail::box;
using render_detail::upper;
// The year of a release date in any format ("12 Mar, 2019", "2019-03-12"); the date itself otherwise.
std::wstring releaseYear(const std::wstring& date) {
    for (size_t i = date.size(); i >= 4; --i) {
        const auto start = i - 4;
        bool digits = true;
        for (size_t j = start; j < i; ++j) digits = digits && std::iswdigit(date[j]);
        const bool alone = (start == 0 || !std::iswdigit(date[start - 1])) && (i == date.size() || !std::iswdigit(date[i]));
        if (digits && alone && (date[start] == L'1' || date[start] == L'2')) return date.substr(start, 4);
    }
    return date;
}
// The first `count` genres of a comma-separated list.
std::wstring firstGenres(const std::wstring& genres, int count) {
    size_t end = 0;
    for (int i = 0; i < count && end != std::wstring::npos; ++i) end = genres.find(L',', end ? end + 1 : 0);
    return end == std::wstring::npos ? genres : genres.substr(0, end);
}
}

void Renderer::drawDetails() {
    details_achievements_ = {};
    details_comparison_ = {};
    if (!cards_ || cards_->empty()) return;
    drawBackground(); // The game's picture over the whole screen (see drawBackground).
    const float width = viewport_.width, height = viewport_.height;
    // Shade: dark behind the texts on the left and the cards at the bottom, the picture clear at the top right.
    {
        Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> stops;
        Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> across, down;
        const D2D1_GRADIENT_STOP left_stops[] = {{0.0f, D2D1::ColorF(0.006f, 0.008f, 0.012f, 0.88f)}, {0.45f, D2D1::ColorF(0.006f, 0.008f, 0.012f, 0.62f)},
                                                 {1.0f, D2D1::ColorF(0.006f, 0.008f, 0.012f, 0.22f)}};
        if (SUCCEEDED(target_->CreateGradientStopCollection(left_stops, 3, stops.GetAddressOf())) &&
            SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(width, 0)),
                                                         stops.Get(), across.GetAddressOf())))
            target_->FillRectangle(D2D1::RectF(0, 0, width, height), across.Get());
        stops.Reset();
        const D2D1_GRADIENT_STOP bottom_stops[] = {{0.0f, D2D1::ColorF(0.006f, 0.008f, 0.012f, 0)}, {1.0f, D2D1::ColorF(0.006f, 0.008f, 0.012f, 0.9f)}};
        if (SUCCEEDED(target_->CreateGradientStopCollection(bottom_stops, 2, stops.GetAddressOf())) &&
            SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, height * 0.4f), D2D1::Point2F(0, height)),
                                                         stops.Get(), down.GetAddressOf())))
            target_->FillRectangle(D2D1::RectF(0, height * 0.4f, width, height), down.Get());
    }
    const auto* media = context_->details_media ? &*context_->details_media : nullptr;
    // Scrolled down to the strips: the picture blurred and a little darker behind them (as PSfive's details).
    if (media && media->scroll > 0.5f) {
        const float deep = std::min(1.0f, media->scroll / 400.0f);
        ComPtr<ID2D1RectangleGeometry> all;
        if (SUCCEEDED(factory_->CreateRectangleGeometry(D2D1::RectF(0, 0, width, height), all.GetAddressOf())) && frostCapture(all.Get(), 18))
            frostDraw(all.Get(), deep);
        brush(D2D1::ColorF(0.006f, 0.008f, 0.012f, 0.35f * deep));
        target_->FillRectangle(D2D1::RectF(0, 0, width, height), solid_.Get());
    }
    beginScreenForeground();
    const auto& game = (*cards_)[0].game;
    const auto* info = context_->game_details;
    const details_layout::Layout layout{width, height, media ? media->scroll : 0.0f};
    details_layout::Actions actions;
    actions.identify = context_->detail_identify;
    actions.favorite = context_->detail_favorite_action;
    actions.collections = context_->detail_collections_action;
    actions.versions = context_->detail_versions_action;
    actions.achievements = context_->detail_achievements;
    actions.rating = context_->rating_label.empty() ? -2 : context_->detail_rating;
    actions.plugin = context_->detail_comparison ? context_->detail_comparison_action : -2;
    actions.close = context_->detail_close_action;
    actions.cloud = context_->detail_cloud_action;
    actions.description = details_layout::description_action;
    actions.facts = details_layout::facts_action;
    actions.playtime = !context_->detail_last_played.empty() || game.store_playtime_minutes || (info && info->playtime_minutes && *info->playtime_minutes);
    if (media) {
        actions.shots = media->shots; actions.similar = media->similar_names.size(); actions.shots_loading = media->loading;
        actions.shots_scroll = media->shots_scroll; actions.similar_scroll = media->similar_scroll;
    }
    actions.badges = !context_->mod_badges.empty();
    actions.mod_tip = !context_->mod_tip.empty();
    // Per-game hash so fast fade-ins for async facts, rating and achievements stay scoped to this game.
    uint64_t ghash = 1469598103934665603ull ^ (static_cast<uint64_t>(game.app_id) * 1099511628211ull) ^ (static_cast<uint64_t>(game.source) << 40);
    for (wchar_t ch : game.name) ghash = (ghash ^ static_cast<uint64_t>(ch)) * 1099511628211ull;
    // One line of facts: platform logo and playtime first (known immediately, never shifts),
    // followed by async year · genres and rating pill with a fast fade-in when metadata arrives.
    const float facts_y = layout.factsCenter(actions);
    std::wstring playtime_fact;
    if (info && info->playtime_minutes && *info->playtime_minutes) playtime_fact = formatPlaytime(*info->playtime_minutes);
    else if (game.store_playtime_minutes) playtime_fact = formatPlaytime(game.store_playtime_minutes);
    std::wstring async_facts;
    if (info) {
        const auto add = [&](const std::wstring& value) { if (!value.empty()) async_facts += (async_facts.empty() ? L"" : L"   ·   ") + value; };
        add(releaseYear(info->release_date));
        add(firstGenres(info->genres, 2));
    }
    const float async_alpha = smoothHover(0x62510000ull ^ ghash, !async_facts.empty());
    const float rating_alpha = smoothHover(0x62520000ull ^ ghash, actions.rating >= 0);
    const auto platform = activePlatformName(game);
    float facts_x = layout.left();
    if (!platform.empty()) facts_x += drawPlatformMark(platform, facts_x, facts_y, 24, 180, 1, menu_font_.Get()) + 14;
    if (hasDisplayPlatform(game)) {
        const auto origin = originalPlatformName(game);
        if (!origin.empty() && origin != platform) {
            const float ow = std::min(160.0f, textAdvance(origin, settings_body_font_.Get()) + 24.0f);
            const auto pill = D2D1::RectF(facts_x, facts_y - 13.0f, facts_x + ow, facts_y + 13.0f);
            brush(gray(1, 0.22f));
            target_->DrawRoundedRectangle(D2D1::RoundedRect(pill, 13.0f, 13.0f), solid_.Get(), 1.0f);
            textLine(origin, pill.left + 12.0f, facts_y, ow - 24.0f, settings_body_font_.Get(), gray(0.74f));
            facts_x = pill.right + 18.0f;
        }
    } else if (!platform.empty()) {
        facts_x += 4.0f;
    }
    const float play_width = playtime_fact.empty() ? 0.0f : std::min(std::ceil(textAdvance(playtime_fact, menu_font_.Get())) + 2.0f, std::max(0.0f, layout.right() - facts_x - 340.0f));
    const float async_x = facts_x + play_width;
    const std::wstring async_draw = (!playtime_fact.empty() && !async_facts.empty()) ? (L"   ·   " + async_facts) : async_facts;
    const float async_width = async_draw.empty() ? 0.0f : std::min(std::ceil(textAdvance(async_draw, menu_font_.Get())) + 2.0f, std::max(0.0f, layout.right() - async_x - 340.0f));
    const float facts_end = async_x + async_width;
    if (actions.rating >= 0) {
        const std::wstring label = context_->rating_label + L"  ↗";
        const float x = facts_end + (facts_end > facts_x ? 22.0f : 0.0f);
        const float w = std::min(std::ceil(textAdvance(label, settings_body_font_.Get())) + 40.0f, std::max(0.0f, layout.right() - x));
        rating_link_ = {x, facts_y - 17, x + w, facts_y + 17};
        actions.rating_rect = rating_link_;
    }
    const auto all = layout.items(actions);
    const auto* focus = layout.find(all, context_->detail_action);
    const auto focused = [&](int action) { return focus && focus->action == action ? 1.0f : 0.0f; };

    // The logo, bottom-left in its box; the title in large type without one.
    const auto logo_box = box(layout.logo(actions));
    if (!logos_.empty() && logos_[0].bitmap) {
        const auto& logo = logos_[0];
        const auto pixels = logo.bitmap->GetPixelSize();
        const auto source = logo.has_ink_bounds ? logo.ink_bounds : D2D1::RectF(0, 0, static_cast<float>(pixels.width), static_cast<float>(pixels.height));
        const float w = source.right - source.left, h = source.bottom - source.top;
        if (w > 0 && h > 0) {
            const float scale = std::min((logo_box.right - logo_box.left) / w, (logo_box.bottom - logo_box.top) / h);
            target_->DrawBitmap(logo.bitmap.Get(), D2D1::RectF(logo_box.left, logo_box.bottom - h * scale, logo_box.left + w * scale, logo_box.bottom),
                                reveal(logo), D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &source);
        }
    } else { // The title while there is no logo (yet): the page is never without the game's name.
        const float w = logo_box.right - logo_box.left;
        const float h = paragraph(game.name, logo_box.left, 0, w, hero_font_.Get(), gray(0.97f), 2, false);
        paragraph(game.name, logo_box.left, logo_box.bottom - h, w, hero_font_.Get(), gray(0.97f), 2);
    }

    if (play_width > 0) textLine(playtime_fact, facts_x, facts_y, play_width + 4, menu_font_.Get(), gray(0.86f));
    if (async_width > 0 && async_alpha > 0.005f) textLine(async_draw, async_x, facts_y, async_width + 4, menu_font_.Get(), gray(0.86f, async_alpha));
    if (actions.badges) drawModBadges(context_->mod_badges, layout.left(), layout.badgesCenter(actions), layout.right(), settings_body_font_.Get(), 34);
    // Icon-only buttons explain themselves directly underneath when focused (Gestalt proximity).
    if (focus && !actions.mod_tip) {
        std::wstring hint_label;
        if (focus->kind == details_layout::Kind::close) hint_label = tr(L"Zamknij grę");
        else if (focus->kind == details_layout::Kind::cloud && !context_->aurelia_cloud.empty()) hint_label = context_->aurelia_cloud;
        else if (focus->kind == details_layout::Kind::favorite) hint_label = context_->detail_favorite ? tr(L"Usuń z ulubionych") : tr(L"Dodaj do ulubionych");
        else if (focus->kind == details_layout::Kind::more) hint_label = tr(L"Więcej opcji");
        if (!hint_label.empty()) {
            const float w = std::min(320.0f, std::ceil(textAdvance(hint_label, settings_body_font_.Get())) + 8);
            const float cx = (focus->rect.left + focus->rect.right) * 0.5f;
            const float lx = std::clamp(cx - w * 0.5f, layout.left(), layout.right() - w);
            textLine(hint_label, lx, layout.cardsTop() - 19, w, settings_body_font_.Get(), gray(0.86f), DWRITE_TEXT_ALIGNMENT_CENTER);
        }
    }

    // Drawn after the cards: their glass copies the scene without the buttons.
    const auto controls = [&] {
    const auto btnHover = [&](int action, D2D1_RECT_F r) {
        const float hv = smoothHover(0x6100u + static_cast<uint32_t>(action + 16), context_->detail_hover == action && focused(action) < 0.5f);
        if (hv <= 0.003f) return;
        const float rad = (r.bottom - r.top) * 0.5f;
        const auto shape = D2D1::RoundedRect(r, rad, rad);
        brush(gray(1, 0.09f * hv));
        target_->FillRoundedRectangle(shape, solid_.Get());
        brush(gray(1, 0.26f * hv));
        target_->DrawRoundedRectangle(shape, solid_.Get(), 1.25f);
    };
    if (actions.rating >= 0 && rating_alpha > 0.005f) { const auto r = box(layout.rating(actions)); drawButtonGlass(r, rating_alpha); btnHover(actions.rating, r); }
    // The buttons: glass pills, then the white pill gliding to the focus, then their captions.
    const auto row = layout.buttons(actions);
    { const auto r = box(layout.back()); drawButtonGlass(r); btnHover(-1, r); }
    for (const auto& item : row) {
        const auto r = box(item.rect);
        drawButtonGlass(r, 1, true, false, item.kind != details_layout::Kind::primary || context_->primary_enabled);
        btnHover(item.action, r);
    }
    if (actions.mod_tip) {
        for (const bool dismiss : {false, true}) {
            const auto r = box(layout.modTip(dismiss));
            drawButtonGlass(r);
            brush(uiAccent(.14f));
            target_->FillRoundedRectangle(D2D1::RoundedRect(r, 23, 23), solid_.Get());
            btnHover(dismiss ? details_layout::dismiss_mods_action : details_layout::mods_action, r);
        }
    }
    if (focus && !focus->card() && !focus->media()) {
        auto r = box(focus->rect);
        if (context_->details_glide) { const auto& g = *context_->details_glide; r = D2D1::RectF(g.left, g.top, g.right, g.bottom); }
        drawButtonFocus(r);
    }
    {
        if (actions.mod_tip) {
            const auto a = layout.modTip(false), close = layout.modTip(true);
            const float cy = (a.top + a.bottom) * .5f;
            const auto ink = buttonInk(focused(details_layout::mods_action));
            desktopGlyph(0xE734, a.left + 26, cy, 18, focused(details_layout::mods_action) ? ink : uiAccent());
            textLine(std::wstring(tr(L"Polecane mody")) + L"   ·   " + context_->mod_tip, a.left + 48, cy, a.right - a.left - 100, settings_body_font_.Get(), ink);
            desktopGlyph(0xE76C, a.right - 25, cy, 14, ink);
            desktopGlyph(0xE711, close.left + 23, cy, 15, buttonInk(focused(details_layout::dismiss_mods_action)));
        }
        const auto back = layout.back();
        drawBackArrow(box(back), buttonInk(focused(-1)));
    }
    if (actions.rating >= 0 && rating_alpha > 0.005f) {
        const auto r = layout.rating(actions);
        auto ink = focused(actions.rating) > 0 ? buttonInk(1) : gray(0.95f);
        ink.a *= rating_alpha;
        textLine(context_->rating_label + L"  ↗", r.left + 20, (r.top + r.bottom) * 0.5f, r.right - r.left - 36, settings_body_font_.Get(), ink);
    }
    for (const auto& item : row) {
        using details_layout::Kind;
        const wchar_t* label = L"";
        std::wstring primary;
        int count = 0; // Kolekcje: how many hold the game; Zmień wersję: its copies. Shown in a circle after the label.
        switch (item.kind) {
        case Kind::primary: primary = context_->primary_action; break;
        case Kind::more: label = L"…"; break;
        case Kind::collections: label = tr(L"Kolekcje"); count = context_->detail_collection_count; break;
        case Kind::favorite: label = context_->detail_favorite ? L"★" : L"☆"; break;
        case Kind::versions: label = tr(L"Zmień wersję"); count = context_->detail_versions_count; break;
        case Kind::identify: label = tr(L"Zidentyfikuj grę"); break;
        default: break;
        }
        const auto& r = item.rect;
        const float inset = std::min(22.0f, (r.bottom - r.top) * 0.5f - 4);
        const bool enabled = item.kind != Kind::primary || context_->primary_enabled;
        if (item.kind == Kind::close) { // ✕: two strokes on the button's centre.
            const auto ink = buttonInk(focused(item.action), enabled);
            const float cx = (r.left + r.right) * 0.5f, cy = (r.top + r.bottom) * 0.5f, d = 7.5f;
            line(cx - d, cy - d, cx + d, cy + d, ink, 2.4f); line(cx - d, cy + d, cx + d, cy - d, ink, 2.4f);
            continue;
        }
        if (item.kind == Kind::cloud) { drawCloudGlyph((r.left + r.right) * 0.5f, (r.top + r.bottom) * 0.5f, buttonInk(focused(item.action), enabled), context_->detail_cloud); continue; }
        if (item.kind == Kind::more) {
            // Three drawn dots on the button's exact centre (the "…" glyph sat on the baseline, low).
            brush(buttonInk(focused(item.action), enabled));
            const float cx = (r.left + r.right) * 0.5f, cy = (r.top + r.bottom) * 0.5f;
            for (int dot = -1; dot <= 1; ++dot)
                target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx + dot * 10.5f, cy), 3.3f, 3.3f), solid_.Get());
            continue;
        }
        D2D1_MATRIX_3X2_F saved{};
        const bool pulse_star = item.kind == Kind::favorite && context_->detail_favorite_pulse > 0.001f;
        if (pulse_star) {
            target_->GetTransform(&saved);
            const float scale = 1.0f + (context_->detail_favorite ? 0.30f : -0.16f) * std::sin(context_->detail_favorite_pulse * std::numbers::pi_v<float>);
            target_->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale, D2D1::Point2F((r.left + r.right) * 0.5f, (r.top + r.bottom) * 0.5f)) * saved);
        }
        if (count > 0) {
            // The label and its count in a filled circle, centred together on the pill.
            const auto ink = buttonInk(focused(item.action), enabled);
            const std::wstring caption(label), number = std::to_wstring(count);
            constexpr float diameter = 26, gap = 10;
            const float advance = textAdvance(caption, action_font_.Get());
            const float cx = (r.left + r.right) * 0.5f, cy = (r.top + r.bottom) * 0.5f;
            const float start = cx - (advance + gap + diameter) * 0.5f;
            text(caption, start - 4, r.top, advance + 8, r.bottom - r.top, action_font_.Get(), ink);
            const float bx = start + advance + gap + diameter * 0.5f;
            brush(ink);
            target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(bx, cy), diameter * 0.5f, diameter * 0.5f), solid_.Get());
            const bool dark_ink = ink.r + ink.g + ink.b < 1.5f; // The focused (white) pill writes dark: the number turns light.
            textLine(number, bx - diameter * 0.5f, cy, diameter, friend_status_font_.Get(), dark_ink ? gray(0.98f) : gray(0.06f),
                     DWRITE_TEXT_ALIGNMENT_CENTER);
            continue;
        }
        if (item.kind == Kind::favorite) {
            // A drawn five-pointed star on the button's centre (the font's ☆/★ came out small and low):
            // an outline, filled once the game is a favourite.
            const float cx = (r.left + r.right) * 0.5f, cy = (r.top + r.bottom) * 0.5f + 1, outer = 11.5f, inner = 5.0f;
            ComPtr<ID2D1PathGeometry> star;
            ComPtr<ID2D1GeometrySink> sink;
            if (SUCCEEDED(factory_->CreatePathGeometry(star.GetAddressOf())) && SUCCEEDED(star->Open(sink.GetAddressOf()))) {
                for (int point = 0; point < 10; ++point) {
                    const float angle = -std::numbers::pi_v<float> * 0.5f + point * std::numbers::pi_v<float> / 5;
                    const float radius = point % 2 ? inner : outer;
                    const auto at = D2D1::Point2F(cx + std::cos(angle) * radius, cy + std::sin(angle) * radius);
                    if (point == 0) sink->BeginFigure(at, D2D1_FIGURE_BEGIN_FILLED); else sink->AddLine(at);
                }
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                if (SUCCEEDED(sink->Close())) {
                    brush(buttonInk(focused(item.action), enabled));
                    if (context_->detail_favorite) target_->FillGeometry(star.Get(), solid_.Get());
                    else target_->DrawGeometry(star.Get(), solid_.Get(), 1.9f);
                }
            }
        } else if (item.kind != Kind::primary || // An installation: its share on the button.
                   !drawInstallProgress(game, box(r), buttonInk(focused(item.action), true),
                                        focused(item.action) > 0.5f ? gray(0.05f, 0.15f) : gray(1, 0.2f), settings_body_font_.Get()))
            text(!primary.empty() ? primary : std::wstring(label), r.left + inset, r.top, r.right - r.left - 2 * inset, r.bottom - r.top,
                 action_font_.Get(), buttonInk(focused(item.action), enabled));
        if (pulse_star) target_->SetTransform(saved);
    }
    };

    // Cards: frosted panels with matching icons, smooth hover highlight and unified gliding focus outline.
    auto* stroke = roundStroke();
    const auto card = [&](settings_ui::Rect r, const std::wstring& heading, int icon_kind, float hover) {
        const auto rr = D2D1::RoundedRect(box(r), 20, 20);
        glassFill(glassPanel(rr, 18), D2D1::ColorF(0.05f + 0.03f * hover, 0.055f + 0.035f * hover, 0.07f + 0.04f * hover, 0.66f + 0.08f * hover));
        if (hover > 0.003f) {
            brush(gray(1, 0.06f * hover));
            target_->FillRoundedRectangle(rr, solid_.Get());
            brush(gray(1, 0.28f * hover));
            target_->DrawRoundedRectangle(rr, solid_.Get(), 1.4f);
        }
        drawCardIcon(icon_kind, r.left + 32, r.top + 30, 1.0f);
        textLine(upper(heading), r.left + 50, r.top + 30, r.right - r.left - 74, friend_section_font_.Get(), gray(0.66f + 0.20f * hover));
        const float cx = r.right - 26, cy = r.top + 30;
        brush(gray(0.72f + 0.24f * hover));
        target_->DrawLine(D2D1::Point2F(cx - 3, cy - 5.5f), D2D1::Point2F(cx + 3, cy), solid_.Get(), 1.9f, stroke);
        target_->DrawLine(D2D1::Point2F(cx + 3, cy), D2D1::Point2F(cx - 3, cy + 5.5f), solid_.Get(), 1.9f, stroke);
    };
    const auto cardHover = [&](uint32_t id, int action) {
        return smoothHover(id, action >= 0 && context_->detail_hover == action && !(focus && focus->action == action));
    };
    const auto cardFocusTint = [&]() -> D2D1_COLOR_F {
        if (cover_accent_) return D2D1::ColorF(((cover_accent_ >> 16) & 255) / 255.0f, ((cover_accent_ >> 8) & 255) / 255.0f, (cover_accent_ & 255) / 255.0f);
        return D2D1::ColorF(0.94f, 0.96f, 0.97f);
    };
    // Scrolled to the strips, the cards have left the screen (only their bottom edge would stay).
    const bool cards_shown = layout.cardsBottom() > 70;
    // Description.
    if (cards_shown) {
        const auto r = layout.description(actions);
        card(r, tr(L"Opis"), 2, cardHover(0x6202u, actions.description));
        const auto description = context_->details_loading ? std::wstring(tr(L"Pobieranie opisu gry…")) :
            info && !info->description.empty() ? info->description :
            info && !info->error.empty() ? info->error : std::wstring(tr(L"Opis gry nie jest dostępny."));
        const auto metrics = typeMetrics(details_body_font_.Get());
        const int lines = std::max(1, static_cast<int>((r.bottom - r.top - 56 - 20) / std::max(1.0f, metrics.line)));
        if (context_->details_loading) drawSkeleton(D2D1::RectF(r.left + 24, r.top + 52, r.right - 24, r.bottom - 20), std::min(lines, 5), metrics.line);
        else paragraph(description, r.left + 24, r.top + 52, r.right - r.left - 48, details_body_font_.Get(), D2D1::ColorF(0.80f, 0.82f, 0.85f), lines);
    }
    // Facts table: optional PCGamingWiki / Anti-Cheat chips at the top, then label/value rows; opens metadata modal.
    if (cards_shown) {
        const auto r = layout.facts(actions);
        card(r, tr(L"Informacje"), 3, cardHover(0x6203u, actions.facts));
        float top = r.top + 66;
        if (!context_->tech_badges.empty()) {
            drawModBadges(context_->tech_badges, r.left + 24, r.top + 60, r.right - 20, friend_status_font_.Get(), 22);
            top = r.top + 82;
        }
        std::vector<std::pair<const wchar_t*, std::wstring>> rows;
        if (info) {
            rows = {{tr(L"Developer"), info->developer}, {tr(L"Wydawca"), info->publisher}, {tr(L"Premiera"), render_detail::releaseText(info->release_date)},
                    {tr(L"Gatunek"), info->genres}};
            if (!info->players.empty()) rows.push_back({tr(L"Gracze"), info->players});
            if (!info->score.empty()) rows.push_back({tr(L"Ocena"), info->score});
        }
        const float step = rows.empty() ? 0 : std::min(34.0f, (r.bottom - 18 - top) / rows.size());
        const float label_width = std::min(130.0f, (r.right - r.left - 48) * 0.36f);
        for (size_t i = 0; i < rows.size(); ++i) {
            const float y = top + step * (static_cast<float>(i) + 0.5f) - 4;
            textLine(rows[i].first, r.left + 24, y, label_width, settings_body_font_.Get(), palette::muted());
            textLine(rows[i].second.empty() ? L"-" : rows[i].second, r.left + 24 + label_width + 12, y, r.right - r.left - 60 - label_width,
                     settings_body_font_.Get(), gray(0.95f));
        }
    }
    // Czas gry: the play time, when last played and the details plugin's comparison (HowLongToBeat)
    // in one card; opens the unified frosted-glass Czas gry modal.
    if (cards_shown && layout.timeCard(actions)) {
        const auto r = layout.progressCard(actions, true);
        if (actions.plugin >= 0) details_comparison_ = r;
        const int time_action = actions.plugin >= 0 ? actions.plugin : details_layout::playtime_action;
        card(r, tr(L"Czas gry"), 1, cardHover(0x6201u, time_action));
        std::wstring playtime;
        if (info && info->playtime_minutes && *info->playtime_minutes) playtime = formatPlaytime(*info->playtime_minutes);
        else if (game.store_playtime_minutes) playtime = formatPlaytime(game.store_playtime_minutes);
        drawPlaytimeBody(r, playtime, context_->detail_last_played, context_->detail_comparison ? &*context_->detail_comparison : nullptr,
                         context_->detail_playtime_seconds, 1.0f);
    }
    // Achievements: placed last so async loading never shifts Opis / Informacje / Czas gry, with a fast fade-in.
    const bool has_achievements = cards_shown && actions.achievements >= 0 && info && info->achievements_total > 0;
    const float ach_alpha = smoothHover(0x62500000ull ^ ghash, has_achievements);
    if (has_achievements && ach_alpha > 0.005f) {
        const auto r = layout.progressCard(actions, false);
        details_achievements_ = r;
        const bool fading = ach_alpha < 0.995f;
        if (fading) target_->PushLayer(D2D1::LayerParameters(box(r), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), ach_alpha), nullptr);
        card(r, tr(L"Osiągnięcia"), 0, cardHover(0x6200u, actions.achievements));
        drawAchievementRing(r, info->achievements_unlocked, info->achievements_total, 1.0f);
        if (fading) target_->PopLayer();
    }
    // Gliding focus outline drawn once above all 4 cards so it never clips behind neighbours or jumps padding.
    if (cards_shown && focus && focus->card()) {
        auto h = box(focus->rect);
        if (context_->details_glide) { const auto& g = *context_->details_glide; h = D2D1::RectF(g.left, g.top, g.right, g.bottom); }
        const float rad = std::clamp(context_->details_focus_radius, 0.0f, std::min(h.right - h.left, h.bottom - h.top) * 0.5f);
        drawGlassCardFocus(h, rad, cardFocusTint(), 1.0f);
    }
    if (actions.media()) drawDetailsMedia(layout, actions, context_->detail_action);
    controls();
    if (media && media->viewer) drawShotViewer(media->shot, media->shots);
    if (context_->detail_modal) drawPsfiveCardModal(game.name, *context_->detail_modal);
    else if (context_->detail_text_view) drawPsfiveTextView(game.name, info ? info->description : std::wstring{}, context_->detail_text_scroll);
}

// A cup with two handles on a stem and a base: the achievements' pictogram.
void Renderer::drawTrophy(float cx, float cy, float alpha) {
    const auto ink = D2D1::ColorF(0.96f, 0.78f, 0.32f, alpha);
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> cup;
    Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
    if (SUCCEEDED(factory_->CreatePathGeometry(cup.GetAddressOf())) && SUCCEEDED(cup->Open(sink.GetAddressOf()))) {
        sink->BeginFigure(D2D1::Point2F(cx - 6, cy - 8), D2D1_FIGURE_BEGIN_FILLED);
        sink->AddLine(D2D1::Point2F(cx + 6, cy - 8));
        sink->AddLine(D2D1::Point2F(cx + 6, cy - 3));
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(cx - 6, cy - 3), D2D1::SizeF(6, 6), 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        if (SUCCEEDED(sink->Close())) { brush(ink); target_->FillGeometry(cup.Get(), solid_.Get()); }
    }
    brush(ink);
    target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx - 7, cy - 4.5f), 2.6f, 3), solid_.Get(), 1.5f);
    target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx + 7, cy - 4.5f), 2.6f, 3), solid_.Get(), 1.5f);
    target_->FillRectangle(D2D1::RectF(cx - 1.2f, cy + 2, cx + 1.2f, cy + 6), solid_.Get());
    target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - 5, cy + 5.5f, cx + 5, cy + 8.5f), 1.2f, 1.2f), solid_.Get());
}

void Renderer::drawPlaytimeBody(settings_ui::Rect r, const std::wstring& playtime, const std::wstring& last_played,
                                const plugins::TimeComparison* comparison, std::optional<uint64_t> played, float alpha) {
    const float inner = r.right - r.left - 48;
    const bool has_comparison = comparison && (comparison->main_seconds || !comparison->status.empty());
    if (!has_comparison) {
        // Without an HLTB bar below, optically centre the playtime figure and last-played caption.
        const float mid = (r.top + 52.0f + r.bottom - 18.0f) * 0.5f;
        const float value_y = last_played.empty() ? mid : mid - 14.0f;
        textLine(playtime.empty() ? std::wstring(L"-") : playtime, r.left + 24, value_y, inner, hero_font_.Get(), gray(0.97f, alpha));
        if (!last_played.empty())
            textLine(std::wstring(tr(L"Ostatnio")) + L" \u00b7 " + last_played, r.left + 24, value_y + 38.0f, inner, settings_body_font_.Get(), palette::muted(alpha));
        return;
    }
    textLine(playtime.empty() ? std::wstring(L"-") : playtime, r.left + 24, r.top + 80, inner, settings_heading_font_.Get(), gray(0.97f, alpha));
    if (!last_played.empty())
        textLine(std::wstring(tr(L"Ostatnio")) + L" \u00b7 " + last_played, r.left + 24, r.top + 114, inner, settings_body_font_.Get(), palette::muted(alpha));
    if (comparison->main_seconds) {
        const float y = r.bottom - 76;
        textLine(tr(L"Twój czas / główna fabuła"), r.left + 24, y, inner, settings_body_font_.Get(), palette::muted(alpha));
        textLine(plugins::comparisonLabel(*comparison, played), r.left + 24, y + 26, inner, menu_font_.Get(), gray(0.97f, alpha));
        if (const auto share = plugins::timePercent(*comparison, played)) {
            const float bar = r.bottom - 26;
            const float shown_share = ringReveal(static_cast<uint32_t>(comparison->main_seconds & 0xFFFFu) + 300u,
                                                 static_cast<float>(std::min(*share / 100.0, 1.0)));
            brush(gray(1, 0.14f * alpha));
            target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r.left + 24, bar, r.right - 24, bar + 6), 3, 3), solid_.Get());
            if (shown_share > 0) {
                brush(uiAccent(alpha));
                target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r.left + 24, bar,
                    r.left + 24 + inner * shown_share, bar + 6), 3, 3), solid_.Get());
            }
        }
    } else if (!comparison->status.empty()) textLine(comparison->status, r.left + 24, r.bottom - 40, inner, settings_body_font_.Get(), palette::muted(alpha));
}

float Renderer::drawModBadges(const std::vector<std::wstring>& badges, float x, float cy, float right, IDWriteTextFormat* font, float height) {
    const float radius = height * 0.5f;
    const auto accent = uiAccent();
    const D2D1_COLOR_F glass_top = D2D1::ColorF(std::lerp(1.0f, accent.r, 0.42f), std::lerp(1.0f, accent.g, 0.42f), std::lerp(1.0f, accent.b, 0.42f), 0.22f);
    const D2D1_COLOR_F glass_mid = D2D1::ColorF(accent.r, accent.g, accent.b, 0.11f);
    const D2D1_COLOR_F glass_bot = D2D1::ColorF(accent.r, accent.g, accent.b, 0.05f);
    const D2D1_COLOR_F rim = D2D1::ColorF(std::lerp(1.0f, accent.r, 0.48f), std::lerp(1.0f, accent.g, 0.48f), std::lerp(1.0f, accent.b, 0.48f), 0.36f);
    for (const auto& label : badges) {
        const bool is_aurelia = label == L"Aurelia";
        const bool is_hdr = label == L"HDR";
        const bool is_anticheat = label.starts_with(L"Anti-Cheat:");
        const bool ac_blocked = is_anticheat && (label.find(L"Zablokowany") != std::wstring::npos ||
                                                 label.find(L"Denied") != std::wstring::npos ||
                                                 label.find(L"Nie działa") != std::wstring::npos ||
                                                 label.find(L"Broken") != std::wstring::npos);
        // ProtonDB / Steam Deck (Linux): a dot in the rating's colour (protondb::label, English or Polish).
        std::optional<D2D1_COLOR_F> rating_dot;
        if (label.starts_with(L"ProtonDB:") || label.starts_with(L"Steam Deck:")) {
            const auto has = [&](std::initializer_list<const wchar_t*> words) {
                for (const auto* word : words) if (label.find(word) != std::wstring::npos) return true;
                return false;
            };
            // The first tier named (the overall one; "(now …)" follows it).
            const auto tier = label.substr(0, label.find(L" ("));
            const auto tierHas = [&](std::initializer_list<const wchar_t*> words) {
                for (const auto* word : words) if (tier.find(word) != std::wstring::npos) return true;
                return false;
            };
            if (tierHas({L"Platinum", L"Platyna", L"Native", L"Natywna"})) rating_dot = D2D1::ColorF(0.71f, 0.78f, 0.86f);
            else if (tierHas({L"Gold", L"Złoto"})) rating_dot = D2D1::ColorF(0.85f, 0.71f, 0.23f);
            else if (tierHas({L"Silver", L"Srebro"})) rating_dot = D2D1::ColorF(0.66f, 0.66f, 0.66f);
            else if (tierHas({L"Bronze", L"Brąz"})) rating_dot = D2D1::ColorF(0.80f, 0.50f, 0.20f);
            else if (tierHas({L"Borked", L"Nie działa"})) rating_dot = D2D1::ColorF(0.92f, 0.26f, 0.26f);
            else if (has({L"Verified", L"Zweryfikowana"})) rating_dot = D2D1::ColorF(0.36f, 0.82f, 0.45f);
            else if (has({L"Playable", L"Grywalna"})) rating_dot = D2D1::ColorF(0.95f, 0.78f, 0.25f);
            else if (has({L"Unsupported", L"Nieobsługiwana"})) rating_dot = D2D1::ColorF(0.62f, 0.64f, 0.68f);
        }
        const float dot_extra = is_aurelia || rating_dot ? std::round(height * 0.42f) : 0.0f;
        const float text_w = std::ceil(textAdvance(label, font));
        const float w = text_w + height + dot_extra;
        if (x + w > right) break;
        const auto box = D2D1::RectF(x, cy - radius, x + w, cy + radius);
        const auto r = D2D1::RoundedRect(box, radius, radius);
        // Subtle drop shadow for depth over bright artwork and dark sheets alike.
        brush(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.28f));
        target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(box.left, box.top + 1.5f, box.right, box.bottom + 1.5f), radius, radius), solid_.Get());
        D2D1_COLOR_F label_color = D2D1::ColorF(0.97f, 0.98f, 1.0f, 0.96f);
        if (is_hdr) {
            // Solid filled HDR badge regardless of whether auto-HDR switching is enabled.
            const D2D1_COLOR_F hdr_top = D2D1::ColorF(std::lerp(accent.r, 1.0f, 0.16f), std::lerp(accent.g, 1.0f, 0.16f), std::lerp(accent.b, 1.0f, 0.16f), 0.98f);
            const D2D1_COLOR_F hdr_bot = D2D1::ColorF(accent.r * 0.86f, accent.g * 0.86f, accent.b * 0.86f, 0.98f);
            Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> hdr_stops;
            Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> hdr_fill;
            const D2D1_GRADIENT_STOP hdr_grad[] = {{0.0f, hdr_top}, {1.0f, hdr_bot}};
            if (SUCCEEDED(target_->CreateGradientStopCollection(hdr_grad, 2, hdr_stops.GetAddressOf())) &&
                SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, box.top), D2D1::Point2F(0, box.bottom)),
                                                             hdr_stops.Get(), hdr_fill.GetAddressOf()))) {
                target_->FillRoundedRectangle(r, hdr_fill.Get());
            } else {
                brush(D2D1::ColorF(accent.r, accent.g, accent.b, 0.96f));
                target_->FillRoundedRectangle(r, solid_.Get());
            }
            brush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.28f));
            target_->DrawRoundedRectangle(r, solid_.Get(), 1.0f);
            const float lum = 0.2126f * accent.r + 0.7152f * accent.g + 0.0722f * accent.b;
            label_color = lum > 0.56f ? D2D1::ColorF(0.06f, 0.07f, 0.09f, 0.98f) : D2D1::ColorF(0.98f, 0.99f, 1.0f, 0.98f);
        } else {
            // Frosted dark translucent base.
            brush(ac_blocked ? D2D1::ColorF(0.28f, 0.05f, 0.06f, 0.72f) : D2D1::ColorF(0.05f, 0.06f, 0.08f, 0.56f));
            target_->FillRoundedRectangle(r, solid_.Get());
            // Vertical glass sheen gradient.
            Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> stops;
            Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> sheen;
            const D2D1_GRADIENT_STOP grad[] = {{0.0f, glass_top}, {0.52f, glass_mid}, {1.0f, glass_bot}};
            if (!ac_blocked && SUCCEEDED(target_->CreateGradientStopCollection(grad, 3, stops.GetAddressOf())) &&
                SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, box.top), D2D1::Point2F(0, box.bottom)),
                                                             stops.Get(), sheen.GetAddressOf()))) {
                target_->FillRoundedRectangle(r, sheen.Get());
            }
            // Subtle top inner glass specular highlight.
            const auto inner = D2D1::RoundedRect(D2D1::RectF(box.left + 1.0f, box.top + 1.0f, box.right - 1.0f, box.bottom - 1.0f), std::max(1.0f, radius - 1.0f), std::max(1.0f, radius - 1.0f));
            Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> spec_stops;
            Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> spec;
            const D2D1_GRADIENT_STOP spec_grad[] = {{0.0f, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.24f)}, {0.45f, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.03f)}, {1.0f, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.0f)}};
            if (SUCCEEDED(target_->CreateGradientStopCollection(spec_grad, 3, spec_stops.GetAddressOf())) &&
                SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, box.top), D2D1::Point2F(0, box.bottom)),
                                                             spec_stops.Get(), spec.GetAddressOf()))) {
                target_->DrawRoundedRectangle(inner, spec.Get(), 1.0f);
            }
            // Crisp glass border.
            brush(ac_blocked ? palette::danger(0.75f) : is_anticheat ? D2D1::ColorF(0.28f, 0.85f, 0.56f, 0.52f) : rim);
            target_->DrawRoundedRectangle(r, solid_.Get(), 1.0f);
            if (is_aurelia) {
                const float dot_r = std::max(2.6f, height * 0.115f);
                const float dot_x = x + radius * 0.85f + dot_r * 0.5f;
                brush(D2D1::ColorF(accent.r, accent.g, accent.b, 0.34f));
                target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(dot_x, cy), dot_r * 1.85f, dot_r * 1.85f), solid_.Get());
                brush(D2D1::ColorF(std::lerp(accent.r, 1.0f, 0.25f), std::lerp(accent.g, 1.0f, 0.25f), std::lerp(accent.b, 1.0f, 0.25f), 0.98f));
                target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(dot_x, cy), dot_r, dot_r), solid_.Get());
            }
            if (rating_dot) {
                const float dot_r = std::max(2.8f, height * 0.13f);
                const float dot_x = x + radius * 0.85f + dot_r * 0.5f;
                brush(D2D1::ColorF(rating_dot->r, rating_dot->g, rating_dot->b, 0.30f));
                target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(dot_x, cy), dot_r * 1.8f, dot_r * 1.8f), solid_.Get());
                brush(D2D1::ColorF(rating_dot->r, rating_dot->g, rating_dot->b, 0.98f));
                target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(dot_x, cy), dot_r, dot_r), solid_.Get());
            }
        }
        textLine(label, x + radius + dot_extra, cy, text_w + 2, font, label_color);
        x += w + 8;
    }
    return x;
}
