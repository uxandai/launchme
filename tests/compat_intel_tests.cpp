#include "../src/net/compat_intel.hpp"

#include <filesystem>
#include <iostream>

int main() {
    using namespace compat_intel;

    // 1. Heroic known-fixes.json parsing (including bool/number scalar coercion and unsafe path guard).
    {
        const std::string json = R"({
            "epic": {
                "app123": {
                    "title": "Sample Epic",
                    "winetricks": ["vcrun2019", "d3dcompiler_47"],
                    "runInPrefix": ["_CommonRedist/setup.exe", "../escape.exe"],
                    "envVariables": {"USE_FAKE_EPIC_EXE": true, "DXVK_HUD": 1, "PROTON_NO_ESYNC": "1"},
                    "wikiLink": "https://example.test/wiki"
                }
            },
            "gog": {},
            "amazon": {}
        })";
        const auto db = KnownFixesDb::parse(json);
        if (!db) return 1;
        const auto* fix = db->find(GameSource::epic, "app123");
        if (!fix || !fix->hasPrefixFixes()) return 2;
        if (fix->winetricks.size() != 2 || fix->run_in_prefix.size() != 1) return 3; // ../escape.exe rejected!
        if (fix->env_variables.at("USE_FAKE_EPIC_EXE") != "true" || fix->env_variables.at("DXVK_HUD") != "1") return 4;
        if (db->find(GameSource::steam, "app123") != nullptr) return 5;
    }

    // 2. AreWeAntiCheatYet parsing, accent-insensitive title match, and GTA V singleplayer exception.
    {
        const std::string json = R"([
            {"slug":"halo-mcc","name":"Halo: The Master Chief Collection","status":"Running","anticheats":["Easy Anti-Cheat"],"storeIds":{"steam":"976730"}},
            {"slug":"gta-v","name":"Grand Theft Auto V","status":"Denied","anticheats":["BattlEye"],"storeIds":{"steam":"271590","epic":{"namespace":"0584d2013f0149a791e7b9bad0eec102","slug":"gta"}}},
            {"slug":"fortnite","name":"Fortnite","status":"Denied","anticheats":["Easy Anti-Cheat"],"storeIds":{}}
        ])";
        const auto db = AntiCheatDb::parse(json);
        if (!db) return 10;

        const auto halo = db->resolve({0, {}, L"Hálo™: The Master Chief Collection"});
        if (!halo || halo->status != AntiCheatStatus::running || halo->blocksLinuxPlay()) return 11;

        const auto gtav = db->resolve({271590, {}, L"Grand Theft Auto V"});
        if (!gtav || gtav->online_only != L"GTA Online" || gtav->blocksLinuxPlay()) return 12;

        const auto fn = db->resolve({0, {}, L"Fortnite"});
        if (!fn || !fn->blocksLinuxPlay()) return 13;
        if (statusBadgeLabel(*fn).find(L"Easy Anti-Cheat") == std::wstring::npos) return 14;
    }

    std::cout << "Compat intel (Heroic known-fixes + AreWeAntiCheatYet) tests passed\n";
    return 0;
}
