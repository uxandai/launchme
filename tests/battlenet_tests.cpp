#include "../src/library/battlenet.hpp"
#include "../src/library/openbnet.hpp"
#include "../src/net/json.hpp"
#include "../src/library/pc_platforms.hpp"
#include "../src/platform/text_encoding.hpp"
#include <Windows.h>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
std::string number(uint64_t value) {
    std::string bytes;
    do { bytes += static_cast<char>((value & 127) | (value > 127 ? 128 : 0)); value >>= 7; } while (value);
    return bytes;
}
std::string field(unsigned id, const std::string& value) { return number((id << 3) | 2) + number(value.size()) + value; }
std::string flag(unsigned id, uint64_t value) { return number(id << 3) + number(value); }
std::string state(bool installed, bool playable, bool complete) { return flag(1, installed) + flag(2, playable) + flag(3, complete); }
std::string record(const std::string& uid, const std::string& code, const std::filesystem::path& path, const std::string& base) {
    // Completion=1 and large size must not fabricate download progress.
    const std::string completion = std::string("\x11\0\0\0\0\0\0\xf0\x3f", 9) + flag(4, 12428894444ull);
    return field(1, field(1, uid) + field(2, code) + field(3, field(1, text_encoding::utf8(path.wstring())) + field(2, "EU") + field(6, "enUS")) +
        field(4, field(1, base + field(7, "fixture")) + field(4, completion)));
}
void write(const std::filesystem::path& path, const std::string& bytes) { std::ofstream(path, std::ios::binary | std::ios::trunc) << bytes; }
}

