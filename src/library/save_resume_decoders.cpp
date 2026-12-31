#include "save_resume_decoders.hpp"

#include "../platform/ascii_text.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/zip_archive.hpp"

#define MINIZ_NO_ZLIB_COMPATIBLE_NAMES
#include <miniz.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>

namespace save_resume::decoders {
namespace {

constexpr size_t max_text_save_bytes = 8u * 1024u * 1024u;
constexpr size_t max_binary_save_bytes = 40u * 1024u * 1024u;

constexpr uint8_t team_cherry_key[32] = {
    'U','K','u','5','2','e','P','U','B','w','e','t','Z','9','w','N',
    'X','8','8','o','5','4','d','n','f','K','R','u','0','T','1','l'
};

// ---- Pure C++20 AES-256-ECB (FIPS-197) + Base64 ------------------------------------------------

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
        uint8_t t = s[13]; s[13] = s[9]; s[9] = s[5]; s[5] = s[1]; s[1] = t;
        std::swap(s[2], s[10]); std::swap(s[6], s[14]);
        t = s[3]; s[3] = s[7]; s[7] = s[11]; s[11] = s[15]; s[15] = t;
        for (uint8_t& b : s) b = kInvSbox[b];
        addRoundKey(s, rk.data() + round * 16);
        if (round > 0) {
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

std::string_view stripUtf8Bom(std::string_view s) {
    if (s.size() >= 3 && static_cast<unsigned char>(s[0]) == 0xEF &&
        static_cast<unsigned char>(s[1]) == 0xBB && static_cast<unsigned char>(s[2]) == 0xBF) {
        return s.substr(3);
    }
    return s;
}

std::optional<std::string> readSafeBytes(const std::filesystem::path& path, size_t max_bytes) {
    if (!isRegularSafeFile(path, max_bytes)) return std::nullopt;
    const auto bytes = file_io::readBytes(path, max_bytes);
    if (bytes.empty()) return std::nullopt;
    return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

uint32_t readU32LE(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8u) |
           (static_cast<uint32_t>(p[2]) << 16u) | (static_cast<uint32_t>(p[3]) << 24u);
}

int32_t readI32LE(const uint8_t* p) { return static_cast<int32_t>(readU32LE(p)); }

uint64_t readU64LE(const uint8_t* p) {
    return static_cast<uint64_t>(readU32LE(p)) | (static_cast<uint64_t>(readU32LE(p + 4)) << 32u);
}

int64_t readI64LE(const uint8_t* p) { return static_cast<int64_t>(readU64LE(p)); }

std::string sanitizeEs3Json(std::string_view source) {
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

json::Value unwrapEs3(const json::Value& root) {
    if (root.type != json::Value::Type::object) return root;
    json::Value out = json::object();
    for (const auto& [k, v] : root.properties) {
        if (v.type == json::Value::Type::object && v.get("__type") && v.get("value")) {
            out.properties[k] = *v.get("value");
        } else {
            out.properties[k] = v;
        }
    }
    return out;
}

// ---- Recursive-descent Lua table literal parser (Balatro .jkr) ---------------------------------

struct LuaParser {
    std::string_view src;
    size_t pos = 0;
    int depth = 0;

    void skipWs() {
        while (pos < src.size()) {
            const unsigned char c = static_cast<unsigned char>(src[pos]);
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') { ++pos; continue; }
            if (c == '-' && pos + 1 < src.size() && src[pos + 1] == '-') {
                pos += 2;
                while (pos < src.size() && src[pos] != '\n') ++pos;
                continue;
            }
            break;
        }
    }

    std::optional<std::string> parseString() {
        if (pos >= src.size()) return std::nullopt;
        const char quote = src[pos];
        if (quote != '"' && quote != '\'') return std::nullopt;
        ++pos;
        std::string out;
        while (pos < src.size()) {
            const char c = src[pos++];
            if (c == quote) return out;
            if (c == '\\' && pos < src.size()) {
                const char e = src[pos++];
                switch (e) {
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case '\\': out.push_back('\\'); break;
                case '"': out.push_back('"'); break;
                case '\'': out.push_back('\''); break;
                default: out.push_back(e); break;
                }
            } else {
                out.push_back(c);
            }
        }
        return std::nullopt;
    }

    std::optional<std::string> parseIdent() {
        const size_t start = pos;
        while (pos < src.size()) {
            const unsigned char c = static_cast<unsigned char>(src[pos]);
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                (c >= '0' && c <= '9') || c == '_') {
                ++pos;
            } else {
                break;
            }
        }
        if (pos == start) return std::nullopt;
        return std::string(src.substr(start, pos - start));
    }

    std::optional<json::Value> parseNumber() {
        const size_t start = pos;
        if (pos < src.size() && (src[pos] == '-' || src[pos] == '+')) ++pos;
        bool has_digit = false;
        while (pos < src.size() && ((src[pos] >= '0' && src[pos] <= '9') || src[pos] == '.' ||
               src[pos] == 'e' || src[pos] == 'E' || src[pos] == '+' || src[pos] == '-')) {
            if (src[pos] >= '0' && src[pos] <= '9') has_digit = true;
            if ((src[pos] == '+' || src[pos] == '-') && pos > start &&
                src[pos - 1] != 'e' && src[pos - 1] != 'E') break;
            ++pos;
        }
        if (!has_digit) { pos = start; return std::nullopt; }
        try {
            const double val = std::stod(std::string(src.substr(start, pos - start)));
            return json::number(val);
        } catch (...) {
            pos = start;
            return std::nullopt;
        }
    }

    std::optional<json::Value> parseTable() {
        if (pos >= src.size() || src[pos] != '{' || depth > 48) return std::nullopt;
        ++pos;
        ++depth;
        json::Value obj = json::object();
        json::Value arr = json::array();
        bool has_named = false;
        bool has_indexed = false;
        size_t seq_index = 1;
        while (true) {
            skipWs();
            if (pos >= src.size()) { --depth; return std::nullopt; }
            if (src[pos] == '}') { ++pos; break; }
            std::string key;
            bool explicit_key = false;
            if (src[pos] == '[') {
                ++pos;
                skipWs();
                if (pos < src.size() && (src[pos] == '"' || src[pos] == '\'')) {
                    auto ks = parseString();
                    if (!ks) { --depth; return std::nullopt; }
                    key = std::move(*ks);
                } else {
                    auto kn = parseNumber();
                    if (!kn) { --depth; return std::nullopt; }
                    key = std::to_string(static_cast<int64_t>(kn->numeric));
                }
                skipWs();
                if (pos >= src.size() || src[pos] != ']') { --depth; return std::nullopt; }
                ++pos;
                skipWs();
                if (pos >= src.size() || src[pos] != '=') { --depth; return std::nullopt; }
                ++pos;
                explicit_key = true;
            } else {
                const size_t save = pos;
                if (auto id = parseIdent()) {
                    skipWs();
                    if (pos < src.size() && src[pos] == '=') {
                        ++pos;
                        key = std::move(*id);
                        explicit_key = true;
                    } else {
                        pos = save;
                    }
                }
            }
            auto val = parseValue();
            if (!val) { --depth; return std::nullopt; }
            if (explicit_key) {
                has_named = true;
                obj.properties[key] = std::move(*val);
            } else {
                has_indexed = true;
                obj.properties[std::to_string(seq_index++)] = *val;
                arr.elements.push_back(std::move(*val));
            }
            skipWs();
            if (pos < src.size() && (src[pos] == ',' || src[pos] == ';')) ++pos;
        }
        --depth;
        if (has_indexed && !has_named) return arr;
        return obj;
    }

    std::optional<json::Value> parseValue() {
        skipWs();
        if (pos >= src.size()) return std::nullopt;
        const char c = src[pos];
        if (c == '{') return parseTable();
        if (c == '"' || c == '\'') {
            auto s = parseString();
            return s ? std::optional<json::Value>(json::string(std::move(*s))) : std::nullopt;
        }
        if ((c >= '0' && c <= '9') || c == '-' || c == '+') return parseNumber();
        if (auto id = parseIdent()) {
            if (*id == "true") return json::boolean(true);
            if (*id == "false") return json::boolean(false);
            if (*id == "nil") return json::Value{};
            if (*id == "inf" || *id == "nan") return json::number(0);
            return json::string(std::move(*id));
        }
        return std::nullopt;
    }
};

// ---- Lightweight XML parser (plain or prefixed like KCD2 .whs) ---------------------------------

std::string unescapeXml(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '&') {
            if (s.substr(i).starts_with("&amp;")) { out.push_back('&'); i += 4; continue; }
            if (s.substr(i).starts_with("&lt;")) { out.push_back('<'); i += 3; continue; }
            if (s.substr(i).starts_with("&gt;")) { out.push_back('>'); i += 3; continue; }
            if (s.substr(i).starts_with("&quot;")) { out.push_back('"'); i += 5; continue; }
            if (s.substr(i).starts_with("&apos;")) { out.push_back('\''); i += 5; continue; }
        }
        out.push_back(s[i]);
    }
    return out;
}

struct XmlParser {
    std::string_view src;
    size_t pos = 0;
    int depth = 0;

