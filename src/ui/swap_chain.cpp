// SwapChainTarget (swap_chain.hpp): Windows only; Linux compiles this file empty.
#include "swap_chain.hpp"
#ifdef _WIN32
#include <d2d1_1helper.h>
#include <d3d10.h>   // ID3D10Multithread, which Direct3D 11 devices answer too.
#include <dxgi1_3.h> // IDXGISwapChain2 (frame latency), IDXGIDevice3 (Trim).
#include <dxgi1_5.h> // IDXGIFactory5 (tearing support).

#include <algorithm>

using Microsoft::WRL::ComPtr;

namespace {
using CreateDCompDeviceFn = HRESULT(WINAPI*)(IDXGIDevice*, REFIID, void**);
CreateDCompDeviceFn loadDCompCreate() {
    static CreateDCompDeviceFn fn = []() -> CreateDCompDeviceFn {
        HMODULE mod = GetModuleHandleW(L"dcomp.dll");
        if (!mod) mod = LoadLibraryW(L"dcomp.dll");
        return mod ? reinterpret_cast<CreateDCompDeviceFn>(GetProcAddress(mod, "DCompositionCreateDevice")) : nullptr;
    }();
    return fn;
}

HRESULT createDevice(D3D_DRIVER_TYPE type, UINT flags, ComPtr<ID3D11Device>& device, ComPtr<ID3D11DeviceContext>& context) {
    static constexpr D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1,
                                                   D3D_FEATURE_LEVEL_10_0, D3D_FEATURE_LEVEL_9_3, D3D_FEATURE_LEVEL_9_2, D3D_FEATURE_LEVEL_9_1};
    device.Reset(); context.Reset();
    return D3D11CreateDevice(nullptr, type, nullptr, flags, levels, static_cast<UINT>(std::size(levels)), D3D11_SDK_VERSION,
                             device.GetAddressOf(), nullptr, context.GetAddressOf());
}
}

bool SwapChainTarget::create(ID2D1Factory* factory, HWND window, UINT width, UINT height, bool tearing) {
    reset();
    ComPtr<ID2D1Factory1> factory1;
    if (!factory || !window || FAILED(factory->QueryInterface(IID_PPV_ARGS(factory1.GetAddressOf())))) return false;
    // Video support lets Media Foundation decode game videos on this device (game_video.cpp); a
    // driver without it still draws, and WARP stands in for a missing GPU as the HWND target's does.
    constexpr UINT bgra = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    if (FAILED(createDevice(D3D_DRIVER_TYPE_HARDWARE, bgra | D3D11_CREATE_DEVICE_VIDEO_SUPPORT, device3d_, immediate_)) &&
        FAILED(createDevice(D3D_DRIVER_TYPE_HARDWARE, bgra, device3d_, immediate_)) &&
        FAILED(createDevice(D3D_DRIVER_TYPE_WARP, bgra, device3d_, immediate_))) { reset(); return false; }
    ComPtr<IDXGIDevice1> dxgi;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIFactory2> dxgi_factory;
    if (FAILED(device3d_.As(&dxgi)) || FAILED(dxgi->GetAdapter(adapter.GetAddressOf())) ||
        FAILED(adapter->GetParent(IID_PPV_ARGS(dxgi_factory.GetAddressOf()))) ||
        FAILED(factory1->CreateDevice(dxgi.Get(), device2d_.GetAddressOf())) ||
        FAILED(device2d_->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, context_.GetAddressOf()))) { reset(); return false; }
    ComPtr<IDXGIFactory5> factory5;
    BOOL allowed = FALSE;
    tearing_ = tearing && SUCCEEDED(dxgi_factory.As(&factory5)) &&
               SUCCEEDED(factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allowed, sizeof(allowed))) && allowed;
    flags_ = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT | (tearing_ ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0u);
    DXGI_SWAP_CHAIN_DESC1 description{};
    description.Width = std::max(1u, width);
    description.Height = std::max(1u, height);
    description.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    description.SampleDesc = {1, 0};
    description.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    description.BufferCount = 2;
    description.Scaling = DXGI_SCALING_STRETCH;
    description.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    description.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    description.Flags = flags_;
    if (FAILED(dxgi_factory->CreateSwapChainForHwnd(device3d_.Get(), window, &description, nullptr, nullptr, swap_chain_.GetAddressOf()))) {
        // Every frame is drawn whole, so the sequential flip model shows the same.
        description.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        if (FAILED(dxgi_factory->CreateSwapChainForHwnd(device3d_.Get(), window, &description, nullptr, nullptr, swap_chain_.GetAddressOf()))) {
            reset();
            return false;
        }
    }
    // Alt+Enter stays the launcher's own (F11 and Tryb TV's window modes), never DXGI's full screen.
    dxgi_factory->MakeWindowAssociation(window, DXGI_MWA_NO_ALT_ENTER);
    ComPtr<IDXGISwapChain2> latency;
    if (SUCCEEDED(swap_chain_.As(&latency)) && SUCCEEDED(latency->SetMaximumFrameLatency(1)))
        frame_latency_ = latency->GetFrameLatencyWaitableObject();
    context_->SetDpi(96, 96);
    if (!bindBackBuffer()) { reset(); return false; }
    return true;
}

