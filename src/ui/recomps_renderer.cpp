// Recompy's own screen (recomps_view.hpp): a port's page over its key art, and the installer's card
// with the disc or cartridge the player puts in, spinning in its ring while the game installs.
#include "recomps_view.hpp"
#include "desktop_theme.hpp"
#include "desktop_view.hpp"
#include "palette.hpp"
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "ui_motion.hpp"
#include <d2d1helper.h>
#include <cmath>

using render_detail::box;
using render_detail::smoothFade;
using namespace recomps_ui;

namespace {
constexpr float pi = 3.14159265f;
D2D1_COLOR_F rgba(float r, float g, float b, float a) { return D2D1::ColorF(r, g, b, std::clamp(a, 0.0f, 1.0f)); }
D2D1_COLOR_F toned(uint32_t rgb, float light, float alpha) {
    const D2D1_COLOR_F c = D2D1::ColorF(rgb);
    return light >= 1 ? rgba(c.r + (1 - c.r) * (light - 1), c.g + (1 - c.g) * (light - 1), c.b + (1 - c.b) * (light - 1), alpha) : rgba(c.r * light, c.g * light, c.b * light, alpha);
}
const D2D1_COLOR_F good_ink = palette::good();
}

void Renderer::setRecompImage(size_t index, ImageBytes pixels) {
    if (index >= recomp_images_.size() || !pixels || pixels->empty()) return;
    auto& image = recomp_images_[index];
    if (image.pixels == pixels) return;
    image = {};
    image.short_edge = index == 0 ? 640 : index == 1 ? 1080 : 360; // Cover, key art, logo.
    image.pixels = std::move(pixels);
    createBitmap(image);
}

// The light on a disc that leans so far: two small pictures, stretched over it. In steps, so that a hand at rest
// makes none and a moving one no more than it shows.
void Renderer::bakeDiscLight(float lean_x, float lean_y) {
    constexpr float steps = 48;
    const int x = static_cast<int>(std::lround(lean_x * steps)), y = static_cast<int>(std::lround(lean_y * steps));
    if (disc_bare_ && disc_gloss_ && x == disc_light_x_ && y == disc_light_y_) return;
    disc_light::bake(disc_sheet_, disc_light_side, static_cast<float>(x) / steps, static_cast<float>(y) / steps);
    const auto upload = [&](Microsoft::WRL::ComPtr<ID2D1Bitmap>& bitmap, Microsoft::WRL::ComPtr<ID2D1BitmapBrush>& paint, const std::vector<uint8_t>& pixels) {
        constexpr UINT32 side = disc_light_side;
        if (bitmap) { bitmap->CopyFromMemory(nullptr, pixels.data(), side * 4); return; }
        if (SUCCEEDED(gpu_bitmap::create(target_.Get(), D2D1::SizeU(side, side), pixels.data(), side * 4,
                D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), bitmap.GetAddressOf())))
            target_->CreateBitmapBrush(bitmap.Get(), D2D1::BitmapBrushProperties(D2D1_EXTEND_MODE_CLAMP, D2D1_EXTEND_MODE_CLAMP, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR), paint.GetAddressOf());
    };
    upload(disc_bare_, disc_bare_brush_, disc_sheet_.bare);
    upload(disc_gloss_, disc_gloss_brush_, disc_sheet_.gloss);
    disc_light_x_ = x; disc_light_y_ = y;
}

// The disc: printed with the game's cover once its file is there, bare and iridescent before. `turn` in radians.
void Renderer::drawRecompDisc(float cx, float cy, float radius, float turn, float printed, float lean_x, float lean_y, Cover* art) {
    const OwnColours own(*this);
    const auto ring = [&](float r, D2D1_COLOR_F ink, float width) {
        brush(ink); target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), solid_.Get(), width);
    };
    const auto fill = [&](float r, D2D1_COLOR_F ink) { brush(ink); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), solid_.Get()); };
    const float shade_x = cx - lean_x * radius * 0.05f, shade_y = cy - lean_y * radius * 0.05f; // Away from the raised edge.
    softShadow(D2D1::RectF(shade_x - radius, shade_y - radius, shade_x + radius, shade_y + radius), radius, 26, 18, 0.55f);
    // The polycarbonate's edge, at the side that leans to the eye.
    brush(rgba(0.52f, 0.56f, 0.62f, 1));
    target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx - lean_x * radius * 0.018f, cy - lean_y * radius * 0.018f + radius * 0.006f), radius, radius), solid_.Get());
    bakeDiscLight(lean_x, lean_y);
    const auto over = [&](ID2D1BitmapBrush* paint, float r, float opacity) {
        if (!paint) return;
        const float scale = 2 * radius / static_cast<float>(disc_light_side);
        paint->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale) * D2D1::Matrix3x2F::Translation(cx - radius, cy - radius));
        paint->SetOpacity(opacity);
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), paint);
    };
    fill(radius, rgba(0.77f, 0.79f, 0.83f, 1));
    over(disc_bare_brush_.Get(), radius, 1);
    for (int i = 0; i < 4; ++i) ring(radius * (0.50f + 0.13f * static_cast<float>(i)), rgba(1, 1, 1, 0.05f), 1);
    if (printed > 0.004f && art && art->bitmap) {
        D2D1_MATRIX_3X2_F base{}; target_->GetTransform(&base);
        target_->SetTransform(D2D1::Matrix3x2F::Rotation(turn * 180.0f / pi, D2D1::Point2F(cx, cy)) * base);
        const float r = radius * 0.965f;
        printed *= reveal(*art); // Just come: it fades in over the bare disc.
        fillImage(*art, D2D1::RectF(cx - r, cy - r, cx + r, cy + r), r, printed);
        target_->SetTransform(base);
        over(disc_gloss_brush_.Get(), r, printed); // Lacquer over the print: the same light, fainter.
    }
    ring(radius - 1, rgba(1, 1, 1, 0.55f), 1.6f);
    // The hub: clear plastic, the clamping ring and the hole; the code pressed round it turns with the disc.
    fill(radius * 0.30f, rgba(0.70f, 0.73f, 0.78f, 0.96f));
    over(disc_gloss_brush_.Get(), radius * 0.30f, 1);
    ring(radius * 0.30f, rgba(1, 1, 1, 0.65f), 1.4f);
    for (int i = 0; i < 30; ++i) {
        if (i % 7 == 3 || i > 21) continue; // Digits with a gap: enough to see it turn.
        const float a = turn + static_cast<float>(i) * 0.115f, c = std::cos(a), s = std::sin(a);
        line(cx + c * radius * 0.252f, cy + s * radius * 0.252f, cx + c * radius * 0.272f, cy + s * radius * 0.272f, rgba(0.25f, 0.28f, 0.33f, 0.55f), std::max(1.0f, radius * 0.008f));
    }
    ring(radius * 0.225f, rgba(0.30f, 0.33f, 0.38f, 0.60f), 1.4f);
    fill(radius * 0.155f, rgba(0.86f, 0.88f, 0.92f, 0.55f));
    fill(radius * 0.105f, rgba(0.045f, 0.05f, 0.06f, 1));
    ring(radius * 0.105f, rgba(1, 1, 1, 0.45f), 1.2f);
}

