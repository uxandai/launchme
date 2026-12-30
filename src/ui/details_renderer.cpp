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
        const D2D1_GRADIENT_STOP left_stops[] = {{0.0f, D2D1::ColorF(0.006f, 0.008f, 0.012f, 0.78f)}, {0.42f, D2D1::ColorF(0.006f, 0.008f, 0.012f, 0.42f)},
                                                 {1.0f, D2D1::ColorF(0.006f, 0.008f, 0.012f, 0.08f)}};
        if (SUCCEEDED(createStops(left_stops, 3, stops.GetAddressOf())) &&
            SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(width, 0)),
                                                         stops.Get(), across.GetAddressOf()))) {
            across->SetOpacity(artworkShade());
            target_->FillRectangle(D2D1::RectF(0, 0, width, height), across.Get());
        }
        stops.Reset();
        const D2D1_GRADIENT_STOP bottom_stops[] = {{0.0f, D2D1::ColorF(0.006f, 0.008f, 0.012f, 0)}, {0.55f, D2D1::ColorF(0.006f, 0.008f, 0.012f, 0.62f)},
                                                   {1.0f, D2D1::ColorF(0.006f, 0.008f, 0.012f, 0.94f)}};
        if (SUCCEEDED(createStops(bottom_stops, 3, stops.GetAddressOf())) &&
            SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, height * 0.45f), D2D1::Point2F(0, height)),
                                                         stops.Get(), down.GetAddressOf()))) {
            down->SetOpacity(artworkShade());
            target_->FillRectangle(D2D1::RectF(0, height * 0.45f, width, height), down.Get());
        }
    }
    const auto* media = context_->details_media ? &*context_->details_media : nullptr;
    // Scrolled down to the cards or strips: dim the picture without a full-screen blur.
    if (media && media->scroll > 0.5f) {
        const float deep = std::min(1.0f, media->scroll / 280.0f);
        brush(D2D1::ColorF(0.006f, 0.008f, 0.012f, 0.35f * deep));
        target_->FillRectangle(D2D1::RectF(0, 0, width, height), solid_.Get());
    }
    beginScreenForeground();
    const auto& game = (*cards_)[0].game;
    const auto* info = context_->game_details;
    const details_layout::Layout layout{width, height, media ? media->scroll : 0.0f};
    details_layout::Actions actions;
    actions.more = context_->detail_more;
    actions.identify = context_->detail_identify;
    actions.favorite = context_->detail_favorite_action;
    actions.collections = context_->detail_collections_action;
    actions.versions = context_->detail_versions_action;
    actions.stream = context_->detail_stream_action;
    actions.achievements = context_->detail_achievements;
    actions.rating = context_->rating_label.empty() ? -2 : context_->detail_rating;
    actions.plugin = context_->detail_comparison ? context_->detail_comparison_action : -2;
    actions.close = context_->detail_close_action;
    actions.cloud = context_->detail_cloud_action;
    if (context_->detail_description_card) actions.description = details_layout::description_action;
    if (context_->detail_facts_card) actions.facts = details_layout::facts_action;
    actions.playtime = !context_->detail_last_played.empty() || game.store_playtime_minutes || (info && info->playtime_minutes && *info->playtime_minutes);
    if (media) {
        actions.shots = media->shots; actions.similar = media->similar_names.size(); actions.shots_loading = media->loading;
        actions.shots_scroll = media->shots_scroll; actions.similar_scroll = media->similar_scroll;
    }
    actions.badges = !context_->mod_badges.empty();
    for (size_t i = 0; i < std::min(actions.pills.size(), context_->plugin_pills.size()); ++i) actions.pills[i] = context_->plugin_pills[i].width;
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
            facts_x += draw(ui::Chip{.text = origin, .left = facts_x, .y = facts_y, .outline = true, .max_width = 160, .font = settings_body_font_.Get()}) + 18;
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
            drawLogo(logo, D2D1::RectF(logo_box.left, logo_box.bottom - h * scale, logo_box.left + w * scale, logo_box.bottom),
                                reveal(logo), source);
        }
    } else { // The title while there is no logo (yet): the page is never without the game's name.
        const float w = logo_box.right - logo_box.left;
        const float h = paragraph(game.name, logo_box.left, 0, w, hero_font_.Get(), gray(0.97f), 2, false);
        paragraph(game.name, logo_box.left, logo_box.bottom - h, w, hero_font_.Get(), gray(0.97f), 2);
    }

    if (play_width > 0) textLine(playtime_fact, facts_x, facts_y, play_width + 4, menu_font_.Get(), gray(0.86f));
    if (async_width > 0 && async_alpha > 0.005f) textLine(async_draw, async_x, facts_y, async_width + 4, menu_font_.Get(), gray(0.86f, async_alpha));
    if (actions.badges) drawModBadges(context_->mod_badges, layout.left(), layout.badgesCenter(actions), layout.right(), settings_body_font_.Get(), 34, true);
    // Icon-only buttons explain themselves directly underneath when focused (Gestalt proximity).
    if (focus && !actions.mod_tip && context_->menu_progress < 0.01f) { // The open menu covers the place.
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
        const auto shape = corners::rect(r, rad, rad);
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
        if (item.kind == details_layout::Kind::primary && actions.stream >= 0) {
            // Combined pill: draw one continuous glass + accent background across primary + stream.
            const auto* stream_item = layout.find(row, actions.stream);
            const auto full = stream_item ? D2D1::RectF(item.rect.left, item.rect.top, stream_item->rect.right, item.rect.bottom) : box(item.rect);
            drawButtonGlass(full, 1, true, false, context_->primary_enabled);
            if (context_->primary_enabled) {
                brush(uiAccent(.32f));
                target_->FillRoundedRectangle(corners::rect(full, 26, 26), solid_.Get());
            }
            // Subtle vertical divider between primary and Moonlight segments.
            line(item.rect.right, item.rect.top + 10, item.rect.right, item.rect.bottom - 10, gray(1, 0.24f), 1.2f);
            btnHover(item.action, box(item.rect));
            continue;
        }
        if (item.kind == details_layout::Kind::stream) {
            btnHover(item.action, box(item.rect));
            continue;
        }
        const auto r = box(item.rect);
        drawButtonGlass(r, 1, true, false, item.kind != details_layout::Kind::primary || context_->primary_enabled);
        if (item.kind == details_layout::Kind::primary && context_->primary_enabled) {
            brush(uiAccent(.32f));
            target_->FillRoundedRectangle(corners::rect(r, 26, 26), solid_.Get());
        }
        btnHover(item.action, r);
    }
    if (actions.mod_tip) {
        for (const bool dismiss : {false, true}) {
            const auto r = box(layout.modTip(dismiss));
            drawButtonGlass(r);
            brush(uiAccent(.14f));
            target_->FillRoundedRectangle(corners::rect(r, 23, 23), solid_.Get());
            btnHover(dismiss ? details_layout::dismiss_mods_action : details_layout::mods_action, r);
        }
    }
    if (focus && !focus->card() && !focus->media()) {
        auto r = box(focus->rect);
        if (context_->details_glide) { const auto& g = *context_->details_glide; r = D2D1::RectF(g.left, g.top, g.right, g.bottom); }
        drawButtonFocus(r);
        if (context_->press_seconds >= 0 && context_->press_seconds < .16f &&
            (focus->kind != details_layout::Kind::primary || context_->primary_enabled)) {
            const float pulse = 1 - context_->press_seconds / .16f;
            brush(uiAccent(.38f * pulse * pulse));
            target_->FillRoundedRectangle(corners::rect(r, 26, 26), solid_.Get());
            ui_animating_ = true;
        }
    }
    {
        if (actions.mod_tip) {
            const auto a = layout.modTip(false), close = layout.modTip(true);
            const float cy = (a.top + a.bottom) * .5f;
            const auto ink = buttonInk(focused(details_layout::mods_action));
            desktopGlyph(0xE734, a.left + 26, cy, 18, focused(details_layout::mods_action) ? ink : uiAccent());
            textLine(context_->mod_tip_title + L"   ·   " + context_->mod_tip, a.left + 48, cy, a.right - a.left - 100, settings_body_font_.Get(), ink);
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
        if (item.kind == Kind::stream) {
            const auto ink = buttonInk(focused(item.action), true);
            if (!desktopBrand("app:moonlight", (r.left + r.right) * 0.5f, (r.top + r.bottom) * 0.5f, 20.0f, ink))
                desktopGlyph(0xE7F4, (r.left + r.right) * 0.5f, (r.top + r.bottom) * 0.5f, 19, ink);
            continue;
        }
        if (item.kind == Kind::close) { // ✕: two strokes on the button's centre.
            const auto ink = buttonInk(focused(item.action), enabled);
            const float cx = (r.left + r.right) * 0.5f, cy = (r.top + r.bottom) * 0.5f, d = 7.5f;
            line(cx - d, cy - d, cx + d, cy + d, ink, 2.4f); line(cx - d, cy + d, cx + d, cy - d, ink, 2.4f);
            continue;
        }
        if (item.kind == Kind::pill) { // Icon when idle; expands smoothly on focus or hover to show status + list arrow.
            const auto& pill = context_->plugin_pills[static_cast<size_t>(item.action - details_layout::pill_action)];
            const auto ink = buttonInk(focused(item.action), enabled);
            const float cy = (r.top + r.bottom) * 0.5f;
            if (pill.icon && pill.expand < 0.02f) {
                desktopGlyph(pill.icon, (r.left + r.right) * 0.5f, cy, 21, ink);
            } else {
                const float text_alpha = pill.icon ? render_detail::smoothFade((pill.expand - 0.15f) / 0.85f) : 1.0f;
                const float icon_x = std::lerp(r.left + (r.bottom - r.top) * 0.5f, r.left + 31.0f, pill.expand);
                target_->PushAxisAlignedClip(box(r), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                if (pill.icon) desktopGlyph(pill.icon, icon_x, cy, 21, ink);
                if (text_alpha > 0.01f) {
                    auto faded = ink;
                    faded.a *= text_alpha;
                    textLine(pill.text, r.left + (pill.icon ? 50 : 22), cy, std::max(1.0f, r.right - r.left - (pill.icon ? 90 : 62)), action_font_.Get(), faded, DWRITE_TEXT_ALIGNMENT_LEADING);
                    desktopGlyph(0xE70D, r.right - 26, cy, 13, faded);
                }
                target_->PopAxisAlignedClip();
            }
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

    // Cards: frosted panels peeking softly from the bottom edge until scrolled up into view.
    auto* stroke = roundStroke();
    const float peek_rest = std::clamp(1.0f - (media ? media->scroll : 0.0f) / 110.0f, 0.0f, 1.0f);
    // Fade as the cards leave the viewport. Capture the glass before layering the content.
    const float t_cards = std::clamp((layout.cardsBottom() - 48.0f) / layout.cardHeight(), 0.0f, 1.0f);
    const float cards_alpha = t_cards * t_cards * (3.0f - 2.0f * t_cards);
    const bool cards_shown = cards_alpha > 0.001f;
    const auto card = [&](settings_ui::Rect r, const std::wstring& heading, int icon_kind, float hover, float reveal = 1.0f) {
        const float opacity = cards_alpha * reveal;
        const auto rr = corners::rect(box(r), 18, 18);
        const float rest_dim = 1.0f - 0.16f * peek_rest;
        glassFill(glassPanel(rr, 18), D2D1::ColorF(0.05f + 0.03f * hover, 0.055f + 0.035f * hover, 0.07f + 0.04f * hover, (0.68f + 0.08f * hover) * rest_dim), opacity);
        if (opacity < 0.999f)
            target_->PushLayer(D2D1::LayerParameters(box(r), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), opacity), nullptr);
        if (hover > 0.003f) {
            brush(gray(1, 0.06f * hover));
            target_->FillRoundedRectangle(rr, solid_.Get());
            brush(gray(1, 0.28f * hover));
            target_->DrawRoundedRectangle(rr, solid_.Get(), 1.4f);
        }
        drawCardIcon(icon_kind, r.left + 32, r.top + 30, 1.0f);
        textLine(heading, r.left + 50, r.top + 30, r.right - r.left - 74, friend_section_font_.Get(), gray(0.66f + 0.20f * hover));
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
    const auto endCard = [&](float reveal = 1.0f) {
        if (cards_alpha * reveal < 0.999f) target_->PopLayer();
    };
    // Description (replaced by "Gdzie skończyłeś" when save progress is available for this game).
    if (cards_shown && actions.description >= 0) {
        const auto r = layout.description(actions);
        if (context_->save_resume && !context_->save_resume->empty()) {
            card(r, tr(L"Gdzie skończyłeś"), 2, cardHover(0x6202u, actions.description));
            drawSaveResume(*context_->save_resume, r.left + 24, r.top + 56, r.right - r.left - 48, 1.0f, false, false, true);
        } else {
            card(r, tr(L"Opis"), 2, cardHover(0x6202u, actions.description));
            const auto description = context_->details_loading ? std::wstring(tr(L"Pobieranie opisu gry…")) :
                info && !info->description.empty() ? info->description :
                info && !info->error.empty() ? info->error : std::wstring(tr(L"Opis gry nie jest dostępny."));
            const auto metrics = typeMetrics(details_body_font_.Get());
            const int lines = std::max(1, static_cast<int>((r.bottom - r.top - 56 - 20) / std::max(1.0f, metrics.line)));
            if (context_->details_loading) drawSkeleton(D2D1::RectF(r.left + 24, r.top + 52, r.right - 24, r.bottom - 20), std::min(lines, 5), metrics.line);
            else paragraph(description, r.left + 24, r.top + 52, r.right - r.left - 48, details_body_font_.Get(), D2D1::ColorF(0.80f, 0.82f, 0.85f), lines);
        }
        endCard();
    }
    // Facts table: optional PCGamingWiki / Anti-Cheat chips at the top, then label/value rows; opens metadata modal.
    if (cards_shown && actions.facts >= 0) {
        const auto r = layout.facts(actions);
        card(r, tr(L"Informacje"), 3, cardHover(0x6203u, actions.facts));
        float top = r.top + 50; // Its first row beside the first line of Opis.
        if (!context_->tech_badges.empty()) {
            drawModBadges(context_->tech_badges, r.left + 24, r.top + 60, r.right - 20, friend_status_font_.Get(), 22);
            top = r.top + 86;
        }
        std::vector<std::pair<const wchar_t*, std::wstring>> rows;
        if (info) {
            rows = {{tr(L"Developer"), info->developer}, {tr(L"Wydawca"), info->publisher}, {tr(L"Premiera"), render_detail::releaseText(info->release_date)},
                    {tr(L"Gatunek"), info->genres}};
            if (!info->players.empty()) rows.push_back({tr(L"Gracze"), info->players});
            if (!info->score.empty()) rows.push_back({tr(L"Ocena"), info->score});
        }
        std::erase_if(rows, [](const auto& row) { return row.second.empty(); });
        if (rows.empty() && context_->details_loading) drawSkeleton(D2D1::RectF(r.left + 24, top - 6, r.right - 24, r.bottom - 20), 4, 32);
        else if (rows.empty() && context_->tech_badges.empty())
            paragraph(tr(L"Brak informacji o grze."), r.left + 24, r.top + 52, r.right - r.left - 48, details_body_font_.Get(), D2D1::ColorF(0.80f, 0.82f, 0.85f), 2);
        const float step = rows.empty() ? 0 : std::min(34.0f, (r.bottom - 18 - top) / rows.size());
        const float label_width = std::min(130.0f, (r.right - r.left - 48) * 0.36f);
        for (size_t i = 0; i < rows.size(); ++i) {
            const float y = top + step * (static_cast<float>(i) + 0.5f) - 4;
            labelLine(rows[i].first, r.left + 24, y, label_width, settings_body_font_.Get(), palette::muted());
            textLine(rows[i].second, r.left + 24 + label_width + 12, y, r.right - r.left - 60 - label_width,
                     settings_body_font_.Get(), gray(0.95f));
        }
        endCard();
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
        endCard();
    }
    // Achievements: placed last so async loading never shifts Opis / Informacje / Czas gry, with a fast fade-in.
    const bool has_achievements = actions.achievements >= 0 && info && info->achievements_total > 0;
    const float ach_alpha = smoothHover(0x62500000ull ^ ghash, has_achievements);
    if (cards_shown && has_achievements && ach_alpha > 0.005f) {
        const auto r = layout.progressCard(actions, false);
        details_achievements_ = r;
        card(r, tr(L"Osiągnięcia"), 0, cardHover(0x6200u, actions.achievements), ach_alpha);
        drawAchievementRing(r, info->achievements_unlocked, info->achievements_total, 1.0f);
        endCard(ach_alpha);
    }
    // Gliding focus outline drawn once above all 4 cards so it never clips behind neighbours or jumps padding.
    if (cards_shown && focus && focus->card()) {
        auto h = box(focus->rect);
        if (context_->details_glide) { const auto& g = *context_->details_glide; h = D2D1::RectF(g.left, g.top, g.right, g.bottom); }
        const float rad = std::clamp(context_->details_focus_radius, 0.0f, std::min(h.right - h.left, h.bottom - h.top) * 0.5f);
        drawGlassCardFocus(h, rad, cardFocusTint(), cards_alpha);
    }
    if (actions.media()) drawDetailsMedia(layout, actions, context_->detail_action);
    // Soft bottom vignette over the peeking edge of the cards while resting at scroll == 0.
    if (peek_rest > 0.01f && cards_shown) {
        ComPtr<ID2D1GradientStopCollection> stops;
        ComPtr<ID2D1LinearGradientBrush> fade;
        const D2D1_GRADIENT_STOP edge[] = {{0.0f, D2D1::ColorF(0.006f, 0.008f, 0.012f, 0.0f)},
                                           {1.0f, D2D1::ColorF(0.006f, 0.008f, 0.012f, 0.88f * peek_rest)}};
        if (SUCCEEDED(createStops(edge, 2, stops.GetAddressOf())) &&
            SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, height - 62.0f), D2D1::Point2F(0, height)),
                                                         stops.Get(), fade.GetAddressOf())))
            target_->FillRectangle(D2D1::RectF(0, height - 62.0f, width, height), fade.Get());
    }
    controls();
    if (media && media->viewer) drawShotViewer(media->shot, media->shots);
    if (context_->detail_modal) drawPsfiveCardModal(game.name, *context_->detail_modal);
    else if (context_->detail_text_view) drawPsfiveTextView(game.name, info ? info->description : std::wstring{}, context_->detail_text_scroll);
}