    void skipWs() {
        while (pos < src.size() && (src[pos] == ' ' || src[pos] == '\t' || src[pos] == '\r' || src[pos] == '\n')) ++pos;
    }

    void skipProlog() {
        while (pos < src.size()) {
            skipWs();
            if (src.substr(pos).starts_with("<?")) {
                const auto end = src.find("?>", pos + 2);
                pos = end == std::string_view::npos ? src.size() : end + 2;
            } else if (src.substr(pos).starts_with("<!--")) {
                const auto end = src.find("-->", pos + 4);
                pos = end == std::string_view::npos ? src.size() : end + 3;
            } else if (src.substr(pos).starts_with("<!")) {
                const auto end = src.find('>', pos + 2);
                pos = end == std::string_view::npos ? src.size() : end + 1;
            } else {
                break;
            }
        }
    }

    std::string parseName() {
        const size_t start = pos;
        while (pos < src.size()) {
            const char c = src[pos];
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                c == '_' || c == '-' || c == ':' || c == '.') {
                ++pos;
            } else {
                break;
            }
        }
        return std::string(src.substr(start, pos - start));
    }

    std::optional<std::pair<std::string, json::Value>> parseElement() {
        skipProlog();
        if (pos >= src.size() || src[pos] != '<' || depth > 40) return std::nullopt;
        if (pos + 1 < src.size() && (src[pos + 1] == '/' || src[pos + 1] == '!' || src[pos + 1] == '?')) return std::nullopt;
        ++pos;
        const std::string tag = parseName();
        if (tag.empty()) return std::nullopt;

        json::Value node = json::object();
        bool has_attrs = false;
        while (pos < src.size()) {
            skipWs();
            if (pos >= src.size()) return std::nullopt;
            if (src[pos] == '>' || (src[pos] == '/' && pos + 1 < src.size() && src[pos + 1] == '>')) break;
            const std::string attr = parseName();
            if (attr.empty()) return std::nullopt;
            skipWs();
            if (pos >= src.size() || src[pos] != '=') return std::nullopt;
            ++pos;
            skipWs();
            if (pos >= src.size() || (src[pos] != '"' && src[pos] != '\'')) return std::nullopt;
            const char q = src[pos++];
            const size_t vs = pos;
            while (pos < src.size() && src[pos] != q) ++pos;
            if (pos >= src.size()) return std::nullopt;
            node.properties["@" + attr] = json::string(unescapeXml(src.substr(vs, pos - vs)));
            has_attrs = true;
            ++pos;
        }
        if (pos >= src.size()) return std::nullopt;
        if (src[pos] == '/') {
            pos += 2; // "/>"
            return std::make_pair(tag, std::move(node));
        }
        ++pos; // '>'

        ++depth;
        std::string text;
        bool has_children = false;
        while (pos < src.size()) {
            if (src[pos] == '<') {
                if (src.substr(pos).starts_with("</")) {
                    const auto close = src.find('>', pos + 2);
                    pos = close == std::string_view::npos ? src.size() : close + 1;
                    break;
                }
                if (src.substr(pos).starts_with("<!--")) {
                    const auto end = src.find("-->", pos + 4);
                    pos = end == std::string_view::npos ? src.size() : end + 3;
                    continue;
                }
                auto child = parseElement();
                if (!child) break;
                has_children = true;
                auto it = node.properties.find(child->first);
                if (it == node.properties.end()) {
                    node.properties[child->first] = std::move(child->second);
                } else if (it->second.type == json::Value::Type::array) {
                    it->second.elements.push_back(std::move(child->second));
                } else {
                    json::Value arr = json::array();
                    arr.elements.push_back(std::move(it->second));
                    arr.elements.push_back(std::move(child->second));
                    it->second = std::move(arr);
                }
            } else {
                const size_t ts = pos;
                while (pos < src.size() && src[pos] != '<') ++pos;
                text.append(src.substr(ts, pos - ts));
            }
        }
        --depth;
        const auto trimmed = ascii_text::trim(text);
        if (!has_children && !has_attrs) {
            return std::make_pair(tag, json::string(unescapeXml(trimmed)));
        }
        if (!trimmed.empty()) node.properties["#text"] = json::string(unescapeXml(trimmed));
        return std::make_pair(tag, std::move(node));
    }
};

