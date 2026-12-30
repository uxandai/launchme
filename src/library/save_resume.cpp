#include "save_resume.hpp"

#include "../i18n/i18n.hpp"
#include "../net/json.hpp"
#include "../platform/ascii_text.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <cwctype>

namespace save_resume {
namespace {

constexpr size_t max_save_bytes = 8u * 1024u * 1024u;
constexpr uint8_t team_cherry_key[32] = {
    'U','K','u','5','2','e','P','U','B','w','e','t','Z','9','w','N',
    'X','8','8','o','5','4','d','n','f','K','R','u','0','T','1','l'
};

// ---- Pure C++20 AES-256-ECB (FIPS-197) + Base64 ------------------------------------------------
// Self-contained so Windows, Linux and macOS decode Team Cherry saves identically with no extra libs.

constexpr std::array<uint8_t, 256> kSbox = {
    0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,
    0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,
    0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,
    0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,
    0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,
    0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
    0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,
    0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,
    0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,
    0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,
    0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,
    0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
    0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,
    0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,
    0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,
    0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16
};

constexpr std::array<uint8_t, 256> kInvSbox = {
    0x52,0x09,0x6a,0xd5,0x30,0x36,0xa5,0x38,0xbf,0x40,0xa3,0x9e,0x81,0xf3,0xd7,0xfb,
    0x7c,0xe3,0x39,0x82,0x9b,0x2f,0xff,0x87,0x34,0x8e,0x43,0x44,0xc4,0xde,0xe9,0xcb,
    0x54,0x7b,0x94,0x32,0xa6,0xc2,0x23,0x3d,0xee,0x4c,0x95,0x0b,0x42,0xfa,0xc3,0x4e,
    0x08,0x2e,0xa1,0x66,0x28,0xd9,0x24,0xb2,0x76,0x5b,0xa2,0x49,0x6d,0x8b,0xd1,0x25,
    0x72,0xf8,0xf6,0x64,0x86,0x68,0x98,0x16,0xd4,0xa4,0x5c,0xcc,0x5d,0x65,0xb6,0x92,
    0x6c,0x70,0x48,0x50,0xfd,0xed,0xb9,0xda,0x5e,0x15,0x46,0x57,0xa7,0x8d,0x9d,0x84,
    0x90,0xd8,0xab,0x00,0x8c,0xbc,0xd3,0x0a,0xf7,0xe4,0x58,0x05,0xb8,0xb3,0x45,0x06,
    0xd0,0x2c,0x1e,0x8f,0xca,0x3f,0x0f,0x02,0xc1,0xaf,0xbd,0x03,0x01,0x13,0x8a,0x6b,
    0x3a,0x91,0x11,0x41,0x4f,0x67,0xdc,0xea,0x97,0xf2,0xcf,0xce,0xf0,0xb4,0xe6,0x73,
    0x96,0xac,0x74,0x22,0xe7,0xad,0x35,0x85,0xe2,0xf9,0x37,0xe8,0x1c,0x75,0xdf,0x6e,
    0x47,0xf1,0x1a,0x71,0x1d,0x29,0xc5,0x89,0x6f,0xb7,0x62,0x0e,0xaa,0x18,0xbe,0x1b,
    0xfc,0x56,0x3e,0x4b,0xc6,0xd2,0x79,0x20,0x9a,0xdb,0xc0,0xfe,0x78,0xcd,0x5a,0xf4,
    0x1f,0xdd,0xa8,0x33,0x88,0x07,0xc7,0x31,0xb1,0x12,0x10,0x59,0x27,0x80,0xec,0x5f,
    0x60,0x51,0x7f,0xa9,0x19,0xb5,0x4a,0x0d,0x2d,0xe5,0x7a,0x9f,0x93,0xc9,0x9c,0xef,
    0xa0,0xe0,0x3b,0x4d,0xae,0x2a,0xf5,0xb0,0xc8,0xeb,0xbb,0x3c,0x83,0x53,0x99,0x61,
    0x17,0x2b,0x04,0x7e,0xba,0x77,0xd6,0x26,0xe1,0x69,0x14,0x63,0x55,0x21,0x0c,0x7d
};

uint8_t gfMul(uint8_t a, uint8_t b) {
    uint8_t p = 0;
    for (int i = 0; i < 8; ++i) {
        if (b & 1u) p ^= a;
        const bool hi = (a & 0x80u) != 0;
        a = static_cast<uint8_t>(a << 1u);
        if (hi) a ^= 0x1bu;
        b >>= 1u;
    }
    return p;
}

std::array<uint8_t, 240> aes256Expand(const uint8_t key[32]) {
    std::array<uint8_t, 240> rk{};
    std::memcpy(rk.data(), key, 32);
    static constexpr uint8_t rcon[7] = {0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40};
    int rcon_i = 0;
    for (size_t i = 32; i < 240; i += 4) {
        uint8_t t[4] = {rk[i - 4], rk[i - 3], rk[i - 2], rk[i - 1]};
        if (i % 32 == 0) {
            const uint8_t tmp = t[0];
            t[0] = static_cast<uint8_t>(kSbox[t[1]] ^ rcon[rcon_i++]);
            t[1] = kSbox[t[2]];
            t[2] = kSbox[t[3]];
            t[3] = kSbox[tmp];
        } else if (i % 32 == 16) {
            for (uint8_t& b : t) b = kSbox[b];
        }
        for (size_t j = 0; j < 4; ++j) rk[i + j] = static_cast<uint8_t>(rk[i - 32 + j] ^ t[j]);
    }
    return rk;
}

void addRoundKey(uint8_t s[16], const uint8_t* rk) {
    for (int i = 0; i < 16; ++i) s[i] ^= rk[i];
}

void aes256DecryptBlock(const std::array<uint8_t, 240>& rk, const uint8_t in[16], uint8_t out[16]) {
    uint8_t s[16];
    std::memcpy(s, in, 16);
    addRoundKey(s, rk.data() + 14 * 16);
    for (int round = 13; round >= 0; --round) {
        // InvShiftRows
        uint8_t t = s[13]; s[13] = s[9]; s[9] = s[5]; s[5] = s[1]; s[1] = t;
        std::swap(s[2], s[10]); std::swap(s[6], s[14]);
        t = s[3]; s[3] = s[7]; s[7] = s[11]; s[11] = s[15]; s[15] = t;
        // InvSubBytes
        for (uint8_t& b : s) b = kInvSbox[b];
        addRoundKey(s, rk.data() + round * 16);
        if (round > 0) {
            // InvMixColumns
            for (int c = 0; c < 4; ++c) {
                const int o = c * 4;
                const uint8_t a0 = s[o], a1 = s[o + 1], a2 = s[o + 2], a3 = s[o + 3];
                s[o]     = static_cast<uint8_t>(gfMul(a0, 14) ^ gfMul(a1, 11) ^ gfMul(a2, 13) ^ gfMul(a3, 9));
                s[o + 1] = static_cast<uint8_t>(gfMul(a0, 9)  ^ gfMul(a1, 14) ^ gfMul(a2, 11) ^ gfMul(a3, 13));
                s[o + 2] = static_cast<uint8_t>(gfMul(a0, 13) ^ gfMul(a1, 9)  ^ gfMul(a2, 14) ^ gfMul(a3, 11));
                s[o + 3] = static_cast<uint8_t>(gfMul(a0, 11) ^ gfMul(a1, 13) ^ gfMul(a2, 9)  ^ gfMul(a3, 14));
            }
        }
    }
    std::memcpy(out, s, 16);
}

void aes256EncryptBlock(const std::array<uint8_t, 240>& rk, const uint8_t in[16], uint8_t out[16]) {
    uint8_t s[16];
    std::memcpy(s, in, 16);
    addRoundKey(s, rk.data());
    for (int round = 1; round <= 14; ++round) {
        for (uint8_t& b : s) b = kSbox[b];
        // ShiftRows
        uint8_t t = s[1]; s[1] = s[5]; s[5] = s[9]; s[9] = s[13]; s[13] = t;
        std::swap(s[2], s[10]); std::swap(s[6], s[14]);
        t = s[15]; s[15] = s[11]; s[11] = s[7]; s[7] = s[3]; s[3] = t;
        if (round < 14) {
            for (int c = 0; c < 4; ++c) {
                const int o = c * 4;
                const uint8_t a0 = s[o], a1 = s[o + 1], a2 = s[o + 2], a3 = s[o + 3];
                s[o]     = static_cast<uint8_t>(gfMul(a0, 2) ^ gfMul(a1, 3) ^ a2 ^ a3);
                s[o + 1] = static_cast<uint8_t>(a0 ^ gfMul(a1, 2) ^ gfMul(a2, 3) ^ a3);
                s[o + 2] = static_cast<uint8_t>(a0 ^ a1 ^ gfMul(a2, 2) ^ gfMul(a3, 3));
                s[o + 3] = static_cast<uint8_t>(gfMul(a0, 3) ^ a1 ^ a2 ^ gfMul(a3, 2));
            }
        }
        addRoundKey(s, rk.data() + round * 16);
    }
    std::memcpy(out, s, 16);
}

std::optional<std::vector<uint8_t>> base64Decode(std::string_view input) {
    static constexpr std::array<int8_t, 128> kDec = [] {
        std::array<int8_t, 128> t{};
        t.fill(-1);
        for (int i = 0; i < 26; ++i) t[static_cast<size_t>('A' + i)] = static_cast<int8_t>(i);
        for (int i = 0; i < 26; ++i) t[static_cast<size_t>('a' + i)] = static_cast<int8_t>(26 + i);
        for (int i = 0; i < 10; ++i) t[static_cast<size_t>('0' + i)] = static_cast<int8_t>(52 + i);
        t['+'] = 62;
        t['/'] = 63;
        return t;
    }();
    std::vector<uint8_t> out;
    out.reserve(input.size() * 3 / 4);
    uint32_t acc = 0;
    int bits = 0;
    for (unsigned char ch : input) {
        if (ch == ' ' || ch == '\r' || ch == '\n' || ch == '\t') continue;
        if (ch == '=') break;
        if (ch >= 128 || kDec[ch] < 0) return std::nullopt;
        acc = (acc << 6u) | static_cast<uint32_t>(kDec[ch]);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<uint8_t>((acc >> bits) & 0xFFu));
        }
    }
    return out;
}

