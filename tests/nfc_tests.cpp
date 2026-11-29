#include "../src/platform/library_state.hpp"
#include "../src/platform/nfc_reader.hpp"

#include <array>
#include <filesystem>
#include <iostream>

int main() {
    namespace fs = std::filesystem;
    // 1. UID formatting and normalization.
    const std::array<uint8_t, 7> ntag_uid{0x04, 0xA2, 0x3F, 0x11, 0x9B, 0x5C, 0x80};
    if (nfc::formatUid(ntag_uid) != "04:A2:3F:11:9B:5C:80") return 1;
    if (nfc::normalizeUid("04a23f119b5c80") != "04:A2:3F:11:9B:5C:80") return 2;
    if (nfc::normalizeUid("04-a2 3f:11-9b:5c:80") != "04:A2:3F:11:9B:5C:80") return 3;
    if (!nfc::validUid("04:A2:3F:11:9B:5C:80")) return 4;
    if (nfc::validUid("04:a2:3f:11:9b:5c:80")) return 5; // Must be uppercase canonical form.
    if (nfc::validUid("04:A2:3F")) return 6;            // Too short (< 4 bytes).
    if (!nfc::normalizeUid("04:ZZ:3F:11").empty()) return 7;
    if (!nfc::normalizeUid("04:A2:3F:1").empty()) return 8; // Odd nibble count.

    // 2. PC/SC Get Data (FF CA 00 00 00) APDU response parsing.
    const std::array<uint8_t, 9> ok_resp{0x04, 0xA2, 0x3F, 0x11, 0x9B, 0x5C, 0x80, 0x90, 0x00};
    if (nfc::parseGetUidResponse(ok_resp) != "04:A2:3F:11:9B:5C:80") return 9;
    const std::array<uint8_t, 6> err_resp{0x04, 0xA2, 0x3F, 0x11, 0x63, 0x00};
    if (!nfc::parseGetUidResponse(err_resp).empty()) return 10;
    const std::array<uint8_t, 5> short_resp{0x04, 0xA2, 0x3F, 0x90, 0x00};
    if (!nfc::parseGetUidResponse(short_resp).empty()) return 11;

    // 3. Persistence in LibraryState (nfc-tag and launch_flag::nfc_suspend).
    const auto temp = fs::temp_directory_path() / L"launchme-nfc-tests";
    std::error_code ec;
    fs::remove_all(temp, ec);
    fs::create_directories(temp, ec);
    const auto file = temp / L"library-state.ini";

    LibraryState state;
    state.nfc_tags["04:A2:3F:11:9B:5C:80"] = "steam:42";
    state.nfc_tags["DE:AD:BE:EF"] = "custom:retro-1";
    state.launch_flags["steam:42"] = launch_flag::log | launch_flag::nfc_suspend;
    if (!saveLibraryState(state, file)) return 12;

    const auto loaded = loadLibraryState(file);
    if (!loaded) return 13;
    if (*loaded != state) return 14;
    if (loaded->nfc_tags.at("04:A2:3F:11:9B:5C:80") != "steam:42") return 15;
    if ((loaded->launch_flags.at("steam:42") & launch_flag::nfc_suspend) == 0) return 16;

    // Invalid UID is rejected on save.
    LibraryState bad;
    bad.nfc_tags["not-a-uid"] = "steam:42";
    if (saveLibraryState(bad, file)) return 17;

    fs::remove_all(temp, ec);
    std::cout << "NFC UID parsing, APDU response and LibraryState persistence passed\n";
    return 0;
}
