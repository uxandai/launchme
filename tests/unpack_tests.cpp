// Native builds from the stores: unpacking (links, permissions, paths that try to leave the folder), GOG's
// Linux installers and macOS packages, itch.io's installation from upload to removal. No network.
#include "../src/library/unpack.hpp"
#include "../src/platform/atomic_file.hpp"
#include "../src/platform/helper_process.hpp"
#include "../src/platform/text_encoding.hpp"
#include "../src/platform/zip_archive.hpp"
#include "../src/store/gog_install.hpp"
#include "../src/store/itch_install.hpp"
#include "../src/store/store_updates.hpp"

#include <cstdint>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <unistd.h>

namespace fs = std::filesystem;
namespace {
void check(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
const unpack::Cancel running = [] { return false; };
std::string text(const fs::path& file) { std::ifstream in(file, std::ios::binary); return {std::istreambuf_iterator<char>(in), {}}; }
void write(const fs::path& file, std::string_view bytes) { fs::create_directories(file.parent_path()); std::ofstream(file, std::ios::binary) << bytes; }
bool startable(const fs::path& file) { return (fs::status(file).permissions() & fs::perms::owner_exec) != fs::perms::none; }

// A stored (uncompressed) ZIP written by hand: names, modes and links as Info-ZIP on Unix records them.
struct Item { std::string name, bytes; uint32_t mode = 0100644; };
std::string zip(const std::vector<Item>& items) {
    const auto crc = [](std::string_view bytes) {
        uint32_t value = ~0u;
        for (const unsigned char byte : bytes) { value ^= byte; for (int i = 0; i < 8; ++i) value = value >> 1 ^ (value & 1 ? 0xEDB88320u : 0); }
        return ~value;
    };
    std::string out, directory;
    const auto put = [](std::string& to, uint64_t value, int size) { for (int i = 0; i < size; ++i) to += static_cast<char>(value >> (8 * i)); };
    for (const auto& item : items) {
        const auto offset = out.size();
        std::string common;
        put(common, 20, 2); put(common, 0, 2); put(common, 0, 2); put(common, 0, 4); put(common, crc(item.bytes), 4);
        put(common, item.bytes.size(), 4); put(common, item.bytes.size(), 4); put(common, item.name.size(), 2); put(common, 0, 2);
        put(out, 0x04034b50, 4); out += common; out += item.name; out += item.bytes;
        put(directory, 0x02014b50, 4); put(directory, 3 << 8 | 30, 2); directory += common;
        put(directory, 0, 2); put(directory, 0, 2); put(directory, 0, 2); put(directory, static_cast<uint64_t>(item.mode) << 16, 4); put(directory, offset, 4);
        directory += item.name;
    }
    const auto start = out.size();
    out += directory;
    put(out, 0x06054b50, 4); put(out, 0, 4); put(out, items.size(), 2); put(out, items.size(), 2); put(out, directory.size(), 4); put(out, start, 4); put(out, 0, 2);
    return out;
}

void archives(const fs::path& root) {
    const std::vector<Item> game{{"data/", "", 040755}, {"data/noarch/start.sh", "#!/bin/sh\n", 0100755}, {"data/noarch/gameinfo", "Test Game\n1.0\n"},
                                 {"data/noarch/game/lib/libx.so.1", "library"}, {"data/noarch/game/lib/libx.so", "libx.so.1", 0120777}, {"scripts/config.lua", "installer's"}};
    write(root / "gog_test.sh", "#!/bin/sh\n# makeself and its archive\nexit 0\n" + std::string(4000, 'x') + zip(game));
    const auto folder = root / "linux";
    fs::create_directories(folder);
    check(unpack::zip(root / "gog_test.sh", "data/noarch/", folder, running), "an archive behind a script");
    check(startable(folder / "start.sh") && !startable(folder / "gameinfo"), "programs stay startable, others do not become so");
    check(fs::is_symlink(folder / "game/lib/libx.so") && text(folder / "game/lib/libx.so") == "library", "links stay links");
    check(!fs::exists(folder / "scripts") && !fs::exists(folder / "config.lua"), "only the game's part");
    int bad = 0;
    for (const auto& item : std::vector<Item>{{"../outside", "x"}, {"/outside", "x"}, {"a/../../outside", "x"}, {"link", "../outside", 0120777}, {"link", "/etc/passwd", 0120777}}) {
        const auto place = root / ("bad" + std::to_string(++bad));
        fs::create_directories(place);
        write(root / "bad.zip", zip({item}));
        check(!unpack::zip(root / "bad.zip", {}, place, running) && !fs::exists(root / "outside"), "nothing leaves the folder");
    }
    fs::create_directories(root / "stopped");
    check(!unpack::zip(root / "gog_test.sh", {}, root / "stopped", [] { return true; }), "cancelled");
    // An update: new files replace old ones, the player's own stay.
    write(root / "new/game/data", "2"); write(root / "old/game/data", "1"); write(root / "old/game/save", "mine");
    check(unpack::merge(root / "new", root / "old") && text(root / "old/game/data") == "2" && text(root / "old/game/save") == "mine", "merge");
}

void application(const fs::path& bundle) {
    write(bundle / "Contents/Info.plist", "<plist><dict><key>CFBundleExecutable</key><string>game</string><key>CFBundleName</key><string>Test Game</string></dict></plist>");
    write(bundle / "Contents/MacOS/game", std::string("\xCF\xFA\xED\xFE\x0C\x00\x00\x01", 8));
    fs::permissions(bundle / "Contents/MacOS/game", fs::perms::owner_all);
}

void packages(const fs::path& root) {
    // GOG's: the application's inside under package.pkg/Scripts/payload, no .app folder.
    application(root / "expanded/package.pkg/Scripts/payload");
    fs::create_directories(root / "apps");
    check(unpack::applications(root / "expanded", root / "apps", "setup_test") && fs::exists(root / "apps/Test Game.app/Contents/MacOS/game"), "an application without its folder");
    application(root / "plain/x.pkg/Payload/Other.app");
    check(unpack::applications(root / "plain", root / "apps", "setup") && fs::exists(root / "apps/Other.app/Contents"), "an ordinary package");
    fs::create_directories(root / "none");
    check(!unpack::applications(root / "none", root / "apps", "setup"), "no application");
}

void gogNative(const fs::path& root) {
    if constexpr (hostGameSystem() == GameSystem::windows) return;
    const auto config = root / "config";
    setenv("LAUNCHME_CONFIG_DIR", config.c_str(), 1);
    gog::InstallRequest request{"123", "native_en", root / "downloads", root / "Games" / "GOG-123", 0, L"1.2", hostGameSystem()};
    fs::path installer;
    if constexpr (hostGameSystem() == GameSystem::mac) {
        installer = root / "setup_test.pkg";
        application(root / "scripts/payload");
        write(root / "scripts/postinstall", "#!/bin/sh\ntouch '" + (root / "ran").string() + "'\n");
        fs::permissions(root / "scripts/postinstall", fs::perms::owner_all);
        const auto built = helper_process::run("/usr/bin/pkgbuild", root, {L"--nopayload", L"--identifier", L"test.launchme", L"--scripts", (root / "scripts").wstring(), installer.wstring()}, {}, running);
        check(built.ok, "pkgbuild");
    } else installer = root / "gog_test.sh";
    const auto operations = gog::nativeInstallOperations();
    check(!operations.prepare || operations.prepare(request) == gog::InstallError::none, "a native build needs no Wine");
    check(operations.execute(installer, request, running) == gog::InstallError::none, "unpacked without running the installer");
    check(!fs::exists(root / "ran") && !fs::exists(request.install_directory.parent_path() / ".launchme-gog-123"), "no script ran, nothing left behind");
    check(operations.detect(request), "found in its folder");
    const auto game = gog::nativeGame(request.install_directory);
    check(!game.program.empty() && game.name == L"Test Game" && startable(game.program), "its program and name");
    const auto remembered = store_updates::readGogInstalled(config, "123");
    check(remembered && remembered->variant == "native_en" && remembered->version == "1.2", "its version, for updates");
    check(!gog::uninstallOwn(config, "123", root / "Games") && !gog::uninstallOwn(config, "124", request.install_directory), "another folder or game is refused");
    check(gog::uninstallOwn(config, "123", request.install_directory) && !fs::exists(request.install_directory) && fs::exists(root / "Games"), "removed, its parent kept");
    check(!gog::ownInstall(config, "123", request.install_directory), "forgotten");
}

void itchInstall(const fs::path& root) {
    std::vector<itch::Upload> uploads;
    itch::Upload music, native, windows;
    music.id = 1; music.filename = L"game-ost.zip"; music.size = 5; music.p_windows = music.p_osx = music.p_linux = true;
    windows.id = 2; windows.filename = L"game-win.zip"; windows.size = 5; windows.p_windows = true;
    native.id = 3; native.filename = L"game-native.zip"; native.p_osx = hostGameSystem() == GameSystem::mac; native.p_linux = !native.p_osx;
    std::string elf("\x7f" "ELF\x02\x01\x01\x00", 8);
    const std::string mach("\xCF\xFA\xED\xFE\x0C\x00\x00\x01", 8);
    const auto bytes = native.p_osx ? zip({{"Test.app/Contents/Info.plist", "<plist><dict><key>CFBundleExecutable</key><string>t</string></dict></plist>"}, {"Test.app/Contents/MacOS/t", mach}})
                                    : zip({{"Test/start.sh", "#!/bin/sh\nexec ./game\n"}, {"Test/gameinfo", "Test\n"}});
    native.size = bytes.size();
    uploads = {music, windows, native};
    const auto choices = itch::installChoices(uploads);
    check(choices.size() == 2 && choices[0].id == "3" && choices[0].system == hostGameSystem() && choices[1].id == "2" && choices[1].system == GameSystem::windows,
          "this system's build, then Windows'");
    const auto config = root / "config";
    int downloads = 0; bool fail = true;
    const itch::InstallOperations operations{
        [&](uint64_t game, uint64_t key, itch::ApiError& error) { error.status = game == 77 && key == 9 ? 200 : 401; error.unauthorized = !error.ok(); return uploads; },
        [](uint64_t upload, uint64_t, itch::ApiError& error) { error.status = 200; return L"https://files.test/" + std::to_wstring(upload); },
        [&](const std::wstring& url, const fs::path& file, uint64_t, const gog::InstallCancel&, const std::function<void(uint64_t)>& progress) {
            ++downloads;
            check(url == L"https://files.test/3", "the chosen upload");
            if (fail) { write(file, "part"); return gog::InstallError::network; }
            write(file, bytes); progress(bytes.size()); return gog::InstallError::none;
        }};
    gog::InstallRequest request{"77", "3", {}, root / "itch games" / "itch-Test", 0, {}, hostGameSystem()};
    const gog::InstallProgress progress = [](auto, auto, auto) {};
    check(itch::install(config, L"Test", 1, request, operations, running, progress) == gog::InstallError::account, "a refused key");
    check(itch::install(config, L"Test", 9, request, operations, running, progress) == gog::InstallError::network && itch::installedGames(config).empty(), "a broken download installs nothing");
    fail = false;
    check(itch::install(config, L"Test", 9, request, operations, running, progress) == gog::InstallError::none && downloads == 2, "installed");
    const auto installed = itch::installedGames(config);
    check(installed.size() == 1 && installed[0].game == 77 && installed[0].title == L"Test" && startable(installed[0].program) && installed[0].system == hostGameSystem(), "remembered, startable");
    size_t left = 0;
    for (const auto& item : fs::directory_iterator(root / "itch games")) { (void)item; ++left; }
    check(left == 1, "no working folder left");
    check(!itch::uninstall(config, 77, root / "itch games") && !itch::uninstall(config, 78, request.install_directory), "another folder or game is refused");
    {
        // An update: the same upload with another build, hash or size; or another file in its place.
        auto item = installed.front();
        std::vector<itch::Upload> page{{item.upload, L"game.zip", L"", 10, true, true, true, {}, {}}};
        item.version = itch::fileVersion(page[0]);
        check(item.version == "size:10" && itch::updated(item, page) == false, "the same file");
        page[0].size = 11; check(itch::updated(item, page) == true, "a new size");
        page[0].build = 5; check(!itch::updated(item, page), "nothing to compare");
        item.version = "build:4"; check(itch::updated(item, page) == true, "a new build");
        page[0].id = item.upload + 1; check(itch::updated(item, page) == true, "another file in its place");
        page[0].filename = L"soundtrack.pdf"; check(itch::updated(item, page) == false, "nothing of the game's");
        item.version.clear(); page[0].id = item.upload; check(!itch::updated(item, page), "installed before versions were kept");
        check(!installed.front().version.empty(), "the version is kept");
    }
    check(itch::uninstall(config, 77, request.install_directory) && !fs::exists(request.install_directory) && itch::installedGames(config).empty(), "removed");
    auto escaping = uploads; escaping[2].filename = L"../../game.zip"; uploads = escaping;
    check(itch::install(config, L"Test", 9, request, operations, running, progress) == gog::InstallError::manifest, "a file name with a path");
}
}

int main() {
    const auto root = fs::canonical(fs::temp_directory_path()) / ("launchme-unpack-tests-" + std::to_string(getpid()));
    struct Cleanup { fs::path path; ~Cleanup() { std::error_code ec; fs::remove_all(path, ec); } } cleanup{root};
    fs::create_directories(root);
    try { archives(root); packages(root); gogNative(root); itchInstall(root); }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
    std::cout << "Unpacking, GOG's native installers and itch.io installations passed\n";
}
