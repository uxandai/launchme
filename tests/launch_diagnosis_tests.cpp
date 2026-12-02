#include "../src/library/game_log.hpp"
#include "../src/library/launch_diagnosis.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>

int main() {
    using namespace launch_diagnosis;

    // 1. Log redaction: home paths, usernames, bearer tokens, API keys.
    {
        const std::string raw = "Launching C:\\Users\\pogor\\Games\\App.exe with Authorization: Bearer secret-tok-123 and ?api_key=XYZ999&x=1 /home/alice/games";
        const std::string clean = game_log::redact(raw, "C:\\Users\\pogor", "alice");
        if (clean.find("pogor") != std::string::npos) return 1;
        if (clean.find("alice") != std::string::npos) return 2;
        if (clean.find("secret-tok-123") != std::string::npos) return 3;
        if (clean.find("XYZ999") != std::string::npos) return 4;
        if (clean.find("<HOME>") == std::string::npos || clean.find("<REDACTED>") == std::string::npos) return 5;
    }

    // 2. readTail handles UTF-8 boundary cleanly.
    {
        const auto tmp = std::filesystem::temp_directory_path() / L"launchme-log-tail-test.log";
        {
            std::ofstream out(tmp, std::ios::binary);
            out << "prefix-ąęół-tail";
        }
        const auto tail = game_log::readTail(tmp, 8);
        std::error_code ec;
        std::filesystem::remove(tmp, ec);
        if (tail.find("tail") == std::string::npos) return 6;
    }

    // 3. Diagnosis rules.
    {
        Context c; c.executable_missing = true;
        const auto r = diagnose(c);
        if (!r.matched || r.fix != FixKind::verify_files) return 10;
    }
    {
        Context c; c.missing_bios = L"scph5501.bin";
        const auto r = diagnose(c);
        if (!r.matched || r.fix != FixKind::open_bios || r.explanation.find(L"scph5501.bin") == std::wstring::npos) return 11;
    }
    {
        Context c; c.anticheat_blocked = true; c.anticheat_name = L"BattlEye";
        const auto r = diagnose(c);
        if (!r.matched || r.explanation.find(L"BattlEye") == std::wstring::npos) return 12;
    }
    {
        Context c; c.linux_proton = true; c.log_tail = "err:module:import_dll Library VCRUNTIME140.dll not found";
        const auto r = diagnose(c);
        if (!r.matched || r.fix != FixKind::install_vcredist) return 13;
    }
    {
        Context c; c.log_tail = "DXVK: No adapters found / Failed to create Vulkan instance";
        const auto r = diagnose(c);
        if (!r.matched || r.fix != FixKind::open_compat) return 14;
    }
    {
        Context c; c.log_tail = "bwrap: setting up uid map: Permission denied";
        const auto r = diagnose(c);
        if (!r.matched || r.fix != FixKind::open_compat) return 15;
    }
    {
        Context c; c.exit_code = -1073741819; c.runtime_seconds = 1.5;
        const auto r = diagnose(c);
        if (!r.matched || r.fix != FixKind::open_log) return 16;
    }
    {
        Context c; c.exit_code = 0; c.runtime_seconds = 120.0;
        if (diagnose(c).matched) return 17;
    }

    std::cout << "Launch diagnosis and log redaction tests passed\n";
    return 0;
}
