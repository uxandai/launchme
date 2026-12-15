#pragma once
// Background identification's memory of a miss (my_games_identify.cpp, background_identify.cpp): a game no
// source knew is asked again only after a week. A marker file per game in metadata/, its Unix time inside.
#include "../model/game.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/text_encoding.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>

namespace identify_marks {
inline constexpr uint64_t retry_unmatched = 7 * 24 * 3600;

inline std::filesystem::path missFile(const Game& game, const std::filesystem::path& metadata) {
    return metadata / (text_encoding::wide(gameCacheKey(game)) + L".identify-miss");
}

inline bool triedRecently(const Game& game, const std::filesystem::path& metadata, uint64_t now) {
    std::ifstream input(missFile(game, metadata));
    uint64_t at = 0;
    return input >> at && at <= now && now < at + retry_unmatched;
}

inline void markMiss(const Game& game, const std::filesystem::path& metadata, uint64_t now) {
    std::error_code ec;
    std::filesystem::create_directories(metadata, ec);
    atomic_file::write(missFile(game, metadata), std::to_string(now));
}
} // namespace identify_marks