int main() try {
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / (L"launchme-battlenet-tests-" + std::to_wstring(GetCurrentProcessId()));
    struct Cleanup { fs::path root; ~Cleanup() { std::error_code ec; fs::remove_all(root, ec); } } cleanup{root};
    fs::create_directories(root / "game");
    const auto database = root / "product.db", aggregate = root / "aggregate.json", folder = root / "game";
    const auto client = (root / "Battle.net.exe").wstring();
    const auto ready = record("hs_beta", "hsb", folder, state(true, true, true));
    const auto infrastructure = record("battle.net", "bna", root, state(true, true, true)) + record("agent", "agent", root, state(true, true, true));
    require(battlenet::parseProductDb(infrastructure).has_value(), "Windows infrastructure UID is not a launch family");
    auto parsed = battlenet::parseProductDb(ready + flag(6, 17) + field(5, "unknown"));
    require(parsed && parsed->size() == 1 && (*parsed)[0].ready(), "complete flags and unknown fields");
    require((*parsed)[0].uid == "hs_beta" && (*parsed)[0].code == "hsb" && (*parsed)[0].region == "EU", "distinct UID/code/settings");
    for (unsigned bits = 0; bits < 7; ++bits) {
        auto partial = battlenet::parseProductDb(record("hs_beta", "hsb", folder, state(bits & 1, bits & 2, bits & 4)));
        require(partial && !(*partial)[0].ready(), "all three flags required");
    }
    parsed = battlenet::parseProductDb(record("hs_beta", "hsb", folder, flag(1, 1) + flag(2, 1)));
    require(parsed && !(*parsed)[0].ready() && !(*parsed)[0].stateKnown(), "missing flag is unknown");
    parsed = battlenet::parseProductDb(record("hs_beta", "hsb", folder, flag(1, 2) + flag(2, 1) + flag(3, 1)));
    require(parsed && !(*parsed)[0].ready(), "non-boolean cannot grant readiness");
    require(!battlenet::parseProductDb(ready.substr(0, ready.size() - 1)), "truncated nested field");
    require(!battlenet::parseProductDb(ready + ready), "duplicate UID/code rejects snapshot");
    require(!battlenet::parseProductDb(record("hs_beta", "hsb", folder, field(1, "wrong-wire"))), "wrong state wire");
    require(!battlenet::parseProductDb(record("hs_beta", "hsb", folder, state(true, true, true) + flag(1, 0))), "duplicate flag");
    require(!battlenet::parseProductDb(std::string("\x0a\xff\xff\xff\xff\xff\xff\xff\xff\xff\x7f", 11)), "overflow length");
    require(!battlenet::parseProductDb({}), "empty write is unavailable");
    require(!battlenet::parseProductDb(field(99, "unrecognized schema")), "unknown schema is not an empty library");
    require(battlenet::uninstallUid(L"\"C:\\Battle.net\\Battle.net.exe\" --uid=\"hs_beta\"") == "hs_beta", "quoted UID");
    require(battlenet::uninstallUid(L"other.exe --uid=hs_beta").empty(), "unrelated uninstaller");
    write(database, ready);
    write(aggregate, R"({"installed":[{"product_id":"hsb","name":"Fixture title","last_played_timestamp":1720000000123,"icon_path":"C:/not-a-game.exe","launch_uri":"steam://install/123"}]})");
    auto scan = battlenet::scan(database, aggregate, client);
    require(scan.available && scan.games.size() == 1 && scan.games[0].installed, "ready native import");
    auto game = scan.games[0];
    require(gameKey(game) == "battlenet:wtcg" && game.source_id == "WTCG", "legacy family key");
    require(game.name == L"Fixture title" && game.last_played == 1720000000 && game.executable.empty(), "code join / milliseconds / untrusted icon");
    require(primaryGameAction(game).arguments == L"--exec=\"launch WTCG\"", "source launch command, ignore metadata URI");
    const auto key = gameKey(game);
    write(database, record("hs_beta", "hsb", folder, state(true, true, false)));
    scan = battlenet::scan(database, aggregate, client);
    require(scan.games.size() == 1 && scan.games[0].installed && scan.games[0].client_update_waiting && !scan.games[0].installation.active() &&
        primaryGameAction(scan.games[0]).arguments == L"--exec=\"launch WTCG\"", "an installed game with a newer version waits for its update, it does not install");
    write(database, record("hs_beta", "hsb", folder, state(true, false, false)));
    require(battlenet::scan(database, aggregate, client).games[0].client_update_waiting, "a required update, not an installation");
    write(database, record("hs_beta", "hsb", folder, state(false, true, false)));
    scan = battlenet::scan(database, aggregate, client);
    require(scan.games.size() == 1 && !scan.games[0].installed && !scan.games[0].client_update_waiting && scan.games[0].installation.active(), "partial playable is not ready");
    require(!scan.games[0].installation.percent() && gameKey(scan.games[0]) == key, "completion is not live percent; stable key");
    require(primaryGameAction(scan.games[0]).target == client && primaryGameAction(scan.games[0]).arguments.empty() &&
        primaryGameAction(scan.games[0]).kind == ActionKind::open_client, "active installation opens Battle.net only");
    game.installed = true; game.installation.phase = InstallPhase::staging;
    require(primaryGameAction(game).kind == ActionKind::open_client, "active overrides stale installed flag");
    auto previous = scan.games;
    previous[0].visibility = GameVisibility::private_game;
    write(database, "\x0a\xff");
    scan = battlenet::scan(database, aggregate, client, {}, previous);
    require(!scan.available && scan.games.size() == 1 && !scan.games[0].installed && scan.games[0].visibility == GameVisibility::private_game &&
        scan.games[0].installation.phase == InstallPhase::unknown, "torn read retains membership and privacy without completing");
    write(database, ready);
#ifdef _WIN32 // Share modes: Windows only (Linux has no exclusive open to test).
    HANDLE lock = CreateFileW(database.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    require(lock != INVALID_HANDLE_VALUE, "test writer lock");
    scan = battlenet::scan(database, aggregate, client, {}, previous);
    CloseHandle(lock);
    require(!scan.available && scan.games.size() == 1 && !scan.games[0].installed, "sharing violation preserves unknown");
#endif
    scan = battlenet::scan(database, aggregate, client, {}, previous);
    require(scan.available && scan.games[0].installed, "retry restores confirmed ready");
    write(database, record("hs_beta", "hsb", root / "missing-drive", state(true, true, true)));
    require(!battlenet::scan(database, aggregate, client).games[0].installed, "missing installation directory");
    write(database, infrastructure); // Readable Agent snapshot with no games.
    scan = battlenet::scan(database, aggregate, client);
    require(scan.available && scan.games.size() == 1 && !scan.games[0].installed, "aggregate-only cannot mean ready");
    write(aggregate, R"({"installed":[]})");
    scan = battlenet::scan(database, aggregate, client, {{"hs_beta", folder}}, previous);
    require(scan.available && scan.games.empty(), "confirmed removal wins over stale registry/previous");
    fs::remove(database);
    scan = battlenet::scan(database, aggregate, client, {{"hs_beta", folder}});
    require(!scan.available && scan.games.size() == 1 && !scan.games[0].installed, "registry hint alone cannot mean ready");
    write(database, record("wow_beta", "wow", folder, state(true, true, true)));
    write(aggregate, R"({"installed":[{"product_id":"wow","name":"Beta"}]})");
    require(battlenet::scan(database, aggregate, client).games.empty(), "non-retail UID must not become retail through code");
    write(database, record("fenris", "hsb", folder, state(true, true, true)));
    write(aggregate, R"({"installed":[]})");
    require(battlenet::scan(database, aggregate, client).games.empty(), "conflicting UID/code mapping");
    write(database, record("fenris", "fenris", folder, state(true, true, true)));
    scan = battlenet::scan(database, aggregate, client);
    require(scan.games.size() == 1 && gameKey(scan.games[0]) == "battlenet:fen", "fenris preserves Fen privacy/history key");
    write(database, record("fenris", "fenris", folder, state(true, true, true)) + record("Fen", "fen", root, state(false, false, false)));
    scan = battlenet::scan(database, aggregate, client);
    require(scan.games.size() == 1 && !scan.games[0].installed && !scan.games[0].play_action, "ambiguous family does not select arbitrary variant");
    const auto catalogs = root / "catalogs"; fs::create_directories(catalogs);
    StoreLibrary native; native.visible = scan.games;
    write(catalogs / "battlenet.json", R"({"version":1,"games":[{"id":"fen","name":"Hidden fixture","installed":true,"visibility":"hidden"}]})");
    auto merged = mergePcLibraries(native, catalogs);
    require(merged.visible.empty() && merged.private_games.size() == 1 && !merged.private_games[0].installed, "catalog privacy without overriding incomplete state");
    write(catalogs / "battlenet.json", "{");
    merged = mergePcLibraries(native, catalogs);
    require(merged.visible.empty() && merged.private_games.empty() && !merged.errors.empty(), "broken privacy fails closed");
    require(!battlenet::parseAggregate(R"({"installed":[{"product_id":"hsb"},{"product_id":"HSB"}]})"), "ambiguous aggregate rejected");
    const auto duplicate = parseStoreCatalog(GameSource::battlenet,
        R"({"version":1,"games":[{"id":"Fen","name":"Public","installed":true,"visibility":"public"},{"id":"fen","name":"Private","installed":true,"visibility":"private"}]})");
    require(!duplicate.errors.empty() && duplicate.visible.empty() && duplicate.private_games.empty(), "canonical duplicate cannot bypass privacy");
    require(battlenet::scan(root / "absent.db", root / "absent.json", client).games.empty(), "no catalog/F2P imports");
    const auto tools = root / "OpenBNet helper.exe";
#ifdef __APPLE__
    // The game's program is the target, for Launchme's Wine; the helper wraps that command.
    const auto helper = [](const GameAction& action) { return action.wrapper.empty() ? std::wstring{} : action.wrapper.front(); };
    const auto words = [](const GameAction& action) {
        const auto& w = action.wrapper;
        const bool shape = w.size() == 6 && w[1] == L"--play" && w[3] == L"--root" && w[5] == L"--" && action.target.ends_with(L".exe");
        return shape ? L"--play " + w[2] + L" --root \"" + w[4] + L"\"" : std::wstring{};
    };
#else
    const auto helper = [](const GameAction& action) { return action.target; };
    const auto words = [](const GameAction& action) { return action.arguments; };
#endif
    const auto library_folder = root / "Battle.net games";
    const auto diablo = library_folder / "Diablo IV";
    fs::create_directories(diablo);
    write(tools, "fake program");
    const auto manifest = diablo / ".build.info";
    write(manifest, "Branch!STRING:0|Active!DEC:1|Product!STRING:0\r\neu|1|fenris\r\neu|0|wow\r\neu|1|wowt\r\n");
    StoreLibrary portable;
    openbnet::apply(portable, {root / "absent.exe", {}, library_folder, true});
    require(portable.visible.empty(), "missing OpenBNet keeps default client");
    openbnet::apply(portable, {tools, {}, library_folder, true});
    require(portable.visible.size() == 1 && gameKey(portable.visible[0]) == "battlenet:fen" &&
            portable.visible[0].install_directory == diablo && helper(portable.visible[0].play_action) == tools.wstring() &&
            words(portable.visible[0].play_action) == L"--play fenris --root \"" + diablo.wstring() + L"\"",
            "Windows active product ID and quoted folder, no PTR or inactive rows");
    StoreLibrary automatic;
    automatic.private_games = portable.visible;
    automatic.private_games[0].play_action = {client};
    automatic.private_games[0].visibility = GameVisibility::private_game;
    openbnet::apply(automatic, {tools, {}, {}, true});
    require(automatic.visible.empty() && helper(automatic.private_games[0].play_action) == tools.wstring(), "private Agent installation stays private");
    automatic.private_games[0].play_action = {client};
    automatic.private_games[0].installation.phase = InstallPhase::staging;
    openbnet::apply(automatic, {tools, {}, library_folder, true});
    require(automatic.private_games[0].play_action->target == client, "do not replace active Agent install");
    const auto settings = root / "settings.json";
    const auto path = json::quote(text_encoding::utf8Lenient(diablo.wstring()));
    write(settings, "{\"installs\":{\"fenris\":" + path + ",\"wow\":" + path + ",\"wowt\":" + path + ",\"pro\":\"relative\"}}");
    StoreLibrary linux_games;
    openbnet::apply(linux_games, {tools, settings, {}, false});
    require(linux_games.visible.size() == 1 && linux_games.visible[0].play_action->arguments == L"--play fenris",
            "Linux settings and product agree, hand off by exact code");
    write(catalogs / "battlenet.json", R"({"version":1,"games":[{"id":"Fen","name":"Secret","installed":true,"visibility":"hidden"}]})");
    const auto hidden = mergePcLibraries(linux_games, catalogs);
    require(hidden.visible.empty() && hidden.private_games.size() == 1, "privacy overrides apply to OpenBNet");
    write(manifest, "Active!DEC:1|Product!STRING:0\n1|wow_classic\n1|wow_classic_era\n");
    StoreLibrary classics;
    openbnet::apply(classics, {tools, {}, library_folder, true});
    require(classics.visible.size() == 2 && primaryGameAction(classics.visible[0]) && primaryGameAction(classics.visible[1]) &&
            gameKey(classics.visible[0]) != gameKey(classics.visible[1]), "Classic variants are distinct launchable games");
    write(settings, "{");
    StoreLibrary malformed;
    openbnet::apply(malformed, {tools, settings, {}, false});
    require(malformed.visible.empty(), "invalid OpenBNet settings never create a game");
    std::vector<Game> variants;
    openbnet::addAccountVariants(variants, "manual");
    require(variants.empty(), "manual import keeps only its games");
    openbnet::addAccountVariants(variants, "openbnet:Demo");
    openbnet::addAccountVariants(variants, "openbnet:Demo");
    require(variants.size() == 1 && !variants[0].installed && openbnet::product(variants[0]) == "wowf" &&
        gameKey(variants[0]) == "battlenet:wowf", "Forever appears once without a separate entitlement row");
    auto forever = mergeImportedLibrary({}, variants);
    openbnet::apply(forever, {tools, {}, {}, true});
    require(forever.visible.size() == 1 && forever.visible[0].openbnet_managed, "Forever uses the native installer");
    write(manifest, "Active!DEC:1|Product!STRING:0\n1|wow\n1|wowf\n");
    openbnet::apply(forever, {tools, {}, library_folder, true});
    require(forever.visible.size() == 2 && forever.visible[0].installed && forever.visible[1].installed &&
        words(forever.visible[0].play_action).starts_with(L"--play wowf ") &&
        words(forever.visible[1].play_action).starts_with(L"--play wow "), "Retail and Forever can share one folder");
    const auto records = root / "installed/openbnet";
    const auto wow = root / "OpenBNet-wow";
    fs::create_directories(wow);
    Game offered;
    offered.source = GameSource::battlenet; offered.kind = GameKind::store;
    offered.source_id = "WoW"; offered.account_id = "demo"; offered.installed = false;
    offered.name = L"World of Warcraft";
    offered.install_action = {client, {}, {}, ActionKind::open_client};
    auto unsupported = offered;
    unsupported.source_id = "ODIN";
    const auto rescan = [&] {
        StoreLibrary library;
        library.visible = {offered, unsupported};
        openbnet::apply(library, {tools, records, {}, true});
        require(library.visible.size() == 2 && !library.visible[1].openbnet_managed, "unsupported game keeps client");
        return library.visible[0];
    };
    require(rescan().openbnet_managed && !rescan().installed && openbnet::product(offered) == "wow", "local install offered");
    require(!openbnet::remember(records, "wow", wow), "unmanaged folder rejected");
    write(wow / ".launchme-owner", "wow");
    write(wow / ".launchme-incomplete", "wow");
    require(openbnet::remember(records, "wow", wow) && !openbnet::remember(records, "../wow", wow), "managed destination");
    write(wow / ".build.info", "Active!DEC:1|Product!STRING:0\n1|wow\n");
    const auto partial = rescan();
    require(!partial.installed && partial.installation.phase == InstallPhase::paused && !partial.installation.playable, "no early play from build info alone");
    write(wow / ".launchme-ready", "fenris");
    require(!rescan().installation.playable, "marker for another game ignored");
    write(wow / ".launchme-ready", "wow");
    const auto playable = rescan();
    fs::create_directories(wow / "_retail_");
    write(wow / "_retail_/Wow.exe", "fixture");
    write(wow / ".launchme-executable", "_retail_/Wow.exe");
    require(openbnet::installedProgram(playable) == wow / "_retail_/Wow.exe", "partial game shows its executable");
    write(wow / ".launchme-executable", "../OpenBNet helper.exe");
    require(openbnet::installedProgram(playable).empty(), "outside executable ignored");
    write(wow / ".launchme-executable", "_retail_/Missing.exe");
    require(openbnet::installedProgram(playable).empty(), "stale executable ignored");
    require(!playable.installed && playable.installation.playable && primaryGameAction(playable).kind == ActionKind::play &&
            helper(primaryGameAction(playable)) == tools.wstring(), "launch during partial install");
    fs::remove(wow / ".launchme-incomplete");
    const auto finished = rescan();
    require(finished.installed && !finished.installation.active() && primaryGameAction(finished).kind == ActionKind::play, "finished after restart");
    std::cout << "Battle.net schema, readiness, identity, lifecycle, unavailable reads, privacy and source actions passed\n";
    return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
