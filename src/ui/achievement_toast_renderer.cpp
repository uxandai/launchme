// An achievement just unlocked, over the game: a glass card with the achievement's picture, "Osiągnięcie zdobyte", its
// name and description. Times and places are achievement_toast_view.hpp's; here they are drawn.
#include "renderer.hpp"
#include "achievement_toast_view.hpp"
#include "image_decoder.hpp"
#include "palette.hpp"
#include <d2d1helper.h>
#include <algorithm>

using Microsoft::WRL::ComPtr;

bool Renderer::paintAchievementToast(const achievement_toast::View& toast) {
    using namespace achievement_toast;
    using palette::gray;
    PAINTSTRUCT ps{}; BeginPaint(hwnd_, &ps);
    bool painted = false;
    if (createTarget()) {
        target_->BeginDraw();
        target_->SetTransform(D2D1::Matrix3x2F::Scale(toast.scale, toast.scale));
        target_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        target_->Clear(D2D1::ColorF(0, 0, 0, 0));
        // The icon: decoded once per toast (small, on this thread), again after a lost device.
        if (toast_icon_target_ != target_.Get()) { toast_backdrop_.Reset(); toast_backdrop_source_ = nullptr; } // A new target: new bitmaps.
        if (toast_icon_target_ != target_.Get() || toast_icon_id_ != toast.id) {
            toast_icon_.Reset();
            toast_icon_target_ = target_.Get();
            toast_icon_id_ = toast.id;
            if (toast.icon && !toast.icon->empty() && wic_) {
                DecodeKind kind;
                kind.short_edge = 128;
                const auto image = decodeImage(wic_.Get(), *toast.icon, kind);
                if (image.valid() && !image.pixels.empty())
                    gpu_bitmap::create(target_.Get(), D2D1::SizeU(image.width, image.height), image.pixels.data(), image.width * 4,
                                          D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)),
                                          &toast_icon_);
            }
        }
        const auto& pose = toast.pose;
        const auto [left, top, right, bottom] = cardBox(toast.place, pose);
        const auto card = D2D1::RectF(left, top, right, bottom);
        const float alpha = std::clamp(pose.seen, 0.0f, 1.0f);
        // A soft shadow, so that the card stands off a bright game.
        for (int i = 6; i >= 1; --i) {
            const float out = static_cast<float>(i) * 2.2f;
            brush(D2D1::ColorF(0, 0, 0, 0.05f * alpha));
            target_->FillRoundedRectangle(corners::rect(D2D1::RectF(left - out, top - out + 5, right + out, bottom + out + 5), radius + out, radius + out), solid_.Get());
        }
        // Frosted glass, as Tryb TV's dialogs: the game under the card blurred (the launcher copies
        // and blurs it: a layered window has nothing behind it here), a dark tint over it, a faint
        // sheen along the top and a hairline rim. Without the copy: a nearly solid dark pane.
        const auto shape = corners::rect(card, radius, radius);
        bool frosted = false;
        if (toast.backdrop && toast.backdrop_width && toast.backdrop_height &&
            toast.backdrop->size() >= static_cast<size_t>(toast.backdrop_width) * toast.backdrop_height * 4) {
            const auto size = D2D1::SizeU(toast.backdrop_width, toast.backdrop_height);
            const bool fits = toast_backdrop_ &&
                              toast_backdrop_->GetPixelSize().width == size.width && toast_backdrop_->GetPixelSize().height == size.height;
            if (!fits) {
                toast_backdrop_.Reset();
                toast_backdrop_source_ = nullptr;
                gpu_bitmap::create(target_.Get(), size, D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)),
                                      toast_backdrop_.GetAddressOf());
            }
            if (toast_backdrop_ && toast_backdrop_source_ != toast.backdrop.get() &&
                SUCCEEDED(toast_backdrop_->CopyFromMemory(nullptr, toast.backdrop->data(), toast.backdrop_width * 4)))
                toast_backdrop_source_ = toast.backdrop.get();
            ComPtr<ID2D1BitmapBrush> glass;
            if (toast_backdrop_ && toast_backdrop_source_ == toast.backdrop.get() &&
                SUCCEEDED(target_->CreateBitmapBrush(toast_backdrop_.Get(),
                    D2D1::BitmapBrushProperties(D2D1_EXTEND_MODE_CLAMP, D2D1_EXTEND_MODE_CLAMP, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR),
                    D2D1::BrushProperties(alpha), glass.GetAddressOf()))) {
                // Copy pixels → window pixels → DIPs (the target's transform scales DIPs to pixels).
                const float scale = std::max(0.01f, toast.scale);
                const float sx = (toast.backdrop_right - toast.backdrop_left) / toast.backdrop_width / scale;
                const float sy = (toast.backdrop_bottom - toast.backdrop_top) / toast.backdrop_height / scale;
                glass->SetTransform(D2D1::Matrix3x2F::Scale(sx, sy) *
                                    D2D1::Matrix3x2F::Translation(toast.backdrop_left / scale, toast.backdrop_top / scale));
                target_->FillRoundedRectangle(shape, glass.Get());
                frosted = true;
            }
        }
        brush(D2D1::ColorF(0.07f, 0.075f, 0.09f, (frosted ? 0.5f : 0.9f) * alpha));
        target_->FillRoundedRectangle(shape, solid_.Get());
        {
            const auto sheen_top = toast.rare ? D2D1::ColorF(0.98f, 0.82f, 0.36f, 0.14f * alpha) : D2D1::ColorF(1, 1, 1, 0.07f * alpha);
            const D2D1_GRADIENT_STOP stops[] = {{0.0f, sheen_top}, {1.0f, D2D1::ColorF(1, 1, 1, 0.0f)}};
            ComPtr<ID2D1GradientStopCollection> collection;
            ComPtr<ID2D1LinearGradientBrush> sheen;
            if (SUCCEEDED(createStops(stops, 2, collection.GetAddressOf())) &&
                SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, card.top),
                                                            D2D1::Point2F(0, card.top + card_height * 0.5f)), collection.Get(), sheen.GetAddressOf())))
                target_->FillRoundedRectangle(shape, sheen.Get());
        }
        const auto light = [&](float strength) { return toast.rare ? D2D1::ColorF(1, 0.87f, 0.5f, strength * alpha) : D2D1::ColorF(1, 1, 1, strength * alpha); };
        // A slanted band of light crosses the glass.
        if (pose.sweep >= 0) {
            const float middle = left - 90 + (right - left + 180) * pose.sweep, fade = std::min(1.0f, std::min(pose.sweep, 1 - pose.sweep) * 5);
            const D2D1_GRADIENT_STOP stops[] = {{0.0f, light(0)}, {0.5f, light((toast.rare ? 0.34f : 0.2f) * fade)}, {1.0f, light(0)}};
            ComPtr<ID2D1GradientStopCollection> collection;
            ComPtr<ID2D1LinearGradientBrush> band;
            if (SUCCEEDED(createStops(stops, 3, collection.GetAddressOf())) &&
                SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(middle - 62, top + 30), D2D1::Point2F(middle + 62, top + 66)),
                                                             collection.Get(), band.GetAddressOf())))
                target_->FillRoundedRectangle(shape, band.Get());
        }
        brush(toast.rare ? palette::gold(0.62f * alpha) : D2D1::ColorF(1, 1, 1, 0.14f * alpha));
        target_->DrawRoundedRectangle(corners::rect(D2D1::RectF(left + 0.5f, top + 0.5f, right - 0.5f, bottom - 0.5f), radius - 0.5f, radius - 0.5f),
                                      solid_.Get(), (toast.rare ? 1.5f : 1.0f) / std::max(1.0f, toast.scale));
        const auto tile = iconBox({left, top, right, bottom}, pose);
        const auto picture = D2D1::RectF(tile.left, tile.top, tile.right, tile.bottom);
        const auto centre = D2D1::Point2F((picture.left + picture.right) / 2, (picture.top + picture.bottom) / 2);
        // A ring of light leaves the picture as it lands.
        if (pose.ring >= 0) {
            const float out = 4 + 24 * easeOut(pose.ring), fade = 1 - pose.ring;
            brush(light(0.6f * fade * fade));
            target_->DrawRoundedRectangle(corners::rect(D2D1::RectF(picture.left - out, picture.top - out, picture.right + out, picture.bottom + out),
                                                        icon_radius + out, icon_radius + out), solid_.Get(), 0.8f + 2.4f * fade);
        }
        if (toast_icon_) {
            // Whole, in its own shape: some stores' pictures are not square.
            const auto pixels = toast_icon_->GetPixelSize();
            const float wide = static_cast<float>(std::max(1u, pixels.width)), tall = static_cast<float>(std::max(1u, pixels.height)), fit = std::min(1 / wide, 1 / tall);
            const float half_w = (picture.right - picture.left) / 2 * wide * fit, half_h = (picture.bottom - picture.top) / 2 * tall * fit;
            const auto box = D2D1::RectF(centre.x - half_w, centre.y - half_h, centre.x + half_w, centre.y + half_h);
            ComPtr<ID2D1BitmapBrush> image;
            if (SUCCEEDED(target_->CreateBitmapBrush(toast_icon_.Get(), D2D1::BitmapBrushProperties(D2D1_EXTEND_MODE_CLAMP, D2D1_EXTEND_MODE_CLAMP, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR),
                                                     D2D1::BrushProperties(alpha), image.GetAddressOf()))) {
                const auto natural = toast_icon_->GetSize();
                image->SetTransform(D2D1::Matrix3x2F::Scale((box.right - box.left) / std::max(1.0f, natural.width), (box.bottom - box.top) / std::max(1.0f, natural.height)) *
                                    D2D1::Matrix3x2F::Translation(box.left, box.top));
                target_->FillRoundedRectangle(corners::rect(box, icon_radius, icon_radius), image.Get());
            }
            brush(toast.rare ? palette::gold(0.9f * alpha) : D2D1::ColorF(1, 1, 1, 0.12f * alpha));
            target_->DrawRoundedRectangle(corners::rect(box, icon_radius, icon_radius), solid_.Get(), toast.rare ? 2.0f : 1.0f);
        } else {
            brush(toast.rare ? palette::gold(0.2f * alpha) : D2D1::ColorF(1, 1, 1, 0.1f * alpha));
            target_->FillRoundedRectangle(corners::rect(picture, icon_radius, icon_radius), solid_.Get());
            D2D1_MATRIX_3X2_F base{}; target_->GetTransform(&base);
            const float size = 1.9f * (picture.right - picture.left) / icon;
            target_->SetTransform(D2D1::Matrix3x2F::Scale(size, size, centre) * base);
            if (toast.call) desktopBrand("app:discord", centre.x, centre.y, 20, gray(0.98f, alpha));
            else drawTrophy(centre.x, centre.y, alpha);
            target_->SetTransform(base);
        }
        if (pose.spark >= 0)
            for (int i = 0; i < spark_count; ++i) {
                const auto spark = sparkAt(i, pose.spark);
                if (spark.alpha <= 0.01f) continue;
                const auto at = D2D1::Point2F(centre.x + spark.x, centre.y + spark.y);
                brush(D2D1::ColorF(1, 0.9f, 0.6f, spark.alpha * alpha));
                target_->FillEllipse(D2D1::Ellipse(at, spark.size, spark.size * 0.24f), solid_.Get());
                target_->FillEllipse(D2D1::Ellipse(at, spark.size * 0.24f, spark.size), solid_.Get());
            }
        // The words come one line after another, each from a little to the right; an opening card uncovers them.
        if (pose.words > 0) {
            const float text_left = left + icon_pad + icon + 16, text_width = left + card_width - 20 - text_left, middle = top + card_height / 2;
            const bool described = !toast.description.empty();
            target_->PushAxisAlignedClip(D2D1::RectF(left, top, right - 8, bottom), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            const auto line = [&](int index, const std::wstring& words, float y, float width, IDWriteTextFormat* font, D2D1_COLOR_F ink) {
                const float come = pose.line(index);
                ink.a *= come * alpha;
                textLine(words, text_left + 10 * (1 - easeOut(come)), y, width, font, ink);
            };
            const float note = toast.note.empty() ? 0 : std::min(140.0f, textAdvance(toast.note, friend_status_font_.Get()) + 2);
            line(0, toast.heading, middle + (described ? line_heading : -13), text_width - (note > 0 ? note + 12 : 0), friend_section_font_.Get(), toast.rare ? D2D1::ColorF(0.98f, 0.84f, 0.42f) : uiAccent());
            if (note > 0) textLine(toast.note, text_left + text_width - note, middle + (described ? line_heading : -13), note, friend_status_font_.Get(), gray(0.68f, pose.line(0) * alpha), DWRITE_TEXT_ALIGNMENT_TRAILING);
            line(1, toast.name, middle + (described ? line_name : 11), text_width, friend_name_font_.Get(), gray(0.98f));
            if (described) line(2, toast.description, middle + line_description, text_width, friend_status_font_.Get(), gray(0.72f));
            target_->PopAxisAlignedClip();
        }
        const auto result = target_->EndDraw();
        if (SUCCEEDED(result)) painted = layered_surface_.present(hwnd_);
        else { toast_icon_.Reset(); toast_backdrop_.Reset(); toast_backdrop_source_ = nullptr; toast_icon_target_ = nullptr; discardTarget(); }
    }
    EndPaint(hwnd_, &ps);
    return painted;
}
