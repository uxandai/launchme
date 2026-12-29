// Renderer artwork slots, video frame upload, grayscale brush and texture memory stats (split from renderer.cpp).
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include <d2d1helper.h>
#ifdef _WIN32
#include <d2d1_1helper.h>
#endif
#include <algorithm>
#include <cmath>

using Microsoft::WRL::ComPtr;
using namespace render_detail;

namespace {
ImageBytes shared(std::vector<uint8_t> bytes) { return shareImage(std::move(bytes)); }
// An empty buffer counts as no image, as with the vector setters.
ImageBytes shared(ImageBytes bytes) { return bytes && !bytes->empty() ? std::move(bytes) : ImageBytes{}; }
// GPU bytes of an uploaded picture: 4 a pixel, half a byte as BC1, one as BC3 (Kompresja grafik).
size_t bitmapBytes(ID2D1Bitmap* bitmap) {
    if (!bitmap) return 0;
    const auto size = bitmap->GetPixelSize();
    const size_t pixels = static_cast<size_t>(size.width) * size.height;
    const auto format = bitmap->GetPixelFormat().format;
    return format == DXGI_FORMAT_BC1_UNORM ? pixels / 2 : format == DXGI_FORMAT_BC3_UNORM ? pixels : pixels * 4;
}
// Decode caps by drawn size. The largest card (focused shelf card at 4K, launch zoom)
// is ~760 px and the crop preview ~1250 px; posters rarely exceed 600x900 anyway. XMB
// collection thumbnails are drawn at most ~160 px.
constexpr uint32_t cover_short_edge = 1024, thumbnail_short_edge = 256;
}

void Renderer::resetCovers(size_t count, bool preserve_background) {
    ++slot_generation_;
    // Preserved: the background layers keep their own bitmaps over the new slots.
    if (preserve_background && selected_ < heroes_.size() && heroes_[selected_].loaded()) {
        kept_hero_ = heroes_[selected_];
        // Library previews use a separate cross-fade. Hand its visible hero to the
        // details/home backdrop, never an unshown prefetched picture or poster.
        if (painted_screen_ == ScreenMode::library && kept_hero_.bitmap &&
            cinematic_hero_ == kept_hero_.bitmap && !samePicture(hero_shown_.pixels, kept_hero_.pixels)) {
            hero_leaving_ = hero_shown_;
            hero_mix_ = std::clamp(std::chrono::duration<float>(std::chrono::steady_clock::now() - cinematic_changed_).count() / cinematic_fade_seconds, 0.0f, 1.0f);
            hero_shown_ = {kept_hero_.pixels, kept_hero_.bitmap, kept_hero_.tone, smoothFade(hero_mix_), kept_hero_.focus};
            if (hero_mix_ >= 1) hero_leaving_ = {};
        }
    } else if (!preserve_background) {
        kept_hero_ = {};
        hero_shown_ = {}; hero_leaving_ = {}; sharpened_ = {}; hero_mix_ = 1; hero_detail_seen_ = 0;
        cinematic_hero_.Reset(); cinematic_previous_hero_.Reset();
    }
    covers_.clear(); covers_.resize(count);
    logos_.clear(); logos_.resize(count);
    heroes_.clear(); heroes_.resize(count);
    posters_.clear(); posters_.resize(count);
    discs_.clear(); discs_.resize(count);
    tile_thumbnails_.clear(); tile_thumbnails_.resize(count);
}

void Renderer::remapCovers(const std::vector<size_t>& from, bool preserve_background) {
    if (!preserve_background) { hero_shown_ = {}; hero_leaving_ = {}; sharpened_ = {}; kept_hero_ = {}; hero_mix_ = 1; hero_detail_seen_ = 0; }
    const auto remap = [&](auto& list) {
        list.remap(from);
    };
    remap(covers_); remap(logos_); remap(heroes_); remap(posters_); remap(discs_); remap(tile_thumbnails_);
    ++slot_generation_;
}

void Renderer::keepCovers(size_t keep, size_t count) {
    ++slot_generation_;
    for (auto* list : {&covers_, &logos_, &heroes_, &posters_, &discs_}) { list->resize(std::min(keep, list->size())); list->resize(count); }
    tile_thumbnails_.resize(std::min(keep, tile_thumbnails_.size())); tile_thumbnails_.resize(count);
}

