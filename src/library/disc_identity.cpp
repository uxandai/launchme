#include "disc_identity.hpp"
#include "../platform/ascii_text.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <vector>

namespace disc_identity {
namespace {

uint16_t u16le(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

uint32_t u32le(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

std::string normalizeDiscId(std::string_view raw) {
    // Converts "SLUS_203.12" / "SCES_000.01" / "ULUS10041" into "SLUS-20312".
    std::string letters, digits;
    for (char c : raw) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        if (c >= 'A' && c <= 'Z') {
            if (!digits.empty()) break;
            letters.push_back(c);
        } else if (c >= '0' && c <= '9') {
            digits.push_back(c);
        }
    }
    if (letters.size() == 4 && digits.size() == 5) return letters + "-" + digits;
    return {};
}

bool readSector(std::ifstream& in, uint32_t lba, uint32_t stride, uint32_t data_offset, uint8_t out[2048]) {
    const uint64_t pos = static_cast<uint64_t>(lba) * stride + data_offset;
    in.clear();
    in.seekg(static_cast<std::streamoff>(pos), std::ios::beg);
    if (!in) return false;
    in.read(reinterpret_cast<char*>(out), 2048);
    return in.gcount() == 2048;
}

} // namespace

std::optional<Info> parseParamSfo(std::span<const uint8_t> bytes) {
    if (bytes.size() < 20) return std::nullopt;
    if (bytes[0] != 0x00 || bytes[1] != 'P' || bytes[2] != 'S' || bytes[3] != 'F') return std::nullopt;
    const uint32_t key_table_off = u32le(bytes.data() + 8);
    const uint32_t data_table_off = u32le(bytes.data() + 12);
    const uint32_t entry_count = u32le(bytes.data() + 16);
    if (entry_count > 1024 || 20ull + entry_count * 16ull > bytes.size()) return std::nullopt;
    if (key_table_off >= bytes.size() || data_table_off > bytes.size()) return std::nullopt;

    Info info;
    for (uint32_t i = 0; i < entry_count; ++i) {
        const uint8_t* e = bytes.data() + 20 + i * 16;
        const uint16_t key_off = u16le(e + 0);
        const uint16_t fmt = u16le(e + 2);
        const uint32_t len = u32le(e + 4);
        const uint32_t max_len = u32le(e + 8);
        const uint32_t data_off = u32le(e + 12);
        const uint64_t k_abs = static_cast<uint64_t>(key_table_off) + key_off;
        const uint64_t d_abs = static_cast<uint64_t>(data_table_off) + data_off;
        if (k_abs >= bytes.size() || d_abs + std::min(len, max_len) > bytes.size()) continue;
        // Null-terminated ASCII key.
        size_t k_end = static_cast<size_t>(k_abs);
        while (k_end < bytes.size() && bytes[k_end] != 0) ++k_end;
        const std::string_view key(reinterpret_cast<const char*>(bytes.data() + k_abs), k_end - static_cast<size_t>(k_abs));
        // UTF-8 string formats: 0x0204 (null-terminated) or 0x0004 (unterminated).
        if (fmt != 0x0204 && fmt != 0x0004) continue;
        const size_t val_len = std::min<size_t>(len, static_cast<size_t>(bytes.size() - d_abs));
        std::string val(reinterpret_cast<const char*>(bytes.data() + d_abs), val_len);
        while (!val.empty() && val.back() == '\0') val.pop_back();
        if (key == "TITLE_ID") info.title_id = val;
        else if (key == "TITLE" && info.title.empty()) info.title = text_encoding::wideLenient(val);
    }
    if (info.title_id.empty() && info.title.empty()) return std::nullopt;
    return info;
}

std::optional<Info> readParamSfoFile(const std::filesystem::path& file) {
    const auto bytes = file_io::readBytes(file, 256 * 1024);
    if (bytes.empty()) return std::nullopt;
    return parseParamSfo(bytes);
}

std::string parseSystemCnfId(std::string_view text) {
    // Looks for BOOT2 = cdrom0:\SLUS_203.12;1 or BOOT = cdrom:\SCES_000.01;1
    size_t pos = 0;
    while (pos < text.size()) {
        size_t eol = text.find('\n', pos);
        if (eol == std::string_view::npos) eol = text.size();
        const auto line = text.substr(pos, eol - pos);
        pos = eol < text.size() ? eol + 1 : eol;
        const std::string low = ascii_text::lower(line);
        if (low.find("boot") == std::string::npos) continue;
        const size_t eq = line.find('=');
        if (eq == std::string_view::npos) continue;
        std::string_view rhs = line.substr(eq + 1);
        const size_t sep = rhs.find_last_of("\\/:");
        if (sep != std::string_view::npos) rhs = rhs.substr(sep + 1);
        if (const size_t semi = rhs.find(';'); semi != std::string_view::npos) rhs = rhs.substr(0, semi);
        const auto id = normalizeDiscId(rhs);
        if (!id.empty()) return id;
    }
    return {};
}

std::optional<Info> readIso9660(const std::filesystem::path& iso_file) {
    std::ifstream in(iso_file, std::ios::binary);
    if (!in) return std::nullopt;

    // Detect standard 2048-byte ISO vs raw 2352-byte Mode1/Mode2 sectors.
    struct Geom { uint32_t stride, offset; };
    constexpr Geom geoms[] = {{2048, 0}, {2352, 16}, {2352, 24}};
    uint8_t pvd[2048]{};
    Geom matched{0, 0};
    for (const auto g : geoms) {
        if (readSector(in, 16, g.stride, g.offset, pvd) && pvd[0] == 1 && std::memcmp(pvd + 1, "CD001", 5) == 0) {
            matched = g;
            break;
        }
    }
    if (!matched.stride) return std::nullopt;

    Info info;
    // Volume identifier sits at bytes 40..71 (space-padded ASCII).
    std::string vol(reinterpret_cast<const char*>(pvd + 40), 32);
    while (!vol.empty() && (vol.back() == ' ' || vol.back() == '\0')) vol.pop_back();
    if (!vol.empty()) info.title = text_encoding::wideLenient(vol);

    // Root directory record at byte 156 of the Primary Volume Descriptor.
    const uint32_t root_lba = u32le(pvd + 156 + 2);
    const uint32_t root_len = std::min<uint32_t>(u32le(pvd + 156 + 10), 65536);
    const uint32_t sectors = (root_len + 2047) / 2048;
    std::vector<uint8_t> dir(static_cast<size_t>(sectors) * 2048);
    for (uint32_t s = 0; s < sectors; ++s) {
        if (!readSector(in, root_lba + s, matched.stride, matched.offset, dir.data() + static_cast<size_t>(s) * 2048))
            break;
    }

    size_t cursor = 0;
    while (cursor + 34 <= dir.size()) {
        const uint8_t rec_len = dir[cursor];
        if (rec_len == 0) {
            cursor = ((cursor / 2048) + 1) * 2048;
            continue;
        }
        if (cursor + rec_len > dir.size()) break;
        const uint8_t name_len = dir[cursor + 32];
        if (33 + name_len <= rec_len) {
            std::string name(reinterpret_cast<const char*>(dir.data() + cursor + 33), name_len);
            if (const size_t semi = name.find(';'); semi != std::string::npos) name.resize(semi);
            const std::string low = ascii_text::lower(name);
            if (low == "system.cnf") {
                const uint32_t file_lba = u32le(dir.data() + cursor + 2);
                const uint32_t file_len = std::min<uint32_t>(u32le(dir.data() + cursor + 10), 4096);
                uint8_t sec[2048]{};
                if (file_len > 0 && readSector(in, file_lba, matched.stride, matched.offset, sec)) {
                    info.title_id = parseSystemCnfId(std::string_view(reinterpret_cast<const char*>(sec), std::min<size_t>(file_len, 2048)));
                }
                break;
            }
        }
        cursor += rec_len;
    }

    if (info.title_id.empty() && info.title.empty()) return std::nullopt;
    return info;
}

} // namespace disc_identity
