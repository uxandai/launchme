#pragma once
#include "renderer.hpp"
#include <functional>

class OverlayWindow {
public:
    using Dispatch = std::function<LRESULT(HWND, UINT, WPARAM, LPARAM)>;
    using Activate = std::function<BOOL(HWND)>;
    ~OverlayWindow();
    bool create(bool passive, Dispatch dispatch, bool composed = true); // composed: on the graphics card, where Windows can.
    bool composed() const { return composed_; }
    bool show(const RECT& rect, bool activate, const Activate& focus = SetForegroundWindow);
    void hide();
    // The game under it keeps the focus (it would minimize itself without): shown, and clicked, without taking it.
    void keepsFocus(bool elsewhere) { quiet_ = elsewhere; }
    bool quiet() const { return quiet_; }
    HWND handle() const { return window_; }
    Renderer& renderer() { return renderer_; }
    void invalidate() { if (window_) InvalidateRect(window_, nullptr, FALSE); }
    void appearance(const AppSettings& settings);
private:
    static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
    HWND window_ = nullptr;
    bool passive_ = false, quiet_ = false, composed_ = false;
    Dispatch dispatch_;
    Renderer renderer_;
};
