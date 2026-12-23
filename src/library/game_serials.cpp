#include "game_serials.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <cwctype>
#include <fstream>
#include <vector>

namespace game_serials {
namespace {
bool upper(wchar_t ch) { return ch >= L'A' && ch <= L'Z'; }
bool digit(wchar_t ch) { return ch >= L'0' && ch <= L'9'; }
bool hex(wchar_t ch) { return digit(ch) || (ch >= L'A' && ch <= L'F') || (ch >= L'a' && ch <= L'f'); }

uint32_t le32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<uint32_t>(p[3]) << 24); }
uint64_t le64(const uint8_t* p) { return le32(p) | (static_cast<uint64_t>(le32(p + 4)) << 32); }

std::wstring lowerExtension(const std::filesystem::path& file) {
    auto extension = file.extension().wstring();
    for (auto& ch : extension) ch = static_cast<wchar_t>(std::towlower(ch));
    return extension;
}

std::vector<uint8_t> readAt(const std::filesystem::path& file, uint64_t offset, size_t size) {
    std::ifstream input(file, std::ios::binary);
    if (!input) return {};
    input.seekg(static_cast<std::streamoff>(offset));
    std::vector<uint8_t> bytes(size);
    input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size));
    bytes.resize(static_cast<size_t>(std::max<std::streamsize>(input.gcount(), 0)));
    return bytes;
}

// A serial starting at `at`: four letters (the first one of Sony's: S, U, B, N, C or P), an optional
// separator, three digits, an optional dot, two digits; nothing more of letters before or digits after.
std::wstring serialAt(std::wstring_view text, size_t at) {
    if (at + 9 > text.size()) return {};
    if (at > 0 && (upper(text[at - 1]) || (text[at - 1] >= L'a' && text[at - 1] <= L'z'))) return {};
    if (std::wstring_view(L"SUBNCP").find(text[at]) == std::wstring_view::npos) return {};
    for (size_t i = 0; i < 4; ++i) if (!upper(text[at + i])) return {};
    size_t i = at + 4;
    if (i < text.size() && (text[i] == L'-' || text[i] == L'_' || text[i] == L' ' || text[i] == L'.')) ++i;
    std::wstring digits;
    for (int n = 0; n < 3; ++n, ++i) { if (i >= text.size() || !digit(text[i])) return {}; digits += text[i]; }
    if (i < text.size() && text[i] == L'.') ++i;
    for (int n = 0; n < 2; ++n, ++i) { if (i >= text.size() || !digit(text[i])) return {}; digits += text[i]; }
    if (i < text.size() && digit(text[i])) return {};
    return std::wstring(text.substr(at, 4)) + digits;
}

std::wstring hex16(uint64_t value) {
    wchar_t text[17]{};
    for (int i = 15; i >= 0; --i, value >>= 4) text[i] = L"0123456789ABCDEF"[value & 15];
    return text;
}

std::optional<uint64_t> parseHex(std::wstring_view text) {
    if (text.empty() || text.size() > 16) return std::nullopt;
    uint64_t value = 0;
    for (const auto ch : text) {
        if (!hex(ch)) return std::nullopt;
        value = value * 16 + static_cast<uint64_t>(digit(ch) ? ch - L'0' : (std::towupper(ch) - L'A' + 10));
    }
    return value;
}

// A Switch title's base game: an update (…800) or the title itself.
std::wstring switchBase(std::wstring_view id) {
    const auto value = parseHex(id);
    return value ? hex16(*value & ~0xFFFULL) : std::wstring{};
}

bool sameName(std::string_view record, std::string_view wanted) {
    if (const auto semicolon = record.find(';'); semicolon != std::string_view::npos) record = record.substr(0, semicolon);
    if (record.ends_with('.')) record.remove_suffix(1);
    if (record.size() != wanted.size()) return false;
    for (size_t i = 0; i < record.size(); ++i)
        if (std::toupper(static_cast<unsigned char>(record[i])) != std::toupper(static_cast<unsigned char>(wanted[i]))) return false;
    return true;
}