// A cup with two handles on a stem and a base: the achievements' pictogram.
void Renderer::drawTrophy(float cx, float cy, float alpha) {
    const auto ink = palette::gold(alpha);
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
    target_->FillRoundedRectangle(corners::rect(D2D1::RectF(cx - 5, cy + 5.5f, cx + 5, cy + 8.5f), 1.2f, 1.2f), solid_.Get());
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
            target_->FillRoundedRectangle(corners::rect(D2D1::RectF(r.left + 24, bar, r.right - 24, bar + 6), 3, 3), solid_.Get());
            if (shown_share > 0) {
                brush(uiAccent(alpha));
                target_->FillRoundedRectangle(corners::rect(D2D1::RectF(r.left + 24, bar,
                    r.left + 24 + inner * shown_share, bar + 6), 3, 3), solid_.Get());
            }
        }
    } else if (!comparison->status.empty()) textLine(comparison->status, r.left + 24, r.bottom - 40, inner, settings_body_font_.Get(), palette::muted(alpha));
}

float Renderer::detailPillWidth(const std::wstring& label, bool icon) {
    return action_font_ ? std::min(380.0f, std::ceil(textAdvance(label, action_font_.Get())) + (icon ? 98.0f : 70.0f)) : 0.0f;
}

ui::Chip Renderer::badgeChip(const GameBadge& badge, IDWriteTextFormat* font, float height, bool on_picture) const {
    using Mark = GameBadge::Mark;
    ui::Chip chip{.text = badge.text, .tone = on_picture ? ui::Tone::plate : ui::Tone::neutral, .height = height, .font = font, .icon = badge.icon};
    switch (badge.mark) {
    case Mark::hdr: chip.tone = ui::Tone::accent; chip.solid = true; break;
    case Mark::aurelia: chip.dot = uiAccent(); break;
    case Mark::allowed: case Mark::verified: chip.dot = D2D1::ColorF(0.36f, 0.82f, 0.45f); break;
    case Mark::blocked: case Mark::borked: chip.dot = D2D1::ColorF(0.92f, 0.26f, 0.26f); break;
    case Mark::platinum: chip.dot = D2D1::ColorF(0.62f, 0.74f, 0.88f); break;
    case Mark::gold: chip.dot = D2D1::ColorF(0.85f, 0.71f, 0.23f); break;
    case Mark::silver: case Mark::unsupported: chip.dot = D2D1::ColorF(0.62f, 0.64f, 0.68f); break;
    case Mark::bronze: chip.dot = D2D1::ColorF(0.80f, 0.50f, 0.20f); break;
    case Mark::playable: chip.dot = D2D1::ColorF(0.95f, 0.78f, 0.25f); break;
    case Mark::plain: case Mark::plugin: break;
    }
    return chip;
}

