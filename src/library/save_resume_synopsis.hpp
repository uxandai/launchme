#pragma once
// Optional AI story synopsis for "Gdzie skończyłeś": builds a compact, spoiler-safe prompt from
// offline save facts, cleans model replies to 1-2 short sentences, and caches results on disk by
// (game_id, saved_at, save_size, language) so each save change is summarized at most once.
#include "save_resume.hpp"
#include "../i18n/i18n.hpp"

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace save_resume::synopsis {

struct CacheKey {
    std::string game_id;
    uint64_t saved_at = 0;
    uint64_t save_size = 0;
    std::string lang;

    std::string serialize() const;
    bool operator==(const CacheKey&) const = default;
};

struct CacheEntry {
    std::string game_id;
    uint64_t saved_at = 0;
    uint64_t save_size = 0;
    std::string lang;
    std::wstring text;
    uint64_t generated_at = 0;
};

class Cache {
public:
    bool load(const std::filesystem::path& file);
    bool save(const std::filesystem::path& file) const;

    std::optional<std::wstring> find(const CacheKey& key) const;
    void put(const CacheKey& key, std::wstring text, uint64_t now = 0);
    void clear();
    size_t size() const { return entries_.size(); }

private:
    std::map<std::string, CacheEntry> entries_;
};

struct Prompt {
    std::wstring system;
    std::wstring user;
};

std::string languageCode(i18n::Language lang);
CacheKey keyFor(const Entry& entry, i18n::Language lang);

// Builds a concise prompt from safe offline fields only (game name, location/mission, detail,
// stats, extracted facts). Never includes file paths or raw save data.
Prompt buildPrompt(std::wstring_view game_name, const Entry& entry, i18n::Language lang);

// Cleans markdown, quotes and excess newlines, clamping to ~260 characters at a sentence edge.
std::wstring cleanReply(std::wstring_view raw);

} // namespace save_resume::synopsis
