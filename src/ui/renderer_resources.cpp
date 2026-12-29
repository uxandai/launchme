// Direct2D target lifetime and device-dependent resources. Screen drawing stays in *_renderer.cpp.
#include "renderer.hpp"
#include "../artwork/block_compression.hpp"
#include "../platform/diagnostics.hpp"
#include <algorithm>
#include <chrono>
#ifdef _WIN32
#include <d2d1_1helper.h>
#endif

using Microsoft::WRL::ComPtr;
namespace {
D2D1_COLOR_F color(float r, float g, float b, float a = 1.0f) { return D2D1::ColorF(r, g, b, a); }
// Bitmap uploads per frame (uploadDecoded); a 600×900 poster takes about 0.3–1 ms at 4K.
}

// After releaseGraphics: a new factory (and with it a new device) and its shapes.
bool Renderer::ensureFactory() {
    if (factory_) return true;
    if (SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory_.GetAddressOf())) && createShape()) return true;
    factory_.Reset();
    return false;
}

bool Renderer::createTarget() {
    if (target_) return true;
    // After releaseGraphics: a new factory (and with it a new device) and its shapes.
    if (!factory_ && (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory_.GetAddressOf())) || !createShape())) {
        factory_.Reset();
        return false;
    }
    RECT bounds{};
    GetClientRect(hwnd_, &bounds);
    if (layered_) {
#ifdef _WIN32
        if (composition_) {
            if (swap_.createComposition(factory_.Get(), hwnd_, static_cast<UINT>(std::max(1L, bounds.right)), static_cast<UINT>(std::max(1L, bounds.bottom)))) {
                target_ = swap_.context();
                ++device_generation_;
                limitTextureMemory();
                if (!createTargetResources()) { discardTarget(); return false; }
                return true;
            }
            composition_refused_ = 3;
            return false;
        }
#endif
        if (!layered_surface_.resize(std::max(1L, bounds.right), std::max(1L, bounds.bottom))) return false;
        ComPtr<ID2D1DCRenderTarget> dc;
        const auto properties = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
        if (FAILED(factory_->CreateDCRenderTarget(&properties, dc.GetAddressOf())) ||
            FAILED(dc->BindDC(layered_surface_.dc(), &bounds)) || FAILED(dc.As(&target_))) return false;
        if (!createTargetResources()) { discardTarget(); return false; }
        return true;
    }
#ifdef _WIN32
    // A flip-model swap chain on the renderer's own device (swap_chain.hpp); the HWND target where
    // it cannot be made (or LAUNCHME_SWAPCHAIN=0).
    if (swap_wanted_ && !swap_failed_) {
        if (swap_.create(factory_.Get(), hwnd_, static_cast<UINT>(std::max(1L, bounds.right)), static_cast<UINT>(std::max(1L, bounds.bottom)),
                         tearing_wanted_)) {
            target_ = swap_.context();
            ++device_generation_;
            limitTextureMemory();
            if (!createTargetResources()) { discardTarget(); return false; }
            return true;
        }
        swap_failed_ = true;
        diagnostics::log("warning", "No flip-model swap chain: the window draws through an HWND render target");
    }
#endif
    // FrameClock paces production; DWM composes the display.
    if (FAILED(factory_->CreateHwndRenderTarget(
            D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
                                         D2D1::PixelFormat(DXGI_FORMAT_UNKNOWN, D2D1_ALPHA_MODE_UNKNOWN), 96, 96),
            D2D1::HwndRenderTargetProperties(hwnd_,
                D2D1::SizeU(std::max(1L, bounds.right), std::max(1L, bounds.bottom)),
                immediate_present_ ? D2D1_PRESENT_OPTIONS_IMMEDIATELY : D2D1_PRESENT_OPTIONS_NONE),
            window_target_.GetAddressOf()))) return false;
    if (FAILED(window_target_.As(&target_))) return false;
    ++device_generation_;
    limitTextureMemory();
    if (!createTargetResources()) { discardTarget(); return false; }
    return true;
}

// ---- Frames, device caches and video textures --------------------------------------------------

void Renderer::beginFrame() {
    status_fading_ = false;
#ifdef _WIN32
    // Normally at once: the frame clock already paces frames. Not in the uncapped benchmark, which
    // measures how fast frames are drawn, not shown.
    if (swap_ && !tearing_wanted_) swap_.waitForFrame(50);
#endif
}

HRESULT Renderer::finishFrame(HRESULT drawn) {
#ifdef _WIN32
    if (swap_ && SUCCEEDED(drawn) && FAILED(swap_.present(immediate_present_))) return D2DERR_RECREATE_TARGET;
#endif
    return drawn;
}

// A frame refused for a mistake in its drawing (a layer never closed) may leave the layer on the target: every later
// frame would be cut to it, the rest of the window flickering between two old buffers. A new target has none; at most
// one in five seconds, so that a mistake in every frame does not build the device again and again.
bool Renderer::refusedFrame(HRESULT result) {
    if (SUCCEEDED(result) || result == D2DERR_RECREATE_TARGET) return false;
    const auto now = std::chrono::steady_clock::now();
    if (frame_refused_ != std::chrono::steady_clock::time_point{} && now - frame_refused_ < std::chrono::seconds(5)) return false;
    frame_refused_ = now;
    diagnostics::log("error", "Direct2D refused a frame: " + std::to_string(static_cast<long>(result)));
    return true;
}

#ifdef _WIN32
Microsoft::WRL::ComPtr<ID2D1Device> Renderer::d2dDevice() const {
    ComPtr<ID2D1Device> device;
    if (swap_) { device = swap_.device(); return device; }
    // An HWND target answers as a device context too (Windows 8+); a DC or WIC target has no device.
    ComPtr<ID2D1DeviceContext> context;
    if (target_ && !layered_ && SUCCEEDED(target_.As(&context))) context->GetDevice(device.GetAddressOf());
    return device;
}
#endif

