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
uint32_t stableHash(std::string_view text) {
    uint32_t h = 2166136261u;
    for (const unsigned char c : text) h = (h ^ c) * 16777619u;
    return h;
}
std::wstring catalogCode(const game_case::Kind& kind, uint32_t hash) {
    using game_case::Style;
    const wchar_t* prefix = L"PC";
    switch (kind.style) {
    case Style::ps1: prefix = L"SLES"; break;
    case Style::ps2: prefix = L"SLES"; break;
    case Style::ps3: prefix = L"BLES"; break;
    case Style::ps4: prefix = L"CUSA"; break;
    case Style::ps5: prefix = L"PPSA"; break;
    case Style::psp: prefix = L"ULES"; break;
    case Style::vita: prefix = L"PCSB"; break;
    case Style::switch1: prefix = L"LA-H"; break;
    case Style::switch2: prefix = L"LB-H"; break;
    case Style::wii: prefix = L"RVL"; break;
    case Style::wii_u: prefix = L"WUP"; break;
    case Style::gamecube: prefix = L"DOL"; break;
    case Style::ds: prefix = L"NTR"; break;
    case Style::n3ds: prefix = L"CTR"; break;
    case Style::xbox: case Style::xbox360: case Style::xbox_one: case Style::xbox_series: prefix = L"XBX"; break;
    default: prefix = kind.package == game_case::Package::big_box ? L"BOX" : L"PC"; break;
    }
    wchar_t buf[32]{};
    swprintf_s(buf, L"%ls-%05u", prefix, hash % 100000u);
    return buf;
}
struct PegiLook { const wchar_t* age; D2D1_COLOR_F colour; };
PegiLook pegiOf(std::wstring_view genres, uint32_t hash) {
    std::wstring low;
    low.reserve(genres.size());
    for (const wchar_t c : genres) low += (c >= L'A' && c <= L'Z') ? static_cast<wchar_t>(c - L'A' + L'a') : c;
    const auto has = [&](std::wstring_view word) { return low.find(word) != std::wstring::npos; };
    if (has(L"horror") || has(L"shooter") || has(L"strzel") || has(L"gore") || has(L"survival"))
        return {L"18", D2D1::ColorF(0.84f, 0.14f, 0.16f, 1)};
    if (has(L"action") || has(L"akcj") || has(L"fighting") || has(L"bijaty") || has(L"rpg") || has(L"hack"))
        return {L"16", D2D1::ColorF(0.92f, 0.45f, 0.10f, 1)};
    if (has(L"puzzle") || has(L"logicz") || has(L"sport") || has(L"racing") || has(L"wyścig") || has(L"family") || has(L"platform"))
        return {L"7", D2D1::ColorF(0.42f, 0.72f, 0.18f, 1)};
    if (has(L"adventure") || has(L"przygod") || has(L"strateg") || has(L"simul") || has(L"indie"))
        return {L"12", D2D1::ColorF(0.92f, 0.62f, 0.10f, 1)};
    static constexpr PegiLook fallback[] = {
        {L"7", {0.42f, 0.72f, 0.18f, 1}},
        {L"12", {0.92f, 0.62f, 0.10f, 1}},
        {L"16", {0.92f, 0.45f, 0.10f, 1}},
    };
    return fallback[hash % 3];
}
const wchar_t* mediaSpecLabel(const game_case::Kind& kind) {
    using game_case::Style;
    if (kind.media == game_case::Media::floppy) return L"DISK";
    if (kind.media == game_case::Media::cartridge) {
        if (kind.style == Style::switch1 || kind.style == Style::switch2 || kind.style == Style::ds ||
            kind.style == Style::n3ds || kind.style == Style::vita) return L"GAME CARD";
        return L"CARTRIDGE";
    }
    if (kind.style == Style::ps3 || kind.style == Style::ps4 || kind.style == Style::ps5 ||
        kind.style == Style::xbox_one || kind.style == Style::xbox_series || kind.style == Style::blu_ray) return L"BLU-RAY";
    if (kind.style == Style::ps1 || kind.style == Style::cd) return L"CD-ROM";
    if (kind.style == Style::psp) return L"UMD";
    return L"DVD-ROM";
}
const wchar_t* eraSpecLabel(const game_case::Kind& kind) {
    using game_case::Style;
    switch (kind.style) {
    case Style::ps5: case Style::xbox_series: case Style::switch2: return L"4K HDR";
    case Style::ps3: case Style::ps4: case Style::xbox360: case Style::xbox_one: case Style::switch1: case Style::wii_u: return L"HD 1080p";
    case Style::ps2: case Style::xbox: case Style::gamecube: case Style::wii: return L"DOLBY";
    default: return kind.media == game_case::Media::cartridge ? L"STEREO" : L"HD";
    }
}
}

void Renderer::setCaseBack(const std::string& key, ImageBytes pixels) {
    if (key != case_back_key_ || !pixels || pixels->empty()) { case_back_ = {}; case_back_key_ = key; }
    if (!pixels || pixels->empty() || case_back_.pixels == pixels) return;
    case_back_ = {};
    case_back_.pixels = std::move(pixels);
    case_back_.short_edge = 1536;
    createBitmap(case_back_);
}

