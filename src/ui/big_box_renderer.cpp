// Big Box (big_box_view.hpp): the focused game's box in 3D beside its titles. Its front, spine and back are printed
// by Direct2D (the shelf's own package front, the spine's own scan or its name, the back of the box or one made up
// from the game's art, logo and description), then Direct3D 11 (Windows) or Metal (Mac) turns them (box3d.hpp); elsewhere, and in
// a software capture, its faces are drawn flat in perspective. Beside it what the game came on, then its details.
#include "renderer.hpp"
#include "big_box_view.hpp"
#include "package_look.hpp"
#include "perspective.hpp"
#include "renderer_internal.hpp"
#include "../library/steam_stats.hpp"

#ifdef _WIN32
#include <d2d1_1helper.h>
#endif
#ifdef __APPLE__
#include <launchme_d2d.h>
#endif

#include <algorithm>
#include <cmath>

using Microsoft::WRL::ComPtr;
using palette::gray;

namespace {
using render_detail::box;
using render_detail::libraryStatus;
using render_detail::smoothFade;
D2D1_COLOR_F faded(D2D1_COLOR_F c, float alpha) { c.a *= alpha; return c; }
// The plastic round a case's print, of the front's width.
float boxBorder(const package_look::Look& look) { return std::max(0.022f, look.border); }
}

void Renderer::setCaseBack(const std::string& key, ImageBytes pixels) {
    if (key != case_back_key_) { case_back_ = {}; case_back_key_ = key; }
    if (!pixels || pixels->empty() || case_back_.pixels == pixels) return;
    case_back_ = {};
    case_back_.pixels = std::move(pixels);
    case_back_.short_edge = 1536;
    createBitmap(case_back_);
}

void Renderer::setCaseFront(const std::string& key, ImageBytes pixels) {
    if (key != case_front_key_) { case_front_ = {}; case_front_key_ = key; }
    if (!pixels || pixels->empty() || case_front_.pixels == pixels) return;
    case_front_ = {};
    case_front_.pixels = std::move(pixels);
    case_front_.short_edge = 1536;
    createBitmap(case_front_);
}

void Renderer::setCaseSide(const std::string& key, ImageBytes pixels) {
    if (key != case_side_key_) { case_side_ = {}; case_side_key_ = key; }
    if (!pixels || pixels->empty() || case_side_.pixels == pixels) return;
    case_side_ = {};
    case_side_.pixels = std::move(pixels);
    case_side_.short_edge = 512;
    createBitmap(case_side_);
}

void Renderer::setCaseMedium(const std::string& key, ImageBytes pixels, std::optional<media_relief::Tint> shell) {
    if (key != case_medium_key_) { case_medium_ = {}; case_medium_key_ = key; case_medium_shell_.reset(); }
    if (!pixels || pixels->empty() || case_medium_.pixels == pixels) return;
    case_medium_ = {};
    case_medium_.pixels = std::move(pixels);
    case_medium_.short_edge = 1024;
    case_medium_shell_ = shell;
    createBitmap(case_medium_);
}

void Renderer::setManualPage(int page, ImageBytes pixels) {
    if (page < 0 || !pixels || pixels->empty()) return;
    if (manual_pages_.size() != manual_slots) { manual_pages_.assign(manual_slots, {}); manual_page_numbers_.assign(manual_slots, -1); }
    // Its own slot, else the slot of the page farthest from it.
    size_t slot = 0;
    int farthest = -1;
    for (size_t i = 0; i < manual_slots; ++i) {
        if (manual_page_numbers_[i] == page) { slot = i; farthest = 1 << 30; break; }
        const int distance = manual_page_numbers_[i] < 0 ? (1 << 29) : std::abs(manual_page_numbers_[i] - page);
        if (distance > farthest) { farthest = distance; slot = i; }
    }
    manual_pages_[slot] = {};
    manual_pages_[slot].pixels = std::move(pixels);
    manual_page_numbers_[slot] = page;
    manual_page_retries_.resize(manual_slots, 0);
    manual_page_retries_[slot] = 0;
    createBitmap(manual_pages_[slot]);
}

void Renderer::clearManualPages() {
    manual_pages_.assign(manual_slots, {});
    manual_page_numbers_.assign(manual_slots, -1);
}

Renderer::Cover* Renderer::manualPage(int page) {
    for (size_t i = 0; i < manual_page_numbers_.size() && i < manual_pages_.size(); ++i) {
        if (manual_page_numbers_[i] != page) continue;
        auto& slot = manual_pages_[i];
        if (slot.bitmap) return &slot;
        // Its picture is here but no bitmap and none on its way (a decode that failed, a target that
        // was not ready): decoded again, a few times at most.
        manual_page_retries_.resize(manual_slots, 0);
        if (slot.loaded() && !slot.decoding && manual_page_retries_[i] < 3) { ++manual_page_retries_[i]; createBitmap(slot); }
        return slot.bitmap ? &slot : nullptr;
    }
    return nullptr;
}

bool Renderer::hasManualPage(int page) const {
    for (size_t i = 0; i < manual_page_numbers_.size() && i < manual_pages_.size(); ++i)
        if (manual_page_numbers_[i] == page && manual_pages_[i].loaded()) return true;
    return false;
}

