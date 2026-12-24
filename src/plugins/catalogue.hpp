#pragma once
// The plugins offered in Sklepy → Pluginy: catalogue.json of github.com/uxandai/launchme-plugins, written there
// by its own build (tools/catalogue.py). It names a ZIP for each system with its SHA-256; a package is opened only when
// the checksum agrees, and only addresses of that repository's releases are taken. Reading and downloading: on a worker.
#include "manifest.hpp"

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace plugins::catalogue {
inline constexpr std::wstring_view address = L"https://raw.githubusercontent.com/uxandai/launchme-plugins/main/catalogue.json";
inline constexpr std::string_view packages = "https://github.com/uxandai/launchme-plugins/releases/download/";
inline constexpr std::string_view pictures = "https://raw.githubusercontent.com/uxandai/launchme-plugins/main/plugins/"; // Thumbnails.
inline constexpr uint64_t max_package = 64ull * 1024 * 1024;

struct Credit { std::wstring name; std::string url; };
struct Entry {
    std::string id, version, homepage, license;
    Text name, description;
    std::wstring author;
    std::vector<std::string> languages; // Only of use in these (translations); empty: any.
    std::vector<Credit> credits;        // The projects it uses.
    std::vector<std::string> network;   // The sites it may ask for something.
    std::vector<std::wstring> systems;  // The ones it has a package for: Windows, Linux, macOS.
    std::string image;                  // Its thumbnail, 16:9.
    int sdk = 1;
    std::string url, sha256;            // This system's package; empty without one.
    uint64_t size = 0;
    bool usable() const { return !url.empty() && sdk <= host_sdk; }
};
// Nothing when it cannot be read; an entry that breaks the rules is left out, the others stay.
std::optional<std::vector<Entry>> parse(std::string_view document, std::string_view system = host_architecture);
bool newer(std::string_view offered, std::string_view installed); // 1.10.0 after 1.9.2; another text without numbers: not newer.

enum class Error { none, network, changed, disk };
using Fetch = std::function<bool(const std::wstring& url, const std::filesystem::path& file, uint64_t size)>;
Error download(const Entry& entry, const std::filesystem::path& file, const Fetch& fetch);
} // namespace plugins::catalogue