void Renderer::drawRecompBox(float cx, float cy, float size, uint32_t tone, Cover* art) {
    const OwnColours own(*this);
    const float w = size * 1.24f, h = w * 1.5f, radius = 10;
    const auto box_rect = D2D1::RectF(cx - w * 0.5f, cy - h * 0.5f, cx + w * 0.5f, cy + h * 0.5f);
    softShadow(box_rect, radius, 26, 18, 0.55f);
    brush(toned(tone, 0.8f, 1)); target_->FillRoundedRectangle(D2D1::RoundedRect(box_rect, radius, radius), solid_.Get());
    if (art && art->bitmap) fillImage(*art, box_rect, radius, 1);
    brush(rgba(1, 1, 1, 0.22f)); target_->DrawRoundedRectangle(D2D1::RoundedRect(box_rect, radius, radius), solid_.Get(), 1);
}

// The disc turning over: seen from the side it is a thin edge, then its other face. `scan`: the real disc's print, else the cover's.
void Renderer::drawTurningDisc(float cx, float cy, float radius, const Motion& motion, Cover* art, Cover* scan) {
    const float angle = discAngle(motion.side), across = std::cos(angle), wide = std::abs(across);
    const float lean_x = std::clamp(motion.lean_x + std::sin(angle) * (across < 0 ? -0.9f : 0.9f), -1.0f, 1.0f); // The light runs over it as it turns.
    D2D1_MATRIX_3X2_F base{}; target_->GetTransform(&base);
    if (wide < 0.05f) { // On edge.
        const OwnColours own(*this);
        const auto edge = D2D1::RectF(cx - radius * 0.02f, cy - radius, cx + radius * 0.02f, cy + radius);
        brush(rgba(0.72f, 0.76f, 0.82f, 1)); target_->FillRoundedRectangle(D2D1::RoundedRect(edge, radius * 0.02f, radius * 0.02f), solid_.Get());
        return;
    }
    target_->SetTransform(D2D1::Matrix3x2F::Scale(wide, 1, D2D1::Point2F(cx, cy)) * base);
    if (across > 0) drawRecompDisc(cx, cy, radius, motion.turn, 0, lean_x, motion.lean_y, nullptr);
    else drawRecompDisc(cx, cy, radius, motion.turn, 1, lean_x, motion.lean_y, scan && scan->bitmap ? scan : art);
    target_->SetTransform(base);
}

