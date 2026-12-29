// The browser's and Discord's window (src/ui/web_window.hpp) with the live sites, hidden: what loads, and whether Discord's
// page is still the one discord_page.cpp reads. Signs in nowhere: web_window_probe <empty folder>, a new profile inside.
#include "../src/net/discord_page.hpp"
#include "../src/ui/web_window.hpp"

#include <fstream>
#include <iostream>
#include <objbase.h>

namespace {
bool wait(const std::function<bool()>& done, DWORD timeout = 40000) {
    for (const auto end = GetTickCount64() + timeout; GetTickCount64() < end; Sleep(10)) {
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&message); DispatchMessageW(&message); }
        if (done()) return true;
    }
    return false;
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 2 && argc != 3) { std::cerr << "web_window_probe <empty folder> [Discord's address]\n"; return 2; }
    const std::filesystem::path folder = std::filesystem::absolute(argv[1]);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    int failures = 0;
    {
        WebWindow discord;
        WebWindow::Options options;
        options.kind = WebWindow::Kind::discord;
        std::string last;
        options.page = [&](const std::string& json) { last = json; };
        options.external = [](const std::wstring& url, bool) { std::wcout << L"elsewhere: " << url << L"\n"; };
        discord.open(nullptr, argc == 3 ? argv[2] : discord_page::home, folder / L"discord", options, true);
        discord.sampleEvery(500);
        const bool login = wait([&] { const auto state = discord_page::parse(last); return state && state->page == discord_page::Page::login; });
        std::cout << "Discord: status " << static_cast<int>(discord.status()) << ", read " << last << (login ? ": its sign-in\n" : ": not recognised\n");
        std::string page;
        discord.run(L"location.pathname + ' | ' + document.title + ' | ' + document.body.innerText.slice(0, 300) + ' | ' + navigator.userAgent + ' | ' + document.body.className", [&](std::string answer) { page = std::move(answer); });
        wait([&] { return !page.empty(); }, 5000);
        std::cout << "its page: " << page << "\n";
        failures += !login;
    }
    {
        WebWindow browser;
        WebWindow::Options options;
        options.start = [] { return web_address::startPage(web_address::suggested(), web_address::engines.front(), 0x5b8cff, false); };
        std::ofstream(folder / L"start.html", std::ios::binary) << "\xEF\xBB\xBF" << [&] { const auto page = options.start(); std::string out; for (const wchar_t c : page) { if (c < 128) out += static_cast<char>(c); else out += "&#" + std::to_string(static_cast<unsigned>(c)) + ";"; } return out; }();
        const auto title = [&](const wchar_t* url, const char* expected) {
            std::string heard;
            browser.close();
            browser.open(nullptr, url, folder / L"web", options, true);
            uint64_t asked = 0;
            const bool there = wait([&] {
                if (GetTickCount64() - asked > 500) { asked = GetTickCount64(); browser.run(L"document.title", [&](std::string answer) { heard = std::move(answer); }); }
                return heard.find(expected) != std::string::npos;
            });
            std::cout << "Browser: " << heard << (there ? "\n" : ": not the page\n");
            failures += !there;
        };
        title(L"", "arka");
        title(L"https://www.wikipedia.org/", "Wikipedia");
        browser.close();
        wait([] { return false; }, 300);
    }
    CoUninitialize();
    return failures ? 1 : 0;
}
