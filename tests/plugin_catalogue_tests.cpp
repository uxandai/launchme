// The plugin catalogue, what a plugin asks Launchme to fetch, and its mods for emulated games.
#include "../src/plugins/badges.hpp"
#include "../src/plugins/catalogue.hpp"
#include "../src/plugins/game_mods.hpp"
#include "../src/plugins/host_requests.hpp"
#include "../src/platform/file_io.hpp"
#include "../src/platform/hashing.hpp"

#include <fstream>
#include <iostream>

namespace fs = std::filesystem;
using namespace plugins;
namespace {
void write(const fs::path& file, std::string_view text) { fs::create_directories(file.parent_path()); std::ofstream(file, std::ios::binary) << text; }
std::string sum(std::string_view text) { return hashing::bytesHex(hashing::Algorithm::sha256, std::span(reinterpret_cast<const uint8_t*>(text.data()), text.size())); }

// The shop's picture comes from the plugins' own repository, or not at all; the sites are listed for the player.
int pictureCases() {
    const auto entry = [](const std::string& image) {
        const auto list = catalogue::parse(R"({"format":1,"plugins":[{"id":"one","version":"1","name":"Name","image":")" + image + R"(","network":["github.com","api.github.com"]}]})", "linux-x64");
        return list && list->size() == 1 ? list->front() : catalogue::Entry{};
    };
    const std::string good = std::string(catalogue::pictures) + "one/thumbnail.jpg";
    if (entry(good).image != good || entry(good).network.size() != 2) return 100;
    if (!entry("https://example.org/a.jpg").image.empty() || !entry(std::string(catalogue::pictures) + "../../a.jpg").image.empty()) return 101;
    return 0;
}
int badgeCases() {
    const auto answer = [](const char* text) { return badges::parse(*json::parse(text)); };
    if (answer(R"({"message":"no"})")) return 110;
    const auto list = answer(R"({"badges":[{"gameKey":"rom:a","label":"Polskie\ntłumaczenie","tip":"Dostępne"},{"gameKey":"rom:b","label":"PL","installed":true},{"gameKey":"","label":"x"},{"gameKey":"rom:c","label":""}]})");
    if (!list || list->size() != 2 || list->at("rom:a").label != L"Polskie tłumaczenie" || !list->at("rom:b").installed) return 111;
    // Told once; what the game had already is no news, and neither is one that goes and comes back.
    badges::Known known;
    if (badges::receive(known, *list) != std::vector<std::string>{"rom:a"} || !known.asked) return 112;
    if (!badges::receive(known, *list).empty()) return 113;
    badges::receive(known, {});
    auto more = *list; more["rom:d"] = {L"PL", {}, false};
    if (badges::receive(known, more) != std::vector<std::string>{"rom:d"}) return 114;
    const auto back = badges::read(badges::write({{"test.one", known}}));
    if (back.size() != 1 || back.at("test.one").badges != known.badges || back.at("test.one").told != known.told || !back.at("test.one").asked) return 115;
    if (!badges::read("broken").empty()) return 116;
    // SDK 4: lists of games, each game once; a list without a proper id or a title is left out.
    known.collections = badges::parseCollections(*json::parse(R"({"collections":[{"id":"want","title":"Chcę\nzagrać","icon":"bookmark","games":["a","b","a",""]},{"id":"want","title":"Twice"},{"id":"a/b","title":"Path"},{"id":"done","title":""},{"id":"none","title":"Empty","icon":"unheard-of"}]})"));
    if (known.collections.size() != 2 || known.collections[0].title != L"Chcę zagrać" || known.collections[0].games != std::vector<std::string>{"a", "b"}) return 117;
    if (badges::read(badges::write({{"test.one", known}})).at("test.one").collections != known.collections) return 118;
    if (known.collections[0].icon != "bookmark" || !known.collections[1].icon.empty() || !plugins::icons::find("play") || plugins::icons::find("")) return 120;
    Game played; played.name = L"A"; played.last_played = 1700000000;
    const auto sent = [&](int sdk) { return json::parse(plugins::gameJson(played, sdk)); };
    if (sent(3)->get("lastPlayed") || !sent(4)->get("lastPlayed") || sent(4)->get("lastPlayed")->numeric != 1700000000) return 119;
    return 0;
}
int catalogueCases(const fs::path& root) {
    const std::string zip = "the package";
    const auto entry = [&](const std::string& id, const std::string& url, const std::string& digest, int sdk = 2) {
        return R"({"id":")" + id + R"(","version":"1.2.0","sdk":)" + std::to_string(sdk) + R"(,"name":"Name","description":{"pl":"Opis","en":"Text"},"author":"Author","homepage":"https://example.org/a",)" +
               R"("languages":["pl"],"credits":[{"name":"Project","url":"https://example.org/p"},{"name":"Bad","url":"javascript:x"}],"packages":{"linux-x64":{"url":")" + url + R"(","sha256":")" + digest +
               R"(","size":)" + std::to_string(zip.size()) + "}}}";
    };
    const std::string good = std::string(catalogue::packages) + "packages-1/a-linux-x64.zip";
    const auto document = R"({"format":1,"plugins":[)" + entry("one", good, sum(zip)) + "," + entry("one", good, sum(zip)) + "," + entry("two", "https://example.org/a.zip", sum(zip)) + "," +
                          entry("Bad ID", good, sum(zip)) + "," + entry("later", good, sum(zip), 9) + "]}";
    const auto list = catalogue::parse(document, "linux-x64");
    if (!list || list->size() != 3) return 1; // Once each, and none with a broken ID.
    const auto& one = list->front();
    if (!one.usable() || one.credits.size() != 1 || one.languages != std::vector<std::string>{"pl"} || one.name.en != L"Name" || one.description.pl != L"Opis") return 2;
    if ((*list)[1].usable() || (*list)[2].usable()) return 3; // Another site's package; made for a later Launchme.
    if (catalogue::parse(document, "windows-x64")->front().usable() || one.systems != std::vector<std::wstring>{L"Linux"}) return 4;
    if (catalogue::parse("nothing") || catalogue::parse(R"({"format":2,"plugins":[]})")) return 5;
    if (!catalogue::newer("1.10.0", "1.9.2") || catalogue::newer("1.0", "1.0.0") || catalogue::newer("1.0.0", "1.0.1") || catalogue::newer("abc", "1")) return 6;
    const auto file = root / "download" / "a.zip";
    const auto gives = [](std::string text) { return [text](const std::wstring&, const fs::path& to, uint64_t) { std::ofstream(to, std::ios::binary) << text; return true; }; };
    if (catalogue::download(one, file, gives(zip)) != catalogue::Error::none || file_io::readText(file, 100) != zip) return 7;
    if (catalogue::download(one, file, gives("the packagE")) != catalogue::Error::changed || fs::exists(file)) return 8;
    if (catalogue::download(one, file, [](const std::wstring&, const fs::path&, uint64_t) { return false; }) != catalogue::Error::network) return 9;
    return 0;
}

