// The browser's and Discord's own frame: the toolbar, the pad's keyboard and the hints under the page.
#include "web_window.hpp"
#ifdef _WIN32
#include "web_window_state.hpp"
#include "brand_icons.hpp"
#include "../library/app_marks.hpp"
#include "../i18n/i18n.hpp"

#include <cmath>
#ifdef LAUNCHME_UI_TEST
#include <wincodec.h>
#endif

using Microsoft::WRL::ComPtr;
using namespace web_window;

namespace {
D2D1_COLOR_F rgb(uint32_t value, float alpha = 1) { return D2D1::ColorF(value, alpha); }
}

D2D1_RECT_F WebWindow::State::place(Button button) const {
    const float w = width(), y = 10, side = 44, gap = 8, wide = !discord() ? side : by_pad ? 140.0f : 256.0f; // With what hides it.
    if (button == Button::leave) return {w - 16 - wide, y, w - 16, y + side};
    if (discord()) return {w - 16 - wide - gap - side, y, w - 16 - wide - gap, y + side}; // Reload.
    if (button <= Button::home) { const float x = 16 + static_cast<float>(button) * (side + gap); return {x, y, x + side, y + side}; }
    const float left = 16 + 4 * (side + gap), right = w - 16 - 3 * side - 2 * gap;
    if (button == Button::address) return {left, y, right - gap, y + side};
    const float x = button == Button::star ? right : right + side + gap;
    return {x, y, x + side, y + side};
}

int WebWindow::State::hit(int px, int py) const {
    const float x = static_cast<float>(px) / scale(), y = static_cast<float>(py) / scale();
    if (barRoom() <= 0) return -1;
    for (int i = 0; i < static_cast<int>(Button::count); ++i) {
        if (!offered(static_cast<Button>(i))) continue;
        const auto r = place(static_cast<Button>(i));
        if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) return i;
    }
    return -1;
}

ComPtr<IDWriteTextFormat> WebWindow::State::format(const wchar_t* family, float size, DWRITE_FONT_WEIGHT weight, DWRITE_TEXT_ALIGNMENT alignment) {
    ComPtr<IDWriteTextFormat> made;
    if (FAILED(writing->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"", made.GetAddressOf()))) return {};
    made->SetTextAlignment(alignment);
    made->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    made->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
    ComPtr<IDWriteInlineObject> dots;
    if (SUCCEEDED(writing->CreateEllipsisTrimmingSign(made.Get(), dots.GetAddressOf()))) made->SetTrimming(&trimming, dots.Get());
    return made;
}

bool WebWindow::State::prepare() {
    if (!factory && FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf()))) return false;
    if (!writing) {
        if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(writing.GetAddressOf())))) return false;
        ComPtr<IDWriteFontCollection> fonts;
        UINT32 index = 0;
        BOOL fluent = FALSE;
        if (SUCCEEDED(writing->GetSystemFontCollection(fonts.GetAddressOf()))) fonts->FindFamilyName(L"Segoe Fluent Icons", &index, &fluent);
        words = format(L"Segoe UI", 17, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING);
        strong = format(L"Segoe UI", 18, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
        small_words = format(L"Segoe UI", 14, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING);
        key_words = format(L"Segoe UI", 14, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
        icons = format(fluent ? L"Segoe Fluent Icons" : L"Segoe MDL2 Assets", 18, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    if (!words || !strong || !small_words || !key_words || !icons) return false;
    if (!target) {
        const auto properties = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), 96, 96);
        if (FAILED(factory->CreateDCRenderTarget(&properties, target.GetAddressOf())) || FAILED(target->CreateSolidColorBrush(rgb(0), solid.ReleaseAndGetAddressOf()))) return false;
    }
    return true;
}