std::string base64Encode(const std::vector<uint8_t>& bytes) {
    static constexpr char kEnc[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((bytes.size() + 2) / 3) * 4);
    for (size_t i = 0; i < bytes.size(); i += 3) {
        const uint32_t v = (static_cast<uint32_t>(bytes[i]) << 16u) |
                           (i + 1 < bytes.size() ? static_cast<uint32_t>(bytes[i + 1]) << 8u : 0u) |
                           (i + 2 < bytes.size() ? static_cast<uint32_t>(bytes[i + 2]) : 0u);
        out.push_back(kEnc[(v >> 18u) & 63u]);
        out.push_back(kEnc[(v >> 12u) & 63u]);
        out.push_back(i + 1 < bytes.size() ? kEnc[(v >> 6u) & 63u] : '=');
        out.push_back(i + 2 < bytes.size() ? kEnc[v & 63u] : '=');
    }
    return out;
}

// ---- Path & safety helpers ---------------------------------------------------------------------

bool isRegularSafeFile(const std::filesystem::path& path) {
    std::error_code ec;
    const auto st = std::filesystem::symlink_status(path, ec);
    if (ec || std::filesystem::is_symlink(st) || !std::filesystem::is_regular_file(st)) return false;
    const auto size = std::filesystem::file_size(path, ec);
    return !ec && size > 0 && size <= max_save_bytes;
}

