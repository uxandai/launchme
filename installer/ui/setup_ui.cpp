// The window of launchme's Windows installer: a DLL that installer/launchme.iss calls while Inno Setup does the
// installing behind it. The window lives on a thread of its own, so it stays smooth while files are copied; the
// calls below come from Setup's thread and never wait for a frame. Every call is safe without a window.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "setup_screen.hpp"

#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shobjidl.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

using Microsoft::WRL::ComPtr;

namespace {
using namespace setup_ui;
constexpr UINT refresh = WM_APP + 1, leave = WM_APP + 2, step_wizard = WM_APP + 3;
constexpr UINT_PTR step_timer = 1, stuck_timer = 2;
constexpr DWORD step_delay = 60, stuck_after = 25000;
constexpr uint64_t room_needed = 700ull << 20; // The program with its files, and the unpacking.
enum Flag { update_flag = 1, steam_flag = 2, elevated_flag = 4, desktop_on_flag = 8, steam_off_flag = 16 }; // SetupUiStart
enum Choice { desktop_choice = 1, steam_choice = 2, everyone_choice = 4, moved_choice = 8 }; // SetupUiOptions

struct Shared { // Under `lock`; the window's thread and Setup's both use it.
    std::mutex lock;
    State state;
    std::wstring own_folder, common_folder, title;
    bool moved = false; // Another folder chosen by hand.
    int answer = -1;    // The page's: 1 its button, 0 closed.
} shared;

HWND window = nullptr;
std::thread thread;
HANDLE answered = nullptr;
std::atomic<HWND> wizard{nullptr}, wizard_button{nullptr};
std::atomic<LONG> wizard_style{0};

void answer(int value) {
    { std::lock_guard hold(shared.lock); shared.answer = value; }
    SetEvent(answered);
}

UINT dpiOf(HWND hwnd) {
    using Function = UINT(WINAPI*)(HWND);
    static const auto of = reinterpret_cast<Function>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow")));
    if (of) if (const UINT dpi = of(hwnd)) return dpi;
    const HDC screen = GetDC(nullptr);
    const int dpi = GetDeviceCaps(screen, LOGPIXELSY);
    ReleaseDC(nullptr, screen);
    return dpi > 0 ? static_cast<UINT>(dpi) : 96;
}

// The window at its monitor's scale, a little smaller where it would not fit.
float scaleOn(HWND hwnd, RECT& work) {
    MONITORINFO info{sizeof info};
    GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY), &info);
    work = info.rcWork;
    const float room = std::min(static_cast<float>(work.right - work.left) / setup_ui::width, static_cast<float>(work.bottom - work.top) / setup_ui::height);
    return std::clamp(static_cast<float>(dpiOf(hwnd)) / 96.0f, 0.5f, std::max(0.5f, room * 0.94f));
}

// A folder a person may install into, or why not. Files are tried only where no administrator will be asked.
bool writable(const std::wstring& folder) {
    std::wstring there = folder;
    while (!there.empty() && GetFileAttributesW(there.c_str()) == INVALID_FILE_ATTRIBUTES) {
        const auto cut = there.find_last_of(L'\\');
        if (cut == std::wstring::npos || cut < 3) { there = there.substr(0, std::min<size_t>(there.size(), 3)); break; }
        there.resize(cut);
    }
    const auto probe = there + (there.ends_with(L'\\') ? L"" : L"\\") + L".launchme-setup-" + std::to_wstring(GetCurrentProcessId());
    const HANDLE file = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    CloseHandle(file);
    return true;
}
bool roomy(const std::wstring& folder) {
    ULARGE_INTEGER free{};
    const auto drive = folder.substr(0, 3);
    return !GetDiskFreeSpaceExW(drive.c_str(), &free, nullptr, nullptr) || free.QuadPart >= room_needed;
}
std::wstring systemText(DWORD error) { // Windows' own words, in its language.
    wchar_t text[512]{};
    const DWORD size = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, error, 0, text, 512, nullptr);
    std::wstring out(text, size);
    while (!out.empty() && (out.back() == L'\r' || out.back() == L'\n' || out.back() == L' ')) out.pop_back();
    return out;
}

