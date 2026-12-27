// Cloud saves of GOG and Epic (src/store/cloud_saves.hpp, gog_cloud_saves.hpp) against a made-up cloud and Legendary:
// two computers, conflicts, an empty side, a transfer cut short.
#include "../src/store/gog_cloud_saves.hpp"
#include "../src/platform/file_io.hpp"
#include "../src/platform/hashing.hpp"
#include "../src/platform/text_encoding.hpp"

#include <fstream>
#include <iostream>

namespace fs = std::filesystem;
using namespace cloud_saves;
#define CHECK(condition) do { if (!(condition)) { std::cerr << __LINE__ << ": " #condition "\n"; return 1; } } while (false)

namespace {
void put(const fs::path& file, std::string_view text) { fs::create_directories(file.parent_path()); std::ofstream(file, std::ios::binary) << text; }
std::string get(const fs::path& file) { return file_io::readText(file, 1 << 20); }
std::string md5(const std::string& text) { return hashing::bytesHex(hashing::Algorithm::md5, {reinterpret_cast<const uint8_t*>(text.data()), text.size()}); }

struct Cloud {
    struct Object { std::string body; int64_t time; };
    std::map<std::string, Object> objects; // Name -> the gzipped bytes.
    int puts = 0, gets = 0, deletes = 0, fail_after = -1;
    bool offline = false, decodes = false;
    HttpResponse operator()(const wchar_t* method_text, const std::wstring& url_text, const std::wstring& headers, const std::string* body) {
        const auto method = text_encoding::utf8(method_text), url = text_encoding::utf8(url_text);
        const std::string base = "https://cloudstorage.gog.com/v1/7/55";
        HttpResponse response;
        if (offline) return response;
        if (!url.starts_with(base) || headers.find(L"Authorization: Bearer secret\r\n") == headers.npos) { response.status = 403; return response; }
        if (url == base) {
            if (objects.empty()) { response.status = 404; return response; }
            std::string text = "[";
            for (const auto& [name, object] : objects)
                text += (text.size() > 1 ? "," : "") + std::string("{\"name\":\"") + name + "\",\"hash\":\"" + md5(object.body) + "\",\"last_modified\":\"" + gog_cloud::isoTime(object.time) + "\"}";
            text += "]";
            response.status = 200; response.body.assign(text.begin(), text.end());
            return response;
        }
        auto name = url.substr(base.size() + 1);
        for (size_t at; (at = name.find("%20")) != name.npos;) name.replace(at, 3, " ");
        if (fail_after == 0) return response;
        if (fail_after > 0) --fail_after;
        if (method == "PUT") { ++puts; objects[name] = {*body, 1000 + puts}; response.status = 201; }
        else if (method == "DELETE") { ++deletes; response.status = objects.erase(name) ? 204 : 404; }
        else {
            ++gets;
            const auto found = objects.find(name);
            if (found == objects.end()) { response.status = 404; return response; }
            response.status = 200;
            const auto bytes = decodes ? *gog_cloud::gunzip(found->second.body) : found->second.body;
            response.body.assign(bytes.begin(), bytes.end());
            response.object_time = text_encoding::wide(gog_cloud::isoTime(found->second.time));
        }
        return response;
    }
};
}

