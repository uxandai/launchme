// Renderer: screenshot gallery for Tryb TV (drawScreenshots) and the desktop window
// (drawDesktopScreenshots), plus the shared camera glyph (drawScreenshotGlyph).
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "screenshots_view.hpp"
#include "desktop_render_internal.hpp"

#include <algorithm>
#include <cmath>

using namespace render_detail;
using namespace desktop_ui;
using Kind = desktop_ui::SheetHit::Kind;

namespace {
using palette::gray;
float middle(desktop_ui::Rect r) { return (r.top + r.bottom) * 0.5f; }
std::wstring sourceName(const screenshots::Entry& entry) {
    using screenshots::Source;
    return entry.source == Source::steam ? L"Steam" : entry.source == Source::folder ? std::wstring(tr(L"Folder")) : L"Launchme";
}
std::wstring steamLabel(const screenshots_ui::State& state) {
    using Steam = screenshots_ui::State::Steam;
    return state.steam == Steam::added ? tr(L"Pokaż w Steamie") : state.steam == Steam::adding ? tr(L"Dodawanie…") : tr(L"Dodaj do Steam");
}
} // namespace

void Renderer::setScreenshotThumbnail(size_t index, ImageBytes pixels) {
    if (index >= screenshot_thumbs_.size()) return;
    auto& image = screenshot_thumbs_[index];
    image = {};
    image.pixels = std::move(pixels);
    // Decode to ~1.5-1.8x of the rendered tile height in physical pixels so WIC's Fant scaler
    // delivers crisp, anti-aliased thumbnails on both HiDPI Desktop sheets and 4K TV grids.
    const float tile_dip_h = std::clamp(viewport_.width * 0.145f, 180.0f, 320.0f);
    const uint32_t edge = static_cast<uint32_t>(std::ceil(tile_dip_h * 1.6f * std::max(1.0f, viewport_.scale) / 32.0f)) * 32;
    image.short_edge = std::clamp(edge, 320u, low_memory_ ? 384u : 640u);
    image.photo = true;
    if (image.pixels) createBitmap(image);
}

void Renderer::setScreenshotGroupCover(size_t index, ImageBytes pixels, CropFocus focus) {
    if (index >= screenshot_group_covers_.size()) return;
    auto& image = screenshot_group_covers_[index];
    image = {};
    image.pixels = std::move(pixels);
    image.focus = focus;
    image.short_edge = 128;
    image.photo = true;
    if (image.pixels) createBitmap(image);
}

void Renderer::setScreenshotFull(ImageBytes pixels) {
    screenshot_full_ = {};
    screenshot_full_.pixels = std::move(pixels);
    screenshot_full_.short_edge = 0; // Full resolution for the fullscreen viewer.
    screenshot_full_.photo = true;
    if (screenshot_full_.pixels) createBitmap(screenshot_full_);
}

void Renderer::setScreenshotFrame(const uint8_t* bgra, uint32_t width, uint32_t height) {
    if (!target_ || !bgra || !width || !height) return;
    auto& bitmap = screenshot_full_.bitmap;
    if (bitmap) {
        const auto size = bitmap->GetPixelSize();
        if (size.width == width && size.height == height) { bitmap->CopyFromMemory(nullptr, bgra, width * 4); return; }
    }
    bitmap.Reset();
    gpu_bitmap::create(target_.Get(), D2D1::SizeU(width, height), bgra, width * 4,
        D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE)), bitmap.GetAddressOf());
}

// On a clip's picture, bottom right: a film and its length.
void Renderer::drawClipMark(const screenshots::Entry& entry, float right, float bottom, IDWriteTextFormat* format, float alpha) {
    std::wstring length;
    if (entry.seconds) {
        length = std::to_wstring(entry.seconds / 60) + L":" + (entry.seconds % 60 < 10 ? L"0" : L"") + std::to_wstring(entry.seconds % 60);
    }
    const float words = length.empty() ? 0.0f : textAdvance(length, format) + 5, width = 28 + words + (length.empty() ? 0.0f : 3.0f);
    const auto pill = D2D1::RectF(right - width, bottom - 24, right, bottom);
    const OwnColours own(*this);
    brush(D2D1::ColorF(0.03f, 0.04f, 0.05f, 0.78f * alpha));
    target_->FillRoundedRectangle(corners::rect(pill, 6, 6), solid_.Get());
    desktopGlyph(0xE8B2, pill.left + 14, (pill.top + pill.bottom) * 0.5f, 14, gray(0.96f, alpha));
    if (!length.empty()) textLine(length, pill.left + 26, (pill.top + pill.bottom) * 0.5f, words, format, gray(0.96f, alpha));
}

// The clip in the viewer is held: a round Play in the middle of it.
void Renderer::drawClipPaused(float cx, float cy, float radius, float alpha) {
    const OwnColours own(*this);
    brush(D2D1::ColorF(0.03f, 0.04f, 0.05f, 0.66f * alpha));
    target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), radius, radius), solid_.Get());
    brush(gray(1, 0.3f * alpha));
    target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), radius, radius), solid_.Get(), 1.2f);
    desktopGlyph(0xE768, cx + radius * 0.06f, cy, radius * 0.8f, gray(0.98f, alpha));
}

void Renderer::drawScreenshotGlyph(float cx, float cy, float size, D2D1_COLOR_F ink) {
    // Switch Album-style gallery icon: rounded landscape frame with two stylized mountains and a sun dot.
    const float w = size * 0.92f;
    const float h = size * 0.74f;
    const float l = cx - w * 0.5f, t = cy - h * 0.5f, r = cx + w * 0.5f, b = cy + h * 0.5f;
    const float rad = std::max(2.2f, size * 0.14f);
    const float stroke = std::clamp(size * 0.068f, 1.7f, 3.8f);
    auto* rs = roundStroke();
    brush(ink);
    // Outer rounded photo frame.
    target_->DrawRoundedRectangle(corners::rect(D2D1::RectF(l, t, r, b), rad, rad), solid_.Get(), stroke);
    // Sun dot in the upper-right sky.
    const float sun_r = std::max(1.5f, size * 0.085f);
    target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(r - w * 0.26f, t + h * 0.28f), sun_r, sun_r), solid_.Get());
    // Two overlapping mountain peaks rising from the inner bottom edge (Switch Album silhouette).
    const float base_y = b - stroke * 0.45f;
    const float left_x = l + w * 0.14f;
    const float peak1_x = l + w * 0.40f, peak1_y = t + h * 0.34f;
    const float valley_x = l + w * 0.58f, valley_y = t + h * 0.64f;
    const float peak2_x = l + w * 0.72f, peak2_y = t + h * 0.46f;
    const float right_x = r - w * 0.12f;
    target_->DrawLine(D2D1::Point2F(left_x, base_y), D2D1::Point2F(peak1_x, peak1_y), solid_.Get(), stroke, rs);
    target_->DrawLine(D2D1::Point2F(peak1_x, peak1_y), D2D1::Point2F(valley_x, valley_y), solid_.Get(), stroke, rs);
    target_->DrawLine(D2D1::Point2F(valley_x, valley_y), D2D1::Point2F(peak2_x, peak2_y), solid_.Get(), stroke, rs);
    target_->DrawLine(D2D1::Point2F(peak2_x, peak2_y), D2D1::Point2F(right_x, base_y), solid_.Get(), stroke, rs);
}

// A screenshot in a tile: filling it when the shapes are nearly the same, else whole on the tile's own dark ground
// (21:9 among 16:9 and the other way round), never cut.
void Renderer::fillScreenshot(Cover& shot, D2D1_RECT_F r, float radius, float alpha) {
    if (!shot.bitmap) return;
    const auto pixels = shot.bitmap->GetPixelSize();
    const float frame = (r.right - r.left) / std::max(1.0f, r.bottom - r.top);
    const float shape = static_cast<float>(pixels.width) / static_cast<float>(std::max(1u, pixels.height));
    fillImage(shot, r, radius, alpha, false, nullptr, std::abs(shape / frame - 1) > 0.08f);
}

