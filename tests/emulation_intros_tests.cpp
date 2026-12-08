#include "../src/library/emulation_intros.hpp"
#include "../src/platform/user_config.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {
std::filesystem::path writeStub(const std::filesystem::path& file) {
    std::filesystem::create_directories(file.parent_path());
    std::ofstream out(file, std::ios::binary);
    out << "stub";
    return file;
}

Game makeEmulated(const wchar_t* name, const wchar_t* platform, const std::filesystem::path& rom = {}) {
    Game g;
    g.kind = GameKind::nonsteam;
    g.source = GameSource::custom;
    g.source_id = "test";
    g.name = name;
    g.platform = platform;
    g.rom = rom;
    g.installed = true;
    g.play_action = {L"emu.exe", L"", {}, ActionKind::play};
    return g;
}
} // namespace

int main() {
    // 1. Canonical slugs for all 9 requested consoles.
    const std::vector<std::pair<const wchar_t*, const wchar_t*>> expected{
        {L"Switch", L"switch"},
        {L"Switch 2", L"switch2"},
        {L"Wii", L"wii"},
        {L"Wii U", L"wiiu"},
        {L"GameCube", L"gamecube"},
        {L"PS1", L"ps1"},
        {L"PS2", L"ps2"},
        {L"PS3", L"ps3"},
        {L"Xbox", L"xbox"},
    };
    for (const auto& [platform, slug] : expected) {
        const auto game = makeEmulated(L"Test", platform);
        if (emulation_intros::slugForGame(game) != slug) return 10;
    }

    // 2. Non-emulated and PC games never match an emulation intro.
    {
        Game steam_game;
        steam_game.kind = GameKind::steam;
        steam_game.app_id = 620;
        steam_game.name = L"Portal 2";
        if (!emulation_intros::slugForGame(steam_game).empty()) return 11;

        const auto pc_game = makeEmulated(L"My PC App", L"PC");
        if (!emulation_intros::slugForGame(pc_game).empty()) return 12;

        Game tile;
        tile.kind = GameKind::platform;
        tile.platform = L"Switch";
        if (!emulation_intros::slugForGame(tile).empty()) return 13;
    }

    // 3. Combined "Wii / GameCube" Dolphin platform disambiguates from ROM path/extension.
    {
        const auto gc_dir = makeEmulated(L"Metroid Prime", L"Wii / GameCube", L"D:\\roms\\gc\\prime.iso");
        if (emulation_intros::slugForGame(gc_dir) != L"gamecube") return 14;

        const auto gc_ext = makeEmulated(L"Melee", L"Wii / GameCube", L"D:\\roms\\dolphin\\melee.gcm");
        if (emulation_intros::slugForGame(gc_ext) != L"gamecube") return 15;

        const auto wii_dir = makeEmulated(L"Galaxy", L"Wii / GameCube", L"D:\\roms\\wii\\galaxy.wbfs");
        if (emulation_intros::slugForGame(wii_dir) != L"wii") return 16;
    }

    // 4. Root priority (user folder overrides bundled assets) and stem aliases (gc, psx, switch_2, wii_u).
    const auto stamp = std::to_wstring(std::chrono::steady_clock::now().time_since_epoch().count());
    const auto root = std::filesystem::temp_directory_path() / (L"launchme-emulation-intros-test-" + stamp);
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    const auto user_dir = root / L"user";
    const auto bundled_dir = root / L"bundled";
    const auto bundled_ps2 = writeStub(bundled_dir / L"ps2.mp4");
    const auto user_ps2 = writeStub(user_dir / L"ps2.webm");
    const auto bundled_gc_alias = writeStub(bundled_dir / L"gc.mp4");
    const auto bundled_psx_alias = writeStub(bundled_dir / L"psx.mp4");
    const auto bundled_switch2_alias = writeStub(bundled_dir / L"switch_2.mp4");
    const auto bundled_wiiu_alias = writeStub(bundled_dir / L"wii_u.mp4");

    const std::vector<std::filesystem::path> roots{user_dir, bundled_dir};
    if (emulation_intros::find(makeEmulated(L"Okami", L"PS2"), roots) != user_ps2) return 20;
    if (emulation_intros::find(makeEmulated(L"Okami", L"PS2"), {bundled_dir}) != bundled_ps2) return 21;
    if (emulation_intros::find(makeEmulated(L"Wind Waker", L"GameCube"), roots) != bundled_gc_alias) return 22;
    if (emulation_intros::find(makeEmulated(L"MGS", L"PS1"), roots) != bundled_psx_alias) return 23;
    if (emulation_intros::find(makeEmulated(L"MK World", L"Switch 2"), roots) != bundled_switch2_alias) return 24;
    if (emulation_intros::find(makeEmulated(L"Xenoblade X", L"Wii U"), roots) != bundled_wiiu_alias) return 25;
    if (!emulation_intros::find(makeEmulated(L"Halo", L"Xbox"), roots).empty()) return 26;

    // 5. AppSettings::emulation_launch_intro persistence roundtrip.
    const auto cfg_file = root / L"cfg" / L"settings.ini";
    std::filesystem::create_directories(cfg_file.parent_path());
    AppSettings s;
    if (!s.emulation_launch_intro) return 30;
    s.emulation_launch_intro = false;
    if (!saveAppSettings(s, cfg_file)) return 31;
    if (loadAppSettings(cfg_file).emulation_launch_intro) return 32;
    s.emulation_launch_intro = true;
    if (!saveAppSettings(s, cfg_file)) return 33;
    if (!loadAppSettings(cfg_file).emulation_launch_intro) return 34;

    // 6. Lead-in fade tones: light for Wii / Wii U / GB / GBC / GBA / Dreamcast / NDS, dark for the rest.
    if (!emulation_intros::leadInColor(L"wii").light || !emulation_intros::leadInColor(L"wiiu").light ||
        !emulation_intros::leadInColor(L"gb").light || !emulation_intros::leadInColor(L"gbc").light ||
        !emulation_intros::leadInColor(L"gba").light || emulation_intros::leadInColor(L"3ds").light ||
        emulation_intros::leadInColor(L"switch").light || emulation_intros::leadInColor(L"switch2").light ||
        emulation_intros::leadInColor(L"gamecube").light || emulation_intros::leadInColor(L"ps1").light ||
        emulation_intros::leadInColor(L"ps2").light || emulation_intros::leadInColor(L"ps3").light ||
        emulation_intros::leadInColor(L"xbox").light || emulation_intros::leadInColor(L"xboxone").light ||
        emulation_intros::leadInColor(L"xboxseries").light)
        return 35;

    // 6b. Xbox One and Xbox Series are valid "Show as" / console platforms with matching intro slugs.
    {
        Game forza;
        forza.kind = GameKind::nonsteam;
        forza.source = GameSource::drmfree;
        forza.name = L"Forza Horizon 2";
        forza.platform = L"PC";
        forza.display_platform = L"Xbox One";
        if (emulation_intros::slugForGame(forza) != L"xboxone") return 36;
        forza.display_platform = L"Xbox Series";
        if (emulation_intros::slugForGame(forza) != L"xboxseries") return 37;
    }

    // 7. ensureUserDirectoryWithGuide creates <config>/emulation/intros + HOW_TO_ADD_INTROS.txt without overwriting user edits.
    {
        const auto intros_dir = emulation_intros::ensureUserDirectoryWithGuide(root / L"cfg");
        if (intros_dir != emulation_intros::userDirectory(root / L"cfg")) return 40;
        const auto guide_path = intros_dir / emulation_intros::guide_filename;
        const auto text = file_io::readText(guide_path, 65536);
        if (text.find("switch.mp4") == std::string::npos || text.find("wiiu.mp4") == std::string::npos ||
            text.find("ps2.mp4") == std::string::npos || text.find("gamecube.mp4") == std::string::npos ||
            text.find("xbox.mp4") == std::string::npos)
            return 41;
        {
            std::ofstream custom(guide_path, std::ios::binary | std::ios::trunc);
            custom << "custom-user-note";
        }
        emulation_intros::ensureUserDirectoryWithGuide(root / L"cfg");
        if (file_io::readText(guide_path, 4096) != "custom-user-note") return 42;
    }

    // 8. "Pokazuj jako" display_platform override on DRM-free, custom PC, and Steam shortcuts.
    {
        Game drm;
        drm.kind = GameKind::store;
        drm.source = GameSource::drmfree;
        drm.source_id = "zelda-recomp";
        drm.name = L"Zelda Recomp";
        drm.installed = true;
        if (!displayPlatformEligible(drm) || emulation_intros::isEmulatedGame(drm)) return 45;
        drm.display_platform = L"Switch";
        if (!emulation_intros::isEmulatedGame(drm) || emulation_intros::slugForGame(drm) != L"switch" ||
            activePlatformName(drm) != L"Switch" || originalPlatformName(drm) != L"DRM-free" ||
            effectivePcSource(drm).has_value())
            return 46;
        drm.display_platform = L"PC";
        if (emulation_intros::isEmulatedGame(drm) || effectivePcSource(drm) != GameSource::drmfree) return 47;

        Game shortcut;
        shortcut.kind = GameKind::nonsteam;
        shortcut.source = GameSource::steam;
        shortcut.shortcut_id = 0x9000000102000000ull;
        shortcut.platform = L"Switch";
        shortcut.name = L"PC Port Shortcut";
        shortcut.installed = true;
        if (!displayPlatformEligible(shortcut) || originalPlatformName(shortcut) != tr(L"Skrót Steam")) return 48;
        shortcut.display_platform = L"PC";
        if (emulation_intros::isEmulatedGame(shortcut) || !effectiveConsolePlatform(shortcut).empty()) return 49;
        shortcut.display_platform = L"Wii U";
        if (emulation_intros::slugForGame(shortcut) != L"wiiu" || !emulation_intros::leadInColor(L"wiiu").light) return 50;

        Game real_steam;
        real_steam.kind = GameKind::steam;
        real_steam.source = GameSource::steam;
        real_steam.app_id = 620;
        real_steam.name = L"Portal 2";
        real_steam.display_platform = L"Switch";
        if (displayPlatformEligible(real_steam) || emulation_intros::isEmulatedGame(real_steam)) return 51;
    }

    std::filesystem::remove_all(root, ec);
    return 0;
}
