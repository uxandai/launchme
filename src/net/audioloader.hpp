#pragma once
// Sound themes made for AudioLoader, the Steam Deck plugin (https://github.com/DeckThemes/SDH-AudioLoader), from
// its public list at deckthemes.com. A theme is a ZIP with one folder: pack.json and Steam's own sound names,
// which src/platform/sound_packs.hpp reads. Launchme only lists and downloads them when asked; they belong to
// their authors, named in every row.
#include "http.hpp"

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace audioloader {
struct Theme {
    std::string id;    // The list's own id.
    std::string blob;  // The ZIP's id.
    std::wstring name, author, version;
    int64_t downloads = 0;
    bool operator==(const Theme&) const = default;
};
struct Page {
    bool available = false; // The site answered.
    std::vector<Theme> themes;
    int next = 0;           // 0: the last page.
};
using Get = std::function<HttpResponse(const std::wstring& url, size_t max_bytes)>;

inline constexpr int page_size = 50;
inline constexpr size_t max_archive = 64 * 1024 * 1024;

std::wstring pageUrl(int page); // The most downloaded first, from 1.
std::wstring archiveUrl(const Theme& theme);
Page parse(std::string_view body, int page);
Page load(int page, const Get& get);

// The folder a theme gets under <config>/sounds: its name without characters a path cannot hold.
std::wstring folderName(const Theme& theme);
enum class Error { none, network, archive, no_sounds, disk };
// Downloads and unpacks into <sounds>/<folderName>; replaces that folder only once the new one is whole.
Error install(const Theme& theme, const std::filesystem::path& sounds, const Get& get);
// The unpacking alone (tests).
Error unpack(const std::filesystem::path& archive, const std::filesystem::path& sounds, const std::wstring& folder);
} // namespace audioloader
