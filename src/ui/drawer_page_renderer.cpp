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
        if (y > viewport_.height - 12) break;
        const Rect r{x + margin, y, x + friends_layout::drawer_width - margin, y + drawer_page::height(row)};
        y = r.bottom + gap;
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
                const bool chosen = focused && at == row.chosen;
                brush(chosen ? uiAccent() : flipped() ? cardFill() : gray(1, 0.065f)); target_->FillRoundedRectangle(place, solid_.Get());
                brush(gray(1, 0.12f)); target_->DrawRoundedRectangle(place, solid_.Get(), 1);
                const auto ink = chosen ? inkOn(uiAccent()) : gray(0.92f);
                desktopGlyph(row.icons[static_cast<size_t>(at)], (b.left + b.right) * 0.5f, b.top + 32, 27, ink);
                labelLine(row.options[static_cast<size_t>(at)], b.left + 6, b.bottom - 22, b.right - b.left - 12, menu_font_.Get(), chosen ? ink : gray(0.78f), DWRITE_TEXT_ALIGNMENT_CENTER);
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
            const bool external = !np.active && media.active;
            const bool active = np.active || external;
            const bool playing = np.active ? np.playing : (external && media.playing);
            const auto cov = D2D1::RectF(left, r.top + 16.0f, left + 56.0f, r.top + 72.0f);
            if (np.active && np.cover_slot >= 0) drawMusicCoverRounded(np.cover_slot, cov, 10.0f);
            else if (external && context_->media_cover_slot >= 0) drawMusicCoverRounded(context_->media_cover_slot, cov, 10.0f);
            else {
                brush(gray(1, 0.08f));
                target_->FillRoundedRectangle(corners::rect(cov, 10, 10), solid_.Get());
                desktopGlyph(0xE8D6, (cov.left + cov.right) * 0.5f, (cov.top + cov.bottom) * 0.5f, 24.0f, gray(0.58f));
            }
            const float tx = cov.right + 14.0f;
            const float viz_w = playing ? 42.0f : 0.0f;
            const float tw = std::max(60.0f, right - tx - viz_w);
            const std::wstring title = np.active
                ? (np.buffering ? std::wstring(np.ytdlp_downloading ? tr(L"Pobieranie yt-dlp…") : tr(L"Buforowanie…")) : np.title)
                : external
                    ? (media.title.empty() ? std::wstring(media.playing ? tr(L"Odtwarzanie") : tr(L"Wstrzymano")) : media.title)
                    : std::wstring(tr(L"Nic nie gra"));
            const std::wstring sub = np.active ? np.album
                : external ? (!media.artist.empty() ? media.artist : !media.app_name.empty() ? media.app_name : std::wstring(tr(L"Multimedia")))
                : !context_->panel_music_resume.empty() ? (std::wstring(tr(L"Ostatnio: ")) + context_->panel_music_resume)
                : std::wstring(tr(L"Soundtracki YouTube i Steam OST"));
            textLine(title, tx, cov.top + 18.0f, tw, friend_name_font_.Get(), gray(0.97f));
            textLine(sub, tx, cov.top + 41.0f, tw, toast_sub_font_.Get(), gray(0.62f));

            // 8-bar live visualizer on the right of the header (only while playing).
            if (playing) {
                constexpr int bars = 8;
                const float vx = right - bars * 4.5f;
                const float cy = (cov.top + cov.bottom) * 0.5f;
                for (int b = 0; b < bars; ++b) {
                    const float lvl = np.active && np.playing
                        ? std::clamp(np.spectrum[static_cast<size_t>(b * 2)], 0.08f, 1.0f)
                        : (0.28f + 0.52f * std::abs(std::sin(elapsed_ * (3.6f + b * 0.45f) + b)));
                    const float h = 3.0f + lvl * 16.0f;
                    brush(uiAccent(0.92f));
                    target_->FillRoundedRectangle(corners::rect(
                        D2D1::RectF(vx + b * 4.5f, cy - h * 0.5f, vx + b * 4.5f + 2.4f, cy + h * 0.5f), 1.2f, 1.2f), solid_.Get());
                }
            }

            // Progress bar with buffered rail and timestamps (matches bottom music popup).
            {
                const auto pb = drawer_page::Layout::playerSeekBar(r);
                const float cy = (pb.top + pb.bottom) * 0.5f;
                const float frac = (np.active && np.duration > 0.1) ? static_cast<float>(std::clamp(np.position / np.duration, 0.0, 1.0)) : 0.0f;
                const float buf_frac = (np.active && np.duration > 0.1) ? static_cast<float>(std::clamp(np.buffered / np.duration, static_cast<double>(frac), 1.0)) : 0.0f;
                brush(gray(1, 0.16f));
                target_->FillRoundedRectangle(corners::rect(D2D1::RectF(pb.left, cy - 2.0f, pb.right, cy + 2.0f), 2.0f, 2.0f), solid_.Get());
                if (buf_frac > frac + 0.002f) {
                    brush(gray(1, 0.36f));
                    target_->FillRoundedRectangle(corners::rect(D2D1::RectF(pb.left, cy - 2.0f, pb.left + (pb.right - pb.left) * buf_frac, cy + 2.0f), 2.0f, 2.0f), solid_.Get());
                }
                if (frac > 0.001f) {
                    brush(uiAccent());
                    target_->FillRoundedRectangle(corners::rect(D2D1::RectF(pb.left, cy - 2.0f, pb.left + (pb.right - pb.left) * frac, cy + 2.0f), 2.0f, 2.0f), solid_.Get());
                }
                if (np.active && np.duration > 0.1) {
                    const auto fmt = [](double s) {
                        const int total = std::max(0, static_cast<int>(s));
                        wchar_t buf[16]{};
                        swprintf_s(buf, L"%d:%02d", total / 60, total % 60);
                        return std::wstring(buf);
                    };
                    textLine(fmt(np.position), pb.left, pb.top - 9.0f, 70.0f, toast_sub_font_.Get(), gray(0.55f));
                    textLine(fmt(np.duration), pb.right - 70.0f, pb.top - 9.0f, 70.0f, toast_sub_font_.Get(), gray(0.55f), DWRITE_TEXT_ALIGNMENT_TRAILING);
                }
            }

            // Transport buttons: Prev, Play/Pause, Next, Stop (3 buttons for external SMTC).
            const int count = external ? 3 : 4;
            const wchar_t glyphs[4] = {0xE892, playing ? static_cast<wchar_t>(0xE769) : static_cast<wchar_t>(0xE768), 0xE893, 0xE71A};
            for (int b = 0; b < count; ++b) {
                const auto br = drawer_page::Layout::playerButton(r, b, count);
                const auto d2d = D2D1::RectF(br.left, br.top, br.right, br.bottom);
                const float cx = (br.left + br.right) * 0.5f, cy = (br.top + br.bottom) * 0.5f;
                const bool sel = focused && row.chosen == b;
                const bool enabled = b == 1 ? (active || !context_->panel_music_resume.empty())
                                   : external ? (b == 0 ? media.can_previous : media.can_next)
                                   : np.active;
                const auto ink = drawButton(d2d, sel ? 1.0f : 0.0f, enabled ? 1.0f : 0.45f, false, b == 1);
                if (b == 1 && np.active && np.buffering) {
                    const float start_a = std::fmod(elapsed_ * 4.8f, 6.2831853f);
                    desktopArc(cx, cy, 8.5f, start_a, 4.4f, ink, 2.2f);
                } else {
                    desktopGlyph(glyphs[b], cx, cy, b == 1 ? 16.0f : 14.0f, ink);
                }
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
                const auto ink = row.danger ? palette::danger() : gray(focused ? 0.98f : 0.88f);
                desktopGlyph(row.icon, left + 11, mid, 21, ink);
                if (row.text.empty()) textLine(row.title, left + 38, mid, right - left - 40, menu_font_.Get(), ink);
                else textGroup(row.title, row.text, left + 38, mid, right - left - 40, menu_font_.Get(), ink, toast_sub_font_.Get(), gray(0.62f), 1);
                break;
            }
            textLine(row.title, left, mid, right - left - 24, friend_status_font_.Get(), gray(focused ? 0.97f : 0.86f));
            line(right - 7, mid - 6, right - 1, mid, gray(0.8f), 2);
            line(right - 1, mid, right - 7, mid + 6, gray(0.8f), 2);
            break;
        }
        case Kind::note: case Kind::readouts: case Kind::pictures: case Kind::tools: break;
        }
    }
    target_->PopAxisAlignedClip();
    draw(ui::Scrollbar{.x = x + friends_layout::drawer_width - 8, .top = top, .bottom = viewport_.height - 20, .offset = state.scroll, .range = layout.maxScroll()});
}