void Renderer::usedCards(std::vector<uint32_t>& cards) const {
    cards.clear();
    for (const auto* list : {&covers_, &logos_, &heroes_, &posters_, &discs_}) cards.insert(cards.end(), list->used().begin(), list->used().end());
    std::sort(cards.begin(), cards.end());
    cards.erase(std::unique(cards.begin(), cards.end()), cards.end());
}

void Renderer::pruneSlots() {
    if (--prune_wait_ > 0) return;
    prune_wait_ = 60;
    const auto unused = [](const Cover& cover) {
        return !cover.loaded() && !cover.decoding && !cover.bitmap && !cover.steelbook && cover.focus.x == 0.5f && cover.focus.y == 0.5f;
    };
    for (auto* list : {&covers_, &logos_, &heroes_, &posters_, &discs_}) list->prune(unused);
    tile_thumbnails_.prune([&](const auto& tile) { return std::all_of(tile.begin(), tile.end(), unused); });
}

void Renderer::setTileThumbnail(size_t index, int slot, ImageBytes pixels, CropFocus focus) {
    if (index >= tile_thumbnails_.size() || slot < 0 || slot >= 4) return;
    auto& thumbnail = tile_thumbnails_[index][slot];
    pixels = shared(std::move(pixels));
    // The bytes already bound (a kept tile rebinding its preview): no decode or fade again.
    if (thumbnail.same(pixels)) { rebindPicture(thumbnail, pixels); thumbnail.focus = focus; createBitmap(thumbnail); return; }
    bindPicture(thumbnail, std::move(pixels));
    thumbnail.decoding.reset();
    thumbnail.focus = focus;
    thumbnail.short_edge = thumbnailEdge();
    thumbnail.bitmap.Reset();
    thumbnail.brush.Reset();
    createBitmap(thumbnail);
}

void Renderer::setCover(size_t index, ImageBytes pixels, CropFocus focus, uint32_t short_edge) {
    if (index >= covers_.size()) return;
    Cover& cover = covers_[index];
    pixels = shared(std::move(pixels));
    const bool loose = short_edge != 0;
    if (!short_edge) short_edge = coverEdge();
    // The bytes already bound (a rebind of the same art): keep the decoded bitmap, no fade again.
    // A bitmap decoded larger for a larger draw (wantEdge) stays as it is.
    if (cover.same(pixels)) {
        rebindPicture(cover, pixels); cover.focus = focus; cover.loose_edge = loose;
        redecode(cover, low_memory_ && !loose ? std::max(short_edge, cover.short_edge) : short_edge);
        return;
    }
    bindPicture(cover, std::move(pixels));
    cover.decoding.reset();
    cover.focus = focus;
    cover.short_edge = short_edge;
    cover.loose_edge = loose;
    cover.bitmap.Reset();
    cover.brush.Reset();
    cover.gray_bitmap.Reset();
    cover.gray_brush.Reset();
    cover.gray_failed = false;
    createBitmap(cover);
}

void Renderer::setPoster(size_t index, ImageBytes pixels, uint32_t short_edge, CropFocus focus) {
    if (index >= posters_.size()) return;
    Cover& poster = posters_[index];
    pixels = shared(std::move(pixels));
    const bool loose = short_edge != 0;
    if (!short_edge) short_edge = coverEdge();
    // Rebinding the bytes already shown (another row's copy of the game, a rebuilt row) must not
    // drop the bitmap: it would decode and fade in again.
    if (poster.same(pixels)) {
        rebindPicture(poster, pixels); poster.loose_edge = loose; poster.focus = focus;
        redecode(poster, low_memory_ && !loose ? std::max(short_edge, poster.short_edge) : short_edge);
        return;
    }
    poster = {};
    bindPicture(poster, std::move(pixels));
    poster.focus = focus;
    poster.short_edge = short_edge;
    poster.loose_edge = loose;
    createBitmap(poster);
}