bool isSafeDirectory(const std::filesystem::path& path) {
    std::error_code ec;
    const auto st = std::filesystem::symlink_status(path, ec);
    return !ec && !std::filesystem::is_symlink(st) && std::filesystem::is_directory(st);
}

uint64_t fileUnixTime(const std::filesystem::path& path) {
    std::error_code ec;
    const auto ft = std::filesystem::last_write_time(path, ec);
    if (ec) return 0;
    const auto sys = std::chrono::clock_cast<std::chrono::system_clock>(ft);
    const auto sec = std::chrono::duration_cast<std::chrono::seconds>(sys.time_since_epoch()).count();
    return sec > 0 ? static_cast<uint64_t>(sec) : 0;
}

std::optional<std::string> readSafeBytes(const std::filesystem::path& path) {
    if (!isRegularSafeFile(path)) return std::nullopt;
    const auto bytes = file_io::readBytes(path, max_save_bytes);
    if (bytes.empty()) return std::nullopt;
    return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

std::filesystem::path homeDir() {
#ifdef _WIN32
    wchar_t* home = nullptr;
    size_t len = 0;
    if (_wdupenv_s(&home, &len, L"USERPROFILE") == 0 && home) {
        std::filesystem::path result(home);
        std::free(home);
        return result;
    }
    return {};
#else
    if (const char* home = std::getenv("HOME"); home && *home) return std::filesystem::path(home);
    return {};
#endif
}

std::vector<std::filesystem::path> defaultRootsFor(std::string_view id, uint32_t app_id) {
    std::vector<std::filesystem::path> roots;
    const auto home = homeDir();
    if (home.empty()) return roots;
    auto push = [&](std::filesystem::path p) {
        if (isSafeDirectory(p)) roots.push_back(std::move(p));
    };
#ifdef _WIN32
    const auto local_low = home / L"AppData" / L"LocalLow";
    if (id == "hollow_knight") push(local_low / L"Team Cherry" / L"Hollow Knight");
    else if (id == "silksong") push(local_low / L"Team Cherry" / L"Hollow Knight Silksong");
    else if (id == "esoteric_ebb") push(local_low / L"Christoffer Bodegard" / L"Esoteric Ebb");
    (void)app_id;
#elif defined(__APPLE__)
    const auto app_support = home / "Library" / "Application Support";
    if (id == "hollow_knight") push(app_support / "unity.Team Cherry.Hollow Knight");
    else if (id == "silksong") push(app_support / "unity.Team Cherry.Hollow Knight Silksong");
    else if (id == "esoteric_ebb") push(app_support / "Christoffer Bodegard" / "Esoteric Ebb");
    (void)app_id;
#else
    const auto unity = home / ".config" / "unity3d";
    if (id == "hollow_knight") push(unity / "Team Cherry" / "Hollow Knight");
    else if (id == "silksong") push(unity / "Team Cherry" / "Hollow Knight Silksong");
    else if (id == "esoteric_ebb") push(unity / "Christoffer Bodegard" / "Esoteric Ebb");
    // Steam Proton prefixes (native Steam + Flatpak).
    if (app_id) {
        const std::string sub = id == "hollow_knight" ? "Team Cherry/Hollow Knight" :
                                id == "silksong" ? "Team Cherry/Hollow Knight Silksong" :
                                "Christoffer Bodegard/Esoteric Ebb";
        for (const auto& steam : {home / ".local/share/Steam", home / ".steam/steam",
                                  home / ".var/app/com.valvesoftware.Steam/.local/share/Steam"}) {
            push(steam / "steamapps/compatdata" / std::to_string(app_id) / "pfx/drive_c/users/steamuser/AppData/LocalLow" / sub);
        }
    }
#endif
    return roots;
}

// ---- Formatting helpers ------------------------------------------------------------------------

std::wstring formatHoursMinutes(double seconds) {
    if (!std::isfinite(seconds) || seconds < 60.0) return {};
    const auto total_minutes = static_cast<uint64_t>(seconds / 60.0);
    const auto hours = total_minutes / 60;
    const auto mins = total_minutes % 60;
    if (hours == 0) return std::to_wstring(mins) + L"m";
    return std::to_wstring(hours) + L"h " + (mins < 10 ? L"0" : L"") + std::to_wstring(mins) + L"m";
}

std::wstring formatGrouped(int64_t value) {
    const std::wstring raw = std::to_wstring(value < 0 ? -value : value);
    std::wstring out;
    if (value < 0) out += L'-';
    for (size_t i = 0; i < raw.size(); ++i) {
        if (i > 0 && (raw.size() - i) % 3 == 0) out += L' ';
        out += raw[i];
    }
    return out;
}

std::wstring humanizeToken(std::string_view raw) {
    std::string clean;
    clean.reserve(raw.size());
    bool upper_next = true;
    for (unsigned char c : raw) {
        if (c == '_' || c == '-') {
            if (!clean.empty() && clean.back() != ' ') clean.push_back(' ');
            upper_next = true;
        } else if (c >= 32 && c < 127) {
            if (upper_next && c >= 'a' && c <= 'z') clean.push_back(static_cast<char>(c - 32));
            else if (!upper_next && c >= 'A' && c <= 'Z') clean.push_back(static_cast<char>(c + 32));
            else clean.push_back(static_cast<char>(c));
            upper_next = (c == ' ');
        }
    }
    while (!clean.empty() && clean.back() == ' ') clean.pop_back();
    return text_encoding::wideLenient(clean);
}

// ---- Hollow Knight -----------------------------------------------------------------------------

std::wstring hollowKnightZoneName(int zone) {
    // Unity GlobalEnums.MapZone values from Hollow Knight.
    switch (zone) {
    case 2: return L"King's Pass";
    case 3: return L"Dirtmouth";
    case 4: return L"Forgotten Crossroads";
    case 5: return L"Crystal Peak";
    case 6: return L"Greenpath";
    case 7: return L"City of Tears";
    case 8: return L"Fungal Wastes";
    case 9: return L"Deepnest";
    case 10: return L"Howling Cliffs";
    case 11: return L"Resting Grounds";
    case 12: return L"Royal Waterways";
    case 13: return L"Ancient Basin";
    case 14: return L"Kingdom's Edge";
    case 15: return L"Fog Canyon";
    case 16: return L"Queen's Gardens";
    case 17: return L"The Hive";
    case 18: return L"The Abyss";
    case 19: return L"White Palace";
    case 20: return L"Colosseum of Fools";
    case 21: return L"Godhome";
    case 22: return L"Black Egg Temple";
    default: return {};
    }
}

std::wstring hollowKnightZoneFromName(std::string_view name) {
    if (name == "CROSSROADS" || name == "TOWN") return name == "TOWN" ? L"Dirtmouth" : L"Forgotten Crossroads";
    if (name == "GREEN_PATH") return L"Greenpath";
    if (name == "FUNGAL_WASTES" || name == "MANTIS_VILLAGE") return L"Fungal Wastes";
    if (name == "CITY" || name == "SOUL_SOCIETY" || name == "LURIENS_TOWER") return L"City of Tears";
    if (name == "MINES" || name == "PEAK") return L"Crystal Peak";
    if (name == "RESTING_GROUNDS") return L"Resting Grounds";
    if (name == "WATERWAYS") return L"Royal Waterways";
    if (name == "ABYSS" || name == "ANCIENT_BASIN") return L"Ancient Basin";
    if (name == "DEEPNEST" || name == "DISTANT_VILLAGE") return L"Deepnest";
    if (name == "OUTSKIRTS" || name == "COLOSSEUM") return L"Kingdom's Edge";
    if (name == "FOG_CANYON") return L"Fog Canyon";
    if (name == "ROYAL_GARDENS") return L"Queen's Gardens";
    if (name == "CLIFFS") return L"Howling Cliffs";
    if (name == "HIVE") return L"The Hive";
    if (name == "WHITE_PALACE") return L"White Palace";
    if (name == "GODS_GLORY") return L"Godhome";
    return humanizeToken(name);
}

std::wstring hollowKnightSceneFallback(std::string_view scene) {
    if (scene.starts_with("Town")) return L"Dirtmouth";
    if (scene.starts_with("Crossroads_")) return L"Forgotten Crossroads";
    if (scene.starts_with("Fungus1_")) return L"Greenpath";
    if (scene.starts_with("Fungus2_")) return L"Fungal Wastes";
    if (scene.starts_with("Fungus3_")) return L"Fog Canyon";
    if (scene.starts_with("Ruins1_") || scene.starts_with("Ruins2_")) return L"City of Tears";
    if (scene.starts_with("Mines_")) return L"Crystal Peak";
    if (scene.starts_with("RestingGrounds_")) return L"Resting Grounds";
    if (scene.starts_with("Waterways_")) return L"Royal Waterways";
    if (scene.starts_with("Abyss_")) return L"Ancient Basin";
    if (scene.starts_with("Deepnest_")) return L"Deepnest";
    if (scene.starts_with("Deepnest_East_")) return L"Kingdom's Edge";
    if (scene.starts_with("Cliffs_")) return L"Howling Cliffs";
    if (scene.starts_with("Hive_")) return L"The Hive";
    if (scene.starts_with("White_Palace_")) return L"White Palace";
    if (scene.starts_with("GG_")) return L"Godhome";
    return humanizeToken(scene);
}

bool isUserSlotFile(const std::filesystem::path& p) {
    const auto name = ascii_text::lower(p.filename().string());
    return name.size() == 9 && name.starts_with("user") && name[4] >= '1' && name[4] <= '4' && name.ends_with(".dat");
}

bool isNumericFolder(const std::filesystem::path& p) {
    const auto name = p.filename().string();
    return !name.empty() && std::all_of(name.begin(), name.end(), [](unsigned char c) { return c >= '0' && c <= '9'; });
}

std::vector<std::filesystem::path> newestFirst(std::vector<std::filesystem::path> files) {
    std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) {
        return fileUnixTime(a) > fileUnixTime(b);
    });
    return files;
}