void Renderer::drawScreenshots() {
    drawBackground();
    const auto* state = context_->screenshots;
    if (!state) return;

    const float alpha = smoothFade(context_->screen_transition);
    if (alpha < 0.004f) return;

    const screenshots_ui::Layout layout{viewport_.width, viewport_.height};
    const auto base = D2D1::Matrix3x2F::Scale(viewport_.scale, viewport_.scale);
    target_->SetTransform(base);

    const auto drawCross = [&](D2D1_RECT_F r, D2D1_COLOR_F ink, float half) {
        const float cx = (r.left + r.right) * 0.5f, cy = (r.top + r.bottom) * 0.5f;
        auto* stroke = roundStroke();
        brush(ink);
        target_->DrawLine(D2D1::Point2F(cx - half, cy - half), D2D1::Point2F(cx + half, cy + half), solid_.Get(), 2.1f, stroke);
        target_->DrawLine(D2D1::Point2F(cx + half, cy - half), D2D1::Point2F(cx - half, cy + half), solid_.Get(), 2.1f, stroke);
    };
    const auto drawChevron = [&](float cx, float cy, float half, float flip, D2D1_COLOR_F ink) {
        // flip: 0 = pointing down (v), 1 = pointing up (^)
        const float dy = std::lerp(half * 0.65f, -half * 0.65f, flip);
        auto* stroke = roundStroke();
        brush(ink);
        target_->DrawLine(D2D1::Point2F(cx - half, cy - dy * 0.5f), D2D1::Point2F(cx, cy + dy * 0.5f), solid_.Get(), 2.0f, stroke);
        target_->DrawLine(D2D1::Point2F(cx, cy + dy * 0.5f), D2D1::Point2F(cx + half, cy - dy * 0.5f), solid_.Get(), 2.0f, stroke);
    };
    const auto drawSquareCover = [&](size_t group_idx, D2D1_RECT_F r, float radius, float a) {
        if (group_idx < screenshot_group_covers_.size() && screenshot_group_covers_[group_idx].bitmap) {
            fillImage(screenshot_group_covers_[group_idx], r, radius, a * reveal(screenshot_group_covers_[group_idx]));
        } else {
            brush(color(0.08f, 0.09f, 0.11f, 0.85f * a));
            target_->FillRoundedRectangle(corners::rect(r, radius, radius), solid_.Get());
            drawScreenshotGlyph((r.left + r.right) * 0.5f, (r.top + r.bottom) * 0.5f, (r.right - r.left) * 0.52f, gray(0.65f, a));
        }
        brush(gray(1, 0.14f * a));
        target_->DrawRoundedRectangle(corners::rect(r, radius, radius), solid_.Get(), 1.0f);
    };

    // Subtle dark veil for crisp readability over the backdrop.
    brush(color(0.03f, 0.035f, 0.045f, 0.68f * alpha));
    target_->FillRectangle(D2D1::RectF(0, 0, viewport_.width, viewport_.height), solid_.Get());

    // Header: native Back button, title, and single Game Filter dropdown button with gliding spring pill.
    const auto back = layout.backButton();
    const auto flt = layout.filterButton();
    const bool back_focused = !state->dropdown_open && !state->viewer_open && !state->confirm_delete && state->header_focus == -2;
    const bool flt_focused = !state->viewer_open && !state->confirm_delete && (state->header_focus == 0 || state->dropdown_open);
    drawButtonGlass(box(back), alpha, state->hover_action == -2);
    drawButtonGlass(box(flt), alpha, state->hover_action == 0);
    if (back_focused || flt_focused) {
        const auto tb = back_focused ? back : flt;
        const float step_dt = std::clamp(elapsed_ - screenshot_bar_at_, 0.001f, 0.05f);
        screenshot_bar_at_ = elapsed_;
        if (!screenshot_bar_init_) {
            screenshot_bar_glide_.snap(tb.left, tb.top, tb.right, tb.bottom);
            screenshot_bar_init_ = true;
        } else {
            screenshot_bar_glide_.step(tb.left, tb.top, tb.right, tb.bottom, step_dt, spring::glide);
            if (!screenshot_bar_glide_.settled(tb.left, tb.top, tb.right, tb.bottom)) ui_animating_ = true;
        }
        drawButtonFocus(D2D1::RectF(screenshot_bar_glide_.left.value, screenshot_bar_glide_.top.value,
                                    screenshot_bar_glide_.right.value, screenshot_bar_glide_.bottom.value), alpha);
    } else {
        screenshot_bar_init_ = false;
    }
    drawBackArrow(box(back), buttonInk(back_focused ? 1.0f : 0.0f, true, alpha), 7.5f);

    {
        std::wstring heading = tr(L"Zrzuty ekranu");
        if (!state->all.empty()) heading += L"  ·  " + std::to_wstring(state->visible.size());
        const float room = (state->clips ? layout.showBar().left : flt.left) - back.right - 36;
        textLine(heading, back.right + 18, layout.header_top + 26, room, category_font_.Get(), gray(0.97f, alpha));
    }

    if (state->clips) { // Wszystko, Zrzuty, Klipy: one bar, the chosen part filled.
        const auto bar = layout.showBar();
        const bool focused = !state->viewer_open && !state->confirm_delete && !state->dropdown_open && state->header_focus == -3;
        drawButtonGlass(box(bar), alpha, false);
        const std::wstring names[] = {tr(L"Wszystko"), tr(L"Zrzuty"), tr(L"Klipy")};
        for (int i = 0; i < screenshots_ui::show_count; ++i) {
            const auto part = layout.showPart(i);
            const bool chosen = static_cast<int>(state->show) == i;
            const auto inside = D2D1::RectF(part.left + 4, part.top + 4, part.right - 4, part.bottom - 4);
            if (chosen && focused) drawButtonFocus(inside, alpha);
            else if (chosen || state->hover_action == -10 - i) {
                brush(gray(1, (chosen ? 0.16f : 0.07f) * alpha));
                target_->FillRoundedRectangle(corners::rect(inside, (inside.bottom - inside.top) * 0.5f, (inside.bottom - inside.top) * 0.5f), solid_.Get());
            }
            labelLine(names[i], part.left + 14, (part.top + part.bottom) * 0.5f, part.right - part.left - 28, menu_font_.Get(),
                      chosen && focused ? buttonInk(1.0f, true, alpha) : gray(chosen ? 0.97f : 0.7f, alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
        }
    }

    // Single filter dropdown button content.
    {
        const int active_idx = state->activeFilterIndex();
        const auto ink = buttonInk(flt_focused ? 1.0f : 0.0f, true, alpha);

        const float icon_size = 28.0f;
        const float icon_left = flt.left + 10.0f;
        const float icon_top = (flt.top + flt.bottom - icon_size) * 0.5f;
        const auto icon_rect = D2D1::RectF(icon_left, icon_top, icon_left + icon_size, icon_top + icon_size);
        if (active_idx > 0) {
            drawSquareCover(static_cast<size_t>(active_idx - 1), icon_rect, 7.0f, alpha);
        } else {
            drawScreenshotGlyph((icon_rect.left + icon_rect.right) * 0.5f, (icon_rect.top + icon_rect.bottom) * 0.5f, 18.0f, ink);
        }

        const std::wstring filter_label = active_idx == 0 ? std::wstring(tr(L"Ostatnie")) : state->game_filter_name;
        const size_t filter_count = active_idx == 0 ? state->matching
                                                    : state->groups[static_cast<size_t>(active_idx - 1)].indices.size();
        const std::wstring count_str = std::to_wstring(filter_count);
        const float count_w = std::max(32.0f, textAdvance(count_str, toast_font_.Get()) + 18.0f);
        const float chevron_x = flt.right - 22.0f;
        const float count_right = chevron_x - 16.0f;
        const float text_left = icon_rect.right + 10.0f;
        const float text_w = std::max(40.0f, count_right - count_w - 8.0f - text_left);
        const float cy = (flt.top + flt.bottom) * 0.5f;

        textLine(filter_label, text_left, cy, text_w, menu_font_.Get(), ink, DWRITE_TEXT_ALIGNMENT_LEADING);
        // The count as a badge (as the desktop window's), not "(12)".
        const auto pill = D2D1::RectF(count_right - count_w, cy - 13.0f, count_right, cy + 13.0f);
        brush(color(1, 1, 1, 0.10f * alpha));
        target_->FillRoundedRectangle(corners::rect(pill, 13.0f, 13.0f), solid_.Get());
        textLine(count_str, pill.left, cy, count_w, toast_font_.Get(), D2D1::ColorF(ink.r, ink.g, ink.b, ink.a * 0.85f), DWRITE_TEXT_ALIGNMENT_CENTER);
        drawChevron(chevron_x, (flt.top + flt.bottom) * 0.5f, 5.5f, smoothFade(state->dropdown_progress), ink);
    }

    // Empty or loading state (unified soft-circle icon + title + subtitle matching Downloads).
    if (state->visible.empty()) {
        const float cx = viewport_.width * 0.5f, cy = viewport_.height * 0.47f;
        brush(gray(1, 0.05f * alpha));
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 44.0f, 44.0f), solid_.Get());
        drawScreenshotGlyph(cx, cy, 42.0f, gray(0.66f, alpha));
        textLine(state->loading ? tr(L"Wczytywanie zrzutów ekranu…") : tr(L"Brak zrzutów ekranu"),
                 layout.margin, cy + 72.0f, viewport_.width - layout.margin * 2, category_font_.Get(), gray(0.84f, alpha),
                 DWRITE_TEXT_ALIGNMENT_CENTER);
        textLine(tr(L"Zrzuty ze Steam i zrobione skrótem w Launchme pojawią się tutaj."),
                 layout.margin, cy + 106.0f, viewport_.width - layout.margin * 2, settings_body_font_.Get(), palette::muted(alpha),
                 DWRITE_TEXT_ALIGNMENT_CENTER);
    } else {
        // Clipped 16:9 thumbnail grid with spring pop + traveling bounce focus border.
        target_->PushAxisAlignedClip(D2D1::RectF(0, layout.grid_top - 22, viewport_.width, viewport_.height), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        const int count = static_cast<int>(state->visible.size());
        const float img_h = layout.imageHeight();
        int deferred_focused = -1;
        bool has_focus_target = false;
        D2D1_RECT_F focus_target{};
        float focus_radius = 12.0f;

        const auto drawShotTile = [&](int i, bool focused) {
            const auto r = layout.tile(i, state->scroll);
            const auto* entry = state->entryAt(i);
            if (!entry) return;
            const bool hovered = !state->dropdown_open && state->hover_tile == i;

            const uint64_t key = static_cast<uint64_t>(i) ^ (static_cast<uint64_t>(entry->captured_at) << 16);
            auto& spring = screenshot_tile_springs_[key];
            auto& last_at = screenshot_tile_at_[key];
            const float target_pop = focused ? 1.0f : hovered ? 0.34f : 0.0f;
            const float raw_dt = last_at > 0.0f ? (elapsed_ - last_at) : 0.016f;
            last_at = elapsed_;
            const float step_dt = std::clamp(raw_dt, 0.001f, 0.05f);
            spring.step(target_pop, step_dt, spring::bounce.omega, spring::bounce.zeta);
            if (!spring.settled(target_pop, 0.005f)) ui_animating_ = true;
            const float pop = std::clamp(spring.value, -0.06f, 1.22f);

            const float base_w = r.right - r.left, base_h = r.bottom - r.top;
            const float scale = 1.0f + 0.042f * pop;
            const float dx = base_w * (scale - 1.0f) * 0.5f;
            const float dy = base_h * (scale - 1.0f) * 0.5f;
            const float lift = 3.5f * std::max(0.0f, pop);
            const auto card = D2D1::RectF(r.left - dx, r.top - dy - lift, r.right + dx, r.bottom + dy - lift);
            const float scaled_img_h = img_h * scale;
            const float radius = 12.0f;

            if (pop > 0.04f) {
                const float sa = std::clamp(pop, 0.0f, 1.0f) * alpha;
                const auto sh = D2D1::RectF(card.left - 4 * sa, card.top + 8 * sa, card.right + 4 * sa, card.bottom + 14 * sa);
                brush(color(0, 0, 0, 0.44f * sa));
                target_->FillRoundedRectangle(corners::rect(sh, radius + 4, radius + 4), solid_.Get());
            }

            const auto card_rr = corners::rect(card, radius, radius);
            brush(color(0.08f, 0.09f, 0.11f, (focused ? 0.94f : hovered ? 0.86f : 0.78f) * alpha));
            target_->FillRoundedRectangle(card_rr, solid_.Get());

            // The picture, over the caption.
            const auto pic = D2D1::RectF(card.left, card.top, card.right, card.top + scaled_img_h);
            if (static_cast<size_t>(i) < screenshot_thumbs_.size() && screenshot_thumbs_[static_cast<size_t>(i)].bitmap) {
                fillScreenshot(screenshot_thumbs_[static_cast<size_t>(i)], pic, radius, alpha * reveal(screenshot_thumbs_[static_cast<size_t>(i)]));
            } else {
                brush(color(0.05f, 0.06f, 0.08f, alpha));
                target_->FillRoundedRectangle(corners::rect(pic, radius, radius), solid_.Get());
                drawScreenshotGlyph((pic.left + pic.right) * 0.5f, (pic.top + pic.bottom) * 0.5f, 44.0f, gray(0.45f, alpha));
            }

            // Source pill in the top-right corner of the thumbnail.
            const std::wstring badge = sourceName(*entry);
            const float bw = textAdvance(badge, friend_status_font_.Get()) + 16;
            // Top-left, as on the desktop window's tiles (their top-right holds Usuń).
            const auto br = corners::rect(D2D1::RectF(pic.left + 8, pic.top + 8, pic.left + 8 + bw, pic.top + 30), 6, 6);
            brush(color(0.03f, 0.04f, 0.05f, 0.72f * alpha));
            target_->FillRoundedRectangle(br, solid_.Get());
            textLine(badge, pic.left + 8, pic.top + 19, bw, friend_status_font_.Get(), gray(0.88f, alpha), DWRITE_TEXT_ALIGNMENT_CENTER);

            if (entry->video) drawClipMark(*entry, pic.right - 8, pic.bottom - 8, friend_status_font_.Get(), alpha);

            // Caption: game name + date and time.
            textLine(entry->game_name, card.left + 12, pic.bottom + 18, (card.right - card.left) - 24, menu_font_.Get(), gray(0.96f, alpha));
            textLine(screenshots::formatTimestamp(entry->captured_at), card.left + 12, pic.bottom + 40, (card.right - card.left) - 24,
                     friend_status_font_.Get(), gray(0.66f, alpha));

            // Subtle idle / hover edge (focused tile gets the traveling spring outline below).
            brush(gray(1, (focused ? 0.20f : hovered ? 0.34f : 0.08f) * alpha));
            target_->DrawRoundedRectangle(card_rr, solid_.Get(), hovered && !focused ? 1.5f : 1.0f);

            if (focused) {
                const float out = focusOutset(3.2f);
                const float tdx = base_w * 0.042f * 0.5f, tdy = base_h * 0.042f * 0.5f;
                has_focus_target = true;
                focus_target = D2D1::RectF(r.left - tdx - out, r.top - tdy - 3.5f - out, r.right + tdx + out, r.bottom + tdy - 3.5f + out);
                focus_radius = radius + out;
            }
        };

        screenshots_first_ = 0; screenshots_last_ = -1;
        for (int i = 0; i < count; ++i) {
            const auto r = layout.tile(i, state->scroll);
            if (r.bottom < layout.grid_top - 24 || r.top > viewport_.height + 24) continue;
            if (screenshots_last_ < 0) screenshots_first_ = i;
            screenshots_last_ = i;
            const bool focused = !state->dropdown_open && !state->viewer_open && !state->confirm_delete &&
                                 state->header_focus < 0 && state->focus == i;
            if (focused) { deferred_focused = i; continue; }
            drawShotTile(i, false);
        }
        if (deferred_focused >= 0) drawShotTile(deferred_focused, true);

        if (has_focus_target) {
            if (!screenshot_focus_init_) {
                screenshot_focus_ring_.snap(focus_target.left, focus_target.top, focus_target.right, focus_target.bottom);
                screenshot_focus_at_ = elapsed_;
                screenshot_focus_init_ = true;
            } else {
                const float step_dt = std::clamp(elapsed_ - screenshot_focus_at_, 0.001f, 0.05f);
                screenshot_focus_at_ = elapsed_;
                screenshot_focus_ring_.step(focus_target.left, focus_target.top, focus_target.right, focus_target.bottom, step_dt, spring::bounce);
                if (!screenshot_focus_ring_.settled(focus_target.left, focus_target.top, focus_target.right, focus_target.bottom)) ui_animating_ = true;
            }
            const auto rr = corners::rect(
                D2D1::RectF(screenshot_focus_ring_.left.value, screenshot_focus_ring_.top.value,
                            screenshot_focus_ring_.right.value, screenshot_focus_ring_.bottom.value),
                focus_radius, focus_radius);
            Microsoft::WRL::ComPtr<ID2D1RoundedRectangleGeometry> geom;
            if (factory_ && SUCCEEDED(factory_->CreateRoundedRectangleGeometry(rr, geom.GetAddressOf()))) {
                drawCoverOutline(geom.Get(), uiAccent(alpha), alpha, true);
            } else {
                brush(uiAccent(alpha));
                target_->DrawRoundedRectangle(rr, solid_.Get(), 3.0f);
            }
        } else {
            screenshot_focus_init_ = false;
        }
        target_->PopAxisAlignedClip();
    }

    // Animated TV Game Filter Dropdown (frosted glass panel with Ostatnie + alphabetical games with square covers).
    if (state->dropdown_open || state->dropdown_progress > 0.004f) {
        const float dt = smoothFade(state->dropdown_progress);
        const float da = dt * alpha;
        const int total = state->dropdownCount();
        const auto dp = layout.dropdownPanel(total);
        const auto anchor = D2D1::Point2F(dp.right, dp.top);
        const float sc = 0.96f + 0.04f * dt;

        D2D1_MATRIX_3X2_F saved{}; target_->GetTransform(&saved);
        target_->SetTransform(D2D1::Matrix3x2F::Scale(sc, sc, anchor) *
                              D2D1::Matrix3x2F::Translation(0.0f, -10.0f * (1.0f - dt)) * saved);
        tvModalShadow(box(dp), 18, da);
        const auto glass = glassPanel(corners::rect(box(dp), 18, 18));
        const bool fading = da < 0.999f;
        if (fading) target_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), da), nullptr);
        struct DropRestore { Renderer* self; bool fading; D2D1_MATRIX_3X2_F saved; ~DropRestore() { if (fading) self->target_->PopLayer(); self->target_->SetTransform(saved); } } drop_restore{this, fading, saved};

        glassFill(glass, color(0.042f, 0.046f, 0.056f, 0.95f));
        if (panel_borders_) {
            brush(gray(1, 0.16f));
            target_->DrawRoundedRectangle(corners::rect(box(dp), 18, 18), solid_.Get(), 1.0f);
        }

        const int active_idx = state->activeFilterIndex();
        target_->PushAxisAlignedClip(D2D1::RectF(dp.left + 4, dp.top + 6, dp.right - 4, dp.bottom - 6), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        if (total > 0) {
            const int df = std::clamp(state->dropdown_focus, 0, total - 1);
            const auto dr = layout.dropdownRow(df, total, state->dropdown_scroll);
            const float step_dt = std::clamp(elapsed_ - screenshot_drop_at_, 0.001f, 0.05f);
            screenshot_drop_at_ = elapsed_;
            if (!screenshot_drop_init_) {
                screenshot_drop_glide_.snap(dr.left, dr.top, dr.right, dr.bottom);
                screenshot_drop_init_ = true;
            } else {
                screenshot_drop_glide_.step(dr.left, dr.top, dr.right, dr.bottom, step_dt, spring::glide);
                if (!screenshot_drop_glide_.settled(dr.left, dr.top, dr.right, dr.bottom)) ui_animating_ = true;
            }
            drawButtonFocus(D2D1::RectF(screenshot_drop_glide_.left.value, screenshot_drop_glide_.top.value,
                                        screenshot_drop_glide_.right.value, screenshot_drop_glide_.bottom.value), 1.0f);
        }
        for (int i = 0; i < total; ++i) {
            const auto rr = layout.dropdownRow(i, total, state->dropdown_scroll);
            if (rr.bottom < dp.top || rr.top > dp.bottom) continue;

            // Subtle divider between "Ostatnie" and the alphabetical games list.
            if (i == 1) {
                const float div_y = rr.top - screenshots_ui::Layout::dropdown_divider_h * 0.5f;
                brush(gray(1, 0.11f));
                target_->FillRectangle(D2D1::RectF(dp.left + 20, div_y, dp.right - 20, div_y + 1.0f), solid_.Get());
            }

            const bool focused = state->dropdown_focus == i;
            const bool hovered = state->hover_dropdown == i;
            const bool selected = active_idx == i;
            if (!focused && hovered) {
                brush(gray(1, 0.09f));
                target_->FillRoundedRectangle(corners::rect(box(rr), 12, 12), solid_.Get());
            } else if (!focused && selected) {
                brush(gray(1, 0.05f));
                target_->FillRoundedRectangle(corners::rect(box(rr), 12, 12), solid_.Get());
            }

            const auto ink = buttonInk(focused ? 1.0f : 0.0f, true, 1.0f);
            const auto muted_ink = D2D1::ColorF(ink.r, ink.g, ink.b, 0.65f);

            // Square cover or camera icon on the left (38x38 rounded square).
            const float cov_s = 38.0f;
            const float cov_l = rr.left + 10.0f;
            const float cov_t = (rr.top + rr.bottom - cov_s) * 0.5f;
            const auto cov_r = D2D1::RectF(cov_l, cov_t, cov_l + cov_s, cov_t + cov_s);
            if (i == 0) {
                brush(D2D1::ColorF(ink.r, ink.g, ink.b, focused ? 0.14f : 0.09f));
                target_->FillRoundedRectangle(corners::rect(cov_r, 9, 9), solid_.Get());
                drawScreenshotGlyph((cov_r.left + cov_r.right) * 0.5f, (cov_r.top + cov_r.bottom) * 0.5f, 20.0f, ink);
            } else {
                drawSquareCover(static_cast<size_t>(i - 1), cov_r, 8.0f, 1.0f);
            }

            const std::wstring name = i == 0 ? std::wstring(tr(L"Ostatnie")) : state->groups[static_cast<size_t>(i - 1)].name;
            const size_t cnt = i == 0 ? state->matching : state->groups[static_cast<size_t>(i - 1)].indices.size();
            const std::wstring cnt_text = std::to_wstring(cnt);
            const float cnt_w = std::max(28.0f, textAdvance(cnt_text, toast_font_.Get()) + 16.0f);
            const float cnt_right = rr.right - 14.0f;
            const float cnt_left = cnt_right - cnt_w;
            const float cy = (rr.top + rr.bottom) * 0.5f;

            // Count badge pill on the right.
            const auto badge_r = corners::rect(D2D1::RectF(cnt_left, cy - 13, cnt_right, cy + 13), 13, 13);
            brush(selected && !focused ? uiAccent(0.88f) : D2D1::ColorF(ink.r, ink.g, ink.b, focused ? 0.14f : 0.10f));
            target_->FillRoundedRectangle(badge_r, solid_.Get());
            const auto badge_ink = (selected && !focused)
                                       ? inkOn(uiAccent())
                                       : (focused ? ink : muted_ink);
            textLine(cnt_text, cnt_left, cy, cnt_w, toast_font_.Get(), badge_ink, DWRITE_TEXT_ALIGNMENT_CENTER);

            // Title text.
            const float name_left = cov_r.right + 12.0f;
            const float name_w = std::max(40.0f, cnt_left - 10.0f - name_left);
            textLine(name, name_left, cy, name_w, menu_font_.Get(), ink);
        }
        target_->PopAxisAlignedClip();
    } else {
        screenshot_drop_init_ = false;
    }

    // Animated Fullscreen Lightbox overlay (with native focusable drawButton controls).
    if (state->viewer_open || state->viewer_progress > 0.004f) {
        if (const auto* entry = state->entryAt(state->viewer_index)) {
            const float vt = smoothFade(state->viewer_progress);
            const float va = vt * alpha;
            const int count = static_cast<int>(state->visible.size());

            brush(color(0.01f, 0.012f, 0.018f, 0.96f * va));
            target_->FillRectangle(D2D1::RectF(0, 0, viewport_.width, viewport_.height), solid_.Get());

            // Enlarged image with subtle entrance scale.
            const auto img_area = D2D1::RectF(96, 92, viewport_.width - 96, viewport_.height - 102);
            const float img_sc = 0.96f + 0.04f * vt;
            D2D1_MATRIX_3X2_F vbase{}; target_->GetTransform(&vbase);
            target_->SetTransform(D2D1::Matrix3x2F::Scale(img_sc, img_sc, D2D1::Point2F((img_area.left + img_area.right) * 0.5f, (img_area.top + img_area.bottom) * 0.5f)) * vbase);
            const auto drawFit = [&](Cover& cov) {
                if (!cov.bitmap) return false;
                const auto px_size = cov.bitmap->GetPixelSize();
                if (!px_size.width || !px_size.height) return false;
                const float avail_w = img_area.right - img_area.left;
                const float avail_h = img_area.bottom - img_area.top;
                const float scale = std::min(avail_w / static_cast<float>(px_size.width), avail_h / static_cast<float>(px_size.height));
                const float dw = static_cast<float>(px_size.width) * scale;
                const float dh = static_cast<float>(px_size.height) * scale;
                const float dx = img_area.left + (avail_w - dw) * 0.5f;
                const float dy = img_area.top + (avail_h - dh) * 0.5f;
                target_->DrawBitmap(cov.bitmap.Get(), D2D1::RectF(dx, dy, dx + dw, dy + dh), va);
                return true;
            };
            bool shown = drawFit(screenshot_full_);
            if (!shown && state->viewer_index >= 0 && static_cast<size_t>(state->viewer_index) < screenshot_thumbs_.size()) {
                shown = drawFit(screenshot_thumbs_[static_cast<size_t>(state->viewer_index)]);
            }
            if (!shown) {
                drawScreenshotGlyph(viewport_.width * 0.5f, viewport_.height * 0.45f, 72.0f, gray(0.55f, va));
            }
            target_->SetTransform(vbase);

            if (entry->video && (state->clip_paused || !state->clip_playing)) {
                const auto play = layout.viewerPlay();
                drawClipPaused((play.left + play.right) * 0.5f, (play.top + play.bottom) * 0.5f, 44, va);
            }

            // Prev / Next native circular glass arrows.
            if (state->viewer_index > 0) {
                const auto pr = layout.viewerPrev();
                const auto ink = drawButton(box(pr), 0.0f, va, false, state->hover_viewer == 3);
                textLine(L"‹", pr.left, (pr.top + pr.bottom) * 0.5f - 1.0f, pr.right - pr.left, category_font_.Get(), ink, DWRITE_TEXT_ALIGNMENT_CENTER);
            }
            if (state->viewer_index + 1 < count) {
                const auto nr = layout.viewerNext();
                const auto ink = drawButton(box(nr), 0.0f, va, false, state->hover_viewer == 4);
                textLine(L"›", nr.left, (nr.top + nr.bottom) * 0.5f - 1.0f, nr.right - nr.left, category_font_.Get(), ink, DWRITE_TEXT_ALIGNMENT_CENTER);
            }

            // Top-right action bar: Otwórz folder, Usuń, Zamknij (✕) — native drawButton pills with pad/keyboard focus!
            if (state->steam_app) {
                const auto steam_btn = layout.viewerSteam();
                const bool focused = !state->confirm_delete && state->viewer_focus == 3;
                const auto ink = drawButton(box(steam_btn), focused ? 1.0f : 0.0f, va, false, state->hover_viewer == 5);
                textLine(steamLabel(*state), steam_btn.left + 12, (steam_btn.top + steam_btn.bottom) * 0.5f,
                         steam_btn.right - steam_btn.left - 24, button_font_.Get(), ink, DWRITE_TEXT_ALIGNMENT_CENTER);
            }
            {
                const auto folder_btn = layout.viewerFolder();
                const bool focused = !state->confirm_delete && state->viewer_focus == 0;
                const bool hovered = state->hover_viewer == 0;
                const auto ink = drawButton(box(folder_btn), focused ? 1.0f : 0.0f, va, false, hovered);
                textLine(tr(L"Otwórz folder"), folder_btn.left + 12, (folder_btn.top + folder_btn.bottom) * 0.5f,
                         folder_btn.right - folder_btn.left - 24, button_font_.Get(), ink, DWRITE_TEXT_ALIGNMENT_CENTER);
            }
            {
                const auto del_btn = layout.viewerDelete();
                const bool focused = !state->confirm_delete && state->viewer_focus == 1;
                const bool hovered = state->hover_viewer == 1;
                drawButton(box(del_btn), focused ? 1.0f : 0.0f, va, false, hovered);
                const auto ink = focused ? palette::dangerStrong(va) : palette::danger(va);
                textLine(tr(L"Usuń"), del_btn.left + 12, (del_btn.top + del_btn.bottom) * 0.5f,
                         del_btn.right - del_btn.left - 24, button_font_.Get(), ink, DWRITE_TEXT_ALIGNMENT_CENTER);
            }
            {
                const auto close_btn = layout.viewerClose();
                const bool focused = !state->confirm_delete && state->viewer_focus == 2;
                const bool hovered = state->hover_viewer == 2;
                const auto ink = drawButton(box(close_btn), focused ? 1.0f : 0.0f, va, false, hovered);
                drawCross(box(close_btn), ink, 7.0f);
            }

            // Bottom metadata strip.
            brush(color(0.04f, 0.045f, 0.055f, 0.86f * va));
            target_->FillRectangle(D2D1::RectF(0, viewport_.height - 92, viewport_.width, viewport_.height), solid_.Get());
            brush(gray(1, 0.08f * va));
            target_->FillRectangle(D2D1::RectF(0, viewport_.height - 92, viewport_.width, viewport_.height - 91), solid_.Get());
            std::wstring meta = screenshots::formatTimestamp(entry->captured_at);
            meta += L"  ·  " + sourceName(*entry);
            if (entry->width && entry->height) meta += L"  ·  " + std::to_wstring(entry->width) + L"×" + std::to_wstring(entry->height);
            meta += L"  ·  " + std::to_wstring(state->viewer_index + 1) + L" / " + std::to_wstring(count);
            textLine(entry->game_name, layout.margin, viewport_.height - 62, viewport_.width - 420, category_font_.Get(), gray(0.97f, va));
            textLine(meta, layout.margin, viewport_.height - 32, viewport_.width - 420, toast_font_.Get(), gray(0.68f, va));
        }
    }

    // Animated Delete Confirmation Modal (exact drawExitPrompt glass card + gliding stacked pills).
    if (state->confirm_delete || state->confirm_progress > 0.004f) {
        const float entrance = smoothFade(state->confirm_progress);
        const float ca = entrance * alpha;
        const auto panel = layout.confirmPanel();
        const auto shape = [](screenshots_ui::Rect r, float radius) {
            return corners::rect(D2D1::RectF(r.left, r.top, r.right, r.bottom), radius, radius);
        };
        brush(color(0, 0, 0, 0.72f * ca));
        target_->FillRectangle(D2D1::RectF(0, 0, viewport_.width, viewport_.height), solid_.Get());

        D2D1_MATRIX_3X2_F mbase{}; target_->GetTransform(&mbase);
        const float scale = 0.96f + 0.04f * entrance;
        target_->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale, D2D1::Point2F((panel.left + panel.right) * 0.5f, (panel.top + panel.bottom) * 0.5f)) *
                              D2D1::Matrix3x2F::Translation(0.0f, 20.0f * (1.0f - entrance)) * mbase);
        tvModalShadow(box(panel), 22, ca);
        const auto glass = glassPanel(shape(panel, 22));
        const bool fading = ca < 0.999f;
        if (fading) target_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), ca), nullptr);
        struct ModalRestore { Renderer* self; bool fading; D2D1_MATRIX_3X2_F mbase; ~ModalRestore() { if (fading) self->target_->PopLayer(); self->target_->SetTransform(mbase); } } modal_restore{this, fading, mbase};

        glassFill(glass, color(0.045f, 0.048f, 0.056f, 0.94f));
        if (panel_borders_) {
            brush(gray(1, 0.16f));
            target_->DrawRoundedRectangle(shape(panel, 22), solid_.Get(), 1.0f);
        }

        textLine(state->selected() && state->selected()->video ? tr(L"Usunąć klip?") : tr(L"Usunąć zrzut ekranu?"), panel.left + 24, panel.top + 44, panel.right - panel.left - 48,
                 category_font_.Get(), color(0.95f, 0.95f, 0.95f), DWRITE_TEXT_ALIGNMENT_CENTER);
        if (!state->confirm_subtitle.empty()) {
            textLine(state->confirm_subtitle, panel.left + 28, panel.top + 86, panel.right - panel.left - 56,
                     prompt_body_font_.Get(), palette::muted(0.95f), DWRITE_TEXT_ALIGNMENT_CENTER);
        }

        // Stacked native glass pills + gliding focus fill (matching drawExitPrompt).
        for (int i = 0; i < 2; ++i) {
            drawButtonGlass(box(layout.confirmButton(static_cast<float>(i))), 1.0f, false, state->hover_confirm == i);
        }
        drawButtonFocus(box(layout.confirmButton(state->confirm_glide)));
        const wchar_t* labels[2] = {tr(L"Usuń"), tr(L"Anuluj")};
        for (int i = 0; i < 2; ++i) {
            const auto r = layout.confirmButton(static_cast<float>(i));
            const bool focused = i == state->confirm_choice;
            const auto ink = i == 0 ? (focused ? palette::dangerStrong() : palette::danger()) : buttonInk(focused ? 1.0f : 0.0f);
            textLine(labels[i], r.left + 24, (r.top + r.bottom) * 0.5f, r.right - r.left - 48,
                     action_font_.Get(), ink, DWRITE_TEXT_ALIGNMENT_CENTER);
        }
    }
}

