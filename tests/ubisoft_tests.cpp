#include "../src/library/pc_platforms.hpp"
#include "../src/library/ubisoft.hpp"
#include "../src/library/ubisoft_vdat.hpp"
#include "../src/platform/password_crypto.hpp"
#include <Windows.h>
#ifdef _WIN32
#include "../src/platform/protected_file.hpp"
#else
#include "../src/library/launch_options_store.hpp"
#include "../src/library/ubisoft_prefix.hpp"
#endif
#include <fstream>
#include <iostream>

namespace {
int failures = 0;
void check(bool condition, const char* what) {
    if (!condition) { std::cerr << "FAILED: " << what << '\n'; ++failures; }
}
std::string varint(uint64_t value) {
    std::string result;
    do { result += static_cast<char>((value & 127) | (value > 127 ? 128 : 0)); value >>= 7; } while (value);
    return result;
}
std::string number(unsigned field, uint64_t value) { return varint(field << 3) + varint(value); }
std::string bytes(unsigned field, const std::string& value) { return varint((field << 3) | 2) + varint(value.size()) + value; }
std::string u32(uint32_t value) { return std::string(reinterpret_cast<const char*>(&value), 4); }
// Client layout: <u32 signature size><signature><u32 payload size><payload>.
std::string ownershipFile(const std::string& payload) { return u32(256) + std::string(256, '\x5a') + u32(static_cast<uint32_t>(payload.size())) + payload; }

std::string fromHex(std::string_view text) {
    std::string result;
    const auto digit = [](char ch) { return ch >= 'a' ? ch - 'a' + 10 : ch - '0'; };
    for (size_t i = 0; i + 1 < text.size(); i += 2) result += static_cast<char>(digit(text[i]) * 16 + digit(text[i + 1]));
    return result;
}
const std::string key_id = "0123456789abcdef0123456789abcdef";
std::string vaultKey() { std::string key; for (int i = 0; i < 32; ++i) key += static_cast<char>(i * 7 + 3); return key; }
// The client's envelope (ubisoft_vdat.hpp) around `plain`.
std::string vdatFile(const std::string& plain, const std::string& id = key_id, const std::string& key = vaultKey(), unsigned version = 1) {
    const std::string nonce(12, '\x09');
    const auto sealed = password_crypto::aesGcmEncrypt(reinterpret_cast<const uint8_t*>(key.data()), reinterpret_cast<const uint8_t*>(nonce.data()), plain);
    if (!sealed) return {};
    const auto header = number(1, version) + bytes(2, number(1, 1) + bytes(2, id) + bytes(3, nonce) + bytes(4, sealed->substr(plain.size()))) + bytes(3, "");
    return bytes(1, bytes(1, header) + bytes(2, sealed->substr(0, plain.size())));
}
// vaultKey() sealed by Wine for "steamuser", and a file under it: the known answers of Heronite's tests (MIT,
// https://github.com/RafaelGoulartB/Heronite/pull/615), written there with another implementation.
[[maybe_unused]] const std::string wine_blob = fromHex(
    "0100000057696e652043727970743332206f6b000100000057696e652043727970743332206f6b000000000002000000000003660000a80000001000"
    "000057696e652043727970743332206f6b000000000004800000a000000010000000a0a1a2a3a4a5a6a7a8a9aaabacadaeaf28000000879c5f823ad4"
    "fd0b3f7dfb3fb0aeba8d7f112e87f7bd557f11a88b367febd2e0bb7cd5008f5ed9f81400000064b5168088b6692cfd749ab0b699a8b5b225189b");
const std::string known_vdat = fromHex(
    "0a680a4a080112440801122030313233343536373839616263646566303132333435363738396162636465661a0c101112131415161718191a1b2210"
    "5abb15630cd7cd79bf0a220352f04fcf1a00121ad6e1a1bf14e13186f3c44f286753a02d7f95e92d6056347c65b4");

const std::string uuid_a = "aaaaaaaa-1111-4222-8333-444444444444";
const std::string uuid_b = "bbbbbbbb-1111-4222-8333-444444444444";
const std::string cd_key = "SECRET-CDKEY-0001";

std::string fixturePayload() {
    return bytes(1, number(1, 1234) + number(2, 1234) + bytes(4, cd_key) + number(6, 0) + bytes(19, "AAAAAAAA-1111-4222-8333-444444444444")) +
        bytes(1, number(1, 1235) + number(2, 1235) + number(6, 1)) +           // add-on of 1234
        bytes(1, number(1, 5555) + number(6, 0) + bytes(19, uuid_b)) +
        bytes(1, number(1, 77) + number(6, 0)) +                                // no catalogue UUID
        bytes(1, number(1, 1234) + number(6, 0)) +                              // duplicate
        number(2, 1234) + number(2, 1235) + number(2, 5555);
}
std::string recentlyPlayed() {
    const auto entry = [](uint64_t id, uint64_t time) { return bytes(1, number(1, id) + number(2, 0) + number(3, time)); };
    return bytes(1, "") + bytes(2, "") + bytes(4, entry(1234, 1786093268) + entry(5555, 1700000000) + entry(9, 12));
}
void write(const std::filesystem::path& file, const std::string& content) {
    std::filesystem::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary | std::ios::trunc) << content;
}
}

