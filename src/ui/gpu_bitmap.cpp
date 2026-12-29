// Large pictures as shareable textures (gpu_bitmap.hpp): Windows only; Linux compiles this file empty.
#include "gpu_bitmap.hpp"
#ifdef _WIN32
#include <d2d1_3.h>
#include <d3d11.h>
#include <dxgi1_2.h>

using Microsoft::WRL::ComPtr;

namespace {
bool compressed(DXGI_FORMAT format) { return format == DXGI_FORMAT_BC1_UNORM || format == DXGI_FORMAT_BC3_UNORM; }

UINT32 bytesOf(D2D1_SIZE_U size, UINT32 pitch, DXGI_FORMAT format) {
    if (!pitch) return size.width * size.height * 4;
    return pitch * (compressed(format) ? (size.height + 3) / 4 : size.height);
}

// The Direct3D device the context draws with; none for a software target.
ComPtr<ID3D11Device> deviceOf(ID2D1DeviceContext* context) {
    ComPtr<ID2D1Device> device;
    ComPtr<ID2D1Device2> device2;
    ComPtr<IDXGIDevice> dxgi;
    ComPtr<ID3D11Device> found;
    context->GetDevice(device.GetAddressOf());
    if (device && SUCCEEDED(device.As(&device2)) && SUCCEEDED(device2->GetDxgiDevice(dxgi.GetAddressOf())) && dxgi) dxgi.As(&found);
    return found;
}

HRESULT shared(ID2D1DeviceContext* context, D2D1_SIZE_U size, const void* pixels, UINT32 pitch, const D2D1_BITMAP_PROPERTIES1& properties, ID2D1Bitmap1** bitmap) {
    const auto format = properties.pixelFormat.format;
    if (!size.width || !size.height || format == DXGI_FORMAT_UNKNOWN || properties.pixelFormat.alphaMode == D2D1_ALPHA_MODE_UNKNOWN ||
        (properties.bitmapOptions & ~D2D1_BITMAP_OPTIONS_TARGET) || bytesOf(size, pitch, format) < gpu_bitmap::shared_from_bytes) return E_INVALIDARG;
    const auto device = deviceOf(context);
    if (!device) return E_NOINTERFACE;
    D3D11_TEXTURE2D_DESC description{};
    description.Width = size.width; description.Height = size.height;
    description.MipLevels = description.ArraySize = 1;
    description.Format = format;
    description.SampleDesc = {1, 0};
    description.BindFlags = D3D11_BIND_SHADER_RESOURCE | (properties.bitmapOptions & D2D1_BITMAP_OPTIONS_TARGET ? D3D11_BIND_RENDER_TARGET : 0);
    description.MiscFlags = D3D11_RESOURCE_MISC_SHARED;
    const D3D11_SUBRESOURCE_DATA data{pixels, pitch, 0};
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<IDXGISurface> surface;
    HRESULT made = device->CreateTexture2D(&description, pixels ? &data : nullptr, texture.GetAddressOf());
    if (SUCCEEDED(made)) made = texture.As(&surface);
    if (SUCCEEDED(made)) made = context->CreateBitmapFromDxgiSurface(surface.Get(), &properties, bitmap);
#ifdef LAUNCHME_UI_TEST
    if (SUCCEEDED(made)) ++gpu_bitmap::shared_for_test;
#endif
    return made;
}
}

HRESULT gpu_bitmap::create(ID2D1DeviceContext* context, D2D1_SIZE_U size, const void* pixels, UINT32 pitch, const D2D1_BITMAP_PROPERTIES1& properties, ID2D1Bitmap1** bitmap) {
    if (!context) return E_POINTER;
    if (SUCCEEDED(shared(context, size, pixels, pitch, properties, bitmap))) return S_OK;
    return context->CreateBitmap(size, pixels, pitch, &properties, bitmap);
}

HRESULT gpu_bitmap::create(ID2D1RenderTarget* target, D2D1_SIZE_U size, const void* pixels, UINT32 pitch, const D2D1_BITMAP_PROPERTIES& properties, ID2D1Bitmap** bitmap) {
    if (!target) return E_POINTER;
    ComPtr<ID2D1DeviceContext> context;
    if (bytesOf(size, pitch, properties.pixelFormat.format) >= shared_from_bytes && SUCCEEDED(target->QueryInterface(IID_PPV_ARGS(context.GetAddressOf())))) {
        ComPtr<ID2D1Bitmap1> made;
        const auto own = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, properties.pixelFormat, properties.dpiX, properties.dpiY);
        if (SUCCEEDED(shared(context.Get(), size, pixels, pitch, own, made.GetAddressOf()))) { *bitmap = made.Detach(); return S_OK; }
    }
    return target->CreateBitmap(size, pixels, pitch, properties, bitmap);
}

HRESULT gpu_bitmap::surface(ID2D1RenderTarget* target, D2D1_SIZE_U size, Surface& out) {
    out = {};
    ComPtr<ID2D1DeviceContext> context;
    ComPtr<ID2D1Device> device;
    if (!target) return E_POINTER;
    HRESULT made = target->QueryInterface(IID_PPV_ARGS(context.GetAddressOf()));
    if (FAILED(made)) return made;
    context->GetDevice(device.GetAddressOf());
    if (!device) return E_NOINTERFACE;
    made = device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, out.context.GetAddressOf());
    const auto properties = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
    if (SUCCEEDED(made)) made = create(out.context.Get(), size, nullptr, 0, properties, out.bitmap.GetAddressOf());
    if (FAILED(made)) { out = {}; return made; }
    out.context->SetDpi(96, 96);
    out.context->SetTarget(out.bitmap.Get());
    return S_OK;
}
#endif
