#pragma once
// macOS: which Mac a game was built for, read from its program: Apple silicon (arm64, or a universal build
// with it), Intel only (through Rosetta), or a Windows program (through Wine). Shown on covers and the
// game's page, and offered as a filter. Portable, so its tests run everywhere.
#include "../model/game.hpp"

#include <filesystem>
#include <string>
#include <string_view>

namespace mac_build {
// By the file's header: Mach-O (thin or universal) or a Windows program; unknown for anything else.
MacBuild ofFile(const std::filesystem::path& file);
// An application bundle: the program its Info.plist names, else the first Mach-O in Contents/MacOS.
MacBuild ofBundle(const std::filesystem::path& bundle);
// The program an application starts (Contents/MacOS/…); empty: none. And of the first application in
// `folder` (or one folder deeper) that is not a helper of another.
std::filesystem::path programOf(const std::filesystem::path& bundle);
// An iPhone or iPad app on this Mac: the bundle Finder shows wraps the real one, and only the system opens it.
bool wrapped(const std::filesystem::path& bundle);
// A folder that Finder shows as one application (<Name>.app); always false on other systems, where it is a folder.
bool application(const std::filesystem::path& path);
// What a picked file starts: an application's program, anything else itself.
std::filesystem::path launchable(const std::filesystem::path& picked);
// The name an application goes by (CFBundleDisplayName, CFBundleName, else its file's).
std::wstring displayName(const std::filesystem::path& bundle);
// Worth listing without being asked for: its category is games; without one, only outside the Applications folders.
bool likelyGame(const std::filesystem::path& bundle);
std::filesystem::path programIn(const std::filesystem::path& folder);
// A text of its Info.plist ("DMTitleID"); empty: none, or a plist this cannot read.
std::string property(const std::filesystem::path& bundle, std::string_view key);
// The game's own program, else what its folder holds: a bundle there or one folder deeper, a Mach-O
// program, or a Windows one. Reads the disk: worker threads only.
MacBuild ofInstallation(const std::filesystem::path& executable, const std::filesystem::path& folder);
}
