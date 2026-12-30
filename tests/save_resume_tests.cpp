#include "../src/library/save_resume.hpp"
#include "../src/i18n/i18n.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace fs = std::filesystem;

namespace {
struct TempDir {
    fs::path path;
    TempDir() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = fs::temp_directory_path() / ("launchme_save_resume_" + std::to_string(stamp));
        fs::create_directories(path);
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

void writeBytes(const fs::path& p, std::string_view data) {
    fs::create_directories(p.parent_path());
    std::ofstream out(p, std::ios::binary);
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
}

bool hasStat(const save_resume::Entry& e, std::wstring_view needle) {
    for (const auto& s : e.stats) if (s.find(needle) != std::wstring::npos) return true;
    return false;
}
} // namespace

int main() {
    i18n::setLanguage(i18n::Language::pl);

    // 1. Catalog and matching (by AppID and by title).
    if (save_resume::catalog().size() != 3) return 1;
    Game hk; hk.app_id = 367520; hk.name = L"Hollow Knight";
    Game ss; ss.app_id = 0; ss.name = L"Hollow Knight: Silksong";
    Game eb; eb.app_id = 2057760; eb.name = L"Esoteric Ebb";
    Game other; other.app_id = 620; other.name = L"Portal 2";
    if (!save_resume::match(hk) || std::string_view(save_resume::match(hk)->id) != "hollow_knight") return 2;
    if (!save_resume::match(ss) || std::string_view(save_resume::match(ss)->id) != "silksong") return 3;
    if (!save_resume::match(eb) || std::string_view(save_resume::match(eb)->id) != "esoteric_ebb") return 4;
    if (save_resume::match(other) != nullptr) return 5;

    // 2. Team Cherry AES-256-ECB + .NET wrapper round-trip.
    const std::string sample = R"({"playerData":{"geo":42}})";
    const std::string enc = save_resume::encryptTeamCherrySave(sample);
    const auto dec = save_resume::decryptTeamCherrySave(enc);
    if (!dec || *dec != sample) return 6;
    if (save_resume::decryptTeamCherrySave("not-a-valid-save").has_value()) return 7;

    TempDir tmp;

    // 3. Hollow Knight save reader (including waiting Shade).
    const fs::path hk_root = tmp.path / "hk";
    const std::string hk_json = R"({
        "playerData": {
            "mapZone": 6,
            "respawnScene": "Fungus1_31",
            "completionPercent": 42.0,
            "geo": 1250,
            "maxHealthBase": 6,
            "nailSmithUpgrades": 2,
            "playTime": 11300.5,
            "soulLimited": true,
            "shadeScene": "Fungus1_10",
            "shadeMapZone": 6,
            "geoPool": 527
        }
    })";
    writeBytes(hk_root / "user1.dat", save_resume::encryptTeamCherrySave(hk_json));
    const auto hk_res = save_resume::readForGame("hollow_knight", {hk_root});
    if (!hk_res) return 10;
    if (hk_res->title != L"Greenpath") return 11;
    if (hk_res->detail.find(L"527 Geo") == std::wstring::npos) return 12;
    if (!hasStat(*hk_res, L"42%") || !hasStat(*hk_res, L"1 250 Geo") || !hasStat(*hk_res, L"6") || !hasStat(*hk_res, L"3h 08m")) return 13;

    // 4. Silksong save reader (inside numeric Steam account folder + active quest).
    const fs::path ss_root = tmp.path / "ss";
    const std::string ss_json = R"({
        "playerData": {
            "currentArea": "WILDS",
            "respawnScene": "Bellshrine_05",
            "act3MapUpdated": true,
            "geo": 340,
            "ShellShards": 85,
            "maxHealthBase": 10,
            "silkMax": 18,
            "nailUpgrades": 4,
            "playTime": 7500.0,
            "QuestCompletionData": {
                "savedData": [
                    {"Name": "Old_Done_Quest", "Data": {"IsAccepted": true, "IsCompleted": true}},
                    {"Name": "Black_Thread_Flower", "Data": {"IsAccepted": true, "IsCompleted": false}}
                ]
            }
        }
    })";
    writeBytes(ss_root / "231377834" / "user1.dat", save_resume::encryptTeamCherrySave(ss_json));
    writeBytes(ss_root / "231377834" / "shared.dat", "ignored");
    const auto ss_res = save_resume::readForGame("silksong", {ss_root});
    if (!ss_res) return 20;
    if (ss_res->title != L"Far Fields") return 21;
    if (ss_res->detail.find(L"Black Thread Flower") == std::wstring::npos || ss_res->detail.find(L"Akt III") == std::wstring::npos) return 22;
    if (!hasStat(*ss_res, L"340 Rosaries") || !hasStat(*ss_res, L"10") || !hasStat(*ss_res, L"+4") || !hasStat(*ss_res, L"2h 05m")) return 23;

    // 5. Esoteric Ebb Easy Save 3 reader (including \' escape tolerance and Crowns currency).
    const fs::path eb_root = tmp.path / "eb";
    const std::string eb_json = R"({
        "ActiveScene": {"__type": "string", "value": "Tolstad"},
        "Day": {"__type": "int", "value": 1},
        "Hours": {"__type": "int", "value": 9},
        "Minutes": {"__type": "int", "value": 5},
        "LVL": {"__type": "int", "value": 2},
        "EXP": {"__type": "int", "value": 140},
        "PCHP": {"__type": "int", "value": 10},
        "PCMAXHP": {"__type": "int", "value": 11},
        "PCItems": {"__type": "List", "value": [
            {"itemName": "Coinlord\'s Note", "Amount": 1},
            {"itemName": "Crowns", "Amount": 24}
        ]}
    })";
    writeBytes(eb_root / "SaveFiles" / "SETTINGS.es3", R"({"Twitch":{"__type":"bool","value":false}})");
    writeBytes(eb_root / "SaveFiles" / "AUTOSAVE - DAY 1.es3", eb_json);
    const auto eb_res = save_resume::readForGame("esoteric_ebb", {eb_root});
    if (!eb_res) return 30;
    if (eb_res->title != L"Tolstad") return 31;
    if (eb_res->detail != L"Dzień 1 · 09:05") return 32;
    if (!hasStat(*eb_res, L"Poz. 2") || !hasStat(*eb_res, L"24") || !hasStat(*eb_res, L"HP 10/11") || !hasStat(*eb_res, L"XP 140")) return 33;

    // 6. Malformed/empty files return nullopt cleanly.
    const fs::path bad_root = tmp.path / "bad";
    writeBytes(bad_root / "user1.dat", "corrupt garbage");
    if (save_resume::readForGame("hollow_knight", {bad_root}).has_value()) return 40;

    std::cout << "save_resume_tests passed\n";
    return 0;
}
