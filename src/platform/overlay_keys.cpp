#include "overlay_keys.hpp"

#ifdef _WIN32
#include <Windows.h>
#endif

namespace overlay_keyboard {
namespace {
// Shift, Ctrl, Alt, the Windows keys and the locks: always the system's, which keeps count of them.
bool modifier(uint16_t code) {
    return (code >= 0x10 && code <= 0x12) || code == 0x14 || code == 0x5B || code == 0x5C || code == 0x90 || code == 0x91 || (code >= 0xA0 && code <= 0xA5);
}
// Volume, media, browser keys and Print Screen work over anything.
bool everywhere(uint16_t code) { return code == 0x2C || (code >= 0xA6 && code <= 0xB7); }
}

bool Filter::take(const Key& key, bool open) {
    if (key.code >= ours_.size() || modifier(key.code)) return false;
    if (!key.down) {
        theirs_.reset(key.code);
        const bool ours = ours_.test(key.code);
        ours_.reset(key.code);
        return ours;
    }
    if (ours_.test(key.code)) return true; // Repeats.
    if (!open || theirs_.test(key.code) || everywhere(key.code)) return false;
    // Alt+Tab, Ctrl+Alt+Del's kin, Win+anything and the overlay's own shortcut go on; AltGr writes letters.
    if (key.windows || (!key.alt_gr && (key.alt || key.control))) return false;
    if (chord_.code == key.code && chord_.shift == key.shift && chord_.control == key.control) return false;
    ours_.set(key.code);
    return true;
}

#ifndef _WIN32
bool standsFor(void*, void*) { return false; }
std::unique_ptr<Capture> capture(void*, void*, Chord) { return {}; }
#else
bool standsFor(void* front, void* game) {
    using Real = HWND(WINAPI*)(HWND); // Undocumented; without it the class says as much, for the one game there is.
    static const auto real = reinterpret_cast<Real>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "HungWindowFromGhostWindow"));
    const HWND window = static_cast<HWND>(front);
    if (real) return window && real(window) == game;
    wchar_t kind[16]{};
    return window && GetClassNameW(window, kind, 16) && wcscmp(kind, L"Ghost") == 0;
}
namespace {
bool heldNow(int code) { return (GetAsyncKeyState(code) & 0x8000) != 0; }

class Hook final : public Capture {
public:
    Hook(HWND overlay, HWND game, Chord chord) : overlay_(overlay), game_(game), filter_(chord) {
        for (int code = 1; code < 256; ++code) if (heldNow(code)) filter_.held(static_cast<uint16_t>(code));
        current_ = this;
        hook_ = SetWindowsHookExW(WH_KEYBOARD_LL, proc, GetModuleHandleW(nullptr), 0);
    }
    ~Hook() override {
        if (hook_) UnhookWindowsHookEx(hook_);
        if (current_ == this) current_ = nullptr;
    }
    bool ready() const { return hook_ != nullptr; }
    void close() override { open_ = false; }
    bool idle() const override { return filter_.idle(); }
private:
    static LRESULT CALLBACK proc(int code, WPARAM message, LPARAM data) {
        if (code == HC_ACTION && current_ && current_->pressed(*reinterpret_cast<const KBDLLHOOKSTRUCT*>(data))) return 1;
        return CallNextHookEx(nullptr, code, message, data);
    }
    bool pressed(const KBDLLHOOKSTRUCT& event) {
        const bool alt_gr = heldNow(VK_RMENU);
        const Key key{static_cast<uint16_t>(event.vkCode), !(event.flags & LLKHF_UP), heldNow(VK_SHIFT), heldNow(VK_CONTROL), heldNow(VK_LMENU), alt_gr,
                      heldNow(VK_LWIN) || heldNow(VK_RWIN)};
        const HWND there = GetForegroundWindow();
        const bool front = there == game_ || !there || standsFor(there, game_), repeat = !filter_.idle() && key.code == last_;
        if (!filter_.take(key, open_ && front)) return false;
        last_ = key.down ? key.code : 0;
        if (!open_) return true;
        // What the overlay's thread knows of the modifiers: without the focus Windows does not keep it, and letters need it.
        BYTE state[256]{};
        if (GetKeyboardState(state)) {
            for (const int code : {VK_SHIFT, VK_LSHIFT, VK_RSHIFT, VK_CONTROL, VK_LCONTROL, VK_RCONTROL, VK_MENU, VK_LMENU, VK_RMENU})
                state[code] = static_cast<BYTE>(heldNow(code) ? 0x80 : 0);
            SetKeyboardState(state);
        }
        const LPARAM where = static_cast<LPARAM>(1 | (event.scanCode & 0xFF) << 16 | (event.flags & LLKHF_EXTENDED ? 1u << 24 : 0u));
        PostMessageW(overlay_, key.down ? WM_KEYDOWN : WM_KEYUP, key.code, where | (key.down ? (repeat ? 1LL << 30 : 0) : 3LL << 30));
        return true;
    }
    static inline Hook* current_ = nullptr; // One overlay, one thread.
    HWND overlay_, game_;
    HHOOK hook_ = nullptr;
    Filter filter_;
    uint16_t last_ = 0;
    bool open_ = true;
};
}

std::unique_ptr<Capture> capture(void* overlay, void* game, Chord chord) {
    auto hook = std::make_unique<Hook>(static_cast<HWND>(overlay), static_cast<HWND>(game), chord);
    if (!hook->ready()) return {};
    return hook;
}
#endif

} // namespace overlay_keyboard
