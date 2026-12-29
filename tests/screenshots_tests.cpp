#include "../src/library/screenshots.hpp"
#include "../src/library/steam_accounts.hpp"
#include "../src/platform/steam_screenshot_add.hpp"
#include "../src/platform/user_config.hpp"
#include "../src/store/steam_screenshots.hpp"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <string>
#include <vector>

namespace {

bool writeBytes(const std::filesystem::path& file, const std::vector<uint8_t>& data) {
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    return out.good();
}

bool writeText(const std::filesystem::path& file, const std::string& text) {
    std::vector<uint8_t> bytes(text.begin(), text.end());
    return writeBytes(file, bytes);
}

// Minimal valid 1x1 PNG bytes for filesystem tests.
std::vector<uint8_t> samplePng() {
    return {
        0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00, 0x00, 0x0D, 'I', 'H', 'D', 'R',
        0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x08, 0x06, 0x00, 0x00, 0x00, 0x1F, 0x15, 0xC4,
        0x89, 0x00, 0x00, 0x00, 0x0D, 'I', 'D', 'A', 'T', 0x78, 0x9C, 0x63, 0xF8, 0xCF, 0xC0, 0xF0, 0x1F,
        0x00, 0x05, 0x00, 0x01, 0xFF, 0x89, 0x99, 0x3D, 0x1D, 0x00, 0x00, 0x00, 0x00, 'I', 'E', 'N', 'D',
        0xAE, 0x42, 0x60, 0x82
    };
}

} // namespace

// The Steam store's lists: what is an answer, and what must not be kept as one.
bool storeLists() {
    using namespace steam_screenshots;
    const auto shots = parse(R"({"570":{"success":true,"data":{"screenshots":[{"id":0,"path_thumbnail":"https://a.example/1.600x338.jpg","path_full":"https://a.example/1.jpg"},
        {"id":1,"path_thumbnail":"http://a.example/2.jpg","path_full":"https://a.example/2.jpg"},{"id":2,"path_thumbnail":"https://a.example/3.jpg","path_full":"https://a.example/3f.jpg"}]}}})", 570, 10);
    if (!shots || shots->size() != 2 || (*shots)[0].thumbnail != L"https://a.example/1.600x338.jpg" || (*shots)[1].full != L"https://a.example/3f.jpg") return false;
    if (const auto none = parse(R"({"570":{"success":true,"data":[]}})", 570, 10); !none || !none->empty()) return false;
    for (const auto* refusal : {"", "null", "[]", "<html>busy</html>", R"({"570":{"success":false}})", R"({"440":{"success":true,"data":[]}})", R"({"response":{}})",
                                R"({"response":{"store_items":[{"appid":570,"success":2}]}})"})
        if (parse(refusal, 570, 10)) return false;
    const auto browse = parse(R"({"response":{"store_items":[{"appid":570,"success":1,"screenshots":{"all_ages_screenshots":[
        {"filename":"steam/apps/570/ss_ab.jpg?t=17","ordinal":1},{"filename":"../ss_x.jpg"},{"filename":"https://b.example/ss.jpg"},{"filename":"steam/apps/570/ss_cd.jpg"}]}}]}})", 570, 10);
    if (!browse || browse->size() != 2 || (*browse)[0].thumbnail != L"https://shared.akamai.steamstatic.com/store_item_assets/steam/apps/570/ss_ab.600x338.jpg?t=17" ||
        (*browse)[1].full != L"https://shared.akamai.steamstatic.com/store_item_assets/steam/apps/570/ss_cd.1920x1080.jpg") return false;
    return parse(R"({"response":{"store_items":[{"appid":570,"success":1,"screenshots":{"all_ages_screenshots":[{"filename":"a.jpg"},{"filename":"b.jpg"}]}}]}})", 570, 1)->size() == 1;
}

