// Which Mac a game was built for, by its program's header (src/library/mac_build.hpp).
#include "../src/library/mac_build.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

namespace {
int failures = 0;
void check(bool value, const char* what) { if (!value) { ++failures; std::fprintf(stderr, "FAIL: %s\n", what); } }
void write(const std::filesystem::path& file, std::string bytes) {
    std::filesystem::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << bytes;
}
const std::string arm("\xCF\xFA\xED\xFE\x0C\x00\x00\x01\x00\x00\x00\x00", 12), intel("\xCF\xFA\xED\xFE\x07\x00\x00\x01\x00\x00\x00\x00", 12);
const std::string windows("MZ\x90\x00\x03\x00\x00\x00\x04\x00", 10);
std::string universal(bool with_arm) {
    std::string text("\xCA\xFE\xBA\xBE\x00\x00\x00\x02", 8);
    text += std::string("\x01\x00\x00\x07", 4) + std::string(16, '\0');
    text += (with_arm ? std::string("\x01\x00\x00\x0C", 4) : std::string("\x00\x00\x00\x07", 4)) + std::string(16, '\0');
    return text;
}
}

int main() {
    namespace fs = std::filesystem;
    using mac_build::ofBundle, mac_build::ofFile, mac_build::ofInstallation;
    const auto root = fs::temp_directory_path() / "launchme-mac-build-tests";
    fs::remove_all(root);
    write(root / "arm", arm); write(root / "intel", intel); write(root / "both", universal(true)); write(root / "old", universal(false));
    write(root / "game.exe", windows); write(root / "script", "#!/bin/sh\nexec ./game\n"); write(root / "empty", "");
    write(root / "Main.class", std::string("\xCA\xFE\xBA\xBE\x00\x00\x00\x41\x00\x10", 10));
    check(ofFile(root / "arm") == MacBuild::apple_silicon && ofFile(root / "both") == MacBuild::apple_silicon, "arm64, alone or universal");
    check(ofFile(root / "intel") == MacBuild::intel && ofFile(root / "old") == MacBuild::intel, "Intel only");
    check(ofFile(root / "game.exe") == MacBuild::windows, "a Windows program");
    check(ofFile(root / "script") == MacBuild::unknown && ofFile(root / "empty") == MacBuild::unknown && ofFile(root / "none") == MacBuild::unknown &&
          ofFile(root / "Main.class") == MacBuild::unknown, "nothing to tell from");

    // The plist's program, not a helper beside it.
    const auto app = root / "store" / "Game" / "Game.app";
    write(app / "Contents" / "Info.plist", "<plist><dict><key>CFBundleExecutable</key>\n\t<string>Game</string></dict></plist>");
    write(app / "Contents" / "MacOS" / "Game", intel);
    write(app / "Contents" / "MacOS" / "helper", arm);
    check(ofBundle(app) == MacBuild::intel, "the bundle's own program");
    write(app / "Contents" / "Info.plist", "bplist00");
    check(ofBundle(app) == MacBuild::apple_silicon, "a binary plist: the programs there");
    check(ofInstallation({}, root / "store" / "Game") == MacBuild::apple_silicon && ofInstallation({}, root / "store") == MacBuild::apple_silicon, "a bundle in the folder, or one deeper");
    check(ofInstallation(app, {}) == MacBuild::apple_silicon, "a bundle as the program");

    write(root / "win" / "bin" / "Game.exe", windows);
    write(root / "win" / "readme.txt", "x");
    check(ofInstallation({}, root / "win") == MacBuild::windows, "a Windows build");
    check(ofInstallation(root / "win" / "bin" / "Game.exe", root / "store") == MacBuild::windows, "the game's program decides");
    check(ofInstallation({}, {}) == MacBuild::unknown, "not installed");

    // 32-bit only, and an iPad app: the bundle around the real one.
    write(root / "ancient", std::string("\xCE\xFA\xED\xFE\x07\x00\x00\x00\x00\x00\x00\x00", 12));
    check(ofFile(root / "ancient") == MacBuild::intel32, "32-bit Intel");
    const auto pad = root / "pad" / "Tablet Game.app";
    write(pad / "Wrapper" / "Tablet.app" / "Tablet", arm);
    std::error_code link; fs::create_directory_symlink(fs::path("Wrapper") / "Tablet.app", pad / "WrappedBundle", link);
    if (!link) check(mac_build::wrapped(pad) && !mac_build::wrapped(app) && ofBundle(pad) == MacBuild::apple_silicon && mac_build::programIn(root / "pad") == pad, "an iPad app");
    fs::remove_all(root);
    if (!failures) std::puts("mac_build_tests: OK");
    return failures ? 1 : 0;
}
