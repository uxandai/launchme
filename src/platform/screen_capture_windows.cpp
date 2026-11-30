#include "screen_capture.hpp"

#include <d3d11.h>
#include <dwmapi.h>
#include <dxgi1_2.h>
#include <dxgi1_5.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace screen_capture {
namespace {

float halfToFloat(uint16_t h) {
    const uint32_t sign = (static_cast<uint32_t>(h & 0x8000u)) << 16;
    const uint32_t exp = (h >> 10) & 0x1Fu;
    const uint32_t mant = h & 0x03FFu;
    uint32_t bits = 0;
    if (exp == 0) {
        if (mant == 0) bits = sign;
        else {
            uint32_t m = mant;
            int e = -14;
            while ((m & 0x0400u) == 0) { m <<= 1; --e; }
            m &= 0x03FFu;
            bits = sign | (static_cast<uint32_t>(e + 127) << 23) | (m << 13);
        }
    } else if (exp == 31) {
        bits = sign | 0x7F800000u | (mant << 13);
    } else {
        bits = sign | ((exp + 112u) << 23) | (mant << 13);
    }
    float f = 0;
    std::memcpy(&f, &bits, sizeof(f));
    return f;
}

uint8_t linearToSrgbByte(float v) {
    // Simple Reinhard tone mapping for HDR values > 1.0, then sRGB transfer.
    v = std::max(0.0f, v);
    if (v > 1.0f) v = v / (1.0f + v * 0.5f);
    v = std::clamp(v, 0.0f, 1.0f);
    const float s = v <= 0.0031308f ? 12.92f * v : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f;
    return static_cast<uint8_t>(std::clamp(std::lround(s * 255.0f), 0L, 255L));
}

RECT windowCaptureRect(HWND hwnd, const RECT& monitor_rect, bool crop) {
    if (!crop || !hwnd || !IsWindow(hwnd)) return monitor_rect;
    RECT wr{};
    if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &wr, sizeof(wr)))) {
        if (!GetWindowRect(hwnd, &wr)) return monitor_rect;
    }
    RECT clipped{};
    clipped.left = std::max(wr.left, monitor_rect.left);
    clipped.top = std::max(wr.top, monitor_rect.top);
    clipped.right = std::min(wr.right, monitor_rect.right);
    clipped.bottom = std::min(wr.bottom, monitor_rect.bottom);
    if (clipped.right - clipped.left < 64 || clipped.bottom - clipped.top < 64) return monitor_rect;
    return clipped;
}

