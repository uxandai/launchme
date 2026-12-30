#pragma once
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace cooling {
struct Catalog {
    std::string provider; // fancontrol or hhd
    std::vector<std::string> names;
    bool operator==(const Catalog&) const = default;
};
struct Choice {
    std::string provider, during, after;
    bool operator==(const Choice&) const = default;
};
struct Result {
    bool ok = false;
    std::string previous; // HHD fan-only state, never persisted.
};
using Request = std::function<std::string(const std::string& path, const std::string& body)>;
Catalog discover();
Result apply(const Choice& choice, const std::string& restore);
Catalog configurations(const std::filesystem::path& directory);
Catalog hhdProfiles(const Request& request);
Result hhdApply(const Request& request, const std::string& profile, const std::string& restore);
} // namespace cooling