// ---- Silksong ----------------------------------------------------------------------------------

std::wstring silksongAreaName(std::string_view area, std::string_view scene) {
    if (!area.empty() && area != "NONE") {
        const auto lo = ascii_text::lower(area);
        if (lo == "wilds") return L"Far Fields";
        if (lo == "bonetown" || lo == "bone_forest" || lo == "marrow") return L"The Marrow";
        if (lo == "moss_grotto" || lo == "moss") return L"Moss Grotto";
        if (lo == "deep_docks" || lo == "docks") return L"Deep Docks";
        if (lo == "greymoor") return L"Greymoor";
        if (lo == "bellhart") return L"Bellhart";
        if (lo == "shellwood") return L"Shellwood";
        if (lo == "citadel") return L"The Citadel";
        if (lo == "choral_chambers") return L"Choral Chambers";
        if (lo == "blasted_steps") return L"Blasted Steps";
        if (lo == "sinner_road" || lo == "sinners_road") return L"Sinner's Road";
        if (lo == "bilewater") return L"Bilewater";
        if (lo == "underworks") return L"Underworks";
        if (lo == "cogwork_core") return L"Cogwork Core";
        if (lo == "whispering_vaults") return L"Whispering Vaults";
        if (lo == "mount_fay") return L"Mount Fay";
        if (lo == "cradle") return L"The Cradle";
        return humanizeToken(area);
    }
    if (!scene.empty()) {
        if (scene.starts_with("Bellshrine_")) return L"Bellshrine";
        if (scene.starts_with("Bone_")) return L"The Marrow";
        if (scene.starts_with("Tut_")) return L"Moss Grotto";
        return humanizeToken(scene);
    }
    return {};
}

