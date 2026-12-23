// Konfiguracja emulacji's core: which release file an emulator is, its installation, RetroArch's cores, the folders
// and the player's BIOS files found by checksum (also in a ZIP) and copied where emulators look. No network.
#include "../src/library/emulator_setup.hpp"
#include "../src/library/recomp_catalog.hpp"
#include "../src/platform/atomic_file.hpp"
#include "../src/platform/file_io.hpp"
#include "../src/platform/hashing.hpp"
#include "../src/platform/zip_archive.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <set>

namespace fs = std::filesystem;
#define CHECK(condition) do { if (!(condition)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition); return 1; } } while (false)

namespace {
void put(const fs::path& file, std::string_view bytes) {
    std::error_code ec; fs::create_directories(file.parent_path(), ec);
    std::ofstream(file, std::ios::binary | std::ios::trunc).write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}
HttpResponse reply(std::string_view text) { HttpResponse out; out.status = 200; out.body.assign(text.begin(), text.end()); return out; }

// By hand, with a network: `emulator_setup_tests --live <new folder> [emulator…]` asks every project for its newest file on
// each system and installs the named ones for this computer. Nothing outside the folder is written.
int live(const fs::path& folder, std::vector<std::wstring> wanted) {
    using emulator_install::System;
    const auto services = recomp::systemServices([] { return false; }, [](const recomp::Progress&) {});
    for (const auto& source : emulator_install::sources())
        for (const auto system : {System::windows, System::gnu_linux, System::mac}) {
            if (!emulator_install::available(source.id, system)) continue;
            const auto app = emulator_install::resolve(source.id, system, services.fetch);
            const auto* build = !app ? nullptr : system == System::windows ? &app->windows : system == System::mac ? &app->mac : &app->gnu;
            std::printf("%-12ls %d %s\n", std::wstring(source.id).c_str(), static_cast<int>(system), build ? (build->tag + "  " + build->file + (build->sha256.empty() ? "" : "  sha256")).c_str() : "NONE");
        }
    if (wanted.empty()) return 0;
    emulator_setup::Plan plan;
    plan.system = recomp::hostSystem(); plan.arm = true;
    plan.base = folder / "Emulation"; plan.roms = plan.base / "roms"; plan.config = folder / "config";
    plan.environment.windows = plan.system == System::windows;
    plan.environment.home = plan.environment.documents = folder / "home"; plan.environment.app_data = plan.environment.local_app_data = folder / "home" / "data";
    plan.emulators = std::move(wanted);
    plan.cores = {L"snes9x_libretro", L"mgba_libretro"};
    const auto result = emulator_setup::run(plan, recomp::systemServices, [] { return false; }, [](const auto&) {});
    for (const auto& [id, error] : result.emulators) std::printf("%ls: %d\n", id.c_str(), static_cast<int>(error));
    for (const auto& [id, program] : emulator_setup::installed(plan.config)) std::printf("%ls: %s\n", id.c_str(), program.string().c_str());
    std::printf("cores missing: %zu\n", result.cores_missing);
    return 0;
}
}

