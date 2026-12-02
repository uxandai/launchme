#pragma once
// PCGamingWiki technical facts client (https://www.pcgamingwiki.com/w/api.php, no API key needed).
// Stores only factual PC capability flags (HDR, ultrawide, high frame rate, controller support,
// engine, APIs, save folder paths) in a 14-day local JSON cache.
#include "../net/http.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace pcgamingwiki {

inline constexpr uint32_t parse_version = 1;
inline constexpr uint64_t cache_ttl_seconds = 14ull * 24 * 3600;

enum class Support { unknown, full, limited, with_fix };

struct SaveFolder {
    std::wstring platform;
    std::wstring path;
};

struct Facts {
    uint64_t page_id = 0;
    std::wstring page_title;
    std::wstring page_url;
    Support hdr = Support::unknown;
    Support ultrawide = Support::unknown;
    Support high_fps = Support::unknown;
    Support controller = Support::unknown;
    std::wstring engine;
    std::wstring direct3d;
    std::wstring vulkan;
    std::vector<SaveFolder> save_folders;
    uint32_t version = parse_version;
    uint64_t fetched_at = 0;

    bool hasAny() const {
        return hdr != Support::unknown || ultrawide != Support::unknown || high_fps != Support::unknown ||
               controller != Support::unknown || !engine.empty() || !direct3d.empty() || !vulkan.empty();
    }
};

using Transport = std::function<HttpResponse(const std::wstring& url)>;

Support parseSupport(std::string_view value);
Facts parseWikitext(std::string_view wikitext, uint64_t page_id, std::wstring page_title);

// Cache persistence (atomic JSON file in `<cache_dir>/<key>.pcgw.json`).
std::optional<Facts> loadCache(const std::filesystem::path& file, uint64_t now_unix);
bool saveCache(const std::filesystem::path& file, const Facts& facts);

// Fetches facts by Steam AppID (preferred) or game title, using the 14-day cache when fresh.
std::optional<Facts> fetch(uint32_t steam_app_id, std::wstring_view title,
                           const std::filesystem::path& cache_file,
                           Transport transport = nullptr);

// Short localized badge labels for Details ("HDR", "Ultrawide", "120+ FPS", "Pad", engine).
std::vector<std::wstring> factChips(const Facts& facts);

} // namespace pcgamingwiki
