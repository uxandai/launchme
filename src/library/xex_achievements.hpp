#pragma once
// Xbox 360 default.xex achievement table reader: decrypts retail or dev-key XEX2 executables
// (AES-128), decompresses uncompressed / basic / LZX images, and parses the embedded XDBF
// resource's XACH (achievements) and XSTR (localised strings) sections. Nothing from the player's
// game copy ever leaves this computer.
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace xex_achievements {
struct Achievement {
    uint32_t id = 0;
    std::wstring title, description;
    uint32_t gamerscore = 0;
};

struct Table {
    std::string title_id; // 8 uppercase hex chars; empty if not in header.
    std::vector<Achievement> achievements;
};

// Reads an XEX2 file (default.xex) and returns its title ID and embedded achievement table.
std::optional<Table> read(std::span<const uint8_t> bytes, std::string_view language = "english");
// Scans a decompressed PE image for an XDBF resource with an XACH achievement table.
std::optional<Table> parseXdbf(std::span<const uint8_t> image, std::string_view language = "english");

// AES-128 primitives (also exercised directly by unit tests against FIPS-197 vectors).
std::array<uint8_t, 16> aes128DecryptBlock(const std::array<uint8_t, 16>& key, const std::array<uint8_t, 16>& block);
std::vector<uint8_t> aes128CbcDecrypt(const std::array<uint8_t, 16>& key, std::span<const uint8_t> data);

// Locates a game's default.xex or an Xbox disc image (.iso / .xiso) containing default.xex
// under the given folders or files.
std::filesystem::path findSource(const std::vector<std::filesystem::path>& roots);
// Reads the achievement table from a default.xex file or an Xbox disc image, optionally caching
// the parsed JSON table at `cache_file` keyed by file size, mtime and language.
std::optional<Table> readFromSource(const std::filesystem::path& source, const std::filesystem::path& cache_file = {},
                                    std::string_view language = "english");
} // namespace xex_achievements
