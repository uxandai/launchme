#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "desktop_view.hpp"
#include "friends_layout.hpp"
#include "ui_motion.hpp"
#include <optional>
#include <d2d1helper.h>
#include <algorithm>
#include <cmath>

using render_detail::smoothFade;

// Unified frosted-glass search pill shared by Store tabs, Plugin pages, Global TV Search, and Library Search.
// Uses native Segoe Fluent Icons (desktopGlyph) and textLine() cap-height metrics for exact vertical centering.
void Renderer::drawStoreField(float left, float top, float right, float bottom, const std::wstring& query, const std::wstring& placeholder, bool typing, size_t caret, float alpha) {
    if (alpha <= 0.004f) return;
    const auto box = D2D1::RectF(left, top, right, bottom);
    const auto shape = pill(box);
    const float h = bottom - top;
    const float cy = (top + bottom) * 0.5f;
    IDWriteTextFormat* font = h >= 54.0f ? category_font_.Get() : menu_font_.Get();

    if (typing) {
        auto glow = uiAccent();
        glow.a = 0.22f * alpha;
        brush(glow);
        const auto outer = D2D1::RectF(left - 3.0f, top - 3.0f, right + 3.0f, bottom + 3.0f);
        target_->DrawRoundedRectangle(pill(outer), solid_.Get(), 5.0f);
    }

    glassFill(glassPanel(shape), palette::gray(typing ? 0.16f : 0.06f, (typing ? 0.88f : 0.64f) * alpha));
    if (typing) {
        auto accent = uiAccent();
        accent.a = 0.95f * alpha;
        brush(accent);
        target_->DrawRoundedRectangle(shape, solid_.Get(), 2.2f);
    } else {
        brush(palette::gray(1.0f, 0.12f * alpha));
        target_->DrawRoundedRectangle(shape, solid_.Get(), 1.0f);
    }

    // Native search glyph on the left
    const float icon_x = left + h * 0.50f;
    auto icon_col = typing ? uiAccent(alpha) : D2D1::ColorF(0.64f, 0.68f, 0.72f, alpha);
    desktopGlyph(desktop_ui::glyph::search, icon_x, cy, 18.0f, icon_col);

    // Native close "×" glyph on the right when text is present
    const float right_pad = query.empty() ? 24.0f : 56.0f;
    if (!query.empty()) {
        desktopGlyph(desktop_ui::glyph::close, right - 28.0f, cy, 13.0f,
                     D2D1::ColorF(0.80f, 0.83f, 0.87f, (typing ? 0.92f : 0.65f) * alpha));
    }

    const float text_x = left + h * 0.50f + 24.0f;
    const float room = std::max(40.0f, right - text_x - right_pad);
    const bool blink = typing && std::sin(elapsed_ * 4.5f) >= 0;
    const float caret_half = h * 0.23f;

    if (query.empty()) {
        if (blink) {
            auto caret_col = uiAccent(alpha);
            brush(caret_col);
            target_->FillRoundedRectangle(corners::rect(D2D1::RectF(text_x, cy - caret_half, text_x + 2.4f, cy + caret_half), 1.2f, 1.2f), solid_.Get());
        }
        textLine(placeholder, text_x + (typing ? 9.0f : 0.0f), cy, room - 10.0f, font,
                 D2D1::ColorF(1, 1, 1, (typing ? 0.62f : 0.36f) * alpha));
    } else {
        target_->PushAxisAlignedClip(D2D1::RectF(text_x - 2.0f, top + 2.0f, text_x + room + 4.0f, bottom - 2.0f), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        const size_t clamped_caret = std::min(caret, query.size());
        const float caret_x = textAdvance(query.substr(0, clamped_caret), font);
        const float shift = caret_x > room - 6.0f ? (caret_x - (room - 6.0f)) : 0.0f;
        textLine(query, text_x - shift, cy, std::max(room, caret_x + 64.0f), font,
                 D2D1::ColorF(0.97f, 0.97f, 0.97f, (typing ? 1.0f : 0.78f) * alpha));
        if (blink) {
            auto caret_col = uiAccent(alpha);
            brush(caret_col);
            const float cx = text_x + caret_x - shift;
            target_->FillRoundedRectangle(corners::rect(D2D1::RectF(cx, cy - caret_half, cx + 2.4f, cy + caret_half), 1.2f, 1.2f), solid_.Get());
        }
        target_->PopAxisAlignedClip();
    }
}

void Renderer::drawFilterGlyph(D2D1_RECT_F box, D2D1_COLOR_F ink) {
    const float cx = (box.left + box.right) * 0.5f, cy = (box.top + box.bottom) * 0.5f;
    // Funnel: three narrowing bars matching Library's filter icon (library_renderer.cpp).
    line(cx - 8.5f, cy - 5.5f, cx + 8.5f, cy - 5.5f, ink, 2.0f);
    line(cx - 5.2f, cy, cx + 5.2f, cy, ink, 2.0f);
    line(cx - 2.0f, cy + 5.5f, cx + 2.0f, cy + 5.5f, ink, 2.0f);
}

void Renderer::drawStoreTile(const plugin_ui::Row& row, size_t index, D2D1_RECT_F picture, bool focused, bool hovered, IDWriteTextFormat* word_font,
                             IDWriteTextFormat* title_font, IDWriteTextFormat* note_font, float caption, bool draw_ring, int about_lines, float about_room) {
    const uint64_t key = (static_cast<uint64_t>(index) << 16) ^ static_cast<uint64_t>(row.tone) ^ (row.title.empty() ? 0u : static_cast<uint64_t>(row.title.front()));
    auto& spring = store_tile_springs_[key];
    auto& last_at = store_tile_at_[key];
    const float target_pop = focused ? 1.0f : hovered ? 0.36f : 0.0f;
    const float raw_dt = last_at > 0.0f ? (elapsed_ - last_at) : 0.016f;
    last_at = elapsed_;
    const float step_dt = std::clamp(raw_dt, 0.001f, 0.05f);
    spring.step(target_pop, step_dt, spring::bounce.omega, spring::bounce.zeta);
    if (!spring.settled(target_pop, 0.005f)) ui_animating_ = true;
    const float pop = std::clamp(spring.value, -0.08f, 1.25f);

    const float base_w = picture.right - picture.left, base_h = picture.bottom - picture.top;
    const bool big = row.span > 1; // Two columns by two lines, its words over the picture.
    if (big) caption = 0;
    const float scale = 1.0f + (big ? 0.018f : 0.052f) * pop;
    const float dx = base_w * (scale - 1.0f) * 0.5f;
    const float dy = base_h * (scale - 1.0f) * 0.5f;
    const float lift = 4.0f * std::max(0.0f, pop);
    const auto card = D2D1::RectF(picture.left - dx, picture.top - dy - lift, picture.right + dx, picture.bottom + dy - lift);
    const float width = card.right - card.left, height = card.bottom - card.top;
    const float radius = std::min(16.0f, height * 0.1f);
    const bool tall = height > width; // A poster (Recompy).

    if (pop > 0.04f) {
        const float sa = std::clamp(pop, 0.0f, 1.0f);
        const auto sh = D2D1::RectF(card.left - 4 * sa, card.top + 8 * sa, card.right + 4 * sa, card.bottom + 14 * sa);
        brush(D2D1::ColorF(0, 0, 0, 0.44f * sa));
        target_->FillRoundedRectangle(corners::rect(sh, radius + 4, radius + 4), solid_.Get());
    }

    const bool mark = row.image.starts_with("logo:") || row.image.starts_with("system:") || (row.image.empty() && row.artwork_name.empty());
    // The desktop window: the picture and its caption are one card (the window's material), the picture
    // rounded with it at the top only, as Zrzuty ekranu's tiles.
    const bool joined = desktop_style_ && caption > 0;
    const auto whole = D2D1::RectF(card.left, card.top, card.right, card.bottom + caption + about_room);
    if (joined) {
        desktopCard({whole.left, whole.top, whole.right, whole.bottom}, radius, hovered || focused ? 1.0f : 0.0f, 0.55f);
        target_->PushAxisAlignedClip(D2D1::RectF(card.left - 1, card.top - 1, card.right + 1, card.bottom), D2D1_ANTIALIAS_MODE_ALIASED);
    }
    const auto picture_box = joined ? D2D1::RectF(card.left, card.top, card.right, card.bottom + radius + 2) : card;
    const bool loaded = index < covers_.size() && covers_[index].loaded();
    // A brand's colour with its name on it is a picture as well: the same in the light interface.
    std::optional<OwnColours> own(std::in_place, *this, own_colours_ || (!big && !row.more));
    brush(row.tone ? D2D1::ColorF(row.tone, 0.92f) : D2D1::ColorF(0.11f, 0.12f, 0.15f, 0.90f));
    target_->FillRoundedRectangle(corners::rect(picture_box, radius, radius), solid_.Get());
    if (row.tone && mark && !tall) { // A brand's colour lit from its upper corner, its mark large and faint behind.
        const D2D1_COLOR_F tone = D2D1::ColorF(row.tone);
        const D2D1_GRADIENT_STOP shades[]{{0, D2D1::ColorF(tone.r + (1 - tone.r) * 0.30f, tone.g + (1 - tone.g) * 0.30f, tone.b + (1 - tone.b) * 0.30f, 1)},
                                          {0.55f, D2D1::ColorF(tone.r, tone.g, tone.b, 1)}, {1, D2D1::ColorF(tone.r * 0.45f, tone.g * 0.45f, tone.b * 0.45f, 1)}};
        Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> stops;
        Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> light;
        if (SUCCEEDED(createStops(shades, 3, stops.GetAddressOf())) &&
            SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(card.left, card.top), D2D1::Point2F(card.right, card.bottom)), stops.Get(), light.GetAddressOf())))
            target_->FillRoundedRectangle(corners::rect(picture_box, radius, radius), light.Get());
        if (loaded) {
            target_->PushAxisAlignedClip(card, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            fillImage(covers_[index], D2D1::RectF(card.left + width * 0.52f, card.top - height * 0.10f, card.right + width * 0.22f, card.bottom + height * 0.10f), 0, 0.10f * reveal(covers_[index]), false, nullptr, true);
            target_->PopAxisAlignedClip();
        }
    }

    if (loaded && mark) {
        const auto inner = D2D1::RectF(card.left + width * 0.24f, card.top + height * 0.24f, card.right - width * 0.24f, card.bottom - height * 0.24f);
        fillImage(covers_[index], inner, 0, reveal(covers_[index]), false, nullptr, true);
    } else if (loaded && tall) {
        fillPoster(covers_[index], picture_box, radius, reveal(covers_[index]), false, nullptr);
    } else if (loaded) {
        fillImage(covers_[index], picture_box, radius, reveal(covers_[index]), false);
    } else if (tall) {
        desktopCenteredText(row.title, (card.left + card.right) * 0.5f, card.top + height * 0.40f, width - 28, title_font, D2D1::ColorF(1, 1, 1, 0.92f), 5);
    } else if (row.more) {
        textLine(row.title, card.left + 18, (card.top + card.bottom) * 0.5f - 12, width - 36, title_font, palette::text(), DWRITE_TEXT_ALIGNMENT_CENTER);
        desktopGlyph(desktop_ui::glyph::chevron_right, (card.left + card.right) * 0.5f, (card.top + card.bottom) * 0.5f + 20, 15, uiAccent());
    } else if (!big) { // No picture: its colour alone (no lighter band across its upper half), the name in the middle.
        textLine(row.title, card.left + 18, (card.top + card.bottom) * 0.5f, width - 36, word_font, D2D1::ColorF(1, 1, 1, 0.92f), DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    own.reset();
    if (big) { // The words' ground: the picture sinks into the dark towards its foot.
        const D2D1_GRADIENT_STOP shades[]{{0, D2D1::ColorF(0.02f, 0.025f, 0.035f, 0)}, {0.45f, D2D1::ColorF(0.02f, 0.025f, 0.035f, 0.10f)}, {1, D2D1::ColorF(0.02f, 0.025f, 0.035f, 0.94f)}};
        Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> stops;
        Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> fade;
        if (SUCCEEDED(createStops(shades, 3, stops.GetAddressOf())) &&
            SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, card.top), D2D1::Point2F(0, card.bottom)), stops.Get(), fade.GetAddressOf())))
            target_->FillRoundedRectangle(corners::rect(card, radius, radius), fade.Get());
    }
    if (joined) target_->PopAxisAlignedClip();

    if (joined) {
        if (desktopSeamless()) desktopSpecularRim({whole.left, whole.top, whole.right, whole.bottom}, radius, 0.72f + 0.38f * (hovered || focused ? 1.0f : 0.0f));
        else desktopStroke({whole.left, whole.top, whole.right, whole.bottom}, radius, palette::gray(1, focused ? 0.24f : hovered ? 0.16f : 0.08f));
    } else {
        brush(D2D1::ColorF(1, 1, 1, focused ? 0.24f : hovered ? 0.16f : 0.09f));
        target_->DrawRoundedRectangle(corners::rect(card, radius, radius), solid_.Get(), 1.0f);
        if (hovered && !focused) {
            brush(D2D1::ColorF(1, 1, 1, 0.06f));
            target_->FillRoundedRectangle(corners::rect(card, radius, radius), solid_.Get());
        }
    }

    if (row.progress < -1.5f) { // Under way without a share: a light going back and forth.
        const auto track = D2D1::RectF(card.left + 12, card.bottom - 16, card.right - 12, card.bottom - 9);
        brush(D2D1::ColorF(0, 0, 0, 0.62f)); target_->FillRoundedRectangle(pill(track), solid_.Get());
        const float room = track.right - track.left, length = room * 0.3f, x = track.left + (room - length) * (0.5f + 0.5f * std::sin(elapsed_ * 2.1f));
        brush(uiAccent()); target_->FillRoundedRectangle(pill(D2D1::RectF(x, track.top, x + length, track.bottom)), solid_.Get());
    }
    if (row.progress >= 0) { // An installation under way: its bar over the picture's foot.
        const auto track = D2D1::RectF(card.left + 12, card.bottom - 16, card.right - 12, card.bottom - 9);
        brush(D2D1::ColorF(0, 0, 0, 0.62f)); target_->FillRoundedRectangle(pill(track), solid_.Get());
        const float filled = std::max(7.0f, (track.right - track.left) * std::clamp(row.progress, 0.0f, 1.0f));
        brush(uiAccent()); target_->FillRoundedRectangle(pill(D2D1::RectF(track.left, track.top, track.left + filled, track.bottom)), solid_.Get());
    }
    if (row.busy) ui_animating_ = true;
    if (!row.badge.empty()) {
        const float pad = 10, badge_height = big ? 28.0f : std::max(22.0f, caption * 0.36f);
        const float badge_width = std::min(width - 20, std::ceil(textAdvance(row.badge, note_font)) + 2 * pad);
        const auto box = D2D1::RectF(card.left + 10, card.top + 10, card.left + 10 + badge_width, card.top + 10 + badge_height);
        const float pulse = row.busy ? 0.75f + 0.25f * std::sin(elapsed_ * 4.0f) : 1.0f;
        brush(row.badge_strong ? D2D1::ColorF(0.96f, 0.96f, 0.96f, 0.96f) : D2D1::ColorF(0.04f, 0.05f, 0.06f, 0.78f * pulse));
        target_->FillRoundedRectangle(pill(box), solid_.Get());
        textLine(row.badge, box.left + pad, (box.top + box.bottom) * 0.5f, badge_width - 2 * pad, note_font,
                 row.badge_strong ? D2D1::ColorF(0.06f, 0.06f, 0.07f) : D2D1::ColorF(0.95f, 0.95f, 0.95f, pulse));
    }

    if (!row.corner.empty()) {
        const float w = std::ceil(textAdvance(row.corner, note_font)) + 18, h = big ? 28.0f : std::max(22.0f, caption * 0.36f);
        const float badge = row.badge.empty() ? 0 : std::ceil(textAdvance(row.badge, note_font)) + 20;
        if (w + badge + 26 < width) {
            draw(ui::Chip{.text = row.corner, .left = card.right - 10 - w, .y = card.top + 10 + h * 0.5f, .tone = ui::Tone::plate, .height = h, .font = note_font});
        }
    }

    if (focused && draw_ring) {
        auto ring_color = uiAccent();
        ring_color.a = std::clamp(0.4f + 0.6f * pop, 0.0f, 1.0f);
        brush(ring_color);
        const auto ring = D2D1::RectF(card.left - 3.5f, card.top - 3.5f, card.right + 3.5f, card.bottom + 3.5f);
        target_->DrawRoundedRectangle(corners::rect(ring, radius + 3.5f, radius + 3.5f), solid_.Get(), 3.0f);
    }

    // What it costs, ending at `right`: the old price struck through, then the new one. Returns its left edge.
    const auto price = [&](float right, float cy, IDWriteTextFormat* font, float room) {
        if (row.price.empty() && row.was.empty()) return right; // A free game has only what it used to cost.
        const float now_w = row.price.empty() ? 0.0f : std::ceil(textAdvance(row.price, font)) + 1;
        float left = right - now_w;
        if (now_w > 0) textLine(row.price, left, cy, now_w + 2, font, palette::text());
        if (const float was_w = row.was.empty() ? 0.0f : std::ceil(textAdvance(row.was, note_font)) + 1; was_w > 0 && now_w + was_w + 8 < room) {
            left -= was_w + (now_w > 0 ? 8.0f : 0.0f);
            textLine(row.was, left, cy, was_w + 2, note_font, palette::muted(0.8f));
            line(left - 1, cy, left + was_w, cy, palette::muted(0.8f), 1.2f);
        }
        return left - 10;
    };
    if (row.more) return;
    if (big) {
        const float x = card.left + 22, foot = card.bottom - 30;
        fadingLine(row.title, x, foot - (row.hasSubtitle() || !row.price.empty() ? 32.0f : 0.0f), width - 44, word_font, palette::text(), focused);
        const float right = price(card.right - 22, foot, title_font, width * 0.6f);
        if (row.hasSubtitle()) textLine(row.subtitle, x, foot, std::max(40.0f, right - x), note_font, D2D1::ColorF(0.82f, 0.85f, 0.89f));
        return;
    }
    // The caption: inside the joined card (desktop), else under the picture.
    const float cap_top = joined ? card.bottom : picture.bottom + 3.0f;
    const float cap_left = joined ? card.left + 12 : picture.left + 2, cap_w = joined ? width - 24 : base_w - 4;
    if (about_lines > 1) { // A plugin: its name, then what it does, close under it.
        const float name_y = cap_top + caption * 0.32f;
        textLine(row.title, cap_left, name_y, cap_w, title_font, row.enabled ? D2D1::ColorF(0.97f, 0.97f, 0.97f) : D2D1::ColorF(0.45f, 0.45f, 0.45f));
        paragraph(row.subtitle, cap_left, name_y + (joined ? 10.0f : 13.0f), cap_w, joined ? note_font : settings_body_font_.Get(), D2D1::ColorF(0.68f, 0.71f, 0.75f), about_lines);
        return;
    }
    fadingLine(row.title, cap_left, cap_top + caption * (row.hasSubtitle() || !row.price.empty() ? 0.32f : 0.5f), cap_w, title_font,
               row.enabled ? D2D1::ColorF(0.97f, 0.97f, 0.97f) : D2D1::ColorF(0.45f, 0.45f, 0.45f), focused || hovered);
    const float cap_right = price(cap_left + cap_w, cap_top + caption * 0.70f, note_font, cap_w - 64);
    if (row.hasSubtitle())
        fadingLine(row.subtitle, cap_left, cap_top + caption * 0.70f, cap_right - cap_left, note_font, D2D1::ColorF(0.68f, 0.71f, 0.75f), focused || hovered);
}