int main(int argc, char** argv) {
    using emulator_install::System;
    if (argc > 2 && std::string_view(argv[1]) == "--live") {
        std::vector<std::wstring> wanted;
        for (int i = 3; i < argc; ++i) wanted.push_back(fs::path(argv[i]).wstring());
        return live(argv[2], std::move(wanted));
    }
    const auto root = fs::temp_directory_path() / ("launchme-emusetup-" + std::to_string(atomic_file::detail::processId()));
    std::error_code ec;
    fs::remove_all(root, ec);

    // The release's file: the plain one, not its debug build.
    CHECK(emulator_install::pick("xemu-*-windows-x86_64.zip", {"xemu-0.8-dbg-windows-x86_64.zip", "xemu-0.8-windows-x86_64.zip", "xemu-0.8-macos-universal.zip"}) == "xemu-0.8-windows-x86_64.zip");
    CHECK(emulator_install::pick("nothing-*.zip", {"a.zip"}).empty());
    for (const auto& source : emulator_install::sources()) CHECK(emulators::find(source.id) && !source.windows.empty() && source.page.starts_with(L"https://"));
    CHECK(!emulator_install::available(L"xenia", System::mac) && emulator_install::available(L"xenia", System::windows));
    CHECK(emulator_install::coreUrl(L"snes9x_libretro", System::mac, true) == L"https://buildbot.libretro.com/nightly/apple/osx/arm64/latest/snes9x_libretro.dylib.zip");
    CHECK(emulator_install::coreUrl(L"../x", System::windows, false).empty());

    std::vector<std::wstring> asked;
    const std::string digest(64, 'c');
    const auto fetch = [&](const std::wstring& url) {
        asked.push_back(url);
        if (url.find(L"dolphin-emu.org") != url.npos)
            return reply(R"J({"shortrev":"2612","artifacts":[{"system":"Windows x64","url":"https://dl.dolphin-emu.org/releases/2612/dolphin-2612-x64.7z"},{"system":"macOS (ARM/Intel Universal)","url":"https://evil.example/d.dmg"}]})J");
        if (url.find(L"buildbot") != url.npos) return reply(R"(<a href="/stable/1.9.14/">1.9.14</a><a href="/stable/1.22.2/">1.22.2</a><a href="/stable/1.7.5/">1.7.5</a>)");
        return reply(R"J({"tag_name":"v0.8","assets":[{"name":"melonDS-1.1-windows-x86_64.zip","size":12000000,"digest":"sha256:)J" + digest + R"J("},{"name":"melonDS-1.1-macOS-universal.zip","size":9000000},{"name":"melonDS-1.1-appimage-x86_64.zip","size":9000000}]})J");
    };
    const auto dolphin = emulator_install::resolve(L"dolphin", System::windows, fetch);
    CHECK(dolphin && dolphin->windows.url == L"https://dl.dolphin-emu.org/releases/2612/dolphin-2612-x64.7z" && dolphin->windows.tag == "2612");
    CHECK(!emulator_install::resolve(L"dolphin", System::mac, fetch)); // Only from the project's own server.
    const auto retroarch = emulator_install::resolve(L"retroarch", System::windows, fetch);
    CHECK(retroarch && retroarch->version == "1.22.2" && retroarch->windows.url == L"https://buildbot.libretro.com/stable/1.22.2/windows/x86_64/RetroArch.7z");
    const auto melon = emulator_install::resolve(L"melonds", System::windows, fetch);
    CHECK(melon && melon->windows.file == "melonDS-1.1-windows-x86_64.zip" && melon->windows.sha256 == digest && melon->windows.tag == "v0.8" && melon->size == "12 MB");
    const auto rolling = emulator_install::resolve(L"duckstation", System::mac, [&](const std::wstring&) { return reply(R"J({"tag_name":"latest","assets":[{"name":"duckstation-mac-release.zip","size":3,"digest":"sha256:)J" + digest + R"J("}]})J"); });
    CHECK(rolling && rolling->mac.tag == "latest-cccccccccccc" && rolling->mac.url == L"https://github.com/stenzek/duckstation/releases/download/latest/duckstation-mac-release.zip"); // One tag for every version.
    CHECK(!emulator_install::resolve(L"eden", System::windows, fetch)); // Not offered.

    // Every known file is well formed, each checksum once.
    std::set<std::string_view> sums;
    for (const auto& file : emulation_bios::known()) CHECK(file.md5.size() == 32 && file.size && sums.insert(file.md5).second && emulation_bios::identify(file.md5) == &file);
    CHECK(!emulation_bios::identify("d41d8cd98f00b204e9800998ecf8427e"));

    // Only files of a known size are read; one of that size with other bytes is not taken.
    const auto& scph = *std::find_if(emulation_bios::known().begin(), emulation_bios::known().end(), [](const auto& file) { return file.system == "psx"; });
    put(root / "downloads" / "deep" / "renamed.dat", std::string(scph.size, 'x'));
    std::string ps3(21 * 1024 * 1024, '\0'); ps3.replace(0, 8, std::string("SCEUF\0\0\0", 8));
    put(root / "downloads" / "PS3UPDAT.PUP", ps3);
    ps3[7] = 1; put(root / "downloads" / "PSP2UPDAT.PUP", ps3);
    put(root / "downloads" / "small.pup", "SCEUF");
    size_t told = 0;
    auto found = emulation_bios::search({root / "downloads", root / "none"}, {}, [&](size_t) { ++told; });
    CHECK(found.files.empty() && found.firmware.size() == 2 && !found.stopped);
    CHECK(emulation_bios::firmwareSystem(root / "downloads" / "PS3UPDAT.PUP") == "ps3" && emulation_bios::firmwareSystem(root / "downloads" / "PSP2UPDAT.PUP") == "psvita");
    CHECK(emulation_bios::search({root / "downloads"}, [] { return true; }).stopped);

    // What is copied is what was recognised: a file changed since is left alone.
    emulation_bios::Known mine{"psx", "scph5501.bin", 4, {}};
    const auto sum = hashing::bytesHex(hashing::Algorithm::md5, std::span(reinterpret_cast<const uint8_t*>("bios"), 4));
    mine.md5 = sum;
    put(root / "own" / "a.bin", "bios"); put(root / "own" / "b.bin", "nope");
    {
        zip_archive::Writer zip;
        CHECK(zip.open(root / "own" / "pack.zip") && zip.add("in/a.bin", std::string_view("bios")) && zip.finish());
    }
    const emulation_bios::Place duck{root / "duck" / "bios", {"psx"}}, pcsx{root / "pcsx" / "bios", {"ps2"}};
    CHECK(emulation_bios::collect({{&mine, root / "own" / "b.bin", {}}}, root / "lib", {duck}) == 0 && !fs::exists(root / "lib" / "scph5501.bin"));
    CHECK(emulation_bios::collect({{&mine, root / "own" / "pack.zip", "in/a.bin"}}, root / "lib", {duck, pcsx}) == 1);
    CHECK(file_io::readText(root / "duck" / "bios" / "scph5501.bin", 100) == "bios" && fs::exists(root / "lib" / "scph5501.bin") && !fs::exists(root / "pcsx"));

    // The whole run with a computer of its own: an emulator, RetroArch with a core, the folders, the files.
    emulation_scan::Environment computer;
    computer.windows = true; computer.registry = false; computer.home = root / "home"; computer.app_data = root / "home" / "Roaming"; computer.local_app_data = root / "home" / "Local";
    const auto setup = emulation_scan::load(computer, {}, {});
    emulator_setup::Plan plan;
    plan.system = System::windows; plan.base = root / "Emulation"; plan.roms = plan.base / "roms"; plan.config = root / "config";
    plan.environment.windows = true; plan.environment.home = computer.home; plan.environment.documents = computer.home / "Documents"; plan.environment.app_data = computer.app_data; plan.environment.local_app_data = computer.local_app_data;
    plan.emulators = {L"retroarch", L"duckstation", L"melonds"};
    plan.cores = {L"snes9x_libretro", L"gone_libretro"};
    plan.folders = emulator_setup::folders(plan.emulators, setup.rules);
    CHECK(std::find(plan.folders.begin(), plan.folders.end(), L"psx") != plan.folders.end() && std::find(plan.folders.begin(), plan.folders.end(), L"snes") != plan.folders.end());
    CHECK(std::find(plan.folders.begin(), plan.folders.end(), L"ps2") == plan.folders.end() && std::find(plan.folders.begin(), plan.folders.end(), L"sfc") == plan.folders.end());
    CHECK(std::set<std::wstring>(plan.folders.begin(), plan.folders.end()).size() == plan.folders.size());
    plan.bios = {{&mine, root / "own" / "a.bin", {}}};
    int events = 0;
    const emulator_setup::MakeServices make = [&](std::function<bool()> cancelled, std::function<void(const recomp::Progress&)> progress) {
        recomp::Services services;
        services.cancelled = cancelled; services.progress = progress; services.now = [] { return int64_t{7}; };
        services.free_space = [](const fs::path&) { return std::optional<uint64_t>(1ull << 40); };
        services.fetch = [&](const std::wstring& url) {
            if (url.find(L"duckstation") != url.npos) return reply(R"J({"tag_name":"v5","assets":[{"name":"duckstation-windows-x64-release.zip","size":3}]})J");
            if (url.find(L"melonDS") != url.npos) { HttpResponse none; none.status = 404; return none; } // Taken down.
            return fetch(url);
        };
        services.download = [&](const std::wstring& url, const fs::path& file, const std::function<void(uint64_t)>& done) {
            if (url.find(L"gone_libretro") != url.npos) return false;
            std::error_code made; fs::create_directories(file.parent_path(), made);
            zip_archive::Writer zip;
            const bool core = url.find(L"snes9x") != url.npos;
            if (!zip.open(file) || !zip.add(core ? "snes9x_libretro.dll" : "duckstation-qt-x64-ReleaseLTCG.exe", std::string_view("program")) || !zip.finish()) return false;
            done(3); return true;
        };
        services.unpack = [](const fs::path&, const fs::path& folder) { put(folder / "RetroArch-Win64" / "retroarch.exe", "program"); return true; };
        return services;
    };
    auto result = emulator_setup::run(plan, make, [] { return false; }, [&](const emulator_setup::Event&) { ++events; });
    CHECK(result.emulators.at(L"duckstation") == recomp::Error::none && result.emulators.at(L"retroarch") == recomp::Error::none && result.emulators.at(L"melonds") == recomp::Error::unavailable);
    CHECK(result.cores_missing == 1 && result.bios == 1 && result.folders && !result.cancelled && events > 5);
    const auto own = emulator_setup::installed(plan.config);
    CHECK(own.size() == 2 && own.at(L"retroarch").filename() == L"retroarch.exe");
    const auto duck_home = own.at(L"duckstation").parent_path(), retro_home = own.at(L"retroarch").parent_path();
    CHECK(fs::exists(duck_home / "portable.txt") && fs::exists(duck_home / "bios" / "scph5501.bin"));
    CHECK(fs::exists(retro_home / "cores" / "snes9x_libretro.dll") && fs::exists(retro_home / "system" / "scph5501.bin"));
    CHECK(fs::exists(plan.roms / "snes") && fs::exists(plan.base / "bios" / "scph5501.bin"));

    // The next scan finds them before anything else, with their consoles' cores.
    computer.own = own;
    const auto after = emulation_scan::load(computer, plan.roms, {});
    const auto* psx = after.forSystem(L"psx");
    CHECK(psx && after.emulatorFor(*psx) && after.emulatorFor(*psx)->id == L"duckstation" && after.emulatorFor(*psx)->via == emulators::Via::launchme);
    const auto* snes = after.forSystem(L"snes");
    CHECK(snes && !emulation_scan::coreMissing(*snes, after) && emulation_scan::core(*snes, after) == retro_home / "cores" / "snes9x_libretro.dll");

    // Again: nothing newer, so nothing is downloaded; stopped: said so.
    plan.emulators = {L"duckstation"}; plan.cores.clear();
    CHECK(emulator_setup::run(plan, make, [] { return false; }, [](const auto&) {}).emulators.at(L"duckstation") == recomp::Error::none);
    CHECK(emulator_setup::run(plan, make, [] { return true; }, [](const auto&) {}).cancelled);

    // RetroDECK: its folder from its settings, itself before the consoles' other emulators.
    emulation_scan::Environment deck;
    deck.windows = false; deck.registry = false; deck.home = root / "deck"; deck.app_data = root / "deck" / ".config"; deck.local_app_data = root / "deck" / ".local" / "share";
    const auto deck_roms = root / "deck" / "retrodeck" / "roms";
    put(deck_roms / "snes" / "Gra.sfc", "x");
    put(deck.home / ".var/app/net.retrodeck.retrodeck/config/retrodeck/retrodeck.json", "{\"paths\":{\"roms_path\":\"" + deck_roms.generic_string() + "\"}}");
    const auto paths = emulation_scan::resolve(deck, {});
    CHECK(paths.origin == L"RetroDECK" && paths.roms == deck_roms.lexically_normal());

    fs::remove_all(root, ec);
    std::puts("Emulator setup tests passed");
    return 0;
}
