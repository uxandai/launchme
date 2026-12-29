// Cartridges, game cards and diskettes on screen: beside the boxes of Coverflow and Big Box, and in the
// installer. What they are made of and how the light falls on them: media_relief.hpp. Here
// the pictures of it are kept, and the labels drawn.
#include "game_case_view.hpp"
#include "package_look.hpp"
#include "recomps_view.hpp"
#include "renderer.hpp"

#ifdef __APPLE__
#include <launchme_d2d.h>
#endif

#include <algorithm>
#include <chrono>
#include <cmath>

using media_relief::Shape;
using Microsoft::WRL::ComPtr;
using palette::gray;

namespace {
constexpr float lean_steps = 40; // A lean is rounded to these: a hand at rest makes no new picture.
constexpr size_t most_images = 14, most_reliefs = 2;
}

// The pictures of a thing leaning so far, as large as it is shown. A leaning one takes its own last picture's
// place, or one nothing has shown for the longest.
Renderer::MediumImage* Renderer::mediumImage(Shape shape, media_relief::Tint tint, float size, float lean_x, float lean_y) {
    const int side = size <= 230 ? 224 : size <= 460 ? 448 : 640;
    const int x = static_cast<int>(std::lround(lean_x * lean_steps)), y = static_cast<int>(std::lround(lean_y * lean_steps));
    const auto channel = [](float v) { return static_cast<uint32_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255)); };
    const uint32_t colour = channel(tint.r) << 16 | channel(tint.g) << 8 | channel(tint.b);
    MediumImage* same = nullptr;
    for (auto& image : medium_images_) {
        if (image.shape != shape || image.side != side || image.tint != colour) continue;
        if (image.lean_x == x && image.lean_y == y) { image.used = frame_seq_; return &image; }
        if (image.used != frame_seq_) same = &image;
    }
    auto relief = std::find_if(medium_reliefs_.begin(), medium_reliefs_.end(), [&](const auto& one) { return one.first == std::pair(shape, side); });
    if (relief == medium_reliefs_.end()) {
        if (medium_reliefs_.size() >= most_reliefs) medium_reliefs_.erase(medium_reliefs_.begin());
        medium_reliefs_.emplace_back(std::pair(shape, side), media_relief::build(shape, side));
        relief = medium_reliefs_.end() - 1;
    }
    media_relief::light(relief->second, shape, tint, static_cast<float>(x) / lean_steps, static_cast<float>(y) / lean_steps, medium_sheet_);
    const auto size_px = D2D1::SizeU(static_cast<UINT32>(relief->second.w), static_cast<UINT32>(relief->second.h));
    const auto properties = D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    if (!same) {
        if (medium_images_.size() >= most_images) medium_images_.erase(std::min_element(medium_images_.begin(), medium_images_.end(), [](const auto& a, const auto& b) { return a.used < b.used; }));
        MediumImage fresh{shape, side, colour};
        if (FAILED(gpu_bitmap::create(target_.Get(), size_px, medium_sheet_.body.data(), size_px.width * 4, properties, fresh.body.GetAddressOf())) ||
            FAILED(gpu_bitmap::create(target_.Get(), size_px, medium_sheet_.over.data(), size_px.width * 4, properties, fresh.over.GetAddressOf()))) return nullptr;
        medium_images_.push_back(std::move(fresh));
        same = &medium_images_.back();
    } else {
        same->body->CopyFromMemory(nullptr, medium_sheet_.body.data(), size_px.width * 4);
        same->over->CopyFromMemory(nullptr, medium_sheet_.over.data(), size_px.width * 4);
    }
    same->lean_x = x; same->lean_y = y; same->used = frame_seq_;
    return same;
}

