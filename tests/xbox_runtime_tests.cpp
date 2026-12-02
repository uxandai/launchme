#include "../src/library/xbox_runtime.hpp"
#include "../src/platform/hashing.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>

int main() {
    using namespace xbox_runtime;
    const auto root = std::filesystem::temp_directory_path() / L"launchme-xbox-rt-test";
    std::error_code ec;
    std::filesystem::remove_all(root, ec);

    const auto proton = root / "NexusRuntime";
    const auto wine_pe = proton / "files" / "lib" / "wine" / "x86_64-windows";
    const auto prefix = root / "prefix";
    const auto sys32 = prefix / "pfx" / "drive_c" / "windows" / "system32";
    std::filesystem::create_directories(wine_pe, ec);
    std::filesystem::create_directories(sys32, ec);

    // 1. Missing xgameruntime.dll -> inspect returns nullopt.
    { std::ofstream f(proton / "proton", std::ios::binary); f << "#!/bin/sh\n"; }
    if (inspect(proton).has_value()) return 1;

    // 2. Create xgameruntime.dll + libnghttp2.dll + valid XODUS_NEXUS_PATCH.json with SHA-256.
    { std::ofstream f(wine_pe / "xgameruntime.dll", std::ios::binary); f << "MZ-xgame"; }
    const std::string dll_bytes = "MZ-nexus-nghttp2";
    { std::ofstream f(wine_pe / "libnghttp2.dll", std::ios::binary); f << dll_bytes; }
    const std::string sha = hashing::fileHex(hashing::Algorithm::sha256, wine_pe / "libnghttp2.dll");
    {
        std::ofstream f(proton / patch_file_name, std::ios::binary);
        f << R"({"features":["xodus-tcp-bridge-v1","xuser-offline-identity-v2"],"components":{"libnghttp2.dll":")" << sha << R"("}})";
    }

    const auto info = inspect(proton);
    if (!info || !info->hasServiceBridge() || !info->supportsOffline()) return 2;

    // 3. Existing older DLL in system32 is backed up with .launchme-backup before replacement.
    { std::ofstream f(sys32 / "libnghttp2.dll", std::ios::binary); f << "MZ-old-dll"; }
    const auto prov = provisionPrefix(*info, prefix);
    if (!prov.ok || prov.dll_overrides.size() != 1 || prov.dll_overrides[0] != "libnghttp2=n") return 3;
    if (!std::filesystem::is_regular_file(sys32 / "libnghttp2.dll.launchme-backup", ec)) return 4;
    if (hashing::fileHex(hashing::Algorithm::sha256, sys32 / "libnghttp2.dll") != sha) return 5;

    // 4. Launch env selects plain Proton route without steam.exe.
    const auto env = launchEnv(prov);
    if (env.at("UMU_ID") != "launchme-xbox" || env.at("UMU_USE_STEAM") != "0" ||
        env.at("WINEDLLOVERRIDES") != "libnghttp2=n") return 6;

    // 5. SHA-256 mismatch refuses to copy.
    Info bad = *info;
    bad.component_sha256["libnghttp2.dll"] = std::string(64, '0');
    if (provisionPrefix(bad, prefix).ok) return 7;

    std::filesystem::remove_all(root, ec);
    std::cout << "Xbox Nexus Runtime tests passed\n";
    return 0;
}