std::wstring sfoSerial(std::span<const uint8_t> bytes) {
    const auto values = parseSfo(bytes);
    for (const char* key : {"TITLE_ID", "DISC_ID"})
        if (const auto found = values.find(key); found != values.end())
            if (auto serial = findSerial(text_encoding::wideLenient(found->second)); !serial.empty()) return serial;
    return {};
}

std::wstring sfoFileSerial(const std::filesystem::path& file) {
    const auto bytes = file_io::readBytes(file, 1024 * 1024);
    return bytes.empty() ? std::wstring{} : sfoSerial(bytes);
}
} // namespace

std::wstring serialHead(std::wstring_view name) { return serialAt(name, 0); }

std::wstring findSerial(std::wstring_view text) {
    for (size_t at = 0; at + 9 <= text.size(); ++at)
        if (auto serial = serialAt(text, at); !serial.empty()) return serial;
    return {};
}

std::wstring findHex16(std::wstring_view text) {
    for (size_t at = 0; at + 16 <= text.size(); ++at) {
        if (at > 0 && (hex(text[at - 1]) || std::iswalpha(text[at - 1]))) continue;
        size_t n = 0;
        while (n < 16 && hex(text[at + n])) ++n;
        if (n < 16) { at += n; continue; }
        if (at + 16 < text.size() && (hex(text[at + 16]) || std::iswalpha(text[at + 16]))) continue;
        std::wstring id(text.substr(at, 16));
        for (auto& ch : id) ch = static_cast<wchar_t>(std::towupper(ch));
        return id;
    }
    return {};
}

std::map<std::string, std::string> parseSfo(std::span<const uint8_t> bytes) {
    std::map<std::string, std::string> values;
    if (bytes.size() < 20 || std::memcmp(bytes.data(), "\0PSF", 4) != 0) return values;
    const uint32_t keys = le32(bytes.data() + 8), data = le32(bytes.data() + 12), count = le32(bytes.data() + 16);
    for (uint32_t i = 0; i < count && i < 256; ++i) {
        const size_t entry = 20 + static_cast<size_t>(i) * 16;
        if (entry + 16 > bytes.size()) break;
        const uint16_t key_offset = static_cast<uint16_t>(bytes[entry] | (bytes[entry + 1] << 8));
        const uint16_t format = static_cast<uint16_t>(bytes[entry + 2] | (bytes[entry + 3] << 8));
        const uint32_t length = le32(bytes.data() + entry + 4), offset = le32(bytes.data() + entry + 12);
        const size_t key_at = static_cast<size_t>(keys) + key_offset, value_at = static_cast<size_t>(data) + offset;
        if (key_at >= bytes.size() || value_at > bytes.size() || length > bytes.size() - value_at) continue;
        const auto* key_start = reinterpret_cast<const char*>(bytes.data() + key_at);
        const std::string key(key_start, strnlen(key_start, bytes.size() - key_at));
        if (format != 0x0204 && format != 0x0004) continue; // UTF-8 text only.
        std::string value(reinterpret_cast<const char*>(bytes.data() + value_at), length);
        if (const auto zero = value.find('\0'); zero != std::string::npos) value.resize(zero);
        values[key] = std::move(value);
    }
    return values;
}

