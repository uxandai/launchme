// The RomM client (src/library/romm.hpp) against a made-up server: addresses and codes, pairing, the list and
// its kept copy, games in one file, in a folder and in several files, and what goes wrong on the way.
#include "../src/library/romm.hpp"
#include "../src/platform/file_io.hpp"
#include "../src/platform/zip_archive.hpp"

#include <fstream>
#include <iostream>

namespace {
namespace fs = std::filesystem;
HttpResponse answer(uint32_t status, std::string_view text) {
    HttpResponse reply; reply.status = status; reply.body.assign(text.begin(), text.end()); return reply;
}

int run() {
    using romm::Error;
    if (romm::normalizedAddress(L" nas:8080/ ") != L"http://nas:8080" || romm::normalizedAddress(L"192.168.1.5:80") != L"http://192.168.1.5:80") return 1;
    if (romm::normalizedAddress(L"roms.example.com/romm/") != L"https://roms.example.com/romm" || romm::normalizedAddress(L"HTTPS://a.b") != L"https://a.b") return 2;
    for (const auto* bad : {L"", L"   ", L"ftp://nas", L"http://", L"http://me:secret@nas", L"nas/?a=1", L"a b", L":8080"}) if (!romm::normalizedAddress(bad).empty()) return 3;
    if (romm::normalizedCode(L" js7z-awzw ") != "JS7ZAWZW" || !romm::normalizedCode(L"js7").empty() || !romm::normalizedCode(L"żółw1234").empty()) return 4;
    const romm::Server server{L"http://nas:8080", "rmm_abc"};
    const auto kept = romm::unpack(romm::pack(server));
    if (kept.address != server.address || kept.token != server.token || romm::unpack(L"").connected() || romm::unpack(L"rmm_abc").connected()) return 5;

    // Names from the server never leave their folder.
    if (romm::safeFile(L"../../etc/passwd") != L"_.._etc_passwd" || romm::safeFile(L"a/b\\c:d.gba") != L"a_b_c_d.gba" || !romm::safeFile(L"..").empty() ||
        !romm::safeFile(L"con.zip").empty() || romm::safeFile(L"Kometa (Europe).gba") != L"Kometa (Europe).gba" || romm::safeFile(L"x. ") != L"x") return 6;

    if (romm::systemNames({1, "psx", "ps", L"PlayStation"}).front() != L"psx" || romm::systemNames({1, "switch-2", "ns2", L""}).front() != L"switch2" ||
        romm::systemNames({1, "genesis", "genesis", L""}) != std::vector<std::wstring>{L"megadrive", L"genesis"}) return 7;

    const auto root = fs::temp_directory_path() / "launchme-romm";
    std::error_code ec; fs::remove_all(root, ec); fs::create_directories(root);
    const auto packed = root / "packed.zip";
    {
        zip_archive::Writer writer;
        if (!writer.open(packed) || !writer.add("Rejs (Disc 1).chd", "one") || !writer.add("Rejs (Disc 2).chd", "two2") ||
            !writer.add("Rejs (Europe).m3u", "Rejs (Disc 1).chd\nRejs (Disc 2).chd") || !writer.finish()) return 8;
    }
    const auto evil = root / "evil.zip";
    {
        zip_archive::Writer writer;
        if (writer.open(root / "refused.zip") && writer.add("../outside.txt", "out")) return 9; // Ours does not write such a one.
        zip_archive::Writer other;
        if (!other.open(evil) || !other.add("aa/outside.txt", "out") || !other.finish()) return 9;
        auto bytes = file_io::readText(evil, 4096);
        for (size_t at; (at = bytes.find("aa/outside.txt")) != bytes.npos;) bytes.replace(at, 2, "..");
        std::ofstream(evil, std::ios::binary | std::ios::trunc) << bytes;
    }
    std::vector<std::wstring> asked;
    std::wstring code_answer = L"good";
    bool authorized = true, reject = false, broken = false, use_evil = false;
    romm::Services services;
    services.call = [&](const std::wstring& url, const std::wstring& headers, const std::string* body, size_t) {
        asked.push_back(url);
        const auto path = url.substr(url.find(L"/", 8));
        if (path == L"/api/heartbeat") {
            if (headers.find(L"Authorization") != headers.npos) authorized = false; // The key stays out of what needs none.
            return url.starts_with(L"http://other") ? answer(200, "<html>") : answer(200, R"J({"SYSTEM":{"VERSION":"5.5.2"}})J");
        }
        if (path == L"/api/client-tokens/exchange") return body && *body == R"J({"code":"JS7ZAWZW"})J" ? answer(200, R"J({"raw_token":"rmm_new"})J") : answer(404, R"J({"detail":"Invalid"})J");
        if (reject) return answer(401, "{}");
        if (headers.find(L"Authorization: Bearer rmm_abc\r\n") == headers.npos) authorized = false;
        if (path == L"/api/platforms") return answer(200, R"J([{"id":1,"slug":"gba","fs_slug":"gba","name":"Game Boy Advance","display_name":"GBA"},{"id":2,"slug":"psx","fs_slug":"ps","name":"PlayStation"},{"id":0}])J");
        if (path.starts_with(L"/api/roms?")) return broken ? answer(200, R"J({"items":[{)J") : answer(200, R"J({"items":[
            {"id":4,"platform_id":2,"fs_name":"Rejs (Europe)","name":"Rejs","fs_size_bytes":7,"url_cover":"https://images.example/r.jpg","path_cover_large":""},
            {"id":1,"platform_id":1,"fs_name":"Kometa.gba","name":"kometa","fs_size_bytes":5,"path_cover_large":"/assets/romm/resources/roms/1/big.png?ts=1","updated_at":"2026-01-02"},
            {"id":5,"platform_id":2,"fs_name":"Sam (Europe)","name":null,"fs_name_no_tags":"Sam","fs_size_bytes":3,"url_cover":"http://plain.example/a.jpg"},
            {"id":6,"platform_id":1,"fs_name":"gone.gba","name":"Gone","missing_from_fs":true},{"id":1,"platform_id":1,"fs_name":"twice.gba","name":"Twice"},{"id":7,"platform_id":1,"fs_name":"..","name":"Bad"}]})J");
        if (path == L"/api/roms/1") return answer(200, R"J({"files":[{"file_name":"Kometa.gba","file_size_bytes":5}]})J");
        if (path == L"/api/roms/4") return answer(200, R"J({"has_multiple_files":true,"files":[{"file_name":"Rejs (Disc 1).chd","file_size_bytes":3},{"file_name":"Rejs (Disc 2).chd","file_size_bytes":4}]})J");
        if (path == L"/api/roms/5") return answer(200, R"J({"has_nested_single_file":true,"files":[{"file_name":"sam.chd","file_size_bytes":3}]})J");
        if (path == L"/assets/romm/resources/roms/1/big.png?ts=1") return answer(200, "\x89PNG" + std::string(300, 'x'));
        return answer(404, "{}");
    };
    std::string bytes = "hello";
    services.download = [&](const std::wstring& url, const std::wstring& headers, const fs::path& file, uint64_t, const std::function<bool(uint64_t)>& arrived) {
        asked.push_back(url);
        if (headers != L"Authorization: Bearer rmm_abc\r\n") authorized = false;
        if (!arrived(2)) return HttpResponse{};
        if (url.find(L"/api/roms/4/") != url.npos) fs::copy_file(use_evil ? evil : packed, file, fs::copy_options::overwrite_existing);
        else std::ofstream(file, std::ios::binary) << bytes;
        return answer(200, "");
    };

    romm::Server paired;
    if (romm::pair(L"http://nas:8080", "JS7ZAWZW", paired, services) != Error::none || paired.token != "rmm_new" || paired.address != L"http://nas:8080") return 10;
    if (romm::pair(L"http://nas:8080", "WRONG123", paired, services) != Error::code) return 11;
    asked.clear();
    if (romm::pair(L"http://other", "JS7ZAWZW", paired, services) != Error::not_romm || asked.size() != 1) return 12; // The code is not given to a stranger.

    romm::Library library;
    if (romm::fetch(server, library, services) != Error::none || library.version != "5.5.2" || library.platforms.size() != 2 || library.roms.size() != 3) return 13;
    if (library.roms[0].name != L"kometa" || library.roms[1].name != L"Rejs" || library.roms[2].name != L"Sam" || library.platforms[0].name != L"GBA") return 14;
    if (library.roms[0].cover != "romm:/assets/romm/resources/roms/1/big.png?ts=1" || library.roms[1].cover != "https://images.example/r.jpg" || !library.roms[2].cover.empty()) return 15;
    const auto text = romm::serialize(library, server);
    const auto again = romm::parse(text, server);
    if (!again || again->roms.size() != 3 || again->roms[0].cover != library.roms[0].cover || again->roms[1].size != 7 || again->platforms[1].folder != "ps") return 16;
    if (romm::parse(text, {L"http://elsewhere", "t"}) || romm::parse("{", server) || text.find("rmm_") != text.npos) return 17;
    broken = true;
    if (romm::fetch(server, library, services) != Error::damaged || library.roms.size() != 3) return 18; // What was read before stays.
    broken = false; reject = true;
    if (romm::fetch(server, library, services) != Error::refused) return 19;
    reject = false;
    if (romm::picture(server, library.roms[0].cover, services).size() != 304 || !romm::picture(server, "romm:/nothing.png", services).empty() || !romm::picture(server, "https://x/y.png", services).empty()) return 20;

    // One file, one file in its folder, several files.
    const auto never = [] { return false; };
    uint64_t told = 0;
    const auto gba = root / "roms" / "gba", psx = root / "roms" / "psx";
    asked.clear();
    if (romm::download(server, library.roms[0], gba, services, never, [&](const romm::Progress& value) { told = value.total; }) != Error::none || told != 5) return 21;
    if (file_io::readText(gba / "Kometa.gba", 100) != "hello" || fs::exists(gba / ".launchme-romm") || asked.back() != L"http://nas:8080/api/roms/1/content/Kometa.gba") return 22;
    if (romm::download(server, library.roms[1], psx, services, never, {}) != Error::none || asked.back() != L"http://nas:8080/api/roms/4/content/Rejs%20%28Europe%29") return 23;
    if (file_io::readText(psx / "Rejs (Europe)" / "Rejs (Disc 2).chd", 100) != "two2" || !fs::exists(psx / "Rejs (Europe)" / "Rejs (Europe).m3u") || fs::exists(psx / ".launchme-romm")) return 24;
    bytes = "sam";
    if (romm::download(server, library.roms[2], psx, services, never, {}) != Error::none || file_io::readText(psx / "Sam (Europe)" / "sam.chd", 100) != "sam") return 25;

    // A short file, a stop half way and an archive that reaches out leave nothing behind.
    fs::remove_all(gba); fs::remove_all(psx);
    bytes = "hell";
    if (romm::download(server, library.roms[0], gba, services, never, {}) != Error::damaged || fs::exists(gba / "Kometa.gba") || fs::exists(gba / ".launchme-romm")) return 26;
    int checks = 0;
    if (romm::download(server, library.roms[0], gba, services, [&] { return ++checks > 0; }, {}) != Error::cancelled || fs::exists(gba / "Kometa.gba")) return 27;
    use_evil = true;
    if (romm::download(server, library.roms[1], psx, services, never, {}) != Error::damaged || fs::exists(root / "roms" / "outside.txt") || fs::exists(psx / "outside.txt") ||
        fs::exists(psx / ".launchme-romm") || fs::exists(psx / "Rejs (Europe)")) return 28;
    romm::Rom gone; gone.id = 99; gone.file = L"x.gba";
    if (romm::download(server, gone, gba, services, never, {}) != Error::missing) return 29;
    if (!authorized) return 30;
    fs::remove_all(root, ec);
    return 0;
}
}
int main() {
    const int result = run();
    if (result) std::cerr << "romm_tests failed at " << result << '\n';
    return result;
}
