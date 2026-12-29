#include "web_window.hpp"
#ifdef _WIN32
#include "browser_window.hpp"
#include "onscreen_keyboard.hpp"
#include "web_window_state.hpp"
#include "../i18n/i18n.hpp"
#include "../net/discord_page.hpp"
#include "../net/json.hpp"
#include "../platform/text_encoding.hpp"

#include <ole2.h>
#include <WebView2EnvironmentOptions.h>
#include <Xinput.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <shlwapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;
using namespace web_window;

namespace {
constexpr UINT leave_message = WM_APP + 91, address_message = WM_APP + 92;
constexpr UINT_PTR sample_timer = 1, field_timer = 2, hold_timer = 3;
constexpr wchar_t runtime_page[] = L"https://developer.microsoft.com/microsoft-edge/webview2/consumer/";
std::wstring take(LPWSTR value) { std::wstring result = value ? value : L""; CoTaskMemFree(value); return result; }
}

void WebWindow::State::resize() {
    if (!window) return;
    const auto r = client();
    const float s = scale();
    if (controller) {
        const RECT page{0, static_cast<LONG>(barRoom() * s), r.right, std::max<LONG>(0, r.bottom - static_cast<LONG>(bottomRoom() * s))};
        controller->put_Bounds(page);
        controller->NotifyParentWindowPositionChanged();
        // A television is looked at from afar: the page grows with the screen, beyond what the system scales by.
        const double dpi = static_cast<double>(GetDpiForWindow(window)) / 96.0;
        controller->put_ZoomFactor(framed() ? 1.0 : std::clamp(static_cast<double>(r.bottom) / dpi / 1080.0, 1.0, 3.0));
    }
    if (field) {
        const auto box = place(Button::address);
        if (field_font) DeleteObject(field_font);
        field_font = CreateFontW(-static_cast<int>(17 * s), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        SendMessageW(field, WM_SETFONT, reinterpret_cast<WPARAM>(field_font), TRUE);
        const float inset = 20, line = 24, middle = (box.top + box.bottom) * 0.5f;
        SetWindowPos(field, nullptr, static_cast<int>((box.left + inset) * s), static_cast<int>((middle - line * 0.5f) * s), static_cast<int>((box.right - box.left - 2 * inset) * s), static_cast<int>(line * s),
                     SWP_NOZORDER | SWP_NOACTIVATE | (whole || !typing_address ? SWP_HIDEWINDOW : SWP_SHOWWINDOW));
    }
    repaint();
}

void WebWindow::State::fail(Status value, std::wstring text) { status = value; message = std::move(text); loading = false; repaint(); }

void WebWindow::State::release() {
    ++generation;
    if (controller) controller->Close();
    web.Reset(); controller.Reset(); environment.Reset();
    whole = false;
}

void WebWindow::State::navigate(const std::wstring& destination) {
    if (!BrowserWindow::supportedUrl(destination)) return;
    url = destination; message.clear(); loading = true; repaint();
    if (web && FAILED(web->Navigate(url.c_str()))) fail(Status::failed, tr(L"Nie można otworzyć strony"));
}

void WebWindow::State::initialize() {
    release();
    status = Status::starting; loading = true; can_back = can_forward = false; message.clear(); title.clear(); repaint();
    if (!BrowserWindow::runtimeAvailable()) { fail(Status::missing_runtime, tr(L"Zainstaluj Microsoft Edge WebView2 Runtime, aby otwierać strony w launcherze.")); return; }
    std::error_code error;
    std::filesystem::create_directories(profile, error);
    if (error) { fail(Status::failed, tr(L"Nie można utworzyć profilu przeglądarki.")); return; }
    const auto setup = Microsoft::WRL::Make<CoreWebView2EnvironmentOptions>();
    setup->put_ReleaseChannels(COREWEBVIEW2_RELEASE_CHANNELS_STABLE);
    setup->put_Language(i18n::localeName());
    if (discord()) setup->put_AdditionalBrowserArguments(L"--autoplay-policy=no-user-gesture-required"); // A call rings behind a game.
    const auto weak = weak_from_this();
    const auto token = generation;
    const HRESULT started = CreateCoreWebView2EnvironmentWithOptions(nullptr, profile.c_str(), setup.Get(),
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>([weak, token](HRESULT result, ICoreWebView2Environment* made) -> HRESULT {
            const auto s = weak.lock();
            if (!s || !s->window || s->generation != token) return S_OK;
            if (FAILED(result) || !made) { s->fail(Status::failed, tr(L"Nie można uruchomić przeglądarki WebView2.")); return S_OK; }
            s->environment = made;
            const HRESULT asked = made->CreateCoreWebView2Controller(s->window,
                Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>([weak, token](HRESULT hr, ICoreWebView2Controller* control) -> HRESULT {
                    const auto state = weak.lock();
                    if (!state || !state->window || state->generation != token) { if (control) control->Close(); return S_OK; }
                    if (FAILED(hr) || !control || FAILED(control->get_CoreWebView2(&state->web)) || !state->web) { state->fail(Status::failed, tr(L"Nie można uruchomić przeglądarki WebView2.")); return S_OK; }
                    state->controller = control;
                    state->status = Status::ready;
                    state->configure();
                    state->resize();
                    const bool seen = IsWindowVisible(state->window) != FALSE;
                    control->put_IsVisible(seen);
#ifndef LAUNCHME_UI_TEST
                    if (seen && !state->typing_address) control->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
#endif
                    state->navigate(state->url);
                    return S_OK;
                }).Get());
            if (FAILED(asked)) s->fail(Status::failed, tr(L"Nie można uruchomić przeglądarki WebView2."));
            return S_OK;
        }).Get());
    if (FAILED(started)) fail(Status::failed, tr(L"Nie można uruchomić przeglądarki WebView2."));
}

void WebWindow::State::respond(ICoreWebView2WebResourceRequestedEventArgs* args, const std::wstring& html) {
    const auto bytes = text_encoding::utf8(html);
    ComPtr<IStream> stream;
    stream.Attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(bytes.data()), static_cast<UINT>(bytes.size())));
    ComPtr<ICoreWebView2WebResourceResponse> response;
    if (stream && SUCCEEDED(environment->CreateWebResourceResponse(stream.Get(), 200, L"OK", L"Content-Type: text/html; charset=utf-8\r\nCache-Control: no-store", &response))) args->put_Response(response.Get());
}

