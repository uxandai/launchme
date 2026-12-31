// Recomp Achievements: catalog/manifest fields, Xbox 360 XEX2 (AES-128, basic & LZX compression,
// XDBF/XACH/XSTR), ReXGlue TOML unlocks, local persistent store, SPEC v1 protocol & live RL_SESSION IPC.
#include "../src/library/recomp_achievements.hpp"
#include "../src/library/recomp_catalog.hpp"
#include "../src/library/recomp_install.hpp"
#include "../src/library/xex_achievements.hpp"
#include "../src/platform/file_io.hpp"
#include "../src/platform/recomp_channel.hpp"
#include "../src/platform/text_encoding.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <fstream>
#include <iostream>
#include <mutex>
#include <thread>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#else
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace {
int failures = 0;
void check(bool ok, const char* what, int line) {
    if (!ok) {
        std::cerr << "line " << line << ": " << what << '\n';
        ++failures;
    }
}
#define CHECK(cond) check((cond), #cond, __LINE__)

void putBytes(const fs::path& file, std::span<const uint8_t> bytes) {
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    std::ofstream(file, std::ios::binary | std::ios::trunc).write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}
void putText(const fs::path& file, std::string_view text) {
    putBytes(file, std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(text.data()), text.size()));
}

void pushBe16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v >> 8));
    out.push_back(static_cast<uint8_t>(v & 0xFF));
}
void pushBe32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>(v >> 24));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    out.push_back(static_cast<uint8_t>(v & 0xFF));
}
void pushBe64(std::vector<uint8_t>& out, uint64_t v) {
    pushBe32(out, static_cast<uint32_t>(v >> 32));
    pushBe32(out, static_cast<uint32_t>(v & 0xFFFFFFFFu));
}

