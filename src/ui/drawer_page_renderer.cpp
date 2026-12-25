// The drawer's own pages, Zasilanie and Sieć (drawer_page.hpp): Back and the title as the friends' list has them,
// then one card a row. The focus is the drawer's one translucent frame gliding between them, as over the widgets;
// inside the focused row the chosen option or the slider's knob says what Left and Right would change.
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "../platform/wifi.hpp"
#include "drawer_page.hpp"
#include "palette.hpp"

#include <algorithm>
#include <cmath>

using namespace render_detail;
using palette::gray;

void Renderer::drawBatteryGlyph(float x, float cy, float width, const BatteryStatus& battery, D2D1_COLOR_F ink) {
    const float half = width * 0.27f, stroke = std::max(1.6f, width * 0.07f);
    const auto body = D2D1::RectF(x, cy - half, x + width - width * 0.1f, cy + half);
    brush(ink);
    target_->DrawRoundedRectangle(corners::rect(body, half * 0.5f, half * 0.5f), solid_.Get(), stroke);
    target_->FillRoundedRectangle(corners::rect(D2D1::RectF(body.right + stroke * 0.9f, cy - half * 0.4f, x + width + stroke * 0.4f, cy + half * 0.4f), 1.5f, 1.5f), solid_.Get());
    const float inset = stroke * 1.35f, full = body.right - body.left - 2 * inset;
    const bool low = battery.percent <= 15 && !battery.charging;
    auto fill = low ? palette::dangerStrong(ink.a) : battery.charging ? palette::good(ink.a) : ink;
    brush(fill);
    target_->FillRoundedRectangle(corners::rect(D2D1::RectF(body.left + inset, body.top + inset, body.left + inset + std::max(2.0f, full * static_cast<float>(std::clamp(battery.percent, 0, 100)) / 100.0f),
                                                            body.bottom - inset), half * 0.2f, half * 0.2f), solid_.Get());
    if (battery.charging) { // A bolt: dark over the fill, light beside it.
        const float cx = (body.left + body.right) * 0.5f, u = half / 6.5f;
        const auto bolt = battery.percent > 50 ? gray(0.05f, ink.a) : gray(0.96f, ink.a);
        const float w = 1.6f * std::max(1.0f, u * 0.8f);
        line(cx + 2.0f * u, cy - 4.4f * u, cx - 2.4f * u, cy + 0.6f * u, bolt, w);
        line(cx - 2.4f * u, cy + 0.6f * u, cx + 2.4f * u, cy - 0.6f * u, bolt, w);
        line(cx + 2.4f * u, cy - 0.6f * u, cx - 2.0f * u, cy + 4.4f * u, bolt, w);
    }
}

void Renderer::drawSignalGlyph(float cx, float base, float size, int percent, D2D1_COLOR_F ink) {
    const bool off = percent < 0;
    const int lit = off ? 0 : percent == 0 ? 0 : wifi::bars(percent);
    const auto dim = [&](bool on) { auto c = ink; if (!on) c.a *= off ? 0.55f : 0.3f; return c; };
    const float stroke = std::max(1.8f, size * 0.09f);
    brush(dim(!off));
    target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, base), stroke * 1.05f, stroke * 1.05f), solid_.Get());
    for (int arc = 1; arc <= 3; ++arc) {
        const float radius = size * (0.05f + 0.29f * static_cast<float>(arc));
        constexpr int parts = 10;
        constexpr float from = -0.785f, step = 1.57f / parts;
        for (int i = 0; i < parts; ++i) {
            const float a = from + step * static_cast<float>(i), b = a + step;
            line(cx + std::sin(a) * radius, base - std::cos(a) * radius, cx + std::sin(b) * radius, base - std::cos(b) * radius, dim(arc <= lit), stroke);
        }
    }
    if (off) line(cx - size * 0.42f, base + size * 0.02f, cx + size * 0.42f, base - size * 0.84f, ink, stroke);
}

