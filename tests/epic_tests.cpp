#include "../src/store/epic_account.hpp"
#include "../src/store/epic_legendary.hpp"
#include "../src/library/pc_platforms.hpp"
#include "../src/library/recent_games.hpp"
#include "../src/platform/atomic_file.hpp"
#include "../src/platform/protected_file.hpp"
#include "../src/net/json.hpp"
#include "../src/platform/text_encoding.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
#include <iostream>
#include <thread>
#include <Windows.h>
#ifdef _WIN32
#include <shellapi.h>
#endif

#define CHECK(value) do { if (!(value)) { std::cerr << "Epic check failed at line " << __LINE__ << ": " << #value << '\n'; return 1; } } while (false)
namespace {
const epic::Cancel never = [] { return false; };
const epic::Config config{"test-client", "test-secret"};
Game game(std::string id = "AppOne") {
    Game g; g.source = GameSource::epic; g.source_id = std::move(id); g.kind = GameKind::store; g.installed = false;
    g.name = L"Test Game"; g.epic_namespace = "sandbox"; g.epic_catalog = "catalog"; return g;
}
epic::Session session(std::string account = "account-A") {
    return {{"access-only-test", "refresh-only-test", std::move(account), "Player", epic::nowSeconds() + 7200}, {game()}, 1};
}
HttpResponse response(std::string text, uint32_t status = 200) { return {status, {text.begin(), text.end()}}; }
template<class Predicate> bool wait(Predicate predicate) {
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(4);
    do { if (predicate()) return true; std::this_thread::sleep_for(std::chrono::milliseconds(5)); } while (std::chrono::steady_clock::now() < until);
    return false;
}
struct ApiState { bool offline = false, malformed = false, cycle = false, unauthorized = false, rate = false; int pages = 0, refresh = 0, catalogs = 0; std::string refresh_account = "account-A"; };
epic::Http fixture(ApiState& state) {
    return [&](const std::wstring& url, const std::wstring& headers, const std::string& data, bool post) -> HttpResponse {
        if (state.offline) return {};
        if (url.ends_with(L"/token")) {
            if (!post || !headers.starts_with(L"Content-Type: application/x-www-form-urlencoded") || data.find("token_type=eg1") == data.npos) return {};
            ++state.refresh;
            return response("{\"access_token\":\"rotated-access\",\"refresh_token\":\"rotated-refresh\",\"account_id\":\"" + state.refresh_account + "\",\"displayName\":\"Test\",\"expires_in\":7200}");
        }
        if (post || !headers.starts_with(L"Authorization: Bearer ")) return {};
        if (url.ends_with(L"/verify")) {
            if (state.unauthorized) { state.unauthorized = false; return response("", 401); }
            return response(R"({"account_id":"account-A","client_id":"test-client"})");
        }
        if (url.find(L"/playtime/account/account-A/all") != url.npos)
            return response(R"([{"accountId":"account-A","artifactId":"AppOne","totalTime":7260},{"accountId":"account-A","artifactId":"../x","totalTime":60}])");
        if (url.find(L"library/api") != url.npos) {
            ++state.pages;
            if (state.rate) return {429, {}, 123};
            if (state.malformed && state.pages > 1) return response(R"({"records":false})");
            if (url.find(L"cursor=") == url.npos || state.cycle)
                return response(R"({"records":[{"appName":"AppOne","namespace":"sandbox","catalogItemId":"catalog","acquisitionDate":"2023-11-14T22:13:20.123Z"},{"appName":"UE_5.0","namespace":"ue"}],"responseMetadata":{"nextCursor":"next/one"}})");
            return response(R"({"records":[{"appName":"AppOne","namespace":"sandbox","catalogItemId":"catalog"},{"appName":"DLC","namespace":"sandbox","catalogItemId":"dlc"}],"responseMetadata":{}})");
        }
        if (url.find(L"id=dlc") != url.npos) return response(R"({"dlc":{"id":"dlc","title":"DLC","mainGameItem":{"id":"catalog"},"categories":[]}})");
        ++state.catalogs;
        return response(R"({"catalog":{"id":"catalog","title":"Owned Game","categories":[{"path":"games"}],"keyImages":[{"type":"Thumbnail","url":"https://cdn1.epicgames.com/thumb.jpg"},{"type":"DieselGameBoxTall","url":"https://cdn1.epicgames.com/tall.jpg"},{"type":"DieselGameBox","url":"https://cdn1.epicgames.com/wide.jpg"},{"type":"DieselGameBoxLogo","url":"https://cdn1.epicgames.com/logo.png"},{"type":"OfferImageWide","url":"http://insecure.test/x.jpg"}]}})");
    };
}
struct BackendState { std::atomic_bool block{false}, entered{false}; std::atomic_int installs{0}, launches_b{0}; };
class FakeBackend final : public epic::Backend {
    BackendState& state_;
public:
    explicit FakeBackend(BackendState& s) : state_(s) {}
    epic::Result exchange(const epic::Config&, const std::string& code, epic::Tokens& t, const epic::Cancel&) override { t = session(code == "BBBBBBBBBBBBBBBB" ? "account-B" : "account-A").tokens; return {}; }
    epic::Result verify(const epic::Config&, epic::Tokens& t, const epic::Cancel&) override { t.refresh = "new-refresh"; return {}; }
    epic::Result library(const epic::Config&, epic::Session& s, const epic::Cancel& cancel) override {
        state_.entered = true; while (state_.block && !cancel()) std::this_thread::sleep_for(std::chrono::milliseconds(2));
        if (cancel()) return {epic::Failure::cancelled};
        s.games = {game(), game("Only-" + s.tokens.account)};
        s.synced_at = epic::nowSeconds(); return {};
    }
};
class FakeRunner final : public epic::Runner {
    BackendState& state_;
public:
    explicit FakeRunner(BackendState& s) : state_(s) {}
    epic::Result install(const epic::Tokens&, const Game&, const gog::InstallRequest&, const epic::Cancel& cancel, const gog::InstallProgress& progress) override {
        ++state_.installs; state_.entered = true; progress(gog::InstallState::downloading, 2500, 10000);
        while (state_.block && !cancel()) std::this_thread::sleep_for(std::chrono::milliseconds(2));
        return cancel() ? epic::Result{epic::Failure::cancelled} : epic::Result{};
    }
    epic::Result launch(const epic::Tokens& t, const Game&, GameAction& action, const epic::Cancel&, bool) override {
        if (t.account == "account-B") ++state_.launches_b;
        action = {L"fixture.exe"}; return {};
    }
    cloud_saves::Result saves(const epic::Tokens& t, const Game&, const cloud_saves::EpicRequest&, const epic::Cancel&) override {
        return {t.account == "account-B" ? cloud_saves::Outcome::synced : cloud_saves::Outcome::failed};
    }
};
}
namespace {
// Fortnite's shape: tags of the game itself, two texture packs of which one holds the other, voices, a tag
// newer than the list, and DLC with and without files of its own.
constexpr std::string_view extras_info = R"({"game":{"app_name":"AppOne","version":"2","owned_dlc":[
    {"app_name":"DlcOne","title":"Season Pass","installable":[{"appId":"DlcOne"}],"id":"x"},{"app_name":null,"title":"Skins","installable":null,"id":"y"},
    {"app_name":"../bad","title":"Bad","installable":[{}],"id":"z"}]},
  "install":null,"manifest":{"install_tags":["","core","high","epic","voice_pl","voice_de","fresh"],"disk_size":1000,"download_size":500,
    "tag_disk_size":[{"tag":"","size":100},{"tag":"core","size":200},{"tag":"high","size":300},{"tag":"epic","size":50},{"tag":"voice_pl","size":20},{"tag":"voice_de","size":30},{"tag":"fresh","size":5}],
    "tag_download_size":[{"tag":"","size":10},{"tag":"core","size":20},{"tag":"high","size":30},{"tag":"epic","size":5},{"tag":"voice_pl","size":2},{"tag":"voice_de","size":3},{"tag":"fresh","size":1}]}})";