// The same bytes wanted at another decode size: decoded again, the shown bitmap stays meanwhile.
void Renderer::redecode(Cover& cover, uint32_t short_edge) {
    if (cover.short_edge != short_edge && cover.loaded() && target_) {
        cover.short_edge = short_edge;
        if (cover.bitmap || cover.decoding) { // A decode at the old size is dropped; the shown bitmap stays.
            auto bytes = cover.encoded();
            if (!bytes) return; // Low memory: nobody keeps the bytes; the shown bitmap stays at its size.
            cover.decoding = decoder_.submit(std::move(bytes), decodeKind(cover));
            if (cover.decoding->done.load(std::memory_order_acquire)) upload(cover, false);
            return;
        }
    }
    createBitmap(cover);
}

void Renderer::rankArt(size_t index, int rank) {
    // Pending decodes take it now; finished ones waiting for upload use it for their order.
    const auto set = [](Cover& cover, int priority) { if (cover.decoding) cover.decoding->priority.store(priority, std::memory_order_relaxed); };
    if (auto* poster = posters_.find(index)) set(*poster, 1 + rank * 2);
    if (auto* cover = covers_.find(index)) set(*cover, 2 + rank * 2);
}

size_t Renderer::artBytes(size_t index) const {
    size_t bytes = 0;
    for (const auto* list : {&posters_, &covers_})
        if (index < list->size()) bytes += bitmapBytes((*list)[index].bitmap.Get());
    return bytes;
}

bool Renderer::artPending(size_t index) const {
    for (const auto* list : {&covers_, &posters_, &discs_})
        if (index < list->size() && (*list)[index].pixels) return true;
    return false;
}

// The largest card of Tryb TV's layouts is about 320 DIPs on its shorter side (the focused shelf
// card); a card drawn larger (the launch zoom, Szczegóły, the crop editor) raises its own cap.
uint32_t Renderer::coverEdge() const {
    if (!low_memory_) return cover_short_edge;
    const auto edge = static_cast<uint32_t>(std::ceil(320.0f * viewport_.scale / 64.0f)) * 64;
    return std::clamp(edge, 256u, cover_short_edge);
}
uint32_t Renderer::thumbnailEdge() const { // XMB's collection previews: about 72 DIPs.
    if (!low_memory_) return thumbnail_short_edge;
    const auto edge = static_cast<uint32_t>(std::ceil(72.0f * viewport_.scale / 32.0f)) * 32;
    return std::clamp(edge, 96u, thumbnail_short_edge);
}

void Renderer::wantEdge(Cover& cover, float magnify) {
    if (!low_memory_ || magnify < 1.3f || cover.decoding || !cover.bitmap || !cover.short_edge || cover.hero || cover.logo) return;
    const auto size = cover.bitmap->GetPixelSize();
    const uint32_t shorter = std::min(size.width, size.height);
    // Smaller than its cap (less the BC1 block rounding): the source itself is no larger.
    if (shorter + 4 < cover.short_edge || cover.short_edge >= cover_short_edge) return;
    const auto wanted = static_cast<uint32_t>(std::ceil(static_cast<float>(shorter) * magnify / 64.0f)) * 64;
    const uint32_t edge = std::min(wanted, cover_short_edge);
    if (edge <= cover.short_edge) return;
    auto bytes = cover.encoded();
    if (!bytes) return; // Nobody keeps the bytes now: the bitmap stays as it is.
    // Uploaded with the next frame's finished decodes, never here: this bitmap is being drawn.
    cover.short_edge = edge;
    cover.decoding = decoder_.submit(std::move(bytes), decodeKind(cover));
}

void Renderer::releaseGraphics() {
    discardTarget();
    const auto empty = [&](Cover& cover) { if (cover.loaded()) art_lost_ = true; cover = {}; };
    for (auto* list : {&covers_, &logos_, &heroes_, &posters_, &discs_}) for (auto& cover : *list) empty(cover);
    for (auto& cover : launch_art_) empty(cover);
    for (auto& tile : tile_thumbnails_) for (auto& thumbnail : tile) empty(thumbnail);
    prune_wait_ = 0;
    pruneSlots();
    kept_hero_ = {};
    for (auto& [id, image] : companion_feed_images_) image.decoding.reset();
    text_layouts_.clear();
    type_metrics_.clear();
    // The factory keeps its Direct3D device while anything it made lives: its geometries and stroke
    // styles go too, and createTarget makes a new factory and the shapes again.
    capped_shapes_.clear(); compact_shapes_.clear(); brand_icons_.clear(); phosphor_geometries_.clear(); controller_art_.clear(); controller_icons_.clear(); poster_shapes_.clear();
    squircle_.Reset(); squircle_compact_.Reset(); play_glyph_.Reset();
    controller_art_stroke_.Reset(); round_stroke_.Reset(); companion_stroke_.Reset();
    factory_.Reset();
#ifdef _WIN32
    crt_registered_ = nullptr;
    upscale_registered_ = nullptr;
    swap_failed_ = false; // The next target tries the swap chain again.
#endif
}

