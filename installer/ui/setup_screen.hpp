#pragma once
// What launchme's Windows installer shows: one dark window where the logo draws itself, one button, the few options,
// and the logo's arch filling up as the installation goes. Only the state and its drawing (Direct2D, DirectWrite), so
// the interface tests draw it on every system; the window itself is setup_ui.cpp.
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <array>
#include <string>

namespace setup_ui {
// Texts, handed over by installer/launchme.iss in the player's language: these numbers are its SetupUiText calls.
enum Text { tagline, install, options, fewer_options, folder, change, desktop, desktop_about, steam, steam_about, everyone, everyone_about,
            copying, finishing, done, done_about, start, text_count };
enum class Item { none, close, install, options, folder, desktop, steam, everyone, start };
enum class Page { welcome, installing, done };

struct State {
    std::array<std::wstring, text_count> texts;
    std::wstring path, error;
    Page page = Page::welcome;
    bool with_desktop = false, with_steam = true, for_everyone = false;
    bool offers_steam = true;   // Steam is here.
    bool update = false;        // Over an installed copy: its folder and whose it is stay as they are.
    bool open = false;          // Opcje.
    Item hover = Item::none, pressed = Item::none, focus = Item::none; // focus: shown only once a key was used.
    float share = 0;            // 0…1, as the installation tells.
    bool finishing = false;
};

struct Rect {
    float left = 0, top = 0, right = 0, bottom = 0;
    bool contains(float x, float y) const { return x >= left && x < right && y >= top && y < bottom; }
};
inline constexpr float width = 880, height = 580;
std::array<Item, 4> rows(const State& state); // Opcje's rows from the top; none at the end.
Rect place(const State& state, Item item);    // Where it stands once settled; empty: not on this page.
Item hit(const State& state, float x, float y);
Item next(const State& state, Item from, int step); // Tab and the arrows.

class Screen {
public:
    bool initialize(ID2D1Factory* factory, IDWriteFactory* write);
    // One frame, `seconds` after the last; the target is width × height units under its transform. True: more to come.
    bool draw(ID2D1RenderTarget* target, const State& state, float seconds);
    void dropTarget() { brush_.Reset(); } // The device went away.
    void settle(const State& state);      // At the end of every movement.
    bool filled() const { return share_ >= 0.999f; } // The arch is whole.
private:
    using Format = Microsoft::WRL::ComPtr<IDWriteTextFormat>;
    void fill(const Rect& r, float radius, D2D1_COLOR_F color);
    void ring(const Rect& r, float radius);
    void text(const std::wstring& value, IDWriteTextFormat* format, const Rect& r, D2D1_COLOR_F color);
    void arch(float share, bool light, float glow);
    void glow(D2D1_POINT_2F at, float radius, float strength);
    void button(const State& state, Item item, const std::wstring& label, float drop, float alpha);
    void row(const State& state, Item item, float drop, float alpha);
    float hovered(const State& state, Item item);

    Microsoft::WRL::ComPtr<ID2D1Factory> factory_;
    Microsoft::WRL::ComPtr<IDWriteFactory> write_;
    Microsoft::WRL::ComPtr<ID2D1Geometry> logo_, mark_;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush_;
    ID2D1RenderTarget* target_ = nullptr;
    Format title_, strong_, body_, small_, button_, ended_;
    float clock_ = 0, step_ = 0;
    float open_ = 0, installing_ = 0, done_ = 0, share_ = 0;
    std::array<float, 9> hover_{};
    std::array<float, 9> on_{-1, -1, -1, -1, -1, -1, -1, -1, -1};
    bool moving_ = false;
};
}