void Renderer::limitTextureMemory() {
#ifdef _WIN32
    // Direct2D's own cache of intermediate textures (effects such as the glass blur, layers, glyphs):
    // at 4K one full-screen intermediate is 33 MB, so a few of them fit; the low memory mode keeps fewer.
    if (const auto device = d2dDevice()) device->SetMaximumTextureMemory(low_memory_ ? uint64_t{64} << 20 : uint64_t{160} << 20);
#endif
}

void Renderer::releaseIdleCaches() {
    const auto now = std::chrono::steady_clock::now();
    if (now - caches_released_ < std::chrono::seconds(10)) return;
    caches_released_ = now;
#ifdef _WIN32
    // What the screens left behind and have not used for 10 s (another screen's effects and layers).
    if (const auto device = d2dDevice()) device->ClearResources(10000);
#endif
}

void Renderer::trimGraphics() {
#ifdef _WIN32
    if (swap_) { swap_.trim(); return; }
    if (const auto device = d2dDevice()) device->ClearResources(0);
#endif
}

void Renderer::trimIdle() {
#ifdef _WIN32
    // The picture on the screen keeps its sharpened copy; the one before it, and the glass's copies, are made again when needed.
    if (sharpened_[0].bitmap && sharpened_[1].bitmap) (sharpened_[0].used < sharpened_[1].used ? sharpened_[0] : sharpened_[1]) = {};
    frost_copy_.Reset(); frost_foreground_.Reset();
    if (const auto device = d2dDevice()) device->ClearResources(2000);
    if (swap_) swap_.trimPool();
#endif
}

void* Renderer::videoDevice() {
#ifdef _WIN32
    if (!swap_ || !gpu_video_) return nullptr;
    swap_.protectForVideo(); // Media Foundation decodes on its own threads with this device.
    return swap_.device3d();
#else
    return nullptr;
#endif
}

void* Renderer::videoTexture(uint32_t width, uint32_t height, VideoSlot slot) {
#ifdef _WIN32
    if (!swap_ || !target_ || !width || !height) return nullptr;
    auto& surface = videoSurface(slot);
    if (surface.texture) {
        D3D11_TEXTURE2D_DESC current{};
        surface.texture->GetDesc(&current);
        if (current.Width == width && current.Height == height) return surface.texture.Get();
    }
    surface.reset();
    D3D11_TEXTURE2D_DESC description{};
    description.Width = width; description.Height = height;
    description.MipLevels = 1; description.ArraySize = 1;
    description.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    description.SampleDesc = {1, 0};
    description.Usage = D3D11_USAGE_DEFAULT;
    // Media Foundation's video processor draws into it; Direct2D samples it.
    description.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    description.MiscFlags = D3D11_RESOURCE_MISC_SHARED; // No copy in RAM (gpu_bitmap.hpp).
    ComPtr<IDXGISurface> dxgi;
    ComPtr<ID2D1Bitmap1> bitmap;
    const auto properties = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), 96, 96);
    HRESULT made = swap_.device3d()->CreateTexture2D(&description, nullptr, surface.texture.GetAddressOf());
    if (FAILED(made)) { description.MiscFlags = 0; made = swap_.device3d()->CreateTexture2D(&description, nullptr, surface.texture.GetAddressOf()); }
    if (FAILED(made) ||
        FAILED(surface.texture.As(&dxgi)) || FAILED(swap_.context()->CreateBitmapFromDxgiSurface(dxgi.Get(), &properties, bitmap.GetAddressOf()))) {
        surface.reset();
        return nullptr;
    }
    surface.bitmap = bitmap;
    return surface.texture.Get();
#else
    (void)width; (void)height; (void)slot;
    return nullptr;
#endif
}

void Renderer::showVideoTexture(VideoSlot slot) {
#ifdef _WIN32
    const auto& surface = videoSurface(slot);
    if (!surface.bitmap) return;
    if (slot == VideoSlot::wallpaper) { wallpaper_video_ = surface.bitmap; wallpaper_video_brightness_ = 0.35f; return; }
    if (slot == VideoSlot::preview) { wallpaper_preview_video_ = surface.bitmap; return; }
    if (slot == VideoSlot::boot) { boot_video_ = surface.bitmap; return; }
    if (video_bitmap_ == surface.bitmap) return;
    const bool first = !video_bitmap_; // The video starts: its fade-in (a new size only swaps the picture).
    video_bitmap_ = surface.bitmap;
    video_blur_.Reset();
    if (first) video_started_ = std::chrono::steady_clock::now();
#else
    (void)slot;
#endif
}