void Renderer::setDisc(size_t index, ImageBytes pixels) {
    if (index >= discs_.size()) return;
    auto& disc = discs_[index]; pixels = shared(std::move(pixels));
    if (disc.same(pixels)) { rebindPicture(disc, pixels); createBitmap(disc); return; }
    disc = {}; bindPicture(disc, std::move(pixels)); disc.short_edge = coverEdge();
    createBitmap(disc);
}

void Renderer::setLaunchArt(ImageBytes picture, CropFocus focus, ImageBytes disc) {
    const auto put = [&](Cover& image, ImageBytes pixels) {
        if (!pixels) { image = {}; return; }
        pixels = shared(std::move(pixels));
        if (image.same(pixels)) return;
        image = {}; bindPicture(image, std::move(pixels));
        image.short_edge = static_cast<uint32_t>(std::max(static_cast<float>(coverEdge()), viewport_.height * viewport_.scale * 0.5f)); // Far larger than a tile.
        createBitmap(image);
    };
    put(launch_art_[0], std::move(picture)); put(launch_art_[1], std::move(disc));
    launch_art_[0].focus = focus;
}

void Renderer::setPlatformCover(size_t index, ImageBytes pixels) {
    if (index >= covers_.size()) return;
    auto& cover = covers_[index];
    cover.logo = true; // Crop transparent gutters before fitting the logo inside the tile.
    cover.short_edge = 0;
    bindPicture(cover, shared(std::move(pixels)));
    cover.decoding.reset();
    cover.bitmap.Reset();
    cover.brush.Reset();
    createBitmap(cover);
}

void Renderer::setLogo(size_t index, ImageBytes pixels) {
    if (index >= logos_.size()) return;
    Cover& logo = logos_[index];
    if ((logo.bitmap || logo.decoding) && logo.loaded()) return;
    logo.logo = true;
    bindPicture(logo, shared(std::move(pixels)));
    logo.decoding.reset();
    logo.bitmap.Reset();
    logo.brush.Reset();
    createBitmap(logo);
}

void Renderer::setHeroFocus(size_t index, CropFocus focus) {
    if (index >= heroes_.size()) return;
    heroes_[index].focus = focus;
    if (heroes_[index].pixels && samePicture(heroes_[index].pixels, hero_shown_.pixels)) hero_shown_.focus = focus;
}

