// Click-through Direct2D overlay window for translated game text (SDK 6).
#include "translation_overlay_window.hpp"

#include <algorithm>
#include <cmath>

#ifdef _WIN32
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
#endif

namespace translator_overlay {

Window::~Window() {
#ifdef _WIN32
    if (hwnd_) DestroyWindow(hwnd_);
    hwnd_ = nullptr;
#endif
}

bool Window::ensureWindow() {
#ifdef _WIN32
    if (hwnd_) return true;
    static const wchar_t* cls_name = L"LaunchmeTranslationOverlay";
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = cls_name;
    RegisterClassExW(&wc);
    hwnd_ = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
        cls_name, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, wc.hInstance, nullptr);
    return hwnd_ != nullptr;
#else
    return false;
#endif
}

bool Window::paint(int width, int height, const std::vector<Box>& boxes, const std::wstring& status) {
#ifdef _WIN32
    if (width <= 0 || height <= 0 || !surface_.resize(width, height)) return false;
    ComPtr<ID2D1Factory> factory;
    ComPtr<IDWriteFactory> dwrite;
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf())) ||
        FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(dwrite.GetAddressOf()))))
        return false;
    const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    ComPtr<ID2D1DCRenderTarget> rt;
    if (FAILED(factory->CreateDCRenderTarget(&props, rt.GetAddressOf()))) return false;
    const RECT rc{0, 0, width, height};
    if (FAILED(rt->BindDC(surface_.dc(), &rc))) return false;
    ComPtr<ID2D1SolidColorBrush> fill_brush, stroke_brush, text_brush;
    if (FAILED(rt->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 0.84f), fill_brush.GetAddressOf())) ||
        FAILED(rt->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 0.25f), stroke_brush.GetAddressOf())) ||
        FAILED(rt->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 0.98f), text_brush.GetAddressOf())))
        return false;

    const float W = static_cast<float>(width), H = static_cast<float>(height);
    const bool subtitle_mode = !boxes.empty() && boxes.front().style == Style::subtitle;

    rt->BeginDraw();
    rt->Clear(D2D1::ColorF(0, 0, 0, 0));

    if (subtitle_mode) {
        std::wstring joined;
        for (const auto& b : boxes) {
            if (b.text.empty()) continue;
            if (!joined.empty()) joined += L"\n";
            joined += b.text;
        }
        if (!joined.empty()) {
            const float font_px = std::clamp(H * 0.026f, 18.0f, 34.0f);
            ComPtr<IDWriteTextFormat> fmt;
            if (SUCCEEDED(dwrite->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, font_px, L"", fmt.GetAddressOf()))) {
                fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
                const float max_w = std::min(W * 0.78f, 1180.0f);
                ComPtr<IDWriteTextLayout> layout;
                if (SUCCEEDED(dwrite->CreateTextLayout(joined.c_str(), static_cast<UINT32>(joined.size()),
                    fmt.Get(), max_w - 36.0f, H * 0.30f, layout.GetAddressOf()))) {
                    DWRITE_TEXT_METRICS m{};
                    layout->GetMetrics(&m);
                    const float bw = std::min(max_w, std::max(260.0f, m.width + 44.0f));
                    const float bh = std::min(H * 0.32f, std::max(44.0f, m.height + 24.0f));
                    const auto rect = D2D1::RectF((W - bw) * 0.5f, H - bh - std::max(32.0f, H * 0.05f),
                                                  (W + bw) * 0.5f, H - std::max(32.0f, H * 0.05f));
                    fill_brush->SetColor(D2D1::ColorF(0.04f, 0.05f, 0.07f, 0.88f));
                    stroke_brush->SetColor(D2D1::ColorF(1, 1, 1, 0.22f));
                    rt->FillRoundedRectangle(D2D1::RoundedRect(rect, 14.0f, 14.0f), fill_brush.Get());
                    rt->DrawRoundedRectangle(D2D1::RoundedRect(rect, 14.0f, 14.0f), stroke_brush.Get(), 1.2f);
                    text_brush->SetColor(D2D1::ColorF(1, 1, 1, 0.98f));
                    rt->DrawTextW(joined.c_str(), static_cast<UINT32>(joined.size()), fmt.Get(),
                                  D2D1::RectF(rect.left + 18, rect.top + 8, rect.right - 18, rect.bottom - 8), text_brush.Get());
                }
            }
        }
    } else {
        for (const auto& b : boxes) {
            if (b.text.empty()) continue;
            const float pad_x = 10.0f, pad_y = 6.0f;
            const float x0 = std::clamp(b.x * W - pad_x, 6.0f, std::max(6.0f, W - 80.0f));
            const float y0 = std::clamp(b.y * H - pad_y, 6.0f, std::max(6.0f, H - 36.0f));
            const float bw = std::clamp(b.w * W + 2 * pad_x, 120.0f, W - x0 - 6.0f);
            const float bh = std::clamp(b.h * H + 2 * pad_y, 28.0f, H - y0 - 6.0f);
            const float font_px = std::clamp(bh * 0.48f, 14.0f, 28.0f);
            ComPtr<IDWriteTextFormat> fmt;
            if (FAILED(dwrite->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, font_px, L"", fmt.GetAddressOf()))) continue;
            fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
            fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            ComPtr<IDWriteTextLayout> layout;
            float draw_h = bh;
            if (SUCCEEDED(dwrite->CreateTextLayout(b.text.c_str(), static_cast<UINT32>(b.text.size()),
                fmt.Get(), std::max(60.0f, bw - 16.0f), H * 0.35f, layout.GetAddressOf()))) {
                DWRITE_TEXT_METRICS m{};
                layout->GetMetrics(&m);
                draw_h = std::min(H - y0 - 6.0f, std::max(bh, m.height + 14.0f));
            }
            const auto rect = D2D1::RectF(x0, y0, x0 + bw, y0 + draw_h);
            if (b.style == Style::high_contrast) {
                fill_brush->SetColor(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.96f));
                stroke_brush->SetColor(D2D1::ColorF(1.0f, 0.86f, 0.25f, 0.95f));
                text_brush->SetColor(D2D1::ColorF(1.0f, 0.96f, 0.72f, 1.0f));
            } else {
                fill_brush->SetColor(D2D1::ColorF(0.05f, 0.06f, 0.09f, 0.86f));
                stroke_brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.20f));
                text_brush->SetColor(D2D1::ColorF(0.97f, 0.98f, 1.0f, 0.98f));
            }
            rt->FillRoundedRectangle(D2D1::RoundedRect(rect, 9.0f, 9.0f), fill_brush.Get());
            rt->DrawRoundedRectangle(D2D1::RoundedRect(rect, 9.0f, 9.0f), stroke_brush.Get(), 1.2f);
            rt->DrawTextW(b.text.c_str(), static_cast<UINT32>(b.text.size()), fmt.Get(),
                          D2D1::RectF(rect.left + 8, rect.top + 4, rect.right - 8, rect.bottom - 4), text_brush.Get());
        }
    }

    if (!status.empty()) {
        ComPtr<IDWriteTextFormat> fmt;
        if (SUCCEEDED(dwrite->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
            DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 14.0f, L"", fmt.GetAddressOf()))) {
            fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            const auto badge = D2D1::RectF(18.0f, 18.0f, std::min(W - 18.0f, 380.0f), 48.0f);
            fill_brush->SetColor(D2D1::ColorF(0.05f, 0.07f, 0.10f, 0.84f));
            stroke_brush->SetColor(D2D1::ColorF(0.45f, 0.72f, 1.0f, 0.55f));
            text_brush->SetColor(D2D1::ColorF(0.92f, 0.96f, 1.0f, 0.96f));
            rt->FillRoundedRectangle(D2D1::RoundedRect(badge, 12.0f, 12.0f), fill_brush.Get());
            rt->DrawRoundedRectangle(D2D1::RoundedRect(badge, 12.0f, 12.0f), stroke_brush.Get(), 1.0f);
            rt->DrawTextW(status.c_str(), static_cast<UINT32>(status.size()), fmt.Get(),
                          D2D1::RectF(badge.left + 12, badge.top + 2, badge.right - 12, badge.bottom - 2), text_brush.Get());
        }
    }

    if (FAILED(rt->EndDraw())) return false;
    return surface_.present(hwnd_);
#else
    (void)width; (void)height; (void)boxes; (void)status;
    return false;
#endif
}

bool Window::show(const RECT& rect, const std::vector<Box>& boxes, const std::wstring& status) {
#ifdef _WIN32
    const int width = rect.right - rect.left;
    const int height = rect.bottom - rect.top;
    if (width <= 0 || height <= 0 || (boxes.empty() && status.empty())) { hide(); return false; }
    if (!ensureWindow()) return false;
    SetWindowPos(hwnd_, HWND_TOPMOST, rect.left, rect.top, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    const bool ok = paint(width, height, boxes, status);
    visible_ = ok;
    return ok;
#else
    (void)rect; (void)boxes; (void)status;
    return false;
#endif
}

void Window::hide() {
#ifdef _WIN32
    if (hwnd_ && visible_) ShowWindow(hwnd_, SW_HIDE);
#endif
    visible_ = false;
}

} // namespace translator_overlay