// ---- Easy Save 3 JSON sanitizer ----------------------------------------------------------------

std::string sanitizeEs3Json(std::string_view source) {
    // Easy Save 3 occasionally emits \' inside double-quoted JSON strings (non-standard JSON).
    std::string out;
    out.reserve(source.size());
    bool in_string = false;
    for (size_t i = 0; i < source.size(); ++i) {
        const char ch = source[i];
        if (!in_string) {
            if (ch == '"') in_string = true;
            out.push_back(ch);
            continue;
        }
        if (ch == '\\' && i + 1 < source.size()) {
            const char next = source[i + 1];
            if (next == '\'') {
                out.push_back('\'');
                ++i;
                continue;
            }
            out.push_back(ch);
            out.push_back(next);
            ++i;
            continue;
        }
        if (ch == '"') in_string = false;
        out.push_back(ch);
    }
    return out;
}

const json::Value* es3Value(const json::Value& root, std::string_view key) {
    const auto* slot = root.get(key);
    if (!slot || slot->type != json::Value::Type::object) return nullptr;
    return slot->get("value");
}

bool normalizedTitleEquals(std::wstring_view a, std::wstring_view b) {
    auto norm = [](std::wstring_view s) {
        std::wstring out;
        for (wchar_t ch : s) {
            if (std::iswalnum(ch)) out.push_back(static_cast<wchar_t>(std::towlower(ch)));
        }
        return out;
    };
    return norm(a) == norm(b);
}

constexpr SupportedGame kCatalog[] = {
    {"hollow_knight", L"Hollow Knight", 367520},
    {"silksong", L"Hollow Knight: Silksong", 1030300},
    {"esoteric_ebb", L"Esoteric Ebb", 2057760},
};

} // namespace

std::span<const SupportedGame> catalog() { return kCatalog; }

const SupportedGame* findById(std::string_view id) {
    for (const auto& item : kCatalog) if (id == item.id) return &item;
    return nullptr;
}

const SupportedGame* match(const Game& game) {
    if (game.app_id) {
        for (const auto& item : kCatalog) if (item.steam_app_id == game.app_id) return &item;
    }
    for (const auto& item : kCatalog) {
        if (normalizedTitleEquals(game.name, item.name)) return &item;
    }
    return nullptr;
}

std::optional<std::string> decryptTeamCherrySave(std::string_view bytes) {
    // .NET BinaryFormatter SerializedStreamHeader (17 B) + BinaryObjectString tag & ObjectId (5 B) = 22 B.
    static constexpr uint8_t kHeader[17] = {
        0x00, 0x01, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF,
        0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
    };
    if (bytes.size() < 24 || std::memcmp(bytes.data(), kHeader, 17) != 0) return std::nullopt;
    if (static_cast<uint8_t>(bytes[17]) != 0x06) return std::nullopt; // BinaryObjectString
    size_t pos = 22;
    size_t len = 0;
    int shift = 0;
    for (int i = 0; i < 5; ++i) {
        if (pos >= bytes.size()) return std::nullopt;
        const uint8_t b = static_cast<uint8_t>(bytes[pos++]);
        len |= static_cast<size_t>(b & 0x7Fu) << shift;
        if ((b & 0x80u) == 0) break;
        shift += 7;
    }
    if (len == 0 || len > max_save_bytes || pos + len > bytes.size()) return std::nullopt;
    const auto cipher = base64Decode(bytes.substr(pos, len));
    if (!cipher || cipher->empty() || cipher->size() % 16 != 0) return std::nullopt;

    const auto rk = aes256Expand(team_cherry_key);
    std::string plain(cipher->size(), '\0');
    for (size_t i = 0; i < cipher->size(); i += 16) {
        aes256DecryptBlock(rk, cipher->data() + i, reinterpret_cast<uint8_t*>(plain.data() + i));
    }
    // PKCS#7 unpad
    const uint8_t pad = static_cast<uint8_t>(plain.back());
    if (pad == 0 || pad > 16 || pad > plain.size()) return std::nullopt;
    for (size_t i = plain.size() - pad; i < plain.size(); ++i) {
        if (static_cast<uint8_t>(plain[i]) != pad) return std::nullopt;
    }
    plain.resize(plain.size() - pad);
    return plain;
}