bool SwapChainTarget::compositionSupported() { return loadDCompCreate() != nullptr; }

bool SwapChainTarget::createComposition(ID2D1Factory* factory, HWND window, UINT width, UINT height) {
    reset();
    const auto create_dcomp = loadDCompCreate();
    ComPtr<ID2D1Factory1> factory1;
    if (!create_dcomp || !factory || !window || FAILED(factory->QueryInterface(IID_PPV_ARGS(factory1.GetAddressOf())))) return false;
    constexpr UINT bgra = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    if (FAILED(createDevice(D3D_DRIVER_TYPE_HARDWARE, bgra, device3d_, immediate_)) &&
        FAILED(createDevice(D3D_DRIVER_TYPE_WARP, bgra, device3d_, immediate_))) { reset(); return false; }
    ComPtr<IDXGIDevice1> dxgi;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIFactory2> dxgi_factory;
    if (FAILED(device3d_.As(&dxgi)) || FAILED(dxgi->GetAdapter(adapter.GetAddressOf())) ||
        FAILED(adapter->GetParent(IID_PPV_ARGS(dxgi_factory.GetAddressOf()))) ||
        FAILED(factory1->CreateDevice(dxgi.Get(), device2d_.GetAddressOf())) ||
        FAILED(device2d_->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, context_.GetAddressOf()))) { reset(); return false; }
    context_->SetDpi(96, 96);
    composition_ = true;
    if (FAILED(create_dcomp(dxgi.Get(), IID_PPV_ARGS(dcomp_device_.GetAddressOf()))) ||
        FAILED(dcomp_device_->CreateTargetForHwnd(window, TRUE, dcomp_target_.GetAddressOf())) ||
        FAILED(dcomp_device_->CreateVisual(dcomp_visual_.GetAddressOf())) ||
        FAILED(dcomp_target_->SetRoot(dcomp_visual_.Get())) ||
        !createCanvas(std::max(1u, width), std::max(1u, height))) { reset(); return false; }
    // Keep the overlay in DWM's alpha-correct shader composition instead of a hardware MPO plane:
    // over full-screen Independent Flip games, MPO promotion can drop premultiplied alpha for
    // moments (additive blending / flicker). 254/255 is visually identical to 1.0.
    ComPtr<IDCompositionEffectGroup> effect;
    if (SUCCEEDED(dcomp_device_->CreateEffectGroup(effect.GetAddressOf())) &&
        SUCCEEDED(effect->SetOpacity(254.0f / 255.0f)))
        dcomp_visual_->SetEffect(effect.Get());
    return true;
}

