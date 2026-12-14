// The assistant's downloads (src/net/companion_assets.hpp): the release manifest, the hosts a download may
// reach, a pack installed from a ZIP (its digest checked, unpacked beside its folder and swapped in,
// recorded), an update told by its digest, and packs that are refused. The transport is a stand-in that
// copies a local file: nothing reaches GitHub.
#include "../src/net/companion_assets.hpp"
#include "../src/net/http.hpp"
#include "../src/platform/file_io.hpp"
#include "../src/platform/updater.hpp"
#include "../src/platform/zip_archive.hpp"
#ifdef _WIN32
#include <Windows.h>
#else
#include <unistd.h>
#endif
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
namespace ca = companion_assets;

std::filesystem::path makeZip(const std::filesystem::path& file, const std::vector<std::pair<std::string, std::string>>& entries) {
    zip_archive::Writer zip;
    check(zip.open(file), "zip open");
    for (const auto& [name, bytes] : entries) check(zip.add(name, bytes), "zip add");
    check(zip.finish(), "zip finish");
    return file;
}
ca::Entry entryFor(const std::filesystem::path& zip, ca::Pack pack, std::wstring name) {
    return {std::string(ca::packId(pack)), std::move(name), std::filesystem::file_size(zip), updater::sha256File(zip)};
}
// The transport: the "release" is a folder; the URL's file name is looked up in it.
ca::Download localRelease(const std::filesystem::path& folder, int* calls = nullptr) {
    return [=](const std::wstring& url, const std::filesystem::path& partial, uint64_t total, const std::function<bool()>&,
               const std::function<void(uint64_t)>& progress, const std::function<bool(std::wstring_view)>& allowed) {
        if (calls) ++*calls;
        if (!allowed(url)) return DownloadError::invalid_response;
        const auto source = folder / std::filesystem::path(url.substr(url.rfind(L'/') + 1));
        std::error_code ec;
        if (!std::filesystem::copy_file(source, partial, std::filesystem::copy_options::overwrite_existing, ec)) return DownloadError::network;
        progress(total / 2);
        progress(total);
        return DownloadError::none;
    };
}
}

// `--live` (by hand, never in ctest): the published release, read and installed the way launchme does it.
int live(const std::filesystem::path& root) {
    auto url = ca::assetUrl(ca::manifest_file);
    std::optional<ca::Manifest> manifest;
    for (int hop = 0; hop < 4 && !manifest; ++hop) {
        const auto reply = httpGet(url, L"Accept: application/json, application/octet-stream\r\n", 256 * 1024);
        if (!reply.location.empty() && reply.status >= 300 && reply.status < 400) { check(ca::allowedUrl(reply.location), "redirect allowed"); url = reply.location; continue; }
        check(reply.status == 200, "manifest status");
        manifest = ca::parseManifest({reinterpret_cast<const char*>(reply.body.data()), reply.body.size()});
    }
    check(manifest.has_value(), "manifest parsed");
    for (const auto pack : ca::all_packs) {
        const auto* entry = ca::find(*manifest, pack);
        check(entry != nullptr, "pack listed");
        uint64_t got = 0;
        const auto result = ca::install(root, pack, *entry, httpDownload, [] { return false; }, [&](uint64_t bytes) { got = bytes; });
        std::wcout << entry->file << L": " << static_cast<int>(result) << L", " << got << L" bytes\n";
        check(result == ca::Result::ok && got == entry->size, "live install");
    }
    check(std::filesystem::exists(root / L"memory" / L"model.onnx") && std::filesystem::exists(root / L"memory" / L"onnxruntime.dll"), "memory pack unpacked");
    check(std::filesystem::exists(root / L"characters"), "characters unpacked");
    return 0;
}