float Renderer::drawModBadges(const std::vector<GameBadge>& badges, float x, float cy, float right, IDWriteTextFormat* font, float height, bool on_picture) {
    for (const auto& badge : badges) {
        auto chip = badgeChip(badge, font, height, on_picture);
        if (x + chipWidth(chip) > right) break;
        chip.left = x; chip.y = cy;
        x += draw(chip) + 8;
    }
    return x;
}

float Renderer::drawSaveResume(const save_resume::Entry& entry, float left, float top, float width, float alpha, bool with_heading, bool shadow, bool draw) {
    auto putLine = [&](const std::wstring& line, float x, float y, float w, IDWriteTextFormat* fmt, D2D1_COLOR_F ink, float h) {
        if (draw) {
            const float cy = y + h * 0.5f;
            if (shadow) textLine(line, x + 1.0f, cy + 1.6f, w, fmt, D2D1::ColorF(0, 0, 0, 0.62f * alpha));
            textLine(line, x, cy, w, fmt, ink);
        }
    };
    auto drawWrapped = [&](const std::wstring& body, float x, float y, float w, IDWriteTextFormat* fmt, D2D1_COLOR_F ink, int max_lines) -> float {
        const float line_h = std::max(18.0f, typeMetrics(fmt).line);
        const float cap_h = line_h * static_cast<float>(max_lines) + 2.0f;
        ComPtr<IDWriteTextLayout> layout;
        if (!dwrite_ || w <= 1.0f || FAILED(dwrite_->CreateTextLayout(body.c_str(), static_cast<UINT32>(body.size()), fmt, w, cap_h, layout.GetAddressOf()))) {
            return line_h;
        }
        layout->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
        DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_WORD, 0, 0};
        ComPtr<IDWriteInlineObject> ellipsis;
        if (SUCCEEDED(dwrite_->CreateEllipsisTrimmingSign(fmt, ellipsis.GetAddressOf()))) layout->SetTrimming(&trimming, ellipsis.Get());
        DWRITE_TEXT_METRICS m{};
        float h = line_h;
        if (SUCCEEDED(layout->GetMetrics(&m))) {
            const int lines = std::clamp(static_cast<int>(m.lineCount), 1, max_lines);
            h = std::min(cap_h, std::ceil(static_cast<float>(lines) * line_h));
        }
        if (draw) {
            if (shadow) {
                brush(D2D1::ColorF(0, 0, 0, 0.58f * alpha));
                target_->DrawTextLayout(D2D1::Point2F(x + 1.0f, y + 1.5f), layout.Get(), solid_.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }
            brush(ink);
            target_->DrawTextLayout(D2D1::Point2F(x, y), layout.Get(), solid_.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        }
        return h;
    };
    float y = top;
    if (with_heading) {
        if (draw) {
            const float dy = y + 9.0f;
            if (shadow) {
                brush(D2D1::ColorF(0, 0, 0, 0.55f * alpha));
                target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(left + 4.2f, dy + 1.2f), 3.4f, 3.4f), solid_.Get());
            }
            brush(uiAccent(0.95f * alpha));
            target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(left + 3.4f, dy), 3.4f, 3.4f), solid_.Get());
        }
        putLine(upper(tr(L"Gdzie skończyłeś")), left + 14.0f, y, std::max(1.0f, width - 14.0f), friend_section_font_.Get(), gray(0.76f, alpha), 19.0f);
        y += 24.0f;
    }
    if (!entry.title.empty()) {
        putLine(entry.title, left, y, width, category_font_.Get(), gray(0.98f, alpha), 31.0f);
        y += 33.0f;
    }
    const std::wstring& body = !entry.synopsis.empty() ? entry.synopsis : entry.detail;
    if (!body.empty()) {
        const int max_lines = entry.synopsis.empty() ? 2 : 3;
        y += drawWrapped(body, left, y, width, details_body_font_.Get(), gray(0.84f, alpha), max_lines) + 4.0f;
    }
    if (!entry.stats.empty()) {
        y += 6.0f;
        const std::wstring sep = L"  \u2022  ";
        const float sep_w = std::ceil(textAdvance(sep, prompt_body_font_.Get()));
        const float row_h = 24.0f;
        const float max_x = left + width;
        float x = left;
        int lines = 1;
        for (size_t i = 0; i < entry.stats.size(); ++i) {
            const auto& stat = entry.stats[i];
            const float adv = std::min(width, std::ceil(textAdvance(stat, prompt_body_font_.Get())) + 2.0f);
            const bool need_sep = x > left;
            const float needed = (need_sep ? sep_w : 0.0f) + adv;
            if (need_sep && x + needed > max_x) {
                if (lines >= 2) break;
                x = left;
                y += row_h + 3.0f;
                ++lines;
            }
            if (x > left) {
                putLine(sep, x, y, sep_w + 2.0f, prompt_body_font_.Get(), uiAccent(0.72f * alpha), row_h);
                x += sep_w;
            }
            const D2D1_COLOR_F stat_ink = i == 0 ? gray(0.98f, alpha) : gray(0.86f, alpha);
            putLine(stat, x, y, std::min(adv, std::max(1.0f, max_x - x)), prompt_body_font_.Get(), stat_ink, row_h);
            x += adv;
        }
        y += row_h;
    }
    return y - top;
}

