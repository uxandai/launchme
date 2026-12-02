#include "../src/library/setup_installer.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>

int main() {
    using namespace setup_installer;

    // 1. Installer classification by signature + ignored helper names.
    {
        if (!isIgnoredHelperName(L"unins000.exe") || !isIgnoredHelperName(L"VC_redist.x64.exe") ||
            !isIgnoredHelperName(L"UnityCrashHandler64.exe") || isIgnoredHelperName(L"Hades2.exe")) return 1;

        using namespace std::string_literals;
        const std::string inno = "MZ\x90\x00....Inno Setup Setup Data (6.2.0)"s;
        if (classifyBytes(L"setup.exe", reinterpret_cast<const uint8_t*>(inno.data()), inno.size()) != Kind::inno) return 2;
        if (classifyBytes(L"unins000.exe", reinterpret_cast<const uint8_t*>(inno.data()), inno.size()) != Kind::none) return 3;

        const std::string nsis = "MZ\x90\x00....NullsoftInst...."s;
        if (classifyBytes(L"game_installer.exe", reinterpret_cast<const uint8_t*>(nsis.data()), nsis.size()) != Kind::nsis) return 4;

        const uint8_t msi[] = {0xD0, 0xCF, 0x11, 0xE0, 0xA1, 0xB1, 0x1A, 0xE1};
        if (classifyBytes(L"pack.msi", msi, sizeof(msi)) != Kind::msi) return 5;
    }

    // 2. Command building for Windows and Wine (Z:\...).
    {
        const auto win_cmd = buildCommand(Kind::inno, L"C:\\Downloads\\setup.exe", L"D:\\Games\\Hades II", false, false);
        if (win_cmd.program != L"C:\\Downloads\\setup.exe" || win_cmd.arguments.find(L"/DIR=") == std::wstring::npos) return 10;

        const auto wine_cmd = buildCommand(Kind::nsis, L"/home/u/Downloads/setup.exe", L"/home/u/Games/App", true, true);
        if (wine_cmd.program != L"Z:\\home\\u\\Downloads\\setup.exe" ||
            wine_cmd.arguments.find(L"/S /D=Z:\\home\\u\\Games\\App") == std::wstring::npos) return 11;

        const auto msi_cmd = buildCommand(Kind::msi, L"C:\\dl\\game.msi", L"D:\\Game", true, false);
        if (msi_cmd.program != L"msiexec.exe" || msi_cmd.arguments.find(L"/qn") == std::wstring::npos) return 12;
    }

    // 3. Before/after snapshot diff + candidate ranking ignores crash handlers & uninstallers.
    {
        const auto root = std::filesystem::temp_directory_path() / L"launchme-setup-snap-test";
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
        std::filesystem::create_directories(root / L"Hades II", ec);
        // Existing binary before installer runs.
        { std::ofstream f(root / L"existing.exe", std::ios::binary); f << "MZold"; }
        const auto before = captureSnapshot({root});

        // Installer creates: real game binary + uninstaller + crash handler + vcredist.
        { std::ofstream f(root / L"Hades II" / L"Hades2-Win64-Shipping.exe", std::ios::binary); f << std::string(200000, 'A'); }
        { std::ofstream f(root / L"Hades II" / L"unins000.exe", std::ios::binary); f << std::string(300000, 'B'); }
        { std::ofstream f(root / L"Hades II" / L"CrashReportClient.exe", std::ios::binary); f << std::string(250000, 'C'); }
        { std::ofstream f(root / L"Hades II" / L"vcredist_x64.exe", std::ios::binary); f << std::string(500000, 'D'); }
        { std::ofstream f(root / L"Hades II" / L"config.exe", std::ios::binary); f << std::string(50000, 'E'); }

        const auto candidates = rankNewExecutables(before, {root}, root / L"setup.exe");
        std::filesystem::remove_all(root, ec);
        if (candidates.size() != 2) return 20; // Only Hades2-Win64-Shipping.exe and config.exe survive filtering.
        if (candidates[0].executable.filename() != L"Hades2-Win64-Shipping.exe") return 21;
    }

    // 4. Title inference from parent folder for generic setup.exe.
    {
        const auto t = inferTitleFromInstaller(L"D:\\Downloads\\Hollow Knight Silksong\\setup.exe");
        if (t.find(L"Hollow Knight") == std::wstring::npos) return 30;
    }

    std::cout << "Setup installer tests passed\n";
    return 0;
}