// The gradients kept from frame to frame: first those on pictures and shortcut tiles, which keep their own
// colours in the light interface, then the page's.
void Renderer::createGradients() {
    createPictureGradients();
    const D2D1_GRADIENT_STOP aura_stops[] = {
        {0.0f, color(0.27f, 0.56f, 0.56f, 0.17f)},
        {0.4f, color(0.16f, 0.31f, 0.34f, 0.055f)},
        {1.0f, color(0, 0, 0, 0)}
    };
    ComPtr<ID2D1GradientStopCollection> stops;
    if (SUCCEEDED(createStops(aura_stops, 3, stops.GetAddressOf())))
        target_->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties(
            D2D1::Point2F(0, 0), D2D1::Point2F(0, 0), 510, 380), stops.Get(), aura_.GetAddressOf());
    const D2D1_GRADIENT_STOP backdrop_stops[] = {
        {0.0f, color(0.016f, 0.019f, 0.025f, 0.48f)},
        {0.38f, color(0.016f, 0.019f, 0.025f, 0.24f)},
        {0.69f, color(0.016f, 0.019f, 0.025f, 0.43f)},
        {1.0f, color(0.016f, 0.019f, 0.025f, 0.91f)}
    };
    stops.Reset();
    if (SUCCEEDED(createStops(backdrop_stops, 4, stops.GetAddressOf())))
        target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(
            D2D1::Point2F(0, 0), D2D1::Point2F(0, 900)), stops.Get(), backdrop_fade_.GetAddressOf());
    const D2D1_GRADIENT_STOP friends_stops[] = {
        {0.0f, color(0, 0, 0, 0)}, {0.2f, color(0, 0, 0, 0.104f)},
        {0.5f, color(0, 0, 0, 0.5f)}, {0.8f, color(0, 0, 0, 0.896f)},
        {1.0f, color(0, 0, 0, 1)}
    };
    stops.Reset();
    if (SUCCEEDED(createStops(friends_stops, 5, stops.GetAddressOf()))) {
        target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(
            D2D1::Point2F(0, 0), D2D1::Point2F(1600, 0)), stops.Get(), friends_backdrop_.GetAddressOf());
        target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(
            D2D1::Point2F(0, 0), D2D1::Point2F(32, 0)), stops.Get(), category_rail_mask_.GetAddressOf());
    }
    const D2D1_GRADIENT_STOP categories_stops[] = {
        {0.0f, color(0, 0, 0, 1)}, {0.2f, color(0, 0, 0, 0.896f)},
        {0.5f, color(0, 0, 0, 0.5f)}, {0.8f, color(0, 0, 0, 0.104f)},
        {1.0f, color(0, 0, 0, 0)}
    };
    stops.Reset();
    if (SUCCEEDED(createStops(categories_stops, 5, stops.GetAddressOf())))
        target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(
            D2D1::Point2F(0, 0), D2D1::Point2F(1600, 0)), stops.Get(), category_backdrop_.GetAddressOf());
    // Quick bar: 0 at the bottom edge, 1 where the fade ends (drawQuickPanel sets the points).
    const D2D1_GRADIENT_STOP quick_stops[] = {
        {0.0f, color(0, 0, 0, 0.95f)}, {0.3f, color(0, 0, 0, 0.85f)},
        {0.55f, color(0, 0, 0, 0.55f)}, {0.8f, color(0, 0, 0, 0.18f)},
        {1.0f, color(0, 0, 0, 0)}
    };
    stops.Reset();
    if (SUCCEEDED(createStops(quick_stops, 5, stops.GetAddressOf())))
        target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(
            D2D1::Point2F(0, 900), D2D1::Point2F(0, 0)), stops.Get(), quick_fade_.GetAddressOf());
    // Quick bar focus ring (PS5): drawn across the ring from its brightest point (0) to the
    // opposite side (1), so a lit stretch of about +-60 degrees fades into a faint rest of the ring.
    const D2D1_GRADIENT_STOP ring_stops[] = {
        {0.0f, color(0.97f, 0.97f, 0.97f, 1.0f)}, {0.18f, color(0.97f, 0.97f, 0.97f, 0.82f)},
        {0.42f, color(0.97f, 0.97f, 0.97f, 0.36f)}, {1.0f, color(0.97f, 0.97f, 0.97f, 0.2f)}
    };
    stops.Reset();
    if (SUCCEEDED(createStops(ring_stops, 4, stops.GetAddressOf())))
        target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(
            D2D1::Point2F(0, 0), D2D1::Point2F(0, 1)), stops.Get(), quick_ring_.GetAddressOf());
    // PSfive: the picture stays bright in the middle, darker under the row of tiles at the top
    // and under the buttons and the quick bar at the bottom (drawPsfive sets the end point).
    const D2D1_GRADIENT_STOP psfive_stops[] = {
        {0.0f, color(0, 0, 0, 0.62f)}, {0.17f, color(0, 0, 0, 0.36f)}, {0.36f, color(0, 0, 0, 0.06f)},
        {0.6f, color(0, 0, 0, 0.04f)}, {0.82f, color(0, 0, 0, 0.30f)}, {1.0f, color(0, 0, 0, 0.62f)}
    };
    stops.Reset();
    if (SUCCEEDED(createStops(psfive_stops, 6, stops.GetAddressOf())))
        target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(
            D2D1::Point2F(0, 0), D2D1::Point2F(0, 900)), stops.Get(), psfive_shade_.GetAddressOf());
    // Cinematic's darkening under its words (the stops of a tile's status shade, but the page's colours).
    const D2D1_GRADIENT_STOP column_stops[] = {
        {0.0f, color(0, 0, 0, 0)}, {0.35f, color(0, 0, 0, 0.20f)},
        {0.62f, color(0, 0, 0, 0.72f)}, {1.0f, color(0, 0, 0, 0.96f)}
    };
    stops.Reset();
    if (SUCCEEDED(createStops(column_stops, 4, stops.GetAddressOf())))
        target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(
            D2D1::Point2F(0, 0), D2D1::Point2F(0, 1)), stops.Get(), column_shade_.GetAddressOf());
}