// The composed overlay's picture: drawn into a texture of our own, then handed whole to a DirectComposition surface. No
// swap chain: Windows or the driver may take one over a full-screen game out of the composition, and its alpha was lost
// there for moments (the panel's colours added to the game's instead of covering it). A surface is always composed.
bool SwapChainTarget::createCanvas(UINT width, UINT height) {
    D3D11_TEXTURE2D_DESC description{};
    description.Width = width;
    description.Height = height;
    description.MipLevels = description.ArraySize = 1;
    description.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    description.SampleDesc = {1, 0};
    description.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    description.MiscFlags = D3D11_RESOURCE_MISC_SHARED; // No copy in RAM (gpu_bitmap.hpp).
    ComPtr<IDXGISurface> surface;
    const auto properties = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                                                    D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
    if (FAILED(device3d_->CreateTexture2D(&description, nullptr, canvas_.ReleaseAndGetAddressOf())) || FAILED(canvas_.As(&surface)) ||
        FAILED(context_->CreateBitmapFromDxgiSurface(surface.Get(), &properties, back_buffer_.ReleaseAndGetAddressOf())) ||
        FAILED(dcomp_device_->CreateSurface(width, height, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_ALPHA_MODE_PREMULTIPLIED, dcomp_surface_.ReleaseAndGetAddressOf())) ||
        FAILED(dcomp_visual_->SetContent(dcomp_surface_.Get()))) return false; // Shown with its first frame (presentCanvas commits both).
    context_->SetTarget(back_buffer_.Get());
    return true;
}

HRESULT SwapChainTarget::presentCanvas() {
    if (!canvas_ || !dcomp_surface_) return E_POINTER;
    ComPtr<ID3D11Texture2D> into;
    POINT at{};
    HRESULT done = dcomp_surface_->BeginDraw(nullptr, IID_PPV_ARGS(into.GetAddressOf()), &at);
    if (FAILED(done)) return done;
    immediate_->CopySubresourceRegion(into.Get(), 0, static_cast<UINT>(at.x), static_cast<UINT>(at.y), 0, canvas_.Get(), 0, nullptr);
    into.Reset();
    done = dcomp_surface_->EndDraw();
    if (SUCCEEDED(done)) done = dcomp_device_->Commit();
    return SUCCEEDED(done) ? device3d_->GetDeviceRemovedReason() : done;
}

bool SwapChainTarget::bindBackBuffer() {
    ComPtr<IDXGISurface> surface;
    // The swap chain's buffers are no shader input: drawn into and copied from, never drawn.
    const auto properties = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                                                    D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), 96, 96);
    if (FAILED(swap_chain_->GetBuffer(0, IID_PPV_ARGS(surface.GetAddressOf()))) ||
        FAILED(context_->CreateBitmapFromDxgiSurface(surface.Get(), &properties, back_buffer_.ReleaseAndGetAddressOf()))) return false;
    context_->SetTarget(back_buffer_.Get());
    return true;
}

void SwapChainTarget::reset() {
    if (context_) context_->SetTarget(nullptr);
    back_buffer_.Reset();
    canvas_.Reset();
    dcomp_surface_.Reset();
    dcomp_visual_.Reset();
    dcomp_target_.Reset();
    dcomp_device_.Reset();
#ifdef LAUNCHME_UI_TEST
    test_readback_.Reset();
    test_w_ = test_h_ = 0;
#endif
    context_.Reset();
    swap_chain_.Reset();
    device2d_.Reset();
    if (immediate_) { immediate_->ClearState(); immediate_->Flush(); }
    immediate_.Reset();
    device3d_.Reset();
    if (frame_latency_) { CloseHandle(frame_latency_); frame_latency_ = nullptr; }
    missed_waits_ = 0;
    flags_ = 0;
    tearing_ = protected_ = composition_ = false;
}

