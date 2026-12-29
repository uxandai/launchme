#pragma once
// A page of the web over the whole screen (in desktop mode in a window of its own, or docked in the library's place): Launchme's browser, and Discord's
// official web client, which goes on behind the launcher or a game once it is left. Driven by the pad: the left stick moves
// the pointer, A clicks, the right stick scrolls, X brings a keyboard. Windows only (WebView2); the reader of articles is
// BrowserWindow. All methods and callbacks run on the UI thread.
#ifdef _WIN32
#include "../platform/game_controllers.hpp"
#include "../net/web_address.hpp"

#include <Windows.h>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>

class WebWindow {
public:
    enum class Kind { browser, discord };
    enum class Placement { whole, window, docked }; // docked: over the launcher's own window, without a frame or a toolbar.
    enum class Status { closed, starting, ready, missing_runtime, failed };
    struct Options {
        Kind kind = Kind::browser;
        bool light = false;
        Placement placement = Placement::whole;
        uint32_t accent = 0xeeeeee;
        std::string engine;                                          // web_address::engines
        std::function<std::wstring()> start;                         // The browser's start page.
        std::function<bool(const std::wstring&)> kept;               // Whether a page is on it.
        std::function<void(const std::wstring&, const std::wstring&)> keep; // Its star pressed: an address and a title.
        std::function<void()> left;                                  // The player went back: closed (browser) or hidden (Discord).
        std::function<void(const std::wstring&, bool system)> external; // A link that belongs elsewhere; `system`: the computer's own browser.
        std::function<void(const std::string&)> page;                // Discord: what its page shows (discord_page::parse).
        std::function<void(const std::wstring&, const std::wstring&)> notice; // Discord: its notification.
    };
    WebWindow();
    ~WebWindow();
    WebWindow(const WebWindow&) = delete;
    WebWindow& operator=(const WebWindow&) = delete;
    // On `beside`'s screen. `hidden`: working, not shown.
    bool open(HWND beside, const std::wstring& url, const std::filesystem::path& profile, Options options, bool hidden = false);
    void show(HWND beside);
    void dock(HWND owner, const RECT& place); // Where the launcher has its page (screen pixels); shown without taking the focus.
    void hide();    // Out of sight, its page goes on; no `left`.
    void leave();   // As its own button.
    void close();   // The page ends; no `left`.
    bool isOpen() const;
    bool shown() const;
    bool owns(HWND window) const;
    HWND handle() const;
    Status status() const;
    void pad(const PadReading& reading, uint64_t now);
    // A script of discord_page; the answer as JSON ("" when there is no page).
    void run(const std::wstring& script, std::function<void(std::string)> done = {});
    void sampleEvery(unsigned ms); // Discord: how often its page is read.
#ifdef LAUNCHME_UI_TEST
    void testPage(std::wstring html) { test_html_ = std::move(html); } // Served for every address.
    bool captureForTest(const std::filesystem::path& file);            // The window as painted, without the page.
    bool keyboardForTest() const;
    std::wstring urlForTest() const;
#endif

private:
    struct State;
    std::shared_ptr<State> state_;
#ifdef LAUNCHME_UI_TEST
    std::wstring test_html_;
#endif
};
#endif