// A category of a store page: a pill, the shown one in the accent colour.
void Renderer::drawStoreChip(const plugin_ui::Row& row, D2D1_RECT_F r, bool focused, bool hovered) {
    draw(ui::Pick{.r = {r.left, r.top, r.right, r.bottom}, .text = row.title, .selected = row.selected, .focused = focused, .hover = hovered ? 1.0f : 0.0f,
                  .font = desktop_style_ ? desktop_font_.Get() : action_font_.Get()});
}

void Renderer::drawRatingRow(const plugin_ui::Row& row, int index, D2D1_RECT_F box, IDWriteTextFormat* font) {
    const float size = std::min(46.0f, (box.bottom - box.top) * 0.5f), step = size * 1.26f;
    const float left = box.left + 20, cy = (box.top + box.bottom) * 0.5f;
    for (int i = 0; i < 5; ++i) {
        const float cx = left + step * (static_cast<float>(i) + 0.5f);
        const int halves = std::clamp(row.rating - i * 2, 0, 2);
        if (halves < 2) desktopGlyph(desktop_ui::glyph::star, cx, cy, size, palette::gray(1.0f, 0.34f));
        if (!halves) continue;
        if (halves == 1) target_->PushAxisAlignedClip(D2D1::RectF(cx - step * 0.5f, cy - size, cx, cy + size), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        desktopGlyph(desktop_ui::glyph::star_fill, cx, cy, size, uiAccent());
        if (halves == 1) target_->PopAxisAlignedClip();
    }
    rating_stars_ = {{left, box.top, left + step * 5, box.bottom}, index};
    std::wstring words = row.title; // Until there is a rating: what to do.
    if (row.rating > 0) {
        words = std::to_wstring(row.rating / 2);
        if (row.rating % 2) words += i18n::language() == i18n::Language::en ? L".5" : L",5";
        words += L" / 5";
    }
    const float x = left + step * 5 + 24;
    textLine(words, x, cy, box.right - 22 - x, font, row.rating > 0 ? palette::text() : palette::muted(), DWRITE_TEXT_ALIGNMENT_TRAILING);
}

void Renderer::drawPluginPage(float origin, bool drawer) {
    rating_stars_ = {};
    const auto* content = drawer ? context_->plugin_drawer : context_->plugin_page;
    if (!content) return;
    const auto& page = *content;
    const float width = drawer ? friends_layout::drawer_width : viewport_.width;
    const bool want_search = page.showSearchBar();

    // Smooth search bar unfold animation (slides search bar in & glides grid down cleanly!)
    if (!drawer && !page.dialog) {
        if (store_search_owner_ != page.plugin) {
            store_search_progress_ = want_search ? 1.0f : 0.0f;
            store_search_at_ = elapsed_;
            store_search_owner_ = page.plugin;
        } else {
            const float step_dt = std::clamp(elapsed_ - store_search_at_, 0.001f, 0.05f);
            store_search_at_ = elapsed_;
            const float target = want_search ? 1.0f : 0.0f;
            store_search_progress_ += (target - store_search_progress_) * ui_motion::share(step_dt, 14.0f);
            if (std::abs(target - store_search_progress_) < 0.004f) store_search_progress_ = target;
            else ui_animating_ = true;
        }
    }
    const float unfold = (!drawer && !page.dialog) ? smoothFade(store_search_progress_) : 0.0f;
    const plugin_ui::Layout layout{width, viewport_.height, drawer, page.dialogShape(), unfold};

    // Real frosted translucent backdrop (identical to Pobierania / Ustawienia!)
    if (!drawer && !layout.dialog) {
        target_->Clear(shown(D2D1::ColorF(0.022f, 0.024f, 0.030f)));
        drawBackground();
        drawFrostedBackdrop(1);
    }

    // Smooth scroll interpolation
    if (!drawer && !layout.dialog) {
        if (!plugin_scroll_init_ || plugin_scroll_owner_ != page.plugin || plugin_scroll_title_ != page.title) {
            plugin_scroll_smooth_ = page.scroll;
            plugin_scroll_at_ = elapsed_;
            plugin_scroll_owner_ = page.plugin;
            plugin_scroll_title_ = page.title;
            plugin_scroll_init_ = true;
        } else {
            const float step_dt = std::clamp(elapsed_ - plugin_scroll_at_, 0.001f, 0.05f);
            plugin_scroll_at_ = elapsed_;
            plugin_scroll_smooth_ += (page.scroll - plugin_scroll_smooth_) * ui_motion::share(step_dt, 15.0f);
            if (std::abs(page.scroll - plugin_scroll_smooth_) < 0.35f) plugin_scroll_smooth_ = page.scroll;
            else ui_animating_ = true;
        }
    }
    const float active_scroll = (!drawer && !layout.dialog) ? plugin_scroll_smooth_ : page.scroll;

    // Subtle console-tone ambient aura over the frosted backdrop
    if (!drawer && !layout.dialog && page.focus >= 0 && page.focus < static_cast<int>(page.rows.size())) {
        const auto& frow = page.rows[static_cast<size_t>(page.focus)];
        if (frow.tone) {
            const auto tint = D2D1::ColorF(frow.tone, 1.0f);
            const D2D1_GRADIENT_STOP stops_data[] = {
                {0.0f, D2D1::ColorF(tint.r, tint.g, tint.b, 0.14f)},
                {0.60f, D2D1::ColorF(tint.r, tint.g, tint.b, 0.04f)},
                {1.0f, D2D1::ColorF(0, 0, 0, 0)}
            };
            Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> stops;
            Microsoft::WRL::ComPtr<ID2D1RadialGradientBrush> aura;
            if (SUCCEEDED(createStops(stops_data, 3, stops.GetAddressOf())) &&
                SUCCEEDED(target_->CreateRadialGradientBrush(
                    D2D1::RadialGradientBrushProperties(D2D1::Point2F(origin + width * 0.55f, viewport_.height * 0.25f),
                                                        D2D1::Point2F(0, 0), width * 0.65f, viewport_.height * 0.78f),
                    stops.Get(), aura.GetAddressOf()))) {
                target_->FillRectangle(D2D1::RectF(origin, 0, origin + width, viewport_.height), aura.Get());
            }
        }
    }

    if (layout.dialog) {
        const float enter = modalEntrance(0x5011u);
        brush(palette::gray(0, 0.72f * enter)); target_->FillRectangle(D2D1::RectF(0, 0, width, viewport_.height), solid_.Get());
        const float slide = (1.0f - enter) * 18.0f;
        const auto dialog_rect = D2D1::RectF(layout.left - 32, layout.panelTop() + slide, width - layout.left + 32, layout.bottom() + 24 + slide);
        tvModalShadow(dialog_rect, 22);
        glassFill(glassPanel(corners::rect(dialog_rect, 22, 22)), palette::gray(0.055f, 0.94f * enter));
        if (panel_borders_) {
            brush(palette::gray(1, 0.16f * enter));
            target_->DrawRoundedRectangle(corners::rect(dialog_rect, 22, 22), solid_.Get(), 1.0f);
        }
    }

    if (!drawer && !layout.dialog && !context_->store_tabs.empty()) beginScreenForeground();
    const auto white = D2D1::ColorF(0.97f, 0.97f, 0.97f);
    const float back_size = drawer ? 36.0f : 48.0f;
    const bool framed = layout.framed();

    // Unified single-band store header (matching Library):
    // Back glass circle on left + Store Tabs strip + right-aligned segmented glass capsule (no redundant title!).
    if (framed) {
        const auto bar_ids = page.barButtons();
        const auto back_b = layout.topButton(page, plugin_ui::focus_back);
        drawButtonGlass(D2D1::RectF(origin + back_b.left, back_b.top, origin + back_b.right, back_b.bottom), 1.0f, false);
        const auto tb = layout.toolbarBox(page);
        if (tb.right > tb.left) {
            drawButtonGlass(D2D1::RectF(origin + tb.left, tb.top, origin + tb.right, tb.bottom), 1.0f, false);
            bool first_seg = true;
            for (int id : bar_ids) {
                if (id == plugin_ui::focus_back) continue;
                const auto b = layout.topButton(page, id);
                if (!first_seg) line(origin + b.left, b.top + 11.0f, origin + b.left, b.bottom - 11.0f, palette::gray(1.0f, 0.11f), 1.0f);
                first_seg = false;
            }
        }
        const bool bar_focus = page.focus < 0 && !page.menu_open;
        if (bar_focus) {
            const auto target_box = layout.topButton(page, page.focus);
            const float step_dt = std::clamp(elapsed_ - store_bar_at_, 0.001f, 0.05f);
            store_bar_at_ = elapsed_;
            if (!store_bar_init_) {
                store_bar_glide_.snap(target_box.left, target_box.top, target_box.right, target_box.bottom);
                store_bar_init_ = true;
            } else {
                store_bar_glide_.step(target_box.left, target_box.top, target_box.right, target_box.bottom, step_dt, spring::glide);
                if (!store_bar_glide_.settled(target_box.left, target_box.top, target_box.right, target_box.bottom)) ui_animating_ = true;
            }
            drawButtonFocus(D2D1::RectF(origin + store_bar_glide_.left.value, store_bar_glide_.top.value,
                                        origin + store_bar_glide_.right.value, store_bar_glide_.bottom.value));
        } else {
            store_bar_init_ = false;
        }

        const auto inkFor = [&](int id) { return buttonInk(bar_focus && page.focus == id ? 1.0f : 0.0f, true, 1.0f); };
        drawBackArrow(D2D1::RectF(origin + back_b.left, back_b.top, origin + back_b.right, back_b.bottom), inkFor(plugin_ui::focus_back), 6.5f);

        if (page.subpage() || context_->store_tabs.empty()) {
            const float title_x = origin + back_b.right + 20.0f;
            const float title_w = std::max(120.0f, origin + layout.titleRight(page) - title_x);
            textLine(page.title, title_x, (back_b.top + back_b.bottom) * 0.5f, title_w,
                     page.subpage() ? settings_heading_font_.Get() : category_font_.Get(), white);
            if (page.subpage() && !page.status.empty()) {
                textLine(page.status, title_x, back_b.bottom + 14.0f, title_w, settings_body_font_.Get(), D2D1::ColorF(0.64f, 0.68f, 0.74f));
            }
        } else {
            drawCategoryStrip(context_->store_tabs, static_cast<float>(context_->store_tab), true, 1.0f, false,
                              plugin_ui::Layout::tabs_drop, true, layout.toolbarTaken(page));
        }

        // Band 2 right: Filters pill + native Search, Refresh, Settings glyphs
        if (page.hasFilters()) {
            const auto fb = layout.topButton(page, plugin_ui::focus_filters);
            const auto r = D2D1::RectF(origin + fb.left, fb.top, origin + fb.right, fb.bottom);
            const bool focused = bar_focus && page.focus == plugin_ui::focus_filters;
            const auto f_ink = page.menu_open && !focused ? uiAccent() : inkFor(plugin_ui::focus_filters);
            const float cy = (r.top + r.bottom) * 0.5f, inset = 18.0f;
            drawFilterGlyph(D2D1::RectF(r.left + inset - 6.0f, r.top, r.left + inset + 22.0f, r.bottom), f_ink);
            const float chevron = r.right - inset - 4.0f;
            float text_right = r.right - inset - 20.0f;
            if (page.filter_count > 0) {
                const float bx = chevron - 22.0f;
                brush(focused ? f_ink : uiAccent());
                target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(bx, cy), 10.5f, 10.5f), solid_.Get());
                textLine(std::to_wstring(page.filter_count), bx - 10.5f, cy, 21.0f, friend_status_font_.Get(),
                         focused ? D2D1::ColorF(0.96f, 0.96f, 0.96f) : D2D1::ColorF(0.05f, 0.05f, 0.06f), DWRITE_TEXT_ALIGNMENT_CENTER);
                text_right = bx - 14.0f;
            }
            const std::wstring flabel = page.filter_label.empty() ? std::wstring(tr(L"Filtry")) : page.filter_label;
            textLine(flabel, r.left + inset + 24.0f, cy, std::max(24.0f, text_right - (r.left + inset + 24.0f)), action_font_.Get(), f_ink);
            desktopGlyph(desktop_ui::glyph::chevron_down, chevron, cy + 1.0f, 11.0f, f_ink);
        }
        if (page.hasSearch()) {
            const auto sb = layout.topButton(page, plugin_ui::focus_search_btn);
            const bool focused = bar_focus && page.focus == plugin_ui::focus_search_btn;
            const auto s_ink = (want_search && !focused) ? uiAccent() : inkFor(plugin_ui::focus_search_btn);
            desktopGlyph(desktop_ui::glyph::search, origin + (sb.left + sb.right) * 0.5f, (sb.top + sb.bottom) * 0.5f, 18.0f, s_ink);
        }
        if (page.hasRefresh()) {
            const auto rb = layout.topButton(page, plugin_ui::focus_refresh);
            const bool focused = bar_focus && page.focus == plugin_ui::focus_refresh;
            const auto r_ink = (page.loading && !focused) ? uiAccent() : inkFor(plugin_ui::focus_refresh);
            const float spin_deg = page.loading ? std::fmod(elapsed_ * 300.0f, 360.0f) : 0.0f;
            if (page.loading) ui_animating_ = true;
            desktopGlyph(desktop_ui::glyph::refresh, origin + (rb.left + rb.right) * 0.5f, (rb.top + rb.bottom) * 0.5f, 18.0f, r_ink, spin_deg);
        }
        if (page.has_settings) {
            const auto gb = layout.topButton(page, plugin_ui::focus_settings);
            desktopGlyph(desktop_ui::glyph::settings, origin + (gb.left + gb.right) * 0.5f, (gb.top + gb.bottom) * 0.5f, 19.0f, inkFor(plugin_ui::focus_settings));
        }
    } else {
        const auto back = D2D1::RectF(origin + layout.backLeft(), layout.backTop(), origin + layout.backLeft() + back_size, layout.backTop() + back_size);
        const auto back_ink = drawButton(back, page.focus == plugin_ui::focus_back ? 1.0f : 0.0f, 1, false);
        drawBackArrow(back, back_ink, drawer ? 5.5f : 6.5f);
        const float title_left = back.right + 14.0f;
        textLine(page.title, title_left, layout.backTop() + back_size * 0.5f, origin + width - layout.left - title_left - 24.0f, category_font_.Get(), white);
    }

    // Status line on dialogs/drawers or non-subpage lists without toolbar
    if (!page.status.empty() && !page.subpage() && (layout.dialog || drawer || (!page.hasFilters() && !page.hasSearch()))) {
        const float sy = layout.dialog ? layout.panelTop() + 92.0f : drawer ? 82.0f : 86.0f;
        textLine(page.status, origin + layout.left, sy, width - 2 * layout.left, toast_sub_font_.Get(), D2D1::ColorF(0.68f, 0.72f, 0.76f));
    }

    // Smoothly unfolding 58px search bar (Band 3)
    if (framed && unfold > 0.004f && page.hasSearch()) {
        const auto box = layout.field();
        const float slide = (1.0f - unfold) * -14.0f;
        const auto& ph = page.rows.front().title.empty() ? std::wstring(tr(L"Wpisz tytuł gry…")) : page.rows.front().title;
        drawStoreField(origin + box.left, box.top + slide, origin + box.right, box.bottom + slide,
                       page.query, ph, page.typing() && !page.menu_open, page.query.size(), unfold);
    }

    target_->PushAxisAlignedClip(D2D1::RectF(origin + layout.left - 24, layout.top - (page.tiled ? 22.0f : 14.0f), origin + width - layout.left + 24, layout.bottom() + 18), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    const auto picture = [&](size_t i) -> Cover* { return !drawer ? covers_.find(i) : i < plugin_thumbnails_.size() ? &plugin_thumbnails_[i] : nullptr; };
    int deferred_focused_tile = -1;
    bool has_focus_target = false;
    D2D1_RECT_F focus_target{};
    float focus_radius = 16.0f;
    bool focus_is_tile = false;

    for (size_t i = 0; i < page.rows.size(); ++i) {
        const auto& row = page.rows[i];
        const float y = layout.top + row.top - active_scroll;
        if (y + row.height() < layout.top - 24 || y > layout.bottom() + 24) continue;
        if (row.heading) {
            const float cy = y + row.height() * 0.5f;
            const float meta_w = row.meta.empty() ? 0.0f : (std::ceil(textAdvance(row.meta, action_font_.Get())) + 16.0f);
            // Crisp, large, pure white section headings ("Zainstalowane", "Katalog") with spacious rhythm
            textLine(row.title, origin + layout.left + 2, cy, width - 2 * layout.left - 8 - meta_w,
                     drawer ? friend_section_font_.Get() : category_font_.Get(), white);
            if (!row.meta.empty()) {
                textLine(row.meta, origin + width - layout.left - meta_w, cy, meta_w - 2.0f,
                         action_font_.Get(), D2D1::ColorF(0.62f, 0.66f, 0.72f), DWRITE_TEXT_ALIGNMENT_TRAILING);
            }
            continue;
        }
        if (row.chip) {
            const float tx = origin + layout.left + row.left;
            drawStoreChip(row, D2D1::RectF(tx, y, tx + row.width, y + row.picture), !page.menu_open && page.focus == static_cast<int>(i), false);
            continue;
        }
        if (row.tile) {
            if (!page.menu_open && page.focus == static_cast<int>(i)) { deferred_focused_tile = static_cast<int>(i); continue; }
            const float tx = layout.left + row.left;
            drawStoreTile(row, i, D2D1::RectF(origin + tx, y, origin + tx + row.width, y + row.picture), false, false,
                          category_font_.Get(), menu_font_.Get(), friend_status_font_.Get(), plugin_ui::Page::tile_caption, false, page.about_lines, page.aboutRoom());
            continue;
        }
        if (row.input) {
            if (framed) continue;
            const bool typing = page.focus == static_cast<int>(i);
            const auto field = D2D1::RectF(origin + layout.left, y + 6, origin + width - layout.left, y + row.height() - 8);
            drawStoreField(field.left, field.top, field.right, field.bottom, page.query, row.title, typing, page.query.size());
            continue;
        }
        const bool focused = !page.menu_open && page.focus == static_cast<int>(i);
        // Settings-style grouped cards (matching settings_renderer.cpp: radius 16, clean subtle fill, 8px row gap, no harsh idle outlines!)
        const auto box = D2D1::RectF(origin + layout.left, y, origin + width - layout.left, y + row.height() - 8.0f);
        const auto rrect = corners::rect(box, 16.0f, 16.0f);
        if (focused) {
            has_focus_target = true;
            focus_target = box;
            focus_radius = 16.0f;
            focus_is_tile = false;
            brush(palette::gray(1.0f, 0.11f));
            target_->FillRoundedRectangle(rrect, solid_.Get());
        } else if (!drawer && !layout.dialog) {
            brush(palette::gray(1.0f, row.actionable() ? 0.042f : 0.024f));
            target_->FillRoundedRectangle(rrect, solid_.Get());
        }
        if (row.rating >= 0) { drawRatingRow(row, static_cast<int>(i), box, category_font_.Get()); continue; }
        float x = origin + layout.left + 22.0f;
        if (!row.game_key.empty() || !row.download_id.empty()) {
            const float size = drawer ? 52.0f : !row.download_id.empty() ? 104.0f : 70.0f, top = y + (row.height() - size) * 0.5f - 4.0f;
            const auto img_box = D2D1::RectF(x, top, x + size, top + size);
            const float radius = size * 0.1f;
            brush(D2D1::ColorF(0.12f, 0.15f, 0.18f)); target_->FillRoundedRectangle(corners::rect(img_box, radius, radius), solid_.Get());
            if (auto* image = picture(i)) fillImage(*image, img_box, radius, reveal(*image), false);
            x += size + 18;
        } else if (row.icon) {
            desktopGlyph(row.icon, x + 11, (box.top + box.bottom) * 0.5f, 21, focused ? white : D2D1::ColorF(0.74f, 0.77f, 0.81f));
            x += 38;
        }
        const float trailing = (!drawer && row.actionable()) ? 48.0f : 22.0f;
        textGroup(row.title, row.hasSubtitle() ? row.subtitle : std::wstring{}, x, (box.top + box.bottom) * 0.5f,
                  box.right - trailing - x, drawer ? friend_name_font_.Get() : menu_font_.Get(), row.enabled ? white : D2D1::ColorF(0.62f, 0.66f, 0.72f),
                  settings_body_font_.Get(), D2D1::ColorF(0.60f, 0.64f, 0.69f), drawer ? 1 : 2);
        if (!drawer && row.actionable()) {
            const float gy = (box.top + box.bottom) * 0.5f;
            const auto g_ink = focused ? white : D2D1::ColorF(0.55f, 0.59f, 0.64f);
            desktopGlyph(row.uri.empty() ? desktop_ui::glyph::chevron_right : desktop_ui::glyph::open, box.right - 26.0f, gy, 13.0f, g_ink);
        }
    }

    if (deferred_focused_tile >= 0) {
        const size_t i = static_cast<size_t>(deferred_focused_tile);
        const auto& row = page.rows[i];
        const float y = layout.top + row.top - active_scroll;
        const float tx = layout.left + row.left;
        const auto pic = D2D1::RectF(origin + tx, y, origin + tx + row.width, y + row.picture);
        drawStoreTile(row, i, pic, true, false,
                      category_font_.Get(), menu_font_.Get(), friend_status_font_.Get(), plugin_ui::Page::tile_caption, false, page.about_lines, page.aboutRoom());
        const float out = focusOutset(3.2f);
        const float grow = row.span > 1 ? 0.018f : 0.052f;
        const float dx = row.width * grow * 0.5f, dy = row.picture * grow * 0.5f;
        has_focus_target = true;
        focus_is_tile = true;
        focus_target = D2D1::RectF(pic.left - dx - out, pic.top - dy - 4.0f - out, pic.right + dx + out, pic.bottom + dy - 4.0f + out);
        focus_radius = std::min(16.0f, (row.picture * (1 + grow)) * 0.1f) + out;
    }

    // Traveling spring focus border (SpringBox + spring::bounce + drawCoverOutline) across tiles AND list rows!
    if (!drawer && has_focus_target) {
        if (!store_focus_init_ || store_focus_owner_ != page.plugin || store_focus_title_ != page.title) {
            store_focus_ring_.snap(focus_target.left, focus_target.top, focus_target.right, focus_target.bottom);
            store_focus_at_ = elapsed_;
            store_focus_owner_ = page.plugin;
            store_focus_title_ = page.title;
            store_focus_init_ = true;
        } else {
            const float step_dt = std::clamp(elapsed_ - store_focus_at_, 0.001f, 0.05f);
            store_focus_at_ = elapsed_;
            store_focus_ring_.step(focus_target.left, focus_target.top, focus_target.right, focus_target.bottom, step_dt, spring::bounce);
            if (!store_focus_ring_.settled(focus_target.left, focus_target.top, focus_target.right, focus_target.bottom)) ui_animating_ = true;
        }
        const auto rr = corners::rect(
            D2D1::RectF(store_focus_ring_.left.value, store_focus_ring_.top.value, store_focus_ring_.right.value, store_focus_ring_.bottom.value),
            focus_radius, focus_radius);
        Microsoft::WRL::ComPtr<ID2D1RoundedRectangleGeometry> geom;
        if (factory_ && SUCCEEDED(factory_->CreateRoundedRectangleGeometry(rr, geom.GetAddressOf()))) {
            drawCoverOutline(geom.Get(), uiAccent(), 1.0f, focus_is_tile);
        } else {
            brush(uiAccent());
            target_->DrawRoundedRectangle(rr, solid_.Get(), 3.0f);
        }
    } else if (!drawer) {
        store_focus_init_ = false;
    }

    target_->PopAxisAlignedClip();

    const auto maximum = layout.maxScroll(page);
    if (maximum > 0) {
        draw(ui::Scrollbar{.x = origin + width - 8, .top = layout.top, .bottom = layout.bottom(), .offset = active_scroll, .range = maximum});
    }

    // Library-style frosted multi-column Filter dropdown panel with gliding white pill!
    if (framed && page.menu_open && page.hasFilters()) {
        const float enter = modalEntrance(0x5022u, 0.14f);
        const auto mbox = layout.filterMenuBox(page);
        const float slide = (1.0f - enter) * -10.0f;
        const auto panel = D2D1::RectF(origin + mbox.left, mbox.top + slide, origin + mbox.right, mbox.bottom + slide);
        tvModalShadow(panel, 16, enter);
        glassFill(glassPanel(corners::rect(panel, 16, 16)), D2D1::ColorF(0.035f, 0.038f, 0.044f, 0.95f), enter);
        if (panel_borders_) {
            brush(palette::gray(1.0f, 0.16f * enter));
            target_->DrawRoundedRectangle(corners::rect(panel, 16, 16), solid_.Get(), 1.0f);
        }
        const size_t cols = std::min(page.filter_groups.size(), plugin_ui::Page::max_filter_columns);
        const size_t sg = static_cast<size_t>(std::clamp(page.menu_group, 0, static_cast<int>(cols) - 1));
        const size_t sr = static_cast<size_t>(std::clamp(page.menu_row, 0, std::max(0, static_cast<int>(page.filter_groups[sg].items.size()) - 1)));
        const auto sel_b = layout.filterItemBox(page, sg, sr);
        if (!store_menu_init_) {
            store_menu_glide_.snap(sel_b.left, sel_b.top, sel_b.right, sel_b.bottom);
            store_menu_at_ = elapsed_;
            store_menu_init_ = true;
        } else {
            const float step_dt = std::clamp(elapsed_ - store_menu_at_, 0.001f, 0.05f);
            store_menu_at_ = elapsed_;
            store_menu_glide_.step(sel_b.left, sel_b.top, sel_b.right, sel_b.bottom, step_dt, spring::glide);
            if (!store_menu_glide_.settled(sel_b.left, sel_b.top, sel_b.right, sel_b.bottom)) ui_animating_ = true;
        }
        const auto glide_r = D2D1::RectF(origin + store_menu_glide_.left.value, store_menu_glide_.top.value + slide,
                                         origin + store_menu_glide_.right.value, store_menu_glide_.bottom.value + slide);
        brush(D2D1::ColorF(0.96f, 0.96f, 0.96f, enter));
        target_->FillRoundedRectangle(pill(glide_r), solid_.Get());

        for (size_t g = 0; g < cols; ++g) {
            const auto& grp = page.filter_groups[g];
            const float col_l = panel.left + 12.0f + static_cast<float>(g) * (plugin_ui::Layout::filter_col_w + plugin_ui::Layout::filter_col_gap);
            textLine(grp.title, col_l + 12.0f, panel.top + 10.0f + plugin_ui::Layout::filter_head_h * 0.5f,
                     plugin_ui::Layout::filter_col_w - 24.0f, friend_status_font_.Get(), D2D1::ColorF(0.62f, 0.67f, 0.72f, enter));
            for (size_t i = 0; i < grp.items.size(); ++i) {
                const auto& item = grp.items[i];
                const auto ib = layout.filterItemBox(page, g, i);
                const auto r = D2D1::RectF(origin + ib.left, ib.top + slide, origin + ib.right, ib.bottom + slide);
                const bool sel = g == sg && i == sr;
                if (!sel && item.checked) {
                    brush(palette::gray(1.0f, 0.07f * enter));
                    target_->FillRoundedRectangle(pill(r), solid_.Get());
                }
                const auto ink = sel ? D2D1::ColorF(0.05f, 0.05f, 0.06f, enter)
                                     : item.enabled ? D2D1::ColorF(0.94f, 0.94f, 0.94f, enter) : D2D1::ColorF(0.45f, 0.45f, 0.45f, enter);
                if (item.checked) {
                    const float cx = r.right - 22.0f, cy = (r.top + r.bottom) * 0.5f;
                    const D2D1_COLOR_F ck = sel ? static_cast<D2D1_COLOR_F>(ink) : uiAccent(enter);
                    line(cx - 5.5f, cy + 0.5f, cx - 1.5f, cy + 4.5f, ck, 2.2f);
                    line(cx - 1.5f, cy + 4.5f, cx + 6.0f, cy - 4.5f, ck, 2.2f);
                }
                textLine(item.title, r.left + 16.0f, (r.top + r.bottom) * 0.5f, (r.right - r.left) - (item.checked ? 46.0f : 28.0f),
                         action_font_.Get(), ink);
            }
        }
    } else {
        store_menu_init_ = false;
    }
}
