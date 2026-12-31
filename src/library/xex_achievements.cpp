#include "xex_achievements.hpp"
#include "../net/json.hpp"
#include "../platform/ascii_text.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"
#include "recomp_media.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <unordered_map>

namespace xex_achievements {
namespace fs = std::filesystem;
namespace {
constexpr uint64_t max_xex = 96ull << 20;      // Disc games run up to ~20 MB.
constexpr size_t max_image = 256ull << 20;     // Bound decompressed PE image size.
constexpr std::array<uint8_t, 16> retail_key{
    0x20, 0xB1, 0x85, 0xA5, 0x9D, 0x28, 0xFD, 0xC3, 0x40, 0x58, 0x3F, 0xBB, 0x08, 0x96, 0xBF, 0x91};
constexpr std::array<uint8_t, 16> dev_key{};

std::optional<uint16_t> be16(std::span<const uint8_t> d, size_t at) {
    if (at + 2 > d.size()) return {};
    return static_cast<uint16_t>((static_cast<uint16_t>(d[at]) << 8) | d[at + 1]);
}
std::optional<uint32_t> be32(std::span<const uint8_t> d, size_t at) {
    if (at + 4 > d.size()) return {};
    return (static_cast<uint32_t>(d[at]) << 24) | (static_cast<uint32_t>(d[at + 1]) << 16) |
           (static_cast<uint32_t>(d[at + 2]) << 8) | d[at + 3];
}
std::optional<uint64_t> be64(std::span<const uint8_t> d, size_t at) {
    const auto hi = be32(d, at), lo = be32(d, at + 4);
    if (!hi || !lo) return {};
    return (static_cast<uint64_t>(*hi) << 32) | *lo;
}

// ---- AES-128 (FIPS-197) ------------------------------------------------------------------------

constexpr uint8_t sbox[256] = {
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

constexpr uint8_t inv_sbox[256] = {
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

constexpr uint8_t rcon[11] = {0x00, 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80, 0x1b, 0x36};

uint8_t gfMul(uint8_t a, uint8_t b) {
    uint8_t p = 0;
    for (int i = 0; i < 8; ++i) {
        if (b & 1) p ^= a;
        const bool hi = (a & 0x80) != 0;
        a = static_cast<uint8_t>(a << 1);
        if (hi) a ^= 0x1b;
        b >>= 1;
    }
    return p;
}

struct Aes128Schedule {
    std::array<uint8_t, 176> rk{};
    explicit Aes128Schedule(const std::array<uint8_t, 16>& key) {
        std::memcpy(rk.data(), key.data(), 16);
        for (size_t i = 4; i < 44; ++i) {
            uint8_t t[4];
            std::memcpy(t, &rk[(i - 1) * 4], 4);
            if (i % 4 == 0) {
                const uint8_t tmp = t[0];
                t[0] = static_cast<uint8_t>(sbox[t[1]] ^ rcon[i / 4]);
                t[1] = sbox[t[2]];
                t[2] = sbox[t[3]];
                t[3] = sbox[tmp];
            }
            for (size_t j = 0; j < 4; ++j) rk[i * 4 + j] = static_cast<uint8_t>(rk[(i - 4) * 4 + j] ^ t[j]);
        }
    }
    void decrypt(uint8_t s[16]) const {
        const auto addKey = [&](size_t round) {
            for (size_t i = 0; i < 16; ++i) s[i] ^= rk[round * 16 + i];
        };
        const auto invShiftAndSub = [&] {
            uint8_t t[16];
            t[0] = inv_sbox[s[0]];   t[4] = inv_sbox[s[4]];   t[8]  = inv_sbox[s[8]];  t[12] = inv_sbox[s[12]];
            t[1] = inv_sbox[s[13]];  t[5] = inv_sbox[s[1]];   t[9]  = inv_sbox[s[5]];  t[13] = inv_sbox[s[9]];
            t[2] = inv_sbox[s[10]];  t[6] = inv_sbox[s[14]];  t[10] = inv_sbox[s[2]];  t[14] = inv_sbox[s[6]];
            t[3] = inv_sbox[s[7]];   t[7] = inv_sbox[s[11]];  t[11] = inv_sbox[s[15]]; t[15] = inv_sbox[s[3]];
            std::memcpy(s, t, 16);
        };
        addKey(10);
        for (size_t round = 9; round >= 1; --round) {
            invShiftAndSub();
            addKey(round);
            for (size_t c = 0; c < 4; ++c) {
                const uint8_t a0 = s[c * 4], a1 = s[c * 4 + 1], a2 = s[c * 4 + 2], a3 = s[c * 4 + 3];
                s[c * 4 + 0] = static_cast<uint8_t>(gfMul(a0, 0x0e) ^ gfMul(a1, 0x0b) ^ gfMul(a2, 0x0d) ^ gfMul(a3, 0x09));
                s[c * 4 + 1] = static_cast<uint8_t>(gfMul(a0, 0x09) ^ gfMul(a1, 0x0e) ^ gfMul(a2, 0x0b) ^ gfMul(a3, 0x0d));
                s[c * 4 + 2] = static_cast<uint8_t>(gfMul(a0, 0x0d) ^ gfMul(a1, 0x09) ^ gfMul(a2, 0x0e) ^ gfMul(a3, 0x0b));
                s[c * 4 + 3] = static_cast<uint8_t>(gfMul(a0, 0x0b) ^ gfMul(a1, 0x0d) ^ gfMul(a2, 0x09) ^ gfMul(a3, 0x0e));
            }
        }
        invShiftAndSub();
        addKey(0);
    }
};

// ---- Microsoft LZX decompressor (XEX2 compression mode 2) --------------------------------------

constexpr uint8_t lzx_extra_bits[51] = {
    0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13,14,14,
    15,15,16,16,17,17,17,17,17,17,17,17,17,17,17,17,17,17,17
};

constexpr uint32_t lzx_position_base[51] = {
    0,1,2,3,4,6,8,12,16,24,32,48,64,96,128,192,256,384,512,768,1024,1536,2048,3072,
    4096,6144,8192,12288,16384,24576,32768,49152,65536,98304,131072,196608,262144,
    393216,524288,655360,786432,917504,1048576,1179648,1310720,1441792,1572864,
    1703936,1835008,1966080,2097152
};

struct BitReader {
    std::span<const uint8_t> data;
    size_t pos = 0;
    uint64_t buf = 0;
    int left = 0;

    void ensure(int n) {
        while (left < n) {
            uint16_t word = 0;
            if (pos + 2 <= data.size()) {
                word = static_cast<uint16_t>(data[pos] | (static_cast<uint16_t>(data[pos + 1]) << 8));
                pos += 2;
            } else if (pos < data.size()) {
                word = data[pos++];
            }
            buf |= static_cast<uint64_t>(word) << (48 - left);
            left += 16;
        }
    }
    uint32_t peek(int n) {
        if (n <= 0) return 0;
        ensure(n);
        return static_cast<uint32_t>(buf >> (64 - n));
    }
    void drop(int n) {
        buf <<= n;
        left -= n;
    }
    uint32_t read(int n) {
        if (n <= 0) return 0;
        const uint32_t v = peek(n);
        drop(n);
        return v;
    }
    // Align to 16-bit boundary for uncompressed LZX blocks (skipping 1..16 padding bits).
    void alignUncompressed() {
        if (left == 0) ensure(16);
        const size_t back = static_cast<size_t>((left - 1) / 16) * 2;
        if (back <= pos) pos -= back;
        buf = 0;
        left = 0;
    }
    bool readRawU32(uint32_t& out) {
        if (pos + 4 > data.size()) return false;
        out = static_cast<uint32_t>(data[pos]) | (static_cast<uint32_t>(data[pos + 1]) << 8) |
              (static_cast<uint32_t>(data[pos + 2]) << 16) | (static_cast<uint32_t>(data[pos + 3]) << 24);
        pos += 4;
        return true;
    }
};

struct HuffmanTree {
    int table_bits = 0;
    std::vector<uint16_t> table; // Fast lookup for codes <= table_bits.
    std::vector<uint16_t> left, right; // Overflow tree nodes.
    std::vector<uint8_t> lengths;

    // Clean canonical Huffman builder supporting up to 16-bit codes cleanly.
    bool buildCanonical(const std::vector<uint8_t>& lens, int fast_bits) {
        lengths = lens;
        table_bits = fast_bits;
        const size_t syms = lens.size();
        const size_t table_size = static_cast<size_t>(1) << table_bits;
        table.assign(table_size, 0xFFFF);
        left.clear();
        right.clear();
        left.reserve(syms * 2);
        right.reserve(syms * 2);
        // Reserve node indices [0..syms-1] for leaves; internal nodes start at `syms`.
        left.resize(syms, 0xFFFF);
        right.resize(syms, 0xFFFF);

        std::array<uint32_t, 17> count{};
        for (uint8_t l : lens) {
            if (l > 16) return false;
            if (l) ++count[l];
        }
        std::array<uint32_t, 17> next_code{};
        uint32_t code = 0;
        for (int b = 1; b <= 16; ++b) {
            code = (code + count[b - 1]) << 1;
            next_code[b] = code;
        }
        if (code + count[16] > (1u << 16)) return false;

        for (size_t sym = 0; sym < syms; ++sym) {
            const uint8_t len = lens[sym];
            if (len == 0) continue;
            const uint32_t c = next_code[len]++;
            if (len <= table_bits) {
                const uint32_t shift = static_cast<uint32_t>(table_bits - len);
                const uint32_t base = c << shift;
                const uint32_t span = 1u << shift;
                if (base + span > table_size) return false;
                for (uint32_t i = 0; i < span; ++i) table[base + i] = static_cast<uint16_t>(sym);
            } else {
                const uint32_t prefix = c >> (len - table_bits);
                uint16_t* slot = &table[prefix];
                for (int bit = len - table_bits - 1; bit >= 0; --bit) {
                    if (*slot == 0xFFFF) {
                        const uint16_t node = static_cast<uint16_t>(left.size());
                        left.push_back(0xFFFF);
                        right.push_back(0xFFFF);
                        *slot = node;
                    }
                    const uint16_t node = *slot;
                    if (node < syms) return false; // Prefix conflict.
                    slot = ((c >> bit) & 1) ? &right[node] : &left[node];
                }
                *slot = static_cast<uint16_t>(sym);
            }
        }
        return true;
    }

    int decode(BitReader& br) const {
        const uint32_t idx = br.peek(table_bits);
        uint16_t sym = table[idx];
        if (sym == 0xFFFF) return -1;
        if (sym < lengths.size()) {
            br.drop(lengths[sym]);
            return sym;
        }
        br.drop(table_bits);
        while (sym >= lengths.size()) {
            if (sym >= left.size()) return -1;
            const uint32_t bit = br.read(1);
            sym = bit ? right[sym] : left[sym];
            if (sym == 0xFFFF) return -1;
        }
        return sym;
    }
};

struct LzxDecoder {
    uint32_t window_size = 0;
    size_t num_pos_slots = 0;
    size_t main_size = 0;
    std::vector<uint8_t> window;
    size_t window_pos = 0;
    uint32_t r0 = 1, r1 = 1, r2 = 1;
    bool header_read = false;
    uint32_t intel_filesize = 0;
    uint32_t frames_decoded = 0;
    int block_type = 0;
    uint32_t block_remaining = 0;
    bool block_odd = false;
    std::vector<uint8_t> main_lens;
    std::vector<uint8_t> length_lens;
    HuffmanTree main_tree, length_tree, aligned_tree;

    bool init(uint32_t win) {
        window_size = win;
        switch (win) {
        case 0x8000: num_pos_slots = 30; break;
        case 0x10000: num_pos_slots = 32; break;
        case 0x20000: num_pos_slots = 34; break;
        case 0x40000: num_pos_slots = 36; break;
        case 0x80000: num_pos_slots = 38; break;
        case 0x100000: num_pos_slots = 42; break;
        case 0x200000: num_pos_slots = 50; break;
        default: return false;
        }
        main_size = 256 + num_pos_slots * 8;
        window.assign(window_size, 0);
        main_lens.assign(main_size, 0);
        length_lens.assign(249, 0);
        return true;
    }

    static bool readLengths(BitReader& br, std::vector<uint8_t>& lens, size_t first, size_t last) {
        std::vector<uint8_t> pre_lens(20, 0);
        for (size_t i = 0; i < 20; ++i) pre_lens[i] = static_cast<uint8_t>(br.read(4));
        HuffmanTree pre;
        if (!pre.buildCanonical(pre_lens, 6)) return false;
        for (size_t x = first; x < last;) {
            const int z = pre.decode(br);
            if (z < 0) return false;
            if (z == 17) {
                const size_t run = 4 + br.read(4);
                for (size_t i = 0; i < run && x < last; ++i) lens[x++] = 0;
            } else if (z == 18) {
                const size_t run = 20 + br.read(5);
                for (size_t i = 0; i < run && x < last; ++i) lens[x++] = 0;
            } else if (z == 19) {
                const size_t run = 4 + br.read(1);
                const int sym = pre.decode(br);
                if (sym < 0 || sym > 16) return false;
                const uint8_t v = static_cast<uint8_t>((static_cast<int>(lens[x]) - sym + 17) % 17);
                for (size_t i = 0; i < run && x < last; ++i) lens[x++] = v;
            } else if (z <= 16) {
                lens[x] = static_cast<uint8_t>((static_cast<int>(lens[x]) - z + 17) % 17);
                ++x;
            } else {
                return false;
            }
        }
        return true;
    }

    bool decompressChunk(std::span<const uint8_t> chunk, size_t want, std::vector<uint8_t>& out) {
        BitReader br{chunk};
        if (!header_read) {
            header_read = true;
            if (br.read(1)) {
                const uint32_t hi = br.read(16), lo = br.read(16);
                intel_filesize = (hi << 16) | lo;
            }
        }
        const size_t start_out = out.size();
        size_t to_go = want;
        while (to_go > 0) {
            if (block_remaining == 0) {
                block_type = static_cast<int>(br.read(3));
                const uint32_t hi = br.read(16), lo = br.read(8);
                block_remaining = (hi << 8) | lo;
                block_odd = (block_remaining & 1) != 0;
                if (block_type == 2) {
                    std::vector<uint8_t> alens(8, 0);
                    for (size_t i = 0; i < 8; ++i) alens[i] = static_cast<uint8_t>(br.read(3));
                    if (!aligned_tree.buildCanonical(alens, 7)) return false;
                }
                if (block_type == 1 || block_type == 2) {
                    if (!readLengths(br, main_lens, 0, 256) || !readLengths(br, main_lens, 256, main_size)) return false;
                    if (!main_tree.buildCanonical(main_lens, 12)) return false;
                    if (!readLengths(br, length_lens, 0, 249)) return false;
                    if (!length_tree.buildCanonical(length_lens, 12)) return false;
                } else if (block_type == 3) {
                    br.alignUncompressed();
                    if (!br.readRawU32(r0) || !br.readRawU32(r1) || !br.readRawU32(r2)) return false;
                } else {
                    return false;
                }
            }
            size_t run = std::min<size_t>(to_go, block_remaining);
            to_go -= run;
            block_remaining -= static_cast<uint32_t>(run);
            if (block_type == 3) {
                if (br.pos + run > chunk.size()) return false;
                for (size_t i = 0; i < run; ++i) {
                    const uint8_t b = chunk[br.pos++];
                    window[window_pos] = b;
                    window_pos = (window_pos + 1) % window_size;
                    out.push_back(b);
                }
                if (block_remaining == 0 && block_odd && br.pos < chunk.size()) ++br.pos;
                continue;
            }
            while (run > 0) {
                const int sym = main_tree.decode(br);
                if (sym < 0) return false;
                if (sym < 256) {
                    const auto b = static_cast<uint8_t>(sym);
                    window[window_pos] = b;
                    window_pos = (window_pos + 1) % window_size;
                    out.push_back(b);
                    --run;
                    continue;
                }
                const uint32_t m = static_cast<uint32_t>(sym - 256);
                size_t match_len = m & 7;
                const size_t pos_slot = m >> 3;
                if (pos_slot >= num_pos_slots) return false;
                if (match_len == 7) {
                    const int extra_len = length_tree.decode(br);
                    if (extra_len < 0) return false;
                    match_len += static_cast<size_t>(extra_len);
                }
                match_len += 2;
                uint32_t offset = 0;
                if (pos_slot == 0) {
                    offset = r0;
                } else if (pos_slot == 1) {
                    offset = r1; r1 = r0; r0 = offset;
                } else if (pos_slot == 2) {
                    offset = r2; r2 = r0; r0 = offset;
                } else {
                    const int extra = lzx_extra_bits[pos_slot];
                    uint32_t formatted = 0;
                    if (block_type == 2 && extra >= 3) {
                        const uint32_t vbits = br.read(extra - 3) << 3;
                        const int abits = aligned_tree.decode(br);
                        if (abits < 0) return false;
                        formatted = vbits | static_cast<uint32_t>(abits);
                    } else if (extra > 0) {
                        formatted = br.read(extra);
                    }
                    offset = lzx_position_base[pos_slot] + formatted - 2;
                    r2 = r1; r1 = r0; r0 = offset;
                }
                if (offset == 0 || offset > window_size) return false;
                if (match_len > run) {
                    // A match may span a chunk boundary only within the same block; never exceed block_remaining.
                    const size_t spill = match_len - run;
                    if (spill > to_go) return false;
                    to_go -= spill;
                    if (spill > block_remaining) return false;
                    block_remaining -= static_cast<uint32_t>(spill);
                    run = match_len;
                }
                size_t src = (window_pos + window_size - offset) % window_size;
                for (size_t i = 0; i < match_len; ++i) {
                    const uint8_t b = window[src];
                    src = (src + 1) % window_size;
                    window[window_pos] = b;
                    window_pos = (window_pos + 1) % window_size;
                    out.push_back(b);
                }
                run -= match_len;
            }
        }
        // Reverse Intel E8 relative call translation when active.
        if (intel_filesize && frames_decoded < 32768 && want > 10) {
            const uint32_t cur_base = frames_decoded * 0x8000u;
            uint8_t* frame = out.data() + start_out;
            for (size_t i = 0; i + 10 < want;) {
                if (frame[i++] != 0xE8) continue;
                const int32_t abs_off = static_cast<int32_t>(
                    static_cast<uint32_t>(frame[i]) | (static_cast<uint32_t>(frame[i + 1]) << 8) |
                    (static_cast<uint32_t>(frame[i + 2]) << 16) | (static_cast<uint32_t>(frame[i + 3]) << 24));
                const int32_t cur_pos = static_cast<int32_t>(cur_base + i - 1);
                if (abs_off >= -cur_pos && abs_off < static_cast<int32_t>(intel_filesize)) {
                    const uint32_t rel = static_cast<uint32_t>(abs_off >= 0 ? abs_off - cur_pos : abs_off + static_cast<int32_t>(intel_filesize));
                    frame[i + 0] = static_cast<uint8_t>(rel & 0xFF);
                    frame[i + 1] = static_cast<uint8_t>((rel >> 8) & 0xFF);
                    frame[i + 2] = static_cast<uint8_t>((rel >> 16) & 0xFF);
                    frame[i + 3] = static_cast<uint8_t>((rel >> 24) & 0xFF);
                }
                i += 4;
            }
        }
        ++frames_decoded;
        return true;
    }
};

std::optional<std::vector<uint8_t>> decompressLzx(std::span<const uint8_t> plain, uint32_t window, size_t first, size_t image_size) {
    if (image_size == 0 || image_size > max_image) return {};
    LzxDecoder dec;
    if (!dec.init(window)) return {};
    std::vector<std::span<const uint8_t>> chunks;
    size_t p = 0, size = first;
    while (size != 0) {
        if (size < 24 || p + size > plain.size()) return {};
        const auto blk = plain.subspan(p, size);
        const auto next = be32(blk, 0);
        if (!next) return {};
        size_t q = 24;
        while (q + 2 <= blk.size()) {
            const uint16_t cs = *be16(blk, q);
            q += 2;
            if (cs == 0) break;
            if (q + cs > blk.size()) return {};
            chunks.push_back(blk.subspan(q, cs));
            q += cs;
            if (chunks.size() > (1u << 16)) return {};
        }
        p += size;
        size = *next;
    }
    std::vector<uint8_t> out;
    out.reserve(image_size);
    for (const auto chunk : chunks) {
        if (out.size() >= image_size) break;
        const size_t want = std::min<size_t>(image_size - out.size(), 0x8000);
        if (!dec.decompressChunk(chunk, want, out)) return {};
    }
    return out;
}

// ---- XDBF / XACH / XSTR ------------------------------------------------------------------------

uint64_t xdbfLanguageId(std::string_view language) {
    const auto lower = ascii_text::lower(language);
    if (lower == "polish" || lower == "pl") return 9;
    if (lower == "japanese" || lower == "ja") return 2;
    if (lower == "german" || lower == "de") return 3;
    if (lower == "french" || lower == "fr") return 4;
    if (lower == "spanish" || lower == "es") return 5;
    if (lower == "italian" || lower == "it") return 6;
    if (lower == "korean" || lower == "ko") return 7;
    if (lower == "tchinese" || lower == "zh") return 8;
    if (lower == "portuguese" || lower == "brazilian" || lower == "pt" || lower == "pt-br") return 10;
    if (lower == "russian" || lower == "ru") return 11;
    return 1; // English.
}

std::optional<Table> parseXdbfAt(std::span<const uint8_t> x, uint64_t preferred_lang) {
    if (x.size() < 24 || std::memcmp(x.data(), "XDBF", 4) != 0) return {};
    const auto table_len = be32(x, 8), count = be32(x, 12), free_len = be32(x, 16);
    if (!table_len || !count || !free_len || *table_len > 65536 || *free_len > 65536) return {};
    const size_t entries = 24;
    const size_t data = entries + static_cast<size_t>(*table_len) * 18 + static_cast<size_t>(*free_len) * 8;
    if (data > x.size()) return {};

    std::span<const uint8_t> xach, xstr_pref, xstr_en, xstr_any;
    const size_t limit = std::min<size_t>({*count, *table_len, 4096});
    for (size_t i = 0; i < limit; ++i) {
        const size_t e = entries + i * 18;
        const auto id = be64(x, e + 2);
        const auto off = be32(x, e + 10);
        const auto len = be32(x, e + 14);
        if (!id || !off || !len) return {};
        if (static_cast<uint64_t>(data) + *off + *len > x.size()) continue;
        const auto slice = x.subspan(data + *off, *len);
        if (slice.size() < 14) continue;
        if (std::memcmp(slice.data(), "XACH", 4) == 0 && xach.empty()) xach = slice;
        else if (std::memcmp(slice.data(), "XSTR", 4) == 0) {
            if (*id == preferred_lang && xstr_pref.empty()) xstr_pref = slice;
            if (*id == 1 && xstr_en.empty()) xstr_en = slice;
            if (xstr_any.empty()) xstr_any = slice;
        }
    }
    if (xach.empty()) return {};

    const auto readStrings = [](std::span<const uint8_t> s) {
        std::unordered_map<uint16_t, std::wstring> map;
        if (s.size() < 14) return map;
        const uint16_t n = *be16(s, 12);
        size_t p = 14;
        for (uint16_t i = 0; i < n && p + 4 <= s.size(); ++i) {
            const uint16_t sid = *be16(s, p), ln = *be16(s, p + 2);
            p += 4;
            if (p + ln > s.size()) break;
            map[sid] = text_encoding::wideLenient(std::string_view(reinterpret_cast<const char*>(s.data() + p), ln));
            p += ln;
        }
        return map;
    };
    const auto strings_en = readStrings(!xstr_en.empty() ? xstr_en : xstr_any);
    const auto strings_pref = !xstr_pref.empty() && xstr_pref.data() != xstr_en.data() ? readStrings(xstr_pref) : std::unordered_map<uint16_t, std::wstring>{};
    const auto lookup = [&](uint16_t sid) -> std::wstring {
        if (const auto it = strings_pref.find(sid); it != strings_pref.end() && !it->second.empty()) return it->second;
        if (const auto it = strings_en.find(sid); it != strings_en.end()) return it->second;
        return {};
    };

    const uint16_t cnt = *be16(xach, 12);
    if (cnt == 0) return {};
    Table table;
    const size_t n = std::min<size_t>(cnt, 1000);
    table.achievements.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        const size_t r = 14 + i * 36;
        if (r + 36 > xach.size()) break;
        const uint16_t id = *be16(xach, r);
        const uint16_t label = *be16(xach, r + 2);
        const uint16_t desc = *be16(xach, r + 4);
        const uint16_t unach = *be16(xach, r + 6);
        const uint16_t gs = *be16(xach, r + 12);
        auto text = lookup(desc);
        if (text.empty()) text = lookup(unach);
        table.achievements.push_back({id, lookup(label), std::move(text), gs});
    }
    return table.achievements.empty() ? std::nullopt : std::optional<Table>(std::move(table));
}

std::optional<Table> readWithKey(std::span<const uint8_t> d, const std::array<uint8_t, 16>& key, std::string_view language) {
    if (d.size() < 24 || std::memcmp(d.data(), "XEX2", 4) != 0) return {};
    const auto pe_off = be32(d, 8), sec_off = be32(d, 16), n_opt = be32(d, 20);
    if (!pe_off || !sec_off || !n_opt || *pe_off >= d.size() || static_cast<uint64_t>(*sec_off) + 8 > d.size()) return {};
    std::optional<size_t> fmt, exec;
    const size_t count = std::min<size_t>(*n_opt, 256);
    for (size_t i = 0; i < count; ++i) {
        const auto k = be32(d, 24 + i * 8), v = be32(d, 28 + i * 8);
        if (!k || !v) return {};
        if (*k == 0x000003FFu) fmt = *v;
        else if (*k == 0x00040006u) exec = *v;
    }
    if (!fmt || *fmt + 8 > d.size()) return {};
    std::string title_id;
    if (exec) {
        if (const auto tid = be32(d, *exec + 12)) {
            char hex[9];
            std::snprintf(hex, sizeof(hex), "%08X", static_cast<unsigned>(*tid));
            title_id = hex;
        }
    }
    const auto info_size = be32(d, *fmt);
    const auto enc = be16(d, *fmt + 4), comp = be16(d, *fmt + 6);
    const auto image_size = be32(d, *sec_off + 4);
    if (!info_size || !enc || !comp || !image_size || *fmt + *info_size > d.size()) return {};
    const auto payload = d.subspan(*pe_off);

    std::vector<uint8_t> plain;
    if (*enc != 0) {
        if (static_cast<uint64_t>(*sec_off) + 0x160 > d.size()) return {};
        std::array<uint8_t, 16> key_enc{};
        std::memcpy(key_enc.data(), d.data() + *sec_off + 0x150, 16);
        const auto session = aes128DecryptBlock(key, key_enc);
        plain = aes128CbcDecrypt(session, payload.subspan(0, (payload.size() / 16) * 16));
    } else {
        plain.assign(payload.begin(), payload.end());
    }

    std::vector<uint8_t> image;
    if (*comp == 0) {
        image = std::move(plain);
    } else if (*comp == 1) {
        image.reserve(std::min<size_t>(*image_size, max_image));
        size_t p = 0;
        const size_t blocks = (*info_size > 8) ? (*info_size - 8) / 8 : 0;
        for (size_t i = 0; i < blocks; ++i) {
            const auto ds = be32(d, *fmt + 8 + i * 8), zs = be32(d, *fmt + 12 + i * 8);
            if (!ds || !zs || p + *ds > plain.size()) return {};
            if (image.size() + *ds + *zs > max_image) return {};
            image.insert(image.end(), plain.begin() + static_cast<std::ptrdiff_t>(p), plain.begin() + static_cast<std::ptrdiff_t>(p + *ds));
            p += *ds;
            image.resize(image.size() + *zs, 0);
        }
    } else if (*comp == 2) {
        const auto window = be32(d, *fmt + 8), first = be32(d, *fmt + 12);
        if (!window || !first) return {};
        auto decoded = decompressLzx(plain, *window, *first, *image_size);
        if (!decoded) return {};
        image = std::move(*decoded);
    } else {
        return {};
    }

    auto table = parseXdbf(image, language);
    if (!table) return {};
    table->title_id = std::move(title_id);
    return table;
}

bool isDiscImage(const fs::path& p) {
    const auto ext = ascii_text::lower(text_encoding::utf8Lenient(p.extension().wstring()));
    return ext == ".iso" || ext == ".xiso";
}
bool isDefaultXex(const fs::path& p) {
    return ascii_text::equalIgnoreCase(text_encoding::utf8Lenient(p.filename().wstring()), "default.xex");
}
bool discHasXex(const fs::path& image) {
    const auto disc = recomp::XboxDisc::open(image);
    return disc && disc->find("default.xex") != nullptr;
}
std::vector<uint8_t> readXexBytes(const fs::path& source) {
    if (isDiscImage(source)) {
        const auto disc = recomp::XboxDisc::open(source);
        if (!disc) return {};
        const auto* entry = disc->find("default.xex");
        if (!entry || entry->folder || entry->size == 0 || entry->size > max_xex) return {};
        return disc->read(*entry, static_cast<size_t>(max_xex));
    }
    return file_io::readBytes(source, static_cast<size_t>(max_xex));
}
} // namespace

std::array<uint8_t, 16> aes128DecryptBlock(const std::array<uint8_t, 16>& key, const std::array<uint8_t, 16>& block) {
    const Aes128Schedule sched(key);
    auto out = block;
    sched.decrypt(out.data());
    return out;
}

std::vector<uint8_t> aes128CbcDecrypt(const std::array<uint8_t, 16>& key, std::span<const uint8_t> data) {
    const Aes128Schedule sched(key);
    const size_t full = (data.size() / 16) * 16;
    std::vector<uint8_t> out(data.begin(), data.begin() + static_cast<std::ptrdiff_t>(full));
    std::array<uint8_t, 16> prev{};
    for (size_t i = 0; i < full; i += 16) {
        std::array<uint8_t, 16> ct{};
        std::memcpy(ct.data(), out.data() + i, 16);
        sched.decrypt(out.data() + i);
        for (size_t j = 0; j < 16; ++j) out[i + j] ^= prev[j];
        prev = ct;
    }
    return out;
}

std::optional<Table> parseXdbf(std::span<const uint8_t> image, std::string_view language) {
    const uint64_t lang_id = xdbfLanguageId(language);
    for (size_t at = 0; at + 24 <= image.size();) {
        const auto* hit = static_cast<const uint8_t*>(std::memchr(image.data() + at, 'X', image.size() - at));
        if (!hit) break;
        const size_t pos = static_cast<size_t>(hit - image.data());
        if (pos + 24 <= image.size() && std::memcmp(hit, "XDBF", 4) == 0) {
            if (auto table = parseXdbfAt(image.subspan(pos), lang_id)) return table;
            at = pos + 4;
        } else {
            at = pos + 1;
        }
    }
    return {};
}

std::optional<Table> read(std::span<const uint8_t> bytes, std::string_view language) {
    if (auto table = readWithKey(bytes, retail_key, language)) return table;
    return readWithKey(bytes, dev_key, language);
}

fs::path findSource(const std::vector<fs::path>& roots) {
    std::error_code ec;
    for (const auto& root : roots) {
        if (root.empty()) continue;
        if (fs::is_regular_file(root, ec)) {
            if (isDefaultXex(root) || (isDiscImage(root) && discHasXex(root))) return root;
            continue;
        }
        if (!fs::is_directory(root, ec)) continue;
        for (const auto& direct : {root / L"default.xex", root / L"game" / L"default.xex"})
            if (fs::is_regular_file(direct, ec)) return direct;
        // Walk up to 4 levels deep for default.xex (bounded).
        std::vector<std::pair<fs::path, int>> stack{{root, 0}};
        size_t visited = 0;
        while (!stack.empty() && visited < 1200) {
            auto [dir, depth] = std::move(stack.back());
            stack.pop_back();
            for (fs::directory_iterator it(dir, ec), end; !ec && it != end && visited < 1200; it.increment(ec)) {
                ++visited;
                const auto p = it->path();
                if (it->is_regular_file(ec) && isDefaultXex(p)) return p;
                if (depth < 4 && it->is_directory(ec) && !it->is_symlink(ec)) stack.emplace_back(p, depth + 1);
            }
            ec.clear();
        }
        // Fallback: an Xbox disc image directly in the top folder.
        for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec))
            if (it->is_regular_file(ec) && isDiscImage(it->path()) && discHasXex(it->path())) return it->path();
        ec.clear();
    }
    return {};
}

