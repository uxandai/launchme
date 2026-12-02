#include "../src/library/disc_identity.hpp"

#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>

namespace {
void pushU16(std::vector<uint8_t>& v, uint16_t x) {
    v.push_back(static_cast<uint8_t>(x & 0xFF));
    v.push_back(static_cast<uint8_t>((x >> 8) & 0xFF));
}
void pushU32(std::vector<uint8_t>& v, uint32_t x) {
    v.push_back(static_cast<uint8_t>(x & 0xFF));
    v.push_back(static_cast<uint8_t>((x >> 8) & 0xFF));
    v.push_back(static_cast<uint8_t>((x >> 16) & 0xFF));
    v.push_back(static_cast<uint8_t>((x >> 24) & 0xFF));
}
} // namespace

int main() {
    using namespace disc_identity;

    // 1. SYSTEM.CNF parser.
    {
        const std::string cnf = "BOOT2 = cdrom0:\\SLUS_203.12;1\r\nVER = 1.00\r\nVMODE = NTSC\r\n";
        if (parseSystemCnfId(cnf) != "SLUS-20312") return 1;
        if (parseSystemCnfId("BOOT = cdrom:\\SCES_000.01;1") != "SCES-00001") return 2;
    }

    // 2. Binary PARAM.SFO parser.
    {
        std::vector<uint8_t> sfo;
        // Header (20 bytes): \0PSF + version 1.1 + key_off + data_off + count=2
        sfo.insert(sfo.end(), {0x00, 'P', 'S', 'F', 0x01, 0x01, 0x00, 0x00});
        const uint32_t key_off = 20 + 2 * 16; // 52
        const std::string keys = std::string("TITLE\0TITLE_ID\0", 15);
        const uint32_t data_off = 68;
        pushU32(sfo, key_off);
        pushU32(sfo, data_off);
        pushU32(sfo, 2);
        // Entry 0: TITLE -> "Demon's Souls\0" (14 bytes at data_off + 0)
        pushU16(sfo, 0); pushU16(sfo, 0x0204); pushU32(sfo, 14); pushU32(sfo, 16); pushU32(sfo, 0);
        // Entry 1: TITLE_ID -> "BLUS30443\0" (10 bytes at data_off + 16)
        pushU16(sfo, 6); pushU16(sfo, 0x0204); pushU32(sfo, 10); pushU32(sfo, 16); pushU32(sfo, 16);
        sfo.insert(sfo.end(), keys.begin(), keys.end());
        while (sfo.size() < data_off) sfo.push_back(0);
        const std::string t = "Demon's Souls";
        sfo.insert(sfo.end(), t.begin(), t.end());
        while (sfo.size() < data_off + 16) sfo.push_back(0);
        const std::string id = "BLUS30443";
        sfo.insert(sfo.end(), id.begin(), id.end());
        while (sfo.size() < data_off + 32) sfo.push_back(0);

        const auto parsed = parseParamSfo(sfo);
        if (!parsed || parsed->title != L"Demon's Souls" || parsed->title_id != "BLUS30443") return 10;
    }

    // 3. Synthetic ISO9660 with PVD at LBA 16, root dir at LBA 17, SYSTEM.CNF at LBA 18.
    {
        const auto iso = std::filesystem::temp_directory_path() / L"launchme-iso9660-test.iso";
        std::vector<uint8_t> img(19 * 2048, 0);
        // Sector 16: PVD
        uint8_t* pvd = img.data() + 16 * 2048;
        pvd[0] = 1;
        std::memcpy(pvd + 1, "CD001", 5);
        std::memcpy(pvd + 40, "SILENT_HILL_2   ", 16);
        // Root dir record at byte 156: LBA=17, len=2048
        pvd[156 + 2] = 17;
        pvd[156 + 10] = 0; pvd[156 + 11] = 8; // 2048 LE
        // Sector 17: Root dir entry for "SYSTEM.CNF;1" -> LBA=18, len=32
        uint8_t* rec = img.data() + 17 * 2048;
        const char* name = "SYSTEM.CNF;1";
        const uint8_t nlen = static_cast<uint8_t>(std::strlen(name));
        rec[0] = static_cast<uint8_t>(33 + nlen + 1);
        rec[2] = 18;
        rec[10] = 32;
        rec[32] = nlen;
        std::memcpy(rec + 33, name, nlen);
        // Sector 18: SYSTEM.CNF text
        const char* cnf = "BOOT2 = cdrom0:\\SLUS_202.28;1\r\n";
        std::memcpy(img.data() + 18 * 2048, cnf, std::strlen(cnf));

        { std::ofstream out(iso, std::ios::binary); out.write(reinterpret_cast<const char*>(img.data()), static_cast<std::streamsize>(img.size())); }
        const auto parsed = readIso9660(iso);
        std::error_code ec;
        std::filesystem::remove(iso, ec);
        if (!parsed || parsed->title_id != "SLUS-20228" || parsed->title != L"SILENT_HILL_2") return 20;
    }

    std::cout << "Disc identity (ISO9660 + PARAM.SFO) tests passed\n";
    return 0;
}