bool SwapChainTarget::resize(UINT width, UINT height) {
    if (!context_ || (!swap_chain_ && !composition_)) return false;
    // ResizeBuffers needs every reference to the old buffers gone, the device context's too.
    context_->SetTarget(nullptr);
    back_buffer_.Reset();
#ifdef LAUNCHME_UI_TEST
    test_readback_.Reset();
    test_w_ = test_h_ = 0;
#endif
    immediate_->OMSetRenderTargets(0, nullptr, nullptr);
    immediate_->Flush();
    if (composition_) return createCanvas(std::max(1u, width), std::max(1u, height));
    if (FAILED(swap_chain_->ResizeBuffers(0, std::max(1u, width), std::max(1u, height), DXGI_FORMAT_UNKNOWN, flags_))) return false;
    return bindBackBuffer();
}

void SwapChainTarget::waitForFrame(DWORD timeout_ms) {
    if (!frame_latency_ || missed_waits_ >= 3) return;
    missed_waits_ = WaitForSingleObject(frame_latency_, timeout_ms) == WAIT_TIMEOUT ? missed_waits_ + 1 : 0;
}

HRESULT SwapChainTarget::present(bool immediate) {
    if (composition_) {
#ifdef LAUNCHME_UI_TEST
        if (canvas_) {
            D3D11_TEXTURE2D_DESC desc{};
            canvas_->GetDesc(&desc);
            if (!test_readback_ || test_w_ != desc.Width || test_h_ != desc.Height) {
                desc.Usage = D3D11_USAGE_STAGING;
                desc.BindFlags = 0;
                desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
                test_w_ = desc.Width; test_h_ = desc.Height;
                if (FAILED(device3d_->CreateTexture2D(&desc, nullptr, test_readback_.ReleaseAndGetAddressOf()))) test_w_ = test_h_ = 0;
            }
            if (test_readback_) immediate_->CopyResource(test_readback_.Get(), canvas_.Get());
        }
#endif
        return presentCanvas();
    }
    if (!swap_chain_) return E_POINTER;
    const HRESULT shown = swap_chain_->Present(immediate ? 0 : 1, immediate && tearing_ ? DXGI_PRESENT_ALLOW_TEARING : 0);
    // Occluded (minimized, a locked screen) and the like are no failures: the next frame tries again.
    return shown == DXGI_ERROR_DEVICE_REMOVED || shown == DXGI_ERROR_DEVICE_RESET || shown == DXGI_ERROR_DEVICE_HUNG ? shown : S_OK;
}

#ifdef LAUNCHME_UI_TEST
int SwapChainTarget::readAlpha(int x, int y) const {
    if (!test_readback_ || !immediate_ || x < 0 || y < 0 || static_cast<UINT>(x) >= test_w_ || static_cast<UINT>(y) >= test_h_) return -1;
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(immediate_->Map(test_readback_.Get(), 0, D3D11_MAP_READ, 0, &mapped)) || !mapped.pData) return -1;
    const int alpha = static_cast<const uint8_t*>(mapped.pData)[static_cast<size_t>(y) * mapped.RowPitch + static_cast<size_t>(x) * 4 + 3];
    immediate_->Unmap(test_readback_.Get(), 0);
    return alpha;
}
#endif

void SwapChainTarget::protectForVideo() {
    if (protected_ || !device3d_) return;
    ComPtr<ID3D10Multithread> multithread;
    if (SUCCEEDED(device3d_.As(&multithread))) { multithread->SetMultithreadProtected(TRUE); protected_ = true; }
}

void SwapChainTarget::trim() {
    if (device2d_) device2d_->ClearResources(0);
    if (immediate_) { immediate_->ClearState(); immediate_->Flush(); }
    ComPtr<IDXGIDevice3> dxgi;
    if (device3d_ && SUCCEEDED(device3d_.As(&dxgi))) dxgi->Trim();
}

void SwapChainTarget::trimPool() {
    ComPtr<IDXGIDevice3> dxgi;
    if (device3d_ && SUCCEEDED(device3d_.As(&dxgi))) dxgi->Trim();
}

void SwapChainTarget::limitTextureMemory(UINT64 bytes) {
    if (device2d_) device2d_->SetMaximumTextureMemory(bytes);
}
#endif