void WebWindow::State::fill(D2D1_RECT_F r, float radius, D2D1_COLOR_F ink) { solid->SetColor(ink); target->FillRoundedRectangle(D2D1::RoundedRect(r, radius, radius), solid.Get()); }
void WebWindow::State::frame(D2D1_RECT_F r, float radius, D2D1_COLOR_F ink, float line) { solid->SetColor(ink); target->DrawRoundedRectangle(D2D1::RoundedRect(r, radius, radius), solid.Get(), line); }
void WebWindow::State::text(const std::wstring& value, D2D1_RECT_F r, IDWriteTextFormat* font, D2D1_COLOR_F ink) {
    solid->SetColor(ink);
    target->DrawText(value.c_str(), static_cast<UINT32>(value.size()), font, r, solid.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
}
float WebWindow::State::advance(const std::wstring& value, IDWriteTextFormat* font) {
    ComPtr<IDWriteTextLayout> layout;
    DWRITE_TEXT_METRICS metrics{};
    if (FAILED(writing->CreateTextLayout(value.c_str(), static_cast<UINT32>(value.size()), font, 2000, 100, layout.GetAddressOf()))) return 0;
    layout->GetMetrics(&metrics);
    return std::ceil(metrics.widthIncludingTrailingWhitespace);
}

void WebWindow::State::drawBar() {
    const auto& c = look();
    const auto accent = rgb(options.accent);
    if (discord()) {
        const bool more = loading || !message.empty();
        const float right = place(Button::reload).left - 16;
        fill({16, 14, 52, 50}, 11, rgb(0x5865f2));
        if (const auto* known = app_marks::find("discord"); !mark && known) brand_icons::build(factory.Get(), {"app:discord", known->path}, mark.ReleaseAndGetAddressOf());
        if (mark) { // 24 units, in the middle of the square.
            constexpr float size = 23;
            D2D1_MATRIX_3X2_F base; target->GetTransform(&base);
            target->SetTransform(D2D1::Matrix3x2F::Scale(size / 24, size / 24) * D2D1::Matrix3x2F::Translation(34 - size / 2, 32 - size / 2) * *D2D1::Matrix3x2F::ReinterpretBaseType(&base));
            solid->SetColor(rgb(0xffffff));
            target->FillGeometry(mark.Get(), solid.Get());
            target->SetTransform(base);
        }
        text(L"Discord", {66, more ? 8.0f : 10.0f, right, more ? 34.0f : 54.0f}, words.Get(), rgb(c.ink));
        if (more) text(message.empty() ? std::wstring(tr(L"Wczytywanie…")) : message, {66, 33, right, 56}, small_words.Get(), rgb(c.soft));
    }
    const bool started = url.starts_with(start_page), kept = !discord() && !started && options.kept && options.kept(url);
    for (int i = 0; i < static_cast<int>(Button::count); ++i) {
        const auto button = static_cast<Button>(i);
        if (!offered(button)) continue;
        const auto r = place(button);
        const bool lit = hover == i;
        const bool able = button == Button::back ? can_back : button == Button::forward ? can_forward : button == Button::star || button == Button::outside ? !started : true;
        if (button == Button::address) {
            fill(r, 22, rgb(c.card));
            frame(r, 22, typing_address ? accent : rgb(lit ? c.soft : c.line), typing_address ? 2.0f : 1.0f);
            if (typing_address) continue;
            const auto inside = D2D1::RectF(r.left + 20, r.top, r.right - 16, r.bottom);
            if (!message.empty()) text(message, inside, words.Get(), rgb(c.ink));
            else if (started || url.empty()) text(tr(L"Adres albo szukane słowa"), inside, words.Get(), rgb(c.soft));
            else {
                const auto site = web_address::site(url);
                const float taken = std::min(advance(site, words.Get()) + 14, (inside.right - inside.left) * 0.6f);
                text(site, {inside.left, inside.top, inside.left + taken, inside.bottom}, words.Get(), rgb(c.ink));
                text(loading ? std::wstring(tr(L"Wczytywanie…")) : title, {inside.left + taken, inside.top, inside.right, inside.bottom}, words.Get(), rgb(c.soft));
            }
            continue;
        }
        fill(r, 22, rgb(lit && able ? c.line : c.card));
        if (button == Button::leave && discord()) { // The key that does it, then the word; held Esc fills it.
            if (const float part = held(); part > 0) {
                target->PushAxisAlignedClip({r.left, r.top, r.left + (r.right - r.left) * part, r.bottom}, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                fill(r, 22, rgb(options.accent, 0.55f));
                target->PopAxisAlignedClip();
            }
            const D2D1_RECT_F cap{r.left + 9, r.top + 9, r.left + (by_pad ? 35.0f : 51.0f), r.bottom - 9};
            fill(cap, by_pad ? 13.0f : 7.0f, rgb(c.soft, 0.22f));
            frame(cap, by_pad ? 13.0f : 7.0f, rgb(c.soft, 0.55f), 1);
            text(by_pad ? L"B" : L"Esc", cap, key_words.Get(), rgb(c.ink));
            text(by_pad ? tr(L"Ukryj") : tr(L"Przytrzymaj: ukryj"), {cap.right + 4, r.top, r.right - 8, r.bottom}, strong.Get(), rgb(c.ink));
            continue;
        }
        const wchar_t* icon = button == Button::back ? L"\xE72B" : button == Button::forward ? L"\xE72A" : button == Button::reload ? L"\xE72C" : button == Button::home ? L"\xE80F" :
                              button == Button::star ? (kept ? L"\xE735" : L"\xE734") : button == Button::outside ? L"\xE8A7" : L"\xE711";
        text(icon, r, icons.Get(), button == Button::star && kept ? accent : rgb(able ? c.ink : c.soft, able ? 1.0f : 0.45f));
    }
    solid->SetColor(rgb(c.line));
    target->FillRectangle({0, bar_height - 1, width(), bar_height}, solid.Get());
}

void WebWindow::State::drawKeys() {
    const auto& c = look();
    const auto layout = keysLayout();
    for (int row = 0; row < osk::rows; ++row) {
        const auto line = osk::row(keys, row);
        for (int i = 0; i < static_cast<int>(line.size()); ++i) {
            const auto& key = line[static_cast<size_t>(i)];
            const auto k = layout.key(keys, row, i);
            const D2D1_RECT_F r{k.left, k.top, k.right, k.bottom};
            const bool focused = by_pad && keys.row == row && keys.key == i;
            fill(r, 11, rgb(focused || (key.kind == osk::Kind::shift && keys.shift) ? c.line : c.card));
            std::wstring label;
            switch (key.kind) {
            case osk::Kind::character: label = std::wstring(1, osk::typed(keys, key.character)); break;
            case osk::Kind::shift: label = L"⇧"; break;
            case osk::Kind::backspace: label = L"⌫"; break;
            case osk::Kind::layer: label = keys.symbols ? L"abc" : L"?123"; break;
            case osk::Kind::space: label = tr(L"Spacja"); break;
            case osk::Kind::done: label = typing_address ? tr(L"Otwórz") : L"Enter"; break;
            }
            text(label, r, strong.Get(), rgb(c.ink));
            if (focused) frame({r.left - 3, r.top - 3, r.right + 3, r.bottom + 3}, 13, rgb(options.accent), 2.5f);
        }
    }
    const auto panel = layout.panel();
    if (by_pad) text(tr(L"A: wpisz    X: usuń    Y: spacja    Start: zatwierdź    B: schowaj"), {panel.left + 20, panel.top + 10, panel.right, panel.top + 50}, small_words.Get(), rgb(c.soft));
}

void WebWindow::State::draw() {
    const auto& c = look();
    target->BeginDraw();
    target->SetTransform(D2D1::Matrix3x2F::Scale(scale(), scale()));
    target->Clear(rgb(whole ? 0 : c.ground));
    if (!whole) {
        if (!docked()) drawBar();
        if (keys.open) drawKeys();
        else if (by_pad)
            text(discord() ? tr(L"Gałka: wskaźnik    A: kliknij    X: klawiatura    Y: mikrofon    B: ukryj, rozmowa trwa dalej")
                           : tr(L"Gałka: wskaźnik    A: kliknij    X: klawiatura    Y: adres    LB / RB: wstecz i dalej    Guide: zamknij"),
                 {24, height() - hints_height, width() - 24, height()}, small_words.Get(), rgb(c.soft));
        if (status != Status::ready) {
            const float middle = height() * 0.5f;
            text(status == Status::starting ? std::wstring(tr(L"Uruchamianie przeglądarki…")) : message, {40, middle - 40, width() - 40, middle + 40}, strong.Get(), rgb(c.ink));
        }
    }
    if (target->EndDraw() == D2DERR_RECREATE_TARGET) { target.Reset(); solid.Reset(); }
}

void WebWindow::State::paint() {
    PAINTSTRUCT ps{};
    const HDC dc = BeginPaint(window, &ps);
    const auto r = client();
    if (r.right > 0 && r.bottom > 0 && prepare() && SUCCEEDED(target->BindDC(dc, &r))) draw();
    EndPaint(window, &ps);
}

#ifdef LAUNCHME_UI_TEST
bool WebWindow::captureForTest(const std::filesystem::path& file) {
    if (!isOpen()) return false;
    auto& s = *state_;
    const auto r = s.client();
    ComPtr<IWICImagingFactory> wic;
    if (!s.prepare() || FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(wic.GetAddressOf())))) return false;
    const HDC screen = GetDC(nullptr), dc = CreateCompatibleDC(screen);
    const HBITMAP picture = CreateCompatibleBitmap(screen, r.right, r.bottom);
    const auto old = SelectObject(dc, picture);
    bool ok = SUCCEEDED(s.target->BindDC(dc, &r));
    if (ok) s.draw();
    SelectObject(dc, old);
    ComPtr<IWICBitmap> made;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> page;
    ok = ok && SUCCEEDED(wic->CreateBitmapFromHBITMAP(picture, nullptr, WICBitmapIgnoreAlpha, made.GetAddressOf())) && SUCCEEDED(wic->CreateStream(stream.GetAddressOf())) &&
         SUCCEEDED(stream->InitializeFromFilename(file.c_str(), GENERIC_WRITE)) && SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.GetAddressOf())) &&
         SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) && SUCCEEDED(encoder->CreateNewFrame(page.GetAddressOf(), nullptr)) && SUCCEEDED(page->Initialize(nullptr)) &&
         SUCCEEDED(page->WriteSource(made.Get(), nullptr)) && SUCCEEDED(page->Commit()) && SUCCEEDED(encoder->Commit());
    DeleteObject(picture);
    DeleteDC(dc);
    ReleaseDC(nullptr, screen);
    return ok;
}
#endif
#endif