float Renderer::drawDesktopSaveResume(const save_resume::Entry& entry, float left, float top, float width, bool with_heading) {
    auto drawWrapped = [&](const std::wstring& body, float x, float y, float w, IDWriteTextFormat* fmt, D2D1_COLOR_F ink, int max_lines) -> float {
        const float line_h = std::max(16.0f, typeMetrics(fmt).line);
        const float cap_h = line_h * static_cast<float>(max_lines) + 2.0f;
        ComPtr<IDWriteTextLayout> layout;
        if (!dwrite_ || w <= 1.0f || FAILED(dwrite_->CreateTextLayout(body.c_str(), static_cast<UINT32>(body.size()), fmt, w, cap_h, layout.GetAddressOf()))) {
            return line_h;
        }
        layout->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
        DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_WORD, 0, 0};
        ComPtr<IDWriteInlineObject> ellipsis;
        if (SUCCEEDED(dwrite_->CreateEllipsisTrimmingSign(fmt, ellipsis.GetAddressOf()))) layout->SetTrimming(&trimming, ellipsis.Get());
        DWRITE_TEXT_METRICS m{};
        float h = line_h;
        if (SUCCEEDED(layout->GetMetrics(&m))) {
            const int lines = std::clamp(static_cast<int>(m.lineCount), 1, max_lines);
            h = std::min(cap_h, std::ceil(static_cast<float>(lines) * line_h));
        }
        brush(ink);
        target_->DrawTextLayout(D2D1::Point2F(x, y), layout.Get(), solid_.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        return h;
    };
    float y = top;
    if (with_heading) {
        brush(uiAccent(0.92f));
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(left + 3.0f, y + 8.0f), 2.8f, 2.8f), solid_.Get());
        textLine(upper(tr(L"Gdzie skończyłeś")), left + 12.0f, y + 8.0f, std::max(1.0f, width - 12.0f), desktop_label_font_.Get(), palette::muted());
        y += 22.0f;
    }
    if (!entry.title.empty()) {
        textLine(entry.title, left, y + 11.0f, width, desktop_button_font_.Get(), palette::text());
        y += 26.0f;
    }
    const std::wstring& body = !entry.synopsis.empty() ? entry.synopsis : entry.detail;
    if (!body.empty()) {
        const int max_lines = entry.synopsis.empty() ? 2 : 3;
        y += drawWrapped(body, left, y, width, desktop_font_.Get(), gray(0.80f), max_lines) + 4.0f;
    }
    if (!entry.stats.empty()) {
        y += 5.0f;
        const std::wstring sep = L"  \u2022  ";
        const float sep_w = std::ceil(textAdvance(sep, desktop_font_.Get()));
        const float row_h = 20.0f;
        const float max_x = left + width;
        float x = left;
        int lines = 1;
        for (size_t i = 0; i < entry.stats.size(); ++i) {
            const auto& stat = entry.stats[i];
            const float adv = std::min(width, std::ceil(textAdvance(stat, desktop_font_.Get())) + 2.0f);
            const bool need_sep = x > left;
            const float needed = (need_sep ? sep_w : 0.0f) + adv;
            if (need_sep && x + needed > max_x) {
                if (lines >= 2) break;
                x = left;
                y += row_h + 2.0f;
                ++lines;
            }
            if (x > left) {
                textLine(sep, x, y + row_h * 0.5f, sep_w + 2.0f, desktop_font_.Get(), uiAccent(0.70f));
                x += sep_w;
            }
            textLine(stat, x, y + row_h * 0.5f, std::min(adv, std::max(1.0f, max_x - x)), desktop_font_.Get(),
                     i == 0 ? palette::text() : gray(0.82f));
            x += adv;
        }
        y += row_h;
    }
    return y - top;
}