std::string encryptTeamCherrySave(std::string_view json_utf8) {
    const size_t pad = 16 - (json_utf8.size() % 16);
    std::vector<uint8_t> padded(json_utf8.begin(), json_utf8.end());
    padded.insert(padded.end(), pad, static_cast<uint8_t>(pad));
    const auto rk = aes256Expand(team_cherry_key);
    std::vector<uint8_t> cipher(padded.size());
    for (size_t i = 0; i < padded.size(); i += 16) {
        aes256EncryptBlock(rk, padded.data() + i, cipher.data() + i);
    }
    const std::string b64 = base64Encode(cipher);
    static constexpr uint8_t kPrefix[22] = {
        0x00, 0x01, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF,
        0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x06, 0x01, 0x00, 0x00, 0x00
    };
    std::string out(reinterpret_cast<const char*>(kPrefix), sizeof(kPrefix));
    size_t n = b64.size();
    do {
        uint8_t b = static_cast<uint8_t>(n & 0x7Fu);
        n >>= 7u;
        if (n > 0) b |= 0x80u;
        out.push_back(static_cast<char>(b));
    } while (n > 0);
    out.append(b64);
    out.push_back(0x0B); // MessageEnd
    return out;
}

std::optional<Entry> parseHollowKnightFile(const std::filesystem::path& file) {
    const auto raw = readSafeBytes(file);
    if (!raw) return std::nullopt;
    const auto plain = decryptTeamCherrySave(*raw);
    if (!plain) return std::nullopt;
    const auto doc = json::parse(*plain, max_save_bytes);
    if (!doc || doc->type != json::Value::Type::object) return std::nullopt;
    const auto* pd = doc->get("playerData");
    if (!pd || pd->type != json::Value::Type::object) return std::nullopt;

    Entry entry;
    entry.game_id = "hollow_knight";
    entry.saved_at = fileUnixTime(file);

    // Location: mapZone enum (int or string) -> fallback respawnScene.
    if (const auto* mz = pd->get("mapZone")) {
        if (mz->type == json::Value::Type::number) entry.title = hollowKnightZoneName(static_cast<int>(mz->numeric));
        else if (mz->type == json::Value::Type::string) entry.title = hollowKnightZoneFromName(mz->text);
    }
    if (entry.title.empty()) {
        if (const auto* rs = pd->get("respawnScene"); rs && rs->type == json::Value::Type::string && !rs->text.empty())
            entry.title = hollowKnightSceneFallback(rs->text);
    }
    if (entry.title.empty()) return std::nullopt;

    // Optional subtitle: waiting Shade or Steel Soul mode.
    const auto* soul_limited = pd->get("soulLimited");
    const auto* shade_scene = pd->get("shadeScene");
    if (soul_limited && soul_limited->type == json::Value::Type::boolean && soul_limited->flag &&
        shade_scene && shade_scene->type == json::Value::Type::string && !shade_scene->text.empty() && shade_scene->text != "None") {
        std::wstring shade_zone;
        if (const auto* sz = pd->get("shadeMapZone")) {
            if (sz->type == json::Value::Type::number) shade_zone = hollowKnightZoneName(static_cast<int>(sz->numeric));
            else if (sz->type == json::Value::Type::string) shade_zone = hollowKnightZoneFromName(sz->text);
        }
        const int geo_pool = pd->get("geoPool") ? pd->get("geoPool")->intOr(0) : 0;
        entry.detail = tr(L"Cień czeka");
        if (!shade_zone.empty()) entry.detail += L": " + shade_zone;
        if (geo_pool > 0) entry.detail += L" (" + formatGrouped(geo_pool) + L" Geo)";
    } else if (const auto* perm = pd->get("permadeathMode"); perm && perm->intOr(0) == 1) {
        entry.detail = L"Steel Soul";
    }

    // Stats row (progress, currency, masks, nail, playtime).
    if (const auto* pct = pd->get("completionPercent"); pct && pct->type == json::Value::Type::number && pct->numeric > 0.0) {
        entry.stats.push_back(std::to_wstring(static_cast<int>(std::round(pct->numeric))) + L"%");
    }
    if (const auto* geo = pd->get("geo"); geo && geo->type == json::Value::Type::number && geo->numeric >= 0.0) {
        entry.stats.push_back(formatGrouped(static_cast<int64_t>(geo->numeric)) + L" Geo");
    }
    if (const auto* masks = pd->get("maxHealthBase"); masks && masks->intOr(0) > 0) {
        entry.stats.push_back(std::wstring(tr(L"Maski")) + L": " + std::to_wstring(masks->intOr(0)));
    }
    if (const auto* nail = pd->get("nailSmithUpgrades"); nail && nail->intOr(0) > 0) {
        entry.stats.push_back(std::wstring(tr(L"Ostrze")) + L" +" + std::to_wstring(nail->intOr(0)));
    }
    if (const auto* pt = pd->get("playTime"); pt && pt->type == json::Value::Type::number) {
        if (auto dur = formatHoursMinutes(pt->numeric); !dur.empty()) entry.stats.push_back(std::move(dur));
    }
    return entry;
}

