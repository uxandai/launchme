// The Mac Steam client's patch as Launchme reads it (src/platform/steam_patch.hpp), and its projects' table.
#include "../src/platform/steam_patch.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

namespace {
int failures = 0;
void check(bool value, const char* what) { if (!value) { ++failures; std::fprintf(stderr, "FAIL: %s\n", what); } }
void write(const std::filesystem::path& file, const std::string& text) {
    std::filesystem::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}
}

int main() {
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / "launchme-steam-patch-tests";
    fs::remove_all(root);
    const auto app = root / "Steam.app", support = root / "support", plist = app / "Contents" / "Info.plist";

    auto status = steam_patch::inspect(app, support);
    check(!status.steam && !status.patched && !status.leftovers, "no Steam");
    write(plist, "<plist><dict><key>CFBundleIdentifier</key><string>com.valvesoftware.steam</string></dict></plist>");
    status = steam_patch::inspect(app, support);
    check(status.steam && !status.patched && !status.leftovers, "Valve's own Steam");
    // Another program's insert is not one of these patches.
    write(plist, "<key>LSEnvironment</key><dict><key>DYLD_INSERT_LIBRARIES</key><string>/opt/other.dylib</string></dict>");
    check(!steam_patch::inspect(app, support).patched, "someone else's library");
    write(plist, "<key>LSEnvironment</key><dict><key>DYLD_INSERT_LIBRARIES</key><string>/Applications/Steam.app/Contents/MacOS/notproton.dylib</string></dict>");
    write(support / "notproton" / "notproton.dylib", "x");
    status = steam_patch::inspect(app, support);
    check(status.patched && !status.leftovers, "patched");
    write(plist, "<plist/>"); // Steam updated itself.
    status = steam_patch::inspect(app, support);
    check(!status.patched && status.leftovers, "undone by a Steam update");

    check(steam_patch::mode("") == steam_patch::wine_mode && steam_patch::mode("unknown") == "wine", "the default is Steam in Wine");
    for (const auto& project : steam_patch::projects()) {
        check(steam_patch::mode(project.id) == project.id && steam_patch::project(project.id) == &project, "a project by its id");
        check(project.sha256.size() == 64 && std::all_of(project.sha256.begin(), project.sha256.end(), [](char ch) { return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'); }), "a pinned digest");
        check(std::wstring_view(project.url).starts_with(L"https://github.com/") && std::wstring_view(project.url).find(L"/latest/") == std::wstring_view::npos, "a pinned address");
        check(project.size > 0 && project.needs_macos >= 14, "size and macOS version");
    }
    fs::remove_all(root);
    if (!failures) std::puts("steam_patch_tests: OK");
    return failures ? 1 : 0;
}
