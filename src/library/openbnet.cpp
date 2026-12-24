#include "openbnet.hpp"
#include "installed_program.hpp"
#include "battlenet.hpp"
#include "../net/json.hpp"
#include "../platform/ascii_text.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/command_line.hpp"
#include "../platform/file_io.hpp"
#include "../platform/system.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/unicode_text.hpp"
#ifndef _WIN32
#include "xdg_paths.hpp"
#include <unistd.h>
#endif
#include <algorithm>
#include <map>
#include <set>

namespace openbnet {
namespace fs = std::filesystem;
namespace {
struct Product { const char* code; const wchar_t* name; const char* program; };
// Retail products shared by Launchme and the pinned openbnet catalogue.
// A named Classic installation keeps its own key, never the main WoW key.
// Fallback binary paths from the public Windows product configurations for pre-hint
// installs and imported copies. These are display hints, checked against local files.
constexpr Product products[]{
    {"wow", L"World of Warcraft", "_retail_/WoW.exe"},
    {"wowf", L"WoW: Forever", "_forever_/Wow.exe"},
    {"wow_classic", L"World of Warcraft Classic", "_classic_/WoWClassic.exe"},
    {"wow_classic_era", L"World of Warcraft Classic Era", "_classic_era_/WoWClassic.exe"},
    {"w3", L"Warcraft III: Reforged", "_retail_/x86_64/Warcraft III.exe"},
    {"pro", L"Overwatch 2", "_retail_/Overwatch.exe"},
    {"fenris", L"Diablo IV", "Diablo IV.exe"},
    {"hero", L"Heroes of the Storm", "Support64/HeroesSwitcher_x64.exe"},
    {"hsb", L"Hearthstone", "Hearthstone.exe"},
    {"anbs", L"Diablo Immortal", "Engine/Binaries/Win64/DiabloImmortal.exe"},
    {"osi", L"Diablo II: Resurrected", "D2R.exe"},
    {"d3", L"Diablo III", "x64/Diablo III64.exe"},
    {"s2", L"StarCraft II", "Support64/SC2Switcher_x64.exe"},
    {"s1", L"StarCraft", "x86_64/StarCraft.exe"},
    {"gryphon", L"Warcraft Rumble", "WarcraftRumble.exe"},
    {"w1r", L"Warcraft: Remastered", "x86/Warcraft.exe"},
    {"w2r", L"Warcraft II: Remastered", "x86/Warcraft II.exe"},
    {"rtro", L"Blizzard Arcade Collection", "client.exe"}
};
std::string family(const std::string& code) {
    if (code == "wow_classic") return "WoWClassic";
    if (code == "wow_classic_era") return "WoWClassicEra";
    auto id = battlenet::familyOfCode(code);
    return id.empty() ? code : id;
}
std::vector<std::string_view> cells(std::string_view line) {
    std::vector<std::string_view> fields;
    while (fields.size() < 128) {
        const auto bar = line.find('|');
        fields.push_back(ascii_text::trim(line.substr(0, bar)));
        if (bar == line.npos) break;
        line.remove_prefix(bar + 1);
    }
    return fields;
}
// Read the labelled BPSV columns, not a substring of the path or an executable name.
std::set<std::string> activeProducts(const fs::path& folder) {
    std::set<std::string> result;
    if (!folder.is_absolute()) return result;
    const auto text = file_io::readTextWithoutBom(folder / ".build.info", 1024 * 1024);
    std::string_view rest(text);
    size_t product = 128, active = 128, cdn = 128;
    bool header = true;
    while (!rest.empty()) {
        const auto end = rest.find('\n');
        const auto line = ascii_text::trim(rest.substr(0, end));
        rest.remove_prefix(end == rest.npos ? rest.size() : end + 1);
        if (line.empty() || line.starts_with('#')) continue;
        const auto row = cells(line);
        if (header) {
            for (size_t i = 0; i < row.size(); ++i) {
                const auto name = row[i].substr(0, row[i].find('!'));
                if (name == "Product") product = i;
                if (name == "Active") active = i;
                if (name == "CDN Path") cdn = i;
            }
            header = false;
            continue;
        }
        if (active >= row.size() || row[active] != "1") continue;
        auto code = product < row.size() ? row[product] : std::string_view{};
        if (code.empty() && cdn < row.size() && row[cdn].starts_with("tpr/")) code = row[cdn].substr(4);
        for (const auto& item : products) if (code == item.code) result.emplace(code);
    }
    return result;
}
}

Locations locations(const fs::path& games) {
    Locations paths;
#ifdef _WIN32
    paths.native_windows = true;
    paths.games = games;
    const auto program = system_info::executablePath().parent_path() / "launchme-openbnet.exe";
    if (program.is_absolute() && file_io::isFile(program)) paths.program = program;
#elif defined(__APPLE__)
    // Launchme's own helper as on Windows (helpers/openbnet): the upstream client is GTK and Proton, for Linux only.
    paths.native_windows = true;
    paths.games = games;
    const auto program = system_info::executablePath().parent_path() / "launchme-openbnet";
    if (program.is_absolute() && file_io::isFile(program) && access(program.c_str(), X_OK) == 0) paths.program = program;
#else
    (void)games;
    const auto config = xdg_paths::configHome();
    if (!config.empty()) paths.settings = config / "openbnet/settings.json";
    const auto managed = xdg_paths::dataHome() / "launchme/openbnet/bin/openbattlenet";
    const auto bundled = system_info::executablePath().parent_path() / "openbnet/bin/openbattlenet";
    if (bundled.is_absolute() && file_io::isFile(bundled) && access(bundled.c_str(), X_OK) == 0) paths.program = bundled;
    else if (managed.is_absolute() && file_io::isFile(managed) && access(managed.c_str(), X_OK) == 0) paths.program = managed;
    else paths.program = xdg_paths::findProgram({L"openbattlenet"});
#endif
    return paths;
}

void addAccountVariants(std::vector<Game>& games, const std::string& account) {
    // WoW: Forever shares the WoW entitlement. Offer the separate download even
    // when the account site has no individual title row. Never persist as a purchase.
    if (!account.starts_with("openbnet:") || std::any_of(games.begin(), games.end(),
        [](const Game& g) { return g.source == GameSource::battlenet && ascii_text::equalIgnoreCase(g.source_id, "WoWF"); })) return;
    auto& forever = games.emplace_back();
    forever.source = GameSource::battlenet;
    forever.kind = GameKind::store;
    forever.installed = false;
    forever.source_id = "WoWF";
    forever.name = L"WoW: Forever";
    forever.account_id = account;
}

std::string product(const Game& game) {
    if (game.source == GameSource::battlenet)
        for (const auto& item : products)
            if (ascii_text::equalIgnoreCase(family(item.code), game.source_id)) return item.code;
    return {};
}

static bool known(const std::string& code) {
    return std::any_of(std::begin(products), std::end(products), [&](const auto& p) { return p.code == code; });
}

std::wstring_view runtimeForSwitcher(const fs::path& program) {
    const auto name = program.filename().wstring();
    if (unicode_text::equalIgnoreCase(name, L"SC2Switcher_x64.exe")) return L"SC2_x64.exe";
    if (unicode_text::equalIgnoreCase(name, L"HeroesSwitcher_x64.exe")) return L"HeroesOfTheStorm_x64.exe";
    return {};
}

static fs::path programIn(const fs::path& root, const std::string& code, bool managed) {
    if (managed) {
        if (file_io::readText(root / ".launchme-owner", 64) != code) return {};
        const auto hint = file_io::readText(root / ".launchme-executable", 32768);
        if (!hint.empty()) {
            const fs::path relative(text_encoding::wideLenient(hint));
            if (!unicode_text::equalIgnoreCase(relative.extension().wstring(), L".exe")) return {};
            return installed_program::resolve(root, relative);
        }
    }
    for (const auto& item : products)
        if (code == item.code) return installed_program::resolve(root, item.program);
    return {};
}

fs::path installedProgram(const Game& game) {
    const auto& root = game.install_directory;
    if (!root.is_absolute() || (!game.installed && !game.installation.playable)) return {};
    const auto code = product(game);
    return code.empty() ? fs::path{} : programIn(root, code, game.openbnet_managed);
}

fs::path savedFolder(const fs::path& records, const std::string& code) {
    if (!records.is_absolute() || !known(code)) return {};
    const auto text = file_io::readText(records / (code + ".path"), 32768);
    if (text.empty() || text.find('\0') != text.npos) return {};
    fs::path folder(text_encoding::wideLenient(text));
    if (!folder.is_absolute() || file_io::readText(folder / ".launchme-owner", 64) != code) return {};
    return folder;
}

bool remember(const fs::path& records, const std::string& code, const fs::path& folder) {
    if (!records.is_absolute() || !folder.is_absolute() || !known(code) ||
        file_io::readText(folder / ".launchme-owner", 64) != code) return false;
    std::error_code ec;
    fs::create_directories(records, ec);
    return !ec && atomic_file::writeDurable(records / (code + ".path"), text_encoding::utf8(folder.wstring()));
}

bool ready(const fs::path& folder, const std::string& code) {
    return activeProducts(folder).contains(code) && (!file_io::isFile(folder / ".launchme-incomplete") ||
        file_io::readText(folder / ".launchme-ready", 64) == code);
}

GameAction play(const fs::path& program, const fs::path& folder, const std::string& code) {
    if (!known(code) || !program.is_absolute() || !folder.is_absolute()) return {};
#ifdef __APPLE__
    auto game = programIn(folder, code, file_io::isFile(folder / ".launchme-owner"));
    // Not where the hint says: the helper finds the program itself, this one only names it in the command.
    if (game.empty()) for (const auto& item : products) if (code == item.code) game = folder / item.program;
    GameAction action{game.wstring(), {}, game.parent_path(), ActionKind::play};
    action.wrapper = {program.wstring(), L"--play", text_encoding::wideLenient(code), L"--root", folder.wstring(), L"--"};
    return action;
#else
    return {program.wstring(), L"--play " + text_encoding::wideLenient(code) + L" --root " +
        command_line::quoteArgument(folder.wstring()), program.parent_path(), ActionKind::play};
#endif
}

void apply(StoreLibrary& library, const Locations& paths) {
    if (!paths.program.is_absolute() || !file_io::isFile(paths.program)) return;
    std::map<std::string, fs::path> installs;
    if (paths.native_windows) {
        if (paths.games.is_absolute()) {
            const auto collect = [&](const fs::path& dir) {
                for (const auto& code : activeProducts(dir)) {
                    // Duplicate copies require choosing an individual installation.
                    if (!installs.emplace(code, dir).second) installs[code].clear();
                }
            };
            collect(paths.games);
            std::error_code ec;
            if (installs.empty()) {
                size_t count = 0;
                for (fs::directory_iterator it(paths.games, fs::directory_options::skip_permission_denied, ec), end;
                     !ec && it != end && count++ < 1024; it.increment(ec)) {
                    std::error_code error;
                    if (it->is_directory(error) && !it->is_symlink(error)) collect(it->path());
                }
            }
        }
        for (const auto* list : {&library.visible, &library.private_games}) for (const auto& game : *list) {
            if (game.source != GameSource::battlenet || !game.installed || game.installation.active() || game.client_update_waiting) continue;
            for (const auto& code : activeProducts(game.install_directory))
                if (ascii_text::equalIgnoreCase(family(code), game.source_id)) installs.try_emplace(code, game.install_directory);
        }
    } else if (paths.settings.is_absolute()) {
        const auto doc = json::parse(file_io::readTextWithoutBom(paths.settings, 2 * 1024 * 1024));
        const auto* entries = doc ? doc->get("installs") : nullptr;
        if (entries) for (const auto& item : products) {
            const auto* value = entries->get(item.code);
            if (!value || value->type != json::Value::Type::string || value->text.find('\0') != std::string::npos) continue;
            const fs::path folder(text_encoding::wideLenient(value->text));
            if (activeProducts(folder).contains(item.code)) installs.emplace(item.code, folder);
        }
    }
    for (const auto& item : products) {
        const auto id = family(item.code);
        Game* game = nullptr;
        for (auto* list : {&library.visible, &library.private_games}) for (auto& candidate : *list)
            if (candidate.source == GameSource::battlenet && ascii_text::equalIgnoreCase(candidate.source_id, id))
                game = &candidate;
        if (game && (game->installation.active() || game->client_update_waiting)) continue; // Battle.net updates it first.
        if (game && !game->installed && !game->manifest_path.empty()) continue;
        const auto saved = paths.native_windows ? savedFolder(paths.settings, item.code) : fs::path{};
        if (!saved.empty() && (!game || !game->installed)) installs[item.code] = saved;
        const auto it = installs.find(item.code);
        if (it == installs.end() || it->second.empty()) {
            if (paths.native_windows && game && !game->installed && !game->account_id.empty()) game->openbnet_managed = true;
            continue;
        }
        const bool incomplete = paths.native_windows && file_io::isFile(it->second / ".launchme-incomplete");
        if (incomplete && it->second != saved) continue;
        if (!incomplete && it->second == saved && !ready(saved, item.code)) {
            if (game && !game->installed && !game->account_id.empty()) game->openbnet_managed = true;
            continue;
        }
        if (!game) {
            game = &library.visible.emplace_back();
            game->kind = GameKind::store;
            game->source = GameSource::battlenet;
            game->source_id = id;
            game->name = item.name;
        }
        game->installed = !incomplete;
        game->openbnet_managed = it->second == saved;
        game->installation = {};
        if (incomplete) {
            game->installation.phase = InstallPhase::paused;
            game->installation.playable = ready(saved, item.code);
        }
        game->install_directory = it->second;
        auto arguments = L"--play " + text_encoding::wideLenient(item.code);
        if (paths.native_windows) game->play_action = incomplete && !game->installation.playable ?
            GameAction{} : play(paths.program, it->second, item.code);
        else game->play_action = {paths.program.wstring(), arguments, paths.program.parent_path(), ActionKind::play};
#ifndef _WIN32
        if (!paths.native_windows) game->play_action.edit().environment.emplace_back(L"LD_LIBRARY_PATH", L"");
#endif
        library.battlenet_available = true;
    }
}
}
