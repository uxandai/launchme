#pragma once
// What is typed in the browser's address field: an address, or words to search for. Pure.
#include "url_encoding.hpp"

#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace web_address {
struct Engine { const char* id; const wchar_t* name; const wchar_t* address; };
inline constexpr std::array<Engine, 4> engines{{
    {"google", L"Google", L"https://www.google.com/search?q="},
    {"duckduckgo", L"DuckDuckGo", L"https://duckduckgo.com/?q="},
    {"bing", L"Bing", L"https://www.bing.com/search?q="},
    {"startpage", L"Startpage", L"https://www.startpage.com/sp/search?query="},
}};
inline const Engine& engine(std::string_view id) {
    const auto found = std::find_if(engines.begin(), engines.end(), [&](const Engine& one) { return id == one.id; });
    return found == engines.end() ? engines.front() : *found;
}
inline std::wstring resolve(std::wstring_view typed, const Engine& search) {
    const auto first = typed.find_first_not_of(L" \t"), last = typed.find_last_not_of(L" \t");
    if (first == typed.npos) return {};
    const std::wstring text(typed.substr(first, last - first + 1));
    std::wstring lower = text;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](wchar_t c) { return c >= L'A' && c <= L'Z' ? static_cast<wchar_t>(c - L'A' + L'a') : c; });
    if (lower.starts_with(L"https://") || lower.starts_with(L"http://")) return text;
    const auto host = lower.substr(0, lower.find_first_of(L"/?#"));
    const auto name = host.substr(0, host.find(L':'));
    const auto dot = name.rfind(L'.');
    const bool spaced = text.find_first_of(L" \t") != text.npos;
    const bool address = !spaced && dot != name.npos && dot > 0 && dot + 2 < name.size() && name.front() != L'.' &&
                         std::all_of(name.begin(), name.end(), [](wchar_t c) { return (c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9') || c == L'.' || c == L'-' || c > 127; });
    const bool number = !spaced && !name.empty() && std::count(name.begin(), name.end(), L'.') == 3 && std::all_of(name.begin(), name.end(), [](wchar_t c) { return (c >= L'0' && c <= L'9') || c == L'.'; });
    if (name == L"localhost" || number) return L"http://" + text; // The home network's own pages.
    if (address) return L"https://" + text;
    return std::wstring(search.address) + url_encoding::component(std::wstring_view(text));
}
// The host as a person reads it.
inline std::wstring site(std::wstring_view url) {
    auto from = url.find(L"://");
    if (from != url.npos) url.remove_prefix(from + 3);
    url = url.substr(0, url.find_first_of(L"/?#"));
    if (url.starts_with(L"www.")) url.remove_prefix(4);
    return std::wstring(url);
}

// The pages kept on the start page: "address|name" in the settings.
struct Bookmark { std::wstring url, name; bool operator==(const Bookmark&) const = default; };
inline const std::vector<Bookmark>& suggested() {
    static const std::vector<Bookmark> pages{{L"https://www.youtube.com/", L"YouTube"}, {L"https://www.twitch.tv/", L"Twitch"}, {L"https://www.reddit.com/r/gaming/", L"Reddit"},
                                             {L"https://www.pcgamingwiki.com/", L"PCGamingWiki"}, {L"https://www.wikipedia.org/", L"Wikipedia"}};
    return pages;
}
std::wstring startPage(const std::vector<Bookmark>& pages, const Engine& search, uint32_t accent, bool light);
}