int main(int argc, char** argv) {
#ifdef _WIN32
    const auto pid = std::to_wstring(GetCurrentProcessId());
#else
    const auto pid = std::to_wstring(getpid());
#endif
    const auto root = std::filesystem::temp_directory_path() / (L"launchme-companion-assets-" + pid);
    struct Cleanup { std::filesystem::path root; ~Cleanup() { std::error_code ec; std::filesystem::remove_all(root, ec); } } cleanup{root};
    if (argc > 1 && std::string_view(argv[1]) == "--live") {
        try { live(root / L"live"); } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
        std::cout << "companion assets live ok\n";
        return 0;
    }
    try {
        // The manifest: good entries kept, bad ones (no digest, an unsafe file name, no size, a repeat) dropped.
        const std::string sha(64, 'a');
        const auto manifest = ca::parseManifest(R"({"packs":[
            {"id":"characters","file":"companion-characters-1.zip","size":100,"sha256":")" + sha + R"("},
            {"id":"memory-win-x64","file":"companion-memory-win-x64-1.zip","size":200,"sha256":")" + sha + R"("},
            {"id":"memory-linux-x64","file":"../evil.zip","size":10,"sha256":")" + sha + R"("},
            {"id":"bad-sha","file":"a.zip","size":10,"sha256":"XYZ"},
            {"id":"no-size","file":"b.zip","sha256":")" + sha + R"("},
            {"id":"characters","file":"again.zip","size":5,"sha256":")" + sha + R"("}]})");
        check(manifest && manifest->size() == 2, "manifest keeps only valid entries");
        check(ca::find(*manifest, ca::Pack::characters) && ca::find(*manifest, ca::Pack::characters)->size == 100, "characters entry");
        check(!ca::parseManifest("not json") && !ca::parseManifest(R"({"files":[]})"), "a document without packs is refused");

        // Only the release and GitHub's asset hosts.
        check(ca::allowedUrl(ca::assetUrl(L"companion-characters-1.zip")), "the release itself");
        check(ca::allowedUrl(L"https://release-assets.githubusercontent.com/github-production-release-asset/1/x?sig=1"), "GitHub's asset host");
        check(!ca::allowedUrl(L"https://github.com/someone/else/releases/download/companion-assets/x.zip"), "another repository");
        check(!ca::allowedUrl(L"http://github.com/uxandai/launchme/releases/download/companion-assets/x.zip"), "plain HTTP");
        check(!ca::allowedUrl(L"https://example.com/x.zip"), "another host");

        // Installed: unpacked, recorded, its progress reported; nothing installed before.
        const auto release = root / L"release";
        std::filesystem::create_directories(release);
        const auto store = root / L"assets";
        check(ca::installed(store).empty() && !ca::has(store, {}, ca::Pack::characters), "nothing at first");
        const auto first = makeZip(release / L"companion-characters-1.zip", {{"akane/costume_00/cool.webp", "RIFF0000WEBPfirst"}, {"akane/costume_00/smile.webp", "RIFF0000WEBPsmile"}});
        const auto v1 = entryFor(first, ca::Pack::characters, L"companion-characters-1.zip");
        int calls = 0;
        uint64_t last = 0;
        check(ca::install(store, ca::Pack::characters, v1, localRelease(release, &calls), [] { return false; }, [&](uint64_t got) { last = got; }) == ca::Result::ok, "install");
        check(calls == 1 && last == v1.size, "downloaded once, progress to the end");
        auto done = ca::installed(store);
        check(ca::has(store, done, ca::Pack::characters) && done["characters"] == v1.sha256, "recorded");
        check(file_io::readText(ca::spriteFile(store, "akane", "costume_00", "cool"), 1024) == "RIFF0000WEBPfirst", "unpacked where pictures are looked up");
        check(!std::filesystem::exists(store / L"characters.new") && !std::filesystem::exists(store / L"characters.old"), "no leftovers");

        // An update: the manifest's digest differs from the installed one; installing it replaces the folder.
        const auto second = makeZip(release / L"companion-characters-2.zip", {{"akane/costume_00/cool.webp", "RIFF0000WEBPsecond"}});
        const auto v2 = entryFor(second, ca::Pack::characters, L"companion-characters-2.zip");
        check(!ca::newer({v1}, done, ca::Pack::characters) && ca::newer({v2}, done, ca::Pack::characters), "an update is a different digest");
        check(!ca::newer({v2}, done, ca::Pack::memory), "a pack never installed is not an update");
        check(ca::install(store, ca::Pack::characters, v2, localRelease(release), {}, [](uint64_t) {}) == ca::Result::ok, "update");
        check(file_io::readText(ca::spriteFile(store, "akane", "costume_00", "cool"), 1024) == "RIFF0000WEBPsecond", "the new pictures");
        check(!std::filesystem::exists(ca::spriteFile(store, "akane", "costume_00", "smile")), "the old folder is gone");
        check(ca::installed(store)["characters"] == v2.sha256, "the update recorded");

        // Refused: a digest that does not match (the install keeps what was there), a ZIP that would leave its folder.
        auto wrong = v1; wrong.sha256 = std::string(64, 'b');
        check(ca::install(store, ca::Pack::characters, wrong, localRelease(release), {}, [](uint64_t) {}) == ca::Result::invalid, "a wrong digest is refused");
        check(ca::installed(store)["characters"] == v2.sha256 && file_io::readText(ca::spriteFile(store, "akane", "costume_00", "cool"), 1024) == "RIFF0000WEBPsecond",
              "a refused pack leaves the installed one");
        // The writer refuses such a name, so the ZIP is made with "aa/" and renamed in its bytes (the CRC covers the data only).
        const auto evil = makeZip(release / L"companion-memory-win-x64-1.zip", {{"aa/outside.txt", "x"}});
        {
            auto bytes = file_io::readText(evil, 1024 * 1024);
            for (size_t at = bytes.find("aa/outside.txt"); at != std::string::npos; at = bytes.find("aa/outside.txt", at)) bytes.replace(at, 3, "../");
            std::ofstream(evil, std::ios::binary | std::ios::trunc).write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        }
        check(ca::install(store, ca::Pack::memory, entryFor(evil, ca::Pack::memory, L"companion-memory-win-x64-1.zip"), localRelease(release), {}, [](uint64_t) {}) == ca::Result::invalid,
              "an entry outside its folder is refused");
        check(!std::filesystem::exists(store / L"outside.txt") && !ca::has(store, ca::installed(store), ca::Pack::memory), "nothing written outside");
        // No network: the pack stays missing, the error says so.
        check(ca::install(store, ca::Pack::memory, entryFor(first, ca::Pack::memory, L"missing.zip"), localRelease(release), {}, [](uint64_t) {}) == ca::Result::network,
              "a failed download is a network failure");
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
    std::cout << "companion assets ok\n";
    return 0;
}
