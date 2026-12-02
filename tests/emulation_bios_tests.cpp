#include "../src/library/emulation_bios.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>

int main() {
    using namespace emulation_bios;
    const auto dir = std::filesystem::temp_directory_path() / L"launchme-bios-test";
    const auto cache = dir / L"bios-index.tsv";
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir / L"bios", ec);

    // 1. Empty folder -> PS1 missing required BIOS, SNES needs no BIOS.
    {
        const auto idx = scan({dir / L"bios"}, {});
        const auto psx = checkSystem("psx", idx);
        if (!psx.needs_bios || psx.ready || psx.missing_required.empty()) return 1;
        const auto snes = checkSystem("snes", idx);
        if (snes.needs_bios || !snes.ready) return 2;
    }

    // 2. Add PS1 & Dreamcast BIOS files -> scan, persist cache, reload, verify ready.
    {
        { std::ofstream f(dir / L"bios" / L"scph5501.bin", std::ios::binary); f << "dummy-ps1-bios"; }
        { std::ofstream f(dir / L"bios" / L"dc_boot.bin", std::ios::binary); f << "dummy-dc-bios"; }
        const auto idx = scan({dir / L"bios"}, {});
        if (idx.files.size() != 2) return 10;
        if (!saveIndex(cache, idx)) return 11;

        const auto loaded = loadIndex(cache);
        if (loaded.files.size() != 2) return 12;
        const auto rescanned = scan({dir / L"bios"}, loaded);
        if (rescanned.files.size() != 2) return 13;

        const auto psx = checkSystem("psx", rescanned);
        const auto dc = checkSystem("dreamcast", rescanned);
        const auto saturn = checkSystem("saturn", rescanned);
        if (!psx.ready || !dc.ready || saturn.ready) return 14;
    }

    std::filesystem::remove_all(dir, ec);
    std::cout << "Emulation BIOS tests passed\n";
    return 0;
}