// Forward AES-128 block encryption for constructing encrypted synthetic XEX2 test inputs.
constexpr uint8_t aes_sbox[256] = {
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
constexpr uint8_t aes_rcon[11] = {0x00, 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80, 0x1b, 0x36};
uint8_t xtime(uint8_t x) { return static_cast<uint8_t>((x << 1) ^ ((x & 0x80) ? 0x1b : 0)); }

std::array<uint8_t, 16> aesEncryptBlock(const std::array<uint8_t, 16>& key, std::array<uint8_t, 16> s) {
    std::array<uint8_t, 176> rk{};
    std::memcpy(rk.data(), key.data(), 16);
    for (size_t i = 4; i < 44; ++i) {
        uint8_t t[4];
        std::memcpy(t, &rk[(i - 1) * 4], 4);
        if (i % 4 == 0) {
            const uint8_t tmp = t[0];
            t[0] = static_cast<uint8_t>(aes_sbox[t[1]] ^ aes_rcon[i / 4]);
            t[1] = aes_sbox[t[2]]; t[2] = aes_sbox[t[3]]; t[3] = aes_sbox[tmp];
        }
        for (size_t j = 0; j < 4; ++j) rk[i * 4 + j] = static_cast<uint8_t>(rk[(i - 4) * 4 + j] ^ t[j]);
    }
    for (size_t i = 0; i < 16; ++i) s[i] ^= rk[i];
    for (size_t r = 1; r <= 10; ++r) {
        std::array<uint8_t, 16> t{};
        t[0] = aes_sbox[s[0]]; t[4] = aes_sbox[s[4]]; t[8] = aes_sbox[s[8]]; t[12] = aes_sbox[s[12]];
        t[1] = aes_sbox[s[5]]; t[5] = aes_sbox[s[9]]; t[9] = aes_sbox[s[13]]; t[13] = aes_sbox[s[1]];
        t[2] = aes_sbox[s[10]]; t[6] = aes_sbox[s[14]]; t[10] = aes_sbox[s[2]]; t[14] = aes_sbox[s[6]];
        t[3] = aes_sbox[s[15]]; t[7] = aes_sbox[s[3]]; t[11] = aes_sbox[s[7]]; t[15] = aes_sbox[s[11]];
        s = t;
        if (r < 10) {
            for (size_t c = 0; c < 4; ++c) {
                const uint8_t a0 = s[c * 4], a1 = s[c * 4 + 1], a2 = s[c * 4 + 2], a3 = s[c * 4 + 3];
                const uint8_t x = static_cast<uint8_t>(a0 ^ a1 ^ a2 ^ a3);
                s[c * 4 + 0] ^= static_cast<uint8_t>(x ^ xtime(static_cast<uint8_t>(a0 ^ a1)));
                s[c * 4 + 1] ^= static_cast<uint8_t>(x ^ xtime(static_cast<uint8_t>(a1 ^ a2)));
                s[c * 4 + 2] ^= static_cast<uint8_t>(x ^ xtime(static_cast<uint8_t>(a2 ^ a3)));
                s[c * 4 + 3] ^= static_cast<uint8_t>(x ^ xtime(static_cast<uint8_t>(a3 ^ a0)));
            }
        }
        for (size_t i = 0; i < 16; ++i) s[i] ^= rk[r * 16 + i];
    }
    return s;
}

std::vector<uint8_t> aesCbcEncrypt(const std::array<uint8_t, 16>& key, std::vector<uint8_t> data) {
    while (data.size() % 16 != 0) data.push_back(0);
    std::array<uint8_t, 16> prev{};
    for (size_t i = 0; i < data.size(); i += 16) {
        std::array<uint8_t, 16> blk{};
        for (size_t j = 0; j < 16; ++j) blk[j] = static_cast<uint8_t>(data[i + j] ^ prev[j]);
        const auto ct = aesEncryptBlock(key, blk);
        std::memcpy(data.data() + i, ct.data(), 16);
        prev = ct;
    }
    return data;
}

// Builds a synthetic XDBF blob with XACH + English XSTR (id 1) + Polish XSTR (id 9).
std::vector<uint8_t> makeXdbf() {
    std::vector<uint8_t> xach{'X', 'A', 'C', 'H', 0, 0, 0, 1, 0, 0, 0, 0};
    pushBe16(xach, 2); // 2 achievements.
    // Record 1: id=7, label=1, desc=2, unachieved=0, gs=25
    std::vector<uint8_t> r1(36, 0);
    r1[1] = 7; r1[3] = 1; r1[5] = 2; r1[13] = 25;
    xach.insert(xach.end(), r1.begin(), r1.end());
    // Record 2: id=21, label=3, desc=0, unachieved=4 (tests fallback to unachieved desc), gs=50
    std::vector<uint8_t> r2(36, 0);
    r2[1] = 21; r2[3] = 3; r2[7] = 4; r2[13] = 50;
    xach.insert(xach.end(), r2.begin(), r2.end());

    const auto makeXstr = [](const std::vector<std::pair<uint16_t, std::string>>& items) {
        std::vector<uint8_t> s{'X', 'S', 'T', 'R', 0, 0, 0, 1, 0, 0, 0, 0};
        pushBe16(s, static_cast<uint16_t>(items.size()));
        for (const auto& [id, text] : items) {
            pushBe16(s, id);
            pushBe16(s, static_cast<uint16_t>(text.size()));
            s.insert(s.end(), text.begin(), text.end());
        }
        return s;
    };
    const auto xstr_en = makeXstr({{1, "First Step"}, {2, "Clear stage 1"}, {3, "Champion"}, {4, "Win the tournament"}});
    const auto xstr_pl = makeXstr({{1, "Pierwszy krok"}, {2, "Ukoncz etap 1"}, {3, "Mistrz"}, {4, "Wygraj turniej"}});

    std::vector<uint8_t> x{'J', 'U', 'N', 'K', 'X', 'D', 'B', 'F'};
    pushBe32(x, 0x00010000); // version
    pushBe32(x, 3);          // table_len
    pushBe32(x, 3);          // entry count
    pushBe32(x, 0);          // free_len
    pushBe32(x, 0);          // free_count (header is 24 bytes)
    const auto pushEntry = [&](uint16_t ns, uint64_t id, uint32_t off, uint32_t len) {
        pushBe16(x, ns); pushBe64(x, id); pushBe32(x, off); pushBe32(x, len);
    };
    uint32_t off = 0;
    pushEntry(1, 0x58414348ULL, off, static_cast<uint32_t>(xach.size())); off += static_cast<uint32_t>(xach.size());
    pushEntry(2, 1ULL, off, static_cast<uint32_t>(xstr_en.size())); off += static_cast<uint32_t>(xstr_en.size());
    pushEntry(2, 9ULL, off, static_cast<uint32_t>(xstr_pl.size()));
    x.insert(x.end(), xach.begin(), xach.end());
    x.insert(x.end(), xstr_en.begin(), xstr_en.end());
    x.insert(x.end(), xstr_pl.begin(), xstr_pl.end());
    return x;
}

// Wraps an image inside a valid XEX2 executable (enc=0/1, comp=0/1/2).
std::vector<uint8_t> makeXex2(uint32_t title_id, const std::vector<uint8_t>& image, uint16_t enc, uint16_t comp) {
    // Layout:
    // 0x000: XEX2 header (24 bytes) + 2 optional headers (16 bytes) = 40 bytes
    // 0x030: exec info (24 bytes; title_id at +12)
    // 0x050: file format info (up to 32 bytes)
    // 0x080: security info (0x170 bytes; image_size at +4, encrypted session key at +0x150)
    // 0x200: payload
    constexpr uint32_t exec_off = 0x030, fmt_off = 0x050, sec_off = 0x080, pe_off = 0x200;
    std::vector<uint8_t> xex(pe_off, 0);
    std::memcpy(xex.data(), "XEX2", 4);
    const auto put32 = [&](size_t at, uint32_t v) {
        xex[at] = static_cast<uint8_t>(v >> 24); xex[at + 1] = static_cast<uint8_t>((v >> 16) & 0xFF);
        xex[at + 2] = static_cast<uint8_t>((v >> 8) & 0xFF); xex[at + 3] = static_cast<uint8_t>(v & 0xFF);
    };
    const auto put16 = [&](size_t at, uint16_t v) {
        xex[at] = static_cast<uint8_t>(v >> 8); xex[at + 1] = static_cast<uint8_t>(v & 0xFF);
    };
    put32(8, pe_off);
    put32(16, sec_off);
    put32(20, 2); // 2 optional headers
    put32(24, 0x000003FFu); put32(28, fmt_off);
    put32(32, 0x00040006u); put32(36, exec_off);
    put32(exec_off + 12, title_id);
    put32(sec_off + 4, static_cast<uint32_t>(image.size()));

    std::vector<uint8_t> payload;
    if (comp == 0) {
        put32(fmt_off, 8);
        put16(fmt_off + 4, enc);
        put16(fmt_off + 6, 0);
        payload = image;
    } else if (comp == 1) {
        // Basic compression: real image bytes followed by 64 zero bytes.
        put32(fmt_off, 16);
        put16(fmt_off + 4, enc);
        put16(fmt_off + 6, 1);
        put32(fmt_off + 8, static_cast<uint32_t>(image.size()));
        put32(fmt_off + 12, 64);
        put32(sec_off + 4, static_cast<uint32_t>(image.size() + 64));
        payload = image;
    } else if (comp == 2) {
        // LZX with an uncompressed block (type 3) holding `image`.
        // Bits in MSB-first 16-bit LE words:
        // bit 0: intel_flag=0 (1 bit)
        // bits 1..3: block_type=3 (0b011)
        // bits 4..27: block_len = image.size() (24 bits)
        // bits 28..31: 4 zero pad bits to align to 16-bit boundary (total 32 bits = 2 words)
        const uint32_t blen = static_cast<uint32_t>(image.size());
        const uint32_t top32 = (0u << 31) | (3u << 28) | ((blen & 0xFFFFFFu) << 4);
        const uint16_t w0 = static_cast<uint16_t>(top32 >> 16);
        const uint16_t w1 = static_cast<uint16_t>(top32 & 0xFFFFu);
        std::vector<uint8_t> chunk;
        chunk.push_back(static_cast<uint8_t>(w0 & 0xFF)); chunk.push_back(static_cast<uint8_t>(w0 >> 8));
        chunk.push_back(static_cast<uint8_t>(w1 & 0xFF)); chunk.push_back(static_cast<uint8_t>(w1 >> 8));
        // R0, R1, R2 (LE u32 each)
        for (int r = 0; r < 3; ++r) { chunk.push_back(1); chunk.push_back(0); chunk.push_back(0); chunk.push_back(0); }
        chunk.insert(chunk.end(), image.begin(), image.end());
        if (image.size() & 1) chunk.push_back(0);

        // XEX2 LZX block: next_block_size(4)=0, hash(20)=0, chunk_size(2), chunk, terminator(2)=0
        std::vector<uint8_t> blk(24, 0);
        pushBe16(blk, static_cast<uint16_t>(chunk.size()));
        blk.insert(blk.end(), chunk.begin(), chunk.end());
        pushBe16(blk, 0);

        put32(fmt_off, 16);
        put16(fmt_off + 4, enc);
        put16(fmt_off + 6, 2);
        put32(fmt_off + 8, 0x8000); // 32 KB window
        put32(fmt_off + 12, static_cast<uint32_t>(blk.size()));
        payload = std::move(blk);
    }

    if (enc != 0) {
        constexpr std::array<uint8_t, 16> retail{
            0x20, 0xB1, 0x85, 0xA5, 0x9D, 0x28, 0xFD, 0xC3, 0x40, 0x58, 0x3F, 0xBB, 0x08, 0x96, 0xBF, 0x91};
        constexpr std::array<uint8_t, 16> session{
            0x10, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF, 0x01};
        const auto enc_session = aesEncryptBlock(retail, session);
        std::memcpy(xex.data() + sec_off + 0x150, enc_session.data(), 16);
        payload = aesCbcEncrypt(session, std::move(payload));
    }
    xex.insert(xex.end(), payload.begin(), payload.end());
    return xex;
}

void catalogAndManifestTests(const fs::path& root) {
    const char* cat_json = R"JSON({"catalogVersion":1,"apps":[
        {"id":"svr2007","name":"SVR 2007","origin":"x360","repo":"a/b","title_id":"545107e0","achievements_folder":"{game}\\userdata","assets":{"windows":"g.zip"}},
        {"id":"badtid","name":"Bad","origin":"x360","repo":"a/c","title_id":"nothex!!","assets":{"windows":"g.zip"}}
    ]})JSON";
    const auto cat = recomp::parseCatalog(cat_json);
    CHECK(cat.has_value());
    if (cat) {
        const auto* app = cat->find("svr2007");
        CHECK(app && app->title_id == "545107E0" && app->achievements_folder == "{game}\\userdata");
        const auto* bad = cat->find("badtid");
        CHECK(bad && bad->title_id.empty());
    }

    const char* man_json = R"JSON({"format":1,
        "start":{"program":["game.exe"]},
        "achievements":[
            {"id":1,"title":"Off We Go","description":"Finish tutorial","type":"progression","event":"tutorial_done","icon":"flag"},
            {"id":2,"title":"Credits","description":"Beat game","points":50,"type":"win","event":"beat_boss"},
            {"id":2,"title":"Duplicate ID Ignored","description":"dup","event":"dup"}
        ],
        "games":[
            {"id":"g1","name":"Game 1","achievements":[{"id":10,"title":"G1 Start","description":"Go","trigger":"0xH0010=1"}]},
            {"id":"g2","name":"Game 2","achievements":[{"id":20,"title":"G2 Start","description":"Go","event":"g2_go"}]}
        ]
    })JSON";
    const auto man = recomp::parseManifest(man_json, recomp::System::windows);
    CHECK(man.has_value());
    if (man) {
        CHECK(man->achievements.size() == 2);
        CHECK(man->achievements[0].id == 1 && man->achievements[0].points == 5 && man->achievements[0].event == "tutorial_done");
        CHECK(man->achievements[1].id == 2 && man->achievements[1].points == 50 && man->achievements[1].type == "win");
        CHECK(man->games.size() == 2 && man->games[0].achievements.size() == 1 && man->games[0].achievements[0].trigger == "0xH0010=1");
        CHECK(man->games[1].achievements.size() == 1 && man->games[1].achievements[0].event == "g2_go");
    }

    const auto standalone = recomp::parseAchievementList(R"JSON({
        "format":1,"game":"smw","source":"memory","console":"snes","rich_presence":"Display:\nWorld 1",
        "achievements":[{"id":1,"title":"Cape","description":"Get a cape","points":10,"trigger":"0xH0019=2"}]
    })JSON");
    CHECK(standalone && standalone->console == "snes" && standalone->achievements.size() == 1 && !standalone->rich_presence.empty());

    // Installed state round-trip keeps origin, title_id and achievements_folder.
    recomp::State st;
    recomp::Installed inst;
    inst.id = "svr2007"; inst.name = L"SVR"; inst.folder = root / "svr";
    inst.origin = "x360"; inst.title_id = "545107E0"; inst.achievements_folder = "{game}\\userdata";
    st.games.push_back(inst);
    CHECK(recomp::saveState(st, root));
    const auto loaded = recomp::loadState(root);
    CHECK(loaded.games.size() == 1 && loaded.games[0].origin == "x360" && loaded.games[0].title_id == "545107E0" &&
          loaded.games[0].achievements_folder == "{game}\\userdata");
}

