// Szczegóły w oknie (Interfejs → Szczegóły gry): the details page as a card over the home, which stays behind it,
// blurred. The page itself is drawDetails() on a smaller canvas (details_modal::Layout).
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "details_modal.hpp"

#include <utility>

using namespace render_detail;
using Microsoft::WRL::ComPtr;

void Renderer::keepScene() {
    if (!std::exchange(keep_scene_armed_, false)) return;
    const auto pixels = target_->GetPixelSize();
    if (!pixels.width || !pixels.height) return;
    if (!kept_scene_ || kept_scene_->GetPixelSize().width != pixels.width || kept_scene_->GetPixelSize().height != pixels.height) {
        kept_scene_.Reset();
        if (FAILED(target_->CreateBitmap(pixels, D2D1::BitmapProperties(target_->GetPixelFormat(), 96, 96), kept_scene_.GetAddressOf()))) return;
    }
    if (FAILED(kept_scene_->CopyFromRenderTarget(nullptr, target_.Get(), nullptr))) kept_scene_.Reset();
}

void Renderer::drawDetailsModal() {
    const details_modal::Layout layout{viewport_.width, viewport_.height};
    const auto card = box(layout.card());
    const float progress = smoothFade(context_->details_modal_progress);
#ifdef LAUNCHME_UI_TEST
    if (auto* scene = placeImage(240, context_->scene_for_test)) fillImage(*scene, D2D1::RectF(0, 0, viewport_.width, viewport_.height), 0, 1);
    else
#endif
    if (kept_scene_) target_->DrawBitmap(kept_scene_.Get(), D2D1::RectF(0, 0, viewport_.width, viewport_.height), 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    else drawWallpaperBackdrop(1); // Opened from outside a screen.
    ComPtr<ID2D1RectangleGeometry> all;
    if (SUCCEEDED(factory_->CreateRectangleGeometry(D2D1::RectF(0, 0, viewport_.width, viewport_.height), all.GetAddressOf())) && frostCapture(all.Get(), 10)) frostDraw(all.Get(), 1);
    brush(D2D1::ColorF(0.008f, 0.01f, 0.014f, 0.34f));
    target_->FillRectangle(D2D1::RectF(0, 0, viewport_.width, viewport_.height), solid_.Get());
    constexpr float radius = 28;
    softShadow(card, radius, 50, 26, 0.7f * progress);
    ComPtr<ID2D1RoundedRectangleGeometry> shape;
    if (FAILED(factory_->CreateRoundedRectangleGeometry(corners::rect(card, radius, radius), shape.GetAddressOf()))) return;
    target_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), shape.Get(), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), progress), nullptr);
    const bool layered = std::exchange(layered_, true); // Its glass cannot copy what lies in a layer.
    const auto saved = viewport_;
    const auto offset = canvas_offset_;
    viewport_.width = layout.canvasWidth(); viewport_.height = layout.canvasHeight(); viewport_.scale = saved.scale * layout.scale();
    canvas_offset_ = D2D1::Matrix3x2F::Translation(card.left * saved.scale, card.top * saved.scale);
    D2D1_MATRIX_3X2_F base{};
    target_->GetTransform(&base);
    target_->SetTransform(canvasBase());
    brush(shown(D2D1::ColorF(0.022f, 0.024f, 0.030f))); // The page paints its picture over a dark ground, not over the home.
    target_->FillRectangle(D2D1::RectF(0, 0, viewport_.width, viewport_.height), solid_.Get());
    drawDetails();
    target_->SetTransform(base);
    canvas_offset_ = offset;
    viewport_ = saved;
    layered_ = layered;
    target_->PopLayer();
    glassRim(shape.Get(), 0.9f * progress);
}