Result captureDxgi(HMONITOR monitor, const RECT& monitor_rect, const RECT& capture_rect) {
    Result result;
    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf())))) return result;

    ComPtr<IDXGIAdapter1> chosen_adapter;
    ComPtr<IDXGIOutput> chosen_output;
    for (UINT ai = 0;; ++ai) {
        ComPtr<IDXGIAdapter1> adapter;
        if (factory->EnumAdapters1(ai, adapter.GetAddressOf()) == DXGI_ERROR_NOT_FOUND) break;
        for (UINT oi = 0;; ++oi) {
            ComPtr<IDXGIOutput> output;
            if (adapter->EnumOutputs(oi, output.GetAddressOf()) == DXGI_ERROR_NOT_FOUND) break;
            DXGI_OUTPUT_DESC desc{};
            if (SUCCEEDED(output->GetDesc(&desc)) && desc.Monitor == monitor) {
                chosen_adapter = adapter;
                chosen_output = output;
                break;
            }
        }
        if (chosen_output) break;
    }
    if (!chosen_adapter || !chosen_output) return result;

    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
    if (FAILED(D3D11CreateDevice(chosen_adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                 levels, static_cast<UINT>(std::size(levels)), D3D11_SDK_VERSION,
                                 device.GetAddressOf(), nullptr, context.GetAddressOf()))) {
        return result;
    }

    ComPtr<IDXGIOutputDuplication> duplication;
    ComPtr<IDXGIOutput5> output5;
    if (SUCCEEDED(chosen_output.As(&output5))) {
        const DXGI_FORMAT formats[] = {
            DXGI_FORMAT_B8G8R8A8_UNORM,
            DXGI_FORMAT_R8G8B8A8_UNORM,
            DXGI_FORMAT_R16G16B16A16_FLOAT,
            DXGI_FORMAT_R10G10B10A2_UNORM,
        };
        output5->DuplicateOutput1(device.Get(), 0, static_cast<UINT>(std::size(formats)), formats, duplication.GetAddressOf());
    }
    if (!duplication) {
        ComPtr<IDXGIOutput1> output1;
        if (FAILED(chosen_output.As(&output1)) || FAILED(output1->DuplicateOutput(device.Get(), duplication.GetAddressOf()))) {
            return result;
        }
    }

    ComPtr<IDXGIResource> frame_resource;
    DXGI_OUTDUPL_FRAME_INFO info{};
    bool acquired = false;
    for (int attempt = 0; attempt < 4; ++attempt) {
        const HRESULT hr = duplication->AcquireNextFrame(100, &info, frame_resource.GetAddressOf());
        if (hr == DXGI_ERROR_WAIT_TIMEOUT) continue;
        if (FAILED(hr)) return result;
        acquired = true;
        if (info.LastPresentTime.QuadPart != 0 || attempt == 3) break;
        frame_resource.Reset();
        duplication->ReleaseFrame();
        acquired = false;
    }
    if (!acquired || !frame_resource) return result;

    struct FrameGuard {
        IDXGIOutputDuplication* dup;
        ~FrameGuard() { if (dup) dup->ReleaseFrame(); }
    } guard{duplication.Get()};

    ComPtr<ID3D11Texture2D> gpu_tex;
    if (FAILED(frame_resource.As(&gpu_tex))) return result;

    D3D11_TEXTURE2D_DESC desc{};
    gpu_tex->GetDesc(&desc);
    D3D11_TEXTURE2D_DESC staging_desc = desc;
    staging_desc.Usage = D3D11_USAGE_STAGING;
    staging_desc.BindFlags = 0;
    staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    staging_desc.MiscFlags = 0;

    ComPtr<ID3D11Texture2D> staging;
    if (FAILED(device->CreateTexture2D(&staging_desc, nullptr, staging.GetAddressOf()))) return result;
    context->CopyResource(staging.Get(), gpu_tex.Get());

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return result;

    const int ox = std::clamp(static_cast<int>(capture_rect.left - monitor_rect.left), 0, static_cast<int>(desc.Width));
    const int oy = std::clamp(static_cast<int>(capture_rect.top - monitor_rect.top), 0, static_cast<int>(desc.Height));
    const int w = std::clamp(static_cast<int>(capture_rect.right - capture_rect.left), 1, static_cast<int>(desc.Width) - ox);
    const int h = std::clamp(static_cast<int>(capture_rect.bottom - capture_rect.top), 1, static_cast<int>(desc.Height) - oy);

    result.image.width = static_cast<uint32_t>(w);
    result.image.height = static_cast<uint32_t>(h);
    result.image.pixels.resize(static_cast<size_t>(w) * static_cast<size_t>(h) * 4);

    const auto* src_base = static_cast<const uint8_t*>(mapped.pData);
    for (int y = 0; y < h; ++y) {
        const auto* src_row = src_base + static_cast<size_t>(oy + y) * mapped.RowPitch;
        auto* dst_row = result.image.pixels.data() + static_cast<size_t>(y) * static_cast<size_t>(w) * 4;
        if (desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM || desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB) {
            const auto* s = src_row + static_cast<size_t>(ox) * 4;
            std::memcpy(dst_row, s, static_cast<size_t>(w) * 4);
            for (int x = 0; x < w; ++x) dst_row[x * 4 + 3] = 255;
        } else if (desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM || desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB) {
            const auto* s = src_row + static_cast<size_t>(ox) * 4;
            for (int x = 0; x < w; ++x) {
                dst_row[x * 4 + 0] = s[x * 4 + 2];
                dst_row[x * 4 + 1] = s[x * 4 + 1];
                dst_row[x * 4 + 2] = s[x * 4 + 0];
                dst_row[x * 4 + 3] = 255;
            }
        } else if (desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT) {
            const auto* s = reinterpret_cast<const uint16_t*>(src_row) + static_cast<size_t>(ox) * 4;
            for (int x = 0; x < w; ++x) {
                const float r = halfToFloat(s[x * 4 + 0]);
                const float g = halfToFloat(s[x * 4 + 1]);
                const float b = halfToFloat(s[x * 4 + 2]);
                dst_row[x * 4 + 0] = linearToSrgbByte(b);
                dst_row[x * 4 + 1] = linearToSrgbByte(g);
                dst_row[x * 4 + 2] = linearToSrgbByte(r);
                dst_row[x * 4 + 3] = 255;
            }
        } else if (desc.Format == DXGI_FORMAT_R10G10B10A2_UNORM) {
            const auto* s = reinterpret_cast<const uint32_t*>(src_row) + static_cast<size_t>(ox);
            for (int x = 0; x < w; ++x) {
                const uint32_t px = s[x];
                const uint8_t r = static_cast<uint8_t>(((px) & 0x3FFu) >> 2);
                const uint8_t g = static_cast<uint8_t>(((px >> 10) & 0x3FFu) >> 2);
                const uint8_t b = static_cast<uint8_t>(((px >> 20) & 0x3FFu) >> 2);
                dst_row[x * 4 + 0] = b;
                dst_row[x * 4 + 1] = g;
                dst_row[x * 4 + 2] = r;
                dst_row[x * 4 + 3] = 255;
            }
        } else {
            context->Unmap(staging.Get(), 0);
            result.image = {};
            return result;
        }
    }
    context->Unmap(staging.Get(), 0);
    result.ok = true;
    return result;
}