int requestCases(const fs::path& root) {
    using namespace host_requests;
    const std::vector<std::string> hosts{"github.com"};
    for (const auto* url : {"https://github.com/a", "https://api.github.com/x?y"}) if (!allowed(url, hosts)) return 20;
    for (const auto* url : {"http://github.com/a", "https://notgithub.com/", "https://github.com.example.org/", "https://github.com@example.org/", "https://github.com:81/", "https://github.com/a b", "https:///x"})
        if (allowed(url, hosts)) return 21;
    Manifest manifest; manifest.network = hosts;
    const auto response = [](const std::string& items) { return *json::parse(R"({"status":"Working","state":{"step":2},"requests":[)" + items + "]}"); };
    const auto refused = [&](const std::string& items) { try { parse(response(items), manifest); return false; } catch (const std::exception&) { return true; } };
    if (!refused(R"({"id":"a","url":"https://example.org/"})") || !refused(R"({"id":"a","url":"https://github.com/a","file":"../x"})") || !refused(R"({"id":"a","url":"https://github.com/a","file":"b/x"})") ||
        !refused("") || !refused(R"({"id":"a","url":"https://github.com/a"},{"id":"a","url":"https://github.com/b"})") || !refused(R"({"id":"a","url":"https://github.com/a","body":"x"})")) return 22;
    if (!parse(*json::parse(R"({"page":{}})"), manifest).empty()) return 23;
    const std::string bytes = "file bytes";
    const auto batch = parse(response(R"({"id":"list","url":"https://github.com/list"},{"id":"pack","url":"https://github.com/pack","file":"pack.bin","size":10,"sha256":")" + sum(bytes) + R"("})"), manifest);
    if (batch.requests.size() != 2 || batch.status != L"Working") return 24;
    std::string sent = bytes;
    Transport transport;
    transport.text = [](const Request&) { return std::pair{200, std::string("hello")}; };
    transport.file = [&](const Request&, const fs::path& to, const std::function<void(uint64_t)>& arrived) { std::ofstream(to, std::ios::binary) << sent; arrived(sent.size()); return true; };
    uint64_t now = 0, whole = 0;
    const auto data = root / "data";
    fs::create_directories(data);
    const auto answers = perform(batch, data, transport, [&](uint64_t a, uint64_t b) { now = a; whole = b; });
    if (answers.elements.size() != 2 || !wire::field(answers.elements[0], "ok").flag || wire::text(answers.elements[0], "body") != "hello" || !wire::field(answers.elements[1], "ok").flag ||
        file_io::readText(data / "pack.bin", 100) != bytes || now != 10 || whole != 10) return 25;
    sent = "file Bytes"; // The same size, another content.
    if (wire::field(perform(batch, data, transport).elements[1], "ok").flag || fs::exists(data / "pack.bin")) return 26;
    return 0;
}

int modCases(const fs::path& root) {
    using namespace game_mods;
    emulator_mods::Profile profile;
    profile.format = emulator_mods::Format::yuzu; profile.serial = L"0100000000010000"; profile.folder = root / "load" / "0100000000010000";
    auto here = place(profile, "one");
    if (!here.ready() || here.title_id != "0100000000010000" || !here.mods.empty()) return 40;
    const auto prepared = root / "prepared";
    if (install(here, "one", {"Mod", "1"}, prepared) != game_mods::Error::empty) return 41;
    write(prepared / "romfs" / "a.bin", "first");
    if (install(here, "one", {"Mod", "1"}, prepared) != game_mods::Error::none || file_io::readText(profile.folder / "Mod" / "romfs" / "a.bin", 20) != "first") return 42;
    here = place(profile, "one");
    if (here.mods.size() != 1 || here.mods[0].version != "1" || !place(profile, "two").mods.empty()) return 43;
    fs::remove_all(prepared); write(prepared / "romfs" / "b.bin", "second");
    if (install(here, "one", {"Mod", "2"}, prepared) != game_mods::Error::none || fs::exists(profile.folder / "Mod" / "romfs" / "a.bin") || place(profile, "one").mods[0].version != "2") return 44;
    // The player's own mod, or another plugin's, stays.
    write(profile.folder / "Mine" / "romfs" / "c.bin", "mine");
    if (install(here, "one", {"Mine", "1"}, prepared) != game_mods::Error::taken || remove(here, "one", "Mine") != game_mods::Error::taken || remove(here, "two", "Mod") != game_mods::Error::taken) return 45;
    if (install(here, "one", {"../x", "1"}, prepared) != game_mods::Error::no_place || safeName(".x") || safeName("a/b") || !safeName("NXTranslate 2")) return 46;
    if (remove(here, "one", "Mod") != game_mods::Error::none || fs::exists(profile.folder / "Mod") || !fs::exists(profile.folder / "Mine")) return 47;
    for (const auto& item : fs::directory_iterator(profile.folder)) if (item.path().filename().string().starts_with(".")) return 48; // Nothing left behind.
    profile.format = emulator_mods::Format::cemu;
    return place(profile, "one").ready() ? 49 : 0;
}
} // namespace

int main() {
    const auto root = fs::temp_directory_path() / "launchme_plugin_catalogue_tests";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root);
    int failed = catalogueCases(root);
    if (!failed) failed = pictureCases();
    if (!failed) failed = badgeCases();
    if (!failed) failed = requestCases(root);
    if (!failed) failed = modCases(root);
    fs::remove_all(root, ec);
    std::cout << (failed ? "failed at " + std::to_string(failed) : std::string("plugin_catalogue passed")) << '\n';
    return failed;
}
