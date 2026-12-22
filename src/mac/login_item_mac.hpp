#pragma once
#include <filesystem>
#include <string>

// macOS: Uruchamiaj po zalogowaniu. launchd reads the user's own agents (~/Library/LaunchAgents) at sign-in.
namespace login_item {
std::string plist(const std::filesystem::path& program);
// `agents`: the folder of the agents. False when the file could not be written or removed.
bool apply(bool enabled, const std::filesystem::path& program, const std::filesystem::path& agents);
}
