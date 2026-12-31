// "Kto gra?" (src/ui/profiles_view.hpp).
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "palette.hpp"
#include "profiles_view.hpp"

#include <cmath>

using Microsoft::WRL::ComPtr;
using palette::gray;
using render_detail::box;

void Renderer::drawSignIn() {
    const auto* view = context_->sign_in;
    if (!view || view->alpha < 0.004f) return;
    const float width = viewport_.width, height = viewport_.height;
    const auto layout = sign_in::layoutOf(width, height, *view);
    const float alpha = std::clamp(view->alpha, 0.0f, 1.0f);
    const auto screen = D2D1::RectF(-10, -10, width + 10, height + 10);
    {
        // At the start the last person's launcher is loaded beneath: not a pixel of it shows.
        const OwnColours own(*this, view->tv);
        brush(view->tv ? D2D1::ColorF(0.035f, 0.045f, 0.075f, view->opaque ? 1.0f : 0.94f * alpha)
                       : view->opaque ? gray(0.06f) : D2D1::ColorF(0, 0, 0, 0.55f * alpha));
        target_->FillRectangle(screen, solid_.Get());
        createBitmap(sign_in_picture_); // Decoded on a worker: taken when it is ready.
        // The pointed person's wallpaper, darkened so that names and digits stay readable on any picture.
        if (auto* const picture = view->video ? wallpaper_preview_video_.Get() : sign_in_picture_.bitmap.Get(); picture && view->backdrop > 0.004f) {
            const auto pixels = picture->GetPixelSize();
            const float w = static_cast<float>(pixels.width), h = static_cast<float>(pixels.height), shown = view->backdrop * alpha;
            if (w > 0 && h > 0) {
                const float scale = std::max(width / w, height / h) * (1.03f - 0.03f * view->backdrop); // Settles as it comes up.
                const float x = std::clamp(width * 0.5f - view->focus_x * w * scale, std::min(0.0f, width - w * scale), 0.0f), y = std::clamp(height * 0.5f - view->focus_y * h * scale, std::min(0.0f, height - h * scale), 0.0f);
                const auto source = D2D1::RectF(0, 0, w, h);
                target_->DrawBitmap(picture, D2D1::RectF(x, y, x + w * scale, y + h * scale), shown, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &source);
                brush(D2D1::ColorF(0.02f, 0.025f, 0.04f, (view->video ? 0.58f : std::lerp(0.42f, 0.68f, std::clamp(sign_in_picture_.brightness, 0.0f, 1.0f))) * shown));
                target_->FillRectangle(screen, solid_.Get());
            }
        }
    }
    const OwnColours own(*this, view->tv || own_colours_); // Tryb TV's screen is dark in either look; the window's panel follows it.
    if (!view->tv) {
        const auto panel = layout.panel();
        desktopFill(panel, 20, gray(0.11f, alpha));
        desktopStroke(panel, 20, gray(1, 0.10f * alpha));
    }
    auto* const title_font = view->tv ? settings_heading_font_.Get() : category_font_.Get();
    auto* const name_font = view->tv ? menu_font_.Get() : desktop_style_ ? desktop_body_font_.Get() : settings_body_font_.Get();
    auto* const note_font = view->tv ? settings_body_font_.Get() : desktop_style_ ? desktop_small_font_.Get() : friend_status_font_.Get();
    const auto centred = [&](const std::wstring& text, float x, float y, float room, IDWriteTextFormat* font, D2D1_COLOR_F ink) {
        textLine(text, x - room * 0.5f, y, room, font, ink, DWRITE_TEXT_ALIGNMENT_CENTER);
    };
    if (view->tv && !view->clock.empty())
        textLine(view->clock, width - 260, 52, 200, menu_font_.Get(), gray(0.85f, alpha), DWRITE_TEXT_ALIGNMENT_TRAILING);

    if (view->power) {
        const auto r = layout.power();
        const auto ink = drawButton(box(r), view->power_focused ? 1.0f : 0.0f, alpha, false, view->power_hover);
        const float cy = (r.top + r.bottom) * 0.5f;
        // The icon and its word in the middle of the button, whatever the language.
        auto* const font = view->tv ? menu_font_.Get() : name_font;
        const float icon = view->tv ? 18.0f : 14.0f, gap = view->tv ? 11.0f : 9.0f, room = r.right - r.left - 28;
        const float words = std::min(textAdvance(tr(L"Zasilanie"), font), room - icon - gap), from = (r.left + r.right - icon - gap - words) * 0.5f;
        desktopGlyph(L'\uE7E8', from + icon * 0.5f, cy, icon, ink);
        textLine(tr(L"Zasilanie"), from + icon + gap, cy, words + 2, font, ink);
    }

    const float middle = width * 0.5f;
    if (!view->pin) {
        centred(view->title, middle, layout.titleY(), width - 80, title_font, gray(0.97f, alpha));
        for (int i = 0; i < static_cast<int>(view->people.size()); ++i) {
            const auto& person = view->people[static_cast<size_t>(i)];
            const auto r = layout.person(i);
            const bool chosen = i == view->selected, over = i == view->hover;
            const float f = i < static_cast<int>(view->person_focus.size()) ? view->person_focus[static_cast<size_t>(i)] : (chosen ? 1.0f : over ? 0.55f : 0.0f);
            const float cx = (r.left + r.right) * 0.5f, cy = (r.top + r.bottom) * 0.5f;
            const float half = layout.disc() * 0.5f * std::lerp(0.94f, 1.06f, f);
            if (f < 0.99f && view->backdrop > 0) { // Dimmed, not see-through: a wallpaper is behind.
                brush(D2D1::ColorF(0.03f, 0.035f, 0.05f, view->backdrop * alpha * (1.0f - f)));
                target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), half, half), solid_.Get());
            }
            drawAvatar(person.avatar, D2D1::RectF(cx - half, cy - half, cx + half, cy + half), alpha * std::lerp(0.72f, 1.0f, f));
            const float name_y = r.bottom + (view->tv ? 34.0f : 24.0f);
            centred(person.name, cx, name_y, layout.pitch() - 8, name_font, gray(std::lerp(0.72f, 0.98f, f), alpha));
            if (!person.note.empty()) centred(person.note, cx, name_y + (view->tv ? 26.0f : 18.0f), layout.pitch() - 8, note_font, gray(0.55f, alpha));
        }
        // Smoothly gliding accent ring around the selected profile circle.
        if (!view->people.empty() && !view->power_focused) {
            const auto r = layout.person(std::clamp(view->selected, 0, static_cast<int>(view->people.size()) - 1));
            const float rx = view->ring_valid ? view->ring_x : (r.left + r.right) * 0.5f;
            const float ry = view->ring_valid ? view->ring_y : (r.top + r.bottom) * 0.5f;
            const float ring_r = layout.disc() * 0.5f * 1.06f + 6.0f;
            brush(uiAccent(alpha));
            target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(rx, ry), ring_r, ring_r), solid_.Get(), 3.0f);
        }
        // The locks over the ring, each on a disc of its own.
        for (int i = 0; i < static_cast<int>(view->people.size()); ++i) {
            if (!view->people[static_cast<size_t>(i)].pin) continue;
            const auto r = layout.person(i);
            const float f = i < static_cast<int>(view->person_focus.size()) ? view->person_focus[static_cast<size_t>(i)] : i == view->selected ? 1.0f : i == view->hover ? 0.55f : 0.0f;
            const float reach = layout.disc() * 0.5f * std::lerp(0.94f, 1.06f, f) * 0.74f, size = view->tv ? 19.0f : 12.0f;
            const float x = (r.left + r.right) * 0.5f + reach, y = (r.top + r.bottom) * 0.5f + reach;
            brush(gray(0.13f, alpha));
            target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x, y), size, size), solid_.Get());
            desktopGlyph(L'\uE72E', x, y, size, gray(0.95f, alpha));
        }
        if (!view->message.empty())
            centred(view->message, middle, layout.person(static_cast<int>(view->people.size()) - 1).bottom + (view->tv ? 110.0f : 72.0f), width - 80, note_font, gray(0.8f, alpha));
        return;
    }
    const auto& person = view->people[static_cast<size_t>(std::clamp(view->selected, 0, static_cast<int>(view->people.size()) - 1))];
    drawAvatar(person.avatar, box(layout.face()), alpha);
    const bool wrong = view->wrong >= 0;
    const float told = wrong && !view->still ? std::clamp(view->wrong / 0.16f, 0.0f, 1.0f) : 1.0f, name_y = layout.face().bottom + (view->tv ? 34.0f : 22.0f);
    if (view->message.empty() || told < 1) centred(person.name, middle, name_y, width - 80, name_font, gray(0.97f, alpha * (view->message.empty() ? 1.0f : 1 - told)));
    if (!view->message.empty()) centred(view->message, middle, name_y, width - 80, name_font, view->refused ? palette::danger(alpha * told) : gray(0.97f, alpha * told));
    const int dots = std::max(std::max(4, view->length), wrong ? view->wrong_dots : view->typed);
    // A wrong PIN: what was typed shakes its head, red, and goes.
    const float shake = wrong && !view->still ? 16.0f * std::sin(view->wrong * 46) * (1 - std::min(1.0f, view->wrong / 0.34f)) * (view->tv ? 1.0f : 0.6f) : 0.0f;
    const float red = wrong ? 1 - std::clamp((view->wrong - 0.22f) / 0.18f, 0.0f, 1.0f) : 0.0f;
    const float step = view->tv ? 30.0f : 20.0f, radius = view->tv ? 7.0f : 5.0f;
    for (int i = 0; i < dots; ++i) {
        const float x = middle + (static_cast<float>(i) - static_cast<float>(dots - 1) * 0.5f) * step + shake;
        brush(i < view->typed ? uiAccent(alpha) : gray(1, 0.22f * alpha));
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x, layout.dotsY()), radius, radius), solid_.Get());
        if (red > 0 && i < view->wrong_dots) { brush(palette::dangerStrong(red * alpha)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x, layout.dotsY()), radius, radius), solid_.Get()); }
    }
    for (int i = 0; i < (view->manual ? sign_in::key_count : sign_in::key_accept); ++i) {
        const auto r = layout.key(i);
        const bool chosen = i == view->key && !view->power_focused, over = i == view->hover_key;
        const float flash = i == view->pressed_key ? view->key_flash : 0.0f;
        const float round = layout.keySize() * 0.5f;
        desktopFill(r, round, gray(1, (chosen ? 0.20f : over ? 0.14f : 0.08f) * alpha));
        const float cx = (r.left + r.right) * 0.5f, cy = (r.top + r.bottom) * 0.5f;
        if (flash > 0) {
            const float strength = view->still ? 0.18f : 0.38f * flash * (2.0f - flash);
            desktopFill(r, round, gray(1, strength * alpha));
        }
        const float glyph_size = view->tv ? 22.0f : 16.0f;
        if (i == sign_in::key_erase) desktopGlyph(view->typed ? L'\uE750' : L'\uE72B', cx, cy, glyph_size, gray(0.9f, alpha));
        else if (i == sign_in::key_accept) desktopGlyph(L'\uE73E', cx, cy, glyph_size, gray(0.9f, alpha));
        else centred(std::to_wstring(sign_in::digitOf(i)), cx, cy, layout.keySize(), view->tv ? category_font_.Get() : menu_font_.Get(), gray(0.97f, alpha));
    }
    // Smoothly gliding accent ring around the focused PIN key circle.
    if (!view->power_focused) {
        const auto r = layout.key(std::clamp(view->key, 0, sign_in::key_count - 1));
        const float rx = view->ring_valid ? view->ring_x : (r.left + r.right) * 0.5f;
        const float ry = view->ring_valid ? view->ring_y : (r.top + r.bottom) * 0.5f;
        const float ring_r = layout.keySize() * 0.5f + 3.0f;
        const auto ring_box = D2D1::RectF(rx - ring_r, ry - ring_r, rx + ring_r, ry + ring_r);
        brush(uiAccent(alpha));
        target_->DrawRoundedRectangle(corners::rect(ring_box, ring_r, ring_r), solid_.Get(), 2.5f);
    }
}