Result captureGdi(const RECT& rect) {
    Result result;
    const int w = static_cast<int>(rect.right - rect.left);
    const int h = static_cast<int>(rect.bottom - rect.top);
    if (w <= 0 || h <= 0) return result;

    HDC screen_dc = GetDC(nullptr);
    if (!screen_dc) return result;
    HDC mem_dc = CreateCompatibleDC(screen_dc);
    if (!mem_dc) { ReleaseDC(nullptr, screen_dc); return result; }

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h; // Top-down BGRA.
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(screen_dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (dib && bits) {
        HGDIOBJ old = SelectObject(mem_dc, dib);
        if (BitBlt(mem_dc, 0, 0, w, h, screen_dc, rect.left, rect.top, SRCCOPY | CAPTUREBLT)) {
            result.image.width = static_cast<uint32_t>(w);
            result.image.height = static_cast<uint32_t>(h);
            const size_t total = static_cast<size_t>(w) * static_cast<size_t>(h) * 4;
            result.image.pixels.resize(total);
            std::memcpy(result.image.pixels.data(), bits, total);
            for (size_t i = 3; i < total; i += 4) result.image.pixels[i] = 255;
            result.ok = true;
        }
        SelectObject(mem_dc, old);
        DeleteObject(dib);
    }
    DeleteDC(mem_dc);
    ReleaseDC(nullptr, screen_dc);
    return result;
}

} // namespace

Result capture(const Request& request) {
    HMONITOR monitor = request.target_window && IsWindow(request.target_window)
                           ? MonitorFromWindow(request.target_window, MONITOR_DEFAULTTONEAREST)
                           : MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{sizeof(mi)};
    if (!GetMonitorInfoW(monitor, &mi)) {
        Result r;
        r.error = L"No display available.";
        return r;
    }
    const RECT rect = windowCaptureRect(request.target_window, mi.rcMonitor, request.crop_to_window);
    if (auto dxgi = captureDxgi(monitor, mi.rcMonitor, rect); dxgi.ok) return dxgi;
    if (auto gdi = captureGdi(rect); gdi.ok) return gdi;
    Result fail;
    fail.error = L"Could not capture the screen.";
    return fail;
}

LinuxSession linuxSession() { return LinuxSession::unknown; }

} // namespace screen_capture