bool Renderer::boxesIn3d() const {
#ifdef _WIN32
    return device3d() != nullptr;
#elif defined(__APPLE__)
    return true;
#else
    return false;
#endif
}

ID3D11Device* Renderer::device3d() const {
#ifdef _WIN32
    if (swap_) return swap_.device3d();
    return capture_device_.Get();
#else
    return nullptr;
#endif
}

// What the scans say about a box: a carton takes their proportions, and a PC game that came in a DVD case gets one.
Renderer::BoxShape Renderer::boxShape(const std::string& key, const game_case::Kind& kind) const {
    BoxShape shape{kind, game_case::aspect(kind), big_box::thickness(kind)};
    if (kind.style != game_case::Style::big_box) return shape;
    const auto ratio = [&](const Cover& scan, const std::string& of) {
        if (of != key || !scan.bitmap) return 0.0f;
        const auto size = scan.bitmap->GetSize();
        return size.height > 1 ? size.width / size.height : 0.0f;
    };
    const float front = ratio(case_front_, case_front_key_), back = ratio(case_back_, case_back_key_);
    float side = ratio(case_side_, case_side_key_);
    if (side > 1) side = 1 / side;
    const float face = front > 0 ? front : back;
    if ((context_->showcase || library_view::boxOf(context_->library_options) != library_view::Box::big_box) && kind.media == game_case::Media::disc && face > 0.66f && face < 0.745f && (side == 0 || side < 0.105f)) {
        shape.kind.package = game_case::Package::keep_case;
        shape.kind.style = game_case::Style::plain;
        shape.aspect = 0.711f; shape.depth = 0.074f;
        return shape;
    }
    if (face > 0) shape.aspect = std::clamp(face, 0.60f, 1.60f);
    if (side > 0 && side < 0.45f) shape.depth = std::clamp(side, 0.05f, 0.30f);
    return shape;
}

ComPtr<ID2D1Bitmap> Renderer::paintFace(float width, float height, const std::function<void()>& draw) {
    ComPtr<ID2D1BitmapRenderTarget> surface;
    const auto pixels = D2D1::SizeU(static_cast<UINT32>(width), static_cast<UINT32>(height));
    if (FAILED(target_->CreateCompatibleRenderTarget(D2D1::SizeF(width, height), pixels, surface.GetAddressOf()))) return {};
    ComPtr<ID2D1RenderTarget> main = target_;
    target_ = surface;
    surface->BeginDraw();
    surface->SetTransform(D2D1::Matrix3x2F::Identity());
    draw();
    const HRESULT done = surface->EndDraw();
    target_ = main;
    ComPtr<ID2D1Bitmap> bitmap;
    if (FAILED(done) || FAILED(surface->GetBitmap(bitmap.GetAddressOf()))) return {};
    return bitmap;
}