void xexTests(const fs::path& root) {
    // NIST FIPS-197 Appendix C.1 AES-128 test vector.
    const std::array<uint8_t, 16> key{0x00,0x01,0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09,0x0a,0x0b,0x0c,0x0d,0x0e,0x0f};
    const std::array<uint8_t, 16> ct{0x69,0xc4,0xe0,0xd8,0x6a,0x7b,0x04,0x30,0xd8,0xcd,0xb7,0x80,0x70,0xb4,0xc5,0x5a};
    const std::array<uint8_t, 16> expected{0x00,0x11,0x22,0x33,0x44,0x55,0x66,0x77,0x88,0x99,0xaa,0xbb,0xcc,0xdd,0xee,0xff};
    CHECK(xex_achievements::aes128DecryptBlock(key, ct) == expected);

    const auto xdbf = makeXdbf();
    const auto en = xex_achievements::parseXdbf(xdbf, "english");
    CHECK(en && en->achievements.size() == 2);
    if (en) {
        CHECK(en->achievements[0].id == 7 && en->achievements[0].title == L"First Step" && en->achievements[0].description == L"Clear stage 1" && en->achievements[0].gamerscore == 25);
        CHECK(en->achievements[1].id == 21 && en->achievements[1].title == L"Champion" && en->achievements[1].description == L"Win the tournament" && en->achievements[1].gamerscore == 50);
    }
    const auto pl = xex_achievements::parseXdbf(xdbf, "polish");
    CHECK(pl && pl->achievements.size() == 2 && pl->achievements[0].title == L"Pierwszy krok" && pl->achievements[1].description == L"Wygraj turniej");

    // 1. Unencrypted, uncompressed XEX2.
    const auto xex_plain = makeXex2(0x54540830u, xdbf, 0, 0);
    const auto t0 = xex_achievements::read(xex_plain, "english");
    CHECK(t0 && t0->title_id == "54540830" && t0->achievements.size() == 2);

    // 2. Retail AES-128 encrypted + basic compressed XEX2.
    const auto xex_basic = makeXex2(0x545107E0u, xdbf, 1, 1);
    const auto t1 = xex_achievements::read(xex_basic, "english");
    CHECK(t1 && t1->title_id == "545107E0" && t1->achievements.size() == 2 && t1->achievements[0].title == L"First Step");

    // 3. Retail AES-128 encrypted + LZX compressed XEX2.
    const auto xex_lzx = makeXex2(0x58410A9Fu, xdbf, 1, 2);
    const auto t2 = xex_achievements::read(xex_lzx, "polish");
    CHECK(t2 && t2->title_id == "58410A9F" && t2->achievements.size() == 2 && t2->achievements[0].title == L"Pierwszy krok");

    // 4. File discovery + on-disk JSON cache.
    const auto game_dir = root / "x360game";
    putBytes(game_dir / "game" / "default.xex", xex_basic);
    const auto src = xex_achievements::findSource({game_dir});
    CHECK(src == game_dir / "game" / "default.xex");
    const auto cache = root / "xex-cache.json";
    const auto from_disk = xex_achievements::readFromSource(src, cache, "english");
    CHECK(from_disk && from_disk->title_id == "545107E0" && from_disk->achievements.size() == 2);
    CHECK(file_io::isFile(cache));
    const auto from_cache = xex_achievements::readFromSource(src, cache, "english");
    CHECK(from_cache && from_cache->title_id == "545107E0" && from_cache->achievements.size() == 2);
}