std::optional<std::string> isoFile(const std::filesystem::path& image, std::string_view inner, size_t limit) {
    std::ifstream input(image, std::ios::binary);
    if (!input) return std::nullopt;
    const auto read = [&](uint64_t offset, size_t size) {
        std::string bytes(size, '\0');
        input.clear();
        input.seekg(static_cast<std::streamoff>(offset));
        input.read(bytes.data(), static_cast<std::streamsize>(size));
        bytes.resize(static_cast<size_t>(std::max<std::streamsize>(input.gcount(), 0)));
        return bytes;
    };
    const auto pvd = read(16 * 2048, 2048);
    if (pvd.size() < 2048 || pvd[0] != 1 || pvd.compare(1, 5, "CD001") != 0) return std::nullopt;
    const auto* root = reinterpret_cast<const uint8_t*>(pvd.data() + 156);
    uint32_t extent = le32(root + 2), size = le32(root + 10);
    bool folder = true;
    std::string_view rest = inner;
    while (!rest.empty()) {
        const auto slash = rest.find('/');
        const auto name = rest.substr(0, slash);
        rest = slash == std::string_view::npos ? std::string_view{} : rest.substr(slash + 1);
        if (!folder) return std::nullopt;
        const auto records = read(static_cast<uint64_t>(extent) * 2048, std::min<uint32_t>(size, 256 * 1024));
        bool found = false;
        for (size_t at = 0; at < records.size();) {
            const auto length = static_cast<uint8_t>(records[at]);
            if (length == 0) { at = (at / 2048 + 1) * 2048; continue; }
            if (at + 33 > records.size() || at + length > records.size()) break;
            const auto* record = reinterpret_cast<const uint8_t*>(records.data() + at);
            const size_t name_length = record[32];
            if (33 + name_length <= length && sameName(std::string_view(records.data() + at + 33, name_length), name)) {
                extent = le32(record + 2); size = le32(record + 10); folder = (record[25] & 2) != 0;
                found = true;
                break;
            }
            at += length;
        }
        if (!found) return std::nullopt;
    }
    if (folder || size > limit) return std::nullopt;
    auto bytes = read(static_cast<uint64_t>(extent) * 2048, size);
    if (bytes.size() != size) return std::nullopt;
    return bytes;
}

std::wstring sonySerial(const std::filesystem::path& rom) {
    const auto extension = lowerExtension(rom);
    auto name = rom.filename().wstring();
    for (auto& ch : name) ch = static_cast<wchar_t>(std::towlower(ch));
    if (name == L"eboot.bin") {
        // PS3 folder: <game>\PS3_GAME\USRDIR\EBOOT.BIN; PS4 (shadPS4): <CUSA00001>\eboot.bin and its sce_sys.
        const auto game = rom.parent_path().parent_path();
        if (auto serial = sfoFileSerial(game / L"PARAM.SFO"); !serial.empty()) return serial;
        if (auto serial = sfoFileSerial(rom.parent_path() / L"sce_sys" / L"param.sfo"); !serial.empty()) return serial;
    }
    if (extension == L".iso") {
        if (const auto cnf = isoFile(rom, "SYSTEM.CNF", 4096))
            if (auto serial = findSerial(text_encoding::wideLenient(*cnf)); !serial.empty()) return serial;
        if (const auto umd = isoFile(rom, "UMD_DATA.BIN", 4096))
            if (auto serial = findSerial(text_encoding::wideLenient(*umd)); !serial.empty()) return serial;
        for (const char* sfo : {"PSP_GAME/PARAM.SFO", "PS3_GAME/PARAM.SFO"})
            if (const auto bytes = isoFile(rom, sfo))
                if (auto serial = sfoSerial(std::span(reinterpret_cast<const uint8_t*>(bytes->data()), bytes->size())); !serial.empty()) return serial;
    }
    if (extension == L".pbp") { // PSP's EBOOT.PBP: PARAM.SFO between the first two offsets of its header.
        const auto header = readAt(rom, 0, 40);
        if (header.size() == 40 && std::memcmp(header.data(), "\0PBP", 4) == 0) {
            const uint32_t from = le32(header.data() + 8), to = le32(header.data() + 12);
            if (to > from && to - from < 1024 * 1024)
                if (auto serial = sfoSerial(readAt(rom, from, to - from)); !serial.empty()) return serial;
        }
    }
    // The file's name, else its folders' (Vita3K's PCSE00000, shadPS4's CUSA00001).
    auto path = rom;
    for (int level = 0; level < 4 && !path.empty() && path.has_filename(); ++level, path = path.parent_path())
        if (auto serial = findSerial(path.filename().wstring()); !serial.empty()) return serial;
    return {};
}