void Renderer::setCaseFront(const std::string& key, ImageBytes pixels) {
    if (key != case_front_key_ || !pixels || pixels->empty()) { case_front_ = {}; case_front_key_ = key; }
    if (!pixels || pixels->empty() || case_front_.pixels == pixels) return;
    case_front_ = {};
    case_front_.pixels = std::move(pixels);
    case_front_.short_edge = 1536;
    createBitmap(case_front_);
}

bool Renderer::caseScansDecoding(const std::string& key) const {
    const auto due = [&](const Cover& scan, const std::string& of) { return of == key && scan.pixels && !scan.bitmap && scan.decoding; };
    // The back is out of sight; without a front it says the box's proportions.
    const bool front = case_front_key_ == key && case_front_.loaded();
    return due(case_front_, case_front_key_) || (!front && due(case_back_, case_back_key_)) || due(case_side_, case_side_key_) || due(case_medium_, case_medium_key_);
}

void Renderer::setCaseSide(const std::string& key, ImageBytes pixels) {
    if (key != case_side_key_ || !pixels || pixels->empty()) { case_side_ = {}; case_side_key_ = key; }
    if (!pixels || pixels->empty() || case_side_.pixels == pixels) return;
    case_side_ = {};
    case_side_.pixels = std::move(pixels);
    case_side_.short_edge = 512;
    createBitmap(case_side_);
}

