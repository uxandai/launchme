#include "recommended_mods.hpp"
#include "../platform/file_io.hpp"
#include "../platform/unicode_text.hpp"

namespace game_mods {
namespace {
constexpr Recommendation catalog[]{
#include "recommended_mods.inc"
};
static_assert([] {
    for (const auto& item : catalog) {
        if (item.title.empty() || item.label.empty() || !item.url.starts_with(L"https://") ||
            (item.steam && !item.serial.empty())) return false;
        // An archive may carry the update's ID. game_serials returns the base ID for all revisions.
        if (item.category == Category::switch_pack && (item.serial.size() != 16 || !item.serial.ends_with(L"000"))) return false;
        if (item.category == Category::dolphin && item.serial.size() != 6) return false;
    }
    return true;
}(), "Invalid mod recommendation");

// UnhobbleX v0.0.1 Games.cs: only these builds ship their own supported runtime.
struct Build { uint32_t app; const wchar_t* exe; size_t size; uint32_t crc; };
constexpr Build builds[]{
    {49520, L"Borderlands2.exe", 4318208, 0x986310dd},
    {43160, L"MetroLL.exe", 3421504, 0x31808860},
    {200260, L"BatmanAC.exe", 3569000, 0x0048b81f},
};
} // namespace

std::vector<const Recommendation*> recommend(const Target& target, std::wstring_view serial) {
    std::vector<const Recommendation*> result;
    for (const auto& item : catalog) {
        if (target.kind == TargetKind::emulator) {
            if (!serial.empty() && item.serial == serial) result.push_back(&item);
        } else if (item.serial.empty() && (target.steam_appid ? item.steam == target.steam_appid :
                   unicode_text::equalIgnoreCase(item.title, target.title))) result.push_back(&item);
    }
    return result;
}

bool localPhysX(const Target& target) {
    if (target.kind == TargetKind::game)
        for (const auto& build : builds) if (build.app == target.steam_appid) return true;
    return false;
}

bool compatiblePhysX(const Target& target) {
    if (!localPhysX(target)) return false;
    for (const auto& build : builds) {
        if (target.steam_appid != build.app) continue;
        const auto& folder = target.folder;
        if (!file_io::isFile(folder / build.exe) || !file_io::isFile(folder / L"PhysXLoader.dll") ||
            (build.app == 43160 && !file_io::isFile(folder / L"cudart32_41_22.dll"))) return false;
        const auto core = file_io::readText(folder / L"PhysXCore.dll", build.size + 1);
        if (core.size() != build.size) return false;
        uint32_t crc = 0xffffffffu;
        for (unsigned char c : core) {
            crc ^= c;
            for (int i = 0; i < 8; ++i) crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0u);
        }
        return ~crc == build.crc;
    }
    return false;
}
} // namespace game_mods