constexpr std::string_view extras_names = R"({"__required":{"name":"Core","tags":["core","gone",""]},"high_assets":{"name":"High","tags":["high","absent"]},
    "epic_assets":{"name":"Epic","tags":["high","epic"]},"pl":{"name":"(Language Pack) polski","tags":["voice_pl"]},"de":{"name":"(Language Pack) Deutsch","tags":["voice_de"]},
    "none":{"name":"Not in this build","tags":["nothing"]}})";
int extrasContracts(const std::filesystem::path& root) {
    using namespace epic;
    auto fresh = readExtras(extras_info, extras_names, nullptr, "AppOne", "pl");
    CHECK(fresh && !fresh->installed && fresh->items.size() == 6);
    const auto item = [&](Extras& extras, std::string_view id) -> Extra* { for (auto& one : extras.items) if (one.id == id) return &one; return nullptr; };
    const auto at = [&](Extras& extras, std::string_view id) { return static_cast<size_t>(item(extras, id) - extras.items.data()); };
    // The usual parts: the game, its DLC, the player's language and what the list does not know yet; no textures.
    CHECK(fresh->items[0].dlc && fresh->items[0].id == "DlcOne" && fresh->items[0].on && fresh->items.back().id == "__other");
    CHECK(!item(*fresh, "high_assets")->on && !item(*fresh, "epic_assets")->on && item(*fresh, "pl")->on && item(*fresh, "pl")->name == L"polski" && !item(*fresh, "de")->on);
    CHECK((extrasChoice(*fresh) == gog::ExtrasChoice{{"", "core", "fresh", "voice_pl"}, {"DlcOne"}}));
    CHECK(chosenSizes(*fresh).disk == 325 && chosenSizes(*fresh).download == 33);
    // The epic textures hold the high ones: they go together, and shared files count once.
    toggleExtra(*fresh, at(*fresh, "epic_assets"));
    CHECK(item(*fresh, "high_assets")->on && chosenSizes(*fresh).disk == 675);
    toggleExtra(*fresh, at(*fresh, "high_assets"));
    CHECK(!item(*fresh, "epic_assets")->on && chosenSizes(*fresh).disk == 325);
    // What the optional parts add, before the list is opened; a DLC's size is in its own build's answer.
    CHECK(partSizes(*fresh, false).disk == 25 && partSizes(*fresh, true).disk == 405 && partSizes(*fresh, false).download == 3);
    CHECK(readDlcSize(R"({"game":{},"manifest":{"disk_size":70,"download_size":40}})", *item(*fresh, "DlcOne")) && !readDlcSize(R"({"manifest":null})", *item(*fresh, "DlcOne")) && !readDlcSize("", *item(*fresh, "DlcOne")));
    CHECK(partSizes(*fresh, false).disk == 95 && chosenSizes(*fresh).download == 73);
    // GOG's DLC as the same list: everything for a new game, for an installed one what it has.
    gog::InstallerChoice build{"windows", L"English", L"1", 1000}; build.dlc = {{"2", L"B", 20}, {"1", L"A", 10}, {"3", L"C", 30}};
    auto gogs = gogExtras(build, L"Game", {}, {}, false);
    CHECK(gogs.items.size() == 3 && gogs.items[0].name == L"A" && gogs.items[0].on && partSizes(gogs, true).download == 60 && chosenSizes(gogs).download == 1060);
    gogs = gogExtras(build, L"Game", {}, {{"1", false}}, false); CHECK(!gogs.items[0].on && gogs.items[1].on);
    build.dlc = {{"5", L"Game: Story", 1}, {"6", L"Gamer pack", 1}, {"7", L"Game", 1}, {"8", L"Game - II", 1}};
    gogs = gogExtras(build, L"Game", {}, {}, false);
    CHECK(gogs.items[0].name == L"Game" && gogs.items[1].name == L"Game - II" && gogs.items[2].name == L"Gamer pack" && gogs.items[3].name == L"Story");
    build.dlc = {{"2", L"B", 20}, {"1", L"A", 10}, {"3", L"C", 30}};
    gogs = gogExtras(build, L"Game", {"1"}, {}, true);
    CHECK(gogs.items.back().id == "1" && gogs.items.back().fixed && gogs.items.back().on && !gogs.items[0].on);
    toggleExtra(gogs, 2); CHECK(gogs.items.back().on && (extrasChoice(gogs).dlc == std::vector<std::string>{"1"}));
    // An installed game: what it has. None written down: it was installed whole.
    auto whole = json::parse(R"({"AppOne":{"version":"1","install_tags":[]}})");
    auto kept = readExtras(extras_info, extras_names, &*whole, "AppOne", "pl");
    CHECK(kept && kept->installed && kept->outdated && item(*kept, "epic_assets")->on && item(*kept, "de")->on && !item(*kept, "DlcOne")->on);
    auto some = json::parse(R"({"AppOne":{"version":"2","install_tags":["","core","voice_de"]},"DlcOne":{"is_dlc":true,"install_size":7}})");
    kept = readExtras(extras_info, extras_names, &*some, "AppOne", "pl");
    CHECK(kept && !kept->outdated && item(*kept, "de")->on && !item(*kept, "pl")->on && !item(*kept, "__other")->on && item(*kept, "DlcOne")->on);
    // Without a list: the build's own names, all on. When every file has a tag nothing tells the game from its extras.
    auto unnamed = readExtras(extras_info, {}, nullptr, "AppOne", "pl");
    CHECK(unnamed && unnamed->items.size() == 7 && std::all_of(unnamed->items.begin(), unnamed->items.end(), [](const Extra& one) { return one.on; }));
    auto tagged = readExtras(R"({"game":{},"manifest":{"install_tags":["","a","b"],"tag_disk_size":[{"tag":"a","size":5},{"tag":"b","size":6}]}})", {}, nullptr, "AppOne", "pl");
    CHECK(tagged && tagged->items.empty() && (extrasChoice(*tagged).tags == std::vector<std::string>{"", "a", "b"}));
    auto plain = readExtras(R"({"game":{},"manifest":{"install_tags":[""],"disk_size":9,"download_size":4}})", {}, nullptr, "AppOne", "pl");
    CHECK(plain && plain->items.empty() && extrasChoice(*plain).tags.empty() && chosenSizes(*plain).disk == 9 && chosenSizes(*plain).download == 4);
    // A tag that would break out of the command line or the settings: no choice by tags at all.
    auto odd = readExtras(R"({"game":{},"manifest":{"install_tags":["","a\n[Legendary]"],"disk_size":9}})", {}, nullptr, "AppOne", "pl");
    CHECK(odd && odd->items.empty() && extrasChoice(*odd).tags.empty() && !extraTag("a,b") && !extraTag("a%b") && extraTag("voice_pl-pl.1"));
    CHECK(!readExtras("[]", {}, nullptr, "AppOne", "pl") && !readExtras(R"({"game":null,"manifest":null})", {}, nullptr, "AppOne", "pl"));

    // The installer: a stand-in for Legendary with its own bookkeeping.
    const auto home = root / L"extras", folder = home / L"Games" / L"Epic-AppOne", profile = home / L"epic" / L"legendary";
    std::vector<std::vector<std::wstring>> calls;
    std::string config, version = "2";
    LegendaryOperations ops;
    ops.prepare = [](const auto& base, const auto&) { return base / L"fake-helper.exe"; };
    ops.fetch = [](const std::wstring& url) { return url == L"https://api.legendary.gl/v1/sdl/AppOne.json" ? std::string(extras_names) : std::string{}; };
    ops.invoke = [&](const auto&, const auto& place, const auto& args, const auto&, const auto& line) -> ProcessResult {
        calls.push_back(args);
        const auto text = [&](const std::filesystem::path& file) { std::ifstream in(file, std::ios::binary); return std::string{std::istreambuf_iterator<char>{in}, {}}; };
        const auto file = place / L"installed.json";
        auto installed = json::parse(text(file)).value_or(json::object());
        if (args[0] == L"info") return {true, args[1] == L"DlcOne" ? std::string(R"({"game":{},"manifest":{"disk_size":70,"download_size":40}})") : std::string(extras_info)};
        if (args[1] == L"verify") { config = text(place / L"config.ini"); line("Verification finished successfully."); return {true}; }
        const auto app = text_encoding::utf8(args[2]);
        if (args[1] == L"uninstall") { installed.properties.erase(app); atomic_file::write(file, json::serialize(installed)); return {true}; }
        auto entry = json::object();
        const auto put = [&](const char* key, std::string value) { entry.properties[key] = json::string(std::move(value)); };
        put("app_name", app); put("title", app); put("version", version); put("platform", "Windows"); put("executable", "game.exe"); put("install_path", text_encoding::utf8(folder.wstring()));
        entry.properties["is_dlc"] = json::boolean(app == "DlcOne");
        entry.properties["install_tags"] = json::array();
        for (const auto& arg : args) if (arg.starts_with(L"--install-tag=")) entry.properties["install_tags"].elements.push_back(json::string(text_encoding::utf8(arg.substr(14))));
        installed.properties[app] = entry;
        atomic_file::write(folder / L"game.exe", "fixture");
        atomic_file::write(file, json::serialize(installed));
        return {true};
    };
    const auto ran = [&](std::wstring_view command, std::wstring_view app) {
        return std::find_if(calls.begin(), calls.end(), [&](const auto& call) { return call.size() > 2 && call[1] == command && call[2] == app; });
    };
    const auto has = [](const std::vector<std::wstring>& call, std::wstring_view arg) { return std::find(call.begin(), call.end(), arg) != call.end(); };
    const auto quiet = [](auto, auto, auto) {};
    auto runner = makeRunner(home, ops);
    gog::InstallRequest request; request.product = "AppOne"; request.install_directory = folder;
    i18n::setLanguage(i18n::Language::pl);
    CHECK(runner->install(session().tokens, game(), request, never, quiet));
    auto call = ran(L"install", L"AppOne");
    CHECK(call != calls.end() && has(*call, L"--install-tag=") && has(*call, L"--install-tag=core") && has(*call, L"--install-tag=voice_pl") && !has(*call, L"--install-tag=high") && !has(*call, L"--disable-sdl"));
    CHECK(config.find("[AppOne]\ninstall_tags = ,core,fresh,voice_pl\n") != config.npos && ran(L"install", L"DlcOne") != calls.end());
    CHECK(installedGames(home).size() == 1 && installedGames(home)[0].extras);
    // Asked for the dialog: the list first, then once more with its DLC's sizes.
    {
        Extras answer; std::vector<uint64_t> sizes;
        auto elsewhere = makeRunner(root / L"extras-new", ops);
        CHECK(elsewhere->extras(session().tokens, game(), GameSystem::windows, answer, never, [&](const Extras& first) { sizes.push_back(first.items[0].disk); }));
        CHECK(sizes == std::vector<uint64_t>{0} && answer.items[0].id == "DlcOne" && answer.items[0].disk == 70 && answer.items[0].download == 40);
    }
    // Only the extras of an installed game: no repair of the whole of it, and it stays installed if that fails.
    calls.clear(); config.clear();
    request.extras = gog::ExtrasChoice{{"", "core", "high", "voice_pl"}, {}}; request.extras_only = true;
    CHECK(runner->install(session().tokens, game(), request, never, quiet));
    CHECK(ran(L"repair", L"AppOne") == calls.end() && has(*ran(L"install", L"AppOne"), L"--install-tag=high") && ran(L"uninstall", L"DlcOne") != calls.end() && ran(L"verify", L"AppOne") != calls.end());
    calls.clear(); request.extras = gog::ExtrasChoice{{"", "core"}, {}};
    CHECK(runner->install(session().tokens, game(), request, never, quiet) && ran(L"verify", L"AppOne") == calls.end()); // Only taken away: nothing to check.
    CHECK(installedGames(home).size() == 1);
    // An update keeps what the player chose.
    calls.clear(); request.extras.reset(); request.extras_only = false;
    CHECK(runner->install(session().tokens, game(), request, never, quiet));
    call = ran(L"repair", L"AppOne");
    CHECK(call != calls.end() && has(*call, L"--install-tag=core") && !has(*call, L"--install-tag=high") && !has(*call, L"--disable-sdl"));
    request.extras = gog::ExtrasChoice{{"a\nb"}, {}}; CHECK(!runner->install(session().tokens, game(), request, never, quiet));
    request.extras.reset(); CHECK(runner->install(session().tokens, game(), request, never, quiet));

    // Uninstalling: a game installed whole has no tags written down, which made Legendary leave its tagged files.
    auto list = json::parse(R"({"AppOne":{"app_name":"AppOne","install_tags":[],"platform":"Windows"},"DlcOne":{"app_name":"DlcOne","is_dlc":true,"install_tags":[]},"Other":{"app_name":"Other"}})");
    list->properties["AppOne"].properties["install_path"] = list->properties["DlcOne"].properties["install_path"] = json::string(text_encoding::utf8(folder.wstring()));
    CHECK(atomic_file::write(profile / L"installed.json", json::serialize(*list)) && atomic_file::write(folder / L"Saved" / L"log.txt", "written by the game"));
    std::string named;
    auto watching = ops;
    watching.invoke = [&](const auto& exe, const auto& place, const auto& args, const auto& cancel, const auto& line) {
        if (args.size() > 2 && args[1] == L"uninstall" && args[2] == L"AppOne") { std::ifstream in(place / L"installed.json", std::ios::binary); named.assign(std::istreambuf_iterator<char>{in}, {}); }
        return ops.invoke(exe, place, args, cancel, line);
    };
    calls.clear();
    auto owned = game(); owned.epic_managed = true; owned.install_directory = folder;
    CHECK(uninstallManaged(home, owned, never, watching));
    CHECK(named.find("\"voice_de\"") != named.npos && ran(L"uninstall", L"DlcOne") < ran(L"uninstall", L"AppOne"));
    CHECK(!std::filesystem::exists(folder) && std::filesystem::exists(home / L"Games") && installedGames(home).empty());
    // A folder that is not Launchme's own for this game keeps what Legendary did not know.
    const auto other = home / L"Games" / L"Mine";
    list->properties["AppOne"].properties["install_path"] = json::string(text_encoding::utf8(other.wstring()));
    CHECK(atomic_file::write(profile / L"installed.json", json::serialize(*list)) && atomic_file::write(other / L"notes.txt", "the player's"));
    CHECK(uninstallManaged(home, owned, never, ops) && std::filesystem::exists(other / L"notes.txt"));
    return 0;
}
}
int main() {
    using namespace epic;
    const auto root = std::filesystem::temp_directory_path() / (L"launchme-epic-tests-" + std::to_wstring(GetCurrentProcessId()));
    std::filesystem::create_directories(root);
    struct Cleanup { std::filesystem::path root; ~Cleanup() { std::error_code ec; std::filesystem::remove_all(root, ec); } } cleanup{root};
    CHECK(authorizationUrl(config).starts_with(L"https://www.epicgames.com/id/login?redirectUrl="));
    CHECK(!authorizationUrl({}).size());
    CHECK(authorizationCode(L" {\"authorizationCode\":\"ABCDEFGHIJKLMNOP\"} ") == "ABCDEFGHIJKLMNOP");
    CHECK(authorizationCode(L"\"ABCDEFGHIJKLMNOP\"") == "ABCDEFGHIJKLMNOP");
    CHECK(!authorizationCode(L"https://attacker.test/?code=ABCDEFGHIJKLMNOP"));
    CHECK(!authorizationCode(L"ABCDEFGHIJKLMNOP\nother"));
    CHECK(!identifier("../app") && !identifier("--argument") && !identifier("drive:app"));
    auto state = session(); ApiState api_state; auto api = makeBackend(fixture(api_state));
    CHECK(api->verify(config, state.tokens, never));
    api_state.unauthorized = true; CHECK(api->verify(config, state.tokens, never)); CHECK(api_state.refresh == 1 && state.tokens.refresh == "rotated-refresh");
    state.games.clear(); state.synced_at = 0;
    CHECK(api->library(config, state, never)); CHECK(state.games.size() == 1 && state.games[0].source_id == "AppOne" && api_state.pages == 2);
    CHECK(state.games[0].name == L"Owned Game");
    CHECK(state.games[0].added_at == 1700000000); // Duplicate records without a date cannot erase it.
    CHECK(state.games[0].store_playtime_minutes == 121); // Epic's own play time (library service), 7260 s.
    // Epic's own art (keyImages): the tall box art before the thumbnail, https only.
    CHECK(state.games[0].store_tall_art == "https://cdn1.epicgames.com/tall.jpg" && state.games[0].store_wide_art == "https://cdn1.epicgames.com/wide.jpg" &&
          state.games[0].store_logo_art == "https://cdn1.epicgames.com/logo.png");
    {   // A known game is not asked again; one saved before the art was read (0.2.4) is, once.
        const int before = api_state.catalogs; api_state.pages = 0;
        state.games[0].added_at = 0; // A pre-acquisition cache is enriched without refetching the catalog.
        CHECK(api->library(config, state, never) && api_state.catalogs == before);
        CHECK(state.games[0].added_at == 1700000000);
        state.games[0].store_tall_art.clear(); api_state.pages = 0;
        CHECK(api->library(config, state, never) && api_state.catalogs == before + 1 && state.games[0].store_tall_art == "https://cdn1.epicgames.com/tall.jpg");
    }
    {
        // An account call for a plugin (achievements): POST with the bearer, one refresh on 401.
        int posts = 0, renewals = 0;
        auto caller = makeBackend([&](const std::wstring& url, const std::wstring& headers, const std::string& data, bool post) -> HttpResponse {
            if (url.ends_with(L"/token")) {
                ++renewals;
                return response(R"({"access_token":"rotated-access","refresh_token":"rotated-refresh","account_id":"account-A","displayName":"Test","expires_in":7200})");
            }
            if (url == L"https://launcher.store.epicgames.com/graphql" && post && headers.starts_with(L"Authorization: Bearer ") &&
                headers.find(L"Content-Type: application/json") != std::wstring::npos && data == R"({"q":1})")
                return ++posts == 1 ? response("", 401) : response(R"({"data":{}})");
            return {};
        });
        auto tokens = session().tokens;
        HttpResponse out;
        CHECK(caller->call(config, {L"https://launcher.store.epicgames.com/graphql", R"({"q":1})", true}, tokens, never, out));
        CHECK(out.status == 200 && posts == 2 && renewals == 1 && tokens.access == "rotated-access");
        CHECK(caller->call(config, {L"http://launcher.store.epicgames.com/graphql"}, tokens, never, out).failure == Failure::invalid);
    }
    api_state.pages = 0; api_state.malformed = true;
    CHECK(!api->library(config, state, never)); CHECK(state.games.size() == 1 && state.games[0].name == L"Owned Game");
    api_state.malformed = false; api_state.cycle = true; api_state.pages = 0;
    CHECK(!api->library(config, state, never)); CHECK(api_state.pages == 2);
    api_state.cycle = false; api_state.rate = true;
    const auto rate = api->library(config, state, never); CHECK(rate.failure == Failure::rate_limit && rate.retry_after == 123);
    api_state.rate = false; api_state.refresh_account = "account-B"; state.tokens.expires = 1;
    CHECK(api->verify(config, state.tokens, never).failure == Failure::expired); CHECK(state.tokens.account == "account-A");
    auto vault = makeVault(root / L"epic.session"); CHECK(vault->save(state));
    std::optional<Session> restored; CHECK(vault->load(restored)); CHECK(restored && restored->games[0].source_id == "AppOne");
    CHECK(restored->games[0].store_playtime_minutes == 121);
    CHECK(restored->games[0].added_at == 1700000000);
    CHECK(restored->games[0].store_tall_art == state.games[0].store_tall_art && restored->games[0].store_logo_art == state.games[0].store_logo_art);
    std::ifstream encrypted(root / L"epic.session", std::ios::binary); const std::string ciphertext{std::istreambuf_iterator<char>{encrypted}, {}}; encrypted.close();
    CHECK(ciphertext.find(state.tokens.refresh) == ciphertext.npos && ciphertext.find("Owned Game") == ciphertext.npos);
    CHECK(vault->clear()); CHECK(vault->load(restored) && !restored);
    for (const int version : {1, 2, 3}) {
        const std::string legacy = "launchme-epic-v" + std::to_string(version) + "\n\"access-fixture\" \"refresh-fixture\" \"account-A\" \"Player\" 1800000000 1 1\n"
            "\"AppOne\" \"Old cached game\" \"sandbox\" \"catalog\" \"\" 0" + std::string(version >= 2 ? " 42" : "") +
            (version >= 3 ? " \"-\" \"\" \"\"" : "") + "\n";
        CHECK(protected_file::write(root / L"epic.session", legacy, L"Fixture"));
        CHECK(vault->load(restored) && restored && !restored->games[0].added_at && restored->games[0].name == L"Old cached game");
    }
    CHECK(atomic_file::write(root / L"epic.session", "corrupt")); CHECK(vault->load(restored).failure == Failure::storage);
    CHECK(vault->clear());
    CHECK(sessionJson(state.tokens, false).find(state.tokens.refresh) == std::string::npos);
    // Local installs survive logout; membership, hiding and history stay account-scoped.
    auto installed = game(); installed.installed = true; installed.epic_managed = true; installed.play_action = {L"fixture.exe"};
    auto online = game("AppTwo");
    auto merged = mergeEpicLibrary({}, {state.games[0], online}, "account-A", {installed});
    CHECK(merged.visible.size() == 2 && merged.visible[0].account_id.empty() && merged.visible[1].account_id == "account-A");
    CHECK(merged.visible[0].added_at == 1700000000);
    CHECK(mergeEpicLibrary({}, {}, {}, {installed}).visible.size() == 1);
    CHECK(recent_games::historyKey(online, 0, {}, "A") != recent_games::historyKey(online, 0, {}, "B"));
    CHECK(atomic_file::write(root / L"libraries" / L"epic.json", "broken"));
    CHECK(mergePcLibraries(merged, root / L"libraries").visible.empty());
#ifdef _WIN32
    // Windows argument quoting round trip, spaces, quotes and trailing slash.
    const std::wstring arg = L"path with spaces\\\"quoted\\";
    int argc = 0; auto argv = CommandLineToArgvW((L"program " + quoteArgument(arg)).c_str(), &argc);
    CHECK(argv && argc == 2 && argv[1] == arg); LocalFree(argv);
#endif
    CHECK(downloadPercent("[DLManager] INFO: Progress: 12.34% (12/100)") == 1234u);
    CHECK(!downloadPercent("Progress: nan%") && !downloadPercent("Progress: 101%"));
    const auto folder = root / L"game"; CHECK(atomic_file::write(folder / L"game.exe", "fixture"));
    auto launch = json::parse(R"({"game_directory":"","game_executable":"game.exe","game_parameters":[],"user_parameters":[],"egl_parameters":["-AUTH_PASSWORD=one-use-token"],"launch_command":[],"environment":{}})");
    launch->properties["game_directory"].text = text_encoding::utf8(folder.wstring());
    CHECK(launchAction(*launch, folder));
    launch->properties["game_executable"].text = "../game.exe"; CHECK(!launchAction(*launch, folder));
    // Real installer orchestration with a fake subprocess. Exit 0 is insufficient;
    // only verified files can produce a persisted installation visible to scanning.
    bool verified = false, credentials_ok = false;
    const auto install_root = root / L"install-pipeline";
    const auto game_dir = install_root / L"game";
    const auto profile = install_root / L"epic" / L"legendary";
    std::vector<std::wstring> asked; // The helper's last arguments.
    std::wstring platform_asked;
    LegendaryOperations ops;
    ops.prepare = [](const auto& root, const auto&) { return root / L"fake-helper.exe"; };
    ops.invoke = [&](const auto&, const auto& profile, const auto& args, const auto&, const auto& line) -> ProcessResult {
        asked.assign(args.begin(), args.end());
        if (const auto at = std::find(asked.begin(), asked.end(), L"--platform"); at != asked.end() && at + 1 != asked.end()) platform_asked = *(at + 1);
        if (asked.front() == L"launch") return {false};
        if (asked.front() == L"info") return {true, "{}"}; // Nothing known of its optional parts: installed whole.
        std::ifstream file(profile / L"user.json"); const std::string auth{std::istreambuf_iterator<char>{file}, {}};
        credentials_ok = auth.find("refresh-only-test") == auth.npos && auth.find("access-only-test") != auth.npos;
        if (args.size() > 1 && args[1] == L"verify") { if (verified) line("[cli] INFO: Verification finished successfully."); return {true}; }
        atomic_file::write(game_dir / L"game.exe", "fixture");
        const auto directory = text_encoding::utf8(game_dir.generic_wstring());
        atomic_file::write(profile / L"installed.json", "{\"AppOne\":{\"app_name\":\"AppOne\",\"install_path\":\"" + directory +
            "\",\"title\":\"Installed fixture\",\"platform\":\"Windows\",\"executable\":\"game.exe\",\"version\":\"1\"}}");
        line("[cli] INFO: Install size: 4096.00 MiB");
        line("[cli] INFO: Download size: 2048.00 MiB (Compression savings: 50.0%)");
        line("[DLManager] INFO: = Progress: 50.00% (1/2), Running for 00:00:10, ETA: 00:00:10");
        line("[DLManager] INFO:  - Downloaded: 1024.00 MiB, Written: 2048.00 MiB"); return {true};
    };
    auto native = makeRunner(install_root, std::move(ops)); gog::InstallRequest request; request.product = "AppOne"; request.install_directory = game_dir;
    uint64_t bytes_done = 0, bytes_total = 0; // What Pobierania shows: bytes, so a rate and a size.
    const auto progress = [&](auto, uint64_t done, uint64_t total) { if (total) { bytes_done = done; bytes_total = total; } };
    CHECK(!native->install(session().tokens, game(), request, never, progress));
    CHECK(credentials_ok && !std::filesystem::exists(profile / L"user.json") && installedGames(install_root).empty());
    verified = true; CHECK(native->install(session().tokens, game(), request, never, progress));
    CHECK(bytes_total == 2048ull << 20 && bytes_done == 1024ull << 20);
    {
        DownloadLines lines; // No size printed: the percent alone. Never more than the whole.
        CHECK(!lines.feed("[Core] INFO: Trying to re-use existing login session...") && !lines.total());
        CHECK(lines.feed("Progress: 12.34% (12/100)") && lines.done() == 1234 && lines.total() == 10000);
        CHECK(!lines.feed("Downloaded: 5.00 MiB") && !lines.feed("Download size: lots"));
        CHECK(lines.feed("Download size: 4.00 MiB") && lines.total() == 4ull << 20 && !lines.done());
        CHECK(lines.feed("Downloaded: 5.00 MiB") && lines.done() == lines.total() && !lines.feed("Progress: 50.00%"));
    }
    CHECK(installedGames(install_root).size() == 1 && installedGames(install_root)[0].epic_managed);
    CHECK(installedGames(install_root)[0].epic_installer == "account-A");
    CHECK(!std::filesystem::exists(profile / L"user.json"));
    const auto passed = [&](const wchar_t* value) { return std::find(asked.begin(), asked.end(), value) != asked.end(); };
    // The build asked for: Windows' by default, the Mac's own when it was chosen. A launch leaves Wine to Launchme.
    const auto platform = [&](GameSystem system) {
        request.system = system; platform_asked.clear();
        return native->install(session().tokens, game(), request, never, progress) ? platform_asked : std::wstring{};
    };
    CHECK(platform(GameSystem::windows) == L"Windows" && platform(GameSystem::mac) == L"Mac");
    request.system = GameSystem::windows;
    GameAction started; auto owned_copy = installedGames(install_root)[0];
    native->launch(session().tokens, owned_copy, started, never, false);
    CHECK(passed(L"launch") && passed(L"--no-wine") == (hostGameSystem() != GameSystem::windows));
    // Which installs are asked about for updates: each with its own system's builds.
    CHECK(installedVersions(install_root, GameSystem::windows).contains("AppOne") && !installedVersions(install_root, GameSystem::mac).contains("AppOne"));
    std::filesystem::remove(game_dir / L"game.exe"); CHECK(installedGames(install_root).empty());
    // Single worker: incomplete grants cannot be injected; logout cancels an install,
    // prevents stale completion, and cannot be dropped by the next Connect.
    BackendState worker;
    auto service = makeService(std::make_unique<FakeBackend>(worker), makeVault(root / L"epic.session"), std::make_unique<FakeRunner>(worker), [] { return config; }, std::chrono::milliseconds(150));
    service->submit(Command::complete, L"AAAAAAAAAAAAAAAA");
    CHECK(wait([&] { auto s = service->take(); return s && s->state == State::error; }));
    service->submit(Command::connect); CHECK(wait([&] { auto s = service->take(); return s && s->state == State::signing_in; }));
    CHECK(wait([&] { auto s = service->take(); return s && s->failure == Failure::expired; }));
    service->submit(Command::connect); CHECK(wait([&] { auto s = service->take(); return s && s->state == State::signing_in; }));
    service->submit(Command::complete, L"AAAAAAAAAAAAAAAA");
    CHECK(wait([&] { auto s = service->take(); return s && s->state == State::connected && s->account == "account-A"; }));
    CHECK(service->install(game("not-owned"), {}));
    CHECK(wait([&] { auto s = service->takeInstall(); return s && s->error == gog::InstallError::account; })); CHECK(worker.installs == 0);
    CHECK(wait([&] { return !service->busy(); }));
    worker.block = true; worker.entered = false; CHECK(service->install(game(), {}));
    CHECK(wait([&] { return worker.entered.load(); }));
    service->submit(Command::logout); service->submit(Command::connect);
    CHECK(wait([&] { auto s = service->take(); return s && s->state == State::signing_in && s->games.empty(); }));
    CHECK(vault->load(restored) && !restored);
    worker.block = false;
    service->submit(Command::complete, L"BBBBBBBBBBBBBBBB");
    CHECK(wait([&] { auto s = service->take(); return s && s->state == State::connected && s->account == "account-B"; }));
    CHECK(vault->load(restored) && restored && restored->tokens.account == "account-B");
    // A restore while an install runs cancels it (a new generation); busy ends with it, not
    // after the install's own end, which no longer matches the generation.
    while (service->takeInstall()) {}
    worker.block = true; worker.entered = false; CHECK(service->install(game(), {}));
    CHECK(wait([&] { return worker.entered.load(); }));
    service->submit(Command::restore);
    CHECK(!service->busy());
    CHECK(wait([&] { auto s = service->takeInstall(); return s && s->state == gog::InstallState::cancelled; }));
    worker.block = false;
    CHECK(wait([&] { auto s = service->take(); return s && s->state == State::connected; }));
    CHECK(service->launch(game())); CHECK(wait([&] { auto s = service->takeLaunch(); return s && s->action.target == L"fixture.exe"; }));
    service->submit(Command::logout); service.reset(); CHECK(vault->load(restored) && !restored);
    // Shutdown before the first wait, with queued work and just after publishing
    // its result; then interrupt both the timed login wait and an active backend.
    const auto create = [&] { return makeService(std::make_unique<FakeBackend>(worker), makeVault(root / L"epic.session"), std::make_unique<FakeRunner>(worker), [] { return config; }); };
    // Adding an account preserves the previous library. A shared game has one tile and two possible owners.
    {
        auto multi = create();
        auto add = [&](std::wstring code, size_t count) {
            multi->submit(Command::connect);
            if (!wait([&] { auto s = multi->take(); return s && s->state == State::signing_in; })) return false;
            multi->submit(Command::complete, std::move(code));
            return wait([&] { auto s = multi->take(); return s && s->state == State::connected && s->accounts.size() == count; });
        };
        CHECK(add(L"AAAAAAAAAAAAAAAA", 1));
        CHECK(add(L"BBBBBBBBBBBBBBBB", 2));
        CHECK(add(L"BBBBBBBBBBBBBBBB", 2));
        multi->submit(Command::connect);
        CHECK(wait([&] { auto s = multi->take(); return s && s->state == State::signing_in && s->games.size() == 3; }));
        multi->submit(Command::cancel);
        CHECK(wait([&] { auto s = multi->take(); return s && s->accounts.size() == 2; }));
        multi.reset();
        std::vector<Session> all;
        CHECK(vault->loadAll(all) && all.size() == 2);
        CHECK(!vault->saveAll({all.front(), all.front()}));
        multi = create();
        multi->submit(Command::restore);
        Snapshot library;
        CHECK(wait([&] {
            auto s = multi->take();
            if (!s || s->state != State::connected) return false;
            library = std::move(*s); return true;
        }));
        CHECK(library.games.size() == 3 && library.owners.at("AppOne").size() == 2);
        CHECK(library.resolve(game("Only-account-B")) == "account-B");
        CHECK(library.resolve(game()).empty());
        auto tiles = library.games;
        auto played = game(); played.epic_player = "account-B";
        recent_games::apply(tiles, {{recent_games::historyKey(played, 0, {}, "account-A"), 1234}}, 0, {}, library.account, library.owners);
        CHECK(tiles.front().last_played == 1234);
        auto shared = game(); shared.epic_installer = "account-B";
        CHECK(library.resolve(shared) == "account-B" && library.resolve(shared, "account-A") == "account-A");
        CHECK(library.resolve(shared, "missing") == "account-B");
        worker.launches_b = 0;
        CHECK(multi->launch(shared));
        CHECK(wait([&] { auto s = multi->takeLaunch(); return s && s->action && worker.launches_b == 1; }));
        shared.epic_player = "account-B";
        CHECK(multi->saves(shared, {}, {}).get().outcome == cloud_saves::Outcome::synced);
        multi->submit(Command::logout, L"account-B");
        CHECK(wait([&] { auto s = multi->take(); return s && s->account == "account-A" && s->accounts.size() == 1 && s->games.size() == 2; }));
        CHECK(multi->saves(shared, {}, {}).get().outcome == cloud_saves::Outcome::unreachable);
        CHECK(multi->launch(shared));
        CHECK(wait([&] { auto s = multi->takeLaunch(); return s && !s->action && s->failure == Failure::expired; }));
        multi->submit(Command::logout, L"account-A");
        multi.reset();
        CHECK(vault->loadAll(all) && all.empty());
    }
    for (int i = 0; i < 128; ++i) {
        auto idle = create();
        if (i % 3) idle->submit(Command::restore);
        if (i % 3 == 2) CHECK(wait([&] { auto s = idle->take(); return s && s->state == State::disconnected; }));
    }
    auto signing_in = create(); signing_in->submit(Command::connect);
    CHECK(wait([&] { auto s = signing_in->take(); return s && s->state == State::signing_in; }));
    signing_in.reset();
    CHECK(vault->save(session())); worker.block = true; worker.entered = false;
    auto busy = create(); busy->submit(Command::restore);
    CHECK(wait([&] { return worker.entered.load(); }));
    busy.reset();
    if (const int failed = extrasContracts(root)) return failed;
    std::cout << "Epic account, privacy, cancellation, library merge and launch contracts passed.\n";
    return 0;
}