std::optional<Table> readFromSource(const fs::path& source, const fs::path& cache_file, std::string_view language) {
    if (source.empty()) return {};
    std::error_code ec;
    const auto size = fs::file_size(source, ec);
    if (ec || size == 0) return {};
    const auto mtime = fs::last_write_time(source, ec).time_since_epoch().count();
    const std::string src_utf8 = text_encoding::utf8Lenient(source.wstring());
    const std::string lang_str = ascii_text::lower(language.empty() ? "english" : language);

    if (!cache_file.empty()) {
        if (const auto parsed = json::parse(file_io::readText(cache_file, 4 * 1024 * 1024), 4 * 1024 * 1024);
            parsed && parsed->type == json::Value::Type::object) {
            const auto* c_src = parsed->get("source");
            const auto* c_lang = parsed->get("language");
            const auto* c_size = parsed->get("size");
            const auto* c_mtime = parsed->get("mtime");
            if (c_src && c_src->stringOr() == src_utf8 && c_lang && c_lang->stringOr() == lang_str &&
                c_size && static_cast<uint64_t>(c_size->numeric) == size &&
                c_mtime && static_cast<int64_t>(c_mtime->numeric) == static_cast<int64_t>(mtime)) {
                const auto* items = parsed->get("achievements");
                if (!items || items->type != json::Value::Type::array) return {};
                Table table;
                if (const auto* tid = parsed->get("title_id")) table.title_id = tid->stringOr();
                for (const auto& item : items->elements) {
                    if (item.type != json::Value::Type::object) continue;
                    const auto* id = item.get("id");
                    if (!id || id->type != json::Value::Type::number) continue;
                    Achievement one;
                    one.id = static_cast<uint32_t>(id->numeric);
                    if (const auto* t = item.get("title")) one.title = text_encoding::wideLenient(t->stringOr());
                    if (const auto* d = item.get("description")) one.description = text_encoding::wideLenient(d->stringOr());
                    if (const auto* g = item.get("gamerscore")) one.gamerscore = static_cast<uint32_t>(g->numeric);
                    table.achievements.push_back(std::move(one));
                }
                return table.achievements.empty() ? std::nullopt : std::optional<Table>(std::move(table));
            }
        }
    }

    const auto bytes = readXexBytes(source);
    if (bytes.empty()) return {};
    auto table = read(bytes, lang_str);

    if (!cache_file.empty()) {
        auto root = json::object();
        root.properties["source"] = json::string(src_utf8);
        root.properties["language"] = json::string(lang_str);
        root.properties["size"] = json::number(static_cast<double>(size));
        root.properties["mtime"] = json::number(static_cast<double>(mtime));
        if (table) {
            root.properties["title_id"] = json::string(table->title_id);
            auto& arr = root.properties["achievements"] = json::array();
            for (const auto& one : table->achievements) {
                auto obj = json::object();
                obj.properties["id"] = json::number(static_cast<double>(one.id));
                obj.properties["title"] = json::string(text_encoding::utf8Lenient(one.title));
                obj.properties["description"] = json::string(text_encoding::utf8Lenient(one.description));
                obj.properties["gamerscore"] = json::number(static_cast<double>(one.gamerscore));
                arr.elements.push_back(std::move(obj));
            }
        }
        atomic_file::write(cache_file, json::serialize(root));
    }
    return table;
}
} // namespace xex_achievements
