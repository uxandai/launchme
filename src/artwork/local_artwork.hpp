#pragma once

#include "animated_image.hpp"
#include "cover_cache.hpp"
#include "steamgriddb.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"

namespace local_artwork {
inline bool acceptsWebp(ArtworkKind kind) {
    return animated_image::supported() && (kind == ArtworkKind::cover || kind == ArtworkKind::poster ||
                                           kind == ArtworkKind::logo || kind == ArtworkKind::landscape || kind == ArtworkKind::hero);
}

struct Import {
    uint32_t id = 0;
    std::vector<uint8_t> still;
    bool write_failed = false;
};

// Hash the original file. Two animations can have identical first frames.
inline Import store(const Game& game, ArtworkKind kind, const std::filesystem::path& file, const std::filesystem::path& cache) {
    auto bytes = file_io::readBytes(file, 20u << 20);
    const bool webp = acceptsWebp(kind) && bytes.size() >= 12 &&
                      std::string_view(reinterpret_cast<const char*>(bytes.data()), 4) == "RIFF" &&
                      std::string_view(reinterpret_cast<const char*>(bytes.data() + 8), 4) == "WEBP";
    const bool moving = webp && animated_image::animatedWebp(bytes);
    if (moving && (kind == ArtworkKind::logo || animated_image::frameDurations(bytes).empty())) return {};
    if (!webp && !decodableArtwork(bytes)) return {};
    uint32_t hash = 2166136261u;
    for (const auto byte : bytes) { hash ^= byte; hash *= 16777619u; }
    const auto id = 0x80000000u | hash;
    auto still = webp ? animatedStill(bytes) : std::move(bytes);
    if (still.empty()) return {};
    if ((moving && !atomic_file::write(artworkAnimationPath(game, kind, id, cache), bytes)) ||
        !cacheArtworkVariant(game, kind, id, still, cache)) return {0, {}, true};
    return {id, std::move(still)};
}
} // namespace local_artwork