class Window {
public:
    void run() {
        using Context = HANDLE(WINAPI*)(HANDLE);
        if (const auto set = reinterpret_cast<Context>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetThreadDpiAwarenessContext"))))
            if (!set(reinterpret_cast<HANDLE>(-4))) set(reinterpret_cast<HANDLE>(-3)); // Per monitor, version 2 or the first.
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        if (create()) loop();
        else SetEvent(answered);
        target_.Reset(); screen_ = {}; factory_.Reset(); write_.Reset();
        CoUninitialize();
    }
    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);

private:
    bool create() {
        HMODULE module = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&answer), &module);
        WNDCLASSEXW type{sizeof type};
        type.lpfnWndProc = &Window::procedure;
        type.hInstance = module;
        type.lpszClassName = L"LaunchmeSetupWindow";
        type.hIcon = LoadIconW(GetModuleHandleW(nullptr), L"MAINICON"); // Setup's own.
        type.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        RegisterClassExW(&type);
        if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory_.GetAddressOf())) ||
            FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(write_.GetAddressOf()))) ||
            !screen_.initialize(factory_.Get(), write_.Get())) { SetEvent(ready); return false; }
        // A real frame for the system's shadow, corners and minimizing; WM_NCCALCSIZE takes all of it for the picture.
        hwnd_ = CreateWindowExW(WS_EX_APPWINDOW, type.lpszClassName, shared.title.c_str(), WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                                CW_USEDEFAULT, CW_USEDEFAULT, 100, 100, nullptr, nullptr, module, this);
        if (!hwnd_) { SetEvent(ready); return false; }
        const DWORD rounded = 2, dark = 1;
        DwmSetWindowAttribute(hwnd_, 33, &rounded, sizeof rounded); // DWMWA_WINDOW_CORNER_PREFERENCE, Windows 11.
        DwmSetWindowAttribute(hwnd_, 20, &dark, sizeof dark);       // DWMWA_USE_IMMERSIVE_DARK_MODE
        const MARGINS edge{0, 0, 0, 1};
        DwmExtendFrameIntoClientArea(hwnd_, &edge);
        RECT work{};
        scale_ = scaleOn(hwnd_, work);
        const int w = static_cast<int>(std::lround(setup_ui::width * scale_)), h = static_cast<int>(std::lround(setup_ui::height * scale_));
        SetWindowPos(hwnd_, nullptr, (work.left + work.right - w) / 2, (work.top + work.bottom - h) / 2, w, h, SWP_NOZORDER | SWP_FRAMECHANGED);
        BOOL animated = TRUE;
        SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animated, 0);
        still_ = !animated;
        window = hwnd_;
        SetEvent(ready);
        paint(); // The first frame before the window: it never flashes empty.
        ShowWindow(hwnd_, SW_SHOWNORMAL);
        SetForegroundWindow(hwnd_);
        return true;
    }

    void loop() {
        MSG message{};
        for (;;) {
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                if (message.message == WM_QUIT) return;
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            if (!hwnd_) return;
            if (moving_ && !IsIconic(hwnd_)) { paint(); MsgWaitForMultipleObjects(0, nullptr, FALSE, 4, QS_ALLINPUT); }
            else MsgWaitForMultipleObjects(0, nullptr, FALSE, INFINITE, QS_ALLINPUT);
        }
    }

    void paint() {
        RECT client{};
        GetClientRect(hwnd_, &client);
        const auto size = D2D1::SizeU(static_cast<UINT32>(std::max(1L, client.right)), static_cast<UINT32>(std::max(1L, client.bottom)));
        if (!target_) {
            if (FAILED(factory_->CreateHwndRenderTarget(D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(), 96, 96),
                                                        D2D1::HwndRenderTargetProperties(hwnd_, size), target_.ReleaseAndGetAddressOf()))) { moving_ = false; return; }
            target_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        } else if (const auto now = target_->GetPixelSize(); now.width != size.width || now.height != size.height) target_->Resize(size);
        State state;
        { std::lock_guard hold(shared.lock); state = shared.state; }
        const auto now = std::chrono::steady_clock::now();
        const float seconds = moving_ ? std::chrono::duration<float>(now - last_).count() : 0.0f;
        last_ = now;
        if (still_) screen_.settle(state);
        SetPropW(hwnd_, L"LaunchmeSetupPage", reinterpret_cast<HANDLE>(static_cast<INT_PTR>(state.page) + 1)); // For tools/test-installer.ps1.
        target_->BeginDraw();
        target_->SetTransform(D2D1::Matrix3x2F::Scale(static_cast<float>(size.width) / setup_ui::width, static_cast<float>(size.height) / setup_ui::height));
        moving_ = screen_.draw(target_.Get(), state, seconds) && !still_;
        if (target_->EndDraw() == D2DERR_RECREATE_TARGET) { target_.Reset(); screen_.dropTarget(); moving_ = true; }
    }
    void wake() { if (!moving_) { moving_ = true; last_ = std::chrono::steady_clock::now(); } PostMessageW(hwnd_, WM_NULL, 0, 0); }

    template <class Change> void change(Change&& how) {
        { std::lock_guard hold(shared.lock); how(shared.state); }
        wake();
    }
    State now() { std::lock_guard hold(shared.lock); return shared.state; }
    Item at(LPARAM where) {
        return hit(now(), static_cast<float>(GET_X_LPARAM(where)) / scale_, static_cast<float>(GET_Y_LPARAM(where)) / scale_);
    }

    void press(Item item) {
        switch (item) {
        case Item::close: SendMessageW(hwnd_, WM_CLOSE, 0, 0); break;
        case Item::install: install(); break;
        case Item::options: change([](State& s) { s.open = !s.open; s.error.clear(); }); break;
        case Item::desktop: change([](State& s) { s.with_desktop = !s.with_desktop; }); break;
        case Item::steam: change([](State& s) { s.with_steam = !s.with_steam; }); break;
        case Item::everyone:
            change([](State& s) {
                s.for_everyone = !s.for_everyone;
                s.error.clear();
                if (!shared.moved) s.path = s.for_everyone ? shared.common_folder : shared.own_folder;
            });
            break;
        case Item::folder: chooseFolder(); break;
        case Item::start: AllowSetForegroundWindow(ASFW_ANY); answer(1); break;
        case Item::none: break;
        }
    }
    void install() {
        const auto state = now();
        if (state.page != Page::welcome) return;
        std::wstring problem;
        if (!roomy(state.path)) problem = systemText(ERROR_DISK_FULL);
        else if (!state.for_everyone && !state.update && !writable(state.path)) problem = systemText(ERROR_ACCESS_DENIED);
        change([&](State& s) { s.error = problem; });
        if (!problem.empty()) { MessageBeep(MB_ICONWARNING); return; }
        AllowSetForegroundWindow(ASFW_ANY); // The question Windows asks before an installation for everyone.
        answer(1);
    }
    void chooseFolder() {
        ComPtr<IFileOpenDialog> dialog;
        if (now().update || FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(dialog.GetAddressOf())))) return;
        DWORD options = 0;
        dialog->GetOptions(&options);
        dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
        if (FAILED(dialog->Show(hwnd_))) return;
        ComPtr<IShellItem> item;
        PWSTR path = nullptr;
        if (FAILED(dialog->GetResult(item.GetAddressOf())) || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) || !path) return;
        std::wstring chosen = path;
        CoTaskMemFree(path);
        // Always a folder of its own: uninstalling must not meet anyone else's files.
        while (chosen.ends_with(L'\\')) chosen.pop_back();
        const auto name = chosen.substr(chosen.find_last_of(L'\\') + 1);
        if (_wcsicmp(name.c_str(), L"Launchme") != 0) chosen += L"\\Launchme";
        change([&](State& s) { s.path = chosen; s.error.clear(); shared.moved = true; });
    }
    void key(WPARAM code) {
        const auto state = now();
        const auto move = [&](int step) { change([&](State& s) { s.focus = next(s, s.focus, step); }); };
        switch (code) {
        case VK_TAB: move(GetKeyState(VK_SHIFT) < 0 ? -1 : 1); break;
        case VK_DOWN: case VK_RIGHT: move(1); break;
        case VK_UP: case VK_LEFT: move(-1); break;
        case VK_ESCAPE: if (state.page != Page::installing) press(Item::close); break;
        case VK_SPACE: press(state.focus); break;
        case VK_RETURN: press(state.focus != Item::none ? state.focus : state.page == Page::done ? Item::start : state.page == Page::welcome ? Item::install : Item::none); break;
        default: break;
        }
    }

    LRESULT handle(UINT message, WPARAM wparam, LPARAM lparam) {
        switch (message) {
        case WM_NCCALCSIZE: if (wparam) return 0; break; // The whole window is the picture.
        case WM_NCACTIVATE: return DefWindowProcW(hwnd_, message, wparam, -1); // No frame of the system's over it.
        case WM_NCHITTEST: {
            POINT point{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
            ScreenToClient(hwnd_, &point);
            return at(MAKELPARAM(point.x, point.y)) == Item::none ? HTCAPTION : HTCLIENT; // It moves by any empty place.
        }
        case WM_NCLBUTTONDBLCLK: return 0;
        case WM_MOUSEMOVE: {
            if (!tracking_) { TRACKMOUSEEVENT track{sizeof track, TME_LEAVE, hwnd_, 0}; tracking_ = TrackMouseEvent(&track) != FALSE; }
            const auto over = at(lparam);
            if (now().hover != over) change([&](State& s) { s.hover = over; });
            return 0;
        }
        case WM_MOUSELEAVE: tracking_ = false; change([](State& s) { s.hover = Item::none; }); return 0;
        case WM_SETCURSOR:
            if (LOWORD(lparam) == HTCLIENT && now().hover != Item::none) { SetCursor(LoadCursorW(nullptr, IDC_HAND)); return TRUE; }
            break;
        case WM_LBUTTONDOWN: { const auto item = at(lparam); SetCapture(hwnd_); change([&](State& s) { s.pressed = item; s.focus = Item::none; }); return 0; }
        case WM_LBUTTONUP: {
            const auto item = at(lparam), pressed = now().pressed;
            ReleaseCapture();
            change([](State& s) { s.pressed = Item::none; });
            if (item != Item::none && item == pressed) press(item);
            return 0;
        }
        case WM_KEYDOWN: if (!(lparam & (1 << 30)) || wparam == VK_TAB || (wparam >= VK_LEFT && wparam <= VK_DOWN)) key(wparam); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: ValidateRect(hwnd_, nullptr); paint(); return 0;
        case WM_SIZE: wake(); return 0;
        case WM_DPICHANGED: {
            RECT work{};
            scale_ = scaleOn(hwnd_, work);
            const auto* wanted = reinterpret_cast<const RECT*>(lparam);
            SetWindowPos(hwnd_, nullptr, wanted->left, wanted->top, static_cast<int>(std::lround(setup_ui::width * scale_)),
                         static_cast<int>(std::lround(setup_ui::height * scale_)), SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        case refresh: wake(); return 0;
        case step_wizard: SetTimer(hwnd_, step_timer, step_delay, nullptr); SetTimer(hwnd_, stuck_timer, stuck_after, nullptr); return 0;
        case WM_TIMER:
            if (wparam == step_timer) {
                // Tried until the page has its button ready (the first comes before the wizard itself is up), then once.
                const HWND button = wizard_button.load(), form = wizard.load();
                if (button && form && !(IsWindowVisible(button) && IsWindowEnabled(button) && IsWindowEnabled(form))) return 0;
                KillTimer(hwnd_, step_timer);
                if (button && form)
                    PostMessageW(GetParent(button), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(button), BN_CLICKED), reinterpret_cast<LPARAM>(button));
            } else if (wparam == stuck_timer) {
                KillTimer(hwnd_, stuck_timer);
                const HWND button = wizard_button.load(), form = wizard.load();
                if (button && form && IsWindowVisible(button) && IsWindowEnabled(button) && IsWindowEnabled(form)) { showWizard(); DestroyWindow(hwnd_); }
            }
            return 0;
        case WM_CLOSE: if (now().page != Page::installing) answer(0); return 0; // Setup's thread takes it from here.
        case leave: DestroyWindow(hwnd_); return 0;
        case WM_DESTROY: RemovePropW(hwnd_, L"LaunchmeSetupPage"); window = nullptr; hwnd_ = nullptr; PostQuitMessage(0); return 0;
        default: break;
        }
        return DefWindowProcW(hwnd_, message, wparam, lparam);
    }
    static LRESULT CALLBACK procedure(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
        if (message == WM_NCCREATE) {
            auto* self = static_cast<Window*>(reinterpret_cast<CREATESTRUCTW*>(lparam)->lpCreateParams);
            self->hwnd_ = hwnd;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        auto* self = reinterpret_cast<Window*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        return self && self->hwnd_ ? self->handle(message, wparam, lparam) : DefWindowProcW(hwnd, message, wparam, lparam);
    }

public:
    // Setup's own wizard, kept out of sight but working: its pages are stepped through behind this window.
    static void hideWizard(HWND form) {
        wizard = form;
        wizard_style = GetWindowLongW(form, GWL_EXSTYLE);
        SetWindowLongW(form, GWL_EXSTYLE, (wizard_style & ~WS_EX_APPWINDOW) | WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE);
        SetLayeredWindowAttributes(form, 0, 0, LWA_ALPHA);
        if (const HWND owner = GetWindow(form, GW_OWNER)) SetWindowLongW(owner, GWL_EXSTYLE, (GetWindowLongW(owner, GWL_EXSTYLE) & ~WS_EX_APPWINDOW) | WS_EX_TOOLWINDOW);
    }
    // Something it needs an answer to after all: it comes back as it always was.
    static void showWizard() {
        const HWND form = wizard.exchange(nullptr);
        if (!form) return;
        SetLayeredWindowAttributes(form, 0, 255, LWA_ALPHA);
        SetWindowLongW(form, GWL_EXSTYLE, wizard_style);
        SetForegroundWindow(form);
        RedrawWindow(form, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_FRAME);
    }

private:
    HWND hwnd_ = nullptr;
    ComPtr<ID2D1Factory> factory_;
    ComPtr<IDWriteFactory> write_;
    ComPtr<ID2D1HwndRenderTarget> target_;
    Screen screen_;
    float scale_ = 1;
    bool moving_ = true, still_ = false, tracking_ = false;
    std::chrono::steady_clock::time_point last_ = std::chrono::steady_clock::now();
};

// Setup's thread waits for the page's answer with its messages handled, so Windows never calls it hung.
int waitForAnswer() {
    for (;;) {
        const DWORD woke = MsgWaitForMultipleObjects(1, &answered, FALSE, INFINITE, QS_ALLINPUT);
        if (woke == WAIT_OBJECT_0) break;
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            if (message.message == WM_QUIT) { PostQuitMessage(static_cast<int>(message.wParam)); return 0; }
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    std::lock_guard hold(shared.lock);
    return std::exchange(shared.answer, -1) == 1 ? 1 : 0;
}
void tell(UINT message) { if (const HWND to = window) PostMessageW(to, message, 0, 0); }
}

#define SETUP_UI extern "C" // Exported by setup_ui.def.

// Before SetupUiStart: the texts by setup_ui::Text's numbers.
SETUP_UI void __stdcall SetupUiText(int index, const wchar_t* text) {
    if (index < 0 || index >= text_count || !text) return;
    std::lock_guard hold(shared.lock);
    shared.state.texts[static_cast<size_t>(index)] = text;
}
// 1: the window is up. 0: Setup goes on with its own wizard (also for a screen reader or a high contrast theme, which
// this drawn window would leave out).
SETUP_UI int __stdcall SetupUiStart(const wchar_t* title, const wchar_t* own_folder, const wchar_t* common_folder, int flags) {
    BOOL reader = FALSE;
    HIGHCONTRASTW contrast{sizeof contrast};
    SystemParametersInfoW(SPI_GETSCREENREADER, 0, &reader, 0);
    SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof contrast, &contrast, 0);
    if (reader || (contrast.dwFlags & HCF_HIGHCONTRASTON) || thread.joinable()) return 0;
    {
        std::lock_guard hold(shared.lock);
        shared.title = title ? title : L"launchme";
        shared.own_folder = own_folder ? own_folder : L"";
        shared.common_folder = common_folder ? common_folder : L"";
        shared.state.update = flags & update_flag;
        shared.state.offers_steam = flags & steam_flag;
        shared.state.with_steam = !(flags & steam_off_flag);
        shared.state.with_desktop = flags & desktop_on_flag;
        shared.state.for_everyone = flags & elevated_flag;
        shared.state.path = shared.state.for_everyone ? shared.common_folder : shared.own_folder;
    }
    answered = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    static Window ui;
    thread = std::thread([] { ui.run(); });
    WaitForSingleObject(ui.ready, 10000);
    if (window) return 1;
    thread.join();
    return 0;
}
// The welcome page: 1 install, 0 closed.
SETUP_UI int __stdcall SetupUiWait() { return window ? waitForAnswer() : 0; }
// For everyone: Setup once more, as an administrator (its own ShellExec does not start Setup itself this early).
// 1: it runs and this one can go. 0: not started; the page says why, unless the person said no themselves.
SETUP_UI int __stdcall SetupUiElevate(const wchar_t* setup, const wchar_t* arguments) {
    SHELLEXECUTEINFOW info{sizeof info};
    info.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC;
    info.hwnd = window;
    info.lpVerb = L"runas";
    info.lpFile = setup;
    info.lpParameters = arguments;
    info.nShow = SW_SHOWNORMAL;
    if (ShellExecuteExW(&info)) return 1;
    const DWORD error = GetLastError();
    {
        std::lock_guard hold(shared.lock);
        shared.state.error = error == ERROR_CANCELLED ? std::wstring() : systemText(error);
    }
    tell(refresh);
    return 0;
}
SETUP_UI int __stdcall SetupUiOptions() {
    std::lock_guard hold(shared.lock);
    const auto& s = shared.state;
    return (s.with_desktop ? desktop_choice : 0) | (s.with_steam && s.offers_steam ? steam_choice : 0) | (s.for_everyone ? everyone_choice : 0) | (shared.moved ? moved_choice : 0);
}
// The chosen folder into `buffer` of `size` characters; returns its length.
SETUP_UI int __stdcall SetupUiFolder(wchar_t* buffer, int size) {
    std::lock_guard hold(shared.lock);
    const auto& path = shared.state.path;
    if (!buffer || size <= static_cast<int>(path.size())) return 0;
    std::copy(path.begin(), path.end(), buffer);
    buffer[path.size()] = 0;
    return static_cast<int>(path.size());
}
// From here on it installs: the arch follows, 0…1000; `finishing` once the files are there.
SETUP_UI void __stdcall SetupUiProgress(int share, int finishing) {
    {
        std::lock_guard hold(shared.lock);
        auto& s = shared.state;
        s.page = Page::installing;
        s.hover = s.focus = Item::none;
        s.share = std::max(s.share, static_cast<float>(std::clamp(share, 0, 1000)) / 1000.0f);
        s.finishing = finishing != 0;
    }
    tell(refresh);
}
SETUP_UI void __stdcall SetupUiHide(HWND form) { if (window && form) Window::hideWizard(form); }
// The wizard's page goes on by its own button once Setup is back at its messages; 0: no page to step through.
SETUP_UI void __stdcall SetupUiNext(HWND button) { wizard_button = button; tell(step_wizard); }
// Done: 1 start launchme, 0 closed.
SETUP_UI int __stdcall SetupUiDone() {
    if (!window) return 0;
    {
        std::lock_guard hold(shared.lock);
        shared.state.page = Page::done;
        shared.state.share = 1;
    }
    wizard_button = nullptr;
    tell(refresh);
    return waitForAnswer();
}
SETUP_UI void __stdcall SetupUiClose() {
    if (!thread.joinable()) return;
    tell(leave);
    thread.join();
}
