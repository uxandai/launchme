#pragma once
// Puts text on the clipboard. False: nothing to copy, or another program holds it.
#include <windows.h>

#include <algorithm>
#include <string>

namespace clipboard {
inline bool copyText(HWND window, const std::wstring& text) {
    if (text.empty() || !OpenClipboard(window)) return false;
    EmptyClipboard();
    bool copied = false;
    if (HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, (text.size() + 1) * sizeof(wchar_t))) {
        if (auto* data = static_cast<wchar_t*>(GlobalLock(memory))) {
            std::copy(text.c_str(), text.c_str() + text.size() + 1, data);
            GlobalUnlock(memory);
            copied = SetClipboardData(CF_UNICODETEXT, memory) != nullptr;
        }
        if (!copied) GlobalFree(memory);
    }
    CloseClipboard();
    return copied;
}
}