// ---- Desktop docked page -------------------------------------------------------------------------

void Renderer::drawDesktopScreenshots() {
    const auto& view = *context_->desktop_sheet;
    desktop_hotspots_.clear();
    const auto sheet = artworkSheet(viewport_.width, viewport_.height, sheetDock());
    const auto* state = context_->screenshots;
    const std::wstring title = tr(L"Zrzuty ekranu");
    drawDesktopSheetFrame(sheet, view, title, false);
    desktopHot({Kind::close}, sheet.close());
    if (!state) return;

    const auto p = sheet.panel(), h = sheet.header();
    // How many: a pill beside the title, as the library's count beside its own.
    const auto countPill = [&](const std::wstring& count, float left, float cy) {
        return draw(ui::Chip{.text = count, .left = left, .y = cy});
    };
    if (!state->all.empty())
        countPill(std::to_wstring(state->visible.size()), p.left + 24 + textAdvance(title, desktop_title_font_.Get()) + 12, middle(h));
    const auto hover = [&](SheetHit hit) {
        const uint64_t id = 0xD700u + (static_cast<uint64_t>(static_cast<int>(hit.kind)) << 12) +
                            static_cast<uint64_t>(hit.index + 32) + (static_cast<uint64_t>(hit.sub + 32) << 6);
        return smoothHover(id, view.hover == hit);
    };
    const auto drawDesktopSquareCover = [&](size_t group_idx, Rect r, float radius, float a) {
        if (group_idx < screenshot_group_covers_.size() && screenshot_group_covers_[group_idx].bitmap) {
            fillImage(screenshot_group_covers_[group_idx], box(r), radius, a * reveal(screenshot_group_covers_[group_idx]));
        } else {
            desktopFill(r, radius, color(0.08f, 0.09f, 0.11f, a));
            drawScreenshotGlyph((r.left + r.right) * 0.5f, middle(r), (r.right - r.left) * 0.55f, gray(0.65f, a));
        }
        desktopStroke(r, radius, gray(1, 0.12f * a));
    };

    // Header actions: Refresh and Open folder (no Take screenshot button inside gallery).
    float action_right = sheet.actionsRight();
    {
        const Rect r{action_right - 36, p.top + 10, action_right, p.top + 46};
        const SheetHit hit{Kind::action, -3};
        const float hv = hover(hit);
        if (state->loading) desktopArc((r.left + r.right) * 0.5f, middle(r), 7, elapsed_ * 5.0f, 4.2f, gray(0.8f), 1.6f);
        else draw(ui::IconButton{.r = r, .icon = glyph::refresh, .size = 13, .hover = hv});
        desktopHot(hit, r);
        action_right = r.left - 8;
    }
    {
        const std::wstring lbl = tr(L"Folder");
        const float w = textAdvance(lbl, desktop_button_font_.Get()) + 52;
        const Rect r{action_right - w, p.top + 12, action_right, p.top + 44};
        const SheetHit hit{Kind::action, -2};
        desktopButton(r, 1, hover(hit), view.pressed == hit, true, glyph::folder, lbl);
        desktopHot(hit, r);
    }

    // Single Game Filter dropdown button below the header.
    const float bar_top = h.bottom + 12;
    const float bar_h = 36;
    const int active_idx = state->activeFilterIndex();
    const float dd_btn_w = std::min(300.0f, std::max(210.0f, (p.right - p.left) * 0.34f));
    const Rect dd_btn{p.left + 24, bar_top, p.left + 24 + dd_btn_w, bar_top + bar_h};
    {
        const SheetHit hit{Kind::nav, 0};
        const float hv = hover(hit);
        desktopFill(dd_btn, 8, state->dropdown_open ? gray(1, 0.11f) : gray(1, 0.055f + 0.045f * hv));
        desktopStroke(dd_btn, 8, state->dropdown_open ? uiAccent(0.85f) : gray(1, 0.10f + 0.08f * hv));

        const Rect icon_r{dd_btn.left + 6, dd_btn.top + 5, dd_btn.left + 32, dd_btn.top + 31};
        if (active_idx > 0) drawDesktopSquareCover(static_cast<size_t>(active_idx - 1), icon_r, 5, 1.0f);
        else drawScreenshotGlyph((icon_r.left + icon_r.right) * 0.5f, middle(icon_r), 16.0f, palette::text());

        const std::wstring lbl = active_idx == 0 ? std::wstring(tr(L"Ostatnie")) : state->game_filter_name;
        const size_t cnt = active_idx == 0 ? state->matching : state->groups[static_cast<size_t>(active_idx - 1)].indices.size();
        const std::wstring cnt_str = std::to_wstring(cnt);
        const float cnt_w = std::max(24.0f, textAdvance(cnt_str, desktop_small_font_.Get()) + 12.0f);
        const float chev_x = dd_btn.right - 16.0f;
        const float text_l = icon_r.right + 8.0f;
        const float text_w = std::max(40.0f, chev_x - 14.0f - cnt_w - 6.0f - text_l);

        textLine(lbl, text_l, middle(dd_btn), text_w, desktop_button_font_.Get(), palette::text());
        // The count as the list's own pills below (a badge, not "(12)").
        const Rect cnt_r{chev_x - 14.0f - cnt_w, middle(dd_btn) - 10, chev_x - 14.0f, middle(dd_btn) + 10};
        desktopFill(cnt_r, 10, gray(1, 0.08f));
        textLine(cnt_str, cnt_r.left, middle(cnt_r), cnt_w, desktop_small_font_.Get(), palette::muted(), DWRITE_TEXT_ALIGNMENT_CENTER);
        const float flip = smoothFade(state->dropdown_progress);
        const float dy = std::lerp(3.0f, -3.0f, flip);
        auto* stroke = roundStroke();
        brush(palette::muted());
        target_->DrawLine(D2D1::Point2F(chev_x - 4.5f, middle(dd_btn) - dy * 0.5f), D2D1::Point2F(chev_x, middle(dd_btn) + dy * 0.5f), solid_.Get(), 1.6f, stroke);
        target_->DrawLine(D2D1::Point2F(chev_x, middle(dd_btn) + dy * 0.5f), D2D1::Point2F(chev_x + 4.5f, middle(dd_btn) - dy * 0.5f), solid_.Get(), 1.6f, stroke);
        desktopHot(hit, dd_btn);
    }

    if (state->clips) {
        const std::wstring names[] = {tr(L"Wszystko"), tr(L"Zrzuty"), tr(L"Klipy")};
        float x = dd_btn.right + 14;
        for (int i = 0; i < screenshots_ui::show_count; ++i) {
            const float w = textAdvance(names[i], desktop_button_font_.Get()) + 28;
            const Rect r{x, bar_top + 2, x + w, bar_top + bar_h - 2};
            const SheetHit hit{Kind::action, -40 - i};
            draw(ui::Tab{.r = r, .text = names[i], .current = static_cast<int>(state->show) == i, .hover = hover(hit)});
            desktopHot(hit, r);
            x = r.right + 4;
        }
    }

    const float grid_top = bar_top + bar_h + 14;
    target_->PushAxisAlignedClip(D2D1::RectF(p.left + 1, grid_top, p.right - 1, p.bottom - 1), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    if (state->visible.empty()) {
        const float mx = (p.left + p.right) * 0.5f, my = (grid_top + p.bottom) * 0.44f;
        brush(gray(1, 0.05f));
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(mx, my), 34, 34), solid_.Get());
        drawScreenshotGlyph(mx, my, 36.0f, gray(0.68f));
        textLine(state->loading ? tr(L"Wczytywanie zrzutów ekranu…") : tr(L"Brak zrzutów ekranu"),
                 p.left + 24, my + 56, p.right - p.left - 48, desktop_title_font_.Get(), palette::text(), DWRITE_TEXT_ALIGNMENT_CENTER);
        textLine(tr(L"Zrzuty ze Steam i własne zrzuty z gier pojawią się tutaj."),
                 p.left + 24, my + 82, p.right - p.left - 48, desktop_font_.Get(), palette::muted(), DWRITE_TEXT_ALIGNMENT_CENTER);
        desktop_sheet_height_ = 0;
        target_->PopAxisAlignedClip();
    } else {
        const float left = p.left + 24, right = p.right - 24, avail = std::max(280.0f, right - left);
        const float gap = 14.0f;
        const int cols = std::clamp(static_cast<int>((avail + gap) / 280.0f), 2, 4);
        const float tile_w = (avail - gap * static_cast<float>(cols - 1)) / static_cast<float>(cols);
        // The shape of the screen the window is on, as the pictures taken there (screenshots_ui::Layout::shape).
        MONITORINFO monitor{sizeof(monitor)};
        float shape = 16.0f / 9.0f;
        if (GetMonitorInfoW(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST), &monitor) && monitor.rcMonitor.bottom > monitor.rcMonitor.top)
            shape = std::clamp(static_cast<float>(monitor.rcMonitor.right - monitor.rcMonitor.left) / static_cast<float>(monitor.rcMonitor.bottom - monitor.rcMonitor.top),
                               screenshots_ui::Layout::narrowest, screenshots_ui::Layout::widest);
        const float img_h = std::round(tile_w / shape);
        const float cap_h = 52.0f;
        const float tile_h = img_h + cap_h;
        const float s = view.scroll;
        const int count = static_cast<int>(state->visible.size());

        screenshots_first_ = 0; screenshots_last_ = -1;
        for (int i = 0; i < count; ++i) {
            const int col = i % cols, row = i / cols;
            const float x = left + static_cast<float>(col) * (tile_w + gap);
            const float y = grid_top + 4 + static_cast<float>(row) * (tile_h + gap) - s;
            const Rect r{x, y, x + tile_w, y + tile_h};
            if (r.bottom < grid_top || r.top > p.bottom) continue;
            if (screenshots_last_ < 0) screenshots_first_ = i;
            screenshots_last_ = i;
            const auto* entry = state->entryAt(i);
            if (!entry) continue;

            const SheetHit hit{Kind::row, i};
            const SheetHit del_hit{Kind::tile_action, i};
            const float hv = hover(hit);
            const float del_hv = hover(del_hit);

            desktopCard(r, 10, hv, 0); // The window's card: on Szkło its glass, as every other card.
            const Rect pic{r.left, r.top, r.right, r.top + img_h};
            {   // Rounded with the card at the top only: its bottom edge meets the caption, one tile.
                const Rect tall{pic.left, pic.top, pic.right, pic.bottom + 12};
                target_->PushAxisAlignedClip(D2D1::RectF(pic.left - 1, pic.top - 1, pic.right + 1, pic.bottom), D2D1_ANTIALIAS_MODE_ALIASED);
                desktopFill(tall, 10, color(0.08f, 0.09f, 0.11f));
                target_->PopAxisAlignedClip();
                if (static_cast<size_t>(i) < screenshot_thumbs_.size() && screenshot_thumbs_[static_cast<size_t>(i)].bitmap)
                    for (const bool rounded : {true, false}) { // One picture in two parts: only its upper corners are the card's.
                        const float seam = std::round(pic.bottom - 12);
                        target_->PushAxisAlignedClip(D2D1::RectF(pic.left - 1, rounded ? pic.top - 1 : seam, pic.right + 1, rounded ? seam : pic.bottom), D2D1_ANTIALIAS_MODE_ALIASED);
                        fillScreenshot(screenshot_thumbs_[static_cast<size_t>(i)], box(pic), rounded ? 10.0f : 0.0f, reveal(screenshot_thumbs_[static_cast<size_t>(i)]));
                        target_->PopAxisAlignedClip();
                    }
            }
            if (static_cast<size_t>(i) >= screenshot_thumbs_.size() || !screenshot_thumbs_[static_cast<size_t>(i)].bitmap) {
                drawScreenshotGlyph((pic.left + pic.right) * 0.5f, (pic.top + pic.bottom) * 0.5f, 34.0f, gray(0.45f));
            }

            // Source badge top-left.
            const std::wstring badge = sourceName(*entry);
            const float bw = textAdvance(badge, desktop_small_font_.Get()) + 14;
            const Rect br{pic.left + 8, pic.top + 8, pic.left + 8 + bw, pic.top + 28};
            desktopFill(br, 6, color(0.03f, 0.04f, 0.06f, 0.76f));
            textLine(badge, br.left, middle(br), bw, desktop_small_font_.Get(), gray(0.90f), DWRITE_TEXT_ALIGNMENT_CENTER);

            if (entry->video) drawClipMark(*entry, pic.right - 8, pic.bottom - 8, desktop_small_font_.Get(), 1);

            // Hover delete button top-right.
            const Rect del_r{pic.right - 34, pic.top + 8, pic.right - 8, pic.top + 34};
            if (!state->dropdown_open && !state->viewer_open && !state->confirm_delete) {
                desktopHot(hit, r);
                if (hv > 0.02f || del_hv > 0.02f) {
                    const OwnColours own(*this); // On the picture: dark glass, red under the pointer, a white bin.
                    desktopFill(del_r, 6, del_hv > 0.1f ? palette::dangerFill() : color(0.04f, 0.05f, 0.07f, 0.78f));
                    desktopGlyph(glyph::remove, (del_r.left + del_r.right) * 0.5f, middle(del_r), 12, gray(0.96f));
                    desktopHot(del_hit, del_r);
                }
            }

            textLine(entry->game_name, r.left + 10, r.top + img_h + 18, r.right - r.left - 20, desktop_strong_font_.Get(), palette::text());
            textLine(screenshots::formatTimestamp(entry->captured_at), r.left + 10, r.top + img_h + 38, r.right - r.left - 20,
                     desktop_small_font_.Get(), palette::muted());
            // The rim over the picture too (it covers the card's own), as light on the card's edge.
            if (desktop_glass_) desktopSpecularRim(r, 10, 0.72f + 0.38f * hv);
            else desktopStroke(r, 10, gray(1, 0.06f + 0.12f * hv));
        }

        const int rows = (count + cols - 1) / cols;
        desktop_sheet_height_ = static_cast<float>(rows) * (tile_h + gap) + 72.0f;
        target_->PopAxisAlignedClip();

        draw(ui::Scrollbar{.x = p.right - 9, .top = grid_top + 8, .bottom = p.bottom - 8, .offset = s, .range = desktop_sheet_height_ - (p.bottom - grid_top)});
    }

    // Animated Desktop Filter Dropdown popup.
    if (state->dropdown_open || state->dropdown_progress > 0.004f) {
        const float dt = smoothFade(state->dropdown_progress);
        const int total = state->dropdownCount();
        const float item_h = 42.0f;
        const float div_h = total > 1 ? 9.0f : 0.0f;
        const float pad = 6.0f;
        const float content_h = pad * 2.0f + static_cast<float>(total) * item_h + div_h;
        const float pop_w = std::min(340.0f, p.right - p.left - 48.0f);
        const float pop_h = std::min(content_h, std::max(140.0f, p.bottom - dd_btn.bottom - 24.0f));
        const Rect pop{dd_btn.left, dd_btn.bottom + 6.0f, dd_btn.left + pop_w, dd_btn.bottom + 6.0f + pop_h};

        if (state->dropdown_open) {
            desktopHot({Kind::action, -30}, p); // Click outside dismisses dropdown.
            desktopHot({Kind::nav, 0}, dd_btn);
        }

        D2D1_MATRIX_3X2_F saved{}; target_->GetTransform(&saved);
        const float sc = 0.96f + 0.04f * dt;
        target_->SetTransform(D2D1::Matrix3x2F::Scale(sc, sc, D2D1::Point2F(pop.left, pop.top)) *
                              D2D1::Matrix3x2F::Translation(0.0f, -6.0f * (1.0f - dt)) * saved);
        const bool fading = dt < 0.999f;
        if (fading) target_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), dt), nullptr);
        struct DDropRestore { Renderer* self; bool fading; D2D1_MATRIX_3X2_F saved; ~DDropRestore() { if (fading) self->target_->PopLayer(); self->target_->SetTransform(saved); } } ddrop{this, fading, saved};

        desktopShadow(pop, 12, 1.3f);
        desktopFill(pop, 12, desktop_draw::card_bg);
        desktopStroke(pop, 12, gray(1, 0.12f));

        target_->PushAxisAlignedClip(D2D1::RectF(pop.left + 2, pop.top + 4, pop.right - 2, pop.bottom - 4), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        for (int i = 0; i < total; ++i) {
            const float y = pop.top + pad + static_cast<float>(i) * item_h + (i > 0 ? div_h : 0.0f) - state->dropdown_scroll;
            const Rect rr{pop.left + 6, y, pop.right - 6, y + item_h};
            if (rr.bottom < pop.top || rr.top > pop.bottom) continue;
            if (i == 1) {
                const float dy = rr.top - div_h * 0.5f;
                brush(gray(1, 0.08f));
                target_->FillRectangle(D2D1::RectF(pop.left + 12, dy, pop.right - 12, dy + 1.0f), solid_.Get());
            }
            const SheetHit hit{Kind::badge, i};
            const float hv = hover(hit);
            const bool selected = active_idx == i;
            if (selected || hv > 0.01f) {
                desktopFill(rr, 8, selected ? uiAccent(0.18f + 0.08f * hv) : gray(1, 0.07f * hv));
            }
            const Rect cov{rr.left + 8, rr.top + 7, rr.left + 36, rr.top + 35};
            if (i == 0) {
                desktopFill(cov, 6, gray(1, 0.07f));
                drawScreenshotGlyph((cov.left + cov.right) * 0.5f, middle(cov), 16.0f, palette::text());
            } else {
                drawDesktopSquareCover(static_cast<size_t>(i - 1), cov, 6, 1.0f);
            }
            const std::wstring name = i == 0 ? std::wstring(tr(L"Ostatnie")) : state->groups[static_cast<size_t>(i - 1)].name;
            const size_t cnt = i == 0 ? state->matching : state->groups[static_cast<size_t>(i - 1)].indices.size();
            const std::wstring cnt_s = std::to_wstring(cnt);
            const float cnt_w = std::max(24.0f, textAdvance(cnt_s, desktop_small_font_.Get()) + 12.0f);
            const Rect br{rr.right - cnt_w - 8, middle(rr) - 10, rr.right - 8, middle(rr) + 10};
            desktopFill(br, 10, selected ? uiAccent(0.85f) : gray(1, 0.08f));
            const auto bink = selected ? inkOn(uiAccent()) : palette::muted();
            textLine(cnt_s, br.left, middle(br), cnt_w, desktop_small_font_.Get(), bink, DWRITE_TEXT_ALIGNMENT_CENTER);
            textLine(name, cov.right + 10, middle(rr), std::max(40.0f, br.left - 8 - (cov.right + 10)),
                     selected ? desktop_strong_font_.Get() : desktop_font_.Get(), palette::text());
            if (state->dropdown_open) desktopHot(hit, rr);
        }
        target_->PopAxisAlignedClip();
    }

    // Animated Desktop Lightbox modal over the docked sheet.
    if (state->viewer_open || state->viewer_progress > 0.004f) {
        if (const auto* entry = state->entryAt(state->viewer_index)) {
            const float vt = smoothFade(state->viewer_progress);
            if (state->viewer_open) desktop_hotspots_.clear();
            brush(color(0.01f, 0.012f, 0.018f, 0.92f * vt));
            target_->FillRectangle(box(p), solid_.Get());

            const auto img_area = D2D1::RectF(p.left + 58, p.top + 52, p.right - 58, p.bottom - 76);
            const auto drawFit = [&](Cover& cov) {
                if (!cov.bitmap) return false;
                const auto px_size = cov.bitmap->GetPixelSize();
                if (!px_size.width || !px_size.height) return false;
                const float aw = img_area.right - img_area.left, ah = img_area.bottom - img_area.top;
                const float sc = std::min(aw / static_cast<float>(px_size.width), ah / static_cast<float>(px_size.height)) * (0.96f + 0.04f * vt);
                const float dw = static_cast<float>(px_size.width) * sc, dh = static_cast<float>(px_size.height) * sc;
                const float dx = img_area.left + (aw - dw) * 0.5f, dy = img_area.top + (ah - dh) * 0.5f;
                target_->DrawBitmap(cov.bitmap.Get(), D2D1::RectF(dx, dy, dx + dw, dy + dh), vt);
                return true;
            };
            if (!drawFit(screenshot_full_) && state->viewer_index >= 0 && static_cast<size_t>(state->viewer_index) < screenshot_thumbs_.size()) {
                drawFit(screenshot_thumbs_[static_cast<size_t>(state->viewer_index)]);
            }

            if (entry->video) {
                if (state->clip_paused || !state->clip_playing) drawClipPaused((img_area.left + img_area.right) * 0.5f, (img_area.top + img_area.bottom) * 0.5f, 32, vt);
                if (state->viewer_open) desktopHot({Kind::action, -15}, {img_area.left, img_area.top, img_area.right, img_area.bottom});
            }
            const int count = static_cast<int>(state->visible.size());
            if (state->viewer_index > 0) {
                const Rect pr{p.left + 12, (p.top + p.bottom) * 0.5f - 24, p.left + 48, (p.top + p.bottom) * 0.5f + 24};
                desktopFill(pr, 8, gray(1, (0.10f + 0.08f * hover({Kind::action, -10})) * vt));
                textLine(L"‹", pr.left, middle(pr), pr.right - pr.left, desktop_title_font_.Get(), palette::text(vt), DWRITE_TEXT_ALIGNMENT_CENTER);
                if (state->viewer_open) desktopHot({Kind::action, -10}, pr);
            }
            if (state->viewer_index + 1 < count) {
                const Rect nr{p.right - 48, (p.top + p.bottom) * 0.5f - 24, p.right - 12, (p.top + p.bottom) * 0.5f + 24};
                desktopFill(nr, 8, gray(1, (0.10f + 0.08f * hover({Kind::action, -11})) * vt));
                textLine(L"›", nr.left, middle(nr), nr.right - nr.left, desktop_title_font_.Get(), palette::text(vt), DWRITE_TEXT_ALIGNMENT_CENTER);
                if (state->viewer_open) desktopHot({Kind::action, -11}, nr);
            }
            const Rect cl{p.right - 48, p.top + 10, p.right - 12, p.top + 46};
            const bool cl_foc = state->viewer_focus == 2;
            desktopFill(cl, 8, cl_foc ? buttonFill(vt) : gray(1, (0.10f + 0.08f * hover({Kind::action, -12})) * vt));
            desktopGlyph(glyph::close, (cl.left + cl.right) * 0.5f, middle(cl), 13, cl_foc ? buttonInk(1.0f, true, vt) : palette::text(vt));
            if (state->viewer_open) desktopHot({Kind::action, -12}, cl);

            // Bottom bar with metadata + Folder + Delete.
            const Rect bar{p.left, p.bottom - 66, p.right, p.bottom};
            desktopFill(bar, 0, color(0.05f, 0.055f, 0.07f, 0.94f * vt));
            std::wstring meta = screenshots::formatTimestamp(entry->captured_at);
            meta += L"  ·  " + sourceName(*entry);
            meta += L"  ·  " + std::to_wstring(state->viewer_index + 1) + L" / " + std::to_wstring(count);
            // As wide as their words are in this language.
            const float del_w = std::max(90.0f, textAdvance(tr(L"Usuń"), desktop_button_font_.Get()) + 40);
            const float fld_w = std::max(114.0f, textAdvance(tr(L"Folder"), desktop_button_font_.Get()) + 66);
            const Rect del_b{p.right - 16 - del_w, bar.top + 16, p.right - 16, bar.top + 48};
            const Rect fld_b{del_b.left - 10 - fld_w, bar.top + 16, del_b.left - 10, bar.top + 48};
            const auto steam = steamLabel(*state);
            const float stm_w = textAdvance(steam, desktop_button_font_.Get()) + 40;
            const Rect stm_b{fld_b.left - 10 - stm_w, bar.top + 16, fld_b.left - 10, bar.top + 48};
            const float words = (state->steam_app ? stm_b.left : fld_b.left) - 20 - (p.left + 20);
            textLine(entry->game_name, p.left + 20, bar.top + 22, words, desktop_strong_font_.Get(), palette::text(vt));
            textLine(meta, p.left + 20, bar.top + 44, words, desktop_small_font_.Get(), palette::muted(vt));

            if (state->steam_app) {
                desktopButton(stm_b, 1, hover({Kind::action, -16}), view.pressed == SheetHit{Kind::action, -16}, state->steam != screenshots_ui::State::Steam::adding, 0, steam);
                if (state->viewer_focus == 3) desktopFocusRing(stm_b, 8);
                if (state->viewer_open) desktopHot({Kind::action, -16}, stm_b);
            }
            desktopButton(fld_b, 1, hover({Kind::action, -14}), view.pressed == SheetHit{Kind::action, -14}, true, glyph::folder, tr(L"Folder"));
            if (state->viewer_focus == 0) desktopFocusRing(fld_b, 8);
            if (state->viewer_open) desktopHot({Kind::action, -14}, fld_b);
            desktopButton(del_b, 4, hover({Kind::action, -13}), view.pressed == SheetHit{Kind::action, -13}, true, 0, tr(L"Usuń"));
            if (state->viewer_focus == 1) desktopFocusRing(del_b, 8);
            if (state->viewer_open) desktopHot({Kind::action, -13}, del_b);
        }
    }

    // Animated Desktop delete confirmation dialog (matching desktop_dialogs_renderer.cpp).
    if (state->confirm_delete || state->confirm_progress > 0.004f) {
        const float ct = smoothFade(state->confirm_progress);
        if (state->confirm_delete) desktop_hotspots_.clear();
        { const OwnColours own(*this); brush(color(0.01f, 0.012f, 0.016f, dimAlpha(desktop_theme::dialog_dim * ct))); }
        target_->FillRectangle(box(p), solid_.Get());

        // As the window's other questions (desktopDialogFrame, the prompts): its title above a hairline,
        // what goes below it, then Anuluj and the red Usuń at the right.
        const float pw = std::min(560.0f, p.right - p.left - 48), ph = desktop_ui::sheet_header + (state->confirm_subtitle.empty() ? 96.0f : 126.0f);
        const Rect card{std::round((p.left + p.right - pw) * 0.5f), std::round((p.top + p.bottom - ph) * 0.5f),
                        std::round((p.left + p.right + pw) * 0.5f), std::round((p.top + p.bottom + ph) * 0.5f)};
        D2D1_MATRIX_3X2_F cbase{}; target_->GetTransform(&cbase);
        const float sc = 0.96f + 0.04f * ct;
        target_->SetTransform(D2D1::Matrix3x2F::Scale(sc, sc, D2D1::Point2F((card.left + card.right) * 0.5f, middle(card))) *
                              D2D1::Matrix3x2F::Translation(0.0f, 14.0f * (1.0f - ct)) * cbase);
        const bool fading = ct < 0.999f;
        if (fading) target_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), ct), nullptr);
        struct ConfRestore { Renderer* self; bool fading; D2D1_MATRIX_3X2_F cbase; ~ConfRestore() { if (fading) self->target_->PopLayer(); self->target_->SetTransform(cbase); } } conf_restore{this, fading, cbase};

        desktopShadow(card, 14, 1.4f);
        desktopGlassPanel(card, 14, desktop_theme::current().card, 22.0f, 1.0f);
        textLine(state->selected() && state->selected()->video ? tr(L"Usunąć klip?") : tr(L"Usunąć zrzut ekranu?"), card.left + 22, card.top + 28, card.right - card.left - 44, desktop_title_font_.Get(), palette::text());
        brush(gray(1, 0.06f));
        target_->FillRectangle(D2D1::RectF(card.left + 1, card.top + desktop_ui::sheet_header - 1, card.right - 1, card.top + desktop_ui::sheet_header), solid_.Get());
        if (!state->confirm_subtitle.empty())
            textLine(state->confirm_subtitle, card.left + 22, card.top + desktop_ui::sheet_header + 28, card.right - card.left - 44, desktop_font_.Get(), palette::muted());
        const float by = card.bottom - 24 - 40;
        const float del_w = std::max(116.0f, textAdvance(tr(L"Usuń"), desktop_button_font_.Get()) + 44);
        const float can_w = std::max(116.0f, textAdvance(tr(L"Anuluj"), desktop_button_font_.Get()) + 44);
        const Rect del_b{card.right - 20 - del_w, by, card.right - 20, by + 40};
        const Rect can_b{del_b.left - 10 - can_w, by, del_b.left - 10, by + 40};
        desktopButton(del_b, 6, hover({Kind::action, -20}), view.pressed == SheetHit{Kind::action, -20}, true, 0, tr(L"Usuń"));
        if (state->confirm_delete) desktopHot({Kind::action, -20}, del_b);
        desktopButton(can_b, 1, hover({Kind::action, -21}), view.pressed == SheetHit{Kind::action, -21}, true, 0, tr(L"Anuluj"));
        if (state->confirm_delete) desktopHot({Kind::action, -21}, can_b);
        if (view.keyboard) desktopFocusRing(state->confirm_choice == 0 ? del_b : can_b, 8);
    }
}