void WebWindow::State::configure() {
    ComPtr<ICoreWebView2Settings> settings;
    if (SUCCEEDED(web->get_Settings(&settings))) {
        settings->put_IsStatusBarEnabled(FALSE); settings->put_AreDevToolsEnabled(FALSE);
        settings->put_AreDefaultContextMenusEnabled(framed()); settings->put_IsWebMessageEnabled(FALSE);
        settings->put_AreHostObjectsAllowed(FALSE); settings->put_IsZoomControlEnabled(FALSE);
        ComPtr<ICoreWebView2Settings3> shortcuts; if (SUCCEEDED(settings.As(&shortcuts))) shortcuts->put_AreBrowserAcceleratorKeysEnabled(FALSE);
        ComPtr<ICoreWebView2Settings4> passwords;
        if (SUCCEEDED(settings.As(&passwords))) { passwords->put_IsPasswordAutosaveEnabled(FALSE); passwords->put_IsGeneralAutofillEnabled(FALSE); }
    }
#ifdef LAUNCHME_UI_TEST
    ComPtr<ICoreWebView2_8> silent; if (SUCCEEDED(web.As(&silent))) silent->put_IsMuted(TRUE); // Tests make no sound.
#endif
    ComPtr<ICoreWebView2Controller2> ground;
    if (SUCCEEDED(controller.As(&ground))) { const auto c = look().ground; ground->put_DefaultBackgroundColor({255, static_cast<BYTE>(c >> 16), static_cast<BYTE>(c >> 8), static_cast<BYTE>(c)}); }
    ComPtr<ICoreWebView2_13> profiles; ComPtr<ICoreWebView2Profile> own_profile;
    if (SUCCEEDED(web.As(&profiles)) && SUCCEEDED(profiles->get_Profile(&own_profile))) own_profile->put_PreferredColorScheme(options.light ? COREWEBVIEW2_PREFERRED_COLOR_SCHEME_LIGHT : COREWEBVIEW2_PREFERRED_COLOR_SCHEME_DARK);
    const auto weak = weak_from_this();
    const auto epoch = generation;
    const auto alive = [weak, epoch]() -> std::shared_ptr<State> { auto s = weak.lock(); return s && s->window && s->generation == epoch ? s : nullptr; };
    EventRegistrationToken token{};

    controller->add_AcceleratorKeyPressed(Callback<ICoreWebView2AcceleratorKeyPressedEventHandler>([alive](auto*, ICoreWebView2AcceleratorKeyPressedEventArgs* args) -> HRESULT {
        const auto s = alive(); if (!s) return S_OK;
        COREWEBVIEW2_KEY_EVENT_KIND kind{}; UINT key = 0; args->get_KeyEventKind(&kind); args->get_VirtualKey(&key);
        if (key == VK_ESCAPE && s->discord() && !s->docked() && !s->whole && kind == COREWEBVIEW2_KEY_EVENT_KIND_KEY_DOWN) { // Its first press is Discord's, the repeats are not.
            COREWEBVIEW2_PHYSICAL_KEY_STATUS state{}; args->get_PhysicalKeyStatus(&state);
            if (state.WasKeyDown) args->put_Handled(TRUE); else s->holdEscape(true);
            return S_OK;
        }
        if ((kind == COREWEBVIEW2_KEY_EVENT_KIND_KEY_DOWN || kind == COREWEBVIEW2_KEY_EVENT_KIND_SYSTEM_KEY_DOWN) && s->shortcut(key)) args->put_Handled(TRUE);
        return S_OK;
    }).Get(), &token);
    web->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>([alive](auto*, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT {
        const auto s = alive(); if (!s) return S_OK;
        LPWSTR raw = nullptr; args->get_Uri(&raw);
        auto to = take(raw);
        if (s->discord() && !discord_page::own(to)) { // Discord's window stays Discord's.
            args->put_Cancel(TRUE);
            if (s->options.external && BrowserWindow::supportedUrl(to)) s->options.external(to, false);
            return S_OK;
        }
        if (!BrowserWindow::supportedUrl(to)) { args->put_Cancel(TRUE); s->message = tr(L"Ten rodzaj linku nie jest obsługiwany w przeglądarce."); s->repaint(); return S_OK; }
        s->url = std::move(to); s->message.clear(); s->loading = true; s->repaint();
        return S_OK;
    }).Get(), &token);
    web->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>([alive](auto*, ICoreWebView2NavigationCompletedEventArgs* args) -> HRESULT {
        const auto s = alive(); if (!s) return S_OK;
        BOOL ok = FALSE; COREWEBVIEW2_WEB_ERROR_STATUS error{};
        args->get_IsSuccess(&ok); args->get_WebErrorStatus(&error);
        s->loading = false;
        if (!ok && error != COREWEBVIEW2_WEB_ERROR_STATUS_OPERATION_CANCELED) s->message = tr(L"Nie udało się wczytać strony. Użyj Odśwież.");
        s->history();
        return S_OK;
    }).Get(), &token);
    const auto changed = [alive]() -> HRESULT { if (const auto s = alive()) s->history(); return S_OK; };
    web->add_HistoryChanged(Callback<ICoreWebView2HistoryChangedEventHandler>([changed](auto*, auto*) -> HRESULT { return changed(); }).Get(), &token);
    web->add_SourceChanged(Callback<ICoreWebView2SourceChangedEventHandler>([changed](auto*, auto*) -> HRESULT { return changed(); }).Get(), &token);
    web->add_DocumentTitleChanged(Callback<ICoreWebView2DocumentTitleChangedEventHandler>([alive](auto*, auto*) -> HRESULT {
        const auto s = alive(); if (!s) return S_OK;
        LPWSTR raw = nullptr; s->web->get_DocumentTitle(&raw); s->title = take(raw); s->repaint();
        return S_OK;
    }).Get(), &token);
    web->add_ContainsFullScreenElementChanged(Callback<ICoreWebView2ContainsFullScreenElementChangedEventHandler>([alive](auto*, auto*) -> HRESULT {
        const auto s = alive(); if (!s) return S_OK;
        BOOL full = FALSE; s->web->get_ContainsFullScreenElement(&full);
        s->whole = full != FALSE;
        if (s->whole) s->keys.open = false;
        s->resize();
        return S_OK;
    }).Get(), &token);
    web->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>([alive](auto*, ICoreWebView2NewWindowRequestedEventArgs* args) -> HRESULT {
        args->put_Handled(TRUE);
        const auto s = alive(); if (!s) return S_OK;
        BOOL user = FALSE; args->get_IsUserInitiated(&user);
        LPWSTR raw = nullptr; args->get_Uri(&raw);
        const auto to = take(raw);
        if (!user || !BrowserWindow::supportedUrl(to)) return S_OK;
        if (!s->discord()) s->navigate(to);
        else if (s->options.external) s->options.external(to, false);
        return S_OK;
    }).Get(), &token);
    // Discord's own page gets the microphone and its notifications; the camera when its button is pressed in the open window.
    // Any other page gets nothing: there is nobody to ask from a sofa.
    web->add_PermissionRequested(Callback<ICoreWebView2PermissionRequestedEventHandler>([alive](auto*, ICoreWebView2PermissionRequestedEventArgs* args) -> HRESULT {
        const auto s = alive();
        COREWEBVIEW2_PERMISSION_KIND kind{}; args->get_PermissionKind(&kind);
        LPWSTR raw = nullptr; args->get_Uri(&raw);
        const bool own = discord_page::own(take(raw)) && s && s->discord();
        BOOL user = FALSE; args->get_IsUserInitiated(&user);
        const bool allowed = own && (kind == COREWEBVIEW2_PERMISSION_KIND_MICROPHONE || kind == COREWEBVIEW2_PERMISSION_KIND_NOTIFICATIONS || kind == COREWEBVIEW2_PERMISSION_KIND_AUTOPLAY ||
                                     (kind == COREWEBVIEW2_PERMISSION_KIND_CAMERA && user && IsWindowVisible(s->window)));
        args->put_State(allowed ? COREWEBVIEW2_PERMISSION_STATE_ALLOW : COREWEBVIEW2_PERMISSION_STATE_DENY);
        if (s && !s->discord() && (kind == COREWEBVIEW2_PERMISSION_KIND_MICROPHONE || kind == COREWEBVIEW2_PERMISSION_KIND_CAMERA)) {
            s->message = tr(L"Mikrofon i kamera są tu wyłączone."); s->repaint();
        }
        return S_OK;
    }).Get(), &token);
    web->add_ProcessFailed(Callback<ICoreWebView2ProcessFailedEventHandler>([alive](auto*, ICoreWebView2ProcessFailedEventArgs* args) -> HRESULT {
        COREWEBVIEW2_PROCESS_FAILED_KIND kind{}; args->get_ProcessFailedKind(&kind);
        if (kind != COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED && kind != COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED) return S_OK; // The others start again by themselves.
        if (const auto s = alive()) s->fail(Status::failed, tr(L"Przeglądarka została zatrzymana. Użyj Odśwież."));
        return S_OK;
    }).Get(), &token);
    ComPtr<ICoreWebView2_4> downloads;
    if (SUCCEEDED(web.As(&downloads))) downloads->add_DownloadStarting(Callback<ICoreWebView2DownloadStartingEventHandler>([alive](auto*, ICoreWebView2DownloadStartingEventArgs* args) -> HRESULT {
        args->put_Cancel(TRUE);
        if (const auto s = alive()) { s->message = tr(L"Pobieranie plików jest tu wyłączone."); s->repaint(); }
        return S_OK;
    }).Get(), &token);
    ComPtr<ICoreWebView2_24> notices;
    if (discord() && SUCCEEDED(web.As(&notices))) notices->add_NotificationReceived(Callback<ICoreWebView2NotificationReceivedEventHandler>([alive](auto*, ICoreWebView2NotificationReceivedEventArgs* args) -> HRESULT {
        args->put_Handled(TRUE); // Launchme shows it, not the system.
        const auto s = alive(); if (!s) return S_OK;
        LPWSTR raw = nullptr; args->get_SenderOrigin(&raw);
        ComPtr<ICoreWebView2Notification> notice;
        if (!discord_page::own(take(raw)) || FAILED(args->get_Notification(&notice)) || !notice) return S_OK;
        raw = nullptr; notice->get_Title(&raw); auto head = take(raw);
        raw = nullptr; notice->get_Body(&raw); auto body = take(raw);
        notice->ReportShown();
        if (head.size() > 160) head.resize(160);
        if (body.size() > 240) body.resize(240);
        if (!head.empty() && !IsWindowVisible(s->window) && s->options.notice) s->options.notice(head, body);
        return S_OK;
    }).Get(), &token);
    std::wstring served = L"https://launchme.invalid/*";