// The disc, cartridge or box in its ring: a pool of the console's colour behind it, a dashed ring while it
// waits for the player's file, a ring that fills while the game installs, a whole one when it is done.
void Renderer::drawInstallMedal(const Medal& medal, float cx, float cy, float radius, Motion& motion, Cover* art, float alpha, Cover* scan) {
    const auto now = std::chrono::steady_clock::now();
    const float dt = std::clamp(std::chrono::duration<float>(now - motion.at).count(), 0.0f, 0.05f);
    motion.at = now;
    const float share = medal.done ? 1.0f : std::clamp(medal.progress, 0.0f, 1.0f);
    const auto glide = [&](float& value, float target, float speed) {
#ifdef LAUNCHME_UI_TEST
        value = target; (void)speed; // Pictures show where it settles.
#else
        value += (target - value) * ui_motion::share(dt, speed);
        if (std::abs(target - value) < 0.002f) value = target; else ui_animating_ = true;
#endif
    };
    if (motion.id != medal.id) { // Another game: what it already has is there at once, only news move.
        const auto at = motion.at;
        motion = {medal.id, at, medal.present ? 1.0f : 0.0f, medal.printed ? 1.0f : 0.0f, 0, 0, share};
    }
    glide(motion.present, medal.present ? 1.0f : 0.0f, 6);
    glide(motion.printed, medal.printed ? 1.0f : 0.0f, 5);
    glide(motion.spin, medal.running ? 1.0f : 0.0f, 1.6f);
    glide(motion.share, share, 4);
    // It leans towards the pointer, the more the nearer to its rim; past the ring it settles back.
    float to_x = 0, to_y = 0;
    medal_spot_ = {frame_seq_, cx, cy, radius * 1.7f};
    if (context_->pointer) {
        const float dx = (context_->pointer->first - cx) / radius, dy = (context_->pointer->second - cy) / radius, distance = std::hypot(dx, dy);
        const float pull = smoothFade((1.7f - distance) / 0.6f) / std::max(1.0f, distance);
        to_x = dx * pull; to_y = dy * pull;
    }
    glide(motion.lean_x, to_x, 7);
    glide(motion.lean_y, to_y, 7);
    motion.turn = std::fmod(motion.turn + dt * 5.2f * motion.spin, 2 * pi);
    if (medal.running) ui_animating_ = true;
    // Under way it shows both sides by turns; at a halt it finishes the turn it is in, and done it rests on its print.
    const bool print = (scan && scan->bitmap) || (art && art->bitmap);
    if (scan && scan->bitmap && !motion.scanned) motion.scanned = !(art && art->bitmap) || motion.side < 0 || dataShown(motion.side);
    if (!motion.scanned) scan = nullptr;
    if (medal.medium != Medium::disc || !medal.present || !print) { motion.side = -1; motion.bare = medal.running; }
    else if (motion.side < 0) { if (medal.running) motion.side = motion.bare ? side_rest - 0.4f : side_rest + side_turn; } // Its print is what was there before; one that has just come is turned over to.
    else if (medal.running || !sideResting(motion.side) || (medal.done && !sidePrinted(motion.side))) {
        motion.side = std::fmod(motion.side + dt, side_cycle);
        ui_animating_ = true;
    }
#ifdef LAUNCHME_UI_TEST
    if (disc_side_for_test_ && motion.side >= 0) motion.side = *disc_side_for_test_;
#endif

    const D2D1_GRADIENT_STOP stops_data[]{{0, toned(medal.tone, 1.25f, 0.42f * alpha)}, {0.55f, toned(medal.tone, 1, 0.14f * alpha)}, {1, toned(medal.tone, 1, 0)}};
    Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> stops;
    Microsoft::WRL::ComPtr<ID2D1RadialGradientBrush> pool;
    const float reach = radius * 1.75f;
    if (SUCCEEDED(createStops(stops_data, 3, stops.GetAddressOf())) &&
        SUCCEEDED(target_->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties(D2D1::Point2F(cx, cy), D2D1::Point2F(0, 0), reach, reach), stops.Get(), pool.GetAddressOf())))
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), reach, reach), pool.Get());

    const float inner = radius * 0.86f, inside = radius * 0.60f; // A disc's radius, a cartridge's size inside the ring.
    const float vacant = (1 - motion.present) * alpha;
    // A thing seen at an angle is narrower along its lean. Faint, it is still one thing: its parts do not show through.
    const auto object = [&](float scale, float opacity, const auto& paint) {
        if (opacity <= 0.004f) return;
        D2D1_MATRIX_3X2_F base{}; target_->GetTransform(&base);
        const float lean = std::min(1.0f, std::hypot(motion.lean_x, motion.lean_y)), angle = lean > 0.001f ? std::atan2(motion.lean_y, motion.lean_x) * 180 / pi : 0.0f;
        const auto centre = D2D1::Point2F(cx, cy);
        target_->SetTransform(D2D1::Matrix3x2F::Rotation(-angle, centre) * D2D1::Matrix3x2F::Scale(scale * (1 - 0.075f * lean), scale, centre) * D2D1::Matrix3x2F::Rotation(angle, centre) * base);
        const bool faint = opacity < 0.996f;
        if (faint) target_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), opacity), nullptr);
        paint();
        if (faint) target_->PopLayer();
        target_->SetTransform(base);
    };
    if (vacant > 0.01f) {
        ui_animating_ = true;
        constexpr int dashes = 40;
        for (int i = 0; i < dashes; ++i) {
            const float a = 2 * pi * static_cast<float>(i) / dashes + elapsed_ * 0.22f, b = a + pi / dashes;
            line(cx + std::cos(a) * radius, cy + std::sin(a) * radius, cx + std::cos(b) * radius, cy + std::sin(b) * radius, uiAccent(0.85f * vacant), 3);
        }
        object(1, 0.26f * vacant, [&] {
            if (medal.medium == Medium::cartridge) drawInstallMedium(cx, cy, inside, medal.shape, medal.tone, 0, motion.lean_x, motion.lean_y, nullptr);
            else drawRecompDisc(cx, cy, inner, motion.turn, 0, motion.lean_x, motion.lean_y, nullptr);
        });
        desktopGlyph(desktop_ui::glyph::download, cx, cy - 30 + std::sin(elapsed_ * 2.4f) * 5, 34, rgba(1, 1, 1, 0.92f * vacant));
        paragraph(medal.invitation, cx - radius * 0.72f, cy + 14, radius * 1.44f, action_font_.Get(), rgba(1, 1, 1, 0.94f * vacant), 2);
    }
    if (motion.present <= 0.01f) return;
    const float shown = motion.present * alpha, grow = 0.90f + 0.10f * motion.present;
    const float breath = medal.medium == Medium::disc ? 1.0f : 1 + 0.018f * motion.spin * std::sin(elapsed_ * 2.6f); // No disc to spin: it breathes while the work goes on.
    object(grow * breath, shown, [&] {
        if (medal.medium == Medium::disc && motion.side >= 0) drawTurningDisc(cx, cy, inner, motion, art, scan);
        else if (medal.medium == Medium::disc) drawRecompDisc(cx, cy, inner, motion.turn, motion.printed, motion.lean_x, motion.lean_y, scan ? scan : art);
        else if (medal.medium == Medium::cartridge) drawInstallMedium(cx, cy, inside, medal.shape, medal.tone, motion.printed, motion.lean_x, motion.lean_y, art);
        else drawRecompBox(cx, cy, inside, medal.tone, art);
    });
    // Its ring.
    if (!medal.running && !medal.done && !medal.failed) return;
    const float width = std::clamp(radius * 0.045f, 4.0f, 8.0f), track = radius * 0.985f;
    const auto circle = D2D1::Ellipse(D2D1::Point2F(cx, cy), track, track);
    brush(rgba(1, 1, 1, 0.13f * shown)); target_->DrawEllipse(circle, solid_.Get(), width);
    if (medal.failed || medal.done) {
        const auto ink = medal.failed ? palette::dangerStrong(shown) : installInk(art, shown);
        brush(ink); target_->DrawEllipse(circle, solid_.Get(), width);
        return;
    }
    if (medal.progress < 0) { desktopArc(cx, cy, track, elapsed_ * 2.4f, 1.5f, installInk(art, shown), width); return; } // Under way without a share.
    if (motion.share > 0.002f) {
        const float end = -pi * 0.5f + 2 * pi * motion.share;
        desktopArc(cx, cy, track, -pi * 0.5f, 2 * pi * motion.share, installInk(art, shown), width);
        brush(rgba(1, 1, 1, (0.65f + 0.35f * std::sin(elapsed_ * 4)) * shown));
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx + std::cos(end) * track, cy + std::sin(end) * track), width * 0.62f, width * 0.62f), solid_.Get());
    }
}

// The colour an installation is drawn in: its cover's, light enough to read on the card; without a cover the interface's.
D2D1_COLOR_F Renderer::installInk(const Cover* art, float alpha) const {
    if (!art || !art->bitmap) return uiAccent(alpha);
    auto c = art->accent;
    for (int i = 0; i < 12 && scheme::luminance(c) < 0.30f; ++i) { c.r += (1 - c.r) * 0.12f; c.g += (1 - c.g) * 0.12f; c.b += (1 - c.b) * 0.12f; }
    c.a = alpha;
    return c;
}

