#pragma once
// Private to web_window.cpp and web_window_paint.cpp: the window's own state, its toolbar's geometry and its drawing.
#include "web_window.hpp"
#include "onscreen_keyboard.hpp"

#include <Windows.h>
#include <ole2.h>
#include <WebView2.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl.h>

#include <algorithm>

namespace web_window {
constexpr wchar_t start_page[] = L"https://launchme.invalid/start";
constexpr float bar_height = 64, hints_height = 38;
constexpr uint64_t hold_ms = 600; // Esc held this long hides Discord; a short one is Discord's.
enum class Button { back, forward, reload, home, address, star, outside, leave, count };
struct Look { uint32_t ground, card, line, ink, soft; };
constexpr Look dark_look{0x111318, 0x1f232b, 0x31363f, 0xf2f3f5, 0xa6aebb}, light_look{0xf4f4f5, 0xffffff, 0xd9dade, 0x17181b, 0x5b616b};
}

struct WebWindow::State : std::enable_shared_from_this<WebWindow::State> {
    using Button = web_window::Button;
    HWND window = nullptr, field = nullptr; // field: the address, a native edit.
    Options options;
    Status status = Status::closed;
    std::filesystem::path profile;
    std::wstring url, title, message;
    Microsoft::WRL::ComPtr<ICoreWebView2Environment> environment;
    Microsoft::WRL::ComPtr<ICoreWebView2Controller> controller;
    Microsoft::WRL::ComPtr<ICoreWebView2> web;
    uint64_t generation = 0;
    bool loading = true, can_back = false, can_forward = false, whole = false; // whole: a film over all of it.
    bool leaving = false, by_pad = false, mouse_down = false, typing_address = false;
    unsigned sample_ms = 0;
    uint64_t held_at = 0;    // Since when Esc is held.
    int hover = -1;
    osk::State keys;
    WORD buttons = 0;
    uint64_t pad_at = 0, repeat_at = 0;
    float pointer_x = 0, pointer_y = 0, wheel = 0, wheel_x = 0;
    Microsoft::WRL::ComPtr<ID2D1Factory> factory;
    Microsoft::WRL::ComPtr<IDWriteFactory> writing;
    Microsoft::WRL::ComPtr<ID2D1DCRenderTarget> target;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> solid;
    Microsoft::WRL::ComPtr<ID2D1Geometry> mark; // Discord's.
    Microsoft::WRL::ComPtr<IDWriteTextFormat> words, strong, small_words, key_words, icons;
    HFONT field_font = nullptr;
    HBRUSH field_ground = nullptr;
#ifdef LAUNCHME_UI_TEST
    std::wstring fixture;
#endif

    ~State() { if (field_font) DeleteObject(field_font); if (field_ground) DeleteObject(field_ground); }
    bool discord() const { return options.kind == Kind::discord; }
    const web_window::Look& look() const { return options.light ? web_window::light_look : web_window::dark_look; }
    RECT client() const { RECT r{}; if (window) GetClientRect(window, &r); return r; }
    // Launchme's own measure: 900 units from top to bottom, whatever the screen; in a window the system's.
    float scale() const { return framed() ? static_cast<float>(GetDpiForWindow(window)) / 96.0f : std::max(0.75f, static_cast<float>(client().bottom) / 900.0f); }
    bool framed() const { return options.placement != Placement::whole; } // At the system's scale: looked at from a desk.
    bool docked() const { return options.placement == Placement::docked; }
    float barRoom() const { return whole || docked() ? 0.0f : web_window::bar_height; }
    float width() const { return static_cast<float>(client().right) / scale(); }
    float height() const { return static_cast<float>(client().bottom) / scale(); }
    osk::Layout keysLayout() const { return {width(), height() + 54}; } // On the window's lower edge.
    float bottomRoom() const { return whole ? 0.0f : keys.open ? keysLayout().panelHeight() + 24 : by_pad ? web_window::hints_height : 0.0f; }
    void repaint() { if (window) InvalidateRect(window, nullptr, FALSE); }

    bool offered(Button button) const { return discord() ? button == Button::reload || button == Button::leave : button != Button::count; }
    D2D1_RECT_F place(Button button) const;
    int hit(int px, int py) const;

    void resize();
    void fail(Status value, std::wstring text);
    void release();
    void navigate(const std::wstring& destination);
    void initialize();
    void configure();
    void respond(ICoreWebView2WebResourceRequestedEventArgs* args, const std::wstring& html);
    void history();
    void sampleEvery(unsigned ms);
    void sample();
    void script(const std::wstring& text, std::function<void(std::string)> done = {});
    void protocol(const wchar_t* method, const std::wstring& parameters);
    void pageKey(int code, const wchar_t* name, const wchar_t* text = nullptr);
    void type(wchar_t character);
    void erase();
    void caret(int by);
    void enter();
    void keyboard(bool open);
    void press(const osk::Key& key);
    void address(bool open);
    void go();
    void leave();
    void act(Button button);
    bool shortcut(UINT key);
    float held() const { return held_at ? std::min(1.0f, static_cast<float>(GetTickCount64() - held_at) / static_cast<float>(web_window::hold_ms)) : 0.0f; }
    void holdEscape(bool down);
    void mouse(DWORD flags, DWORD data = 0);
    void movePointer();
    void releaseMouse();
    void pad(const PadReading& reading, uint64_t now);
    void askField();
    void cover(HWND beside);
    void show(HWND beside);
    void place(Placement placement, HWND owner);
    void hide();
    static LRESULT CALLBACK fieldProc(HWND field, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data);
    static LRESULT CALLBACK proc(HWND window, UINT message, WPARAM wp, LPARAM lp);

    // web_window_paint.cpp
    Microsoft::WRL::ComPtr<IDWriteTextFormat> format(const wchar_t* family, float size, DWRITE_FONT_WEIGHT weight, DWRITE_TEXT_ALIGNMENT alignment);
    bool prepare();
    void fill(D2D1_RECT_F r, float radius, D2D1_COLOR_F ink);
    void frame(D2D1_RECT_F r, float radius, D2D1_COLOR_F ink, float line);
    void text(const std::wstring& value, D2D1_RECT_F r, IDWriteTextFormat* font, D2D1_COLOR_F ink);
    float advance(const std::wstring& value, IDWriteTextFormat* font);
    void drawBar();
    void drawKeys();
    void draw();
    void paint();
};