#ifdef LAUNCHME_UI_TEST
    if (!fixture.empty()) served = L"*";
#endif
    web->AddWebResourceRequestedFilter(served.c_str(), COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
    web->add_WebResourceRequested(Callback<ICoreWebView2WebResourceRequestedEventHandler>([alive](auto*, ICoreWebView2WebResourceRequestedEventArgs* args) -> HRESULT {
        const auto s = alive(); if (!s || !s->environment) return S_OK;
        ComPtr<ICoreWebView2WebResourceRequest> request;
        LPWSTR raw = nullptr;
        if (SUCCEEDED(args->get_Request(&request))) request->get_Uri(&raw);
        const auto address = take(raw);
#ifdef LAUNCHME_UI_TEST
        if (!s->fixture.empty() && !address.starts_with(start_page)) { s->respond(args, s->fixture); return S_OK; }
#endif
        if (address.starts_with(start_page)) s->respond(args, s->options.start ? s->options.start() : std::wstring{});
        return S_OK;
    }).Get(), &token);
    if (discord()) sampleEvery(sample_ms ? sample_ms : 3000);
}

void WebWindow::State::history() {
    if (!web) return;
    LPWSTR raw = nullptr; web->get_Source(&raw);
    if (auto now = take(raw); BrowserWindow::supportedUrl(now)) url = std::move(now);
    BOOL value = FALSE; web->get_CanGoBack(&value); can_back = value != FALSE;
    value = FALSE; web->get_CanGoForward(&value); can_forward = value != FALSE;
    repaint();
}

