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
    // Another cover came: it takes the place of the first while the disc shows its data side.
    if (install_next_.bitmap && (install_motion_.side < 0 || recomps_ui::dataShown(install_motion_.side))) { install_art_ = std::move(install_next_); install_next_ = {}; }
    drawInstallCard(card, {viewport_.width, viewport_.height}, modalEntrance(9, 0.17f), install_motion_, install_art_.loaded() ? &install_art_ : nullptr, install_scan_.loaded() ? &install_scan_ : nullptr);
}

void Renderer::setInstallArt(const std::string& key, const ImageBytes& pixels, const ImageBytes& scan) {
    if (key != install_art_key_) { install_art_ = {}; install_next_ = {}; install_scan_ = {}; install_art_key_ = key; }
    const auto put = [&](Cover& image, const ImageBytes& bytes) {
        if (!bytes || bytes->empty() || image.same(bytes)) return;
        image = {};
        image.short_edge = 640;
        image.pixels = bytes;
        createBitmap(image);
    };
    if (install_art_.same(pixels)) install_next_ = {};
    else put(install_art_.bitmap ? install_next_ : install_art_, pixels);
    put(install_scan_, scan);
}