// ---- Unreal Engine GVAS / EVAS / VASb lightweight property extractor ---------------------------

std::optional<std::string> readFString(std::string_view bytes, size_t& pos) {
    if (pos + 4 > bytes.size()) return std::nullopt;
    const int32_t len = readI32LE(reinterpret_cast<const uint8_t*>(bytes.data() + pos));
    pos += 4;
    if (len == 0) return std::string{};
    if (len > 0) {
        const size_t n = static_cast<size_t>(len);
        if (n > 2048 || pos + n > bytes.size()) return std::nullopt;
        std::string out(bytes.substr(pos, n > 0 && bytes[pos + n - 1] == '\0' ? n - 1 : n));
        pos += n;
        return out;
    }
    const size_t wlen = static_cast<size_t>(-len);
    if (wlen > 1024 || pos + wlen * 2 > bytes.size()) return std::nullopt;
    std::wstring wide;
    wide.reserve(wlen);
    for (size_t i = 0; i < wlen; ++i) {
        const uint16_t ch = static_cast<uint16_t>(static_cast<unsigned char>(bytes[pos + i * 2])) |
                            (static_cast<uint16_t>(static_cast<unsigned char>(bytes[pos + i * 2 + 1])) << 8u);
        if (ch == 0 && i + 1 == wlen) break;
        wide.push_back(static_cast<wchar_t>(ch));
    }
    pos += wlen * 2;
    return text_encoding::utf8(wide);
}

bool isValidIdent(std::string_view s) {
    if (s.size() < 2 || s.size() > 64) return false;
    const unsigned char c0 = static_cast<unsigned char>(s[0]);
    if (!((c0 >= 'A' && c0 <= 'Z') || (c0 >= 'a' && c0 <= 'z') || c0 == '_')) return false;
    for (unsigned char c : s) {
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
    }
    return true;
}

std::optional<std::pair<size_t, std::string>> scanFStringNear(std::string_view bytes, size_t from, size_t window) {
    const size_t limit = std::min(bytes.size(), from + window);
    for (size_t p = from; p + 8 <= limit; ++p) {
        const int32_t len = readI32LE(reinterpret_cast<const uint8_t*>(bytes.data() + p));
        if (len < 3 || len > 180) continue;
        const size_t n = static_cast<size_t>(len);
        if (p + 4 + n > bytes.size()) continue;
        if (bytes[p + 4 + n - 1] != '\0') continue;
        bool printable = true;
        for (size_t i = 0; i + 1 < n; ++i) {
            const unsigned char c = static_cast<unsigned char>(bytes[p + 4 + i]);
            if (c < 32 || c > 126) { printable = false; break; }
        }
        if (printable) {
            std::string val(bytes.substr(p + 4, n - 1));
            if (val != "None" && !val.starts_with("/Script/") && !val.ends_with("Property")) {
                return std::make_pair(p + 4 + n, std::move(val));
            }
        }
    }
    return std::nullopt;
}

// ---- FromSoft BND4 (.sl2) Elden Ring ProfileSummary decoder ------------------------------------

std::optional<json::Value> decodeBnd4EldenRingBytes(std::string_view bytes) {
    if (bytes.size() < 64 || !bytes.starts_with("BND4")) return std::nullopt;
    const auto* u = reinterpret_cast<const uint8_t*>(bytes.data());
    const uint32_t count = readU32LE(u + 12);
    if (count < 11 || count > 64) return std::nullopt;
    const size_t entry_off = 64u + 10u * 32u;
    if (entry_off + 32 > bytes.size()) return std::nullopt;
    const uint64_t data_size = readU64LE(u + entry_off + 8);
    const uint32_t data_off = readU32LE(u + entry_off + 16);
    if (data_size < 0x3000 || static_cast<uint64_t>(data_off) + 0x3000 > bytes.size()) return std::nullopt;

    const uint8_t* slot10 = u + data_off;
    constexpr size_t active_off = 0x1964;
    constexpr size_t slots_off = 0x196E;
    constexpr size_t slot_stride = 0x24C;
    if (slots_off + 10 * slot_stride > data_size) return std::nullopt;

    int best_slot = -1;
    uint32_t best_playtime = 0;
    uint32_t best_level = 0;
    std::string best_name;

    for (int i = 0; i < 10; ++i) {
        if (slot10[active_off + static_cast<size_t>(i)] == 0) continue;
        const uint8_t* sp = slot10 + slots_off + static_cast<size_t>(i) * slot_stride;
        std::wstring wide_name;
        for (int c = 0; c < 16; ++c) {
            const uint16_t ch = static_cast<uint16_t>(sp[c * 2]) | (static_cast<uint16_t>(sp[c * 2 + 1]) << 8u);
            if (ch == 0) break;
            if (ch >= 32) wide_name.push_back(static_cast<wchar_t>(ch));
        }
        if (wide_name.empty()) continue;
        const uint32_t level = readU32LE(sp + 0x22);
        const uint32_t playtime = readU32LE(sp + 0x26);
        if (level == 0 || level > 1000) continue;
        if (best_slot < 0 || playtime > best_playtime) {
            best_slot = i;
            best_playtime = playtime;
            best_level = level;
            best_name = text_encoding::utf8(wide_name);
        }
    }
    if (best_slot < 0) return std::nullopt;

    json::Value out = json::object();
    out.properties["character"] = json::string(best_name);
    out.properties["level"] = json::number(static_cast<double>(best_level));
    out.properties["playtime"] = json::number(static_cast<double>(best_playtime));
    out.properties["slot"] = json::number(static_cast<double>(best_slot + 1));
    return out;
}

// ---- Supergiant Hades II SGB1 header reader ----------------------------------------------------

