#pragma once
// Native click-through transparent Direct2D overlay window for SDK 6 screen translation plugins.
// Positioned over the running game window without stealing focus or mouse clicks.
#include "../platform/layered_surface.hpp"

#include <string>
#include <vector>

namespace translator_overlay {

enum class Style { dark_pill, subtitle, high_contrast };

struct Box {
    float x = 0, y = 0, w = 0, h = 0; // Normalized [0..1] in the game window
    std::wstring text;
    std::wstring original;
    Style style = Style::dark_pill;
};

class Window {
public:
    ~Window();
    Window() = default;
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    // Shows (or updates) translated labels over `rect` in screen coordinates.
    bool show(const RECT& rect, const std::vector<Box>& boxes, const std::wstring& status = {});
    void hide();
    bool visible() const { return visible_; }
    HWND handle() const { return hwnd_; }
private:
    bool ensureWindow();
    bool paint(int width, int height, const std::vector<Box>& boxes, const std::wstring& status);
    HWND hwnd_ = nullptr;
    bool visible_ = false;
    LayeredSurface surface_;
};

} // namespace translator_overlay