void WebWindow::State::sampleEvery(unsigned ms) { sample_ms = ms; if (window && web) SetTimer(window, sample_timer, ms, nullptr); }

void WebWindow::State::sample() {
    if (!web || !options.page || !discord_page::own(url)) return;
    script(discord_page::read(), [weak = weak_from_this()](std::string json) { if (const auto s = weak.lock(); s && !json.empty() && s->options.page) s->options.page(json); });
}

void WebWindow::State::script(const std::wstring& text, std::function<void(std::string)> done) {
    if (!web || status != Status::ready || text.empty()) { if (done) done({}); return; }
    web->ExecuteScript(text.c_str(), Callback<ICoreWebView2ExecuteScriptCompletedHandler>([done = std::move(done)](HRESULT hr, LPCWSTR json) -> HRESULT {
        if (done) done(SUCCEEDED(hr) && json ? text_encoding::utf8Lenient(std::wstring(json)) : std::string{});
        return S_OK;
    }).Get());
}

// ---- Typing: into the page, or into the address ---------------------------------------------------------------

void WebWindow::State::protocol(const wchar_t* method, const std::wstring& parameters) { if (web) web->CallDevToolsProtocolMethod(method, parameters.c_str(), nullptr); }

void WebWindow::State::pageKey(int code, const wchar_t* name, const wchar_t* text) {
    const std::wstring key = L"\"key\":\"" + std::wstring(name) + L"\",\"code\":\"" + name + L"\",\"windowsVirtualKeyCode\":" + std::to_wstring(code) + L",\"nativeVirtualKeyCode\":" + std::to_wstring(code);
    protocol(L"Input.dispatchKeyEvent", L"{\"type\":\"" + std::wstring(text ? L"keyDown" : L"rawKeyDown") + L"\"," + key + (text ? L",\"text\":\"" + std::wstring(text) + L"\"}" : std::wstring(L"}")));
    protocol(L"Input.dispatchKeyEvent", L"{\"type\":\"keyUp\"," + key + L"}");
}

void WebWindow::State::type(wchar_t character) {
    if (typing_address) { SendMessageW(field, WM_CHAR, character, 1); return; }
    protocol(L"Input.insertText", L"{\"text\":" + text_encoding::wide(json::quote(text_encoding::utf8(std::wstring(1, character)))) + L"}");
}
void WebWindow::State::erase() { if (typing_address) SendMessageW(field, WM_CHAR, VK_BACK, 1); else pageKey(VK_BACK, L"Backspace"); }
void WebWindow::State::caret(int by) {
    if (typing_address) SendMessageW(field, WM_KEYDOWN, by < 0 ? VK_LEFT : VK_RIGHT, 1);
    else pageKey(by < 0 ? VK_LEFT : VK_RIGHT, by < 0 ? L"ArrowLeft" : L"ArrowRight");
}
void WebWindow::State::enter() { if (typing_address) go(); else { pageKey(VK_RETURN, L"Enter", L"\\r"); keyboard(false); } }

void WebWindow::State::keyboard(bool open) {
    if (keys.open == open) return;
    if (open) osk::open(keys); else keys.open = false;
    resize();
}

void WebWindow::State::press(const osk::Key& key) {
    switch (key.kind) {
    case osk::Kind::character: type(osk::typed(keys, key.character)); keys.shift = false; break;
    case osk::Kind::space: type(L' '); break;
    case osk::Kind::shift: keys.shift = !keys.shift; break;
    case osk::Kind::layer: keys.symbols = !keys.symbols; osk::focus(keys, keys.row, keys.key); break;
    case osk::Kind::backspace: erase(); break;
    case osk::Kind::done: enter(); break;
    }
    repaint();
}

void WebWindow::State::address(bool open) {
    if (discord() || typing_address == open) return;
    typing_address = open;
    if (open) SetWindowTextW(field, url.starts_with(start_page) ? L"" : url.c_str());
    else keyboard(false);
    resize();
    if (open) {
#ifndef LAUNCHME_UI_TEST
        SetFocus(field);
#endif
        SendMessageW(field, EM_SETSEL, 0, -1);
        if (by_pad) keyboard(true);
    }
#ifndef LAUNCHME_UI_TEST
    else if (controller) controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
#endif
}