// The three printed faces of the focused game's case, drawn again when what they show changes.
bool Renderer::caseFaces(const GameCard& card, const game_case::Kind& kind, float aspect, float depth_of_height) {
    const auto& game = card.game;
    const auto key = gameKey(game);
    Cover* cover = selected_ < covers_.size() && covers_[selected_].bitmap ? &covers_[selected_] : nullptr;
    const bool box_scan = package_look::scanFirst(kind) && cover; // PS1: the square box scan first.
    Cover* poster = !box_scan && selected_ < posters_.size() && posters_[selected_].bitmap ? &posters_[selected_] : nullptr;
    Cover* art = poster ? poster : cover;
    Cover* logo = selected_ < logos_.size() && logos_[selected_].bitmap ? &logos_[selected_] : nullptr;
    Cover* front_art = case_front_key_ == key && case_front_.bitmap ? &case_front_ : nullptr;
    Cover* back_art = case_back_key_ == key && case_back_.bitmap ? &case_back_ : nullptr;
    Cover* side_art = case_side_key_ == key && case_side_.bitmap ? &case_side_ : nullptr;
    const bool frozen = sessionOf(game) == SessionState::frozen;
    const auto* info = context_->preview_waiting ? nullptr : context_->preview;
    const std::wstring description = info ? info->description : std::wstring{};
    const auto platform = activePlatformName(game);
    auto& faces = case_faces_;
    const bool same = faces.front && faces.key == key && faces.art == (art ? art->bitmap.Get() : nullptr) &&
                      faces.front_art == (front_art ? front_art->bitmap.Get() : nullptr) && faces.style == kind.style &&
                      faces.back_art == (back_art ? back_art->bitmap.Get() : nullptr) && faces.side_art == (side_art ? side_art->bitmap.Get() : nullptr) &&
                      faces.logo == (logo ? logo->bitmap.Get() : nullptr) &&
                      faces.installed == game.installed && faces.frozen == frozen && faces.description == description &&
                      faces.platform == platform &&
                      faces.aspect == aspect && faces.depth == depth_of_height && faces.target == target_.Get();
    if (same) return true;
    faces.key = key;
    faces.art = art ? art->bitmap.Get() : nullptr;
    faces.front_art = front_art ? front_art->bitmap.Get() : nullptr;
    faces.style = kind.style;
    faces.back_art = back_art ? back_art->bitmap.Get() : nullptr;
    faces.side_art = side_art ? side_art->bitmap.Get() : nullptr;
    faces.logo = logo ? logo->bitmap.Get() : nullptr;
    faces.installed = game.installed; faces.frozen = frozen; faces.description = description; faces.platform = platform;
    faces.aspect = aspect; faces.depth = depth_of_height; faces.target = target_.Get();
    faces.front.Reset(); faces.back.Reset(); faces.spine.Reset();
    faces.front1.Reset(); faces.back1.Reset(); faces.spine1.Reset();
    static uint64_t prints = 0; // Never the same twice, also after the target was lost: the 3D keeps its copies by it.
    faces.version = ++prints;
    const auto look = package_look::of(kind);
    // In 3D a plastic case's print runs on round its spine, as the insert under the film does; its rim is on the other three
    // sides. A flat case keeps the rim all round.
    const bool keep = kind.package != game_case::Package::big_box && !package_look::scanFirst(kind);
    const bool wrapped = keep && boxesIn3d();
    const float rim = keep ? boxBorder(look) : 0;
    const float tall = std::clamp(std::round(viewport_.height * viewport_.scale * 0.85f), 1024.0f, 1600.0f);
    const float wide = std::round(tall * aspect);
    const auto paint = [&](float w, float h, const auto& draw) { return paintFace(w, h, [&] { draw(w, h); }); };
    const auto artBitmap = [&](Cover& image) { return frozen && grayBrush(image) ? image.gray_bitmap.Get() : image.bitmap.Get(); };
    // The game's art over a part of a face, as the shelf prints it (a square cover centred over its own blur).
    const auto print = [&](D2D1_RECT_F r, float face_aspect, float opacity) {
        if (!art) return;
        auto* bitmap = artBitmap(*art);
        if (art == poster) {
            const auto source = perspective::cropTo(bitmap->GetSize(), face_aspect);
            target_->DrawBitmap(bitmap, r, opacity, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &source);
            return;
        }
        if (auto* blur = blurredArt(*art)) {
            const auto source = perspective::cropTo(blur->GetSize(), face_aspect);
            target_->DrawBitmap(blur, r, opacity * 0.85f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &source);
        }
        const float w = r.right - r.left, h = r.bottom - r.top;
        const auto inner = face_aspect < 1 ? D2D1::RectF(r.left, r.top + (h - w) * 0.5f, r.right, r.top + (h + w) * 0.5f)
                                           : D2D1::RectF(r.left + (w - h) * 0.5f, r.top, r.left + (w + h) * 0.5f, r.bottom);
        const auto source = perspective::cropTo(bitmap->GetSize(), 1);
        target_->DrawBitmap(bitmap, inner, opacity, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &source);
    };

    // The front: the shelf's own package front, flat, with no lamp of its own (the 3D light is the lamp).
    faces.front = paint(wide, tall, [&](float w, float h) {
        target_->Clear(D2D1::ColorF(look.rim.r, look.rim.g, look.rim.b, 1));
        if (front_art) {
            const float m = rim * w, edge = wrapped ? 0 : m;
            auto place = D2D1::RectF(edge, m, w - m, h - m);
            if (look.hinge > 0) { // A jewel case: the insert beside the hinge, ribs of the black tray in it.
                const float b = look.border * w;
                place = D2D1::RectF(b + look.hinge * w, b, w - b, h - b);
                brush(gray(0.16f));
                for (float y = b; y < h - b; y += h * 0.0085f) target_->FillRectangle(D2D1::RectF(w * 0.035f, y, w * 0.095f, y + h * 0.0032f), solid_.Get());
            }
            auto* bitmap = artBitmap(*front_art);
            const auto source = perspective::cropTo(bitmap->GetSize(), (place.right - place.left) / (place.bottom - place.top));
            target_->DrawBitmap(bitmap, place, 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &source);
            if (!game.installed) { brush(gray(0, 0.26f)); target_->FillRectangle(D2D1::RectF(0, 0, w, h), solid_.Get()); }
            return;
        }
        PackageFront f;
        f.kind = kind; f.platform = platform; f.aspect = aspect; f.alpha = 1; f.scale = 1;
        f.gloss_strength = 0; f.shade = 0; f.dim = !game.installed; f.scan = box_scan;
        // Wrapped: the drawn rim on the spine's side lies beyond the edge.
        const float cut = wrapped ? std::max(look.border, package_look::frameOf(kind.style) ? package_look::frame_rim / package_look::frame_width : 0.0f) : 0;
        const auto across = [w, cut](float s) { return (s - cut) / (1 - cut) * w; };
        f.at = [across, h](float s, float t) { return D2D1::Point2F(across(s), t * h); };
        f.picture = [&, h](float l, float t, float r, float b, ID2D1Bitmap* bitmap, D2D1_RECT_F source, float opacity) {
            if (bitmap) target_->DrawBitmap(bitmap, D2D1::RectF(across(l), t * h, across(r), b * h), opacity, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &source);
        };
        f.print = [&, h](float l, float t, float r, float b, float art_aspect, float opacity) {
            print(D2D1::RectF(across(l), t * h, across(r), b * h), art_aspect, opacity);
        };
        drawPackageFront(f);
        if (!art) {
            // No art yet: the name, large, on the insert.
            target_->SetTransform(D2D1::Matrix3x2F::Scale(h / 600, h / 600));
            text(game.name, 600 * aspect * 0.1f, 600 * 0.38f, 600 * aspect * 0.8f, 600 * 0.3f, settings_heading_font_.Get(), gray(0.92f));
            target_->SetTransform(D2D1::Matrix3x2F::Identity());
        }
    });

    // The back: the box's own back when one was found, else one made up from the game: its art's blur,
    // darkened, its logo (or name), what it is about and its platform.
    faces.back = paint(wide, tall, [&](float w, float h) {
        target_->Clear(D2D1::ColorF(0.05f, 0.055f, 0.07f, 1));
        if (back_art) {
            auto* bitmap = artBitmap(*back_art);
            const float m = rim * w;
            const auto place = D2D1::RectF(m, m, wrapped ? w : w - m, h - m);
            if (m > 0) target_->Clear(D2D1::ColorF(look.rim.r, look.rim.g, look.rim.b, 1));
            const auto source = perspective::cropTo(bitmap->GetSize(), (place.right - place.left) / (place.bottom - place.top));
            target_->DrawBitmap(bitmap, place, 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &source);
            return;
        }
        if (art)
            if (auto* blur = blurredArt(*art)) {
                const auto source = perspective::cropTo(blur->GetSize(), aspect);
                target_->DrawBitmap(blur, D2D1::RectF(0, 0, w, h), 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &source);
            }
        brush(gray(0, 0.62f)); target_->FillRectangle(D2D1::RectF(0, 0, w, h), solid_.Get());
        // In a page 600 units tall.
        const float k = h / 600, pw = w / k, margin = pw * 0.09f;
        target_->SetTransform(D2D1::Matrix3x2F::Scale(k, k));
        float y = 600 * 0.07f;
        bool logo_drawn = false;
        if (logo) {
            const auto pixels = logo->bitmap->GetPixelSize();
            const auto source = logo->has_ink_bounds ? logo->ink_bounds : D2D1::RectF(0, 0, static_cast<float>(pixels.width), static_cast<float>(pixels.height));
            const float lw = source.right - source.left, lh = source.bottom - source.top;
            if (lw > 0 && lh > 0) {
                const float f = std::min((pw - 2 * margin) / lw, 72 / lh);
                const float x = (pw - lw * f) * 0.5f;
                drawLogo(*logo, D2D1::RectF(x, y, x + lw * f, y + lh * f), 1, source);
                y += lh * f + 26;
                logo_drawn = true;
            }
        }
        if (!logo_drawn) y += paragraph(game.name, margin, y, pw - 2 * margin, settings_heading_font_.Get(), gray(0.96f), 2) + 22;
        if (art) {
            // A picture of the game, framed, like the screenshot on a real back.
            auto* bitmap = artBitmap(*art);
            const float iw = pw - 2 * margin, ih = std::min(iw * 0.56f, 600 * 0.30f);
            const auto source = perspective::cropTo(bitmap->GetSize(), iw / ih);
            const auto frame = D2D1::RectF(margin, y, margin + iw, y + ih);
            target_->DrawBitmap(bitmap, frame, 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &source);
            brush(gray(1, 0.35f)); target_->DrawRectangle(frame, solid_.Get(), 1.2f);
            y += ih + 20;
        }
        if (!description.empty()) {
            const int lines = std::max(2, static_cast<int>((600 - 86 - y) / 22));
            paragraph(description, margin, y, pw - 2 * margin, details_body_font_.Get(), gray(0.86f), lines);
        }
        // The foot: the platform's mark on the left, the developer on the right.
        const float foot = 600 - 40;
        brush(gray(1, 0.18f)); target_->FillRectangle(D2D1::RectF(margin, foot - 24, pw - margin, foot - 23), solid_.Get());
        if (!platform.empty()) {
            if (hasPlatformMark(platform)) drawPlatformMark(platform, margin, foot, 20, pw * 0.4f, 0.92f, settings_body_font_.Get());
            else textLine(platform, margin, foot, pw * 0.4f, settings_body_font_.Get(), gray(0.86f));
        }
        if (info && !(info->developer.empty() && info->publisher.empty()))
            textLine(info->developer.empty() ? info->publisher : info->developer, pw * 0.5f, foot, pw * 0.5f - margin, settings_body_font_.Get(), gray(0.70f),
                     DWRITE_TEXT_ALIGNMENT_TRAILING);
        target_->SetTransform(D2D1::Matrix3x2F::Identity());
    });

    // The spine: its own scan when there is one (a PS1 case's insert: the black strip with PlayStation
    // along it), 1:1 and full height, the rest of the edge the case's plastic (a jewel case's hinge);
    // else the case's colour, the game's name along it, a console's colour band at its head.
    const float thick = std::max(40.0f, std::round(tall * depth_of_height));
    faces.spine = paint(thick, tall, [&](float w, float h) {
        target_->Clear(D2D1::ColorF(look.spine.r, look.spine.g, look.spine.b, 1));
        if (side_art) {
            auto* bitmap = artBitmap(*side_art);
            const auto size = bitmap->GetSize();
            const bool lying = size.width > size.height; // Scanned lying down: turned upright first.
            const float long_side = lying ? size.width : size.height, short_side = lying ? size.height : size.width;
            if (long_side < 1 || short_side < 1) return;
            // About as wide as the edge: all of it, between the plastic at its head and foot.
            const float fits = (short_side / long_side) / (w / h);
            const bool full = fits > 0.55f && fits < 1.8f;
            // Its true proportions: as tall as the case, as wide as that makes it (smaller if the edge is narrower).
            const float k = std::min(h / long_side, w / short_side);
            const float sw = full ? w : short_side * k, sh = full ? h - 2 * rim * wide : long_side * k;
            // The face runs from the case's front (x = 0, on screen on the right) to its back: the insert
            // lies in the tray, at the back; read from outside, so mirrored (and a lying scan turned a quarter).
            const float cx = w - sw * 0.5f, cy = h * 0.5f;
            target_->SetTransform(lying ? D2D1::Matrix3x2F::Rotation(90, {cx, cy}) * D2D1::Matrix3x2F::Scale(-1, 1, {cx, cy}) : D2D1::Matrix3x2F::Scale(-1, 1, {cx, cy}));
            const auto r = lying ? D2D1::RectF(cx - sh * 0.5f, cy - sw * 0.5f, cx + sh * 0.5f, cy + sw * 0.5f) : D2D1::RectF(cx - sw * 0.5f, cy - sh * 0.5f, cx + sw * 0.5f, cy + sh * 0.5f);
            target_->DrawBitmap(bitmap, r, 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
            target_->SetTransform(D2D1::Matrix3x2F::Identity());
            return;
        }
        const auto console = effectiveConsolePlatform(game);
        const auto head = look.spine_head_always ? std::optional<D2D1_COLOR_F>(look.spine_head) :
                          !console.empty() ? std::optional<D2D1_COLOR_F>(render_detail::platformColor(console)) :
                                             std::nullopt;
        if (auto* label = shelfSpine(game.name, platform, head, look.spine_ink, look.head_ink)) {
            const auto size = label->GetSize();
            target_->DrawBitmap(label, D2D1::RectF(0, 0, w, h), 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, D2D1::RectF(0, 0, size.width, size.height));
        }
    });
    if (!faces.front || !faces.back || !faces.spine) { faces.front.Reset(); return false; }

#ifdef _WIN32
    // Direct3D samples bitmaps of the device context with a surface of their own.
    ComPtr<ID2D1DeviceContext> context;
    if (device3d() && SUCCEEDED(target_.As(&context))) {
        const auto copy = [&](ID2D1Bitmap* from, ComPtr<ID2D1Bitmap1>& to) {
            const auto size = from->GetPixelSize();
            const auto properties = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
            if (FAILED(context->CreateBitmap(size, nullptr, 0, &properties, to.GetAddressOf())) || FAILED(to->CopyFromBitmap(nullptr, from, nullptr))) to.Reset();
        };
        copy(faces.front.Get(), faces.front1); copy(faces.back.Get(), faces.back1); copy(faces.spine.Get(), faces.spine1);
    }
#endif
    return true;
}

// The box round `front` (its front, were it to face the viewer), turned by yaw and pitch.
void Renderer::drawBoxInRound(const GameCard& card, const BoxShape& shape, D2D1_RECT_F front, float yaw, float pitch, float alpha) {
    const OwnColours own(*this);
    const float S = viewport_.scale;
    const float fw = front.right - front.left, fh = front.bottom - front.top;
    if (fw < 4 || fh < 4 || alpha < 0.003f) return;
    const float aspect = shape.aspect, depth_of_height = shape.depth;
    const auto& kind = shape.kind;
    if (!caseFaces(card, kind, aspect, depth_of_height)) return;
    const auto look = package_look::of(kind);
    const auto& faces = case_faces_;
    const float cx = (front.left + front.right) * 0.5f, cy = (front.top + front.bottom) * 0.5f;

    // A soft shadow on the floor under it.
    softEllipse({cx, front.bottom + fh * 0.012f}, fw * 0.70f, fh * 0.052f, 0.42f * alpha, 0.35f);

    if (boxesIn3d()) {
        // Drawn at the size it rests at (sharp there), scaled while it comes in.
        const float rest_h = shape.rest * S;
        box3d::Pose pose;
        pose.width = rest_h * aspect; pose.height = rest_h; pose.depth = rest_h * depth_of_height;
        pose.make = kind.package == game_case::Package::big_box ? box3d::Make::carton : package_look::scanFirst(kind) ? box3d::Make::jewel : box3d::Make::keep;
        pose.corner = pose.width * std::max(0.006f, look.corner * 0.5f);
        pose.border = pose.make == box3d::Make::keep ? boxBorder(look) : 0;
        pose.yaw = yaw; pose.pitch = pitch;
        pose.eye = rest_h * 3.4f;
        pose.plastic[0] = look.rim.r; pose.plastic[1] = look.rim.g; pose.plastic[2] = look.rim.b;
        // Coloured and clear cases glow at their edges; a black or a white one does not.
        const float high = std::max({look.rim.r, look.rim.g, look.rim.b}), low = std::min({look.rim.r, look.rim.g, look.rim.b});
        pose.clear = look.clear ? 0.6f : high - low > 0.12f ? 0.8f : 0;
        pose.light = 0.14f * std::sin(elapsed_ * 0.35f);
        pose.floor = 0.28f;
        for (const char c : gameKey(card.game)) pose.seed = pose.seed * 31 + static_cast<uint8_t>(c);
        const auto size = box3d::frame(pose);
        ID2D1Bitmap* picture = nullptr;
#ifdef _WIN32
        ComPtr<ID2D1DeviceContext> context;
        if (faces.front1 && SUCCEEDED(target_.As(&context)))
            picture = box3d_.render(device3d(), context.Get(), {faces.front1.Get(), faces.back1.Get(), faces.spine1.Get()}, pose, faces.version);
#elif defined(__APPLE__)
        const auto pixels = D2D1::SizeU(static_cast<UINT32>(size.width), static_cast<UINT32>(size.height));
        if (box_picture_ && (box_picture_->GetPixelSize().width != pixels.width || box_picture_->GetPixelSize().height != pixels.height)) box_picture_.Reset();
        if (!box_picture_) target_->CreateBitmap(pixels, nullptr, 0, D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96), box_picture_.GetAddressOf());
        if (box_picture_ && LaunchmeDrawBox(pose, {faces.front.Get(), faces.back.Get(), faces.spine.Get()}, faces.version, box_picture_.Get())) picture = box_picture_.Get();
#endif
        if (picture) {
            const float k = fh / rest_h; // Its size now against that one.
            const float dw = size.width * k, dh = size.height * k, middle = cy + size.lift * k;
            target_->DrawBitmap(picture, D2D1::RectF(cx - dw * 0.5f, middle - dh * 0.5f, cx + dw * 0.5f, middle + dh * 0.5f), alpha, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
            return;
        }
    }
    // Flat faces in perspective (device pixels round the case's middle): the ones turned to the viewer.
    D2D1_MATRIX_3X2_F base; target_->GetTransform(&base);
    ComPtr<ID2D1DeviceContext> context2d;
    target_.As(&context2d);
    const float w = fw * S, h = fh * S, d = h * depth_of_height;
    const perspective::Camera camera{cx * S, cy * S, h * 3.4f};
    const float cyaw = std::cos(yaw), syaw = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
    const auto turn = [&](perspective::Vec3 p) {
        const perspective::Vec3 r{p.x * cyaw - p.z * syaw, p.y, p.x * syaw + p.z * cyaw};
        return perspective::Vec3{r.x, r.y * cp + r.z * sp, -r.y * sp + r.z * cp};
    };
    // inward: v x u points into the case (the spine's print runs from the front's edge, as on the shelf).
    struct Side { perspective::Vec3 origin, u, v; ID2D1Bitmap* bitmap; float lit; bool inward; };
    const float hw = w * 0.5f, hh = h * 0.5f, hd = d * 0.5f;
    const Side sides[] = {
        {{-hw, -hh, -hd}, {w, 0, 0}, {0, h, 0}, faces.front.Get(), 1.0f, false},
        {{hw, -hh, hd}, {-w, 0, 0}, {0, h, 0}, faces.back.Get(), 0.92f, false},
        {{-hw, -hh, -hd}, {0, 0, d}, {0, h, 0}, faces.spine.Get(), 0.78f, true},
        {{hw, -hh, -hd}, {0, 0, d}, {0, h, 0}, nullptr, 0.70f, false},
    };
    target_->SetTransform(D2D1::Matrix3x2F::Identity());
    for (const auto& side : sides) {
        const auto o = turn(side.origin), u = turn(side.origin + side.u) - o, v = turn(side.origin + side.v) - o;
        // Facing the camera at (0, 0, -eye): its normal (v x u, outward) towards it.
        const perspective::Vec3 n = perspective::cross(v, u) * (side.inward ? -1.0f : 1.0f);
        const perspective::Vec3 centre = o + u * 0.5f + v * 0.5f;
        if (perspective::dot(n, perspective::Vec3{0, 0, -camera.eye} - centre) <= 0) continue;
        const perspective::Face face{o, u, v};
        D2D1_POINT_2F q[4]; face.corners(camera, q);
        if (side.bitmap && context2d) {
            const auto size = side.bitmap->GetSize();
            const auto matrix = perspective::matrix(face, size.width, size.height, camera);
            context2d->DrawBitmap(side.bitmap, D2D1::RectF(0, 0, size.width, size.height), alpha, D2D1_INTERPOLATION_MODE_ANISOTROPIC, nullptr, &matrix);
        } else {
            ComPtr<ID2D1PathGeometry> path;
            ComPtr<ID2D1GeometrySink> sink;
            if (SUCCEEDED(factory_->CreatePathGeometry(path.GetAddressOf())) && SUCCEEDED(path->Open(sink.GetAddressOf()))) {
                sink->BeginFigure(q[0], D2D1_FIGURE_BEGIN_FILLED); sink->AddLines(q + 1, 3); sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                if (SUCCEEDED(sink->Close())) { brush(faded(look.edge, alpha)); target_->FillGeometry(path.Get(), solid_.Get()); }
            }
        }
        // Turned from the lamp: darker.
        if (side.lit < 1 || std::abs(syaw) > 0.05f) {
            ComPtr<ID2D1PathGeometry> path;
            ComPtr<ID2D1GeometrySink> sink;
            if (SUCCEEDED(factory_->CreatePathGeometry(path.GetAddressOf())) && SUCCEEDED(path->Open(sink.GetAddressOf()))) {
                sink->BeginFigure(q[0], D2D1_FIGURE_BEGIN_FILLED); sink->AddLines(q + 1, 3); sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                const float facing = std::abs(perspective::dot(n, perspective::Vec3{0, 0, -1})) / std::max(1.0f, std::sqrt(perspective::dot(n, n)));
                if (SUCCEEDED(sink->Close())) { brush(gray(0, (0.30f * (1 - facing) + (1 - side.lit) * 0.5f) * alpha)); target_->FillGeometry(path.Get(), solid_.Get()); }
            }
        }
    }
    target_->SetTransform(base);
}

// What the game came on, beside the foot of its box: a cartridge or a diskette standing in front of it, turning with it, a
// disc showing from behind it. `showcase`: on the home, larger, its right edge there.
void Renderer::drawBoxMedium(const GameCard& card, const game_case::Kind& kind, D2D1_RECT_F front, const big_box::State& state, float alpha, float showcase) {
    const auto& game = card.game;
    const float h = front.bottom - front.top;
    const float lean_x = std::clamp(state.lean_x * 0.7f + std::sin(state.yaw - big_box::rest_yaw) * 0.6f, -1.0f, 1.0f);
    const float lean_y = std::clamp(-state.lean_y * 0.7f - state.pitch, -1.0f, 1.0f);
    auto* art = selected_ < posters_.size() && posters_[selected_].bitmap ? &posters_[selected_] :
                selected_ < covers_.size() && covers_[selected_].bitmap ? &covers_[selected_] : nullptr;
    auto* own_scan = case_medium_key_ == gameKey(game) && case_medium_.bitmap ? &case_medium_ : nullptr;
    const bool frozen = sessionOf(game) == SessionState::frozen;
    if (game_case::bareDisc(kind)) {
        auto* scan = selected_ < discs_.size() && discs_[selected_].bitmap ? &discs_[selected_] : own_scan;
        const bool small_one = kind.style == game_case::Style::gamecube;
        const float radius = showcase > 0 ? viewport_.height * (small_one ? 0.145f : kind.package == game_case::Package::big_box ? 0.199f : 0.213f) : h * (small_one ? 0.17f : 0.255f);
        const auto centre = showcase > 0 ? D2D1::Point2F(showcase - radius, front.bottom - viewport_.height * 0.041f - radius)
                                         : D2D1::Point2F(front.right - radius * 0.06f, front.bottom - radius - h * 0.02f);
        drawGameDisc(centre.x, centre.y, radius, alpha, 14 + lean_x * 55, art, scan, frozen, game.name);
        return;
    }
    const float aspect = media_relief::aspect(kind.shape);
    float w = (showcase > 0 ? viewport_.height * 0.29f : h * 0.33f) * std::sqrt(aspect), mh = w / aspect;
    const auto platform = activePlatformName(game);
    if (boxesIn3d()) {
        const float cx = showcase > 0 ? showcase - w * 0.5f : front.right + w * 0.10f, foot = front.bottom + h * 0.035f;
        MediumStand stand;
        stand.yaw = -0.36f + state.shownYaw() - big_box::rest_yaw;
        stand.pitch = 0.07f + state.shownPitch();
        stand.rest = mh; stand.alpha = alpha; stand.floor = 0.30f;
        stand.scan = own_scan; stand.shell = own_scan ? case_medium_shell_ : std::nullopt;
        const auto of = [](const Cover* image) { return std::to_string(reinterpret_cast<uintptr_t>(image ? image->bitmap.Get() : nullptr)); };
        stand.key = gameKey(game) + "|" + of(art) + "|" + of(own_scan) + "|" + std::to_string(static_cast<int>(kind.style)) + (frozen ? "f" : "") +
                    (art ? std::to_string(static_cast<int>(reveal(*art) * 100)) : std::string{});
        medium_stand_ = stand;
        drawGameCartridge(D2D1::RectF(cx - w * 0.5f, foot - mh, cx + w * 0.5f, foot), 1, kind, platform, art, frozen, game.name, lean_x, lean_y);
        medium_stand_.reset();
        return;
    }
    if (showcase <= 0) { w *= 0.88f; mh *= 0.88f; }
    const auto centre = showcase > 0 ? D2D1::Point2F(showcase - w * 0.52f, front.bottom - mh * 0.44f) : D2D1::Point2F(front.right + w * 0.08f, front.bottom - mh * 0.44f);
    D2D1_MATRIX_3X2_F base{}; target_->GetTransform(&base);
    target_->SetTransform(D2D1::Matrix3x2F::Rotation(7, centre) * base);
    drawGameCartridge(D2D1::RectF(centre.x - w * 0.5f, centre.y - mh * 0.5f, centre.x + w * 0.5f, centre.y + mh * 0.5f), alpha, kind, platform, art, frozen, game.name, lean_x, lean_y);
    target_->SetTransform(base);
}

void Renderer::drawLibraryBigBox() {
    if (selected_ >= cards_->size()) return;
    const big_box::Layout layout{viewport_.width, viewport_.height};
    const auto& card = (*cards_)[selected_];
    const auto& game = card.game;
    const auto platform = activePlatformName(game);
    const auto kind = big_box::kindOf(platform, game.rom, context_->library_options.box);
    const auto* info = context_->preview;
    const float fade = smoothFade(detail_), left = layout.infoLeft(), width = layout.infoWidth();

    drawLibraryLogo(box(layout.logo(), 8 * (1 - fade)), fade);
    std::wstring facts = platform;
    const auto add = [&](const std::wstring& value) { if (!value.empty()) facts += (facts.empty() ? L"" : L"   ·   ") + value; };
    add(libraryStatus(game, sessionOf(game)));
    if (info) {
        add(gameReleaseYear(info->release_date));
        add(info->developer.empty() ? info->publisher : info->developer);
        if (info->playtime_minutes && *info->playtime_minutes) add(formatPlaytime(*info->playtime_minutes));
    }
    fadingLine(facts, left, layout.factsCenter(), width, settings_body_font_.Get(), palette::muted(fade), false);
    drawLibraryActions();
    const auto about = layout.description();
    float y = about.top + drawRating(left, about.top - 14, width, fade);
    const float step = typeMetrics(details_body_font_.Get()).line;
    const int lines = std::min(9, static_cast<int>((about.bottom - y) / std::max(1.0f, step)));
    if (lines > 0) {
        if (info && !info->description.empty()) paragraph(info->description, left, y, width, details_body_font_.Get(), gray(0.80f, fade), lines);
        else if (!info && context_->preview_waiting) drawSkeleton(D2D1::RectF(left, y, left + width, about.bottom), std::min(lines, 5), step, fade);
        else if (info && !info->genres.empty()) paragraph(info->genres, left, y, width, details_body_font_.Get(), palette::muted(fade), 2);
    }

    // Launching: everything but the box steps back.
    const float launch = smoothFade(context_->launch_progress);
    if (launch > 0.001f) {
        const OwnColours own(*this);
        brush(D2D1::ColorF(0.008f, 0.012f, 0.016f, launch * 0.82f));
        target_->FillRectangle(D2D1::RectF(0, 0, viewport_.width, viewport_.height), solid_.Get());
    }
    drawFocusedBox(card, fade, true);
}

// `showcase`: on Gablota, in its place there.
void Renderer::drawFocusedBox(const GameCard& card, float fade, bool medium, const showcase_layout::Layout* showcase) {
    const auto& game = card.game;
    const auto kind = big_box::kindOf(activePlatformName(game), game.rom, showcase ? library_view::Box::automatic : library_view::boxOf(context_->library_options));
    const float launch = smoothFade(context_->launch_progress);
    const auto state = context_->big_box && context_->big_box->key == gameKey(game) ? *context_->big_box : big_box::State{};
    auto shape = boxShape(gameKey(game), kind);
    const auto rest = showcase ? showcase->box(shape.kind, shape.aspect) : big_box::place(context_->library_options, viewport_.width, viewport_.height, context_->album_slanted, shape.kind, shape.aspect);
    shape.rest = rest.bottom - rest.top;
    const float grow = 1 + 0.03f * launch - 0.05f * (1 - fade), cx = (rest.left + rest.right) * 0.5f;
    const float hw = (rest.right - rest.left) * 0.5f * grow, h = (rest.bottom - rest.top) * grow;
    const auto front = D2D1::RectF(cx - hw, rest.bottom - h, cx + hw, rest.bottom);
    if (!showcase && !flipped() && createShelfResources() && shelf_glow_) { // A soft light on the wall behind it.
        const float reach = h * 0.95f, middle = rest.bottom - h * 0.5f;
        shelf_glow_->SetCenter({cx, middle}); shelf_glow_->SetRadiusX(reach * 1.25f); shelf_glow_->SetRadiusY(reach);
        shelf_glow_->SetOpacity(fade * (1 - launch));
        target_->FillRectangle(D2D1::RectF(cx - reach * 1.25f, middle - reach, cx + reach * 1.25f, middle + reach), shelf_glow_.Get());
    }
    const bool behind = game_case::bareDisc(kind);
    if (medium && behind) drawBoxMedium(card, kind, front, state, fade, showcase ? showcase->mediumRight() : 0);
    drawBoxInRound(card, shape, front, state.shownYaw(), state.shownPitch(), fade);
    if (medium && !behind) drawBoxMedium(card, kind, front, state, fade, showcase ? showcase->mediumRight() : 0);
}