void Renderer::createPictureGradients() {
    const OwnColours own(*this);
    const D2D1_GRADIENT_STOP shade_stops[] = {
        {0.0f, color(0, 0, 0, 0)}, {0.57f, color(0, 0, 0, 0)}, {1.0f, color(0, 0, 0, 0.54f)}
    };
    ComPtr<ID2D1GradientStopCollection> stops;
    if (SUCCEEDED(createStops(shade_stops, 3, stops.GetAddressOf())))
        target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(
            D2D1::Point2F(0, 0), D2D1::Point2F(0, 1)), stops.Get(), shade_.GetAddressOf());
    const D2D1_GRADIENT_STOP install_stops[] = {
        {0.0f, color(0, 0, 0, 0)}, {0.56f, color(0, 0, 0, 0)},
        {0.80f, color(0, 0, 0, 0.26f)}, {1.0f, color(0, 0, 0, 0.78f)}
    };
    stops.Reset();
    if (SUCCEEDED(createStops(install_stops, 4, stops.GetAddressOf())))
        target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(
            D2D1::Point2F(0, 0), D2D1::Point2F(0, 1)), stops.Get(), install_vignette_.GetAddressOf());
    // Readable status text on bright art, fading smoothly into the image instead
    // of sitting in a separate panel. Reused by squares, posters and capsules.
    const D2D1_GRADIENT_STOP status_stops[] = {
        {0.0f, color(0, 0, 0, 0)}, {0.35f, color(0, 0, 0, 0.20f)},
        {0.62f, color(0, 0, 0, 0.72f)}, {1.0f, color(0, 0, 0, 0.96f)}
    };
    stops.Reset();
    if (SUCCEEDED(createStops(status_stops, 4, stops.GetAddressOf())))
        target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(
            D2D1::Point2F(0, 0), D2D1::Point2F(0, 1)), stops.Get(), status_shade_.GetAddressOf());
    // Metro shortcut tiles, lighter at the top-left corner (drawMetroTile sets the points):
    // Biblioteka green, Platformy PC blue, Emulacja violet, Ustawienia slate, Glance amber,
    // Towarzyszka a dark graphite (her picture is the colour).
    constexpr float metro_colors[6][2][3] = {
        {{0.24f, 0.66f, 0.27f}, {0.05f, 0.33f, 0.10f}}, {{0.25f, 0.53f, 0.88f}, {0.06f, 0.21f, 0.50f}},
        {{0.64f, 0.32f, 0.82f}, {0.28f, 0.09f, 0.44f}}, {{0.42f, 0.47f, 0.55f}, {0.15f, 0.18f, 0.23f}},
        {{0.92f, 0.58f, 0.20f}, {0.52f, 0.22f, 0.05f}}, {{0.17f, 0.17f, 0.18f}, {0.035f, 0.035f, 0.04f}}};
    for (size_t i = 0; i < metro_gradients_.size(); ++i) {
        const auto& [light, dark] = metro_colors[i];
        const D2D1_GRADIENT_STOP metro_stops[] = {{0.0f, color(light[0], light[1], light[2])},
                                                  {1.0f, color(dark[0], dark[1], dark[2])}};
        stops.Reset();
        if (SUCCEEDED(createStops(metro_stops, 2, stops.GetAddressOf())))
            target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(1, 1)),
                                               stops.Get(), metro_gradients_[i].GetAddressOf());
    }
}

void Renderer::resetGradients() {
    shade_.Reset(); install_vignette_.Reset(); status_shade_.Reset(); column_shade_.Reset(); artwork_fade_.Reset(); backdrop_fade_.Reset();
    friends_backdrop_.Reset(); category_backdrop_.Reset(); category_rail_mask_.Reset(); quick_fade_.Reset(); quick_ring_.Reset(); psfive_shade_.Reset();
    desktop_shade_.Reset(); desktop_fade_top_.Reset(); desktop_fade_bottom_.Reset(); desktop_hero_fade_.Reset(); desktop_continue_fade_.Reset();
    aura_.Reset();
    for (auto& gradient : metro_gradients_) gradient.Reset();
}

bool Renderer::createTargetResources() {
#ifdef LAUNCHME_UI_TEST
    if (std::getenv("LAUNCHME_UI_LIGHT")) light_ = true; // Cases which never apply the settings.
#endif
    if (FAILED(target_->CreateSolidColorBrush(color(1, 1, 1), solid_.GetAddressOf()))) return false;
    {
        ComPtr<ID2D1DeviceContext> context;
        bc1_supported_ = SUCCEEDED(target_.As(&context)) && context->IsDxgiFormatSupported(DXGI_FORMAT_BC1_UNORM);
        bc3_supported_ = bc1_supported_ && context->IsDxgiFormatSupported(DXGI_FORMAT_BC3_UNORM);
    }
    if (SUCCEEDED(target_.As(&realizer_)) &&
        FAILED(realizer_->CreateFilledGeometryRealization(squircle_.Get(), squircle_tolerance, squircle_fill_.GetAddressOf())))
        realizer_.Reset();
    if (realizer_ && squircle_compact_)
        realizer_->CreateFilledGeometryRealization(squircle_compact_.Get(), squircle_tolerance, squircle_compact_fill_.GetAddressOf());
    createGradients();
    for (auto& cover : covers_) createBitmap(cover);
    for (auto& logo : logos_) createBitmap(logo);
    createBitmap(tile_backdrop_);
    for (auto& hero : heroes_) createBitmap(hero);
    for (auto& poster : posters_) createBitmap(poster);
    for (auto& disc : discs_) createBitmap(disc);
    for (auto& picture : launch_art_) createBitmap(picture);
    for (auto& thumbnail : artwork_thumbnails_) createBitmap(thumbnail);
    for (auto& thumbnail : plugin_thumbnails_) createBitmap(thumbnail);
    for (auto& thumbnail : glance_thumbnails_) createBitmap(thumbnail);
    for (auto& thumbnail : screenshot_thumbs_) createBitmap(thumbnail);
    for (auto& cover : screenshot_group_covers_) createBitmap(cover);
    createBitmap(screenshot_full_);
    for (auto& image : profile_images_) createBitmap(image);
    for (auto& image : recap_images_) createBitmap(image);
    for (auto& image : recomp_images_) createBitmap(image);
    createBitmap(install_art_); createBitmap(install_next_); createBitmap(install_scan_);
    for (auto& image : storage_covers_) createBitmap(image);
    for (auto& image : music_covers_) createBitmap(image);
    for (auto& image : desktop_recent_) createBitmap(image);
    createBitmap(case_front_);
    createBitmap(case_back_);
    createBitmap(case_side_);
    for (auto& page : manual_pages_) createBitmap(page);
    for (auto& [id, icon] : widget_icons_) { (void)id; createBitmap(icon); }
    for (auto& tile : tile_thumbnails_) for (auto& thumbnail : tile) createBitmap(thumbnail);
    for (auto& [id, avatar] : avatars_) { (void)id; createBitmap(avatar); }
    for (auto& [name, badge] : platform_badges_) { (void)name; createBitmap(badge); }
    for (auto& image : saver_slots_) createBitmap(image);
    createBitmap(wallpaper_);
    createBitmap(psfive_shot_full_);
    for (auto* list : {&psfive_shots_, &psfive_similar_}) for (auto& image : *list) createBitmap(image);
    createBitmap(file_browser_preview_);
    for (auto& image : file_thumbs_) createBitmap(image);
    createBitmap(notification_cover_);
    createBitmap(custom_poster_);
    for (auto& slot : props_art_) createBitmap(slot);
    createBitmap(meta_poster_);
    createBitmap(overlay_picture_);
    for (auto& image : find_thumbs_) createBitmap(image);
    for (auto& image : band_covers_) createBitmap(image);
    for (auto& image : switcher_covers_) createBitmap(image);
    for (auto& image : place_images_) createBitmap(image);
    createBitmap(snitch_avatar_);
    createBitmap(companion_photo_);
    createBitmap(companion_photo_large_);
    for (auto& [id, image] : companion_feed_images_) createBitmap(image);
    return true;
}