std::optional<json::Value> decodeHades2Bytes(std::string_view bytes) {
    if (bytes.size() < 64 || !bytes.starts_with("SGB1")) return std::nullopt;
    const size_t scan_len = std::min<size_t>(bytes.size(), 16384);
    const std::string_view head = bytes.substr(0, scan_len);

    auto extractToken = [&](size_t at) -> std::string {
        size_t end = at;
        while (end < head.size()) {
            const unsigned char c = static_cast<unsigned char>(head[end]);
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_') ++end;
            else break;
        }
        return std::string(head.substr(at, end - at));
    };

    json::Value out = json::object();
    if (const auto pos = head.find("Location_"); pos != std::string_view::npos) {
        out.properties["location"] = json::string(extractToken(pos));
    }
    // Primary weapon: pick the shortest clean Weapon<Name> (excluding Special/Sprint/Blink/Cast/Rush/Dash).
    for (size_t pos = 0; (pos = head.find("Weapon", pos)) != std::string_view::npos; pos += 6) {
        const std::string tok = extractToken(pos);
        if (tok.size() <= 6 || tok.size() > 28) continue;
        if (tok == "WeaponSprint" || tok == "WeaponBlink" || tok == "WeaponCast" || tok == "WeaponDash") continue;
        if (tok.ends_with("Special") || tok.ends_with("Sprint") || tok.ends_with("Cast")) continue;
        out.properties["weapon"] = json::string(tok);
        break;
    }
    if (const auto pos = head.find("DevSaveName="); pos != std::string_view::npos) {
        size_t end = pos + 12;
        while (end < head.size()) {
            const unsigned char c = static_cast<unsigned char>(head[end]);
            if (c < 32 || c > 126) break;
            ++end;
        }
        const std::string dev(head.substr(pos + 12, end - (pos + 12)));
        out.properties["dev_save_name"] = json::string(dev);
        // Pattern: "Run 11, Dead, Hub_Main (TentRevive)"
        if (dev.starts_with("Run ")) {
            size_t p = 4;
            int run_num = 0;
            while (p < dev.size() && dev[p] >= '0' && dev[p] <= '9') {
                run_num = run_num * 10 + (dev[p++] - '0');
            }
            if (run_num > 0) out.properties["run"] = json::number(run_num);
        }
        const auto c1 = dev.find(',');
        if (c1 != std::string::npos) {
            const auto c2 = dev.find(',', c1 + 1);
            if (c2 != std::string::npos) {
                out.properties["state"] = json::string(std::string(ascii_text::trim(std::string_view(dev).substr(c1 + 1, c2 - c1 - 1))));
                auto area = std::string(ascii_text::trim(std::string_view(dev).substr(c2 + 1)));
                if (const auto par = area.find('('); par != std::string::npos) {
                    area = std::string(ascii_text::trim(std::string_view(area).substr(0, par)));
                }
                if (!area.empty()) out.properties["area"] = json::string(std::move(area));
            }
        }
    }
    if (out.properties.empty()) return std::nullopt;
    return out;
}

// ---- Death's Door (.NET BinaryFormatter) -------------------------------------------------------

std::optional<json::Value> decodeDeathsDoorBytes(std::string_view bytes) {
    static constexpr uint8_t kBfHeader[17] = {
        0x00, 0x01, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF,
        0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
    };
    if (bytes.size() < 64 || std::memcmp(bytes.data(), kBfHeader, 17) != 0) return std::nullopt;
    const auto marker = bytes.find("GameSave+GameSaveData");
    if (marker == std::string_view::npos) return std::nullopt;

    auto readBfStringAt = [&](size_t& pos) -> std::optional<std::string> {
        if (pos + 6 > bytes.size() || static_cast<uint8_t>(bytes[pos]) != 0x06) return std::nullopt;
        size_t p = pos + 5; // skip tag (1) + ObjectId (4)
        size_t len = 0;
        int shift = 0;
        for (int i = 0; i < 5; ++i) {
            if (p >= bytes.size()) return std::nullopt;
            const uint8_t b = static_cast<uint8_t>(bytes[p++]);
            len |= static_cast<size_t>(b & 0x7Fu) << shift;
            if ((b & 0x80u) == 0) break;
            shift += 7;
        }
        if (len > 256 || p + len > bytes.size()) return std::nullopt;
        std::string s(bytes.substr(p, len));
        pos = p + len;
        return s;
    };

    // Locate the first BinaryObjectString (0x06) after the field type declarations (spawnScene).
    const auto list_end = bytes.find("GameSave+IntKey", marker);
    size_t pos = list_end == std::string_view::npos ? marker + 21 : list_end + 15;
    size_t found_pos = std::string_view::npos;
    for (size_t i = pos; i + 8 < bytes.size(); ++i) {
        if (static_cast<uint8_t>(bytes[i]) == 0x06 &&
            bytes[i + 2] == 0x00 && bytes[i + 3] == 0x00 && bytes[i + 4] == 0x00) {
            const uint8_t slen = static_cast<uint8_t>(bytes[i + 5]);
            if (slen >= 3 && slen < 80 && i + 6 + slen <= bytes.size()) {
                bool ok = true;
                for (size_t k = 0; k < slen; ++k) {
                    const unsigned char c = static_cast<unsigned char>(bytes[i + 6 + k]);
                    if (c < 32 || c > 126) { ok = false; break; }
                }
                if (ok) { found_pos = i; break; }
            }
        }
    }
    if (found_pos == std::string_view::npos) return std::nullopt;

    size_t cur = found_pos;
    auto spawn_scene = readBfStringAt(cur);
    if (!spawn_scene || spawn_scene->empty()) return std::nullopt;
    auto spawn_door = readBfStringAt(cur);

    json::Value out = json::object();
    out.properties["spawnScene"] = json::string(*spawn_scene);
    if (spawn_door && !spawn_door->empty()) out.properties["spawnDoor"] = json::string(*spawn_door);
    if (cur + 4 <= bytes.size()) {
        float gt = 0.0f;
        std::memcpy(&gt, bytes.data() + cur, 4);
        cur += 4;
        if (std::isfinite(gt) && gt >= 0.0f && gt < 3.6e7f) out.properties["gameTime"] = json::number(static_cast<double>(gt));
    }
    if (auto weapon = readBfStringAt(cur); weapon && !weapon->empty()) out.properties["weapon"] = json::string(*weapon);
    if (auto arrows = readBfStringAt(cur); arrows && !arrows->empty()) out.properties["arrows"] = json::string(*arrows);
    if (cur < bytes.size() && (bytes[cur] == 0 || bytes[cur] == 1)) {
        out.properties["night"] = json::boolean(bytes[cur] != 0);
    }
    return out;
}

