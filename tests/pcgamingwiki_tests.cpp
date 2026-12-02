#include "../src/net/pcgamingwiki.hpp"
#include "../src/platform/unix_time.hpp"

#include <filesystem>
#include <iostream>

int main() {
    using namespace pcgamingwiki;

    // 1. Wikitext parsing of bare technical facts.
    const std::string wiki = R"(
{{Infobox game
|engine = [[Unreal Engine 5]]
}}
{{Video
|hdr = true
|ultrawide = hackable
|high frame rate = always on
}}
{{Input
|controller support = limited
}}
{{API
|direct3d versions = 12
|vulkan versions = 1.3
}}
{{Game data/saves|Windows|%LOCALAPPDATA%\MyGame\Saved}}
)";
    const auto facts = parseWikitext(wiki, 42, L"Sample Game");
    if (facts.hdr != Support::full || facts.ultrawide != Support::with_fix ||
        facts.high_fps != Support::full || facts.controller != Support::limited) return 1;
    if (facts.engine != L"Unreal Engine 5" || facts.direct3d != L"12" || facts.vulkan != L"1.3") return 2;
    if (facts.save_folders.size() != 1 || facts.save_folders[0].platform != L"Windows") return 3;
    const auto chips = factChips(facts);
    if (chips.size() != 5 || chips[0] != L"HDR" || chips[1] != L"Ultrawide (fix)") return 4;

    // 2. End-to-end fetch with mock transport + 14-day cache reuse.
    const auto cache = std::filesystem::temp_directory_path() / L"launchme-pcgw-test.json";
    std::error_code ec;
    std::filesystem::remove(cache, ec);
    int calls = 0;
    auto transport = [&](const std::wstring& url) -> HttpResponse {
        ++calls;
        HttpResponse r;
        r.status = 200;
        std::string payload;
        if (url.find(L"cargoquery") != std::wstring::npos) {
            payload = R"({"cargoquery":[{"title":{"Page":"Cyberpunk 2077","PageID":"991"}}]})";
        } else {
            payload = R"({"parse":{"pageid":991,"wikitext":{"*":"|hdr = true\n|ultrawide = true\n|engine = [[REDengine 4]]\n"}}})";
        }
        r.body.assign(payload.begin(), payload.end());
        return r;
    };
    const auto fetched = fetch(1091500, L"Cyberpunk 2077", cache, transport);
    if (!fetched || fetched->hdr != Support::full || fetched->engine != L"REDengine 4" || calls != 2) return 5;

    // Second fetch hits local cache with 0 HTTP calls.
    const auto cached = fetch(1091500, L"Cyberpunk 2077", cache, transport);
    std::filesystem::remove(cache, ec);
    if (!cached || cached->engine != L"REDengine 4" || calls != 2) return 6;

    std::cout << "PCGamingWiki tests passed\n";
    return 0;
}