void tomlStoreAndResolveTests(const fs::path& root) {
    using namespace recomp_achievements;
    // FILETIME for 2026-01-01T00:00:00Z = (1767225600 + 11644473600) * 10000000 = 134116992000000000
    CHECK(filetimeToUnix(134116992000000000ULL) == 1767225600ULL);
    CHECK(gamerscorePoints(10) == 5 && gamerscorePoints(25) == 10 && gamerscorePoints(50) == 25 && gamerscorePoints(100) == 50);

    const char* toml = R"TOML(
[unlocked.7]
filetime = 134116992000000000

[unlocked."0x15"]
filetime = 134116993000000000 # comment

[unlocked.999999]
filetime = 134116993000000000
)TOML";
    const auto parsed = parseUnlockToml(toml);
    CHECK(parsed.size() == 2 && parsed.at(7) == 1767225600ULL && parsed.at(21) == 1767225700ULL);

    // End-to-end Xbox 360 resolve: default.xex + ReXGlue .toml + extra >=100001 manifest achievement.
    const auto x360_dir = root / "svr2007";
    putBytes(x360_dir / "default.xex", makeXex2(0x545107E0u, makeXdbf(), 1, 1));
    putText(x360_dir / "userdata" / "achievements" / "545107E0.toml", "[unlocked.7]\nfiletime = 134116992000000000\n");

    Store store;
    CHECK(recordUnlock(store, "svr2007", "100001", 1767225800ULL, "event"));
    CHECK(!recordUnlock(store, "svr2007", "100001", 1767225900ULL, "event")); // Already recorded.
    const auto store_file = root / "config" / "achievements-store.json";
    CHECK(saveStore(store, store_file));
    const auto reloaded = loadStore(store_file);

    Target target;
    target.game_id = "svr2007";
    target.origin = "x360";
    target.achievements_folder = "{game}\\userdata";
    target.install_folder = x360_dir;
    target.manifest_json = R"({"format":1,"start":{"program":["g.exe"]},"achievements":[{"id":100001,"title":"Bonus","description":"Extra","event":"bonus"}]})";
    target.config_dir = root / "config";
    target.search_user_roots = false;

    const auto res = resolve(target, &reloaded);
    CHECK(res.found && res.title_id == "545107E0" && res.achievements.total == 3 && res.achievements.unlocked == 2);
    CHECK(res.achievements.items[0].id == "7" && res.achievements.items[0].achieved && res.achievements.items[0].name == L"First Step");
    CHECK(res.achievements.items[1].id == "21" && !res.achievements.items[1].achieved);
    CHECK(res.achievements.items[2].id == "100001" && res.achievements.items[2].achieved && res.achievements.items[2].name == L"Bonus");

    // Local SPEC v1 memory list + RL_SESSION message building & parsing.
    putText(root / "config" / "lists" / "smw.json", R"JSON({
        "format":1,"game":"smw","source":"memory","console":"snes","rich_presence":"World 1",
        "achievements":[
            {"id":1,"title":"Cape","description":"Get a cape","trigger":"0xH0019=2"},
            {"id":2,"title":"Boss","description":"Beat boss","event":"beat_boss"}
        ]
    })JSON");
    Target mem_target;
    mem_target.game_id = "smw";
    mem_target.config_dir = root / "config";
    mem_target.search_user_roots = false;
    const auto mem_res = resolve(mem_target, &reloaded);
    CHECK(mem_res.found && mem_res.definitions.size() == 2);
    const auto list_msg = buildListMessage(mem_res.definitions, {1}, mem_res.rich_presence);
    CHECK(list_msg.find("\"t\":\"list\"") != std::string::npos && list_msg.find("0xH0019=2") != std::string::npos &&
          list_msg.find("\"unlocked\":[1]") != std::string::npos && list_msg.find("beat_boss") == std::string::npos);

    const auto hello = parseMessage(R"({"t":"hello","sdk":1,"console":"n64","memory":true,"game":"smw","version":"1.0"})");
    CHECK(hello && hello->type == Message::Type::hello && hello->memory && hello->console == "n64" && hello->name == "smw");
    const auto nl = parseMessage(R"({"t":"native_list","achievements":[{"id":5,"title":"Win","description":"Do it","gamerscore":30}]})");
    CHECK(nl && nl->type == Message::Type::native_list && nl->native_list.size() == 1 && nl->native_list[0].gamerscore == 30);
    const auto ev = parseMessage(R"({"t":"event","name":"beat_boss","frame":120,"earlier":true})");
    CHECK(ev && ev->type == Message::Type::event && ev->name == "beat_boss" && ev->earlier);
    const auto un = parseMessage(R"({"t":"unlock","id":1,"frame":42})");
    CHECK(un && un->type == Message::Type::unlock && un->id == 1);
}