// ---- Spiritfarer (OdinSerializer UTF-16LE USER_INFO.sav) ---------------------------------------

std::optional<json::Value> decodeSpiritfarerBytes(std::string_view bytes) {
    if (bytes.size() < 64) return std::nullopt;
    auto findUtf16 = [&](std::string_view ascii) -> size_t {
        std::string pat;
        pat.reserve(ascii.size() * 2);
        for (char c : ascii) { pat.push_back(c); pat.push_back('\0'); }
        return bytes.find(pat);
    };

    const size_t name_at = findUtf16("_playerName");
    if (name_at == std::string_view::npos) return std::nullopt;
    json::Value out = json::object();

    // After "_playerName" (22B): [0x01][u32 char_count][UTF-16LE chars].
    size_t p = name_at + 22;
    if (p + 5 <= bytes.size() && static_cast<uint8_t>(bytes[p]) == 0x01) {
        const uint32_t chars = readU32LE(reinterpret_cast<const uint8_t*>(bytes.data() + p + 1));
        if (chars > 0 && chars <= 64 && p + 5 + chars * 2 <= bytes.size()) {
            std::wstring w;
            w.reserve(chars);
            for (uint32_t i = 0; i < chars; ++i) {
                const uint16_t ch = static_cast<uint16_t>(static_cast<unsigned char>(bytes[p + 5 + i * 2])) |
                                    (static_cast<uint16_t>(static_cast<unsigned char>(bytes[p + 5 + i * 2 + 1])) << 8u);
                if (ch >= 32) w.push_back(static_cast<wchar_t>(ch));
            }
            if (!w.empty()) out.properties["playerName"] = json::string(text_encoding::utf8(w));
        }
    }
    if (const size_t prog_at = findUtf16("_progression"); prog_at != std::string_view::npos && prog_at + 24 + 4 <= bytes.size()) {
        float prog = 0.0f;
        std::memcpy(&prog, bytes.data() + prog_at + 24, 4);
        if (std::isfinite(prog) && prog >= 0.0f && prog <= 100.0f) {
            out.properties["progression"] = json::number(static_cast<double>(prog));
        }
    }
    if (const size_t time_at = findUtf16("_timePlayed"); time_at != std::string_view::npos && time_at + 22 + 4 <= bytes.size()) {
        float secs = 0.0f;
        std::memcpy(&secs, bytes.data() + time_at + 22, 4);
        if (std::isfinite(secs) && secs >= 0.0f && secs < 3.6e7f) {
            out.properties["timePlayed"] = json::number(static_cast<double>(secs));
        }
    }
    if (out.properties.empty()) return std::nullopt;
    return out;
}

// ---- Yacht Club Games text save (Mina the Hollower saveData.yc) --------------------------------

std::optional<json::Value> decodeYachtClubYcBytes(std::string_view bytes) {
    if (bytes.size() < 24 || bytes.find("SaveMasterData") == std::string_view::npos) return std::nullopt;
    json::Value out = json::object();
    size_t pos = 0;
    while (pos < bytes.size()) {
        const size_t eol = bytes.find('\n', pos);
        std::string_view line = eol == std::string_view::npos ? bytes.substr(pos) : bytes.substr(pos, eol - pos);
        pos = eol == std::string_view::npos ? bytes.size() : eol + 1;
        line = ascii_text::trim(line);
        const size_t colon = line.find(':');
        if (colon == std::string_view::npos || colon == 0) continue;
        const std::string key(ascii_text::trim(line.substr(0, colon)));
        if (out.properties.contains(key)) continue; // Keep first (primary/active) slot occurrence.
        std::string_view val = ascii_text::trim(line.substr(colon + 1));
        if (!val.empty() && val.back() == ',') val.remove_suffix(1);
        val = ascii_text::trim(val);
        if (val.empty() || val == "[" || val == "{") continue;
        if (val.size() >= 2 && val.front() == '"' && val.back() == '"') {
            out.properties[key] = json::string(std::string(val.substr(1, val.size() - 2)));
        } else if (val == "true" || val == "false") {
            out.properties[key] = json::boolean(val == "true");
        } else {
            try {
                size_t idx = 0;
                const double d = std::stod(std::string(val), &idx);
                if (idx == val.size() && std::isfinite(d)) out.properties[key] = json::number(d);
            } catch (...) {}
        }
    }
    if (out.properties.empty()) return std::nullopt;
    return out;
}

} // namespace

// ---- Safe file helpers -------------------------------------------------------------------------

bool isRegularSafeFile(const std::filesystem::path& path, size_t max_bytes) {
    std::error_code ec;
    const auto st = std::filesystem::symlink_status(path, ec);
    if (ec || std::filesystem::is_symlink(st) || !std::filesystem::is_regular_file(st)) return false;
    const auto size = std::filesystem::file_size(path, ec);
    return !ec && size > 0 && size <= max_bytes;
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

uint64_t fileByteSize(const std::filesystem::path& path) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);
    return ec ? 0u : static_cast<uint64_t>(size);
}

bool globMatch(std::string_view pattern, std::string_view text) {
    const std::string p = ascii_text::lower(pattern);
    const std::string t = ascii_text::lower(text);
    size_t pi = 0, ti = 0, star = std::string::npos, match = 0;
    while (ti < t.size()) {
        if (pi < p.size() && (p[pi] == '?' || p[pi] == t[ti])) { ++pi; ++ti; }
        else if (pi < p.size() && p[pi] == '*') { star = pi++; match = ti; }
        else if (star != std::string::npos) { pi = star + 1; ti = ++match; }
        else return false;
    }
    while (pi < p.size() && p[pi] == '*') ++pi;
    return pi == p.size();
}

// ---- Team Cherry AES-256-ECB -------------------------------------------------------------------

std::optional<std::string> decryptTeamCherrySave(std::string_view bytes) {
    static constexpr uint8_t kHeader[17] = {
        0x00, 0x01, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF,
        0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
    };
    if (bytes.size() < 24 || std::memcmp(bytes.data(), kHeader, 17) != 0) return std::nullopt;
    if (static_cast<uint8_t>(bytes[17]) != 0x06) return std::nullopt;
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
    if (len == 0 || len > max_text_save_bytes || pos + len > bytes.size()) return std::nullopt;
    const auto cipher = base64Decode(bytes.substr(pos, len));
    if (!cipher || cipher->empty() || cipher->size() % 16 != 0) return std::nullopt;

    const auto rk = aes256Expand(team_cherry_key);
    std::string plain(cipher->size(), '\0');
    for (size_t i = 0; i < cipher->size(); i += 16) {
        aes256DecryptBlock(rk, cipher->data() + i, reinterpret_cast<uint8_t*>(plain.data() + i));
    }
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
    out.push_back(0x0B);
    return out;
}