void WebWindow::State::go() {
    wchar_t typed[4096]{};
    GetWindowTextW(field, typed, 4096);
    const auto to = web_address::resolve(typed, web_address::engine(options.engine));
    address(false);
    if (!to.empty()) navigate(to);
}

// ---- What its buttons and keys do -----------------------------------------------------------------------------

void WebWindow::State::leave() {
    if (leaving || !window) return;
    leaving = true;
    releaseMouse();
    keys.open = typing_address = false;
    held_at = 0;
    KillTimer(window, hold_timer);
    const auto left = options.left;
    if (discord()) {
        hide();
        leaving = false;
    } else DestroyWindow(window);
    if (left) left();
}

void WebWindow::State::act(Button button) {
    const bool started = url.starts_with(start_page);
    switch (button) {
    case Button::back: if (web && can_back) web->GoBack(); break;
    case Button::forward: if (web && can_forward) web->GoForward(); break;
    case Button::reload:
        if (status == Status::missing_runtime) { if (options.external) options.external(runtime_page, true); }
        else if (status != Status::ready) initialize();
        else if (web) { message.clear(); web->Reload(); }
        break;
    case Button::home: address(false); navigate(start_page); break;
    case Button::address: address(true); break;
    case Button::star: if (options.keep && !started) { options.keep(url, title); repaint(); } break;
    case Button::outside: if (options.external && !started) options.external(url, true); break;
    case Button::leave: PostMessageW(window, leave_message, 0, 0); break;
    default: break;
    }
}

bool WebWindow::State::shortcut(UINT key) {
    const bool control = (GetKeyState(VK_CONTROL) & 0x8000) != 0, alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
    if (key == VK_ESCAPE && !discord() && !whole) { PostMessageW(window, leave_message, 0, 0); return true; } // Discord closes its own dialogs with it.
    if (control && key == 'W') { PostMessageW(window, leave_message, 0, 0); return true; }
    if (key == VK_F5) { act(Button::reload); return true; }
    if (discord()) return false;
    if (control && key == 'R') { act(Button::reload); return true; }
    if (control && key == 'L') { PostMessageW(window, address_message, 0, 0); return true; }
    if (control && key == 'D') { act(Button::star); return true; }
    if (alt && (key == VK_LEFT || key == VK_RIGHT)) { act(key == VK_LEFT ? Button::back : Button::forward); return true; }
    return false;
}

// Let go once the button is full: the game or the launcher under it gets no Esc of this press.
void WebWindow::State::holdEscape(bool down) {
    if (down) {
        if (held_at) return;
        held_at = GetTickCount64();
        SetTimer(window, hold_timer, 16, nullptr);
        return;
    }
    const bool full = held() >= 1;
    held_at = 0;
    KillTimer(window, hold_timer);
    repaint();
    if (full) PostMessageW(window, leave_message, 0, 0);
}

// ---- The pad --------------------------------------------------------------------------------------------------

void WebWindow::State::mouse(DWORD flags, DWORD data) {
#ifdef LAUNCHME_UI_TEST
    (void)flags; (void)data; // Tests never touch the real pointer.
#else
    INPUT input{}; input.type = INPUT_MOUSE; input.mi.dwFlags = flags; input.mi.mouseData = data;
    SendInput(1, &input, sizeof(input));
#endif
}

void WebWindow::State::movePointer() {
#ifndef LAUNCHME_UI_TEST
    POINT at{static_cast<LONG>(pointer_x), static_cast<LONG>(pointer_y)};
    ClientToScreen(window, &at);
    SetCursorPos(at.x, at.y);
#endif
}

void WebWindow::State::releaseMouse() { if (mouse_down) { mouse_down = false; mouse(MOUSEEVENTF_LEFTUP); } }

namespace {
float stick(int16_t value) {
    const float v = static_cast<float>(value) / 32767.0f, size = std::abs(v);
    return size < 0.18f ? 0.0f : std::copysign(std::pow((std::min(size, 1.0f) - 0.18f) / 0.82f, 1.9f), v);
}
}