void Renderer::discardTarget() {
    // Keep exit_capture_attempted_: after device loss use the plain fade fallback.
    exit_frame_.Reset(); exit_line_.Reset(); exit_glow_.Reset();
    screen_frame_.Reset(); screen_bow_target_.Reset(); blade_left_shape_.Reset(); blade_left_rim_.Reset(); blade_right_shape_.Reset(); blade_right_rim_.Reset(); blade_cache_height_ = 0.0f; blade_cache_shape_ = -1; last_frame_.Reset(); fading_frame_.Reset(); screen_ui_target_.Reset(); desktop_backdrop_.Reset();
    main_target_.Reset(); main_realizer_.Reset(); kept_scene_.Reset(); kept_blur_.Reset(); editor_scene_.Reset();
    // Theme Studio's scene target matches the new one's size: kept, it would draw on the lost device
    // and every frame would ask for the target again.
    theme_scene_target_.Reset(); theme_scene_bitmap_.Reset(); theme_main_target_.Reset(); theme_main_realizer_.Reset();
    // An achievement toast's bitmaps: a new target may reuse the old one's address, so the pointer check alone is not enough.
    toast_icon_.Reset(); toast_icon_target_ = nullptr; toast_backdrop_.Reset(); toast_backdrop_source_ = nullptr;
    kept_hero_.bitmap.Reset(); kept_hero_.brush.Reset();
    dropMovingPictures();
    art_frames_.clear(); // The slots lose their bitmaps below; the launcher hands frames in again.
    for (auto& animation : artwork_animations_) { animation.bitmap.Reset(); animation.brush.Reset(); }
    hero_shown_.bitmap.Reset(); hero_leaving_ = {}; hero_mix_ = 1; // The shown picture comes back from its slot.
    video_bitmap_.Reset(); video_blur_.Reset(); // The next video frame creates them again.
    wallpaper_.bitmap.Reset(); wallpaper_.brush.Reset(); wallpaper_video_.Reset(); wallpaper_preview_video_.Reset(); boot_video_.Reset();
    sign_in_picture_.bitmap.Reset(); sign_in_picture_.brush.Reset(); // Decoded again from its bytes; the old one would fail every frame.
    psfive_shot_full_.bitmap.Reset(); psfive_shot_full_.brush.Reset();
    shot_prev_bitmap_.Reset(); shot_last_index_ = SIZE_MAX;
    for (auto* list : {&psfive_shots_, &psfive_similar_}) for (auto& image : *list) { image.bitmap.Reset(); image.brush.Reset(); }
    cinematic_hero_.Reset(); cinematic_previous_hero_.Reset();
    desktop_hero_.Reset(); desktop_hero_previous_.Reset(); // Bitmaps of the old device: the pane picks its picture again.
    desktop_ambient_.Reset(); desktop_ambient_prev_.Reset();
    // gray_failed may come from the lost target: the new one tries again.
    for (auto& cover : covers_) { cover.bitmap.Reset(); cover.brush.Reset(); cover.gray_bitmap.Reset(); cover.gray_brush.Reset(); cover.gray_failed = false; cover.blurred.Reset(); cover.blurred_source.Reset(); cover.desaturated.Reset(); cover.desaturated_source.Reset(); cover.glow.Reset(); cover.glow_source.Reset(); }
    for (auto& logo : logos_) { logo.bitmap.Reset(); logo.brush.Reset(); }
    tile_backdrop_.bitmap.Reset(); tile_backdrop_.brush.Reset(); tile_backdrop_.glow.Reset(); tile_backdrop_.glow_source.Reset();
    for (auto& hero : heroes_) { hero.bitmap.Reset(); hero.brush.Reset(); hero.blurred.Reset(); hero.blurred_source.Reset(); hero.desaturated.Reset(); hero.desaturated_source.Reset(); hero.glow.Reset(); hero.glow_source.Reset(); }
    for (auto& poster : posters_) { poster.bitmap.Reset(); poster.brush.Reset(); poster.gray_bitmap.Reset(); poster.gray_brush.Reset(); poster.gray_failed = false; poster.blurred.Reset(); poster.blurred_source.Reset(); poster.desaturated.Reset(); poster.desaturated_source.Reset(); poster.glow.Reset(); poster.glow_source.Reset(); }
    for (auto& picture : launch_art_) { picture.bitmap.Reset(); picture.brush.Reset(); picture.blurred.Reset(); picture.blurred_source.Reset(); }
    for (auto& disc : discs_) { disc.bitmap.Reset(); disc.brush.Reset(); disc.gray_bitmap.Reset(); disc.gray_brush.Reset(); disc.gray_failed = false; }
    for (auto* image : {&case_front_, &case_back_, &case_side_, &case_medium_}) { image->bitmap.Reset(); image->brush.Reset(); image->gray_bitmap.Reset(); image->gray_brush.Reset(); image->gray_failed = false; }
    for (auto& page : manual_pages_) { page.bitmap.Reset(); page.brush.Reset(); }
    case_faces_ = {};
    box_picture_.Reset();
    medium_faces_ = {};
    showcase_names_.clear();
    showcase_grain_.Reset();
    console_ = {};
    medium_picture_.Reset();
#ifdef _WIN32
    box3d_.reset();
    medium3d_.reset();
    console3d_.reset();
#endif
    crtRelease();
    upscaleRelease();
    for (auto& thumbnail : artwork_thumbnails_) { thumbnail.bitmap.Reset(); thumbnail.brush.Reset(); }
    file_browser_preview_.bitmap.Reset(); file_browser_preview_.brush.Reset();
    for (auto& image : file_thumbs_) { image.bitmap.Reset(); image.brush.Reset(); }
    notification_cover_.bitmap.Reset(); notification_cover_.brush.Reset();
    custom_poster_.bitmap.Reset(); custom_poster_.brush.Reset();
    for (auto& slot : props_art_) { slot.bitmap.Reset(); slot.brush.Reset(); }
    meta_poster_.bitmap.Reset(); meta_poster_.brush.Reset();
    overlay_picture_.bitmap.Reset(); overlay_picture_.brush.Reset();
    for (auto& image : find_thumbs_) { image.bitmap.Reset(); image.brush.Reset(); }
    for (auto& image : band_covers_) { image.bitmap.Reset(); image.brush.Reset(); }
    for (auto& image : switcher_covers_) { image.bitmap.Reset(); image.brush.Reset(); }
    for (auto& image : place_images_) { image.bitmap.Reset(); image.brush.Reset(); }
    snitch_avatar_.bitmap.Reset(); snitch_avatar_.brush.Reset();
    companion_photo_.bitmap.Reset(); companion_photo_.brush.Reset();
    companion_photo_large_.bitmap.Reset(); companion_photo_large_.brush.Reset();
    for (auto& [id, image] : companion_feed_images_) { image.bitmap.Reset(); image.brush.Reset(); image.decoding.reset(); }
    for (auto& thumbnail : plugin_thumbnails_) { thumbnail.bitmap.Reset(); thumbnail.brush.Reset(); }
    for (auto& thumbnail : glance_thumbnails_) { thumbnail.bitmap.Reset(); thumbnail.brush.Reset(); thumbnail.blurred.Reset(); thumbnail.blurred_source.Reset(); }
    for (auto& thumbnail : screenshot_thumbs_) { thumbnail.bitmap.Reset(); thumbnail.brush.Reset(); }
    for (auto& cover : screenshot_group_covers_) { cover.bitmap.Reset(); cover.brush.Reset(); }
    screenshot_full_.bitmap.Reset(); screenshot_full_.brush.Reset();
    for (auto& image : profile_images_) { image.bitmap.Reset(); image.brush.Reset(); }
    for (auto& image : recap_images_) { image.bitmap.Reset(); image.brush.Reset(); }
    for (auto& image : recomp_images_) { image.bitmap.Reset(); image.brush.Reset(); }
    for (auto* image : {&install_art_, &install_next_, &install_scan_}) { image->bitmap.Reset(); image->brush.Reset(); }
    for (auto& image : storage_covers_) { image.bitmap.Reset(); image.brush.Reset(); }
    for (auto& image : music_covers_) { image.bitmap.Reset(); image.brush.Reset(); }
    for (auto& image : desktop_recent_) { image.bitmap.Reset(); image.brush.Reset(); }
    for (auto& [id, sprite] : companion_sprites_) { (void)id; sprite.cover.bitmap.Reset(); sprite.cover.brush.Reset(); sprite.cover.decoding.reset(); }
    for (auto& [id, icon] : widget_icons_) { (void)id; icon.bitmap.Reset(); icon.brush.Reset(); }
    for (auto& tile : tile_thumbnails_) for (auto& thumbnail : tile) { thumbnail.bitmap.Reset(); thumbnail.brush.Reset(); }
    for (auto& [id, avatar] : avatars_) { (void)id; avatar.bitmap.Reset(); avatar.brush.Reset(); }
    for (auto& [name, badge] : platform_badges_) { (void)name; badge.bitmap.Reset(); badge.brush.Reset(); }
    for (auto& image : saver_slots_) { image.bitmap.Reset(); image.brush.Reset(); }
    for (auto* list : {&covers_, &posters_}) for (auto& image : *list) if (image.steelbook) {
        image.steelbook->bitmap.Reset(); image.steelbook->brush.Reset(); image.steelbook->gloss.Reset(); image.steelbook->matte.Reset();
        image.steelbook->failed = false;
        image.steelbook->relief.Reset(); image.steelbook->rim_light.Reset(); image.steelbook->rim_shade.Reset();
        image.steelbook->lighting.Reset(); image.steelbook->highlight.Reset(); image.steelbook->masked.Reset();
        image.steelbook->surface_transform.Reset(); image.steelbook->printed.Reset();
    }
    steelbook_edge_.Reset(); steelbook_light_.Reset(); steelbook_sheen_.Reset(); steelbook_haze_.Reset();
    shelf_floor_.Reset(); shelf_fade_.Reset(); shelf_shade_.Reset(); shelf_gloss_.Reset(); shelf_glow_.Reset(); shelf_spines_.clear(); package_bands_.clear(); package_light_.Reset();
    steelbook_streak_.Reset(); steelbook_surface_.Reset();
    media_edge_.Reset(); medium_images_.clear(); disc_metal_.Reset(); disc_wedge_.Reset();
    disc_bare_.Reset(); disc_gloss_.Reset(); disc_bare_brush_.Reset(); disc_gloss_brush_.Reset(); disc_light_x_ = 1000;
    saver_context_.Reset(); saver_context_checked_ = false; saver_layer_.Reset();
    saver_mask_.Reset(); saver_sheen_.Reset(); saver_shade_.Reset(); saver_shadow_.Reset(); saver_glows_.clear();
    resetGradients(); grid_mask_.Reset();
    category_rail_layer_.Reset(); quick_layer_.Reset();
    for (auto& bitmap : frost_bitmaps_) bitmap.Reset();
    gradient_cache_.clear();
    frost_blur_.Reset(); frost_ready_ = false;
    frost_foreground_.Reset(); frost_composite_.Reset(); frost_saturation_.Reset();
#ifdef _WIN32
    frost_copy_.Reset(); frost_down_rt_.Reset(); frost_baked_rt_.Reset(); frost_baked_ctx_.Reset();
    frost_crop_.Reset(); frost_baked_sat_.Reset(); frost_baked_blur_.Reset(); frost_baked_ready_ = false;
#endif
    soft_shadows_.clear();
    glow_shape_rt_.Reset(); glow_shape_ink_.Reset();
    for (auto& t : glow_targets_) t.Reset();
    for (auto& c : glow_ctxs_) c.Reset();
    for (auto& c : glow_crops_) c.Reset();
    for (auto& b : glow_blurs_) b.Reset();
    glow_stamps_.fill(-1.0f); glow_next_ = 0;
    orbit_blur_.Reset(); orbit_ink_.Reset(); orbit_target_.Reset();
    squircle_strokes_.clear(); squircle_fill_.Reset(); realizer_.Reset();
    brand_realizations_.clear(); poster_shapes_.clear();
    squircle_compact_strokes_.clear(); squircle_compact_fill_.Reset();
    solid_.Reset(); target_.Reset(); window_target_.Reset();
#ifdef _WIN32
    // Last: everything made on the device went above; a new one comes with the next target.
    for (auto& surface : video_surfaces_) surface.reset();
    swap_.reset();
#endif
}

