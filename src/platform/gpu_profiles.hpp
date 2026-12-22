#pragma once
// A graphics card's profile for the time of a game: MSI Afterburner's five on Windows, LACT's named ones on Linux.
// Both are other people's programs driven by their command line; this only finds them and writes the commands,
// which run as a game's scripts do (launch_scripts::run). macOS has neither.
//
// LACT tells which profile is on, so that one comes back after the game. Afterburner does not: the person says
// which profile follows the game. Afterburner runs as administrator, so Windows may ask for consent.
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace gpu_profiles {
enum class Kind { none, afterburner, lact };
struct Tool { Kind kind = Kind::none; std::filesystem::path program; explicit operator bool() const { return kind != Kind::none; } };

Tool find();                       // The one installed here.
const wchar_t* toolName(Kind kind); // "MSI Afterburner", "LACT"

// Pure: commands for launch_scripts::run (PowerShell on Windows, /bin/sh elsewhere). Empty: nothing to run
// (LACT has no question Afterburner could answer; a name that cannot be a profile's).
std::wstring listCommand(const Tool& tool);
std::wstring currentCommand(const Tool& tool);
std::wstring applyCommand(const Tool& tool, std::string_view profile);
// Pure: the names listCommand printed, one a line; Afterburner's are always "1" to "5".
std::vector<std::string> parseList(std::string_view output);
std::vector<std::string> fixedList(Kind kind);
} // namespace gpu_profiles
