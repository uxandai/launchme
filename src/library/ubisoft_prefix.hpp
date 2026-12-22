#pragma once
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Linux and macOS: Ubisoft Connect installed in a Wine or Proton prefix. Its cache is read as on Windows
// (ubisoft.hpp); its games come from the prefix's registry and start through the client in that prefix.
namespace ubisoft {
struct PrefixClient {
    std::filesystem::path program;                                    // UbisoftConnect.exe (or upc.exe).
    std::vector<std::filesystem::path> caches;                        // Of each Windows user, then beside the program.
    std::vector<std::pair<std::string, std::filesystem::path>> installs; // Product ID -> its folder here.
};
// The first of `prefixes` with the client; an empty program when none has it.
PrefixClient prefixClient(const std::vector<std::filesystem::path>& prefixes);
// [Software\\Wow6432Node\\Ubisoft\\Launcher\\Installs\\<ID>] "InstallDir" of a system.reg: product ID -> its Windows path.
std::vector<std::pair<std::string, std::string>> registryInstalls(std::string_view registry);
}