DecodeKind Renderer::decodeKind(const Cover& cover) const {
    DecodeKind kind{!cover.hero && !cover.logo, cover.hero, cover.logo, cover.short_edge};
    kind.loose_edge = cover.loose_edge;
    kind.photo = cover.photo;
    // Backgrounds keep what covers the screen (at least 1080p, so a window made larger later stays
    // sharp): a 3840×1240 hero is 3344×1080 on a 1080p screen, not 1920×620 enlarged 1.75×.
    if (cover.hero && target_) {
        const auto pixels = target_->GetPixelSize();
        kind.cover_width = std::max(1920u, pixels.width);
        kind.cover_height = std::max(1080u, pixels.height);
    }
    // Kompresja grafik: opaque art as BC1, logos as BC3 (their alpha); backgrounds only in the low memory
    // mode, as their smooth full-screen gradients show BC1's steps most.
    kind.block_compress = block_compress_ && bc1_supported_ && (!cover.logo || bc3_supported_) && (!cover.hero || low_memory_);
    kind.block_alpha = kind.block_compress && cover.logo;
    return kind;
}

void Renderer::bindPicture(Cover& cover, ImageBytes pixels) {
    cover.pixels = std::move(pixels);
    cover.droppable = true; cover.dropped = false;
    cover.source.reset(); cover.source_size = 0; cover.source_hash = 0;
}