// ---- Inflate / Deflate / GZip (miniz) ----------------------------------------------------------

std::optional<std::string> inflateRaw(std::string_view bytes, size_t max_out) {
    if (bytes.empty()) return std::nullopt;
    tinfl_decompressor decomp;
    tinfl_init(&decomp);
    std::vector<uint8_t> dict(TINFL_LZ_DICT_SIZE);
    std::string out;
    size_t in_off = 0;
    size_t dict_off = 0;
    while (true) {
        size_t in_bytes = bytes.size() - in_off;
        size_t out_bytes = dict.size() - dict_off;
        const tinfl_status st = tinfl_decompress(
            &decomp,
            reinterpret_cast<const mz_uint8*>(bytes.data() + in_off), &in_bytes,
            dict.data(), dict.data() + dict_off, &out_bytes,
            TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF == 0 ? 0 : 0);
        in_off += in_bytes;
        if (out_bytes > 0) {
            if (out.size() + out_bytes > max_out) return std::nullopt;
            out.append(reinterpret_cast<const char*>(dict.data() + dict_off), out_bytes);
            dict_off = (dict_off + out_bytes) & (TINFL_LZ_DICT_SIZE - 1);
        }
        if (st == TINFL_STATUS_DONE) return out;
        if (st < 0) return std::nullopt;
        if (st == TINFL_STATUS_NEEDS_MORE_INPUT && in_off >= bytes.size()) return std::nullopt;
    }
}

std::optional<std::string> inflateGzip(std::string_view bytes, size_t max_out) {
    if (bytes.size() < 18 || static_cast<uint8_t>(bytes[0]) != 0x1F || static_cast<uint8_t>(bytes[1]) != 0x8B ||
        static_cast<uint8_t>(bytes[2]) != 0x08) return std::nullopt;
    const uint8_t flags = static_cast<uint8_t>(bytes[3]);
    size_t pos = 10;
    if (flags & 0x04u) { // FEXTRA
        if (pos + 2 > bytes.size()) return std::nullopt;
        const uint16_t xlen = static_cast<uint16_t>(static_cast<uint8_t>(bytes[pos])) |
                              (static_cast<uint16_t>(static_cast<uint8_t>(bytes[pos + 1])) << 8u);
        pos += 2 + xlen;
    }
    if (flags & 0x08u) { // FNAME
        while (pos < bytes.size() && bytes[pos] != '\0') ++pos;
        ++pos;
    }
    if (flags & 0x10u) { // FCOMMENT
        while (pos < bytes.size() && bytes[pos] != '\0') ++pos;
        ++pos;
    }
    if (flags & 0x02u) pos += 2; // FHCRC
    if (pos + 8 > bytes.size()) return std::nullopt;
    return inflateRaw(bytes.substr(pos, bytes.size() - pos - 8), max_out);
}

std::string deflateRaw(std::string_view plain) {
    size_t out_len = 0;
    void* buf = tdefl_compress_mem_to_heap(plain.data(), plain.size(), &out_len, TDEFL_DEFAULT_MAX_PROBES);
    if (!buf) return {};
    std::string out(static_cast<const char*>(buf), out_len);
    mz_free(buf);
    return out;
}

std::string compressGzip(std::string_view plain) {
    std::string out;
    const uint8_t hdr[10] = {0x1F, 0x8B, 0x08, 0x00, 0, 0, 0, 0, 0, 0xFF};
    out.append(reinterpret_cast<const char*>(hdr), sizeof(hdr));
    out.append(deflateRaw(plain));
    const uint32_t crc = static_cast<uint32_t>(mz_crc32(0, reinterpret_cast<const unsigned char*>(plain.data()), plain.size()));
    const uint32_t sz = static_cast<uint32_t>(plain.size());
    const uint8_t tail[8] = {
        static_cast<uint8_t>(crc & 0xFFu), static_cast<uint8_t>((crc >> 8u) & 0xFFu),
        static_cast<uint8_t>((crc >> 16u) & 0xFFu), static_cast<uint8_t>((crc >> 24u) & 0xFFu),
        static_cast<uint8_t>(sz & 0xFFu), static_cast<uint8_t>((sz >> 8u) & 0xFFu),
        static_cast<uint8_t>((sz >> 16u) & 0xFFu), static_cast<uint8_t>((sz >> 24u) & 0xFFu)
    };
    out.append(reinterpret_cast<const char*>(tail), sizeof(tail));
    return out;
}

// ---- Public parser helpers ---------------------------------------------------------------------

std::optional<json::Value> parseLuaTable(std::string_view source) {
    LuaParser p{stripUtf8Bom(source), 0, 0};
    p.skipWs();
    if (p.src.substr(p.pos).starts_with("return")) {
        p.pos += 6;
        p.skipWs();
    }
    return p.parseValue();
}

std::optional<json::Value> parseXmlSnippet(std::string_view source, std::string_view root_tag) {
    std::string_view slice = stripUtf8Bom(source);
    if (!root_tag.empty()) {
        const std::string needle = "<" + std::string(root_tag);
        const auto at = slice.find(needle);
        if (at == std::string_view::npos) return std::nullopt;
        slice = slice.substr(at);
    }
    XmlParser p{slice, 0, 0};
    auto elem = p.parseElement();
    if (!elem) return std::nullopt;
    json::Value root = json::object();
    root.properties[elem->first] = std::move(elem->second);
    return root;
}