int main() {
    if (!storeLists()) { std::cerr << "store lists\n"; return 90; }
    const auto stamp = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    const auto root = std::filesystem::temp_directory_path() / ("launchme-screenshots-test-" + stamp);
    struct Cleanup {
        std::filesystem::path path;
        ~Cleanup() { std::error_code ec; std::filesystem::remove_all(path, ec); }
    } cleanup{root};

    // 1. VDF parser: timestamps + shortcut names.
    const std::string vdf = R"(
"screenshots"
{
    "shortcutnames"
    {
        "1234567890"    "Hollow Knight"
    }
    "620"
    {
        "0"
        {
            "filename"  "620/screenshots/20250101120000_1.jpg"
            "thumbnail" "620/screenshots/thumbnails/20250101120000_1.jpg"
            "creation"  "1735732800"
        }
    }
    "1234567890"
    {
        "0"
        {
            "filename"  "1234567890/screenshots/20250202153000_1.jpg"
            "creation"  "1738510200"
        }
    }
}
)";
    const auto parsed = screenshots::parseSteamScreenshotsVdf(vdf);
    if (parsed.records.size() != 2) { std::cerr << "checkpoint 1\n"; return 1; }
    if (parsed.shortcut_names.at("1234567890") != L"Hollow Knight") { std::cerr << "checkpoint 2\n"; return 2; }
    const auto rec = parsed.records.find("620/20250101120000_1.jpg");
    if (rec == parsed.records.end() || rec->second.creation != 1735732800ULL) { std::cerr << "checkpoint 3\n"; return 3; }

    // 2. Steam directory scan with thumbnails and library matching.
    const uint64_t steam_id = steam_accounts::steam_id_offset + 424242ULL;
    const auto steam_root = root / "Steam";
    const auto base_760 = steam_root / "userdata" / "424242" / "760";
    if (!writeText(base_760 / "screenshots.vdf", vdf)) return 4;
    if (!writeBytes(base_760 / "remote" / "620" / "screenshots" / "20250101120000_1.jpg", samplePng())) return 5;
    if (!writeBytes(base_760 / "remote" / "620" / "screenshots" / "thumbnails" / "20250101120000_1.jpg", samplePng())) return 6;
    if (!writeBytes(base_760 / "remote" / "1234567890" / "screenshots" / "20250202153000_1.jpg", samplePng())) return 7;

    std::vector<screenshots::GameInfo> catalog = {
        {"steam:620", 620, 0, L"Portal 2", GameSource::steam},
        {"gog:1207658924", 0, 0, L"The Witcher 3: Wild Hunt", GameSource::gog},
    };
    const auto steam_entries = screenshots::scanSteam(steam_root, steam_id, catalog);
    if (steam_entries.size() != 2) { std::cerr << "checkpoint 8\n"; return 8; }
    bool found_portal = false, found_hk = false;
    for (const auto& e : steam_entries) {
        if (e.app_id == 620) {
            found_portal = (e.game_name == L"Portal 2" && e.game_key == "steam:620" && !e.thumbnail.empty() && e.captured_at == 1735732800ULL);
        } else if (e.game_name == L"Hollow Knight") {
            found_hk = (e.captured_at == 1738510200ULL);
        }
    }
    if (!found_portal || !found_hk) { std::cerr << "checkpoint 9\n"; return 9; }

    // 3. Save captured bytes into custom folder + index persistence + scanAll newest-first order.
    const auto own_folder = root / "MyShots";
    const auto saved = screenshots::saveCapturedBytes(own_folder, catalog[1], samplePng(), L".png", 1920, 1080, 1750000000ULL);
    if (!saved) { std::cerr << "checkpoint 10\n"; return 10; }
    if (saved->game_name != L"The Witcher 3: Wild Hunt" || saved->width != 1920 || saved->height != 1080) { std::cerr << "checkpoint 11\n"; return 11; }
    if (!std::filesystem::exists(saved->path)) { std::cerr << "checkpoint 12\n"; return 12; }

    // A clip recorded elsewhere moves beside the screenshots, is found as one, and is told from the pictures.
    {
        const auto recorded = root / "last30.mp4";
        std::ofstream(recorded, std::ios::binary) << "clip";
        const auto clips = root / "Clips";
        const auto clip = screenshots::adoptClip(clips, catalog[1], recorded, 1750000000ULL);
        if (!clip || !clip->video || std::filesystem::exists(recorded) || clip->path.extension() != ".mp4" || clip->file_size != 4) { std::cerr << "checkpoint 40\n"; return 40; }
        const auto found = screenshots::scanOwnFolder(clips, catalog);
        if (found.size() != 1 || !found[0].video || found[0].game_key != catalog[1].key || found[0].captured_at != 1750000000ULL) { std::cerr << "checkpoint 41\n"; return 41; }
        if (screenshots::adoptClip(clips, catalog[1], root / "none.mp4", 1750000000ULL) || screenshots::adoptClip(clips, catalog[1], saved->path, 1750000000ULL)) { std::cerr << "checkpoint 42\n"; return 42; }
        if (saved->video || screenshots::isVideo("a.png") || !screenshots::isVideo("a.MKV")) { std::cerr << "checkpoint 43\n"; return 43; }
    }

    screenshots::ScanOptions opts;
    opts.own_folder = own_folder;
    opts.steam_root = steam_root;
    opts.steam_account = steam_id;
    opts.include_steam = true;
    opts.games = catalog;
    const auto all = screenshots::scanAll(opts);
    if (all.size() != 3) { std::cerr << "checkpoint 13: got " << all.size() << "\n"; return 13; }
    // Newest on top: Witcher 3 (1750000000) > Hollow Knight (1738510200) > Portal 2 (1735732800).
    if (all[0].game_name != L"The Witcher 3: Wild Hunt" || all[1].game_name != L"Hollow Knight" || all[2].game_name != L"Portal 2") {
        std::cerr << "checkpoint 14\n";
        return 14;
    }

    // 4. Group by game (newest game first vs alphabetical).
    const auto groups_recent = screenshots::groupByGame(all, false);
    if (groups_recent.size() != 3 || groups_recent[0].name != L"The Witcher 3: Wild Hunt") { std::cerr << "checkpoint 15\n"; return 15; }
    const auto groups_alpha = screenshots::groupByGame(all, true);
    if (groups_alpha.size() != 3 || groups_alpha[0].name != L"Hollow Knight") { std::cerr << "checkpoint 16\n"; return 16; }

    // 5. Timestamp formatting.
    const auto formatted = screenshots::formatTimestamp(1750000000ULL);
    if (formatted.size() != 16 || formatted[4] != L'-' || formatted[10] != L' ' || formatted[13] != L':') {
        std::cerr << "checkpoint 17\n";
        return 17;
    }

    // 6. Removal deletes file and updates index cleanly.
    if (!screenshots::removeEntry(*saved, own_folder, false)) { std::cerr << "checkpoint 18\n"; return 18; }
    if (std::filesystem::exists(saved->path)) { std::cerr << "checkpoint 19\n"; return 19; }
    const auto after_delete = screenshots::scanOwnFolder(own_folder, catalog);
    if (!after_delete.empty()) { std::cerr << "checkpoint 20\n"; return 20; }

    // Folders the player added: whose pictures they are, and that nothing but the picture itself is ever removed.
    {
        auto library = catalog;
        const auto minecraft = root / "ann" / ".minecraft" / "screenshots", instance = root / "Prism" / "instances" / "Skyblock";
        library.push_back({"multimc:sky", 0, 0, L"Sky Factory", GameSource::multimc, instance});
        const auto mixed = root / "Captures";
        for (const auto& file : {minecraft / "2026-12-23_12.30.11.png", instance / ".minecraft" / "screenshots" / "2026-01-01_10.00.00.png", mixed / "Hollow Knight" / "Screenshots" / "a.png",
                                 mixed / "Portal 2 2026-12-01.png", mixed / "Portal 2000.png", mixed / "Some Game" / "b.jpg", mixed / ".trash" / "c.png", mixed / "readme.txt"})
            if (!writeBytes(file, samplePng())) return 30;
        if (screenshots::folderTitle(minecraft) != L"Minecraft" || screenshots::folderTitle(mixed) == L"" || screenshots::folderTitle(root / "Shots of mine") != L"Shots of mine" ||
            screenshots::folderTitle("/home/ann/Screenshots") != L"Screenshots") { std::cerr << "checkpoint 31\n"; return 31; }
        if (screenshots::pictureFolder(root / "ann" / ".minecraft") != minecraft || screenshots::pictureFolder(instance) != instance / ".minecraft" / "screenshots" ||
            screenshots::pictureFolder(mixed) != mixed || screenshots::pictureFolder(root / "Prism") != root / "Prism") { std::cerr << "checkpoint 32\n"; return 32; }
        const auto plain = screenshots::scanExtraFolder(minecraft, library);
        if (plain.size() != 1 || plain[0].game_name != L"Minecraft" || !plain[0].game_key.empty() || plain[0].source != screenshots::Source::folder || !plain[0].captured_at) { std::cerr << "checkpoint 33\n"; return 33; }
        const auto own = screenshots::scanExtraFolder(screenshots::pictureFolder(instance), library);
        if (own.size() != 1 || own[0].game_key != "multimc:sky" || own[0].game_name != L"Sky Factory") { std::cerr << "checkpoint 34\n"; return 34; }
        std::map<std::string, std::wstring> names;
        for (const auto& entry : screenshots::scanExtraFolder(mixed, library)) names[entry.path.filename().string()] = entry.game_name;
        if (names.size() != 4 || names["a.png"] != L"Hollow Knight" || names["Portal 2 2026-12-01.png"] != L"Portal 2" || names["Portal 2000.png"] == L"Portal 2" ||
            names["b.jpg"] != L"Some Game") { std::cerr << "checkpoint 35\n"; return 35; }
        auto more = opts;
        more.include_steam = false; more.games = library; more.extra = {minecraft, mixed, mixed / "Some Game", root / "gone"};
        const auto together = screenshots::scanAll(more);
        if (together.size() != 5) { std::cerr << "checkpoint 36: got " << together.size() << "\n"; return 36; } // A folder inside another one: each picture once.
        if (!screenshots::removeEntry(plain[0], own_folder, false) || std::filesystem::exists(plain[0].path) || !std::filesystem::exists(minecraft)) { std::cerr << "checkpoint 37\n"; return 37; }
    }

    // 7. AppSettings round-trip for screenshot gallery and custom shortcuts.
    AppSettings s;
    s.screenshots_folder = own_folder;
    s.screenshots_steam = false;
    s.screenshots_extra = {root / "Prism", root / "Captures"};
    s.screenshots_tile = true;
    s.screenshots_bar = false;
    s.screenshots_jpeg = true;
    s.screenshots_outside_games = false;
    s.clips = true;
    s.screenshot_key = AppSettings::ScreenshotKey::ctrl_shift_s;
    s.screenshot_pad = AppSettings::ScreenshotPad::view_rb;
    s.screenshot_custom_vk = 0x53;
    s.screenshot_custom_mods = 3;
    s.screenshot_custom_pad = 0x0600;
    s.screenshot_custom_pad_lt = true;
    const auto ini = root / "settings.ini";
    if (!saveAppSettings(s, ini)) { std::cerr << "checkpoint 21\n"; return 21; }
    const auto loaded = loadAppSettings(ini);
    if (loaded.screenshots_folder != own_folder || loaded.screenshots_extra != s.screenshots_extra || loaded.screenshots_steam || !loaded.screenshots_tile ||
        loaded.screenshots_bar || !loaded.screenshots_jpeg || loaded.screenshots_outside_games || !loaded.clips || AppSettings{}.clips ||
        loaded.screenshot_key != AppSettings::ScreenshotKey::ctrl_shift_s ||
        loaded.screenshot_pad != AppSettings::ScreenshotPad::view_rb ||
        loaded.screenshot_custom_vk != 0x53 || loaded.screenshot_custom_mods != 3 ||
        loaded.screenshot_custom_pad != 0x0600 || !loaded.screenshot_custom_pad_lt) {
        std::cerr << "checkpoint 22\n";
        return 22;
    }

    { // What the helper that hands a picture to Steam is told, and the picture's size from its header. Steam is never asked here.
        const auto file = std::filesystem::temp_directory_path() / L"Zażółć 1.PNG";
        const steam_screenshot::Request asked{1245620, 3840, 2160, file};
        const auto line = steam_screenshot::arguments(asked);
        const auto back = steam_screenshot::parse(line);
        if (back.app != asked.app || back.width != asked.width || back.height != asked.height || back.file != file) { std::cerr << "checkpoint 23\n"; return 23; }
        auto bad = [&](size_t at, const wchar_t* value) { auto other = line; other[at] = value; return steam_screenshot::parse(other).file.empty(); };
        if (!bad(0, L"--other") || !bad(1, L"0") || !bad(1, L"4294967295") || !bad(1, L"12x") || !bad(2, L"0") || !bad(4, L"shot.png") ||
            !steam_screenshot::parse({}).file.empty() || steam_screenshot::accepts(L"clip.mp4") || steam_screenshot::accepts(L"shot.webp")) {
            std::cerr << "checkpoint 24\n"; return 24;
        }
        const std::vector<uint8_t> png{0x89, 'P', 'N', 'G', 13, 10, 26, 10, 0, 0, 0, 13, 'I', 'H', 'D', 'R', 0, 0, 0x0f, 0, 0, 0, 0x08, 0x70};
        const std::vector<uint8_t> jpeg{0xff, 0xd8, 0xff, 0xe0, 0, 4, 1, 2, 0xff, 0xc0, 0, 17, 8, 0x04, 0x38, 0x07, 0x80, 3};
        const auto size = [](const std::vector<uint8_t>& bytes) { return steam_screenshot::pictureSize(bytes); };
        if (size(png) != std::pair{3840u, 2160u} || size(jpeg) != std::pair{1920u, 1080u} || size({}) != std::pair{0u, 0u} ||
            size({0xff, 0xd8, 0xff, 0xe0, 0, 0, 0, 0, 0, 0, 0, 0}) != std::pair{0u, 0u}) { std::cerr << "checkpoint 25\n"; return 25; }
    }

    std::cout << "Screenshot gallery scanner, VDF parser, sorting, deletion and settings tests passed\n";
    return 0;
}