void channelIpcTests() {
    recomp_channel::Server server;
    std::mutex mutex;
    std::condition_variable cv;
    std::vector<std::string> received;

    const std::string sid = "test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    CHECK(server.start(sid, [&](std::string_view line) {
        {
            std::lock_guard lock(mutex);
            received.emplace_back(line);
        }
        cv.notify_all();
        if (line.find("\"hello\"") != std::string_view::npos) {
            server.send(recomp_achievements::buildQuietMessage());
            server.send(R"({"t":"list","achievements":[{"id":1,"trigger":"0xH0019=2"}]})");
        }
    }));
    CHECK(server.running() && !server.address().empty());

    const auto runClientPass = [&](const std::string& send_payload, std::string& reply_out) -> bool {
#ifdef _WIN32
        HANDLE pipe = INVALID_HANDLE_VALUE;
        for (int tries = 0; tries < 40 && pipe == INVALID_HANDLE_VALUE; ++tries) {
            pipe = CreateFileW(server.address().c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
            if (pipe == INVALID_HANDLE_VALUE) std::this_thread::sleep_for(std::chrono::milliseconds(15));
        }
        if (pipe == INVALID_HANDLE_VALUE) return false;
        DWORD written = 0;
        if (!WriteFile(pipe, send_payload.data(), static_cast<DWORD>(send_payload.size()), &written, nullptr) || written != send_payload.size()) {
            CloseHandle(pipe); return false;
        }
        // Read until we have 2 newline-terminated lines from the server.
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        while (std::count(reply_out.begin(), reply_out.end(), '\n') < 2 && std::chrono::steady_clock::now() < deadline) {
            DWORD avail = 0;
            if (!PeekNamedPipe(pipe, nullptr, 0, nullptr, &avail, nullptr)) break;
            if (avail == 0) { std::this_thread::sleep_for(std::chrono::milliseconds(10)); continue; }
            char buf[1024];
            DWORD got = 0;
            if (!ReadFile(pipe, buf, std::min<DWORD>(avail, sizeof(buf)), &got, nullptr) || got == 0) break;
            reply_out.append(buf, got);
        }
        CloseHandle(pipe);
        return true;
#else
        const std::string path = text_encoding::utf8Lenient(server.address());
        const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
        if (fd < 0) return false;
        sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        std::memcpy(addr.sun_path, path.c_str(), std::min(path.size() + 1, sizeof(addr.sun_path)));
        if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) { ::close(fd); return false; }
        if (::write(fd, send_payload.data(), send_payload.size()) != static_cast<ssize_t>(send_payload.size())) { ::close(fd); return false; }
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        while (std::count(reply_out.begin(), reply_out.end(), '\n') < 2 && std::chrono::steady_clock::now() < deadline) {
            char buf[1024];
            const ssize_t got = ::recv(fd, buf, sizeof(buf), MSG_DONTWAIT);
            if (got > 0) reply_out.append(buf, static_cast<size_t>(got));
            else std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        ::close(fd);
        return true;
#endif
    };

    // First connection: hello + event + unlock.
    std::string reply1;
    CHECK(runClientPass("{\"t\":\"hello\",\"sdk\":1,\"console\":\"snes\",\"memory\":true}\n{\"t\":\"event\",\"name\":\"tutorial_done\",\"frame\":10}\n{\"t\":\"unlock\",\"id\":1,\"frame\":20}\n", reply1));
    CHECK(reply1.find("\"t\":\"quiet\"") != std::string::npos && reply1.find("\"t\":\"list\"") != std::string::npos);

    // Second connection (reconnect via spare pipe/socket): hello + native.
    std::string reply2;
    CHECK(runClientPass("{\"t\":\"hello\",\"sdk\":1,\"console\":\"x360\",\"memory\":false}\n{\"t\":\"native\",\"id\":7,\"frame\":30}\n", reply2));
    CHECK(reply2.find("\"t\":\"quiet\"") != std::string::npos);

    {
        std::unique_lock lock(mutex);
        cv.wait_for(lock, std::chrono::seconds(2), [&] { return received.size() >= 5; });
        CHECK(received.size() == 5);
    }
    server.stop();
    CHECK(!server.running());
}
} // namespace

int main() {
    const fs::path root = fs::temp_directory_path() / ("launchme-recomp-ach-test-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::error_code ec;
    fs::create_directories(root, ec);

    catalogAndManifestTests(root);
    xexTests(root);
    tomlStoreAndResolveTests(root);
    channelIpcTests();

    fs::remove_all(root, ec);
    return failures ? 1 : 0;
}