void Renderer::setCaseMedium(const std::string& key, ImageBytes pixels, std::optional<media_relief::Tint> shell) {
    if (key != case_medium_key_ || !pixels || pixels->empty()) { case_medium_ = {}; case_medium_key_ = key; case_medium_shell_.reset(); }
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
    if (kind.style != game_case::Style::big_box) return {kind, game_case::aspect(kind), big_box::thickness(kind)};
    const auto ratio = [&](const Cover& scan, const std::string& of) {
        if (of != key || !scan.bitmap) return 0.0f;
        const auto size = scan.bitmap->GetSize();
        return size.height > 1 ? size.width / size.height : 0.0f;
    };
    const auto printed = [&](const auto& of) { return selected_ < of.size() ? package_look::ratio(of[selected_].bitmap.Get()) : 0.0f; };
    const float cover = printed(covers_), poster = printed(posters_); // As caseFaces picks between them.
    const auto shape = game_case::scanned(kind, big_box::thickness(kind), ratio(case_front_, case_front_key_), ratio(case_back_, case_back_key_),
                                          ratio(case_side_, case_side_key_), context_->showcase || library_view::boxOf(context_->library_options) != library_view::Box::big_box,
                                          package_look::preferCover(cover, poster, game_case::aspect(kind), false) ? cover : poster);
    return {shape.kind, shape.aspect, shape.depth};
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

// The three printed faces of the focused game's case, drawn again independently only when what each shows changes.
bool Renderer::caseFaces(const GameCard& card, const game_case::Kind& kind, float aspect, float depth_of_height, float yaw) {
    const auto& game = card.game;
    const auto key = gameKey(game);
    Cover* cover = selected_ < covers_.size() && covers_[selected_].bitmap ? &covers_[selected_] : nullptr;
    Cover* poster = selected_ < posters_.size() && posters_[selected_].bitmap ? &posters_[selected_] : nullptr;
    const float cover_r = cover ? package_look::ratio(cover->bitmap.Get()) : 0.0f;
    const float poster_r = poster ? package_look::ratio(poster->bitmap.Get()) : 0.0f;
    const bool scan_first = package_look::scanFirst(kind);
    Cover* art = package_look::preferCover(cover_r, poster_r, scan_first ? 1.0f : aspect, scan_first) ? cover : poster;
    const bool box_scan = scan_first && art == cover && package_look::square(cover_r);
    Cover* front_art = case_front_key_ == key && case_front_.bitmap ? &case_front_ : nullptr;
    Cover* back_art = case_back_key_ == key && case_back_.bitmap ? &case_back_ : nullptr;
    Cover* logo = !back_art && selected_ < logos_.size() && logos_[selected_].bitmap ? &logos_[selected_] : nullptr;
    Cover* hero = !back_art && selected_ < heroes_.size() && heroes_[selected_].bitmap ? &heroes_[selected_] : nullptr;
    Cover* other_art = !back_art ? (art == cover ? poster : cover) : nullptr;
    Cover* side_art = case_side_key_ == key && case_side_.bitmap ? &case_side_ : nullptr;
    const bool frozen = sessionOf(game) == SessionState::frozen;
    const auto* info = context_->preview_waiting ? nullptr : context_->preview;
    const std::wstring_view description = info && !back_art ? std::wstring_view(info->description) : std::wstring_view{};
    const auto platform = game_case::platformOf(game);
    std::wstring back_meta;
    if (info && !back_art) back_meta = info->genres + L"|" + info->developer + L"|" + info->publisher + L"|" + info->release_date + L"|" + info->players;
    const bool want_rich_back = back_art != nullptr || detail_ >= 0.99f || std::cos(yaw) <= 0.40f;
    auto& faces = case_faces_;
    // Retain the previous print only for a late scan of this same game.
    const auto now = std::chrono::steady_clock::now();
    if (!moves() || faces.key != key || faces.target != target_.Get()) {
        faces.old_front.Reset(); faces.old_back.Reset(); faces.old_spine.Reset();
    } else if ((front_art && faces.front_art != front_art->bitmap.Get()) ||
               (side_art && faces.side_art != side_art->bitmap.Get()) ||
               (back_art && faces.back_art != back_art->bitmap.Get())) {
        faces.old_front = faces.front;
        faces.old_back = faces.back;
        faces.old_spine = faces.spine;
        faces.old_aspect = faces.aspect;
        faces.old_depth = faces.depth;
        faces.scan_start = now;
    }
    const bool blending = faces.old_front || faces.old_back || faces.old_spine;
    const float mix = blending ? smoothFade(std::clamp(std::chrono::duration<float>(now - faces.scan_start).count() / .20f, 0.f, 1.f)) : 1.f;
    if (mix < 1.f) ui_animating_ = true;
    const bool base_changed = blending || !faces.front || !faces.back || !faces.spine ||
                              faces.key != key || faces.style != kind.style || faces.platform != platform ||
                              faces.aspect != aspect || faces.depth != depth_of_height || faces.target != target_.Get();
    const bool front_dirty = base_changed || faces.art != (art ? art->bitmap.Get() : nullptr) ||
                             faces.front_art != (front_art ? front_art->bitmap.Get() : nullptr) ||
                             faces.installed != game.installed || faces.frozen != frozen;
    const bool spine_dirty = base_changed || faces.side_art != (side_art ? side_art->bitmap.Get() : nullptr) ||
                             faces.frozen != frozen;
    const bool back_dirty = base_changed || faces.back_art != (back_art ? back_art->bitmap.Get() : nullptr) ||
                            (want_rich_back && (!faces.back_detailed ||
                             faces.art != (art ? art->bitmap.Get() : nullptr) ||
                             faces.logo != (logo ? logo->bitmap.Get() : nullptr) ||
                             faces.hero != (hero ? hero->bitmap.Get() : nullptr) ||
                             faces.other_art != (other_art ? other_art->bitmap.Get() : nullptr) ||
                             faces.frozen != frozen || faces.description != description || faces.back_meta != back_meta));
    if (!front_dirty && !spine_dirty && !back_dirty) return true;
    faces.key = key;
    faces.art = art ? art->bitmap.Get() : nullptr;
    faces.front_art = front_art ? front_art->bitmap.Get() : nullptr;
    faces.style = kind.style;
    faces.back_art = back_art ? back_art->bitmap.Get() : nullptr;
    faces.side_art = side_art ? side_art->bitmap.Get() : nullptr;
    faces.logo = logo ? logo->bitmap.Get() : nullptr;
    faces.hero = hero ? hero->bitmap.Get() : nullptr;
    faces.other_art = other_art ? other_art->bitmap.Get() : nullptr;
    faces.installed = game.installed; faces.frozen = frozen; faces.description = description; faces.platform = platform; faces.back_meta = back_meta;
    faces.aspect = aspect; faces.depth = depth_of_height; faces.target = target_.Get();
    static uint64_t prints = 0; // Never the same twice, also after the target was lost: the 3D keeps its copies by it.
    faces.version = ++prints;
    const auto look = package_look::of(kind);
    // In 3D a plastic case's print runs on round its spine, as the insert under the film does; its rim is on the other three
    // sides. A flat case keeps the rim all round.
    const bool keep = kind.package != game_case::Package::big_box && !package_look::scanFirst(kind);
    const bool wrapped = keep && boxesIn3d();
    const float rim = keep ? boxBorder(look) : 0;
    const float tall = std::clamp(std::round(viewport_.height * viewport_.scale * 0.62f), 768.0f, 1200.0f);
    const float wide = std::round(tall * aspect);
    const auto paint = [&](ID2D1Bitmap* previous, float w, float h, const auto& draw) {
        return paintFace(w, h, [&] {
            draw(w, h);
            if (previous && mix < 1.f)
                target_->DrawBitmap(previous, D2D1::RectF(0, 0, w, h), 1.f - mix, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        });
    };
    const auto artBitmap = [&](Cover& image) { return frozen && grayBrush(image) ? image.gray_bitmap.Get() : image.bitmap.Get(); };
    // The game's art over a part of a face, as the shelf prints it (a square cover centred over its own blur).
    const auto print = [&](D2D1_RECT_F r, float face_aspect, float opacity) {
        if (!art) return;
        auto* bitmap = artBitmap(*art);
        const auto inset = package_look::fit(package_look::ratio(bitmap), face_aspect);
        if (!inset.x && !inset.y) {
            const auto source = perspective::cropTo(bitmap->GetSize(), face_aspect);
            target_->DrawBitmap(bitmap, r, opacity, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &source);
            return;
        }
        if (auto* blur = blurredArt(*art)) {
            const auto source = perspective::cropTo(blur->GetSize(), face_aspect);
            target_->DrawBitmap(blur, r, opacity * 0.85f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &source);
        }
        const float w = r.right - r.left, h = r.bottom - r.top;
        const auto inner = D2D1::RectF(r.left + w * inset.x, r.top + h * inset.y, r.right - w * inset.x, r.bottom - h * inset.y);
        target_->DrawBitmap(bitmap, inner, opacity, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    };

    // The front: the shelf's own package front, flat, with no lamp of its own (the 3D light is the lamp).
    if (front_dirty) {
    faces.front.Reset(); faces.front1.Reset(); faces.front_ver = ++prints;
    faces.front = paint(faces.old_front.Get(), wide, tall, [&](float w, float h) {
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
            const float place_aspect = (place.right - place.left) / std::max(1.0f, place.bottom - place.top);
            const auto inset = package_look::fit(package_look::ratio(bitmap), place_aspect);
            if (!inset.x && !inset.y) {
                const auto source = perspective::cropTo(bitmap->GetSize(), place_aspect);
                target_->DrawBitmap(bitmap, place, 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &source);
            } else {
                if (auto* blur = blurredArt(*front_art)) {
                    const auto source = perspective::cropTo(blur->GetSize(), place_aspect);
                    target_->DrawBitmap(blur, place, 0.85f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &source);
                }
                const float pw = place.right - place.left, ph = place.bottom - place.top;
                const auto inner = D2D1::RectF(place.left + pw * inset.x, place.top + ph * inset.y, place.right - pw * inset.x, place.bottom - ph * inset.y);
                target_->DrawBitmap(bitmap, inner, 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
            }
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
    }

    // The back: the box's own back scan when one was found, else a retail-styled composite back made
    // from the game's hero/screenshots, logo, genres, blurb, console specs, PEGI badge and EAN barcode.
    // While transitioning in facing front, paint a tiny placeholder so switching boxes stays at full framerate.
    if (back_dirty) {
    faces.back.Reset(); faces.back1.Reset(); faces.back_ver = ++prints;
    faces.back_detailed = want_rich_back;
    if (!want_rich_back) {
        faces.back = paint(faces.old_back.Get(), 64, 64, [&](float, float) {
            target_->Clear(D2D1::ColorF(0.05f, 0.055f, 0.07f, 1));
        });
    } else
    faces.back = paint(faces.old_back.Get(), wide, tall, [&](float w, float h) {
        const float m = rim * w;
        const auto place = D2D1::RectF(m, m, wrapped ? w : w - m, h - m);
        if (m > 0) target_->Clear(D2D1::ColorF(look.rim.r, look.rim.g, look.rim.b, 1));
        else target_->Clear(D2D1::ColorF(0.05f, 0.055f, 0.07f, 1));
        if (back_art) {
            auto* bitmap = artBitmap(*back_art);
            const auto source = perspective::cropTo(bitmap->GetSize(), (place.right - place.left) / (place.bottom - place.top));
            target_->DrawBitmap(bitmap, place, 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &source);
            return;
        }
        const float pw = (place.right - place.left) / (place.bottom - place.top) * 600.0f;
        const float ph = 600.0f;
        const float sx = (place.right - place.left) / pw, sy = (place.bottom - place.top) / ph;
        target_->PushAxisAlignedClip(place, D2D1_ANTIALIAS_MODE_ALIASED);
        target_->SetTransform(D2D1::Matrix3x2F::Scale(sx, sy) * D2D1::Matrix3x2F::Translation(place.left, place.top));

        // Base editorial paper backdrop tinted from hero/art blur + smooth vertical darkening vignette.
        brush(D2D1::ColorF(0.045f, 0.05f, 0.065f, 1));
        target_->FillRectangle(D2D1::RectF(0, 0, pw, ph), solid_.Get());
        if (Cover* bg = hero ? hero : art) {
            if (auto* blur = blurredArt(*bg)) {
                const auto source = perspective::cropTo(blur->GetSize(), pw / ph);
                target_->DrawBitmap(blur, D2D1::RectF(0, 0, pw, ph), 0.72f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &source);
            }
        }
        {
            const D2D1_GRADIENT_STOP stops[] = {
                {0.00f, D2D1::ColorF(0.02f, 0.025f, 0.035f, 0.50f)},
                {0.34f, D2D1::ColorF(0.02f, 0.025f, 0.035f, 0.76f)},
                {0.68f, D2D1::ColorF(0.015f, 0.02f, 0.03f, 0.88f)},
                {1.00f, D2D1::ColorF(0.012f, 0.015f, 0.022f, 0.96f)},
            };
            ComPtr<ID2D1GradientStopCollection> coll;
            ComPtr<ID2D1LinearGradientBrush> grad;
            if (SUCCEEDED(createStops(stops, 4, coll.GetAddressOf())) &&
                SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({0, 0}, {0, ph}), coll.Get(), grad.GetAddressOf())))
                target_->FillRectangle(D2D1::RectF(0, 0, pw, ph), grad.Get());
        }

        const uint32_t hash = stableHash(key.empty() ? "launchme" : key);
        const float margin = pw * 0.068f;
        const float inner_w = pw - 2 * margin;
        const bool has_brand = look.band > 0 || look.spine_head_always || look.mark > 0;
        const auto console = effectiveConsolePlatform(game);
        const D2D1_COLOR_F brand = has_brand ? look.band_colour :
                                   !console.empty() ? render_detail::platformColor(console) : D2D1::ColorF(0.14f, 0.18f, 0.26f, 1);
        const bool light_brand = package_look::brightness(brand) > 0.62f;
        const D2D1_COLOR_F brand_ink = has_brand ? look.band_ink : (light_brand ? gray(0.08f) : gray(0.96f));

        // 1. Top console header bar with platform mark and catalog code.
        constexpr float head_h = 34.0f;
        brush(brand);
        target_->FillRectangle(D2D1::RectF(0, 0, pw, head_h), solid_.Get());
        brush(gray(light_brand ? 0.0f : 1.0f, 0.14f));
        target_->FillRectangle(D2D1::RectF(0, head_h - 1.5f, pw, head_h), solid_.Get());
        const auto code = catalogCode(kind, hash);
        ComPtr<IDWriteTextFormat> micro_font, bold_small, body_small;
        font(micro_font, 9.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
        font(bold_small, 11.5f, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
        font(body_small, 12.2f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING);
        if (!platform.empty()) {
            if (hasPlatformMark(platform) && !light_brand)
                drawPlatformMark(platform, margin, head_h * 0.5f, 16.0f, inner_w * 0.55f, 0.96f, bold_small ? bold_small.Get() : settings_body_font_.Get());
            else
                textLine(platform, margin, head_h * 0.5f, inner_w * 0.55f, bold_small ? bold_small.Get() : settings_body_font_.Get(), brand_ink);
        }
        textLine(code, pw * 0.5f, head_h * 0.5f, pw * 0.5f - margin, micro_font ? micro_font.Get() : settings_body_font_.Get(), faded(brand_ink, 0.80f),
                 DWRITE_TEXT_ALIGNMENT_TRAILING);

        // 2. Hero screenshot + twin framed detail thumbnails (classic retail back collage).
        float y = head_h + 14.0f;
        const auto drawShot = [&](Cover* src, D2D1_RECT_F frame, float bias_x, float zoom) {
            brush(gray(0, 0.45f));
            target_->FillRectangle(D2D1::RectF(frame.left + 2, frame.top + 3, frame.right + 2, frame.bottom + 3), solid_.Get());
            brush(D2D1::ColorF(0.08f, 0.09f, 0.11f, 1));
            target_->FillRectangle(frame, solid_.Get());
            if (src && src->bitmap) {
                auto* bmp = artBitmap(*src);
                const auto sz = bmp->GetSize();
                const float fa = (frame.right - frame.left) / std::max(1.0f, frame.bottom - frame.top);
                auto crop = perspective::cropTo(sz, fa);
                if (zoom > 1.01f) {
                    const float cw = (crop.right - crop.left) / zoom, ch = (crop.bottom - crop.top) / zoom;
                    const float max_x = std::max(0.0f, sz.width - cw), max_y = std::max(0.0f, sz.height - ch);
                    const float lx = std::clamp(max_x * bias_x, 0.0f, max_x), ly = std::clamp(max_y * 0.35f, 0.0f, max_y);
                    crop = D2D1::RectF(lx, ly, lx + cw, ly + ch);
                }
                target_->DrawBitmap(bmp, frame, 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &crop);
            }
            brush(gray(1, 0.72f));
            target_->DrawRectangle(frame, solid_.Get(), 1.3f);
        };
        if (hero || art) {
            const float main_h = std::min(inner_w * 0.48f, 146.0f);
            const auto main_rect = D2D1::RectF(margin, y, margin + inner_w, y + main_h);
            drawShot(hero ? hero : art, main_rect, 0.5f, 1.0f);
            // Logo / title over bottom scrim of main banner, or just above if wide.
            const D2D1_GRADIENT_STOP scrim_stops[] = {{0, gray(0, 0.0f)}, {1, gray(0, 0.78f)}};
            ComPtr<ID2D1GradientStopCollection> sc;
            ComPtr<ID2D1LinearGradientBrush> sg;
            if (SUCCEEDED(createStops(scrim_stops, 2, sc.GetAddressOf())) &&
                SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({0, main_rect.top + main_h * 0.42f}, {0, main_rect.bottom}), sc.Get(), sg.GetAddressOf())))
                target_->FillRectangle(D2D1::RectF(main_rect.left + 1, main_rect.top + main_h * 0.42f, main_rect.right - 1, main_rect.bottom - 1), sg.Get());
            bool logo_drawn = false;
            if (logo) {
                const auto pixels = logo->bitmap->GetPixelSize();
                const auto source = logo->has_ink_bounds ? logo->ink_bounds : D2D1::RectF(0, 0, static_cast<float>(pixels.width), static_cast<float>(pixels.height));
                const float lw = source.right - source.left, lh = source.bottom - source.top;
                if (lw > 0 && lh > 0) {
                    const float f = std::min((inner_w - 24.0f) / lw, (main_h * 0.42f) / lh);
                    const float dw = lw * f, dh = lh * f;
                    drawLogo(*logo, D2D1::RectF(main_rect.left + 10.0f, main_rect.bottom - dh - 8.0f, main_rect.left + 10.0f + dw, main_rect.bottom - 8.0f), 1, source);
                    logo_drawn = true;
                }
            }
            if (!logo_drawn) {
                ComPtr<IDWriteTextFormat> title_fmt;
                font(title_fmt, 19.0f, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
                textLine(game.name, main_rect.left + 10.0f, main_rect.bottom - 18.0f, inner_w - 20.0f, title_fmt ? title_fmt.Get() : settings_heading_font_.Get(), gray(0.98f));
            }
            y += main_h + 9.0f;

            // Twin smaller framed screenshots right underneath.
            const float gap = 8.0f, thumb_w = (inner_w - gap) * 0.5f, thumb_h = std::min(thumb_w * 0.56f, 82.0f);
            Cover* shot_l = hero ? (art ? art : hero) : (other_art ? other_art : art);
            Cover* shot_r = hero ? hero : (other_art ? other_art : art);
            drawShot(shot_l, D2D1::RectF(margin, y, margin + thumb_w, y + thumb_h), hero && art ? 0.5f : 0.15f, hero && art ? 1.0f : 1.45f);
            drawShot(shot_r, D2D1::RectF(margin + thumb_w + gap, y, margin + inner_w, y + thumb_h), 0.85f, 1.45f);
            y += thumb_h + 13.0f;
        } else {
            y += paragraph(game.name, margin, y, inner_w, settings_heading_font_.Get(), gray(0.96f), 2) + 14.0f;
        }

        // 3. Genre / release year accent tagline + editorial description.
        const std::wstring year = info ? gameReleaseYear(info->release_date) : std::wstring{};
        std::wstring tagline;
        if (info && !info->genres.empty()) tagline = info->genres;
        if (!year.empty()) tagline += (tagline.empty() ? L"" : L"  ·  ") + year;
        if (!tagline.empty()) {
            const auto accent = package_look::brightness(brand) < 0.22f ? D2D1::ColorF(0.68f, 0.78f, 0.94f, 1) :
                                D2D1::ColorF(std::min(1.0f, brand.r + 0.18f), std::min(1.0f, brand.g + 0.18f), std::min(1.0f, brand.b + 0.18f), 1);
            textLine(tagline, margin, y + 6.0f, inner_w, bold_small ? bold_small.Get() : settings_body_font_.Get(), accent);
            y += 20.0f;
        }

        constexpr float footer_top = 486.0f;
        if (!description.empty() && footer_top - y > 26.0f) {
            auto* desc_font = body_small ? body_small.Get() : details_body_font_.Get();
            const float step = std::max(15.0f, typeMetrics(desc_font).line);
            const int lines = std::clamp(static_cast<int>((footer_top - 10.0f - y) / step), 1, 9);
            paragraph(faces.description, margin, y, inner_w, desc_font, gray(0.88f), lines);
        }

        // 4. Retail technical footer: divider, PEGI rating box, spec pills, EAN barcode, legal credit.
        brush(gray(1, 0.20f));
        target_->FillRectangle(D2D1::RectF(margin, footer_top, pw - margin, footer_top + 1.0f), solid_.Get());

        const float block_top = footer_top + 11.0f;
        // PEGI-style rating badge (left).
        const auto pegi = pegiOf(info ? std::wstring_view(info->genres) : std::wstring_view{}, hash);
        const auto pegi_r = D2D1::RectF(margin, block_top, margin + 42.0f, block_top + 52.0f);
        brush(gray(0.96f));
        target_->FillRectangle(pegi_r, solid_.Get());
        brush(pegi.colour);
        target_->FillRectangle(D2D1::RectF(pegi_r.left + 2, pegi_r.top + 2, pegi_r.right - 2, pegi_r.bottom - 11), solid_.Get());
        ComPtr<IDWriteTextFormat> pegi_num, tiny_font;
        font(pegi_num, 20.0f, DWRITE_FONT_WEIGHT_EXTRA_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
        font(tiny_font, 7.5f, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
        textLine(L"PEGI", pegi_r.left + 2, pegi_r.top + 8.0f, 38.0f, tiny_font ? tiny_font.Get() : micro_font.Get(), gray(0.98f), DWRITE_TEXT_ALIGNMENT_CENTER);
        textLine(pegi.age, pegi_r.left + 2, pegi_r.top + 27.0f, 38.0f, pegi_num ? pegi_num.Get() : settings_heading_font_.Get(), gray(1.0f), DWRITE_TEXT_ALIGNMENT_CENTER);
        textLine(L"pegi.info", pegi_r.left + 1, pegi_r.bottom - 5.5f, 40.0f, tiny_font ? tiny_font.Get() : micro_font.Get(), gray(0.10f), DWRITE_TEXT_ALIGNMENT_CENTER);

        // EAN-13 style barcode (right).
        const float bar_w = std::min(102.0f, inner_w * 0.34f);
        const auto bar_r = D2D1::RectF(pw - margin - bar_w, block_top, pw - margin, block_top + 52.0f);
        brush(gray(0.96f));
        target_->FillRectangle(bar_r, solid_.Get());
        {
            const float bx0 = bar_r.left + 7.0f, bx1 = bar_r.right - 7.0f, by0 = bar_r.top + 5.0f, by1 = bar_r.bottom - 14.0f;
            const int modules = 51;
            const float mw = (bx1 - bx0) / static_cast<float>(modules);
            brush(gray(0.05f));
            uint32_t bits = hash ^ 0xA53C91E7u;
            for (int i = 0; i < modules; ++i) {
                const bool guard = i == 0 || i == 2 || i == 24 || i == 26 || i == 48 || i == 50;
                bits = bits * 1664525u + 1013904223u;
                const bool dark_bar = guard || ((bits >> 28) & 1) != 0;
                if (dark_bar)
                    target_->FillRectangle(D2D1::RectF(bx0 + i * mw, by0, bx0 + (i + 1) * mw, guard ? by1 + 3.0f : by1), solid_.Get());
            }
            wchar_t digits[24]{};
            swprintf_s(digits, L"5 0%04u %06u", (hash >> 8) % 10000u, hash % 1000000u);
            textLine(digits, bar_r.left + 2, bar_r.bottom - 6.5f, bar_w - 4, tiny_font ? tiny_font.Get() : micro_font.Get(), gray(0.08f), DWRITE_TEXT_ALIGNMENT_CENTER);
        }

        // Spec boxes between PEGI and barcode (players, media format, video/audio).
        const float spec_l = pegi_r.right + 10.0f, spec_r = bar_r.left - 10.0f;
        if (spec_r - spec_l > 54.0f) {
            const std::wstring players = info && !info->players.empty() ? (info->players + L"P") : L"1 PLAYER";
            const std::array<std::wstring, 3> specs{players, mediaSpecLabel(kind), eraSpecLabel(kind)};
            float sy_box = block_top;
            for (const auto& s : specs) {
                const auto box_r = D2D1::RectF(spec_l, sy_box, spec_r, sy_box + 15.0f);
                brush(gray(1, 0.09f));
                target_->FillRectangle(box_r, solid_.Get());
                brush(gray(1, 0.28f));
                target_->DrawRectangle(box_r, solid_.Get(), 0.8f);
                textLine(s, box_r.left + 4, (box_r.top + box_r.bottom) * 0.5f, box_r.right - box_r.left - 8,
                         tiny_font ? tiny_font.Get() : micro_font.Get(), gray(0.92f), DWRITE_TEXT_ALIGNMENT_CENTER);
                sy_box += 18.5f;
            }
        }

        // Legal / publisher / developer micro-credit line at the foot.
        std::wstring credit;
        if (!year.empty()) credit = L"© " + year + L" ";
        if (info && !info->publisher.empty()) credit += info->publisher;
        else if (info && !info->developer.empty()) credit += info->developer;
        else if (!platform.empty()) credit += platform;
        if (!credit.empty()) {
            textLine(credit, margin, ph - 18.0f, inner_w, micro_font ? micro_font.Get() : settings_body_font_.Get(), gray(0.56f),
                     DWRITE_TEXT_ALIGNMENT_CENTER);
        }

        target_->SetTransform(D2D1::Matrix3x2F::Identity());
        target_->PopAxisAlignedClip();
    });
    }

    // The spine: its own scan when there is one (a PS1 case's insert: the black strip with PlayStation
    // along it), 1:1 and full height, the rest of the edge the case's plastic (a jewel case's hinge);
    // else the case's colour, the game's name along it, a console's colour band at its head.
    if (spine_dirty) {
    faces.spine.Reset(); faces.spine1.Reset(); faces.spine_ver = ++prints;
    const float thick = std::max(40.0f, std::round(tall * depth_of_height));
    faces.spine = paint(faces.old_spine.Get(), thick, tall, [&](float w, float h) {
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
        // Printed at this edge's own size. A box rests with its spine turned well away: letters of their true width would
        // look drawn out from top to bottom there, so they are narrowed about as much as the turn narrows the edge.
        const auto edge = D2D1::SizeU(static_cast<UINT32>(w), static_cast<UINT32>(h));
        const float narrow = std::clamp(0.4f * w / std::max(1.0f, h * depth_of_height), 0.3f, 1.0f); // `w` has a least size.
        if (auto* label = shelfSpine(game.name, platform, head, look.spine_ink, look.head_ink, edge, narrow))
            target_->DrawBitmap(label, D2D1::RectF(0, 0, w, h), 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, D2D1::RectF(0, 0, w, h));
    });
    }
    if (mix >= 1.f) { faces.old_front.Reset(); faces.old_back.Reset(); faces.old_spine.Reset(); }
    if (!faces.front || !faces.back || !faces.spine) { faces.front.Reset(); return false; }

#ifdef _WIN32
    // Direct3D samples bitmaps of the device context with a surface of their own.
    ComPtr<ID2D1DeviceContext> context;
    if (device3d() && SUCCEEDED(target_.As(&context))) {
        const auto copy = [&](ID2D1Bitmap* from, ComPtr<ID2D1Bitmap1>& to) {
            const auto size = from->GetPixelSize();
            const auto properties = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
            if (FAILED(gpu_bitmap::create(context.Get(), size, nullptr, 0, properties, to.GetAddressOf())) || FAILED(to->CopyFromBitmap(nullptr, from, nullptr))) to.Reset();
        };
        if (front_dirty || !faces.front1) copy(faces.front.Get(), faces.front1);
        if (back_dirty || !faces.back1) copy(faces.back.Get(), faces.back1);
        if (spine_dirty || !faces.spine1) copy(faces.spine.Get(), faces.spine1);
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
    if (!caseFaces(card, kind, aspect, depth_of_height, yaw)) return;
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
        if (faces.old_front) {
            const float blend = smoothFade(std::clamp(std::chrono::duration<float>(std::chrono::steady_clock::now() - faces.scan_start).count() / .20f, 0.f, 1.f));
            pose.width = rest_h * std::lerp(faces.old_aspect, aspect, blend);
            pose.depth = rest_h * std::lerp(faces.old_depth, depth_of_height, blend);
        }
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
        // Worn with the game's age. A real scan has its own rubbed edges: less is added to them.
        if (pose.make == box3d::Make::carton) {
            const auto today = std::chrono::year_month_day(std::chrono::floor<std::chrono::days>(std::chrono::system_clock::now()));
            const int year = context_->big_box && context_->big_box->key == gameKey(card.game) ? context_->big_box->year : 0;
            pose.wear = big_box::wear(year, static_cast<int>(today.year())) * (case_front_key_ == gameKey(card.game) && case_front_.bitmap ? 0.7f : 1.0f);
        }
        const auto size = box3d::frame(pose);
        ID2D1Bitmap* picture = nullptr;
#ifdef _WIN32
        ComPtr<ID2D1DeviceContext> context;
        if (faces.front1 && SUCCEEDED(target_.As(&context))) {
            picture = box3d_.render(device3d(), context.Get(), {faces.front1.Get(), faces.back1.Get(), faces.spine1.Get(), faces.front_ver, faces.back_ver, faces.spine_ver}, pose, faces.version);
            if (box3d_.pendingFilm()) ui_animating_ = true;
        }
#elif defined(__APPLE__)
        const auto pixels = D2D1::SizeU(static_cast<UINT32>(size.width), static_cast<UINT32>(size.height));
        if (box_picture_ && (box_picture_->GetPixelSize().width != pixels.width || box_picture_->GetPixelSize().height != pixels.height)) box_picture_.Reset();
        if (!box_picture_) gpu_bitmap::create(target_.Get(), pixels, nullptr, 0, D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96), box_picture_.GetAddressOf());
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
void Renderer::drawBoxMedium(const GameCard& card, const game_case::Kind& kind, D2D1_RECT_F front, const big_box::State& state, float alpha, float showcase, float share) {
    const auto& game = card.game;
    const float h = front.bottom - front.top, page = viewport_.height * share; // Gablota's sizes are its page's.
    const float lean_x = std::clamp(state.lean_x * 0.7f + std::sin(state.yaw - big_box::rest_yaw) * 0.6f, -1.0f, 1.0f);
    const float lean_y = std::clamp(-state.lean_y * 0.7f - state.pitch, -1.0f, 1.0f);
    Cover* poster = selected_ < posters_.size() && posters_[selected_].bitmap ? &posters_[selected_] : nullptr;
    Cover* cover = selected_ < covers_.size() && covers_[selected_].bitmap ? &covers_[selected_] : nullptr;
    const bool bare_disc = game_case::bareDisc(kind);
    const float cover_r = cover ? package_look::ratio(cover->bitmap.Get()) : 0.0f;
    const float poster_r = poster ? package_look::ratio(poster->bitmap.Get()) : 0.0f;
    const float label_aspect = bare_disc ? 1.0f : package_look::mediumLabelAspect(kind);
    auto* art = package_look::preferCover(cover_r, poster_r, label_aspect, bare_disc || label_aspect >= 0.85f) ? cover : poster;
    auto* own_scan = case_medium_key_ == gameKey(game) && case_medium_.bitmap ? &case_medium_ : nullptr;
    const bool frozen = sessionOf(game) == SessionState::frozen;
    if (bare_disc) {
        auto* scan = selected_ < discs_.size() && discs_[selected_].bitmap ? &discs_[selected_] : own_scan;
        const float radius = h * game_case::discRadius(kind);
        // As far out of the box for every platform; a jewel case's is as tall as the case itself.
        const auto centre = showcase > 0 ? D2D1::Point2F(showcase - radius, front.bottom - std::min(page * 0.041f, h * 0.5f - radius) - radius)
                                         : D2D1::Point2F(front.right + h * (kind.style == game_case::Style::gamecube ? 0.16f : 0.24f) - radius, front.bottom - radius - std::min(h * 0.02f, h * 0.5f - radius));
        drawGameDisc(centre.x, centre.y, radius, alpha, 14 + lean_x * 55, art, scan, frozen, game.name);
        return;
    }
    const float aspect = media_relief::aspect(kind.shape);
    float w = (showcase > 0 ? page * 0.29f : h * 0.33f) * std::sqrt(aspect), mh = w / aspect;
    const auto platform = game_case::platformOf(game);
    if (boxesIn3d()) {
        const float cx = showcase > 0 ? showcase - w * 0.5f : front.right + w * 0.10f, foot = front.bottom + h * 0.035f;
        MediumStand stand;
        stand.yaw = -0.36f + state.shownYaw() - big_box::rest_yaw;
        stand.pitch = 0.07f + state.shownPitch();
        stand.rest = mh; stand.alpha = alpha * (art ? reveal(*art) : 1.0f); stand.floor = 0.30f;
        stand.scan = own_scan; stand.shell = own_scan ? case_medium_shell_ : std::nullopt;
        const auto of = [](const Cover* image) { return std::to_string(reinterpret_cast<uintptr_t>(image ? image->bitmap.Get() : nullptr)); };
        stand.key = gameKey(game) + "|" + of(art) + "|" + of(own_scan) + "|" + std::to_string(static_cast<int>(kind.style)) + (frozen ? "f" : "");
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
    const auto platform = game_case::platformOf(game);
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
    const auto kind = big_box::kindFor(game, showcase ? library_view::Box::automatic : library_view::boxOf(context_->library_options));
    const float launch = smoothFade(context_->launch_progress);
    const auto state = context_->big_box && context_->big_box->key == gameKey(game) ? *context_->big_box : big_box::State{};
    if (state.waiting) return;
    fade *= smoothFade(state.seen);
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
    if (medium && behind) drawBoxMedium(card, shape.kind, front, state, fade, showcase ? showcase->mediumRight() : 0, showcase ? showcase->share() : 1);
    drawBoxInRound(card, shape, front, state.shownYaw(), state.shownPitch(), fade);
    if (medium && !behind) drawBoxMedium(card, kind, front, state, fade, showcase ? showcase->mediumRight() : 0, showcase ? showcase->share() : 1);
}
