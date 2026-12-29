#pragma once
// A picture of the player's own into Steam's screenshot library, from where Steam shares it (ISteamScreenshots::AddScreenshotToLibrary).
// Steam takes it as the game's: a process of its own says it is that game, so the launcher and the games it starts never do.
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace steam_screenshot {
enum class Result : int { added = 0, failed = 1, no_steam = 3, not_owned = 4, refused = 5 };
struct Request {
    uint32_t app = 0;
    uint32_t width = 0, height = 0; // 0: read from the file.
    std::filesystem::path file;     // PNG or JPEG.
};
inline constexpr const wchar_t* host_argument = L"--steam-screenshot";

bool supported();                                      // On this system.
bool accepts(const std::filesystem::path& file);       // By its extension.
std::pair<uint32_t, uint32_t> pictureSize(std::span<const uint8_t> bytes); // Of a PNG or JPEG, from its header; zeros for anything else.
Result add(const Request& request);                    // Worker threads: waits for the helper (up to half a minute).

// The helper's command line after host_argument, and back; a line not made by arguments() gives an empty file.
std::vector<std::wstring> arguments(const Request& request);
Request parse(const std::vector<std::wstring>& arguments);
int runHost(const std::vector<std::wstring>& arguments); // Inside that process, before anything of the launcher is there.
}
