#pragma once
// Binary disc / metadata identity readers for emulated consoles:
// - ISO9660 primary volume descriptor + root directory SYSTEM.CNF -> PS1/PS2/PSP disc ID (e.g. SLUS-20312)
// - PARAM.SFO (\0PSF header) -> PS3 / PSP / PS Vita TITLE and TITLE_ID
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace disc_identity {

struct Info {
    std::string title_id; // e.g. "SLUS-20312", "BLUS30443", "PCSE00120"
    std::wstring title;   // From PARAM.SFO TITLE or ISO volume label when meaningful
};

// Parses Sony PARAM.SFO binary bytes (\x00PSF).
std::optional<Info> parseParamSfo(std::span<const uint8_t> bytes);
std::optional<Info> readParamSfoFile(const std::filesystem::path& file);

// Extracts disc ID ("SLUS-20312") from a PS1/PS2/PSP SYSTEM.CNF text payload.
std::string parseSystemCnfId(std::string_view text);

// Reads an ISO9660 image (.iso) looking for CD001 at sector 16 (2048-byte or raw 2352-byte mode),
// locates SYSTEM.CNF in the root directory, and extracts its disc ID and volume label.
std::optional<Info> readIso9660(const std::filesystem::path& iso_file);

} // namespace disc_identity