// The thing in 3D, its foot at the foot of `r`: the print on its face, its relief and what it is made of are three pictures
// the box's own shader reads (box3d_model.hpp, Make::medium).
bool Renderer::drawMediumInRound(Shape shape, D2D1_RECT_F r, media_relief::Tint tint, const std::function<void(D2D1_RECT_F)>& label) {
    const auto& stand = *medium_stand_;
    const float height = r.bottom - r.top, rest = stand.rest > 0 ? stand.rest : height;
    if (!boxesIn3d() || rest < 8 || stand.alpha < 0.003f) return false;
    const auto size = media_relief::measure(shape);
    auto& faces = medium_faces_;
    static uint64_t prints = 0; // Never the same twice, also after the target was lost.
    const auto properties = D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
    if (faces.target != target_.Get() || faces.shape != shape || !faces.relief) {
        faces = {};
        auto& [of, making] = medium_made_;
        const auto ready = [&] { return making.valid() && making.wait_for(std::chrono::seconds(0)) == std::future_status::ready; };
        if (making.valid() && of != shape && !ready()) { ui_animating_ = true; return true; } // The last one's first: waiting for it would hold the frame.
        if (of != shape || !making.valid()) { of = shape; making = std::async(std::launch::async, [shape] { return box3d::surface(shape, 1024); }); }
#ifndef LAUNCHME_UI_TEST
        if (!ready()) { ui_animating_ = true; return true; } // It comes in a moment.
#endif
        const auto made = making.get();
        const auto pixels = D2D1::SizeU(static_cast<UINT32>(made.width), static_cast<UINT32>(made.height));
        if (made.width < 1 || FAILED(gpu_bitmap::create(target_.Get(), pixels, made.relief.data(), pixels.width * 4, properties, faces.relief.GetAddressOf())) ||
            FAILED(gpu_bitmap::create(target_.Get(), pixels, made.material.data(), pixels.width * 4, properties, faces.material.GetAddressOf()))) { faces = {}; return false; }
        faces.target = target_.Get(); faces.shape = shape;
    }
    if (faces.key != stand.key || !faces.print) {
        // In the units it is shown in, so that words on its label have their usual size.
        const float px = std::clamp(rest * viewport_.scale * 1.3f, 320.0f, 1400.0f), k = px / rest, mm = rest / size.h;
        const float w = std::round(px * size.w / size.h), h = std::round(px);
        const auto place = media_relief::label(shape);
        constexpr float under = 0.3f; // Its edges lie under the frame.
        const auto paper = D2D1::RectF(std::max(0.0f, (place.left - under) * mm), std::max(0.0f, (place.top - under) * mm),
                                       std::min(size.w, place.right + under) * mm, std::min(size.h, place.bottom + under) * mm);
        faces.print = paintFace(w, h, [&] {
            target_->Clear(D2D1::ColorF(0.118f, 0.118f, 0.125f, 1));
            target_->SetTransform(D2D1::Matrix3x2F::Scale(k, k));
            if (stand.scan && stand.scan->bitmap) target_->DrawBitmap(stand.scan->bitmap.Get(), paper, 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
            else label(paper);
            target_->SetTransform(D2D1::Matrix3x2F::Identity());
        });
        if (!faces.print) { faces = {}; return false; }
        faces.key = stand.key;
        faces.version = ++prints;
#ifdef _WIN32
        ComPtr<ID2D1DeviceContext> context;
        if (SUCCEEDED(target_.As(&context))) {
            const auto copy = [&](ID2D1Bitmap* from, ComPtr<ID2D1Bitmap1>& to) {
                const auto own = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
                if (FAILED(gpu_bitmap::create(context.Get(), from->GetPixelSize(), nullptr, 0, own, to.ReleaseAndGetAddressOf())) || FAILED(to->CopyFromBitmap(nullptr, from, nullptr))) to.Reset();
            };
            copy(faces.print.Get(), faces.print1);
            if (!faces.relief1) copy(faces.relief.Get(), faces.relief1);
            if (!faces.material1) copy(faces.material.Get(), faces.material1);
        }
#endif
    }
    const auto shell = stand.shell.value_or(tint);
    box3d::Pose pose;
    pose.make = box3d::Make::medium;
    pose.thing = shape;
    pose.height = rest * viewport_.scale; pose.width = pose.height * size.w / size.h; pose.depth = pose.height * box3d::thickness(shape) / size.h;
    pose.yaw = stand.yaw; pose.pitch = stand.pitch;
    pose.eye = std::max(pose.width, pose.height) * 3.4f;
    pose.plastic[0] = shell.r; pose.plastic[1] = shell.g; pose.plastic[2] = shell.b;
    pose.clear = shape == Shape::gbc ? 0.95f : 0;
    pose.light = 0.14f * std::sin(elapsed_ * 0.35f);
    pose.floor = stand.floor;
    const auto frame = box3d::frame(pose);
    ID2D1Bitmap* picture = nullptr;
#ifdef _WIN32
    ComPtr<ID2D1DeviceContext> context;
    if (faces.print1 && faces.relief1 && faces.material1 && SUCCEEDED(target_.As(&context)))
        picture = medium3d_.render(device3d(), context.Get(), {faces.print1.Get(), faces.relief1.Get(), faces.material1.Get()}, pose, faces.version);
#elif defined(__APPLE__)
    const auto pixels = D2D1::SizeU(static_cast<UINT32>(frame.width), static_cast<UINT32>(frame.height));
    if (medium_picture_ && (medium_picture_->GetPixelSize().width != pixels.width || medium_picture_->GetPixelSize().height != pixels.height)) medium_picture_.Reset();
    if (!medium_picture_) gpu_bitmap::create(target_.Get(), pixels, nullptr, 0, properties, medium_picture_.GetAddressOf());
    if (medium_picture_ && LaunchmeDrawBox(pose, {faces.print.Get(), faces.relief.Get(), faces.material.Get()}, faces.version, medium_picture_.Get(), 1)) picture = medium_picture_.Get();
#endif
    if (!picture) return false;
    const float scale = height / pose.height, dw = frame.width * scale, dh = frame.height * scale;
    const float cx = (r.left + r.right) * 0.5f, cy = (r.top + r.bottom) * 0.5f + frame.lift * scale;
    if (stand.floor > 0) { // A soft shadow on the floor under it.
        const float w = r.right - r.left;
        softEllipse({cx, r.bottom + height * 0.012f}, w * 0.68f, height * 0.056f, 0.42f * stand.alpha, 0.35f);
    }
    target_->DrawBitmap(picture, D2D1::RectF(cx - dw * 0.5f, cy - dh * 0.5f, cx + dw * 0.5f, cy + dh * 0.5f), stand.alpha, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    return true;
}

// The thing in its rectangle (of its own proportions). `label` draws the sticker's print into the place it is given.
void Renderer::drawMedium(Shape shape, D2D1_RECT_F r, float alpha, float lean_x, float lean_y, media_relief::Tint tint, const std::function<void(D2D1_RECT_F)>& label) {
    const OwnColours own(*this);
    const float w = r.right - r.left, h = r.bottom - r.top;
    if (w < 4 || h < 4 || alpha < 0.003f) return;
    if (medium_stand_ && drawMediumInRound(shape, r, tint, label)) return;
    auto* const image = mediumImage(shape, tint, std::max(w, h) * viewport_.scale, std::clamp(lean_x, -1.0f, 1.0f), std::clamp(lean_y, -1.0f, 1.0f));
    if (!image) return;
    const float unit = std::max(w, h) / 100;
    const auto shade = D2D1::RectF(r.left + unit * (1 - 1.6f * lean_x), r.top + unit * (2 - 1.6f * lean_y), r.right + unit * (1 - 1.6f * lean_x), r.bottom + unit * (1 - 1.6f * lean_y));
    softShadow(shade, 3 * unit, 5 * unit, 3 * unit, 0.60f * alpha);
    // The label shows through its hole in the body, its edges hidden under the frame.
    const auto size = media_relief::measure(shape); const auto place = media_relief::label(shape);
    const float mm = w / size.w, under = 0.3f * mm;
    label(D2D1::RectF(std::max(r.left + mm, r.left + place.left * mm - under), std::max(r.top + 0.4f * mm, r.top + place.top * mm - under),
                      std::min(r.right - mm, r.left + place.right * mm + under), std::min(r.bottom - 0.4f * mm, r.top + place.bottom * mm + under)));
    const float rim = media_relief::margin(shape) * mm; // Round the face, its side.
    const auto whole = D2D1::RectF(r.left - rim, r.top - rim, r.right + rim, r.bottom + rim);
    target_->DrawBitmap(image->body.Get(), whole, alpha, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    target_->DrawBitmap(image->over.Get(), whole, alpha, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
}

// Handwriting along a line, as large as the strip lets it be.
void Renderer::penLine(const std::wstring& words, D2D1_RECT_F strip, float alpha) {
    D2D1_MATRIX_3X2_F base{}; target_->GetTransform(&base);
    const float factor = std::max(0.1f, (strip.bottom - strip.top) * 0.66f / 23); // cd_pen_font_ is 23 px.
    target_->SetTransform(D2D1::Matrix3x2F::Rotation(-1.5f) * D2D1::Matrix3x2F::Scale(factor, factor) * D2D1::Matrix3x2F::Translation(strip.left, (strip.top + strip.bottom) * 0.5f) * base);
    textLine(words, 0, 0, (strip.right - strip.left) / factor, cd_pen_font_.Get(), D2D1::ColorF(0.08f, 0.16f, 0.40f, 0.92f * alpha));
    target_->SetTransform(base);
}

// A diskette: the cover printed on its paper label, the game's name in ballpoint. `light`: 0..1, where the lamp is.
void Renderer::drawFloppyDisk(D2D1_RECT_F r, float alpha, float light, Cover* art, bool frozen, const std::wstring& name, Shape shape) {
    drawMedium(shape, r, alpha, (light - 0.5f) * 1.6f, 0, media_relief::plastic(shape), [&](D2D1_RECT_F paper) {
        brush(D2D1::ColorF(0.94f, 0.935f, 0.91f, alpha)); target_->FillRectangle(paper, solid_.Get());
        const float w = paper.right - paper.left, h = paper.bottom - paper.top;
        const auto rule = [&](float y, float left) { line(left, y, paper.right - w * 0.035f, y, D2D1::ColorF(0.55f, 0.66f, 0.82f, 0.55f * alpha), std::max(0.7f, w / 260)); };
        const bool wide = shape == Shape::floppy525; // Its label is a strip: the print beside the name.
        const float margin = wide ? h * 0.08f : w * 0.035f;
        const auto print = wide ? D2D1::RectF(paper.left + margin, paper.top + margin, paper.left + h * 1.25f, paper.bottom - margin)
                                : D2D1::RectF(paper.left + margin, paper.top + margin, paper.right - margin, paper.top + h * 0.74f);
        brush(D2D1::ColorF(0.17f, 0.22f, 0.32f, alpha)); target_->FillRectangle(print, solid_.Get());
        if (art && art->bitmap) fillImage(*art, print, 0, medium_stand_ ? alpha : alpha * reveal(*art), frozen);
        if (wide) {
            const float left = print.right + margin * 1.5f;
            brush(D2D1::ColorF(0.86f, 0.33f, 0.18f, alpha)); target_->FillRectangle(D2D1::RectF(left, paper.top + margin, paper.right - margin, paper.top + h * 0.24f), solid_.Get());
            for (const float at : {0.55f, 0.76f}) rule(paper.top + h * at, left);
            penLine(name, D2D1::RectF(left, paper.top + h * 0.28f, paper.right - margin, paper.top + h * 0.58f), alpha);
        } else {
            for (int i = 1; i <= 2; ++i) rule(print.bottom + (paper.bottom - print.bottom) * static_cast<float>(i) / 3, paper.left + margin);
            penLine(name, D2D1::RectF(paper.left + margin * 1.6f, print.bottom, paper.right - margin, paper.bottom), alpha);
        }
    });
}

// A game card (Switch, DS, 3DS, Vita: the console's band with its logo, the art, the product code) or an older
// console's cartridge, its label the game's art from edge to edge.
void Renderer::drawGameCartridge(D2D1_RECT_F r, float alpha, const game_case::Kind& kind, const std::wstring& platform, Cover* art, bool frozen, const std::wstring& name,
                                 float lean_x, float lean_y) {
    if (kind.shape == Shape::floppy35 || kind.shape == Shape::floppy525) { drawFloppyDisk(r, alpha, 0.5f + lean_x / 1.6f, art, frozen, name, kind.shape); return; }
    if (kind.shape == Shape::umd) { drawUmd(r, alpha, lean_x, lean_y, art, frozen, name); return; }
    const bool card = kind.shape == Shape::card || kind.shape == Shape::ds, red = kind.style == game_case::Style::switch2;
    auto tint = media_relief::plastic(kind.shape);
    if (card) { const auto shell = package_look::of(kind).card; tint = {shell.r, shell.g, shell.b}; }
    drawMedium(kind.shape, r, alpha, lean_x, lean_y, tint, [&](D2D1_RECT_F rect) {
        const float w = rect.right - rect.left, h = rect.bottom - rect.top;
        const float band_bottom = rect.top + (card ? h * (red ? 0.27f : 0.24f) : 0), code_top = rect.bottom - (card ? h * 0.125f : 0);
        brush(gray(0.10f, alpha)); target_->FillRectangle(rect, solid_.Get());
        const auto picture = D2D1::RectF(rect.left, band_bottom, rect.right, code_top);
        if (art && art->bitmap) fillImage(*art, picture, 0, medium_stand_ ? alpha : alpha * reveal(*art), frozen);
        else text(name, picture.left + w * 0.05f, picture.top + (picture.bottom - picture.top) * 0.30f, w * 0.90f, (picture.bottom - picture.top) * 0.5f, menu_font_.Get(), gray(0.92f, alpha));
        if (!card) return;
        if (auto* band = packageBand(kind, platform, w / std::max(1.0f, band_bottom - rect.top), package_look::Band::card))
            target_->DrawBitmap(band, D2D1::RectF(rect.left, rect.top, rect.right, band_bottom), alpha, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        brush(gray(0.035f, alpha)); target_->FillRectangle(D2D1::RectF(rect.left, code_top, rect.right, rect.bottom), solid_.Get());
        if (!menu_font_ || name.empty()) return;
        // A product code in Nintendo's form, made from the game's name ("LA-H-CELES-EUR").
        std::wstring letters;
        for (const wchar_t c : name) {
            if (letters.size() >= 5) break;
            if (c >= L'a' && c <= L'z') letters += static_cast<wchar_t>(c - L'a' + L'A');
            else if (c >= L'A' && c <= L'Z') letters += c;
        }
        while (letters.size() < 5) letters += L'A';
        const std::wstring code = kind.style == game_case::Style::switch2 ? L"LB-" + letters + L"-EUR-0" : L"LA-H-" + letters + L"-EUR";
        const float strip = rect.bottom - code_top;
        const float scale = std::min(strip * 0.62f / menu_font_->GetFontSize(), w * 0.80f / std::max(1.0f, textAdvance(code, menu_font_.Get())));
        D2D1_MATRIX_3X2_F base{}; target_->GetTransform(&base);
        target_->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale) * D2D1::Matrix3x2F::Translation((rect.left + rect.right) * 0.5f, code_top + strip * 0.5f) * base);
        textLine(code, -w * 0.5f / scale, 0, w / scale, menu_font_.Get(), gray(0.93f, alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
        target_->SetTransform(base);
    });
}

// The PSP's disc in its shell: the art through the window round a white hub.
void Renderer::drawUmd(D2D1_RECT_F r, float alpha, float lean_x, float lean_y, Cover* art, bool frozen, const std::wstring& name) {
    drawMedium(Shape::umd, r, alpha, lean_x, lean_y, media_relief::plastic(Shape::umd), [&](D2D1_RECT_F rect) {
        const auto centre = D2D1::Point2F((rect.left + rect.right) * 0.5f, (rect.top + rect.bottom) * 0.5f);
        const float radius = (rect.right - rect.left) * 0.5f;
        const auto circle = [&](float share) { return D2D1::Ellipse(centre, radius * share, radius * share); };
        brush(gray(0.055f, alpha)); target_->FillEllipse(circle(1), solid_.Get());
        brush(gray(0.86f, alpha)); target_->FillEllipse(circle(0.955f), solid_.Get());
        if (art && art->bitmap) {
            const float reach = radius * 0.955f;
            fillImage(*art, D2D1::RectF(centre.x - reach, centre.y - reach, centre.x + reach, centre.y + reach), reach, medium_stand_ ? alpha : alpha * reveal(*art), frozen);
        }
        brush(gray(0.05f, 0.35f * alpha)); target_->DrawEllipse(circle(0.945f), solid_.Get(), radius * 0.02f);
        // The hub under its cap, with the name of the thing on it.
        brush(gray(0, 0.22f * alpha)); target_->FillEllipse(D2D1::Ellipse({centre.x, centre.y + radius * 0.018f}, radius * 0.505f, radius * 0.505f), solid_.Get());
        brush(gray(0.955f, alpha)); target_->FillEllipse(circle(0.49f), solid_.Get());
        brush(gray(0.78f, alpha)); target_->DrawEllipse(circle(0.485f), solid_.Get(), std::max(0.7f, radius * 0.008f));
        const std::wstring mark = L"UMD";
        const float factor = radius * 0.62f / std::max(1.0f, textAdvance(mark, menu_font_.Get()));
        D2D1_MATRIX_3X2_F base{}; target_->GetTransform(&base);
        target_->SetTransform(D2D1::Matrix3x2F::Scale(factor, factor) * D2D1::Matrix3x2F::Translation(centre.x, centre.y) * base);
        textLine(mark, -radius / factor, 0, 2 * radius / factor, menu_font_.Get(), D2D1::ColorF(0.17f, 0.24f, 0.55f, alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
        target_->SetTransform(base);
        if (!(art && art->bitmap) && !name.empty()) textLine(name, centre.x - radius * 0.7f, centre.y + radius * 0.70f, radius * 1.4f, settings_body_font_.Get(), gray(0.15f, alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
    });
}

// The installer's: its label comes up as the game's file goes in. `size`: half of the room it has.
void Renderer::drawInstallMedium(float cx, float cy, float size, Shape shape, uint32_t tone, float printed, float lean_x, float lean_y, Cover* art) {
    // The same area for every console, whatever its proportions.
    const float aspect = media_relief::aspect(shape), h = size * 1.86f / std::sqrt(aspect), w = h * aspect;
    MediumStand stand; // In 3D it turns to the pointer.
    stand.yaw = -0.30f + lean_x * 0.45f; stand.pitch = 0.07f - lean_y * 0.25f; stand.rest = h;
    stand.key = "install|" + std::to_string(tone) + "|" + std::to_string(static_cast<int>(printed * 100)) + "|" + std::to_string(reinterpret_cast<uintptr_t>(art ? art->bitmap.Get() : nullptr));
    medium_stand_ = stand;
    struct Done { std::optional<MediumStand>& stand; ~Done() { stand.reset(); } } done{medium_stand_};
    if (shape == Shape::umd) { drawUmd(D2D1::RectF(cx - w * 0.5f, cy - h * 0.5f, cx + w * 0.5f, cy + h * 0.5f), 1, lean_x, lean_y, printed > 0.004f ? art : nullptr, false, {}); return; }
    auto tint = media_relief::plastic(shape);
    if (shape == Shape::card && tone == recomps_ui::consoleTone("switch2")) tint = {0.90f, 0.13f, 0.16f};
    drawMedium(shape, D2D1::RectF(cx - w * 0.5f, cy - h * 0.5f, cx + w * 0.5f, cy + h * 0.5f), 1, lean_x, lean_y, tint, [&](D2D1_RECT_F rect) {
        const auto c = D2D1::ColorF(tone);
        brush(D2D1::ColorF(c.r * 0.72f, c.g * 0.72f, c.b * 0.72f)); target_->FillRectangle(rect, solid_.Get());
        brush(gray(1, 0.10f)); target_->FillRectangle(D2D1::RectF(rect.left, rect.top + (rect.bottom - rect.top) * 0.74f, rect.right, rect.bottom), solid_.Get());
        if (art && art->bitmap && printed > 0.004f) fillImage(*art, rect, 0, printed);
    });
}