std::wstring switchTitleId(const std::filesystem::path& rom) {
    if (auto id = findHex16(rom.filename().wstring()); !id.empty()) return switchBase(id);
    // Its folder carries the ID: "Mario Kart World [0400…]\game.xci", or an unpacked Switch 2 game
    // (<game>\base\exefs\main, <game>\updates\<n>\exefs\main). 01… is a Switch title, 04… a Switch 2 one.
    auto folder = rom.parent_path();
    for (int up = 0; up < 4 && folder.has_filename(); ++up, folder = folder.parent_path())
        if (const auto id = findHex16(folder.filename().wstring()); id.starts_with(L"01") || id.starts_with(L"04")) return switchBase(id);
    // An unpacked game says it itself: exefs\main.npdm, "META", at 0x70 where its "ACI0" is, and there at 0x10 the title.
    if (const auto meta = readAt(rom.parent_path() / L"main.npdm", 0, 0x80); meta.size() == 0x80 && std::memcmp(meta.data(), "META", 4) == 0) {
        const auto access = readAt(rom.parent_path() / L"main.npdm", le32(meta.data() + 0x70), 0x18);
        if (access.size() == 0x18 && std::memcmp(access.data(), "ACI0", 4) == 0) {
            wchar_t id[17]{};
            swprintf(id, 17, L"%08X%08X", le32(access.data() + 0x14), le32(access.data() + 0x10));
            if (id[0] == L'0' && (id[1] == L'1' || id[1] == L'4')) return switchBase(id);
        }
    }
    const auto extension = lowerExtension(rom);
    if (extension != L".nsp" && extension != L".nsz") return {};
    // PFS0: "PFS0", files, string table size, reserved; 24-byte entries; then the names. A ticket's
    // name is its rights ID, whose first 16 hex digits are the title's.
    const auto header = readAt(rom, 0, 16);
    if (header.size() < 16 || std::memcmp(header.data(), "PFS0", 4) != 0) return {};
    const uint32_t files = le32(header.data() + 4), strings = le32(header.data() + 8);
    if (files == 0 || files > 4096 || strings > 1024 * 1024) return {};
    const auto table = readAt(rom, 16 + static_cast<uint64_t>(files) * 24, strings);
    std::wstring best;
    for (size_t at = 0; at < table.size();) {
        const auto* start = reinterpret_cast<const char*>(table.data() + at);
        const std::string entry(start, strnlen(start, table.size() - at));
        at += entry.size() + 1;
        if (!entry.ends_with(".tik") || entry.size() < 20) continue;
        const auto id = switchBase(text_encoding::wideLenient(entry.substr(0, 16)));
        if (!id.empty() && (best.empty() || id < best)) best = id;
    }
    return best;
}

std::wstring n3dsTitleId(const std::filesystem::path& rom) {
    const auto header = readAt(rom, 0, 0x200);
    if (header.size() == 0x200) {
        if (std::memcmp(header.data() + 0x100, "NCSD", 4) == 0) return hex16(le64(header.data() + 0x108));
        if (std::memcmp(header.data() + 0x100, "NCCH", 4) == 0) return hex16(le64(header.data() + 0x118));
    }
    auto id = findHex16(rom.filename().wstring());
    return id.starts_with(L"0004") ? id : std::wstring{};
}

std::wstring wiiuTitleId(const std::filesystem::path& rom) {
    if (lowerExtension(rom) == L".rpx") {
        const auto xml = file_io::readText(rom.parent_path().parent_path() / L"meta" / L"meta.xml", 1024 * 1024);
        if (const auto tag = xml.find("<title_id"); tag != std::string::npos)
            if (const auto open = xml.find('>', tag); open != std::string::npos)
                if (const auto close = xml.find('<', open); close != std::string::npos)
                    if (auto id = findHex16(text_encoding::wideLenient(xml.substr(open + 1, close - open - 1))); !id.empty()) return id;
    }
    auto id = findHex16(rom.filename().wstring());
    return id.starts_with(L"0005") ? id : std::wstring{};
}