std::optional<Entry> parseSilksongFile(const std::filesystem::path& file) {
    const auto raw = readSafeBytes(file);
    if (!raw) return std::nullopt;
    const auto plain = decryptTeamCherrySave(*raw);
    if (!plain) return std::nullopt;
    const auto doc = json::parse(*plain, max_save_bytes);
    if (!doc || doc->type != json::Value::Type::object) return std::nullopt;
    const auto* pd = doc->get("playerData");
    if (!pd || pd->type != json::Value::Type::object) return std::nullopt;

    Entry entry;
    entry.game_id = "silksong";
    entry.saved_at = fileUnixTime(file);

    std::string area_raw, scene_raw;
    if (const auto* a = pd->get("currentArea"); a && a->type == json::Value::Type::string) area_raw = a->text;
    if (const auto* s = pd->get("respawnScene"); s && s->type == json::Value::Type::string) scene_raw = s->text;
    const std::wstring area = silksongAreaName(area_raw, scene_raw);

    // Active quest from QuestCompletionData.savedData (IsAccepted && !IsCompleted).
    std::wstring active_quest;
    if (const auto* qd = pd->get("QuestCompletionData"); qd && qd->type == json::Value::Type::object) {
        if (const auto* saved = qd->get("savedData"); saved && saved->type == json::Value::Type::array) {
            for (const auto& item : saved->elements) {
                const auto* name = item.get("Name");
                const auto* data = item.get("Data");
                if (!name || name->type != json::Value::Type::string || !data) continue;
                const auto* acc = data->get("IsAccepted");
                const auto* comp = data->get("IsCompleted");
                if (acc && acc->type == json::Value::Type::boolean && acc->flag &&
                    (!comp || comp->type != json::Value::Type::boolean || !comp->flag)) {
                    active_quest = humanizeToken(name->text);
                }
            }
        }
    }

    const bool act3 = pd->get("act3MapUpdated") && pd->get("act3MapUpdated")->type == json::Value::Type::boolean && pd->get("act3MapUpdated")->flag;
    if (!area.empty()) {
        entry.title = area;
        if (!active_quest.empty()) {
            entry.detail = active_quest;
            if (act3) entry.detail += L" · " + std::wstring(tr(L"Akt III"));
        } else if (act3) {
            entry.detail = tr(L"Akt III");
        }
    } else if (!active_quest.empty()) {
        entry.title = active_quest;
        if (act3) entry.detail = tr(L"Akt III");
    }
    if (entry.title.empty()) return std::nullopt;

    if (const auto* pct = pd->get("completionPercentage"); pct && pct->type == json::Value::Type::number && pct->numeric > 0.0) {
        entry.stats.push_back(std::to_wstring(static_cast<int>(std::round(pct->numeric))) + L"%");
    }
    if (const auto* rosaries = pd->get("geo"); rosaries && rosaries->type == json::Value::Type::number && rosaries->numeric > 0.0) {
        entry.stats.push_back(formatGrouped(static_cast<int64_t>(rosaries->numeric)) + L" Rosaries");
    }
    if (const auto* shards = pd->get("ShellShards"); shards && shards->type == json::Value::Type::number && shards->numeric > 0.0) {
        entry.stats.push_back(formatGrouped(static_cast<int64_t>(shards->numeric)) + L" Shards");
    }
    if (const auto* masks = pd->get("maxHealthBase"); masks && masks->intOr(0) > 0) {
        entry.stats.push_back(std::wstring(tr(L"Maski")) + L": " + std::to_wstring(masks->intOr(0)));
    }
    if (const auto* silk = pd->get("silkMax"); silk && silk->intOr(0) > 0) {
        entry.stats.push_back(std::wstring(tr(L"Jedwab")) + L": " + std::to_wstring(silk->intOr(0)));
    }
    if (const auto* needle = pd->get("nailUpgrades"); needle && needle->intOr(0) > 0) {
        entry.stats.push_back(std::wstring(tr(L"Igła")) + L" +" + std::to_wstring(needle->intOr(0)));
    }
    if (const auto* pt = pd->get("playTime"); pt && pt->type == json::Value::Type::number) {
        if (auto dur = formatHoursMinutes(pt->numeric); !dur.empty()) entry.stats.push_back(std::move(dur));
    }
    return entry;
}

