#include "renderer.hpp"

bool Renderer::paintOverlay(const ViewContext& context) {
    PAINTSTRUCT ps{}; BeginPaint(hwnd_, &ps);
    bool painted = false;
    if (createTarget()) {
        updateViewport();
        context_ = &context;
        uploadDecoded();
        target_->BeginDraw();
        target_->SetTransform(D2D1::Matrix3x2F::Scale(viewport_.scale, viewport_.scale));
        target_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        target_->Clear(D2D1::ColorF(0, 0, 0, 0));
        // A faint scrim also makes the interactive surface hit-testable.
        brush(D2D1::ColorF(0, 0, 0, 0.16f * context.guide_opacity));
        target_->FillRectangle(D2D1::RectF(0, 0, viewport_.width, viewport_.height), solid_.Get());
        drawQuickPanel();
        drawGameSwitcher();
        drawDevicePopup();
        drawFriends();
        drawHints();
        drawExitPrompt();
        drawNotification();
        const auto result = target_->EndDraw();
        context_ = nullptr;
        if (SUCCEEDED(result)) {
#ifdef _WIN32
            if (composition_) {
                if (SUCCEEDED(swap_.present(true))) painted = true;
                else discardTarget();
            } else
#endif
                painted = layered_surface_.present(hwnd_);
        } else discardTarget();
    }
    EndPaint(hwnd_, &ps);
#ifdef _WIN32
#ifdef LAUNCHME_UI_TEST
    if (composition_ && refuse_composition_for_test) painted = false;
#endif
    // A refused frame is drawn again on a new device; after a few in a row the launcher takes a plain window (compositionFailed).
    if (composition_) {
        composition_refused_ = painted ? 0 : composition_refused_ + 1;
        if (!painted && !compositionFailed()) InvalidateRect(hwnd_, nullptr, FALSE);
    }
#endif
    return painted;
}

#ifdef LAUNCHME_UI_TEST
int Renderer::overlayAlphaForTest(int x, int y) const {
#ifndef _WIN32 // The layered window's bitmap is Windows' own.
    (void)x; (void)y;
    return -1;
#else
    if (composition_) return swap_.readAlpha(x, y);
    DIBSECTION bitmap{};
    if (!layered_surface_.dc() || GetObjectW(GetCurrentObject(layered_surface_.dc(), OBJ_BITMAP), sizeof(bitmap), &bitmap) != sizeof(bitmap) ||
        !bitmap.dsBm.bmBits || x < 0 || y < 0 || x >= bitmap.dsBm.bmWidth || y >= bitmap.dsBm.bmHeight) return -1;
    return static_cast<const uint8_t*>(bitmap.dsBm.bmBits)[y * bitmap.dsBm.bmWidthBytes + x * 4 + 3];
#endif
}
#endif