// Xbox 360: a program's execution info, found on a disc image through its own file system (XDVDFS).
std::wstring xbox360TitleId(const std::filesystem::path& rom) {
    const auto be32 = [](const uint8_t* at) { return uint32_t{at[0]} << 24 | uint32_t{at[1]} << 16 | uint32_t{at[2]} << 8 | at[3]; };
    const auto text = [](uint32_t id) { return id ? hex16(id).substr(8) : std::wstring{}; };
    const auto program = [&](uint64_t start) -> std::wstring {
        const auto head = readAt(rom, start, 4096);
        if (head.size() < 24 || std::memcmp(head.data(), "XEX2", 4) != 0) return {};
        const uint32_t count = std::min<uint32_t>(be32(head.data() + 20), 256);
        for (uint32_t i = 0; i < count && 24 + (i + 1) * 8 <= head.size(); ++i) {
            const auto* entry = head.data() + 24 + i * 8;
            if (be32(entry) != 0x00040006) continue;
            const auto info = readAt(rom, start + be32(entry + 4), 16);
            return info.size() == 16 ? text(be32(info.data() + 12)) : std::wstring{};
        }
        return {};
    };
    if (auto id = program(0); !id.empty()) return id;
    // A downloaded game's package (Games on Demand, Arcade).
    if (const auto head = readAt(rom, 0, 0x364); head.size() == 0x364)
        for (const char* magic : {"CON ", "LIVE", "PIRS"}) if (std::memcmp(head.data(), magic, 4) == 0) return text(be32(head.data() + 0x360));
    if (lowerExtension(rom) != L".iso") return {};
    for (const uint64_t part : {uint64_t{0}, uint64_t{0xFD90000}, uint64_t{0x2080000}, uint64_t{0x18300000}}) {
        const auto volume = readAt(rom, part + 32 * 2048, 28);
        if (volume.size() != 28 || std::memcmp(volume.data(), "MICROSOFT*XBOX*MEDIA", 20) != 0) continue;
        const auto files = readAt(rom, part + uint64_t{le32(volume.data() + 20)} * 2048, std::min<uint32_t>(le32(volume.data() + 24), 256 * 1024));
        // The folder's records are a search tree; each is aligned to four bytes and none crosses a sector.
        for (size_t at = 0; at + 14 <= files.size();) {
            const size_t length = files[at + 13];
            if (files[at] == 0xFF && files[at + 1] == 0xFF) { at = (at / 2048 + 1) * 2048; continue; }
            if (at + 14 + length > files.size()) break;
            if (sameName(std::string_view(reinterpret_cast<const char*>(files.data()) + at + 14, length), "default.xex"))
                return program(part + uint64_t{le32(files.data() + at + 4)} * 2048);
            at += (14 + length + 3) & ~size_t{3};
        }
    }
    return {};
}

std::string dolphinId(const std::filesystem::path& rom) {
    const auto header = readAt(rom, 0, 0x60);
    if (header.size() < 0x60) return {};
    uint64_t offset = 0;
    if (std::memcmp(header.data(), "RVZ\x01", 4) == 0 || std::memcmp(header.data(), "WIA\x01", 4) == 0) offset = 0x58;
    else if (std::memcmp(header.data(), "WBFS", 4) == 0) offset = 0x200;
    else if (std::memcmp(header.data(), "CISO", 4) == 0) offset = 0x8000;
    else {
        static constexpr uint8_t wii[] = {0x5D, 0x1C, 0x9E, 0xA3}, gamecube[] = {0xC2, 0x33, 0x9F, 0x3D};
        if (std::memcmp(header.data() + 0x18, wii, 4) != 0 && std::memcmp(header.data() + 0x1C, gamecube, 4) != 0) return {};
    }
    const auto id = offset ? readAt(rom, offset, 6) : std::vector<uint8_t>(header.begin(), header.begin() + 6);
    if (id.size() != 6) return {};
    std::string text(id.begin(), id.end());
    for (const char ch : text) if (!((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9'))) return {};
    return text;
}
} // namespace game_serials