// An installation's steps in one line of pills: the running one is open and is itself the progress bar, those done
// are closed on a check, those to come on their icon. `share`: 0…1, below 0 the step does not say how far it is.
void Renderer::drawInstallSteps(const std::vector<Step>& steps, D2D1_RECT_F area, float share, D2D1_COLOR_F ink, uint64_t key, float alpha) {
    if (steps.empty()) return;
    const float height = area.bottom - area.top, gap = height * 0.19f, cy = (area.top + area.bottom) * 0.5f, icon = height * 0.40f;
    const float room = std::max(0.0f, area.right - area.left - height * static_cast<float>(steps.size()) - gap * static_cast<float>(steps.size() - 1));
    auto* font = height > 56 ? menu_font_.Get() : height > 38 ? settings_body_font_.Get() : desktop_label_font_.Get();
    const auto on_ink = palette::gray(darkInkOnColor(ink) ? 0.05f : 0.97f, alpha);
    float x = area.left;
    for (size_t i = 0; i < steps.size(); ++i) {
        const auto& step = steps[i];
        const float open = smoothHover(key + 2 * i, step.state == 1), done = smoothHover(key + 2 * i + 1, step.state == 2);
        const auto r = D2D1::RectF(x, area.top, x + height + room * open, area.bottom);
        x = r.right + gap;
        brush(palette::gray(1, (0.06f + 0.04f * open) * alpha)); target_->FillRoundedRectangle(pill(r), solid_.Get());
        if (done > 0.004f) { brush(rgba(ink.r, ink.g, ink.b, 0.20f * done * alpha)); target_->FillRoundedRectangle(pill(r), solid_.Get()); }
        const auto label = [&](D2D1_COLOR_F colour) {
            desktopGlyph(step.glyph ? step.glyph : desktop_ui::glyph::download, r.left + height * 0.5f, cy, icon, rgba(colour.r, colour.g, colour.b, colour.a * (1 - done)));
            if (open > 0.5f) textLine(step.label, r.left + height * 0.94f, cy, std::max(1.0f, r.right - r.left - height * 1.3f), font, rgba(colour.r, colour.g, colour.b, colour.a * (open * 2 - 1)));
        };
        const float filled = open < 0.004f ? r.left : r.left + (r.right - r.left) * std::clamp(share, 0.0f, 1.0f);
        if (filled < r.right) {
            target_->PushAxisAlignedClip(D2D1::RectF(filled, r.top, r.right, r.bottom), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            if (share < 0 && open > 0.004f) { // Under way, how far is not known: it breathes.
                brush(rgba(ink.r, ink.g, ink.b, (0.26f + 0.10f * std::sin(elapsed_ * 3)) * open * alpha)); target_->FillRoundedRectangle(pill(r), solid_.Get());
                ui_animating_ = true;
            }
            label(palette::text((0.42f + 0.58f * open) * alpha));
            target_->PopAxisAlignedClip();
        }
        if (filled > r.left) {
            target_->PushAxisAlignedClip(D2D1::RectF(r.left, r.top, filled, r.bottom), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            brush(rgba(ink.r, ink.g, ink.b, open * alpha)); target_->FillRoundedRectangle(pill(r), solid_.Get());
            label(on_ink);
            target_->PopAxisAlignedClip();
        }
        if (done > 0.004f) desktopGlyph(desktop_ui::glyph::check, r.left + height * 0.5f, cy, icon * 0.95f, rgba(ink.r, ink.g, ink.b, done * alpha));
    }
}

// The launcher's own buttons: the window's in desktop mode, Tryb TV's pills else.
void Renderer::drawRecompButtons(const State& ui, const Layout& layout, float alpha) {
    const bool desk = desktopDialogs();
    for (int i = 0; i < static_cast<int>(ui.buttons.size()); ++i) {
        const auto& item = ui.buttons[static_cast<size_t>(i)];
        const auto place = layout.button(ui, i);
        const auto r = box(place);
        const bool focused = ui.focus == i;
        if (desk) {
            const float hover = smoothHover(0x5EC00000u + static_cast<uint32_t>(i), ui.hover == i);
            desktopButton(place, item.primary ? 2 : 1, hover, false, item.enabled, 0, item.danger ? std::wstring{} : item.label);
            if (item.danger) labelLine(item.label, r.left + 6, (r.top + r.bottom) * 0.5f, r.right - r.left - 12, desktop_button_font_.Get(), palette::danger(alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
            if (focused) desktopFocusRing(place, 8);
            continue;
        }
        auto ink = drawButton(r, focused ? 1.0f : 0.0f, alpha, false, ui.hover == i, item.enabled);
        if (item.danger && !focused) ink = palette::danger(alpha);
        fadingLine(item.label, r.left + 16, (r.top + r.bottom) * 0.5f, r.right - r.left - 32, menu_font_.Get(), ink, focused, DWRITE_TEXT_ALIGNMENT_CENTER);
    }
}

void Renderer::drawRecompRows(const State& ui, const Layout& layout, float alpha) {
    const auto list = layout.list(ui);
    const bool desk = desktopDialogs();
    for (int i = ui.first; i < static_cast<int>(ui.rows.size()) && layout.shown(ui, i); ++i) {
        const auto& row = ui.rows[static_cast<size_t>(i)];
        const auto r = box(layout.row(ui, i));
        const float cy = (r.top + r.bottom) * 0.5f;
        if (r.bottom > list.bottom + 1 && i > ui.first) break;
        if (row.heading) { textLine(row.title, r.left + 2, cy + 6, r.right - r.left, category_font_.Get(), palette::text(alpha)); continue; }
        const bool focused = ui.focus == focus_rows + i, hovered = ui.hover == focus_rows + i;
        const float corner = desk ? 8.0f : 16.0f; // As the window's cards, as Tryb TV's rows.
        const auto shape = corners::rect(r, corner, corner);
        const bool bad = row.mark == Mark::bad, good = row.mark == Mark::good || row.mark == Mark::unchecked;
        brush(bad ? rgba(1.0f, 0.36f, 0.32f, 0.13f * alpha) : focused ? palette::gray(1, (flipped() ? 0.10f : 0.12f) * alpha) : cardLift(0.035f, alpha, hovered ? 1.0f : 0.0f, 0.035f));
        target_->FillRoundedRectangle(shape, solid_.Get());
        if (focused && desk) desktopFocusRing(layout.row(ui, i), corner);
        float x = r.left + 20;
        if (row.mark != Mark::none) {
            const float mx = x + 15;
            const auto disc = D2D1::Ellipse(D2D1::Point2F(mx, cy), 15, 15);
            if (row.mark == Mark::on || row.mark == Mark::off) {
                if (desk) desktopSwitch({x, cy - 11, x + 40, cy + 11}, row.mark == Mark::on ? 1.0f : 0.0f, false, hovered ? 1.0f : 0.0f, rowKey(row.title, 1));
                else drawRowSwitch(x + 52, cy, row.mark == Mark::on, rowKey(row.title, 1));
                x += 20;
            } else if (row.mark == Mark::waiting) { // Nothing to press: an empty ring.
                brush(palette::gray(1, 0.24f * alpha)); target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(mx, cy), 14, 14), solid_.Get(), 2);
            } else if (row.mark == Mark::checking) {
                ui_animating_ = true;
                for (int k = 0; k < 8; ++k) {
                    const float a = elapsed_ * 6 + static_cast<float>(k) * pi / 4;
                    line(mx + std::cos(a) * 7, cy + std::sin(a) * 7, mx + std::cos(a) * 13, cy + std::sin(a) * 13, uiAccent((0.15f + 0.1f * static_cast<float>(k)) * alpha), 2.4f);
                }
            } else {
                brush(good ? rgba(good_ink.r, good_ink.g, good_ink.b, alpha) : bad ? palette::dangerStrong(alpha) : palette::gray(1, 0.13f * alpha));
                target_->FillEllipse(disc, solid_.Get());
                desktopGlyph(good ? desktop_ui::glyph::check : bad ? desktop_ui::glyph::close : desktop_ui::glyph::add, mx, cy, 13, good || bad ? rgba(0.03f, 0.05f, 0.04f, alpha) : rgba(1, 1, 1, 0.9f * alpha));
            }
            x += 46;
        }
        float right = r.right - 20;
        for (auto chip = row.chips.rbegin(); chip != row.chips.rend(); ++chip) {
            ui::Chip part{.text = *chip, .y = cy, .alpha = alpha};
            const float w = chipWidth(part);
            if (right - w < x + 220) break;
            part.left = right - w;
            draw(part);
            right -= w + 6;
        }
        for (auto logo = row.logos.rbegin(); logo != row.logos.rend() && right - 84 > x + 260; ++logo, right -= 84 + 14)
            drawSystemLogo(*logo, D2D1::RectF(right - 84, cy - 14, right, cy + 14), 0.85f * alpha);
        const float width = std::max(60.0f, right - x - 10);
        if (row.note.empty()) fadingLine(row.title, x, cy, width, menu_font_.Get(), palette::text(alpha), focused);
        else {
            fadingLine(row.title, x, cy - 13, width, menu_font_.Get(), palette::text(alpha), focused);
            fadingLine(row.note, x, cy + 14, width, settings_body_font_.Get(), bad ? palette::danger(alpha) : palette::muted(alpha), focused);
        }
    }
    const int count = static_cast<int>(ui.rows.size()), seen = layout.visible(ui);
    draw(ui::Scrollbar{.x = list.right + 8, .top = list.top, .bottom = list.bottom, .offset = static_cast<float>(ui.first), .range = static_cast<float>(count - seen), .page = static_cast<float>(seen), .alpha = alpha});
}

void Renderer::drawRecompStatus(const State& ui, const Layout& layout, float alpha) {
    if (!layout.hasStatus(ui)) return;
    const auto r = layout.status(ui);
    const auto ink = ui.failed && !ui.notice ? palette::danger(alpha) : ui.notice ? palette::text(0.88f * alpha) : palette::text(alpha);
    const bool bar = ui.progress > -1 || ui.progress == -2;
    if (ui.panel()) {
        const float corner = desktopDialogs() ? 8.0f : 14.0f;
        const auto shape = corners::rect(box(r), corner, corner);
        const bool bad = ui.failed && !ui.notice;
        brush(bad ? rgba(1.0f, 0.36f, 0.32f, 0.13f * alpha) : cardLift(0.035f, alpha));
        target_->FillRoundedRectangle(shape, solid_.Get());
        brush(bad ? palette::danger(0.32f * alpha) : palette::gray(1, 0.08f * alpha));
        target_->DrawRoundedRectangle(shape, solid_.Get(), 1);
        if (!bar) {
            const float cy = (r.top + r.bottom) * 0.5f;
            desktopGlyph(bad ? desktop_ui::glyph::close : ui.notice ? desktop_ui::glyph::download : desktop_ui::glyph::info,
                         r.left + 26, cy, 16, bad ? palette::danger(alpha) : palette::muted(alpha));
            const float left = r.left + 48, width = std::max(40.0f, r.right - left - 18);
            if (textAdvance(ui.status, settings_body_font_.Get()) <= width) {
                fadingLine(ui.status, left, cy, width, settings_body_font_.Get(), ink, false);
            } else {
                paragraph(ui.status, left, r.top + 11, width, settings_body_font_.Get(), ink, 2);
            }
            return;
        }
        paragraph(ui.status, r.left + 18, r.top + 12, std::max(40.0f, r.right - r.left - 36), settings_body_font_.Get(), ink, 2);
        draw(ui::Bar{.left = r.left + 18, .right = r.right - 18, .y = r.bottom - 14, .value = ui.progress, .height = 8, .alpha = alpha});
        ui_animating_ = true;
        return;
    }
    paragraph(ui.status, r.left, r.top, r.right - r.left, settings_body_font_.Get(), ink, bar ? 2 : 3);
    if (!bar) return;
    draw(ui::Bar{.left = r.left, .right = r.right, .y = r.bottom - 6, .value = ui.progress, .height = 8, .alpha = alpha});
    ui_animating_ = true;
}

void Renderer::drawRecompPage(const State& ui, const Layout& layout, float alpha) {
    const auto white = palette::text(alpha), muted = palette::muted(alpha);
    const auto poster = box(layout.poster());
    softShadow(poster, corners::square ? 0.0f : 16.0f, 30, 20, 0.6f * alpha);
    brush(toned(ui.tone, 0.8f, alpha)); target_->FillRoundedRectangle(corners::rect(poster, 16, 16), solid_.Get());
    if (!recomp_images_.empty() && recomp_images_[0].bitmap) { if (ui.wide) fillImage(recomp_images_[0], poster, 16, reveal(recomp_images_[0]) * alpha); else fillPoster(recomp_images_[0], poster, 16, reveal(recomp_images_[0]) * alpha, false, nullptr); }
    else desktopCenteredText(ui.title, (poster.left + poster.right) * 0.5f, poster.top + (poster.bottom - poster.top) * 0.38f, poster.right - poster.left - 40, category_font_.Get(), white, 5);
    brush(rgba(1, 1, 1, 0.16f * alpha)); target_->DrawRoundedRectangle(corners::rect(poster, 16, 16), solid_.Get(), 1);
    paragraph(ui.credit, poster.left, poster.bottom + 20, poster.right - poster.left, toast_sub_font_.Get(), palette::muted(alpha), 3);

    const float x = layout.contentLeft(), right = layout.textRight(); // The facts stand beside it.
    textLine(ui.eyebrow, x, layout.titleTop() + 10, right - x, friend_status_font_.Get(), palette::muted(alpha));
    const auto logo = D2D1::RectF(x, layout.titleTop() + 26, std::min(right, x + 380), layout.titleTop() + 100);
    if (recomp_images_.size() > 2 && recomp_images_[2].bitmap && recomp_images_[2].bitmap->GetSize().height > 0) {
        // Its logo at the left of its box, whole.
        const auto size = recomp_images_[2].bitmap->GetSize();
        const float fit = std::min((logo.right - logo.left) / size.width, (logo.bottom - logo.top) / size.height);
        fillImage(recomp_images_[2], D2D1::RectF(logo.left, logo.bottom - size.height * fit, logo.left + size.width * fit, logo.bottom), 0, reveal(recomp_images_[2]) * alpha, false, nullptr, true);
    } else fadingLine(ui.title, x, layout.titleTop() + 62, right - x, settings_heading_font_.Get(), white, false);
    fadingLine(ui.subtitle, x, layout.titleTop() + 118, right - x, menu_font_.Get(), muted, false);
    float bx = x;
    for (size_t i = 0; i < ui.badges.size(); ++i) {
        const float w = std::ceil(textAdvance(ui.badges[i], friend_status_font_.Get())) + 24;
        if (bx + w > right) break;
        const auto plate = D2D1::RectF(bx, layout.titleTop() + 142, bx + w, layout.titleTop() + 170);
        const auto label = [&] { textLine(ui.badges[i], bx + 12, (plate.top + plate.bottom) * 0.5f, w - 23, friend_status_font_.Get(), i ? white : palette::gray(1, 0.98f * alpha)); };
        if (i == 0) { // On its console's own colour the words stay light, in light mode too.
            const OwnColours own(*this);
            brush(toned(ui.tone, 1.15f, 0.9f * alpha)); target_->FillRoundedRectangle(pill(plate), solid_.Get());
            label();
        } else { brush(palette::gray(1, 0.12f * alpha)); target_->FillRoundedRectangle(pill(plate), solid_.Get()); label(); }
        bx += w + 8;
    }
    const auto text = layout.description(ui);
    if (text.bottom - text.top > 24) paragraph(ui.description, text.left, text.top, text.right - text.left, details_body_font_.Get(), palette::text(0.9f * alpha),
                                               std::max(1, static_cast<int>((text.bottom - text.top) / 25)));
    if ((ui.wide || layout.sideFacts()) && !ui.facts.empty()) {
        const auto card = box(layout.facts(ui));
        const auto ground = desktopDialogs() ? desktop_theme::current().app : D2D1::ColorF(0.022f, 0.026f, 0.034f);
        brush(rgba(ground.r, ground.g, ground.b, 0.72f * alpha)); target_->FillRoundedRectangle(corners::rect(card, 18, 18), solid_.Get());
        brush(flipped() ? cardFill(alpha) : palette::gray(1, 0.055f * alpha)); target_->FillRoundedRectangle(corners::rect(card, 18, 18), solid_.Get());
        brush(palette::gray(1, 0.09f * alpha)); target_->DrawRoundedRectangle(corners::rect(card, 18, 18), solid_.Get(), 1);
        float y = card.top + 14;
        if (ui.wide) { // A name and its value on one line each.
            y = card.top + 10 + Layout::fact_line * 0.5f;
            for (const auto& [name, value] : ui.facts) {
                const float named = std::ceil(textAdvance(name, toast_sub_font_.Get())) + 16;
                textLine(name, card.left + 20, y, named, toast_sub_font_.Get(), palette::muted(alpha));
                textLine(value, card.left + 20 + named, y, card.right - card.left - 40 - named, settings_body_font_.Get(), white, DWRITE_TEXT_ALIGNMENT_TRAILING);
                y += Layout::fact_line;
            }
        } else
        for (const auto& [name, value] : ui.facts) {
            if (y + 50 > card.bottom) break;
            textLine(name, card.left + 20, y + 13, card.right - card.left - 40, toast_sub_font_.Get(), palette::muted(alpha));
            fadingLine(value, card.left + 20, y + 33, card.right - card.left - 40, settings_body_font_.Get(), white, false);
            y += 50;
        }
    }
}

void Renderer::drawRecompCard(const State& ui, const Layout& layout, float ease, Motion& motion, Cover* art, Cover* scan) {
    const auto panel = box(layout.panel());
    if (desktopDialogs()) { // The window's theme, as its other dialogs.
        desktopShadow(layout.panel(), 14, 1.4f * ease);
        desktopGlassPanel(layout.panel(), 14, desktop_theme::current().panel, 22, 1, ease);
    } else {
        const auto shape = corners::rect(panel, 22, 22);
        tvModalShadow(panel, 22, ease);
        glassFill(glassPanel(shape), D2D1::ColorF(0.045f, 0.05f, 0.06f, 0.94f), ease);
        if (panel_borders_) { brush(D2D1::ColorF(1, 1, 1, 0.16f * ease)); target_->DrawRoundedRectangle(shape, solid_.Get(), 1); }
    }
    const auto zone = layout.stage();
    line(zone.right, zone.top + 30, zone.right, zone.bottom - 30, rgba(1, 1, 1, 0.09f * ease), 1);
    if (!ui.rail.empty()) {
        const float cx = zone.left + 52, gap = std::min(76.0f, (zone.bottom - zone.top - 160) / static_cast<float>(ui.rail.size()));
        float y = zone.top + 78;
        for (int i = 0; i < static_cast<int>(ui.rail.size()); ++i, y += gap) {
            const bool past = i < ui.rail_at, now = i == ui.rail_at, last = i + 1 == static_cast<int>(ui.rail.size());
            if (!last) line(cx, y + 22, cx, y + gap - 22, past ? rgba(good_ink.r, good_ink.g, good_ink.b, 0.6f * ease) : palette::gray(1, 0.14f * ease), 2);
            if (past || (now && last)) draw(ui::Check{.x = cx, .y = y, .radius = 16, .tone = ui::Tone::good, .alpha = ease});
            else {
                const auto dot = D2D1::Ellipse(D2D1::Point2F(cx, y), 16, 16);
                if (now) { brush(uiAccent(ease)); target_->FillEllipse(dot, solid_.Get()); }
                else { brush(palette::gray(1, 0.24f * ease)); target_->DrawEllipse(dot, solid_.Get(), 2); }
                textLine(std::to_wstring(i + 1), cx - 16, y, 32, settings_body_font_.Get(), now ? palette::gray(darkInkOnColor(uiAccent(1)) ? 0.05f : 0.97f, ease) : palette::muted(ease), DWRITE_TEXT_ALIGNMENT_CENTER);
            }
            textLine(ui.rail[static_cast<size_t>(i)], cx + 32, y, zone.right - cx - 48, menu_font_.Get(), palette::text((now ? 1.0f : past ? 0.8f : 0.52f) * ease));
        }
    } else {
        const bool running = ui.stage == Stage::running, done = ui.stage == Stage::done && !ui.failed;
        const float cx = (zone.left + zone.right) * 0.5f, radius = std::min((zone.right - zone.left) * 0.35f, (zone.bottom - zone.top) * 0.27f);
        const float cy = zone.top + (zone.bottom - zone.top) * 0.5f - 36;
        Medal medal{ui.id, ui.medium, ui.tone, ui.medium == Medium::package || done || ui.loaded || running, ui.loaded || running || done, running, done, ui.stage == Stage::done && ui.failed, ui.progress,
                    ui.shape == media_relief::Shape::floppy35 ? tr(L"Upuść tutaj obraz dyskietki") : ui.medium == Medium::cartridge ? tr(L"Upuść tutaj plik z kartridżem") : tr(L"Upuść tutaj obraz płyty"), ui.shape};
        drawInstallMedal(medal, cx, cy, radius, motion, art, ease, scan);
        const float under = cy + radius, middle = zone.right - zone.left - 48;
        const auto big = running && ui.progress >= 0 ? std::to_wstring(static_cast<int>(std::floor(std::clamp(std::min(ui.progress, motion.share), 0.0f, 1.0f) * 100 + 0.001f))) + L"%" : std::wstring{};
        if (!big.empty()) textLine(big, zone.left + 24, under + 48, middle, settings_heading_font_.Get(), palette::text(ease), DWRITE_TEXT_ALIGNMENT_CENTER);
        const auto caption = running ? (ui.caption.empty() ? std::wstring(tr(L"Nie zamykaj launchera, dopóki trwa instalacja")) : ui.caption) : done ? tr(L"Gotowe do gry") :
                             ui.stage == Stage::settings || ui.notice ? std::wstring{} : ui.failed ? tr(L"Czegoś jeszcze brakuje") : ui.loaded ? tr(L"Wszystko się zgadza") :
                             ui.medium == Medium::package ? std::wstring{} : tr(L"Twoja kopia zostaje na dysku, w swoim miejscu");
        if (!caption.empty() && !(done && !ui.steps.empty())) textLine(caption, zone.left + 24, under + (big.empty() ? 48.0f : 88.0f), middle, toast_sub_font_.Get(), done ? rgba(good_ink.r, good_ink.g, good_ink.b, ease) : palette::muted(ease), DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    const float x = layout.formLeft(), right = layout.back(ui).left - 16;
    textLine(ui.eyebrow, x, panel.top + 40, right - x, friend_status_font_.Get(), palette::muted(ease));
    fadingLine(ui.title, x, panel.top + 70, right - x, category_font_.Get(), palette::text(ease), false);
    fadingLine(ui.subtitle, x, panel.top + 100, layout.formRight() - x, settings_body_font_.Get(), palette::muted(ease), false);
    if (!ui.steps.empty()) {
        // The steps, how far the running one is in large figures, then where the game goes. A low window draws them closer.
        const float limit = panel.bottom - 32 - layout.buttonsHeight(ui) - 14, wide = layout.formRight() - x, top = panel.top + 150;
        const float fit = std::clamp((limit - top) / 420.0f, 0.55f, 1.0f);
        const bool all = std::all_of(ui.steps.begin(), ui.steps.end(), [](const auto& step) { return step.state == 2; });
        drawInstallSteps(ui.steps, D2D1::RectF(x, top, layout.formRight(), top + 64 * fit), ui.progress < 0 ? -1.0f : motion.share, installInk(art), 0x57E900u, ease);
        float y = top + 128 * fit;
        const auto running = std::find_if(ui.steps.begin(), ui.steps.end(), [](const auto& step) { return step.state == 1; });
        if (!ui.figure.empty()) {
            auto widest = ui.figure; // What follows stands still while the digits change.
            for (auto& digit : widest) if (digit >= L'0' && digit <= L'9') digit = L'0';
            const float taken = std::ceil(std::max(textAdvance(ui.figure, install_figure_font_.Get()), textAdvance(widest, install_figure_font_.Get()))) + 2;
            textLine(ui.figure, x - 2, y, taken + 2, install_figure_font_.Get(), palette::text(ease));
            fadingLine(ui.figure_of, x + taken + 12, y + 9, std::max(1.0f, wide - taken - 12), category_font_.Get(), palette::muted(ease), false);
            // Beneath it the rate; else what the store says beyond the step's own name.
            const auto& below = ui.pace;
            if (!below.empty()) fadingLine(below, x, y + 52 * fit, wide, details_body_font_.Get(), palette::text(0.86f * ease), false);
            else if (running != ui.steps.end() && ui.status.find(running->label) != 0) fadingLine(ui.status, x, y + 52 * fit, wide, details_body_font_.Get(), palette::muted(ease), false);
            y += 92 * fit;
        } else {
            const auto text = !ui.status.empty() ? ui.status : all ? std::wstring(tr(L"Gotowe do gry")) : std::wstring{};
            if (!text.empty() && textAdvance(text, settings_heading_font_.Get()) <= wide) { const float in = all ? modalEntrance(0x57E9D0u, 0.24f) : 1.0f; textLine(text, x - 1, y + 10 * (1 - in), wide + 1, settings_heading_font_.Get(), palette::text(ease * in)); y += 66 * fit; }
            else if (!text.empty()) { paragraph(text, x, y - 26 * fit, wide, details_body_font_.Get(), palette::text(0.9f * ease), 3); y += 66 * fit; }
        }
        // Where it goes and what it is, tucked into one compact card.
        if (!ui.facts.empty() && y + 48 <= limit) {
            constexpr float row_h = 34.0f, pad = 10.0f;
            const size_t shown_facts = std::min(ui.facts.size(), static_cast<size_t>(std::max(1, static_cast<int>((limit - y - 12 - 2 * pad) / row_h))));
            const float card_h = 2 * pad + static_cast<float>(shown_facts) * row_h;
            const float card_top = std::min(y + 12.0f, limit - card_h);
            const auto card = D2D1::RectF(x, card_top, layout.formRight(), card_top + card_h);
            const float corner = desktopDialogs() ? 8.0f : 14.0f;
            const auto shape = corners::rect(card, corner, corner);
            brush(cardLift(0.035f, ease)); target_->FillRoundedRectangle(shape, solid_.Get());
            brush(palette::gray(1, 0.08f * ease)); target_->DrawRoundedRectangle(shape, solid_.Get(), 1);
            float fy = card.top + pad + row_h * 0.5f;
            for (size_t i = 0; i < shown_facts; ++i) {
                const auto& [name, value] = ui.facts[i];
                const float named = std::min(wide * 0.42f, std::ceil(textAdvance(name, toast_sub_font_.Get())) + 16);
                textLine(name, card.left + 18, fy, named, toast_sub_font_.Get(), palette::muted(ease));
                fadingLine(value, card.left + 18 + named, fy, std::max(40.0f, wide - 36 - named), settings_body_font_.Get(), palette::text(0.92f * ease), false, DWRITE_TEXT_ALIGNMENT_TRAILING);
                fy += row_h;
            }
        }
    }
    // Only its glyph: closing the card is never the way forward.
    const auto close = box(layout.back(ui));
    const auto ink = drawButton(close, ui.focus == focus_back ? 1.0f : 0.0f, ease, false, ui.hover == focus_back);
    desktopGlyph(desktop_ui::glyph::close, (close.left + close.right) * 0.5f, (close.top + close.bottom) * 0.5f, 14, ink);
}

void Renderer::drawRecomp() {
    if (!context_->recomp || !context_->recomp->open) return;
    const auto& ui = *context_->recomp;
    const Layout layout{viewport_.width, viewport_.height, 0.40f, ui.wide};
    const float enter = modalEntrance(0x5EC0u, 0.24f);
    const auto screen = D2D1::RectF(0, 0, viewport_.width, viewport_.height);
    // Its key art across the screen, sinking into the window's own colour (Tryb TV: the dark) at the left and the bottom.
    const auto ground = desktopDialogs() ? desktop_theme::current().app : D2D1::ColorF(0.022f, 0.026f, 0.034f);
    const auto grounded = [&](float alpha) { return rgba(ground.r, ground.g, ground.b, alpha * enter); };
    brush(grounded(1)); target_->FillRectangle(screen, solid_.Get());
    if (recomp_images_.size() > 1 && recomp_images_[1].bitmap) fillImage(recomp_images_[1], screen, 0, reveal(recomp_images_[1]) * 0.80f * enter);
    else if (!ui.wide && !recomp_images_.empty() && recomp_images_[0].bitmap) fillImage(recomp_images_[0], screen, 0, 0.22f * enter);
    const auto shade = [&](D2D1_POINT_2F from, D2D1_POINT_2F to, float first, float last) {
        const D2D1_GRADIENT_STOP stops_data[]{{0, grounded(first)}, {1, grounded(last)}};
        Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> stops;
        Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> fade;
        if (SUCCEEDED(createStops(stops_data, 2, stops.GetAddressOf())) &&
            SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(from, to), stops.Get(), fade.GetAddressOf()))) target_->FillRectangle(screen, fade.Get());
    };
    shade(D2D1::Point2F(viewport_.width * 0.40f, 0), D2D1::Point2F(viewport_.width, 0), 0.90f, 0.40f); // Dark under all of the text, whatever the art.
    shade(D2D1::Point2F(0, viewport_.height * 0.25f), D2D1::Point2F(0, viewport_.height), 0.0f, 0.96f);
    if (!ui.panel()) {
        const auto back = box(layout.back(ui));
        drawBackArrow(back, drawButton(back, ui.focus == focus_back ? 1.0f : 0.0f, enter, false, ui.hover == focus_back));
        drawRecompPage(ui, layout, enter);
        drawRecompRows(ui, layout, enter);
        drawRecompStatus(ui, layout, enter);
        drawRecompButtons(ui, layout, enter);
        return;
    }
    drawInstallCard(ui, layout, enter, recomp_motion_, recomp_images_.empty() ? nullptr : &recomp_images_[0]);
}

// The installer's card over whatever is behind it: it rises into place as every other dialog does.
void Renderer::drawInstallCard(const State& ui, const Layout& layout, float enter, Motion& motion, Cover* art, Cover* scan) {
    { const OwnColours own(*this); brush(D2D1::ColorF(0, dimAlpha((desktopDialogs() ? desktop_theme::dialog_dim : 0.72f) * enter))); }
    target_->FillRectangle(D2D1::RectF(0, 0, viewport_.width, viewport_.height), solid_.Get());
    const float ease = std::min(enter, modalEntrance(0x5EC1u + ui.shown, 0.17f)), scale = 0.96f + 0.04f * ease;
    D2D1_MATRIX_3X2_F base{}; target_->GetTransform(&base);
    target_->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale, D2D1::Point2F(viewport_.width * 0.5f, viewport_.height * 0.5f)) *
                          D2D1::Matrix3x2F::Translation(0, 18.0f * (1 - ease)) * base);
    drawRecompCard(ui, layout, ease, motion, art, scan);
    drawRecompRows(ui, layout, ease);
    drawRecompStatus(ui, layout, ease);
    drawRecompButtons(ui, layout, ease);
    target_->SetTransform(base);
}
