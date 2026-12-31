#include "../src/library/save_resume.hpp"
#include "../src/library/save_resume_decoders.hpp"
#include "../src/library/save_resume_synopsis.hpp"
#include "../src/i18n/i18n.hpp"
#include "../src/platform/zip_archive.hpp"

#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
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

void pushU32(std::string& out, uint32_t v) {
    out.push_back(static_cast<char>(v & 0xFFu));
    out.push_back(static_cast<char>((v >> 8u) & 0xFFu));
    out.push_back(static_cast<char>((v >> 16u) & 0xFFu));
    out.push_back(static_cast<char>((v >> 24u) & 0xFFu));
}

void pushU64(std::string& out, uint64_t v) {
    pushU32(out, static_cast<uint32_t>(v & 0xFFFFFFFFu));
    pushU32(out, static_cast<uint32_t>(v >> 32u));
}

void pushFString(std::string& out, std::string_view s) {
    pushU32(out, static_cast<uint32_t>(s.size() + 1));
    out.append(s);
    out.push_back('\0');
}
} // namespace

#include "../src/platform/text_encoding.hpp"

int main(int argc, char** argv) {
    i18n::setLanguage(i18n::Language::pl);
    if (argc > 1 && std::string_view(argv[1]) == "--probe-local") {
        int found = 0;
        for (const auto& g : save_resume::catalog()) {
            const auto res = save_resume::readForGame(g.id);
            if (!res) {
                std::cout << "[MISS] " << g.id << " (" << text_encoding::utf8(g.name) << ")\n";
                continue;
            }
            ++found;
            std::cout << "[OK]   " << g.id << " | title=\"" << text_encoding::utf8(res->title) << "\"";
            if (!res->detail.empty()) std::cout << " | detail=\"" << text_encoding::utf8(res->detail) << "\"";
            if (!res->stats.empty()) {
                std::cout << " | stats=[";
                for (size_t i = 0; i < res->stats.size(); ++i) {
                    if (i) std::cout << " • ";
                    std::cout << text_encoding::utf8(res->stats[i]);
                }
                std::cout << "]";
            }
            if (!res->facts.empty()) std::cout << " | facts=" << res->facts.size();
            std::cout << "\n";
        }
        std::cout << "Probed " << save_resume::catalog().size() << " games, found " << found << " local saves.\n";
        return 0;
    }

    // 1. Validate entire JSON catalog loaded from res/save_resume/games/*.json (16+ games, unique IDs & AppIDs).
    const auto games = save_resume::catalog();
    if (games.size() < 16) return 1;
    std::set<std::string> seen_ids;
    std::set<uint32_t> seen_app_ids;
    const std::set<std::string> valid_formats = {
        "json", "es3", "gzip_json", "zip_json", "xml",
        "deflate_lua", "gvas", "bnd4_elden_ring", "hades2_sgb1", "team_cherry",
        "deaths_door_bf", "spiritfarer_odin", "yacht_club_yc"
    };
    for (const auto& g : games) {
        if (g.id.empty() || g.name.empty() || !seen_ids.insert(g.id).second) return 2;
        if (!valid_formats.contains(g.format)) return 3;
        for (uint32_t app_id : g.steam_app_ids) {
            if (!app_id || !seen_app_ids.insert(app_id).second) return 4;
        }
    }

    // Matching by Steam AppID and by title alias.
    Game hk; hk.app_id = 367520; hk.name = L"Hollow Knight";
    Game ss; ss.app_id = 0; ss.name = L"Hollow Knight: Silksong";
    Game eb; eb.app_id = 2057760; eb.name = L"Esoteric Ebb";
    Game de; de.app_id = 0; de.name = L"Disco Elysium - The Final Cut";
    Game other; other.app_id = 620; other.name = L"Portal 2";
    if (!save_resume::match(hk) || save_resume::match(hk)->id != "hollow_knight") return 5;
    if (!save_resume::match(ss) || save_resume::match(ss)->id != "silksong") return 6;
    if (!save_resume::match(eb) || save_resume::match(eb)->id != "esoteric_ebb") return 7;
    if (!save_resume::match(de) || save_resume::match(de)->id != "disco_elysium") return 8;
    if (save_resume::match(other) != nullptr) return 9;

    // 2. Team Cherry AES-256-ECB + .NET wrapper round-trip.
    const std::string sample = R"({"playerData":{"geo":42}})";
    const std::string enc = save_resume::encryptTeamCherrySave(sample);
    const auto dec = save_resume::decryptTeamCherrySave(enc);
    if (!dec || *dec != sample) return 10;
    if (save_resume::decryptTeamCherrySave("not-a-valid-save").has_value()) return 11;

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
    if (!hk_res) return 12;
    if (hk_res->title != L"Greenpath") return 13;
    if (hk_res->detail.find(L"527 Geo") == std::wstring::npos) return 14;
    if (!hasStat(*hk_res, L"42%") || !hasStat(*hk_res, L"1 250 Geo") || !hasStat(*hk_res, L"6") || !hasStat(*hk_res, L"3h 08m")) return 15;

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

    // 5. Esoteric Ebb Easy Save 3 reader.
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

    // 6. Disco Elysium (zip_json: active/completed tasks, Kim in party, clock, level, real).
    const fs::path de_root = tmp.path / "de";
    fs::create_directories(de_root);
    {
        zip_archive::Writer zw;
        if (!zw.open(de_root / "AutoSave, Whirling-in-Rags, Dzien 1.ntwtf.zip")) return 40;
        zw.add("save.1st.ntwtf.json", R"({"areaId":"Whirling-int-f1","partyState":{"isKimInParty":true}})");
        zw.add("save.2nd.ntwtf.json", R"({
            "playerCharacter":{"Level":3,"Money":1450,"XpAmount":90},
            "sunshineClockTimeHolder":{"time":{"dayCounter":1,"dayMinutes":534}},
            "aquiredJournalTasks":{
                "TaskAquisitions":{
                    "TASK.find_your_other_shoe":{"dayCounter":1,"dayMinutes":500,"seconds":10},
                    "TASK.inspect_the_dead_body":{"dayCounter":1,"dayMinutes":532,"seconds":8}
                },
                "TaskResolutions":{
                    "TASK.find_your_other_shoe":{"dayCounter":1,"dayMinutes":515,"seconds":0},
                    "TASK.inspect_the_dead_body":null
                }
            }
        })");
        if (!zw.finish()) return 41;
    }
    const auto de_res = save_resume::readForGame("disco_elysium", {de_root});
    if (!de_res) return 42;
    if (de_res->title != L"Whirling-in-Rags") return 43;
    if (de_res->detail.find(L"Inspect The Dead Body") == std::wstring::npos) return 44;
    if (!hasStat(*de_res, L"Dzień 1 · 08:54") || !hasStat(*de_res, L"Poz. 3") || !hasStat(*de_res, L"14.50") || !hasStat(*de_res, L"Kim")) return 45;
    if (de_res->facts.size() < 2) return 46;

    // 7. Kingdom Come: Deliverance II (binary-prefixed XML .whs).
    const fs::path kcd_root = tmp.path / "kcd2";
    const std::string whs_prefix("\xFF\xFF\xFF\xFF\x03\x02\x00\x00", 8);
    const std::string whs_xml = R"(<C_SaveGameDescription LevelName="trosecko" UIDescription="0|2|@qname_prepadeni_KsSs|@jmena_obj_zacatek_questu_JJyn|ui_countryside|1777967599|05/05/2026 09:53|0.056760|" GameMode="normal" />)";
    writeBytes(kcd_root / "playline0" / "permanent002.whs", whs_prefix + whs_xml + "BINARY_TAIL");
    const auto kcd_res = save_resume::readForGame("kingdom_come_deliverance_2", {kcd_root});
    if (!kcd_res) return 50;
    if (kcd_res->title != L"Trosky Region") return 51;
    if (kcd_res->detail.find(L"Ambush") == std::wstring::npos) return 52;
    if (!hasStat(*kcd_res, L"1h 21m")) return 53;

    // 8. Celeste (plain XML with 100ns ticks).
    const fs::path cel_root = tmp.path / "celeste";
    writeBytes(cel_root / "0.celeste", R"(<?xml version="1.0"?><SaveData><Name>Madeline</Name><Time>3971030000</Time><TotalDeaths>36</TotalDeaths><TotalStrawberries>7</TotalStrawberries><LastArea ID="1" /></SaveData>)");
    const auto cel_res = save_resume::readForGame("celeste", {cel_root});
    if (!cel_res) return 60;
    if (cel_res->title != L"Chapter 1: Forsaken City") return 61;
    if (!hasStat(*cel_res, L"7") || !hasStat(*cel_res, L"36") || !hasStat(*cel_res, L"6m")) return 62;

    // 9. Balatro (raw deflate + Lua table).
    const fs::path bal_root = tmp.path / "balatro";
    const std::string lua = R"(return {["BLIND"]={["name"]="Big Blind"},["BACK"]={["name"]="Red Deck"},["GAME"]={["round"]=2,["dollars"]=14,["win_ante"]=8,["round_resets"]={["ante"]=3}},["cardAreas"]={["jokers"]={["config"]={["card_count"]=4}}}})";
    writeBytes(bal_root / "1" / "save.jkr", save_resume::decoders::deflateRaw(lua));
    const auto bal_res = save_resume::readForGame("balatro", {bal_root});
    if (!bal_res) return 70;
    if (bal_res->title != L"Big Blind" || bal_res->detail != L"Red Deck") return 71;
    if (!hasStat(*bal_res, L"Ante 3/8") || !hasStat(*bal_res, L"$14") || !hasStat(*bal_res, L"4 Jokers")) return 72;

    // 10. Dungeonbound (gzip_json).
    const fs::path db_root = tmp.path / "dungeonbound";
    writeBytes(db_root / "save.json.gz", save_resume::decoders::compressGzip(
        R"({"campaign_character_id":"templar_knight","character_currency":{"templar_knight":432},"character_deepest_floor":{"templar_knight":7}})"));
    const auto db_res = save_resume::readForGame("dungeonbound", {db_root});
    if (!db_res) return 80;
    if (db_res->title != L"Templar Knight") return 81;
    if (!hasStat(*db_res, L"432") || !hasStat(*db_res, L"7")) return 82;

    // 11. Unreal GVAS (Hela + Silent Hill 2 VASb).
    const fs::path hela_root = tmp.path / "hela";
    std::string gvas = "GVAS";
    gvas.append(28, '\0');
    pushFString(gvas, "SpawnPoint");
    pushFString(gvas, "NameProperty");
    pushU64(gvas, 24);
    gvas.push_back('\0');
    pushFString(gvas, "IntroArea2_MachineRoom");
    pushFString(gvas, "TrackedQuest");
    pushFString(gvas, "StructProperty");
    pushU64(gvas, 40);
    pushFString(gvas, "GameplayTag");
    pushFString(gvas, "TagName");
    pushFString(gvas, "NameProperty");
    pushU64(gvas, 24);
    gvas.push_back('\0');
    pushFString(gvas, "Quests.FamiliarizeTwo");
    writeBytes(hela_root / "SaveGame1.sav", gvas);
    const auto hela_res = save_resume::readForGame("hela", {hela_root});
    if (!hela_res) return 90;
    if (hela_res->title != L"Familiarize Two") return 91;
    if (hela_res->detail.find(L"Machine Room") == std::wstring::npos) return 92;

    const fs::path sh2_root = tmp.path / "sh2";
    std::string vasb = "VASb";
    vasb.append(16, '\0');
    vasb.append("SavePoint");
    vasb.append(12, '\0');
    pushFString(vasb, "EastCity_MartinsStreet_M");
    writeBytes(sh2_root / "SaveGameData_5.sav", vasb);
    const auto sh2_res = save_resume::readForGame("silent_hill_2", {sh2_root});
    if (!sh2_res || sh2_res->title != L"East South Vale — Martin Street") return 93;

    // 12. Hades II (SGB1 header).
    const fs::path h2_root = tmp.path / "hades2";
    std::string sgb = "SGB1";
    sgb.append(24, '\0');
    sgb.append("Location_Home");
    sgb.append(8, '\0');
    sgb.append("WeaponAxe");
    sgb.append(8, '\0');
    sgb.append("DevSaveName=Run 11, Dead, Hub_Main (TentRevive)");
    sgb.append(16, '\0');
    writeBytes(h2_root / "Profile1.sav", sgb);
    const auto h2_res = save_resume::readForGame("hades_2", {h2_root});
    if (!h2_res || h2_res->title != L"The Crossroads" || h2_res->detail != L"Moonstone Axe" || !hasStat(*h2_res, L"11")) return 94;

    // 13. Elden Ring (BND4 .sl2).
    const fs::path er_root = tmp.path / "elden_ring";
    std::string sl2(0x4000 + 0x2000, '\0');
    std::memcpy(sl2.data(), "BND4", 4);
    const uint32_t entry_count = 12;
    std::memcpy(sl2.data() + 12, &entry_count, 4);
    const uint64_t slot10_size = 0x4000;
    const uint32_t slot10_off = 0x2000;
    std::memcpy(sl2.data() + 64 + 10 * 32 + 8, &slot10_size, 8);
    std::memcpy(sl2.data() + 64 + 10 * 32 + 16, &slot10_off, 4);
    sl2[slot10_off + 0x1964] = 1; // Slot 0 active.
    const std::u16string cname = u"Zmateo";
    std::memcpy(sl2.data() + slot10_off + 0x196E, cname.data(), cname.size() * 2);
    const uint32_t lvl = 42, secs = 7500;
    std::memcpy(sl2.data() + slot10_off + 0x196E + 0x22, &lvl, 4);
    std::memcpy(sl2.data() + slot10_off + 0x196E + 0x26, &secs, 4);
    writeBytes(er_root / "ER0000.sl2", sl2);
    const auto er_res = save_resume::readForGame("elden_ring", {er_root});
    if (!er_res || er_res->title != L"Zmateo" || !hasStat(*er_res, L"Poz. 42") || !hasStat(*er_res, L"2h 05m")) return 95;

    // 14. User override JSON directory adds a custom game dynamically without recompiling.
    const fs::path user_dir = tmp.path / "user_catalog";
    writeBytes(user_dir / "custom_rpg.json", R"({
        "schema": 1, "id": "custom_rpg", "name": "My Custom RPG", "steam_app_ids": [999999],
        "format": "json", "glob": "save.json",
        "title": [{"path": "quest"}],
        "stats": [{"path": "gold", "suffix": " G"}]
    })");
    save_resume::setUserCatalogDirectory(user_dir);
    Game custom_g; custom_g.app_id = 999999; custom_g.name = L"My Custom RPG";
    if (!save_resume::match(custom_g) || save_resume::match(custom_g)->id != "custom_rpg") return 96;
    const fs::path custom_root = tmp.path / "custom_save";
    writeBytes(custom_root / "save.json", R"({"quest":"Dragon Keep","gold":500})");
    const auto custom_res = save_resume::readForGame("custom_rpg", {custom_root});
    if (!custom_res || custom_res->title != L"Dragon Keep" || !hasStat(*custom_res, L"500 G")) return 97;
    // Restore default catalog cleanly.
    save_resume::loadCatalog({}, {});

    // 15. AI synopsis prompt builder, reply cleaner, and persistent cache round-trip.
    const auto prompt = save_resume::synopsis::buildPrompt(L"Disco Elysium", *de_res, i18n::Language::pl);
    if (prompt.system.find(L"Polish") == std::wstring::npos || prompt.user.find(L"Whirling-in-Rags") == std::wstring::npos) return 98;
    const auto cleaned = save_resume::synopsis::cleanReply(L"  \"**Obudziłeś się** w Whirling-in-Rags.\nTeraz sprawdź ciało wisielca.\"  ");
    if (cleaned != L"Obudziłeś się w Whirling-in-Rags. Teraz sprawdź ciało wisielca.") return 99;
    save_resume::synopsis::Cache cache;
    const auto key = save_resume::synopsis::keyFor(*de_res, i18n::Language::pl);
    cache.put(key, cleaned, 1777967599);
    const fs::path cache_file = tmp.path / "save_resume_cache.json";
    if (!cache.save(cache_file)) return 100;
    save_resume::synopsis::Cache reloaded;
    if (!reloaded.load(cache_file)) return 101;
    const auto hit = reloaded.find(key);
    if (!hit || *hit != cleaned) return 102;

    // 16. Malformed/empty files return nullopt cleanly.
    const fs::path bad_root = tmp.path / "bad";
    writeBytes(bad_root / "user1.dat", "corrupt garbage");
    if (save_resume::readForGame("hollow_knight", {bad_root}).has_value()) return 103;

    std::cout << "save_resume_tests passed (" << save_resume::catalog().size() << " games in catalog)\n";
    return 0;
}
