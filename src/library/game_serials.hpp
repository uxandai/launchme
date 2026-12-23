#pragma once
// What names a console game's saves: the ID its emulator files them under, read from the ROM or disc
// image (or, when the image cannot be read, from its file name: "[0100F2C0115B6000]", "SLUS_203.12").
//   Sony         a serial, normalised to four letters and five digits ("SLUS20312", "ULUS10041",
//                "BLUS30443", "CUSA00001", "PCSE00000"): SYSTEM.CNF (PS1/PS2), UMD_DATA.BIN or
//                PARAM.SFO (PSP, PS3) inside a plain ISO 9660 image, PARAM.SFO beside a game folder.
//   Nintendo     Switch: the title ID (16 hex digits, upper case) from an NSP's ticket; 3DS: the
//                program ID of a .3ds/.cci/.cxi; Wii U: meta.xml beside code\*.rpx; GameCube/Wii: the
//                six characters of the disc header (ISO, GCM, RVZ, WIA, WBFS, CISO).
// Pure file reading, a few kilobytes of each file: run on a worker.
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace game_serials {
// "SLES-50306 (6EA9DDA9).01.p2s" -> "SLES50306": a name's leading serial, else empty.
std::wstring serialHead(std::wstring_view name);
// The first serial anywhere in a text (a file name, SYSTEM.CNF's BOOT2 line), normalised; empty: none.
std::wstring findSerial(std::wstring_view text);
// The first bracketed or free-standing run of 16 hex digits, upper case; empty: none.
std::wstring findHex16(std::wstring_view text);

// A PARAM.SFO's text values (TITLE_ID, DISC_ID, TITLE…).
std::map<std::string, std::string> parseSfo(std::span<const uint8_t> bytes);
// A file inside a 2048-byte-sector ISO 9660 image ("PSP_GAME/PARAM.SFO"), at most `limit` bytes.
std::optional<std::string> isoFile(const std::filesystem::path& image, std::string_view inner, size_t limit = 256 * 1024);

std::wstring sonySerial(const std::filesystem::path& rom);                 // Empty: unknown.
std::wstring switchTitleId(const std::filesystem::path& rom);             // The base game's, upper case.
std::wstring n3dsTitleId(const std::filesystem::path& rom);               // 16 hex digits, upper case.
std::wstring wiiuTitleId(const std::filesystem::path& rom);               // 16 hex digits, upper case.
std::wstring xbox360TitleId(const std::filesystem::path& rom);            // 8 hex digits, upper case (.xex, .iso, a package).
std::string dolphinId(const std::filesystem::path& rom);                  // "GZLE01"; empty: unknown.
} // namespace game_serials