void Renderer::setHero(size_t index, ImageBytes pixels, HeroTone tone, bool force, CropFocus focus) {
    if (index >= heroes_.size()) return;
    Cover& hero = heroes_[index];
    if (!force && (hero.bitmap || hero.decoding) && hero.loaded()) {
        if (pixels && samePicture(pixels, hero.pixels)) setHeroFocus(index, focus); // A crop saved meanwhile.
        return;
    }
    pixels = shared(std::move(pixels));
    if (pixels && samePicture(pixels, hero.pixels)) {
        hero.tone = tone;
        setHeroFocus(index, focus);
        createBitmap(hero);
        return;
    }
    if (pixels && samePicture(pixels, kept_hero_.pixels)) {
        hero = kept_hero_;
        hero.tone = tone;
        setHeroFocus(index, focus);
        createBitmap(hero);
        return;
    }
    hero.hero = true;
    hero.tone = tone;
    hero.focus = focus;
    hero.pixels = std::move(pixels);
    hero.decoding.reset();
    hero.bitmap.Reset();
    hero.brush.Reset();
    if (target_ && hero.pixels) {
        ID2D1Bitmap* existing = samePicture(hero.pixels, hero_shown_.pixels) ? hero_shown_.bitmap.Get() :
                              samePicture(hero.pixels, hero_leaving_.pixels) ? hero_leaving_.bitmap.Get() : nullptr;
        if (existing) {
            hero.bitmap = existing;
            target_->CreateBitmapBrush(hero.bitmap.Get(), hero.brush.GetAddressOf());
            if (hero.brush) hero.brush->SetInterpolationMode(D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
            return;
        }
    }
    createBitmap(hero);
}

void Renderer::setFriendAvatar(uint64_t id, std::vector<uint8_t> pixels) {
    auto& avatar = avatars_[id];
    avatar.hero = true;
    avatar.pixels = shared(std::move(pixels));
    avatar.decoding.reset();
    avatar.bitmap.Reset();
    avatar.brush.Reset(); // upload() fills it through GetAddressOf: an old one would leak.
    createBitmap(avatar);
}

void Renderer::clearFriendAvatars() { avatars_.clear(); }

void Renderer::setPluginThumbnail(size_t index, ImageBytes pixels, CropFocus focus) {
    if (index >= plugin_thumbnails_.size()) return;
    auto& image = plugin_thumbnails_[index];
    if (image.pixels == pixels) return;
    image = {}; image.pixels = std::move(pixels); image.focus = focus;
    if (image.pixels) createBitmap(image);
}

void Renderer::setTileBackdrop(ImageBytes bytes) {
    if (tile_backdrop_.pixels == bytes) return;
    tile_backdrop_ = {};
    if (!bytes || bytes->empty()) return;
    tile_backdrop_.pixels = std::move(bytes);
    tile_backdrop_.tone = HeroTone::dimmed;
    createBitmap(tile_backdrop_);
}

void Renderer::setPlatformBadge(const std::wstring& platform, std::vector<uint8_t> pixels) {
    auto& badge = platform_badges_[platform];
    if (badge.loaded() ? *badge.pixels == pixels : pixels.empty()) return;
    badge = {};
    badge.logo = true;
    badge.pixels = shared(std::move(pixels));
    createBitmap(badge);
}

void Renderer::shareBadge(const Renderer& from, const std::wstring& key) {
    const auto found = from.platform_badges_.find(key);
    if (const auto mine = platform_badges_.find(key); mine != platform_badges_.end() && mine->second.loaded() && found != from.platform_badges_.end() &&
        found->second.pixels && mine->second.pixels && mine->second.pixels->size() == found->second.pixels->size()) return; // Asked with every look at the pads.
    if (found != from.platform_badges_.end() && found->second.pixels && !found->second.pixels->empty()) setPlatformBadge(key, *found->second.pixels);
}

void Renderer::setStorageCover(size_t index, ImageBytes pixels) {
    if (index >= storage_covers_.size()) return;
    auto& cover = storage_covers_[index];
    if (cover.pixels == pixels && cover.loaded()) return;
    cover = {};
    cover.pixels = shared(std::move(pixels));
    cover.short_edge = thumbnail_short_edge;
    if (cover.pixels) createBitmap(cover);
}

void Renderer::setMusicCover(size_t index, ImageBytes pixels, CropFocus focus, uint32_t short_edge) {
    if (index >= music_covers_.size()) music_covers_.resize(index + 1);
    auto& cover = music_covers_[index];
    pixels = shared(std::move(pixels));
    if (cover.same(pixels)) { rebindPicture(cover, pixels); cover.focus = focus; createBitmap(cover); return; }
    cover = {};
    bindPicture(cover, std::move(pixels));
    cover.focus = focus;
    cover.short_edge = short_edge;
    if (cover.loaded()) createBitmap(cover);
}

void Renderer::drawMusicBackdrop(int slot, D2D1_RECT_F r, float alpha) {
    if (alpha <= 0.004f || slot < 0 || static_cast<size_t>(slot) >= music_covers_.size()) return;
    auto& cover = music_covers_[static_cast<size_t>(slot)];
    if (!cover.bitmap && cover.loaded()) createBitmap(cover);
    if (!cover.bitmap || !cover.brush) return;
    fillImage(cover, r, 0.0f, alpha * reveal(cover));
}

void Renderer::drawMusicCoverRounded(int slot, D2D1_RECT_F r, float radius, float alpha) {
    const auto rr = corners::rect(r, radius, radius);
    brush(D2D1::ColorF(1, 1, 1, 0.06f * alpha));
    target_->FillRoundedRectangle(rr, solid_.Get());
    if (slot >= 0 && static_cast<size_t>(slot) < music_covers_.size()) {
        auto& cover = music_covers_[static_cast<size_t>(slot)];
        if (!cover.bitmap && cover.loaded()) createBitmap(cover);
        if (cover.bitmap && cover.brush) {
            fillImage(cover, r, radius, alpha * reveal(cover));
            brush(D2D1::ColorF(1, 1, 1, 0.12f * alpha));
            target_->DrawRoundedRectangle(rr, solid_.Get(), 1.0f);
            return;
        }
    }
    // Tasteful fallback music note icon when no cover is loaded yet.
    const float cx = (r.left + r.right) * 0.5f, cy = (r.top + r.bottom) * 0.5f;
    const float side = std::min(r.right - r.left, r.bottom - r.top);
    desktopGlyph(0xE8D6, cx, cy, std::clamp(side * 0.36f, 14.0f, 44.0f), D2D1::ColorF(0.92f, 0.94f, 0.97f, 0.45f * alpha));
    brush(D2D1::ColorF(1, 1, 1, 0.10f * alpha));
    target_->DrawRoundedRectangle(rr, solid_.Get(), 1.0f);
}

void Renderer::drawStorageCover(int slot, D2D1_RECT_F r, float radius) {
    const auto rr = corners::rect(r, radius, radius);
    brush(D2D1::ColorF(1, 1, 1, 0.06f));
    target_->FillRoundedRectangle(rr, solid_.Get());
    if (slot >= 0 && static_cast<size_t>(slot) < storage_covers_.size()) {
        auto& cover = storage_covers_[static_cast<size_t>(slot)];
        if (!cover.bitmap && cover.loaded()) createBitmap(cover);
        if (cover.bitmap) {
            Microsoft::WRL::ComPtr<ID2D1RoundedRectangleGeometry> clip_geo;
            if (SUCCEEDED(factory_->CreateRoundedRectangleGeometry(rr, clip_geo.GetAddressOf()))) {
                target_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), clip_geo.Get()), nullptr);
                const auto sz = cover.bitmap->GetSize();
                const float bw = r.right - r.left, bh = r.bottom - r.top;
                const float sc = std::max(bw / std::max(1.0f, sz.width), bh / std::max(1.0f, sz.height));
                const float dw = sz.width * sc, dh = sz.height * sc;
                const float dx = r.left + (bw - dw) * 0.5f, dy = r.top + (bh - dh) * 0.5f;
                target_->DrawBitmap(cover.bitmap.Get(), D2D1::RectF(dx, dy, dx + dw, dy + dh), 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
                target_->PopLayer();
            }
        }
    }
    brush(D2D1::ColorF(1, 1, 1, 0.14f));
    target_->DrawRoundedRectangle(rr, solid_.Get(), 1.0f);
}