void WebWindow::State::pad(const PadReading& reading, uint64_t now) {
    if (!window || !IsWindowVisible(window)) return;
    const float seconds = pad_at && now > pad_at ? std::min(0.05f, static_cast<float>(now - pad_at) / 1000.0f) : 0.0f;
    const bool first = !pad_at; // What is held as the window comes acts on nothing.
    pad_at = now;
    const WORD before = first ? reading.buttons : buttons, held = reading.buttons;
    buttons = held;
    const auto pressed = [&](WORD button) { return (held & button) && !(before & button); };
    const float lx = stick(reading.x), ly = stick(reading.y), rx = stick(reading.rx), ry = stick(reading.ry);
    if (!by_pad && ((held & ~before) || lx != 0 || ly != 0 || ry != 0)) { by_pad = true; resize(); }
    if (pressed(pad_guide)) { leave(); return; }

    // Up, Down, Left and Right: over the keyboard, else as arrows for the page.
    int dx = held & XINPUT_GAMEPAD_DPAD_LEFT ? -1 : held & XINPUT_GAMEPAD_DPAD_RIGHT ? 1 : 0;
    int dy = held & XINPUT_GAMEPAD_DPAD_UP ? -1 : held & XINPUT_GAMEPAD_DPAD_DOWN ? 1 : 0;
    if (keys.open && !dx && !dy) {
        if (std::abs(lx) > std::abs(ly)) dx = lx > 0.25f ? 1 : lx < -0.25f ? -1 : 0;
        else dy = ly > 0.25f ? -1 : ly < -0.25f ? 1 : 0;
    }
    if (!dx && !dy) repeat_at = 0;
    else if (first) repeat_at = now + 400;
    else if (const bool fresh = !repeat_at; fresh || now >= repeat_at) {
        repeat_at = now + (fresh ? 380 : 75);
        if (keys.open) { osk::move(keys, dx, dx ? 0 : dy); repaint(); }
        else if (dy) pageKey(dy < 0 ? VK_UP : VK_DOWN, dy < 0 ? L"ArrowUp" : L"ArrowDown");
        else pageKey(dx < 0 ? VK_LEFT : VK_RIGHT, dx < 0 ? L"ArrowLeft" : L"ArrowRight");
    }
    if (keys.open) {
        if (pressed(XINPUT_GAMEPAD_A)) press(osk::focused(keys));
        else if (pressed(XINPUT_GAMEPAD_X)) erase();
        else if (pressed(XINPUT_GAMEPAD_Y)) type(L' ');
        else if (pressed(XINPUT_GAMEPAD_LEFT_SHOULDER)) caret(-1);
        else if (pressed(XINPUT_GAMEPAD_RIGHT_SHOULDER)) caret(1);
        else if (pressed(XINPUT_GAMEPAD_START)) enter();
        else if (pressed(XINPUT_GAMEPAD_B)) { if (typing_address) address(false); else keyboard(false); }
        return;
    }
    if (lx != 0 || ly != 0) {
        const auto r = client();
        POINT real{};
#ifndef LAUNCHME_UI_TEST
        if (GetCursorPos(&real) && ScreenToClient(window, &real) && (std::abs(static_cast<float>(real.x) - pointer_x) > 2 || std::abs(static_cast<float>(real.y) - pointer_y) > 2)) {
            pointer_x = static_cast<float>(real.x); pointer_y = static_cast<float>(real.y); // The mouse moved it meanwhile.
        }
#endif
        (void)real;
        const float speed = static_cast<float>(r.bottom) * 1.35f * seconds;
        pointer_x = std::clamp(pointer_x + lx * speed, 0.0f, static_cast<float>(std::max<LONG>(0, r.right - 1)));
        pointer_y = std::clamp(pointer_y - ly * speed, 0.0f, static_cast<float>(std::max<LONG>(0, r.bottom - 1)));
        movePointer();
    }
    if (rx != 0 || ry != 0) {
        wheel += ry * 1900 * seconds; wheel_x += rx * 1900 * seconds;
        if (std::abs(wheel) >= 12) { mouse(MOUSEEVENTF_WHEEL, static_cast<DWORD>(static_cast<int>(wheel))); wheel -= std::trunc(wheel); }
        if (std::abs(wheel_x) >= 12) { mouse(MOUSEEVENTF_HWHEEL, static_cast<DWORD>(static_cast<int>(wheel_x))); wheel_x -= std::trunc(wheel_x); }
    }
    if (pressed(XINPUT_GAMEPAD_A)) { mouse_down = true; mouse(MOUSEEVENTF_LEFTDOWN); }
    else if (!(held & XINPUT_GAMEPAD_A) && mouse_down) { releaseMouse(); SetTimer(window, field_timer, 180, nullptr); } // A field of the page: its keyboard.
    if (pressed(XINPUT_GAMEPAD_B)) {
        if (whole) script(L"document.exitFullscreen()");
        else if (typing_address) address(false);
        else if (!discord() && can_back) act(Button::back);
        else leave();
    } else if (pressed(XINPUT_GAMEPAD_X)) keyboard(true);
    else if (pressed(XINPUT_GAMEPAD_Y)) { if (discord()) script(discord_page::press(discord_page::Press::microphone)); else address(true); }
    else if (discord()) return;
    else if (pressed(XINPUT_GAMEPAD_START)) act(Button::home);
    else if (pressed(XINPUT_GAMEPAD_LEFT_SHOULDER)) act(Button::back);
    else if (pressed(XINPUT_GAMEPAD_RIGHT_SHOULDER)) act(Button::forward);
}

void WebWindow::State::askField() {
    if (!by_pad || keys.open || typing_address) return;
    script(LR"JS((() => { let e = document.activeElement; while (e && e.shadowRoot && e.shadowRoot.activeElement) e = e.shadowRoot.activeElement;
return !!e && (e.isContentEditable || e.tagName === "TEXTAREA" || (e.tagName === "INPUT" && !/^(button|submit|reset|checkbox|radio|range|color|file|image|hidden)$/.test(e.type))); })())JS",
        [weak = weak_from_this()](std::string answer) { if (const auto s = weak.lock(); s && s->window && answer == "true") s->keyboard(true); });
}

// ---- The window -----------------------------------------------------------------------------------------------

LRESULT CALLBACK WebWindow::State::fieldProc(HWND field, UINT message, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
    if (message == WM_KEYDOWN) {
        if (wp == VK_RETURN || wp == VK_ESCAPE) { PostMessageW(GetParent(field), address_message, wp == VK_RETURN ? 1 : 2, 0); return 0; }
        if (wp == 'A' && (GetKeyState(VK_CONTROL) & 0x8000)) { SendMessageW(field, EM_SETSEL, 0, -1); return 0; }
    }
    if (message == WM_CHAR && (wp == VK_RETURN || wp == VK_ESCAPE || wp == 1)) return 0; // No beep.
    return DefSubclassProc(field, message, wp, lp);
}