std::optional<json::Value> parseGvasProperties(std::string_view bytes) {
    if (bytes.size() < 32) return std::nullopt;
    const bool is_gvas = bytes.starts_with("GVAS") || bytes.starts_with("SAVE") ||
                         (bytes.size() >= 12 && bytes.starts_with("EVAS") && bytes.substr(8, 4) == "GVAS");
    const bool is_vasb = bytes.starts_with("VASb");
    if (!is_gvas && !is_vasb) return std::nullopt;

    json::Value out = json::object();
    const size_t scan_limit = std::min<size_t>(bytes.size(), 512u * 1024u);

    // VASb (e.g. Silent Hill 2 Remake): header exposes SavePoint + ASCII map/checkpoint name.
    if (is_vasb) {
        if (const auto sp = bytes.find("SavePoint"); sp != std::string_view::npos && sp < 256) {
            if (auto found = scanFStringNear(bytes, sp + 9, 128)) {
                out.properties["SavePoint"] = json::string(found->second);
            }
        }
    }

    // Scan UE tagged properties: [FString name][FString type][u64 payload_size]...
    // We recognize common property types safely without assuming a single UE version's header layout.
    static constexpr std::string_view kPropTypes[] = {
        "StrProperty", "NameProperty", "IntProperty", "UInt32Property",
        "Int64Property", "FloatProperty", "DoubleProperty", "BoolProperty", "StructProperty"
    };

    for (std::string_view ptype : kPropTypes) {
        size_t pos = 0;
        while ((pos = bytes.find(ptype, pos)) != std::string_view::npos && pos < scan_limit) {
            const size_t type_end = pos + ptype.size();
            if (pos < 10 || type_end >= bytes.size() || bytes[type_end] != '\0') { pos += ptype.size(); continue; }
            const int32_t tlen = readI32LE(reinterpret_cast<const uint8_t*>(bytes.data() + pos - 4));
            if (tlen != static_cast<int32_t>(ptype.size() + 1)) { pos += ptype.size(); continue; }

            // Walk back over the preceding FString property name: [i32 nlen][name\0].
            if (pos < 6 || bytes[pos - 5] != '\0') { pos += ptype.size(); continue; }
            size_t name_start = pos - 5;
            size_t steps = 0;
            while (name_start > 4 && steps < 64) {
                --name_start;
                ++steps;
                const int32_t cand = readI32LE(reinterpret_cast<const uint8_t*>(bytes.data() + name_start - 4));
                if (cand == static_cast<int32_t>((pos - 4) - name_start)) break;
            }
            if (name_start < 4) { pos += ptype.size(); continue; }
            const int32_t nlen = readI32LE(reinterpret_cast<const uint8_t*>(bytes.data() + name_start - 4));
            if (nlen != static_cast<int32_t>((pos - 4) - name_start)) { pos += ptype.size(); continue; }
            const std::string_view name = bytes.substr(name_start, static_cast<size_t>(nlen - 1));
            if (!isValidIdent(name)) { pos += ptype.size(); continue; }

            const size_t after_type = type_end + 1;
            const std::string key(name);

            if (ptype == "StrProperty" || ptype == "NameProperty") {
                if (!out.properties.contains(key)) {
                    if (auto found = scanFStringNear(bytes, after_type, 24)) {
                        out.properties[key] = json::string(found->second);
                    }
                }
            } else if (ptype == "IntProperty" || ptype == "UInt32Property" || ptype == "FloatProperty") {
                // Classic UE4/5: [u64 size=4][u8 has_guid=0][4 bytes value] (or UE5.4+ [u32 zero][u64 size=4][u8 tag][4 bytes]).
                if (!out.properties.contains(key) && after_type + 13 <= bytes.size()) {
                    for (size_t off : {size_t{9}, size_t{10}, size_t{13}, size_t{14}}) {
                        if (after_type + off + 4 > bytes.size()) continue;
                        const uint32_t sz_check = readU32LE(reinterpret_cast<const uint8_t*>(bytes.data() + after_type + off - 9));
                        if (sz_check != 4) continue;
                        if (ptype == "FloatProperty") {
                            float f = 0;
                            std::memcpy(&f, bytes.data() + after_type + off, 4);
                            if (std::isfinite(f)) out.properties[key] = json::number(static_cast<double>(f));
                        } else if (ptype == "UInt32Property") {
                            out.properties[key] = json::number(static_cast<double>(readU32LE(reinterpret_cast<const uint8_t*>(bytes.data() + after_type + off))));
                        } else {
                            out.properties[key] = json::number(static_cast<double>(readI32LE(reinterpret_cast<const uint8_t*>(bytes.data() + after_type + off))));
                        }
                        break;
                    }
                }
            } else if (ptype == "Int64Property" || ptype == "DoubleProperty") {
                if (!out.properties.contains(key) && after_type + 17 <= bytes.size()) {
                    for (size_t off : {size_t{9}, size_t{10}, size_t{13}, size_t{14}}) {
                        if (after_type + off + 8 > bytes.size()) continue;
                        const uint32_t sz_check = readU32LE(reinterpret_cast<const uint8_t*>(bytes.data() + after_type + off - 9));
                        if (sz_check != 8) continue;
                        if (ptype == "DoubleProperty") {
                            double d = 0;
                            std::memcpy(&d, bytes.data() + after_type + off, 8);
                            if (std::isfinite(d)) out.properties[key] = json::number(d);
                        } else {
                            out.properties[key] = json::number(static_cast<double>(readI64LE(reinterpret_cast<const uint8_t*>(bytes.data() + after_type + off))));
                        }
                        break;
                    }
                }
            } else if (ptype == "BoolProperty") {
                if (!out.properties.contains(key) && after_type + 9 <= bytes.size()) {
                    const uint8_t val = static_cast<uint8_t>(bytes[after_type + 8]);
                    if (val == 0 || val == 1) out.properties[key] = json::boolean(val != 0);
                }
            } else if (ptype == "StructProperty") {
                // GameplayTag struct -> nested TagName NameProperty (e.g. TrackedQuest / TrackedObjective in Hela).
                // Timespan struct -> 8-byte int64 ticks right after the struct header (e.g. PlayedTime in Hela).
                const size_t look = std::min(bytes.size(), after_type + 180);
                const std::string_view win = bytes.substr(after_type, look - after_type);
                if (win.find("GameplayTag") != std::string_view::npos) {
                    const auto tn = win.find("TagName");
                    if (tn != std::string_view::npos && !out.properties.contains(key)) {
                        if (auto found = scanFStringNear(bytes, after_type + tn + 20, 64)) {
                            out.properties[key] = json::string(found->second);
                        }
                    }
                } else if (win.find("Timespan") != std::string_view::npos && !out.properties.contains(key)) {
                    const auto cu = win.find("/Script/CoreUObject");
                    const auto ts = win.find("Timespan");
                    const size_t base = cu != std::string_view::npos ? after_type + cu + 20 : after_type + ts + 9;
                    for (size_t d = 0; d < 32 && base + d + 8 <= bytes.size(); ++d) {
                        const int64_t ticks = readI64LE(reinterpret_cast<const uint8_t*>(bytes.data() + base + d));
                        if (ticks >= 10'000'000LL && ticks <= 360'000'000'000'000LL) {
                            out.properties[key] = json::number(static_cast<double>(ticks));
                            break;
                        }
                    }
                }
            }
            pos = type_end;
        }
    }

    if (out.properties.empty()) return std::nullopt;
    return out;
}