void Renderer::setVideoFrame(const uint8_t* bgra, uint32_t width, uint32_t height) {
    if (!target_ || !bgra || !width || !height) return;
    const auto size = video_bitmap_ ? video_bitmap_->GetPixelSize() : D2D1_SIZE_U{};
    if (video_bitmap_ && size.width == width && size.height == height) {
        video_bitmap_->CopyFromMemory(nullptr, bgra, width * 4);
        return;
    }
    const bool first = !video_bitmap_;
    video_bitmap_.Reset();
    gpu_bitmap::create(target_.Get(), D2D1::SizeU(width, height), bgra, width * 4,
        D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE)), video_bitmap_.GetAddressOf());
    if (first) video_started_ = std::chrono::steady_clock::now();
}

void Renderer::clearVideo() {
    video_bitmap_.Reset();
#ifdef _WIN32
    videoSurface(VideoSlot::game).reset();
#endif
}


Renderer::TextureStats Renderer::textureStats() const {
    TextureStats stats;
    const auto count = [&](const Cover& cover) {
        if (!cover.bitmap) return;
        ++stats.bitmaps; stats.bytes += bitmapBytes(cover.bitmap.Get());
        if (cover.steelbook && cover.steelbook->bitmap) {
            const auto material = cover.steelbook->bitmap->GetPixelSize();
            ++stats.bitmaps; stats.bytes += static_cast<size_t>(material.width) * material.height * 4;
        }
        for (const auto* mask : {cover.steelbook ? cover.steelbook->gloss.Get() : nullptr, cover.steelbook ? cover.steelbook->matte.Get() : nullptr})
            if (mask) { const auto pixels = mask->GetPixelSize(); ++stats.bitmaps; stats.bytes += static_cast<size_t>(pixels.width) * pixels.height; }
        if (cover.steelbook && cover.steelbook->relief) {
            const auto relief = cover.steelbook->relief->GetPixelSize();
            ++stats.bitmaps; stats.bytes += static_cast<size_t>(relief.width) * relief.height * 4;
        }
    };
    for (const auto* list : {&covers_, &logos_, &heroes_, &posters_, &discs_}) for (const auto& cover : *list) count(cover);
    for (const auto* list : {&launch_art_, &plugin_thumbnails_, &glance_thumbnails_, &screenshot_thumbs_, &screenshot_group_covers_, &profile_images_, &recap_images_, &recomp_images_, &storage_covers_, &music_covers_,
                             &psfive_shots_, &psfive_similar_, &desktop_recent_, &find_thumbs_, &band_covers_, &switcher_covers_, &place_images_})
        for (const auto& cover : *list) count(cover);
    count(wallpaper_);
    count(meta_poster_);
    count(overlay_picture_);
    count(psfive_shot_full_);
    count(screenshot_full_);
    count(case_front_);
    count(case_back_);
    count(case_side_);
    for (const auto& page : manual_pages_) count(page);
    for (const auto& tile : tile_thumbnails_) for (const auto& thumbnail : tile) count(thumbnail);
    return stats;
}