LRESULT CALLBACK WebWindow::State::proc(HWND window, UINT message, WPARAM wp, LPARAM lp) {
    auto* s = reinterpret_cast<State*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        s = static_cast<State*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        s->window = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(s));
    }
    if (!s) return DefWindowProcW(window, message, wp, lp);
    const auto keep = s->weak_from_this().lock(); // Its owner may let it go inside a callback.
    switch (message) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: s->paint(); return 0;
    case WM_SIZE: if (wp != SIZE_MINIMIZED) s->resize(); return 0;
    case WM_MOVE: if (s->controller) s->controller->NotifyParentWindowPositionChanged(); return 0;
    case WM_DPICHANGED:
        if (const auto* r = reinterpret_cast<RECT*>(lp); s->options.placement == Placement::window) SetWindowPos(window, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        s->resize();
        return 0;
    case WM_ACTIVATE: if (LOWORD(wp) == WA_INACTIVE) { s->releaseMouse(); s->pad_at = 0; } break;
    case WM_SETFOCUS:
        if (s->typing_address) SetFocus(s->field);
        else if (s->controller) s->controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
        return 0;
    case WM_CTLCOLOREDIT: {
        const auto shade = [](uint32_t c) { return RGB(c >> 16 & 255, c >> 8 & 255, c & 255); };
        if (!s->field_ground) s->field_ground = CreateSolidBrush(shade(s->look().card));
        SetTextColor(reinterpret_cast<HDC>(wp), shade(s->look().ink));
        SetBkColor(reinterpret_cast<HDC>(wp), shade(s->look().card));
        return reinterpret_cast<LRESULT>(s->field_ground);
    }
    case WM_TIMER:
        if (wp == sample_timer) s->sample();
        else if (wp == hold_timer) {
#ifndef LAUNCHME_UI_TEST
            if (!(GetAsyncKeyState(VK_ESCAPE) & 0x8000) || GetForegroundWindow() != window) s->holdEscape(false);
#endif
            s->repaint();
        }
        else if (wp == field_timer) { KillTimer(window, field_timer); s->askField(); }
        return 0;
    case WM_MOUSEMOVE: {
        if (const int over = s->hit(GET_X_LPARAM(lp), GET_Y_LPARAM(lp)); over != s->hover) { s->hover = over; s->repaint(); }
        TRACKMOUSEEVENT tracking{sizeof(tracking), TME_LEAVE, window, 0};
        TrackMouseEvent(&tracking);
        return 0;
    }
    case WM_MOUSELEAVE: s->hover = -1; s->repaint(); return 0;
    case WM_LBUTTONUP: {
        const int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
        if (s->keys.open) {
            const auto at = s->keysLayout().hit(s->keys, static_cast<float>(x) / s->scale(), static_cast<float>(y) / s->scale());
            if (at[0] >= 0) { osk::focus(s->keys, at[0], at[1]); s->press(osk::focused(s->keys)); return 0; }
        }
        if (const int over = s->hit(x, y); over >= 0) s->act(static_cast<Button>(over));
        return 0;
    }
    case WM_KEYUP: if (wp == VK_ESCAPE && s->held_at) { s->holdEscape(false); return 0; } break;
    case WM_KEYDOWN: case WM_SYSKEYDOWN:
        if (wp == VK_ESCAPE && s->discord() && !s->docked() && !s->whole) { if (!(lp & (1LL << 30))) s->holdEscape(true); return 0; } // The page has no focus yet.
        if (s->shortcut(static_cast<UINT>(wp))) return 0; break;
    case leave_message: case WM_CLOSE: s->leave(); return 0;
    case address_message: if (wp == 0) s->address(true); else if (wp == 1) s->go(); else s->address(false); return 0;
    case WM_DESTROY: s->release(); s->window = nullptr; s->field = nullptr; s->status = Status::closed; return 0;
    }
    return DefWindowProcW(window, message, wp, lp);
}