int main() {
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / (L"launchme-ubisoft-tests-" + std::to_wstring(GetCurrentProcessId()));
    struct Cleanup { fs::path path; ~Cleanup() { std::error_code ec; fs::remove_all(path, ec); } } cleanup{root};

    // Ownership: base games only, UUIDs normalised, CD keys never surface, duplicates collapse.
    const auto owned = ubisoft::parseOwnership(ownershipFile(fixturePayload()));
    check(owned && owned->size() == 3, "three base products");
    if (owned && owned->size() == 3) {
        check((*owned)[0].id == "1234" && (*owned)[0].uuid == uuid_a, "UUID lowercased");
        check((*owned)[1].id == "5555" && (*owned)[1].uuid == uuid_b, "second product");
        check((*owned)[2].id == "77" && (*owned)[2].uuid.empty(), "product without UUID");
        for (const auto& product : *owned) check(product.id.find("SECRET") == std::string::npos && product.uuid.find("SECRET") == std::string::npos, "no CD key");
    }
    auto torn = ownershipFile(fixturePayload());
    check(!ubisoft::parseOwnership(torn.substr(0, torn.size() - 3)), "truncated file is unavailable");
    check(!ubisoft::parseOwnership(u32(256) + std::string(256, 0) + u32(5) + "\x0a\x10"), "size mismatch rejected");
    check(!ubisoft::parseOwnership(ownershipFile(bytes(1, "\x08"))), "malformed record rejected");
    check(ubisoft::parseOwnership(ownershipFile(""))->empty(), "empty account is an empty list");

    const auto played = ubisoft::parseRecentlyPlayed(recentlyPlayed());
    check(played.size() == 2 && played.at("1234") == 1786093268 && played.at("5555") == 1700000000, "recently played, bogus time dropped");
    check(ubisoft::parseRecentlyPlayed("\xff\xff").empty(), "malformed settings ignored");

    // The newest account file wins; files that are not account GUIDs are ignored.
    const auto old_cache = root / "old-client" / "cache", cache = root / "appdata" / "cache";
    const std::string old_account = "11111111-2222-4333-8444-555555555555", account = "99999999-2222-4333-8444-555555555555";
    write(old_cache / "ownership" / old_account, ownershipFile(bytes(1, number(1, 4242) + number(6, 0))));
    write(cache / "ownership" / account, ownershipFile(fixturePayload()));
    write(cache / "ownership" / "not-an-account", ownershipFile(bytes(1, number(1, 1) + number(6, 0))));
    write(cache / "settings" / account, recentlyPlayed());
    const auto now = fs::file_time_type::clock::now();
    fs::last_write_time(old_cache / "ownership" / old_account, now - std::chrono::hours(48));
    fs::last_write_time(cache / "ownership" / account, now - std::chrono::hours(1));
    fs::last_write_time(cache / "ownership" / "not-an-account", now);
    auto read = ubisoft::readAccount({old_cache, cache});
    check(read && read->id == account && read->products.size() == 3 && read->last_played.size() == 2, "newest account and its settings");
    check(!ubisoft::readAccount({root / "missing"}), "no client cache");
    fs::last_write_time(old_cache / "ownership" / old_account, now);
    read = ubisoft::readAccount({old_cache, cache});
    check(read && read->id == old_account && read->products.size() == 1 && read->last_played.empty(), "account switch follows the newest file");
    write(old_cache / "ownership" / old_account, "torn");
    fs::last_write_time(old_cache / "ownership" / old_account, now);
    check(!ubisoft::readAccount({old_cache, cache}), "unreadable newest account never falls back to another account");
    fs::remove(old_cache / "ownership" / old_account);

    // Titles: cache file, public catalogues and the lookup order (UUID first).
    const auto names = ubisoft::parseNames("aaaaaaaa-1111-4222-8333-444444444444\tOwned Fixture\n5555\tBy ID\nbad key\tX\n77\t\x01" "control\n");
    check(names.size() == 2 && names.at(uuid_a) == L"Owned Fixture", "names cache parsed strictly");
    check(ubisoft::parseNames(ubisoft::serializeNames(names)) == names, "names cache round trip");
    const auto catalog = ubisoft::parseUuidCatalog(R"({"games":{")" + uuid_b + R"(":{"name":"Catalogue Game\u00ae"},"not-a-uuid":{"name":"X"}}})");
    check(catalog.size() == 1 && catalog.at(uuid_b) == L"Catalogue Game", "UUID catalogue, trademark removed");
    const auto list = ubisoft::parseIdList("\xef\xbb\xbf" "1, Example\r\n77, Far Cry\xc2\xae 3\n77, Far Cry 3 QC\n012, Leading zero\nnope\n");
    check(list.size() == 2 && list.at("77") == L"Far Cry 3", "ID list: first row wins, canonical IDs only");
    check(ubisoft::title(names, {"5555", uuid_b}) == L"By ID" && ubisoft::title(catalog, {"5555", uuid_b}) == L"Catalogue Game", "UUID preferred over ID");
    const auto missing = ubisoft::unnamed(names, *owned);
    check(missing.size() == 1 && missing[0].id == "77", "only unnamed products are requested");

    // Library: installed product keeps precedence, owned ones get uplay:// actions and account membership.
    write(root / "launchme" / "names.tsv", ubisoft::serializeNames({{uuid_a, L"Owned Fixture"}, {uuid_b, L"Library Fixture"}}));
    const auto installed = root / "games" / "Fixture";
    fs::create_directories(installed);
    PcDiscovery input;
    input.ubisoft_caches = {old_cache, cache};
    input.ubisoft_names = root / "launchme" / "names.tsv";
    input.installs.push_back({GameSource::ubisoft, "1234", {}, installed});
    const auto library = mergePcLibraries(scanNativePcLibraries(input), root / "catalogs");
    check(library.ubisoft_account && library.ubisoft_unnamed.size() == 1 && library.ubisoft_unnamed[0].first == "77" &&
          library.ubisoft_unnamed[0].second.empty(), "account flag and unnamed products survive the merge");
    check(library.visible.size() == 2, "installed + owned, unnamed hidden");
    for (const auto& game : library.visible) {
        check(game.source == GameSource::ubisoft && game.kind == GameKind::store && !game.app_id, "Ubisoft store game");
        if (game.source_id == "1234") {
            check(game.installed && game.name == L"Owned Fixture" && game.account_id.empty(), "local install titled from the catalogue");
            check(game.last_played == 1786093268 && game.play_action->target == L"uplay://launch/1234/0", "installed game plays via the client");
        } else {
            check(game.source_id == "5555" && !game.installed && game.name == L"Library Fixture" && game.account_id == account, "owned product");
            check(game.install_action->target == L"uplay://install/5555" && game.install_action->kind == ActionKind::install, "install through Ubisoft Connect");
            check(primaryGameAction(game).target == L"uplay://install/5555" && game.last_played == 1700000000, "primary action installs");
        }
    }
    input.ubisoft_caches = {root / "missing"};
    const auto without = scanNativePcLibraries(input);
    check(!without.ubisoft_account && without.visible.size() == 1 && without.ubisoft_unnamed.empty(), "without the client cache only installations remain");

    // Version 175 and later: the same data encrypted, the key beside the cache.
    const auto envelope = ubisoft_vdat::parse(known_vdat);
    check(envelope && envelope->key_id == key_id && ubisoft_vdat::decrypt(*envelope, vaultKey()) == "heronite vdat known answer", "known encrypted file");
    check(envelope && !ubisoft_vdat::decrypt(*envelope, std::string(32, 'x')) && !ubisoft_vdat::decrypt(*envelope, "short"), "another key opens nothing");
    check(!ubisoft_vdat::parse(known_vdat.substr(0, known_vdat.size() - 4)) && !ubisoft_vdat::parse(ownershipFile(fixturePayload())) && !ubisoft_vdat::parse(""), "not an encrypted file");
    check(!ubisoft_vdat::parse(vdatFile("x", "../../../../../../../../etc/passwd")) && !ubisoft_vdat::parse(vdatFile("x", key_id, vaultKey(), 2)), "a key ID is no path; unknown version");
    const auto game_folder = root / "prefix" / "drive_c" / "Program Files (x86)" / "Ubisoft" / "Ubisoft Game Launcher";
    const auto client_folder = root / "prefix" / "drive_c" / "users" / "steamuser" / "AppData" / "Local" / "Ubisoft Game Launcher";
    const auto vault = client_folder / "cache";
#ifdef _WIN32
    fs::create_directories(client_folder / "store");
    check(protected_file::write(client_folder / "store" / (key_id + ".bin"), vaultKey(), L"test"), "key sealed for this user");
#else
    write(client_folder / "store" / (key_id + ".bin"), wine_blob);
    check(ubisoft_vdat::wineUnprotect(wine_blob, {"other", "steamuser"}) == vaultKey(), "Wine's sealed key");
    check(!ubisoft_vdat::wineUnprotect(wine_blob, {"other"}) && !ubisoft_vdat::wineUnprotect(wine_blob.substr(0, 90), {"steamuser"}) &&
          !ubisoft_vdat::wineUnprotect("", {"steamuser"}), "another user's or a torn key");
#endif
    write(vault / "ownership" / (account + ".vdat"), vdatFile(fixturePayload()));
    write(vault / "ownership" / account, ownershipFile(bytes(1, number(1, 4242) + number(6, 0)))); // Left behind, and newer by its date.
    fs::last_write_time(vault / "ownership" / (account + ".vdat"), now - std::chrono::hours(1));
    write(vault / "settings" / (account + ".vdat"), vdatFile(recentlyPlayed()));
    const std::string configuration = bytes(1, number(1, 77) + bytes(3, "version: 2.0\nroot:\n  name: l1\n  thumb_image: 52fbec0acc65df17878df15abeff2f19.jpg\n"
                                                "localizations:\n  default:\n    l1: \"Client Fixture\"\n  de-DE:\n    l1: Anders\n")) +
        bytes(1, number(1, 78) + bytes(3, "root:\n  name: l1\n")) + bytes(1, number(1, 79) + bytes(3, "root:\r\n  name: 'Plain'\r\n  addons:\r\n    name: DLC\r\n"));
    write(vault / "configuration" / "configurations.vdat", vdatFile(configuration));
    bool unreadable = true;
    read = ubisoft::readAccount({vault}, &unreadable);
    check(read && !unreadable && read->id == account && read->products.size() == 3 && read->last_played.size() == 2, "encrypted account wins over the old plain file");
    const auto client_art = ubisoft::readConfigurations({vault});
    check(client_art.size() == 2 && client_art.at("77").name == L"Client Fixture" && !client_art.at("77").thumb.empty() && client_art.at("79").name == L"Plain", "titles from the client");
    input.ubisoft_caches = {vault};
    const auto modern = scanNativePcLibraries(input);
    const auto named = std::find_if(modern.visible.begin(), modern.visible.end(), [](const Game& game) { return game.source_id == "77"; });
    check(modern.ubisoft_account && modern.visible.size() == 3 && modern.ubisoft_unnamed.empty() && named != modern.visible.end() && named->name == L"Client Fixture",
          "the client's own title fills in for the catalogue");
#ifndef _WIN32
    // The client in a prefix: games from its registry, started through it there.
    write(game_folder / "UbisoftConnect.exe", "client");
    fs::create_directories(game_folder / "games" / "Fixture");
    write(root / "prefix" / "system.reg", "WINE REGISTRY Version 2\n\n[Software\\\\Wow6432Node\\\\Ubisoft\\\\Launcher\\\\Installs\\\\1234] 1766400000\n#time=1\n"
        "\"InstallDir\"=\"C:/Program Files (x86)/Ubisoft/Ubisoft Game Launcher/games/Fixture/\"\n\"Language\"=\"en-US\"\n\n"
        "[Software\\\\Wow6432Node\\\\Ubisoft\\\\Launcher\\\\Installs\\\\5a] 1\n\"InstallDir\"=\"C:/x\"\n\n[Software\\\\Ubisoft\\\\Launcher\\\\Installs\\\\9]\n\"InstallDir\"=\"D:\\\\Games\\\\Nine\"\n");
    const auto prefix_client = ubisoft::prefixClient({root / "missing", root / "prefix"});
    check(prefix_client.program == game_folder / "UbisoftConnect.exe" && prefix_client.caches.size() == 2 && prefix_client.caches[0] == vault, "client found in its prefix");
    check(prefix_client.installs.size() == 1 && prefix_client.installs[0].first == "1234", "installed games of the prefix");
    const auto entries = ubisoft::registryInstalls("[Software\\\\Ubisoft\\\\Launcher\\\\Installs\\\\9]\n\"InstallDir\"=\"D:\\\\Games\\\\Nine\"\n");
    check(entries.size() == 1 && entries[0].second == "D:\\Games\\Nine", "registry escapes");
    PcDiscovery linux_input;
    linux_input.clients = {{GameSource::ubisoft, prefix_client.program}};
    linux_input.ubisoft_caches = prefix_client.caches;
    linux_input.ubisoft_names = input.ubisoft_names;
    for (const auto& [id, folder] : prefix_client.installs) linux_input.installs.push_back({GameSource::ubisoft, id, {}, folder});
    const auto prefix_library = scanNativePcLibraries(linux_input);
    check(prefix_library.visible.size() == 3, "the prefix's library");
    for (const auto& game : prefix_library.visible) {
        const auto action = primaryGameAction(game);
        check(action.target == prefix_client.program.wstring() && action.arguments == (game.source_id == "1234" ? L"uplay://launch/1234/0" : L"uplay://install/" + std::wstring(game.source_id.begin(), game.source_id.end())),
              "started through the client");
    }
    check(launch_options_store::programPrefix(prefix_client.program) == root / "prefix" && launch_options_store::programPrefix(root / "game.exe").empty(), "the program's own prefix");
#endif
    fs::remove(client_folder / "store" / (key_id + ".bin"));
    check(!ubisoft::readAccount({vault}, &unreadable) && unreadable && ubisoft::readConfigurations({vault}).empty(), "without its key the account is unreadable");
    check(scanNativePcLibraries(input).ubisoft_unreadable, "the library says so");

    if (failures) return 1;
    std::cout << "Ubisoft Connect ownership cache, recently played, titles and library merge passed\n";
    return 0;
}
