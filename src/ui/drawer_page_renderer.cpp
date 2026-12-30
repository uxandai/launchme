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

static const wchar_t* drawerPageTitle(drawer_page::Page page) {
    using drawer_page::Page;
    switch (page) {
    case Page::power: return tr(L"Zasilanie");
    case Page::game: return tr(L"Gra");
    case Page::achievements: return tr(L"Osiągnięcia");
    case Page::audio: return tr(L"Dźwięk");
    case Page::controllers: return tr(L"Kontrolery");
    case Page::music: return tr(L"Muzyka");
    case Page::screenshots: return tr(L"Zrzuty ekranu");
    case Page::discord: return L"Discord";
    default: return tr(L"Sieć");
    }
}

void Renderer::drawDrawerPage(float x) {
    using namespace drawer_page;
    const auto& state = *context_->drawer_page;
    const Layout layout{state, x, viewport_.height};
    const auto back = Layout::back(x);
    const auto back_r = D2D1::RectF(back.left, back.top, back.right, back.bottom);
    if (context_->side_panel) { // A section of the side panel: its rail leaves it, there is no Back.
        const auto& panel = *context_->side_panel;
        textLine(state.page == Page::achievements ? std::wstring(drawerPageTitle(state.page)) : panel.items[static_cast<size_t>(panel.current)].title, x + margin, (back.top + back.bottom) * 0.5f, friends_layout::drawer_width - 2 * margin, sidebar_font_.Get(), gray(0.96f));
    } else {
    drawBackArrow(back_r, drawButton(back_r, state.focus < 0 ? 1.0f : 0.0f, 1, false), 6.0f);
    textLine(drawerPageTitle(state.page), back.right + 14, (back.top + back.bottom) * 0.5f,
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
    if (glide && state.focus >= 0 && !(state.focused() && state.focused()->kind == Kind::tools)) { // Its buttons show the focus themselves.
        brush(gray(1, 0.1f));
        target_->FillRoundedRectangle(shape({x + glide->left, glide->top, x + glide->right, glide->bottom}), solid_.Get());
    }
    float y = top - std::clamp(state.scroll, 0.0f, layout.maxScroll());
    for (int i = 0; i < static_cast<int>(state.rows.size()); ++i) {
        const auto& row = state.rows[static_cast<size_t>(i)];
        y += drawer_page::above(state.rows, static_cast<size_t>(i));
        if (y > viewport_.height - 12) break;
        const Rect r{x + margin, y, x + friends_layout::drawer_width - margin, y + drawer_page::height(row)};
        y = r.bottom;
        if (r.bottom < top - 8) continue;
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
        if (row.kind == Kind::tools) { // Buttons side by side, an icon over its word.
            const int count = static_cast<int>(row.options.size());
            for (int at = 0; at < count; ++at) {
                const auto b = Layout::tool(r, at, count);
                const auto place = corners::rect(D2D1::RectF(b.left, b.top, b.right, b.bottom), 16, 16);
                const bool chosen = focused && at == row.chosen, close = row.actions[static_cast<size_t>(at)] == Id::close, asked = close && row.danger;
                brush(asked ? palette::dangerStrong(1) : chosen ? uiAccent() : flipped() ? cardFill() : gray(1, 0.065f)); target_->FillRoundedRectangle(place, solid_.Get());
                brush(gray(1, 0.12f)); target_->DrawRoundedRectangle(place, solid_.Get(), 1);
                const auto ink = asked ? D2D1::ColorF(1, 1, 1) : chosen ? inkOn(uiAccent()) : close ? palette::danger(1) : gray(0.92f);
                desktopGlyph(row.icons[static_cast<size_t>(at)], (b.left + b.right) * 0.5f, b.top + 32, 27, ink);
                labelLine(row.options[static_cast<size_t>(at)], b.left + 6, b.bottom - 22, b.right - b.left - 12, count > 3 ? friend_status_font_.Get() : menu_font_.Get(), chosen || close ? ink : gray(0.78f), DWRITE_TEXT_ALIGNMENT_CENTER);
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
        case Kind::player: {
            const auto& np = context_->panel_music;
            const auto& media = context_->dashboard.media;
            const bool external = !np.active && media.active, active = np.active || external;
            const bool playing = np.active ? np.playing : external && media.playing;
            const std::wstring title = np.active
                ? (np.buffering ? std::wstring(np.ytdlp_downloading ? tr(L"Pobieranie yt-dlp…") : tr(L"Buforowanie…")) : np.title)
                : external ? (media.title.empty() ? std::wstring(media.playing ? tr(L"Odtwarzanie") : tr(L"Wstrzymano")) : media.title)
                : !context_->panel_music_resume.empty() ? context_->panel_music_resume : std::wstring(tr(L"Nic nie gra"));
            const std::wstring sub = np.active ? np.album
                : external ? (!media.artist.empty() ? media.artist : !media.app_name.empty() ? media.app_name : std::wstring(tr(L"Multimedia")))
                : !context_->panel_music_resume.empty() ? std::wstring(tr(L"Ostatnio słuchane")) : std::wstring(tr(L"Soundtracki YouTube i Steam OST"));
            if (row.compact) { // Nothing plays and nothing has: a line, not an empty player.
                desktopGlyph(0xE8D6, left + 22, mid, 30, gray(0.7f));
                textGroup(title, sub, left + 60, mid, right - left - 60, menu_font_.Get(), gray(0.95f), toast_sub_font_.Get(), gray(0.62f), 1);
                break;
            }
            const auto cv = Layout::playerCover(r);
            const auto cover = D2D1::RectF(cv.left, cv.top, cv.right, cv.bottom);
            const float round = corners::square ? 0.0f : 16.0f;
            softShadow(cover, round, 18, 8, 0.42f);
            brush(flipped() ? gray(0.88f) : gray(0.13f));
            target_->FillRoundedRectangle(corners::rect(cover, 16, 16), solid_.Get());
            if (auto* image = placeImage(158, context_->panel_cover)) {
                image->focus = context_->panel_cover_focus;
                fillImage(*image, cover, round, reveal(*image) * (active && !playing ? 0.72f : 1.0f));
            } else desktopGlyph(0xE8D6, (cover.left + cover.right) * 0.5f, (cover.top + cover.bottom) * 0.5f, 84, gray(0.5f));
            brush(gray(1, 0.13f));
            target_->DrawRoundedRectangle(corners::rect(cover, 16, 16), solid_.Get(), 1);
            if (playing) { // The sound itself, on the cover's foot.
                constexpr int bars = 8;
                const float vx = cover.right - 16 - bars * 6.0f, foot = cover.bottom - 14;
                brush(D2D1::ColorF(0, 0, 0, 0.5f));
                target_->FillRoundedRectangle(corners::rect(D2D1::RectF(vx - 9, foot - 27, cover.right - 9, foot + 6), 9, 9), solid_.Get());
                for (int n = 0; n < bars; ++n) {
                    const float level = np.active ? std::clamp(np.spectrum[static_cast<size_t>(n * 2)], 0.08f, 1.0f)
                                                  : 0.28f + 0.52f * std::abs(std::sin(elapsed_ * (3.6f + static_cast<float>(n) * 0.45f) + static_cast<float>(n)));
                    const float x0 = vx + static_cast<float>(n) * 6;
                    brush(D2D1::ColorF(1, 1, 1, 0.95f));
                    target_->FillRoundedRectangle(corners::rect(D2D1::RectF(x0, foot - 2 - level * 20, x0 + 3.2f, foot), 1.6f, 1.6f), solid_.Get());
                }
            }
            const bool timed = np.active && np.duration > 0.1;
            const float words = cover.bottom + (timed ? 24.0f : 36.0f);
            textLine(title, left, words, right - left, friend_name_font_.Get(), gray(0.98f), DWRITE_TEXT_ALIGNMENT_CENTER);
            textLine(sub, left, words + 25, right - left, toast_sub_font_.Get(), gray(0.62f), DWRITE_TEXT_ALIGNMENT_CENTER);
            if (timed) { // Another player says neither its length nor where it is.
                const auto bar = Layout::playerSeekBar(r);
                const float cy = (bar.top + bar.bottom) * 0.5f, whole = bar.right - bar.left;
                const float at = static_cast<float>(std::clamp(np.position / np.duration, 0.0, 1.0)), loaded = static_cast<float>(std::clamp(np.buffered / np.duration, static_cast<double>(at), 1.0));
                const auto part = [&](float share, D2D1_COLOR_F ink) {
                    if (share < 0.002f) return;
                    brush(ink);
                    target_->FillRoundedRectangle(corners::rect(D2D1::RectF(bar.left, cy - 2.5f, bar.left + whole * share, cy + 2.5f), 2.5f, 2.5f), solid_.Get());
                };
                part(1, gray(1, 0.16f)); part(loaded, gray(1, 0.34f)); part(at, uiAccent());
                brush(uiAccent());
                target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(bar.left + whole * at, cy), 5.5f, 5.5f), solid_.Get());
                const auto clock = [](double seconds) {
                    const int all = std::max(0, static_cast<int>(seconds));
                    return std::to_wstring(all / 60) + (all % 60 < 10 ? L":0" : L":") + std::to_wstring(all % 60);
                };
                textLine(clock(np.position), bar.left, cy + 20, 70, toast_sub_font_.Get(), gray(0.58f));
                textLine(clock(np.duration), bar.right - 70, cy + 20, 70, toast_sub_font_.Get(), gray(0.58f), DWRITE_TEXT_ALIGNMENT_TRAILING);
            }
            const int count = std::max(1, row.maximum), play = Layout::playerPlay(count);
            for (int n = 0; n < count; ++n) {
                const auto b = Layout::playerButton(r, n, count);
                const bool enabled = n == play ? np.active || !external || media.can_play_pause : !external || (n < play ? media.can_previous : media.can_next);
                const auto ink = drawButton(D2D1::RectF(b.left, b.top, b.right, b.bottom), focused && row.chosen == n ? 1.0f : 0.0f, enabled ? 1.0f : 0.45f, false, n == play);
                const float cx = (b.left + b.right) * 0.5f, cy = (b.top + b.bottom) * 0.5f;
                if (n == play && np.active && np.buffering) desktopArc(cx, cy, 11, std::fmod(elapsed_ * 4.8f, 6.2831853f), 4.4f, ink, 2.6f);
                else desktopGlyph(n < play ? wchar_t{0xE892} : n == play ? (playing ? wchar_t{0xE769} : wchar_t{0xE768}) : n == play + 1 ? wchar_t{0xE893} : wchar_t{0xE71A}, cx, cy, n == play ? 23.0f : 16.0f, ink);
            }
            break;
        }
        case Kind::pad: {
            const bool none = row.picture == devices::Picture::none;
            const auto ph = Layout::padPhoto(r, row.compact);
            const auto photo = D2D1::RectF(ph.left, ph.top, ph.right, ph.bottom);
            if (row.on) drawControllerPicture(row.picture, photo);
            else { const Moved faint(*this, D2D1::IdentityMatrix(), none ? 0.28f : 0.45f); drawControllerPicture(row.picture, photo); }
            if (row.player > 0) { // Its number, on the colour its light has.
                const auto light = row.light ? D2D1_COLOR_F(D2D1::ColorF(*row.light)) : uiAccent();
                const float cx = r.left + (row.compact ? 22.0f : 30.0f), cy = r.top + (row.compact ? 22.0f : 30.0f);
                brush(light); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 12, 12), solid_.Get());
                textLine(std::to_wstring(row.player), cx - 12, cy, 24, toast_sub_font_.Get(), inkOn(light), DWRITE_TEXT_ALIGNMENT_CENTER);
            }
            if (!row.compact && row.value >= 0 && !none) drawBatteryGlyph(right - 34, r.top + 30, 32, {row.value, row.level > 0}, gray(0.92f));
            const int count = static_cast<int>(row.actions.size());
            const float from = row.compact ? r.left + 150 : left, name = row.compact ? (count ? r.top + 30 : mid - 12) : r.top + 147;
            const float room = (row.compact || count != 1 ? right : Layout::padAction(r, 0, 1, false).left - 14) - from;
            textLine(row.title, from, name, room, menu_font_.Get(), gray(0.97f));
            textLine(row.text, from, name + 23, room, toast_sub_font_.Get(), gray(0.62f));
            for (int n = 0; n < count; ++n) {
                const auto b = Layout::padAction(r, n, count, row.compact);
                const auto place = pill(D2D1::RectF(b.left, b.top, b.right, b.bottom));
                const bool chosen = focused && n == row.chosen, sure = row.danger && row.actions[static_cast<size_t>(n)] == Id::pad_link;
                const auto ground = sure ? palette::danger() : chosen ? uiAccent() : gray(1, 0.11f);
                brush(ground); target_->FillRoundedRectangle(place, solid_.Get());
                if (!chosen && !sure) { brush(gray(1, 0.12f)); target_->DrawRoundedRectangle(place, solid_.Get(), 1); }
                labelLine(row.options[static_cast<size_t>(n)], b.left + 8, (b.top + b.bottom) * 0.5f, b.right - b.left - 16, toast_sub_font_.Get(), chosen || sure ? inkOn(ground) : gray(0.9f), DWRITE_TEXT_ALIGNMENT_CENTER);
            }
            break;
        }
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
            const std::wstring number = (row.unit == L" W" ? std::to_wstring(row.minimum) + L"–" + std::to_wstring(row.maximum) : std::to_wstring(row.value)) + row.unit;
            const float room = textAdvance(number, toast_sub_font_.Get()) + 4; // The title has the rest: long in some languages.
            textLine(row.title, left, r.top + 30, right - left - room - 12, friend_name_font_.Get(), gray(0.97f, dim));
            textLine(number, right - room, r.top + 30, room, toast_sub_font_.Get(), gray(0.55f), DWRITE_TEXT_ALIGNMENT_TRAILING);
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
            const bool third = !row.options.empty();
            textGroup(row.title, row.text, art.right + 16, third ? mid - 12 : mid, right - art.right - 16, friend_name_font_.Get(), gray(0.97f), friend_status_font_.Get(), gray(0.66f), 1);
            if (third) textLine(row.options.front(), art.right + 16, mid + 28, right - art.right - 16, toast_sub_font_.Get(), gray(0.55f));
            break;
        }
        case Kind::progress: { // The cup, the count and its bar, under it what comes next.
            drawTrophy(left + 11, r.top + 27, 0.95f);
            const auto count = std::to_wstring(row.value) + L" / " + std::to_wstring(row.maximum);
            textLine(row.title, left + 38, r.top + 27, right - left - 130, menu_font_.Get(), gray(focused ? 0.98f : 0.92f));
            textLine(count, right - 90, r.top + 27, 90, friend_status_font_.Get(), gray(0.8f), DWRITE_TEXT_ALIGNMENT_TRAILING);
            const float bar = r.top + 48;
            brush(gray(1, 0.14f)); target_->FillRoundedRectangle(corners::rect(D2D1::RectF(left, bar, right, bar + 5), 2.5f, 2.5f), solid_.Get());
            if (const float share = static_cast<float>(row.value) / static_cast<float>(std::max(1, row.maximum)); share > 0) {
                brush(uiAccent()); target_->FillRoundedRectangle(corners::rect(D2D1::RectF(left, bar, left + std::max(5.0f, (right - left) * std::min(1.0f, share)), bar + 5), 2.5f, 2.5f), solid_.Get());
            }
            textLine(row.text, left, r.bottom - 21, right - left, toast_sub_font_.Get(), gray(0.62f));
            break;
        }
        case Kind::achievement: { // Its name with how many have it, under them what it takes.
            const float name = row.text.empty() ? mid : r.top + 24;
            textLine(row.title, left, name, right - left - 52, menu_font_.Get(), gray(0.96f));
            textLine(row.unit, right - 48, name, 48, toast_sub_font_.Get(), gray(0.6f), DWRITE_TEXT_ALIGNMENT_TRAILING);
            if (!row.text.empty()) sentence(row.text, left, r.top + 39, right - left, 42, gray(0.66f));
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
                const auto ink = row.danger ? palette::danger() : gray(focused ? 0.98f : 0.88f, dim);
                if (row.key != L"app:discord" || !desktopBrand("app:discord", left + 11, mid, 23, ink)) desktopGlyph(row.icon, left + 11, mid, 21, ink);
                if (row.text.empty()) textLine(row.title, left + 38, mid, right - left - 40, menu_font_.Get(), ink);
                else textGroup(row.title, row.text, left + 38, mid, right - left - 40, menu_font_.Get(), ink, toast_sub_font_.Get(), gray(0.62f), 1);
                break;
            }
            textLine(row.title, left, mid, right - left - 24, friend_status_font_.Get(), gray(focused ? 0.97f : 0.86f));
            line(right - 7, mid - 6, right - 1, mid, gray(0.8f), 2);
            line(right - 1, mid, right - 7, mid + 6, gray(0.8f), 2);
            break;
        }
        case Kind::person: { // As a friend's row (drawFriendsList).
            const auto box = D2D1::RectF(r.left + 10, r.top + 9, r.left + 62, r.top + 61);
            Cover* image = row.images.empty() ? nullptr : placeImage(340 + static_cast<size_t>(i), row.images.front());
            if (image && image->bitmap) fillImage(*image, box, corners::square ? 0.0f : 9.0f, reveal(*image));
            else {
                brush(gray(1, 0.1f)); target_->FillRoundedRectangle(corners::rect(box, 9, 9), solid_.Get());
                const auto letter = row.title.starts_with(L'#') && row.title.size() > 1 ? row.title[1] : row.title.empty() ? L' ' : row.title.front();
                textLine(std::wstring(1, static_cast<wchar_t>(towupper(letter))), box.left, mid, 52, friend_name_font_.Get(), gray(0.62f), DWRITE_TEXT_ALIGNMENT_CENTER);
            }
            float room = r.right - 14 - (r.left + 77);
            if (row.value > 0) { // How much waits there.
                const auto number = row.value > 99 ? std::wstring(L"99+") : std::to_wstring(row.value);
                const float w = std::max(26.0f, textAdvance(number, toast_sub_font_.Get()) + 16);
                brush(uiAccent()); target_->FillRoundedRectangle(pill(D2D1::RectF(r.right - 16 - w, mid - 13, r.right - 16, mid + 13)), solid_.Get());
                textLine(number, r.right - 16 - w, mid, w, toast_sub_font_.Get(), inkOn(uiAccent()), DWRITE_TEXT_ALIGNMENT_CENTER);
                room -= w + 12;
            }
            if (row.text.empty()) textLine(row.title, r.left + 77, mid, room, friend_name_font_.Get(), gray(0.95f));
            else textGroup(row.title, row.text, r.left + 77, mid, room, friend_name_font_.Get(), gray(0.95f), friend_status_font_.Get(), gray(row.value > 0 ? 0.79f : 0.62f), 1);
            break;
        }
        case Kind::note: case Kind::readouts: case Kind::pictures: case Kind::tools: break;
        }
    }
    target_->PopAxisAlignedClip();
    draw(ui::Scrollbar{.x = x + friends_layout::drawer_width - 8, .top = top, .bottom = viewport_.height - 20, .offset = state.scroll, .range = layout.maxScroll()});
}