void WebWindow::State::cover(HWND beside) {
    MONITORINFO monitor{sizeof(monitor)};
    GetMonitorInfoW(MonitorFromWindow(beside ? beside : window, MONITOR_DEFAULTTONEAREST), &monitor);
    const auto& all = monitor.rcMonitor;
    const auto& work = monitor.rcWork;
    if (!framed()) { SetWindowPos(window, nullptr, all.left, all.top, all.right - all.left, all.bottom - all.top, SWP_NOZORDER | SWP_NOACTIVATE); return; }
    const float dpi = static_cast<float>(GetDpiForWindow(beside ? beside : window)) / 96.0f;
    const LONG w = std::min<LONG>(static_cast<LONG>(1240 * dpi), work.right - work.left), h = std::min<LONG>(static_cast<LONG>(820 * dpi), work.bottom - work.top);
    SetWindowPos(window, nullptr, work.left + (work.right - work.left - w) / 2, work.top + (work.bottom - work.top - h) / 2, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
}

void WebWindow::State::hide() {
    if (whole) script(L"document.exitFullscreen()");
    ShowWindow(window, SW_HIDE);
    if (controller) controller->put_IsVisible(FALSE);
}

// The same page as a screen, a window or a part of the launcher's: Tryb TV and the desktop take it from each other.
void WebWindow::State::place(Placement placement, HWND owner) {
    if (GetWindow(window, GW_OWNER) == owner && options.placement == placement) return;
    if (IsWindowVisible(window)) hide(); // The taskbar reads the styles as it is shown.
    options.placement = placement;
    const LONG_PTR frame = placement == Placement::window ? WS_OVERLAPPEDWINDOW : WS_POPUP;
    SetWindowLongPtrW(window, GWL_STYLE, frame | WS_CLIPCHILDREN);
    SetWindowLongPtrW(window, GWL_EXSTYLE, docked() ? WS_EX_TOOLWINDOW : WS_EX_APPWINDOW);
    SetWindowLongPtrW(window, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(owner));
    const DWORD corners = docked() ? DWMWCP_ROUND : DWMWCP_DEFAULT;
    DwmSetWindowAttribute(window, DWMWA_WINDOW_CORNER_PREFERENCE, &corners, sizeof(corners));
    SetWindowPos(window, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    keys.open = by_pad = false;
}

void WebWindow::State::show(HWND beside) {
    const bool seen = IsWindowVisible(window) != FALSE;
    if (!seen) { cover(beside); pad_at = 0; }
    if (controller) controller->put_IsVisible(TRUE);
#ifdef LAUNCHME_UI_TEST
    ShowWindow(window, SW_SHOWNOACTIVATE); // Tests take no focus.
#else
    ShowWindow(window, IsIconic(window) ? SW_RESTORE : SW_SHOW);
    SetForegroundWindow(window);
    SetFocus(window);
#endif
    if (!seen) { const auto r = client(); pointer_x = static_cast<float>(r.right) * 0.5f; pointer_y = static_cast<float>(r.bottom) * 0.5f; }
    resize();
    sample();
}

WebWindow::WebWindow() = default;
WebWindow::~WebWindow() { close(); }

bool WebWindow::open(HWND beside, const std::wstring& url, const std::filesystem::path& profile, Options options, bool hidden) {
    const auto address = url.empty() ? std::wstring(start_page) : url;
    if (!BrowserWindow::supportedUrl(address) || !profile.is_absolute()) return false;
    if (isOpen()) {
        if (state_->options.kind != options.kind) return false;
        if (state_->status == Status::failed || state_->status == Status::missing_runtime) { state_->url = address; state_->initialize(); }
        else if (!url.empty() && !state_->discord()) state_->navigate(address);
        if (!hidden) { if (options.placement != Placement::docked) state_->place(options.placement, nullptr); state_->show(beside); }
        return true;
    }
    state_ = std::make_shared<State>();
    auto& s = *state_;
    s.options = std::move(options); s.url = address; s.profile = profile;
#ifdef LAUNCHME_UI_TEST
    s.fixture = test_html_;
#endif
    WNDCLASSW type{};
    type.lpfnWndProc = State::proc; type.hInstance = GetModuleHandleW(nullptr); type.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    type.lpszClassName = L"LaunchmeWebWindow"; type.hIcon = LoadIconW(type.hInstance, MAKEINTRESOURCEW(1));
    if (!RegisterClassW(&type) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) { state_.reset(); return false; }
    const auto name = (s.discord() ? std::wstring(L"Discord") : std::wstring(tr(L"Przeglądarka"))) + L" - Launchme";
    if (!CreateWindowExW(WS_EX_APPWINDOW, type.lpszClassName, name.c_str(), (s.options.placement == Placement::window ? WS_OVERLAPPEDWINDOW : WS_POPUP) | WS_CLIPCHILDREN, 0, 0, 1280, 720, nullptr, nullptr, type.hInstance, &s)) { state_.reset(); return false; }
    BOOL dark = !s.options.light;
    DwmSetWindowAttribute(s.window, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    if (!s.discord()) {
        s.field = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL, 0, 0, 10, 10, s.window, nullptr, type.hInstance, nullptr);
        SendMessageW(s.field, EM_LIMITTEXT, 4000, 0);
        SetWindowSubclass(s.field, State::fieldProc, 1, 0);
    }
    s.cover(beside);
    if (!hidden) s.show(beside);
    s.initialize();
    return true;
}
void WebWindow::show(HWND beside) { if (isOpen()) state_->show(beside); }
void WebWindow::dock(HWND owner, const RECT& place) {
    if (!isOpen()) return;
    auto& s = *state_;
    s.place(Placement::docked, owner);
    const bool seen = IsWindowVisible(s.window) != FALSE;
    RECT now{};
    if (seen && GetWindowRect(s.window, &now) && EqualRect(&now, &place)) return;
    if (!seen && s.controller) s.controller->put_IsVisible(TRUE);
    SetWindowPos(s.window, nullptr, place.left, place.top, place.right - place.left, place.bottom - place.top, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    if (!seen) { s.pad_at = 0; s.pointer_x = static_cast<float>(place.right - place.left) * 0.5f; s.pointer_y = static_cast<float>(place.bottom - place.top) * 0.5f; s.resize(); s.sample(); }
}
void WebWindow::hide() { if (const auto keep = state_; shown()) keep->hide(); }
void WebWindow::leave() { if (const auto keep = state_; isOpen()) keep->leave(); }
void WebWindow::close() {
    if (!state_) return;
    const auto keep = std::move(state_);
    state_.reset();
    keep->options.left = {}; keep->options.page = {}; keep->options.notice = {};
    if (keep->window) DestroyWindow(keep->window); else keep->release();
}
bool WebWindow::isOpen() const { return state_ && state_->window; }
bool WebWindow::shown() const { return isOpen() && IsWindowVisible(state_->window); }
bool WebWindow::owns(HWND window) const { return isOpen() && window && (window == state_->window || IsChild(state_->window, window)); }
HWND WebWindow::handle() const { return state_ ? state_->window : nullptr; }
WebWindow::Status WebWindow::status() const { return state_ ? state_->status : Status::closed; }
void WebWindow::pad(const PadReading& reading, uint64_t now) { if (const auto keep = state_; isOpen()) keep->pad(reading, now); }
void WebWindow::run(const std::wstring& script, std::function<void(std::string)> done) { if (isOpen()) state_->script(script, std::move(done)); else if (done) done({}); }
void WebWindow::sampleEvery(unsigned ms) { if (isOpen() && state_->sample_ms != ms) state_->sampleEvery(ms); }
#ifdef LAUNCHME_UI_TEST
bool WebWindow::keyboardForTest() const { return state_ && state_->keys.open; }
std::wstring WebWindow::urlForTest() const { return state_ ? state_->url : std::wstring{}; }
#endif
#endif