void Renderer::rebindPicture(Cover& cover, const ImageBytes& pixels) {
    if (!cover.dropped || !pixels) return;
    if (cover.source.expired()) cover.source = pixels; // Read again: the cache's new buffer.
    // To be decoded again (its bitmap went with the device): the bytes come back until uploaded.
    if (!cover.bitmap) { cover.pixels = pixels; cover.dropped = false; }
}

void Renderer::dropBytes(Cover& cover) {
    if (cover.photo && cover.pixels && !cover.decoding) { // Up to 48 MB each, on the disk: the gallery reads it again (takeArtLost).
        cover.source.reset(); cover.pixels.reset(); cover.dropped = true;
        return;
    }
    if (!low_memory_ || !cover.droppable || !cover.pixels || cover.decoding) return;
    cover.source = cover.pixels;
    cover.source_size = cover.pixels->size();
    cover.source_hash = imageHash(*cover.pixels);
    cover.pixels.reset();
    cover.dropped = true;
}

// Hands encoded bytes to a decoder; device loss preserves a decode already in flight.
void Renderer::createBitmap(Cover& cover) {
    if (cover.steelbook && cover.steelbook->source != cover.encoded()) cover.steelbook.reset();
    if (!target_ || !cover.loaded() || cover.bitmap) return;
    if (!cover.decoding) {
        auto bytes = cover.encoded();
        if (!bytes) { cover = {}; art_lost_ = true; return; } // Low memory: let go, and the bitmap went too.
        cover.decoding = decoder_.submit(std::move(bytes), decodeKind(cover));
    }
    if (cover.decoding->done.load(std::memory_order_acquire)) upload(cover, false);
}