ID2D1BitmapBrush* Renderer::grayBrush(Cover& cover) {
    if (cover.gray_brush || cover.gray_failed || !target_ || !cover.loaded()) return cover.gray_brush.Get();
    // A failure is remembered: this runs while painting, and a broken image would be decoded
    // again on every frame.
    cover.gray_failed = true;
    const auto bytes = cover.encoded(); // Low memory: gone once nobody keeps them; the colour picture stays.
    if (!bytes) return nullptr;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICBitmapScaler> scaler;
    ComPtr<IWICFormatConverter> gray, converter;
    if (FAILED(wic_->CreateStream(stream.GetAddressOf())) ||
        FAILED(stream->InitializeFromMemory(const_cast<BYTE*>(bytes->data()), static_cast<DWORD>(bytes->size()))) ||
        FAILED(wic_->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnLoad, decoder.GetAddressOf())) ||
        FAILED(decoder->GetFrame(0, frame.GetAddressOf()))) return nullptr;
    // Same pixel size as the colour bitmap (decode caps), so the fill transform matches.
    IWICBitmapSource* source = frame.Get();
    UINT width = 0, height = 0;
    if (cover.bitmap && SUCCEEDED(frame->GetSize(&width, &height))) {
        const auto size = cover.bitmap->GetPixelSize();
        if ((size.width != width || size.height != height) &&
            SUCCEEDED(wic_->CreateBitmapScaler(scaler.GetAddressOf())) &&
            SUCCEEDED(scaler->Initialize(frame.Get(), size.width, size.height, WICBitmapInterpolationModeFant))) source = scaler.Get();
    }
    if (FAILED(wic_->CreateFormatConverter(gray.GetAddressOf())) ||
        FAILED(gray->Initialize(source, GUID_WICPixelFormat8bppGray, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) ||
        FAILED(wic_->CreateFormatConverter(converter.GetAddressOf())) ||
        FAILED(converter->Initialize(gray.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) ||
        FAILED(target_->CreateBitmapFromWicBitmap(converter.Get(), nullptr, cover.gray_bitmap.GetAddressOf())) ||
        FAILED(target_->CreateBitmapBrush(cover.gray_bitmap.Get(), cover.gray_brush.GetAddressOf()))) {
        cover.gray_bitmap.Reset();
        return nullptr;
    }
    cover.gray_brush->SetInterpolationMode(D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
#ifdef _WIN32
    ComPtr<ID2D1BitmapBrush1> gray_brush1;
    if (SUCCEEDED(cover.gray_brush.As(&gray_brush1))) gray_brush1->SetInterpolationMode1(D2D1_INTERPOLATION_MODE_CUBIC);
#endif
    cover.gray_failed = false;
    return cover.gray_brush.Get();
}

