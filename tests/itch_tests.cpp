#include "../src/store/itch.hpp"

#include <iostream>

int main() {
    using namespace itch;

    // 1. Paginated owned-keys fetch + upload selection + download URL redirect.
    {
        auto mock = [](const HttpCall& call) -> HttpResponse {
            HttpResponse r;
            if (call.url.find(L"owned-keys?page=1") != std::wstring::npos) {
                r.status = 200;
                const std::string b = R"({"per_page":2,"owned_keys":[
                    {"id":10,"game":{"id":100,"title":"Celeste","url":"https://m.itch.io/celeste","p_windows":true,"p_linux":true}},
                    {"id":11,"game":{"id":101,"title":"A Short Hike","url":"https://a.itch.io/hike","traits":["p_windows"]}}
                ]})";
                r.body.assign(b.begin(), b.end());
            } else if (call.url.find(L"owned-keys?page=2") != std::wstring::npos) {
                r.status = 200;
                const std::string b = R"({"per_page":2,"owned_keys":[
                    {"id":12,"game":{"id":102,"title":"Signalis Demo","url":"https://s.itch.io/sig","p_linux":true}}
                ]})";
                r.body.assign(b.begin(), b.end());
            } else if (call.url.find(L"/games/100/uploads") != std::wstring::npos) {
                r.status = 200;
                const std::string b = R"({"uploads":[
                    {"id":501,"filename":"celeste-ost.zip","size":1000,"p_windows":true,"p_linux":true},
                    {"id":502,"filename":"celeste-win64.zip","size":50000,"p_windows":true},
                    {"id":503,"filename":"celeste-linux-x86_64.tar.gz","size":48000,"p_linux":true}
                ]})";
                r.body.assign(b.begin(), b.end());
            } else if (call.url.find(L"/uploads/502/download") != std::wstring::npos) {
                r.status = 302;
                r.location = L"https://cdn.itch.io/signed/celeste-win64.zip";
            } else if (call.url.find(L"/profile/game-sessions") != std::wstring::npos) {
                r.status = 403;
                const std::string b = R"({"errors":["scope denied"]})";
                r.body.assign(b.begin(), b.end());
            }
            return r;
        };

        ApiError err;
        const auto owned = fetchOwnedGames("key-123", err, mock);
        if (!err.ok() || owned.size() != 3 || owned[0].title != L"Celeste" || !owned[1].p_windows) return 1;

        const auto uploads = fetchUploads("key-123", 100, 10, err, mock);
        if (!err.ok() || uploads.size() != 3) return 2;

        const auto win_best = selectBestUpload(uploads, GameSystem::windows);
        const auto lin_best = selectBestUpload(uploads, GameSystem::gnu_linux);
        if (!win_best || win_best->id != 502) return 3;
        if (!lin_best || lin_best->id != 503) return 4;
        // No macOS build here: Windows', through Wine; never the Linux one or the soundtrack.
        const auto mac_best = selectBestUpload(uploads, GameSystem::mac);
        if (!mac_best || mac_best->id != 502) return 7;
        auto more = uploads;
        more.push_back({504, L"lost-frost-osx.zip", L"", 900, false, false, true, {}, {}});
        if (selectBestUpload(more, GameSystem::mac)->id != 504 || uploadScore(more.back(), GameSystem::gnu_linux) > 0) return 8;

        const auto dl = resolveDownloadUrl("key-123", 502, 10, err, mock);
        if (!err.ok() || dl != L"https://cdn.itch.io/signed/celeste-win64.zip") return 5;

        // 403 on game-sessions sets scope_denied without unauthorized!
        const bool ok_sess = recordGameSession("key-123", 100, 1800, err, mock);
        if (ok_sess || !err.scope_denied || err.unauthorized) return 6;
    }

    // 2. Invalid key -> 401 unauthorized.
    {
        auto bad_mock = [](const HttpCall&) -> HttpResponse {
            HttpResponse r; r.status = 401; return r;
        };
        ApiError err;
        fetchOwnedGames("bad-key", err, bad_mock);
        if (!err.unauthorized || err.scope_denied) return 10;
    }

    std::cout << "itch.io store API tests passed\n";
    return 0;
}
