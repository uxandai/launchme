// The stores' install dialog: the installer's card shared with Recompy (install_card.hpp, recomps_renderer.cpp).
#include "install_card.hpp"
#include "renderer.hpp"
#include <cmath>

void Renderer::drawInstallDisc(float cx, float cy, float radius, float opacity, bool moving) {
    const OwnColours own(*this);
    brush(D2D1::ColorF(0.015f, 0.02f, 0.03f, opacity * 0.84f));
    target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), radius + 5, radius + 5), solid_.Get());
    brush(D2D1::ColorF(0.82f, 0.87f, 0.91f, opacity));
    target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), radius, radius), solid_.Get());
    const float angle = moving ? elapsed_ * 3.4f : 0.5f;
    for (int spoke = 0; spoke < 2; ++spoke) {
        const float a = angle + spoke * 3.14159265f;
        line(cx + std::cos(a) * radius * 0.36f, cy + std::sin(a) * radius * 0.36f,
             cx + std::cos(a) * radius * 0.86f, cy + std::sin(a) * radius * 0.86f,
             D2D1::ColorF(0.35f, 0.66f, 0.76f, opacity), radius * 0.22f);
    }
    brush(D2D1::ColorF(0.05f, 0.07f, 0.09f, opacity));
    target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), radius * 0.25f, radius * 0.25f), solid_.Get());
}
void Renderer::drawGogInstall() {
    if (!context_->gog_install || !context_->gog_install->open) return;
    const auto card = install_card::of(*context_->gog_install);
    drawInstallCard(card, {viewport_.width, viewport_.height}, modalEntrance(9, 0.17f), install_motion_, install_art_.loaded() ? &install_art_ : nullptr);
}

void Renderer::setInstallArt(const ImageBytes& pixels) {
    if (!pixels || pixels->empty()) { install_art_ = {}; return; }
    if (install_art_.same(pixels)) return;
    install_art_ = {};
    install_art_.short_edge = 640;
    install_art_.pixels = pixels;
    createBitmap(install_art_);
}