void Renderer::upload(Cover& cover, bool reveal) {
    auto ticket = std::move(cover.decoding);
    if (!ticket || !target_) return;
    const auto& image = ticket->image;
    if (!image.valid()) return;
    const auto started = std::chrono::steady_clock::now();
    const auto properties = D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
    // A redecode at another size replaces the shown bitmap in place: no second fade-in.
    const bool replacing = cover.bitmap != nullptr;
    ComPtr<ID2D1Bitmap> bitmap;
    ComPtr<ID2D1BitmapBrush> brush;
    if (!image.blocks.empty()) {
        // Kompresja grafik: BC1 an eighth of the BGRA bitmap, BC3 (logos) a quarter. A target that
        // refuses it (or its brush) gets the blocks decoded here, and later pictures as BGRA.
        const bool bc3 = image.block_format == block_compression::Format::bc3;
        bool& supported = bc3 ? bc3_supported_ : bc1_supported_;
        ComPtr<ID2D1DeviceContext> context;
        ComPtr<ID2D1Bitmap1> compressed;
        if (supported && SUCCEEDED(target_.As(&context)) &&
            SUCCEEDED(gpu_bitmap::create(context.Get(), D2D1::SizeU(image.width, image.height), image.blocks.data(), (image.width / 4) * (bc3 ? 16 : 8),
                D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(bc3 ? DXGI_FORMAT_BC3_UNORM : DXGI_FORMAT_BC1_UNORM,
                                                                                    D2D1_ALPHA_MODE_PREMULTIPLIED)),
                compressed.GetAddressOf())) &&
            SUCCEEDED(target_->CreateBitmapBrush(compressed.Get(), brush.GetAddressOf()))) bitmap = std::move(compressed);
        else {
            supported = false; brush.Reset();
            const auto bgra = bc3 ? block_compression::decodeBc3(image.blocks.data(), image.blocks.size(), image.width, image.height)
                                  : block_compression::decodeBc1(image.blocks.data(), image.blocks.size(), image.width, image.height);
            if (bgra.empty() || FAILED(gpu_bitmap::create(target_.Get(), D2D1::SizeU(image.width, image.height), bgra.data(), image.width * 4,
                                                             properties, bitmap.GetAddressOf()))) return;
        }
    } else if (FAILED(gpu_bitmap::create(target_.Get(), D2D1::SizeU(image.width, image.height), image.pixels.data(), image.width * 4,
                                            properties, bitmap.GetAddressOf()))) return;
    cover.bitmap = std::move(bitmap);
    cover.brightness = image.brightness;
    if (replacing) {
        cover.brush.Reset(); cover.gray_bitmap.Reset(); cover.gray_brush.Reset(); cover.gray_failed = false;
        cover.blurred.Reset(); cover.blurred_source.Reset(); cover.desaturated.Reset(); cover.desaturated_source.Reset(); cover.glow.Reset(); cover.glow_source.Reset();
        reveal = false;
    }
    if (!cover.hero && !cover.logo) cover.accent = color(image.accent[0], image.accent[1], image.accent[2]);
    if (cover.logo && image.ink.valid) {
        cover.ink_bounds = D2D1::RectF(static_cast<float>(image.ink.left), static_cast<float>(image.ink.top),
                                       static_cast<float>(image.ink.right), static_cast<float>(image.ink.bottom));
        cover.has_ink_bounds = true;
        cover.ink_tone = image.ink_tone;
    }
    cover.brush.Reset();
    if (brush) cover.brush = std::move(brush);
    else target_->CreateBitmapBrush(cover.bitmap.Get(), cover.brush.GetAddressOf());
    if (cover.brush) {
        cover.brush->SetInterpolationMode(D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
#ifdef _WIN32
        ComPtr<ID2D1BitmapBrush1> brush1;
        if (SUCCEEDED(cover.brush.As(&brush1))) brush1->SetInterpolationMode1(D2D1_INTERPOLATION_MODE_CUBIC);
#endif
    }
    if (reveal) cover.revealed = last_reveal_ = std::chrono::steady_clock::now();
    dropBytes(cover); // Low memory: the launcher's cache or the disk has the picture.
    if (profiling_) { pending_upload_ms_ += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count(); ++pending_uploads_; }
}

// A share of the frame at the screen's rate: a fifth while things move (3 ms at 60 Hz, 0.9 ms at 240), more once they stand.
void Renderer::setUploadBudget(int hz, bool moving) {
    const double frame = 1e6 / std::clamp(hz, 30, 360);
    upload_budget_ = std::chrono::microseconds(static_cast<int64_t>(moving ? std::min(3000.0, frame * 0.2) : std::min(8000.0, frame * 0.5)));
}

void Renderer::uploadDecoded() {
    pruneSlots(); // Before anything of this frame holds one.
    const auto completed = decoder_.completed();
    if ((completed == decoded_seen_ && !uploads_left_) || !target_) return;
    decoded_seen_ = completed;
    uploads_left_ = false;
    const auto started = std::chrono::steady_clock::now(); // Looking for them counts too.
    // Finished decodes are uploaded most wanted first (DecodeTicket::priority) within a per-frame
    // budget: forty posters arriving together no longer cost one 15–20 ms frame at 4K. At least
    // one upload per frame; the rest waits for the next (animating() keeps frames coming).
    std::vector<std::pair<int, Cover*>> ready;
    const auto collect = [&](Cover& cover) {
        if (cover.decoding && cover.decoding->done.load(std::memory_order_acquire))
            ready.emplace_back(cover.decoding->priority.load(std::memory_order_relaxed), &cover);
        uploadSteelbook(cover);
    };
    for (auto* list : {&covers_, &logos_, &heroes_, &posters_, &discs_}) for (auto& cover : *list) collect(cover);
    for (auto* list : {&launch_art_, &artwork_thumbnails_, &plugin_thumbnails_, &glance_thumbnails_, &screenshot_thumbs_, &screenshot_group_covers_, &profile_images_, &recap_images_, &recomp_images_, &storage_covers_, &music_covers_,
                       &desktop_recent_})
        for (auto& cover : *list) collect(cover);
    collect(screenshot_full_);
    collect(case_front_);
    collect(case_back_);
    collect(case_side_);
    for (auto& page : manual_pages_) collect(page);
    for (auto& tile : tile_thumbnails_) for (auto& thumbnail : tile) collect(thumbnail);
    for (auto& [id, avatar] : avatars_) { (void)id; collect(avatar); }
    for (auto& [id, icon] : widget_icons_) { (void)id; collect(icon); }
    collect(tile_backdrop_);
    for (auto& [name, badge] : platform_badges_) { (void)name; collect(badge); }
    for (auto& image : saver_slots_) collect(image);
    collect(wallpaper_);
    collect(psfive_shot_full_);
    for (auto* list : {&psfive_shots_, &psfive_similar_}) for (auto& image : *list) collect(image);
    collect(file_browser_preview_);
    for (auto& image : file_thumbs_) collect(image);
    collect(notification_cover_);
    collect(custom_poster_);
    for (auto& slot : props_art_) collect(slot);
    collect(meta_poster_);
    collect(overlay_picture_);
    for (auto& image : find_thumbs_) collect(image);
    for (auto& image : band_covers_) collect(image);
    for (auto& image : switcher_covers_) collect(image);
    for (auto& image : place_images_) collect(image);
    collect(snitch_avatar_);
    collect(companion_photo_);
    collect(companion_photo_large_);
    for (auto& [id, image] : companion_feed_images_) collect(image);
    std::stable_sort(ready.begin(), ready.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (size_t i = 0; i < ready.size(); ++i) {
        if (i && std::chrono::steady_clock::now() - started >= upload_budget_) { uploads_left_ = true; break; }
        upload(*ready[i].second, true);
    }
}
