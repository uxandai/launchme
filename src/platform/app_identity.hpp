#pragma once
// Windows taskbar identity: one explicit AppUserModelID for the launcher (process, window and Jump List),
// so the taskbar button, its pin and the Jump List always belong to launchme.exe and show its icon, never
// the icon of a game started from it.
#ifdef _WIN32
#include <Windows.h>
#include <exdisp.h>
#include <shlobj.h>
#include <shldisp.h>
#include <shlguid.h>
#include <propkey.h>
#include <propsys.h>
#include <shobjidl.h>
#include <wrl/client.h>

#include <algorithm>
#include <string>

namespace app_identity {
inline constexpr const wchar_t* id = L"uxandai.launchme";

inline void setProcess() { SetCurrentProcessExplicitAppUserModelID(id); }

// Inno Setup's per-user install passes its RedirectionGuard policy down to games, which
// prevents e.g. Eden from scanning EmuDeck's media junction. Ask the desktop shell to
// open this executable just as it would from the Start menu. No arguments are forwarded.
inline bool startFromDesktop() {
    using Microsoft::WRL::ComPtr;
    ComPtr<IShellWindows> windows;
    if (FAILED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(windows.GetAddressOf())))) return false;
    VARIANT location{}, empty{};
    location.vt = VT_I4;
    location.lVal = CSIDL_DESKTOP;
    long hwnd = 0;
    ComPtr<IDispatch> desktop;
    if (windows->FindWindowSW(&location, &empty, SWC_DESKTOP, &hwnd, SWFO_NEEDDISPATCH, desktop.GetAddressOf()) != S_OK || !desktop) return false;
    ComPtr<IServiceProvider> provider;
    ComPtr<IShellBrowser> browser;
    ComPtr<IShellView> view;
    ComPtr<IDispatch> background, application;
    ComPtr<IShellFolderViewDual> folder;
    ComPtr<IShellDispatch2> shell;
    if (FAILED(desktop.As(&provider)) ||
        FAILED(provider->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(browser.GetAddressOf()))) ||
        FAILED(browser->QueryActiveShellView(view.GetAddressOf())) ||
        FAILED(view->GetItemObject(SVGIO_BACKGROUND, IID_PPV_ARGS(background.GetAddressOf()))) ||
        FAILED(background.As(&folder)) || FAILED(folder->get_Application(application.GetAddressOf())) ||
        FAILED(application.As(&shell))) return false;
    wchar_t path[32768]{};
    const auto length = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
    if (!length || length >= std::size(path)) return false;
    BSTR program = SysAllocStringLen(path, length);
    if (!program) return false;
    const HRESULT result = shell->ShellExecute(program, empty, empty, empty, empty);
    SysFreeString(program);
    return result == S_OK;
}

// The window's own properties: the same ID, and what a pin or a relaunch from the taskbar runs and shows.
inline void setWindow(HWND window) {
    using Microsoft::WRL::ComPtr;
    wchar_t path[MAX_PATH * 2]{};
    if (!GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)))) return;
    ComPtr<IPropertyStore> store;
    if (FAILED(SHGetPropertyStoreForWindow(window, IID_PPV_ARGS(store.GetAddressOf())))) return;
    const auto put = [&](const PROPERTYKEY& key, const std::wstring& text) {
        PROPVARIANT value{};
        value.vt = VT_LPWSTR;
        value.pwszVal = static_cast<LPWSTR>(CoTaskMemAlloc((text.size() + 1) * sizeof(wchar_t)));
        if (!value.pwszVal) return;
        std::copy(text.c_str(), text.c_str() + text.size() + 1, value.pwszVal);
        store->SetValue(key, value);
        PropVariantClear(&value);
    };
    const std::wstring exe = path;
    put(PKEY_AppUserModel_ID, id);
    put(PKEY_AppUserModel_RelaunchCommand, L"\"" + exe + L"\"");
    put(PKEY_AppUserModel_RelaunchIconResource, exe + L",0");
    put(PKEY_AppUserModel_RelaunchDisplayNameResource, L"launchme");
    store->Commit();
}
} // namespace app_identity
#endif