// ---- Main format dispatcher --------------------------------------------------------------------

std::optional<DecodedSave> decodeFile(std::string_view format,
                                      const std::filesystem::path& file,
                                      const DecodeOptions& options) {
    DecodedSave result;
    result.filename = text_encoding::utf8(file.filename().wstring());
    result.stem = text_encoding::utf8(file.stem().wstring());
    result.saved_at = fileUnixTime(file);
    result.save_size = fileByteSize(file);

    if (format == "json") {
        const auto raw = readSafeBytes(file, max_text_save_bytes);
        if (!raw) return std::nullopt;
        auto doc = json::parse(stripUtf8Bom(*raw), max_text_save_bytes);
        if (!doc) return std::nullopt;
        result.root = std::move(*doc);
        return result;
    }
    if (format == "es3") {
        const auto raw = readSafeBytes(file, max_text_save_bytes);
        if (!raw) return std::nullopt;
        const auto sanitized = sanitizeEs3Json(stripUtf8Bom(*raw));
        auto doc = json::parse(sanitized, max_text_save_bytes);
        if (!doc || doc->type != json::Value::Type::object) return std::nullopt;
        result.root = unwrapEs3(*doc);
        return result;
    }
    if (format == "team_cherry") {
        const auto raw = readSafeBytes(file, max_text_save_bytes);
        if (!raw) return std::nullopt;
        const auto plain = decryptTeamCherrySave(*raw);
        if (!plain) return std::nullopt;
        auto doc = json::parse(stripUtf8Bom(*plain), max_text_save_bytes);
        if (!doc) return std::nullopt;
        result.root = std::move(*doc);
        return result;
    }
    if (format == "gzip_json") {
        const auto raw = readSafeBytes(file, max_text_save_bytes);
        if (!raw) return std::nullopt;
        const auto plain = inflateGzip(*raw, max_text_save_bytes);
        if (!plain) return std::nullopt;
        auto doc = json::parse(stripUtf8Bom(*plain), max_text_save_bytes);
        if (!doc) return std::nullopt;
        result.root = std::move(*doc);
        return result;
    }
    if (format == "zip_json") {
        if (!isRegularSafeFile(file, max_binary_save_bytes)) return std::nullopt;
        zip_archive::Reader reader;
        if (!reader.open(file)) return std::nullopt;
        result.root = json::object();
        for (const auto& entry : reader.entries()) {
            if (!entry.folder) result.zip_names.push_back(entry.name);
        }
        bool loaded_any = false;
        for (const auto& [alias, pattern] : options.zip_entries) {
            for (const auto& entry : reader.entries()) {
                if (entry.folder) continue;
                const auto slash = entry.name.find_last_of('/');
                const std::string_view base = slash == std::string::npos ? std::string_view(entry.name) : std::string_view(entry.name).substr(slash + 1);
                if (!globMatch(pattern, entry.name) && !globMatch(pattern, base)) continue;
                const auto bytes = reader.read(entry.name, max_text_save_bytes);
                if (!bytes) continue;
                if (auto doc = json::parse(stripUtf8Bom(*bytes), max_text_save_bytes)) {
                    result.root.properties[alias] = std::move(*doc);
                    loaded_any = true;
                    break;
                }
            }
        }
        if (!loaded_any) return std::nullopt;
        return result;
    }
    if (format == "xml") {
        const auto raw = readSafeBytes(file, max_text_save_bytes);
        if (!raw) return std::nullopt;
        auto doc = parseXmlSnippet(*raw, options.xml_root_tag);
        if (!doc) return std::nullopt;
        result.root = std::move(*doc);
        return result;
    }
    if (format == "deflate_lua") {
        const auto raw = readSafeBytes(file, max_text_save_bytes);
        if (!raw) return std::nullopt;
        const auto plain = inflateRaw(*raw, max_text_save_bytes);
        if (!plain) return std::nullopt;
        auto doc = parseLuaTable(*plain);
        if (!doc) return std::nullopt;
        result.root = std::move(*doc);
        return result;
    }
    if (format == "gvas") {
        const auto raw = readSafeBytes(file, max_text_save_bytes);
        if (!raw) return std::nullopt;
        auto doc = parseGvasProperties(*raw);
        if (!doc) return std::nullopt;
        result.root = std::move(*doc);
        return result;
    }
    if (format == "bnd4_elden_ring") {
        const auto raw = readSafeBytes(file, max_binary_save_bytes);
        if (!raw) return std::nullopt;
        auto doc = decodeBnd4EldenRingBytes(*raw);
        if (!doc) return std::nullopt;
        result.root = std::move(*doc);
        return result;
    }
    if (format == "hades2_sgb1") {
        const auto raw = readSafeBytes(file, max_text_save_bytes);
        if (!raw) return std::nullopt;
        auto doc = decodeHades2Bytes(*raw);
        if (!doc) return std::nullopt;
        result.root = std::move(*doc);
        return result;
    }
    if (format == "deaths_door_bf") {
        const auto raw = readSafeBytes(file, max_text_save_bytes);
        if (!raw) return std::nullopt;
        auto doc = decodeDeathsDoorBytes(*raw);
        if (!doc) return std::nullopt;
        result.root = std::move(*doc);
        return result;
    }
    if (format == "spiritfarer_odin") {
        const auto raw = readSafeBytes(file, max_text_save_bytes);
        if (!raw) return std::nullopt;
        auto doc = decodeSpiritfarerBytes(*raw);
        if (!doc) return std::nullopt;
        result.root = std::move(*doc);
        return result;
    }
    if (format == "yacht_club_yc") {
        const auto raw = readSafeBytes(file, max_text_save_bytes);
        if (!raw) return std::nullopt;
        auto doc = decodeYachtClubYcBytes(*raw);
        if (!doc) return std::nullopt;
        result.root = std::move(*doc);
        return result;
    }
    return std::nullopt;
}

} // namespace save_resume::decoders