void Renderer::drawDrawerPage(float x) {
    using namespace drawer_page;
    const auto& state = *context_->drawer_page;
    const Layout layout{state, x, viewport_.height};
    const auto back = Layout::back(x);
    const auto back_r = D2D1::RectF(back.left, back.top, back.right, back.bottom);
    if (context_->side_panel) { // A section of the side panel: its rail leaves it, there is no Back.
        const auto& panel = *context_->side_panel;
        textLine(panel.items[static_cast<size_t>(panel.current)].title, x + margin, (back.top + back.bottom) * 0.5f, friends_layout::drawer_width - 2 * margin, sidebar_font_.Get(), gray(0.96f));
    } else {
    drawBackArrow(back_r, drawButton(back_r, state.focus < 0 ? 1.0f : 0.0f, 1, false), 6.0f);
    textLine(state.page == Page::power ? tr(L"Zasilanie") : state.page == Page::game ? tr(L"Gra") : tr(L"Sieć"), back.right + 14, (back.top + back.bottom) * 0.5f,
             friends_layout::drawer_width - (back.right - x) - 40, category_font_.Get(), gray(0.93f));
    }
    target_->PushAxisAlignedClip(D2D1::RectF(x + 12, top - 8, x + friends_layout::drawer_width - 10, viewport_.height - 12), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    constexpr float radius = 18;
    const auto shape = [&](const Rect& r) { return corners::rect(D2D1::RectF(r.left, r.top, r.right, r.bottom), radius, radius); };
    const auto sentence = [&](const std::wstring& words, float at, float y, float width, float height, D2D1_COLOR_F ink) { // Over as many lines as it needs.
        toast_sub_font_->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        text(words, at, y, width, height, toast_sub_font_.Get(), ink);
        toast_sub_font_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    };
    const auto& glide = context_->drawer_glide;
    if (glide && state.focus >= 0) {
        brush(gray(1, 0.1f));
        target_->FillRoundedRectangle(shape({x + glide->left, glide->top, x + glide->right, glide->bottom}), solid_.Get());
    }
    for (int i = 0; i < static_cast<int>(state.rows.size()); ++i) {
        const auto& row = state.rows[static_cast<size_t>(i)];
        const auto r = layout.row(i);
        if (r.bottom < top - 8 || r.top > viewport_.height - 12) continue;
        const bool focused = state.focus == i && !context_->panel_away;
        const float left = r.left + padding, right = r.right - padding, mid = (r.top + r.bottom) * 0.5f, dim = row.enabled ? 1.0f : 0.5f;
        if (row.kind == Kind::note) {
            friend_status_font_->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
            text(row.text, r.left + 2, r.top + 4, r.right - r.left - 4, r.bottom - r.top - 4, friend_status_font_.Get(), gray(0.68f));
            friend_status_font_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            continue;
        }
        if (row.kind == Kind::pictures) { // Two screenshots, whole in the row's height.
            for (size_t at = 0; at < row.images.size() && at < 2; ++at) {
                const float w = (r.right - r.left - 10) * 0.5f, px = r.left + static_cast<float>(at) * (w + 10);
                const auto place = D2D1::RectF(px, r.top, px + w, r.bottom);
                brush(gray(1, 0.06f)); target_->FillRoundedRectangle(corners::rect(place, 12, 12), solid_.Get());
                if (auto* image = placeImage(160 + static_cast<size_t>(i) * 2 + at, row.images[at])) fillImage(*image, place, corners::square ? 0.0f : 12.0f, reveal(*image));
                if (focused && row.chosen == static_cast<int>(at)) { brush(uiAccent()); target_->DrawRoundedRectangle(corners::rect(place, 12, 12), solid_.Get(), 3); }
            }
            continue;
        }
        if (row.kind == Kind::readouts) { // Numbers side by side, each on a small card.
            const float n = static_cast<float>(std::max<size_t>(1, row.options.size())), w = (r.right - r.left - 8 * (n - 1)) / n;
            for (size_t at = 0; at < row.options.size(); ++at) {
                const float px = r.left + static_cast<float>(at) * (w + 8);
                const auto place = corners::rect(D2D1::RectF(px, r.top, px + w, r.bottom), 14, 14);
                brush(flipped() ? cardFill() : gray(1, 0.065f)); target_->FillRoundedRectangle(place, solid_.Get());
                const auto cut = row.options[at].find(L'|');
                labelLine(row.options[at].substr(0, cut), px + 6, r.top + 28, w - 12, friend_name_font_.Get(), at ? gray(0.95f) : uiAccent(), DWRITE_TEXT_ALIGNMENT_CENTER);
                if (cut != std::wstring::npos) labelLine(row.options[at].substr(cut + 1), px + 6, r.bottom - 19, w - 12, toast_sub_font_.Get(), gray(0.6f), DWRITE_TEXT_ALIGNMENT_CENTER);
            }
            continue;
        }
        const auto card = shape(r);
        brush(focused && !glide ? gray(1, 0.15f) : flipped() ? cardFill() : gray(1, 0.065f));
        target_->FillRoundedRectangle(card, solid_.Get());
        brush(gray(1, 0.12f));
        target_->DrawRoundedRectangle(card, solid_.Get(), 1.0f);
        switch (row.kind) {
        case Kind::battery: {
            drawBatteryGlyph(left, r.top + 48, 62, {row.value, row.on}, gray(0.95f));
            textLine(row.title, left + 84, r.top + 48, right - left - 84, clock_font_.Get(), gray(0.97f));
            textLine(row.text, left, r.bottom - 28, right - left, friend_status_font_.Get(), gray(0.7f));
            break;
        }
        case Kind::choice: {
            textLine(row.title, left, r.top + 28, right - left, friend_name_font_.Get(), gray(0.95f, dim));
            const auto count = static_cast<int>(row.options.size());
            const auto first = layout.option(i, 0), last = layout.option(i, count - 1);
            brush(gray(1, 0.055f));
            target_->FillRoundedRectangle(pill(D2D1::RectF(first.left, first.top, last.right, last.bottom)), solid_.Get());
            for (int at = 0; at < count; ++at) {
                const auto o = layout.option(i, at);
                const bool chosen = at == row.chosen;
                D2D1_COLOR_F words = gray(focused ? 0.86f : 0.7f, dim);
                if (chosen) { // The accent, white in most themes: its words in the colour that shows on it.
                    const auto accent = uiAccent();
                    const auto fill = pill(D2D1::RectF(o.left + 3, o.top + 3, o.right - 3, o.bottom - 3));
                    brush(uiAccent((focused ? 1.0f : 0.82f) * dim));
                    target_->FillRoundedRectangle(fill, solid_.Get());
                    words = inkOn(accent, dim);
                }
                labelLine(row.options[static_cast<size_t>(at)], o.left + 5, (o.top + o.bottom) * 0.5f, o.right - o.left - 10, count > 3 ? toast_sub_font_.Get() : friend_status_font_.Get(),
                          words, DWRITE_TEXT_ALIGNMENT_CENTER);
            }
            break;
        }
        case Kind::slider: {
            const auto track = layout.track(i);
            const float cy = (track.top + track.bottom) * 0.5f;
            textLine(row.title, left, r.top + 30, 160, friend_name_font_.Get(), gray(0.97f, dim));
            textLine((row.unit == L" W" ? std::to_wstring(row.minimum) + L"–" + std::to_wstring(row.maximum) : std::to_wstring(row.value)) + row.unit, right - 160, r.top + 30, 160, toast_sub_font_.Get(), gray(0.55f),
                     DWRITE_TEXT_ALIGNMENT_TRAILING);
            draw(ui::Slider{.left = track.left + 4, .right = track.right - 4, .y = cy,
                            .level = static_cast<float>(row.value - row.minimum) / static_cast<float>(std::max(1, row.maximum - row.minimum)), .focused = focused, .available = row.enabled});
            break;
        }
        case Kind::toggle: {
            float words = left;
            if (row.id == Id::wifi) { drawSignalGlyph(left + 13, mid + 10, 22, row.on ? row.level : -1, gray(0.95f, dim)); words += 44; }
            else if (row.id == Id::bluetooth) { // Its rune.
                const float cx = left + 13;
                const auto ink = gray(0.95f, dim * (row.on ? 1.0f : 0.55f));
                line(cx, mid - 11, cx, mid + 11, ink, 2);
                line(cx, mid - 11, cx + 6, mid - 5.5f, ink, 2); line(cx + 6, mid - 5.5f, cx - 6, mid + 5.5f, ink, 2);
                line(cx - 6, mid - 5.5f, cx + 6, mid + 5.5f, ink, 2); line(cx + 6, mid + 5.5f, cx, mid + 11, ink, 2);
                words += 44;
            }
            const float width = right - 66 - words;
            if (row.text.empty()) textLine(row.title, words, mid, width, friend_name_font_.Get(), gray(0.95f, dim));
            else {
                textLine(row.title, words, r.top + 27, width, friend_name_font_.Get(), gray(0.95f, dim));
                if (row.lines > 1) sentence(row.text, words, r.top + 42, width, r.bottom - r.top - 44, gray(0.78f));
                else textLine(row.text, words, r.top + 52, width, toast_sub_font_.Get(), gray(0.62f));
            }
            draw(ui::Switch{.right = right, .y = mid, .on = row.on ? 1.0f : 0.0f, .locked = !row.enabled, .key = rowKey(row.title, 5)});
            break;
        }
        case Kind::game: { // The game's cover, its name and how long it has been played.
            const float side = r.bottom - r.top - 24;
            const auto art = D2D1::RectF(r.left + 12, r.top + 12, r.left + 12 + side, r.bottom - 12);
            brush(gray(1, 0.07f)); target_->FillRoundedRectangle(corners::rect(art, 11, 11), solid_.Get());
            if (!row.images.empty()) if (auto* image = placeImage(150, row.images.front())) fillImage(*image, art, corners::square ? 0.0f : 11.0f, reveal(*image));
            textGroup(row.title, row.text, art.right + 16, mid, right - art.right - 16, friend_name_font_.Get(), gray(0.97f), friend_status_font_.Get(), gray(0.66f), 1);
            break;
        }
        case Kind::pick: {
            float words = left;
            if (row.icon) { desktopGlyph(row.icon, left + 13, mid, 23, gray(0.92f)); words += 42; }
            textGroup(row.title, row.text, words, mid, right - words - 40, menu_font_.Get(), gray(0.95f, dim), toast_sub_font_.Get(), gray(0.62f), 1);
            if (row.on) draw(ui::Check{.x = right - 11, .y = mid});
            break;
        }
        case Kind::action: {
            if (row.icon) { // An icon before the words: what acts at once.
                const auto ink = row.danger ? palette::danger() : gray(focused ? 0.98f : 0.88f);
                desktopGlyph(row.icon, left + 11, mid, 21, ink);
                textLine(row.title, left + 38, mid, right - left - 40, menu_font_.Get(), ink);
                break;
            }
            textLine(row.title, left, mid, right - left - 24, friend_status_font_.Get(), gray(focused ? 0.97f : 0.86f));
            line(right - 7, mid - 6, right - 1, mid, gray(0.8f), 2);
            line(right - 1, mid, right - 7, mid + 6, gray(0.8f), 2);
            break;
        }
        case Kind::note: case Kind::readouts: case Kind::pictures: break;
        }
    }
    target_->PopAxisAlignedClip();
    draw(ui::Scrollbar{.x = x + friends_layout::drawer_width - 8, .top = top, .bottom = viewport_.height - 20, .offset = state.scroll, .range = layout.maxScroll()});
}