std::optional<Entry> parseEsotericEbbFile(const std::filesystem::path& file) {
    const auto raw = readSafeBytes(file);
    if (!raw) return std::nullopt;
    const auto sanitized = sanitizeEs3Json(*raw);
    const auto doc = json::parse(sanitized, max_save_bytes);
    if (!doc || doc->type != json::Value::Type::object) return std::nullopt;

    const auto* scene = es3Value(*doc, "ActiveScene");
    if (!scene || scene->type != json::Value::Type::string || scene->text.empty()) return std::nullopt;

    Entry entry;
    entry.game_id = "esoteric_ebb";
    entry.saved_at = fileUnixTime(file);
    entry.title = text_encoding::wideLenient(scene->text);

    // Day & clock as short subtitle.
    const auto* day = es3Value(*doc, "Day");
    const auto* hours = es3Value(*doc, "Hours");
    const auto* minutes = es3Value(*doc, "Minutes");
    if (day && day->type == json::Value::Type::number && day->numeric >= 1.0) {
        entry.detail = std::wstring(tr(L"Dzień")) + L" " + std::to_wstring(static_cast<int>(day->numeric));
        if (hours && minutes && hours->type == json::Value::Type::number && minutes->type == json::Value::Type::number) {
            const int h = std::clamp(static_cast<int>(hours->numeric), 0, 23);
            const int m = std::clamp(static_cast<int>(minutes->numeric), 0, 59);
            entry.detail += L" · " + (h < 10 ? std::wstring(L"0") : std::wstring{}) + std::to_wstring(h) +
                            L":" + (m < 10 ? std::wstring(L"0") : std::wstring{}) + std::to_wstring(m);
        }
    }

    // Compact stats row: level, Crowns (currency), HP, XP.
    if (const auto* lvl = es3Value(*doc, "LVL"); lvl && lvl->intOr(0) > 0) {
        entry.stats.push_back(std::wstring(tr(L"Poz.")) + L" " + std::to_wstring(lvl->intOr(0)));
    }
    int crowns = -1;
    if (const auto* items = es3Value(*doc, "PCItems"); items && items->type == json::Value::Type::array) {
        for (const auto& item : items->elements) {
            if (item.stringOr() == "Crowns") continue;
            if (const auto* nm = item.get("itemName"); nm && nm->type == json::Value::Type::string && nm->text == "Crowns") {
                if (const auto* amt = item.get("Amount"); amt && amt->type == json::Value::Type::number) {
                    crowns = static_cast<int>(amt->numeric);
                    break;
                }
            }
        }
    }
    if (crowns >= 0) {
        entry.stats.push_back(formatGrouped(crowns) + L" " + std::wstring(tr(L"Koron")));
    }
    const auto* hp = es3Value(*doc, "PCHP");
    const auto* max_hp = es3Value(*doc, "PCMAXHP");
    if (hp && max_hp && max_hp->intOr(0) > 0) {
        entry.stats.push_back(L"HP " + std::to_wstring(hp->intOr(0)) + L"/" + std::to_wstring(max_hp->intOr(0)));
    }
    if (const auto* xp = es3Value(*doc, "EXP"); xp && xp->intOr(0) > 0) {
        entry.stats.push_back(L"XP " + formatGrouped(xp->intOr(0)));
    }
    return entry;
}

std::optional<Entry> readForGame(std::string_view id, const std::vector<std::filesystem::path>& roots_override) {
    const auto* spec = findById(id);
    if (!spec) return std::nullopt;
    const auto roots = roots_override.empty() ? defaultRootsFor(spec->id, spec->steam_app_id) : roots_override;
    if (roots.empty()) return std::nullopt;

    std::vector<std::filesystem::path> candidates;
    std::error_code ec;
    if (id == "hollow_knight") {
        for (const auto& root : roots) {
            if (!isSafeDirectory(root)) continue;
            for (const auto& it : std::filesystem::directory_iterator(root, ec)) {
                if (isUserSlotFile(it.path()) && isRegularSafeFile(it.path())) candidates.push_back(it.path());
            }
        }
        for (const auto& file : newestFirst(std::move(candidates))) {
            if (auto entry = parseHollowKnightFile(file)) return entry;
        }
    } else if (id == "silksong") {
        for (const auto& root : roots) {
            if (!isSafeDirectory(root)) continue;
            for (const auto& it : std::filesystem::directory_iterator(root, ec)) {
                if (isUserSlotFile(it.path()) && isRegularSafeFile(it.path())) {
                    candidates.push_back(it.path());
                } else if (isNumericFolder(it.path()) && isSafeDirectory(it.path())) {
                    std::error_code ec2;
                    for (const auto& sub : std::filesystem::directory_iterator(it.path(), ec2)) {
                        if (isUserSlotFile(sub.path()) && isRegularSafeFile(sub.path())) candidates.push_back(sub.path());
                    }
                }
            }
        }
        for (const auto& file : newestFirst(std::move(candidates))) {
            if (auto entry = parseSilksongFile(file)) return entry;
        }
    } else if (id == "esoteric_ebb") {
        for (const auto& root : roots) {
            if (!isSafeDirectory(root)) continue;
            for (const auto& folder : {root / "SaveFiles", root}) {
                if (!isSafeDirectory(folder)) continue;
                std::error_code ec2;
                for (const auto& it : std::filesystem::directory_iterator(folder, ec2)) {
                    const auto ext = ascii_text::lower(it.path().extension().string());
                    const auto name = ascii_text::lower(it.path().filename().string());
                    if (ext == ".es3" && name != "settings.es3" && name != "strings.es3" && isRegularSafeFile(it.path()))
                        candidates.push_back(it.path());
                }
            }
        }
        for (const auto& file : newestFirst(std::move(candidates))) {
            if (auto entry = parseEsotericEbbFile(file)) return entry;
        }
    }
    return std::nullopt;
}

std::optional<Entry> readForGame(const Game& game, const std::vector<std::filesystem::path>& roots) {
    const auto* spec = match(game);
    return spec ? readForGame(spec->id, roots) : std::nullopt;
}

} // namespace save_resume