int main() {
    const auto root = fs::temp_directory_path() / "launchme-cloud-saves-tests";
    fs::remove_all(root); fs::create_directories(root);
    const auto never = [] { return false; };

    // ---- gzip, times, names ----
    const std::string sample(5000, 'x');
    const auto packed = gog_cloud::gzip({reinterpret_cast<const uint8_t*>(sample.data()), sample.size()});
    CHECK(packed.size() < 200 && gog_cloud::gunzip(packed) == sample);
    CHECK(gog_cloud::gunzip(gog_cloud::gzip({})) == std::string{});
    auto broken = packed; broken[20] ^= 1;
    CHECK(!gog_cloud::gunzip(broken) && !gog_cloud::gunzip("not gzip at all, but long enough"));
    CHECK(gog_cloud::parseTime("1970-01-02T00:00:00+00:00") == 86400 && gog_cloud::parseTime("1970-01-02T02:00:00.123456+02:00") == 86400);
    CHECK(gog_cloud::parseTime("1970-01-02T00:00:00Z") == 86400 && !gog_cloud::parseTime("yesterday"));
    CHECK(gog_cloud::isoTime(86400 + 3661) == "1970-01-02T01:01:01+00:00");
    CHECK(safeRelative("saves/slot 1.dat") && !safeRelative("../x") && !safeRelative("a/../b") && !safeRelative("/a") && !safeRelative("a//b") && !safeRelative("C:x") && !safeRelative("a\\b") && !safeRelative("a/"));

    // ---- Save locations ----
    const auto prefix = root / "prefix";
    const auto user = prefix / "drive_c" / "users" / "steamuser";
    fs::create_directories(user / "AppData" / "Local"); fs::create_directories(user / "AppData" / "Roaming"); fs::create_directories(user / "Documents");
    fs::create_directories(user / "Saved Games" / "MyGame");
    const auto folders = prefixFolders(root / "game", prefix);
    CHECK(folders.windows && folders.home == user);
    CHECK(gogLocation("<?DOCUMENTS?>/My Games/Thing", folders) == user / "Documents" / "My Games" / "Thing");
    CHECK(gogLocation("<?SAVED_GAMES?>\\mygame\\", folders) == user / "Saved Games" / (fs::exists(user / "saved games" / "mygame") ? "mygame" : "MyGame"));
    CHECK(gogLocation("<?DOCUMENTS?>", folders).empty() && gogLocation("<?UNKNOWN?>/x", folders).empty() && gogLocation("<?DOCUMENTS?>/..", folders).empty());
    CHECK(epicLocation("{AppData}/../Roaming/Game/{EpicID}", folders, "abc") == user / "AppData" / "Roaming" / "Game" / "abc");
    CHECK(epicLocation("{UserDir}/x/{EpicId}/", folders, "abc") == user / "Documents" / "x" / "abc" && epicLocation("{Nothing}/x", folders, "abc").empty());
    CHECK(epicLocation("{InstallDir}", folders, "abc").empty());
    CHECK(epicLocation("{InstallDir}/../unrelated", folders, "abc").empty());

    // ---- GOG: two computers ----
    Cloud cloud;
    const gog_cloud::Send send = [&](const wchar_t* m, const std::wstring& u, const std::wstring& h, const std::string* b) { return cloud(m, u, h, b); };
    int backups = 0, undone = 0; bool can_copy = true;
    const auto computer = [&](const char* name) {
        gog_cloud::Request r;
        r.user = "7"; r.token = "secret"; r.game = {"55", "abc", {{"saves", "<?INSTALL?>/Saves"}}, true};
        r.folders.install = root / name; r.state = root / (std::string(name) + ".state");
        r.safety = {[&](const std::vector<fs::path>&) { ++backups; return can_copy; }, [&] { ++undone; }};
        return r;
    };
    auto a = computer("a"), b = computer("b");
    const auto slot = [&](const char* pc, const char* file) { return root / pc / "Saves" / file; };
    CHECK(gog_cloud::sync(a, send, never).outcome == Outcome::synced); // Nothing anywhere.
    put(slot("a", "slot 1.dat"), "one"); put(slot("a", "sub/deep.dat"), "deep");
    auto result = gog_cloud::sync(a, send, never);
    CHECK(result.outcome == Outcome::uploaded && result.files == 2 && cloud.objects.contains("saves/slot 1.dat"));
    cloud = {}; fs::remove(a.state);
    fs::rename(slot("a", "slot 1.dat"), slot("a", "slot1.dat"));
    CHECK(gog_cloud::sync(a, send, never).outcome == Outcome::uploaded && cloud.objects.size() == 2);
    CHECK(gog_cloud::sync(a, send, never).outcome == Outcome::synced && cloud.puts == 2);
    result = gog_cloud::sync(b, send, never);
    CHECK(result.outcome == Outcome::downloaded && result.files == 2 && backups == 0 && get(slot("b", "slot1.dat")) == "one" && get(slot("b", "sub/deep.dat")) == "deep");
    CHECK(fileTime(slot("b", "slot1.dat")) > 0 && fileTime(slot("b", "slot1.dat")) < 2000);
    CHECK(!fs::exists(root / "b.state.staging"));
    // Played on B: only what changed goes up; A takes it after a copy of its own.
    put(slot("b", "slot1.dat"), "two");
    result = gog_cloud::sync(b, send, never);
    CHECK(result.outcome == Outcome::uploaded && result.files == 1);
    cloud.decodes = true; // A transport that unpacks by itself.
    result = gog_cloud::sync(a, send, never);
    CHECK(result.outcome == Outcome::downloaded && result.files == 1 && backups == 1 && get(slot("a", "slot1.dat")) == "two");
    cloud.decodes = false;
    // Without a copy nothing here is replaced; cut short neither.
    put(slot("b", "slot1.dat"), "three"); put(slot("b", "slot2.dat"), "new"); CHECK(gog_cloud::sync(b, send, never).outcome == Outcome::uploaded);
    can_copy = false; CHECK(gog_cloud::sync(a, send, never).outcome == Outcome::failed && get(slot("a", "slot1.dat")) == "two" && !fs::exists(slot("a", "slot2.dat")));
    can_copy = true; cloud.fail_after = 1;
    CHECK(gog_cloud::sync(a, send, never).outcome == Outcome::unreachable && get(slot("a", "slot1.dat")) == "two" && !fs::exists(slot("a", "slot2.dat")));
    cloud.fail_after = -1; CHECK(gog_cloud::sync(a, send, never).outcome == Outcome::downloaded && get(slot("a", "slot2.dat")) == "new");
    // Both played: asked, nothing moved; then each answer.
    put(slot("a", "slot1.dat"), "from a"); put(slot("b", "slot1.dat"), "from b");
    CHECK(gog_cloud::sync(b, send, never).outcome == Outcome::uploaded);
    const auto puts = cloud.puts;
    result = gog_cloud::sync(a, send, never);
    CHECK(result.outcome == Outcome::conflict && result.cloud_time && result.local_time && cloud.puts == puts && get(slot("a", "slot1.dat")) == "from a");
    CHECK(!result.revision.empty());
    a.side = Side::cloud; a.expected_revision = result.revision;
    put(slot("a", "slot1.dat"), "changed while deciding");
    result = gog_cloud::sync(a, send, never);
    CHECK(result.outcome == Outcome::conflict && result.revision != a.expected_revision && !result.revision.empty());
    CHECK(get(slot("a", "slot1.dat")) == "changed while deciding" && cloud.puts == puts);
    a.expected_revision = result.revision;
    CHECK(gog_cloud::sync(a, send, never).outcome == Outcome::downloaded && get(slot("a", "slot1.dat")) == "from b");
    a.side = Side::automatic; a.expected_revision.clear();
    put(slot("a", "slot1.dat"), "a again"); put(slot("b", "slot1.dat"), "b again"); CHECK(gog_cloud::sync(b, send, never).outcome == Outcome::uploaded);
    a.side = Side::local; CHECK(gog_cloud::sync(a, send, never).outcome == Outcome::uploaded); a.side = Side::automatic;
    CHECK(get(root / "a.state.cloud" / "saves" / "slot1.dat") == "b again"); // The cloud's version is kept beside.
    CHECK(gog_cloud::sync(b, send, never).outcome == Outcome::downloaded && get(slot("b", "slot1.dat")) == "a again");
    // The same change on both sides is no conflict.
    put(slot("a", "slot1.dat"), "same"); put(slot("b", "slot1.dat"), "same");
    CHECK(gog_cloud::sync(b, send, never).outcome == Outcome::uploaded && gog_cloud::sync(a, send, never).outcome == Outcome::synced);
    // A save deleted on one computer goes from the other one too.
    fs::remove(slot("a", "slot2.dat"));
    CHECK(gog_cloud::sync(a, send, never).outcome == Outcome::uploaded && cloud.deletes == 1);
    CHECK(gog_cloud::sync(b, send, never).outcome == Outcome::downloaded && !fs::exists(slot("b", "slot2.dat")));
    // An empty folder takes the cloud's; an empty cloud never deletes anything.
    fs::remove_all(root / "a" / "Saves");
    CHECK(gog_cloud::sync(a, send, never).outcome == Outcome::downloaded && cloud.deletes == 1 && get(slot("a", "slot1.dat")) == "same");
    cloud.objects.clear();
    CHECK(gog_cloud::sync(a, send, never).outcome == Outcome::uploaded && get(slot("a", "slot1.dat")) == "same" && cloud.objects.size() == 2);
    a.side = Side::cloud; cloud.objects.clear(); CHECK(gog_cloud::sync(a, send, never).outcome == Outcome::uploaded && get(slot("a", "slot1.dat")) == "same"); a.side = Side::automatic;
    // The first sync with different saves on both sides asks, too; another account knows nothing of this one's.
    fs::remove(b.state); put(slot("b", "slot1.dat"), "older");
    CHECK(gog_cloud::sync(b, send, never).outcome == Outcome::conflict);
    cloud.offline = true; CHECK(gog_cloud::sync(a, send, never).outcome == Outcome::unreachable); cloud.offline = false;
    // A name that would leave the folder: nothing at all is taken.
    cloud.objects["saves/../../evil.dat"] = {packed, 5};
    CHECK(gog_cloud::sync(a, send, never).outcome == Outcome::failed && !fs::exists(root / "evil.dat"));
    CHECK(undone == 0);
    CHECK(gog_cloud::parseList(R"([{"name":"saves/x","hash":"aadd86936a80ee8a369579c3926f1b3c","last_modified":"2026-01-01T00:00:00Z"}])")->empty() && !gog_cloud::parseList("{}"));

    // ---- The game's own client and its folders ----
    {
        std::string config = R"({"content":{"Windows":{"cloudStorage":{"enabled":true,"locations":[{"name":"saves","location":"<?DOCUMENTS?>/G"}]}},"MacOS":{"cloudStorage":{"enabled":false}}}})";
        const gog_cloud::Send site = [&](const wchar_t*, const std::wstring& url, const std::wstring&, const std::string*) {
            HttpResponse r; r.status = 200;
            std::string text = url.find(L"/builds") != url.npos ? R"({"items":[{"link":"https://gog-cdn-fastly.gog.com/meta/ab"}]})" :
                               url.find(L"/meta/") != url.npos ? R"({"clientId":"55","clientSecret":"abc"})" : config;
            r.body.assign(text.begin(), text.end());
            return r;
        };
        auto game = gog_cloud::client("123", false, site, never);
        CHECK(game && game->enabled && game->id == "55" && game->locations.size() == 1 && game->locations[0].name == "saves");
        CHECK(!gog_cloud::client("123", true, site, never)->enabled && !gog_cloud::client("12/3", false, site, never));
        config = R"({"content":{"Windows":{"cloudStorage":{"enabled":true,"locations":[]}}}})";
        game = gog_cloud::client("123", false, site, never);
        CHECK(game->locations.size() == 1 && game->locations[0].name == "__default");
    }

    // ---- Epic: Legendary's words, then a whole sync ----
    using S = EpicProbe::State;
    CHECK(epicProbe({"[Core] ERROR: x", "Login failed! Cannot continue"}).state == S::unreachable);
    CHECK(epicProbe({"[cli] INFO: Got 0 remote save game(s)"}).state == S::unsupported);
    const auto newer = epicProbe({"INFO: Got 1 remote save game(s)", "INFO: Checking \"G\" (g)", "INFO: Cloud save for \"G\" is newer:", "INFO: - Cloud save date: 1970-01-02 00:00:00", "INFO: - Local save date: N/A"});
    CHECK(newer.state == S::cloud_newer && newer.cloud == 86400 && newer.local == 0);
    const EpicProbe both{S::cloud_newer, 5000, 1000};
    const EpicState last{"me", "p", 2000};
    CHECK(epicStep(both, {}, "p", Side::automatic) == Step::conflict && epicStep(both, {}, "p", Side::cloud) == Step::download && epicStep(both, {}, "p", Side::local) == Step::upload);
    CHECK(epicStep(both, last, "p", Side::automatic) == Step::download && epicStep(both, last, "q", Side::automatic) == Step::conflict);
    CHECK(epicStep({S::local_newer, 2030, 9000}, last, "q", Side::automatic) == Step::upload && epicStep({S::local_newer, 2030, 9000}, last, "p", Side::automatic) == Step::nothing);
    CHECK(epicStep({S::local_newer, 0, 9000}, last, "q", Side::cloud) == Step::upload && epicStep(both, last, "", Side::local) == Step::download);

    std::string stored; int64_t stored_time = 0; bool breaks = false; std::vector<std::string> ran;
    const auto saves = root / "epic" / "Saves";
    const Legendary legendary = [&](const std::vector<std::wstring>& args) -> std::optional<std::vector<std::string>> {
        std::string line; for (const auto& arg : args) line += text_encoding::utf8Lenient(arg) + ' ';
        ran.push_back(line);
        std::vector<std::string> out{"Got " + std::to_string(stored.empty() ? 0 : 1) + " remote save game(s)", "Checking \"G\" (g)"};
        const auto file = saves / "s.sav";
        if (line.find("--force-upload") != line.npos) { stored = get(file); stored_time = fileTime(file); out.push_back("Uploading local savegame..."); return out; }
        if (line.find("--force-download") != line.npos) {
            out.push_back("Downloading remote savegame...");
            fs::remove(file);
            if (breaks) { out.push_back("[Core] ERROR: Download failed, status code: 500"); return out; }
            put(file, stored); return out;
        }
        const auto here = fs::exists(file) ? fileTime(file) : 0;
        const auto date = [](int64_t t) { auto text = gog_cloud::isoTime(t).substr(0, 19); text[10] = ' '; return text; };
        if (!here && stored.empty()) out.push_back("No cloud or local savegame found.");
        else if (here && !stored.empty() && std::abs(here - stored_time) < 60) out.push_back("Save game for \"G\" is up to date, skipping...");
        else {
            const bool mine = here > stored_time || stored.empty();
            out.push_back(mine ? "Local save for \"G\" is newer" : "Cloud save for \"G\" is newer:");
            out.push_back("- Cloud save date: " + (stored.empty() ? std::string("N/A") : date(stored_time)));
            out.push_back("- Local save date: " + (here ? date(here) : std::string("N/A")));
        }
        return out;
    };
    EpicRequest epic; epic.folders.install = root / "epic"; epic.state = root / "epic.state";
    const auto spare = root / "spare.sav";
    epic.safety = {[&](const std::vector<fs::path>&) { fs::copy_file(saves / "s.sav", spare, fs::copy_options::overwrite_existing); return true; },
                   [&] { fs::copy_file(spare, saves / "s.sav", fs::copy_options::overwrite_existing); }};
    const auto run = [&] { return syncEpic("g", "me", "{InstallDir}/Saves", epic, legendary, never).outcome; };
    CHECK(run() == Outcome::synced);
    put(saves / "s.sav", "one"); setFileTime(saves / "s.sav", 100000);
    CHECK(run() == Outcome::uploaded && stored == "one" && run() == Outcome::synced);
    stored.clear();
    CHECK(syncEpic("g", "second", "{InstallDir}/Saves", epic, legendary, never).outcome == Outcome::failed && stored.empty());
    stored = "cloud"; stored_time = 200000;
    CHECK(syncEpic("g", "second", "{InstallDir}/Saves", epic, legendary, never).outcome == Outcome::conflict);
    CHECK(run() == Outcome::downloaded && get(saves / "s.sav") == "cloud");
    CHECK(run() == Outcome::synced && stored == "cloud"); // Its files are newer now, yet nobody played.
    put(saves / "s.sav", "mine"); setFileTime(saves / "s.sav", 300000); stored = "theirs"; stored_time = 400000;
    result = syncEpic("g", "me", "{InstallDir}/Saves", epic, legendary, never);
    CHECK(result.outcome == Outcome::conflict && !result.revision.empty() && get(saves / "s.sav") == "mine" && stored == "theirs");
    epic.side = Side::local; epic.expected_revision = result.revision;
    stored_time += 120;
    CHECK(run() == Outcome::conflict && get(saves / "s.sav") == "mine" && stored == "theirs");
    epic.expected_revision.clear();
    epic.side = Side::cloud; breaks = true; CHECK(run() == Outcome::failed && get(saves / "s.sav") == "mine"); // Cut short: put back.
    breaks = false; CHECK(run() == Outcome::downloaded && get(saves / "s.sav") == "theirs");
    CHECK(syncEpic("g", "me", "", epic, legendary, never).outcome == Outcome::unsupported);
    fs::remove_all(root);
    std::cout << "cloud saves ok\n";
    return 0;
}
