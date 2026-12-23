// Recompy's portable half: the catalogue (reading, grouping, filters), setup manifests, recognising the
// player's own copies, settings files, and installing / updating with every outside effect replaced.
#include "../src/ui/recomps_view.hpp"
#include "../src/library/recomp_install.hpp"
#include "../src/library/recomp_media.hpp"
#include "../src/library/nxnative.hpp"
#include "../src/platform/atomic_file.hpp"
#include "../src/platform/file_io.hpp"
#include "../src/platform/hashing.hpp"
#include "../src/platform/text_encoding.hpp"
#include "../src/platform/zip_archive.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>

namespace fs = std::filesystem;
using namespace recomp;

namespace {
int failures = 0;
void check(bool good, const char* what, int line) { if (!good) { std::cerr << "line " << line << ": " << what << '\n'; ++failures; } }
#define CHECK(condition) check((condition), #condition, __LINE__)

void put(const fs::path& file, std::string_view bytes) {
    std::error_code ec; fs::create_directories(file.parent_path(), ec);
    std::ofstream(file, std::ios::binary | std::ios::trunc).write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}
std::string get(const fs::path& file) { return file_io::readText(file, 1 << 20); }

constexpr const char* catalogue = R"JSON({"catalogVersion":1,"updated":"2026-12-20","origins":[{"id":"n64","name":"Nintendo 64"},{"id":"x360","name":"Xbox 360"}],
"titles":[{"id":"zelda","name":"Zelda","pick":"pc:best"}],"banner":["best"],
"apps":[
{"id":"best","name":"Best Port","game":"Zelda","origin":"n64","repo":"a/best","tag":"v2","version":"2","downloads":10,"stars":5,"title":"zelda","order":0,"genre":"rpg",
 "cover":"https://recompstore.com/media/a.jpg","hero":"https://evil.example/x.jpg","size":"1.5 MB","added":"2026-01-01",
 "assets":{"windows":"best-*.zip"},"files":{"windows":{"name":"best-2.zip","sha256":"AA","scan":"green"}},
 "launcher":{"format":1,"inputs":[{"id":"game","label":"ROM","formats":[{"type":"file","extensions":["z64"]}]}],"start":{"program":["best.exe"]}}},
{"id":"popular","name":"Popular Port","game":"Zelda","origin":"n64","repo":"b/popular","tag":"v1","downloads":99,"title":"zelda","assets":{"windows":"p*.exe"},"ai":{"uses":["code"]}},
{"id":"tux","name":"Tux","origin":"x360","repo":"c/tux","tag":"release/1","linux_tag":"l1","downloads":50,"description":"# About\nA _fine_ **port** of `snake_case` [here](https://x.example/y). 2 * 3","assets":{"linux":"tux*.AppImage"},"files":{"linux":{"name":"tux 1.AppImage"}}},
{"id":"bad","name":"Bad","origin":"x360","repo":"d/bad","tag":"1","assets":{"windows":"bad.zip"},"files":{"windows":{"name":"../bad.zip","scan":"red"}}},
{"id":"../escape","name":"No","repo":"e/f","assets":{"windows":"x"}},
{"id":"soon","name":"Soon","repo":"g/h","soon":true}
]})JSON";

void catalogTests() {
    const auto catalog = parseCatalog(catalogue);
    CHECK(catalog.has_value());
    if (!catalog) return;
    CHECK(catalog->apps.size() == 5 && !catalog->find("../escape"));
    const auto& best = *catalog->find("best");
    CHECK(best.windows.easy && best.windows.sha256.empty() && best.hero.empty() && !best.cover.empty() && best.title() == L"Zelda");
    CHECK(catalog->originName("n64") == L"Nintendo 64" && catalog->originName("zx") == L"zx");
    CHECK(catalog->find("bad")->windows.file.empty() && blocked(catalog->find("bad")->windows));
    CHECK(downloadUrl(best, best.windows, best.windows.file) == L"https://github.com/a/best/releases/download/v2/best-2.zip");
    const auto& tux = *catalog->find("tux");
    CHECK(tux.gnu.tag == "l1" && downloadUrl(tux, tux.gnu, tux.gnu.file) == L"https://github.com/c/tux/releases/download/l1/tux%201.AppImage");
    CHECK(tux.description == L"About\nA fine port of snake_case here. 2 * 3"); // Markdown's marks are not text.
    CHECK(downloadUrl(best, best.windows, "../x").empty());
    CHECK(!systemFor(tux, System::windows) && systemFor(best, System::gnu_linux) == System::windows);
    CHECK(matches("best-*.ZIP", "Best-2.zip") && !matches("best-*.zip", "best-2.7z") && matches("*", ""));
    CHECK(sizeBytes("1.5 MB") == 1536 * 1024 && sizeBytes("2 GB") == 2147483648ull && sizeBytes("?") == 0);

    Filter filter;
    auto shown = select(*catalog, filter, System::windows, {});
    CHECK(shown.size() == 2 && catalog->apps[shown[0].app].id == "best" && shown[0].versions.size() == 2); // The group stands by its 99.
    CHECK(catalog->apps[select(*catalog, filter, System::windows, {"popular"})[0].app].id == "popular"); // What is installed represents the game.
    filter.easy = true; CHECK(select(*catalog, filter, System::windows, {}).size() == 1);
    filter = {}; filter.no_ai = true; CHECK(select(*catalog, filter, System::windows, {})[0].versions.size() == 1);
    filter = {}; filter.query = L"zel BEST"; CHECK(select(*catalog, filter, System::windows, {}).size() == 1);
    filter = {}; filter.origin = "x360"; CHECK(select(*catalog, filter, System::gnu_linux, {}).size() == 2);
    CHECK(versionsOf(*catalog, best, System::windows).size() == 2);
    CHECK(!parseCatalog("{}") && !parseCatalog("nope"));

    // The second list: only projects the catalogue does not have, for computers, by their pages.
    const auto known = best.repo;
    auto more = parseList(R"([{"id":"a","game":"New Game","console":"PS2","project":"NewRecomp","url":"https://github.com/who/new-game/","stage":"Working","platforms":["Linux","Android"],"note":"Runs."},
        {"id":"b","game":"X","console":"N64","project":"Known","url":"https://github.com/)" + known + R"(","stage":"Beta","platforms":["Windows"]},
        {"id":"c","game":"Phone","console":"Other","url":"https://github.com/who/phone","stage":"Working","platforms":["iOS"]},
        {"id":"d","game":"Gone","console":"PS1","url":"https://github.com/who/gone","stage":"Taken down","platforms":["Windows"]},
        {"id":"e","game":"Deep","console":"PS1","url":"https://github.com/who/gone/tree/main","stage":"Beta","platforms":["Windows"]},
        {"id":"f","game":"Site","console":"PS1","url":"https://example.com/","stage":"Beta","platforms":["Windows"]}, 3])");
    CHECK(more && more->apps.size() == 2 && more->apps[0].origin == "ps2" && projectUrl(more->apps[0]) == L"https://github.com/who/new-game");
    CHECK(!parseList("{}") && !parseList("[]"));
    auto whole = *catalog;
    merge(whole, std::move(*more));
    CHECK(whole.apps.size() == catalog->apps.size() + 1 && whole.find("list-a") && !whole.find("list-b"));
    filter = {}; filter.origin = "ps2";
    CHECK(select(whole, filter, System::gnu_linux, {}).size() == 1 && select(whole, filter, System::windows, {}).empty() && !systemFor(*whole.find("list-a"), System::gnu_linux));
    filter.easy = true; CHECK(select(whole, filter, System::gnu_linux, {}).empty());
}

void loadTests(const fs::path& root) {
    int asked = 0; bool online = true;
    const Download download = [&](const std::wstring&, const fs::path& file) { ++asked; if (online) put(file, catalogue); return online; };
    auto first = loadCatalog(root, 1000, 100, download);
    CHECK(first.catalog && first.fetched && asked == 1);
    CHECK(loadCatalog(root, 1050, 100, download).catalog && asked == 1); // Within its time: the copy.
    online = false;
    const auto offline = loadCatalog(root, 2000, 100, download);
    CHECK(offline.catalog && offline.failed && offline.age == 1000 && asked == 2);
    online = true; put(root / "catalog.json", "damaged");
    CHECK(loadCatalog(root, 1050, 100, download).catalog.has_value());
}

constexpr const char* manifest_text = R"JSON({"format":1,
"inputs":[{"id":"game","label":"Your disc (USA): .iso","formats":[{"type":"file","extensions":["iso"]},{"type":"folder"}],"check":{"ids":["4D5307DF"]}},
 {"id":"dlc1","role":"dlc","optional":true,"label":"DLC","formats":[{"type":"file"}],"into":"dlc","name":"pack.bin"},
 {"id":"dlss","role":"runtime","shared":"nvidia.dlss","optional":true}],
"prepare":{"program":["tool.exe","tool.sh"],"args":["--iso","{input:game}","--dlc={input:dlc1}","--out={data}/build"],"done":["{data}/build/ok"],"options":[{"id":"hd","label":"HD","args":["--hd"],"default":true},{"id":"mac","label":"M","args":[],"os":["macos"]}]},
"start":{"program":["game.exe","game.sh"],"args":["--data","{data}","--dlc","{input:dlc1}"],"env":{"GAME_DATA":"{data}","PATH":"/evil","LD_PRELOAD":"x"}},
"config":[{"format":"ini","file":[{"path":"{data}/x.ini","if":"{install}/none"},{"path":"{install}/game.ini"}],"game_path":"Paths/iso","ensure":{"vsync":"1"},"new":{"Video/scale":"2"}}],
"saves":["{data}/saves","{data}/*.sav"]})JSON";

void manifestTests(const fs::path& root) {
    const auto manifest = parseManifest(manifest_text, System::windows);
    CHECK(manifest.has_value());
    if (!manifest) return;
    CHECK(manifest->inputs.size() == 2 && manifest->inputs[0].folder && manifest->inputs[0].extensions.size() == 1 && manifest->inputs[0].label == L"Your disc (USA)" && manifest->options.size() == 1);
    CHECK(manifest->start.environment.size() == 1);
    CHECK(!parseManifest(R"({"format":2})", System::windows));
    Context context; context.install = root / "g";
    CHECK(insidePath("{install}/../x", context).empty() && insidePath("/etc/passwd", context).empty() && insidePath("{home}/x", context).empty() && insidePath("C:/x", context).empty());
    CHECK(insidePath("bin/a.exe", context) == (root / "g" / "bin" / "a.exe").lexically_normal());
    auto arguments = expandArguments(manifest->prepare.arguments, context);
    CHECK(arguments.size() == 1); // Neither the switch nor the DLC without their files.
    context.inputs["game"] = root / "my disc.iso";
    arguments = expandArguments(manifest->prepare.arguments, context);
    CHECK(arguments.size() == 3 && arguments[0] == L"--iso" && arguments[1] == (root / "my disc.iso").wstring());
    CHECK(commandLine({L"a", L"b c", L""}) == L"a \"b c\" \"\"");
    CHECK(!complete(*manifest, {}) && complete(*manifest, {{"game", "x"}}));

    // Settings files keep their own lines.
    const std::string ini = "; mine\nvsync=\n[Video]\nscale=1\n";
    CHECK(editConfig(ini, "ini", {{"vsync", "1", false, true}, {"Video/scale", "9", false, true}, {"Paths/iso", "C:\\a b", true, false}}) ==
          "; mine\nvsync=1\n[Video]\nscale=1\n[Paths]\niso=C:\\a b\n" ||
          editConfig(ini, "ini", {{"vsync", "1", false, true}, {"Video/scale", "9", false, true}, {"Paths/iso", "C:\\a b", true, false}}) == "; mine\nvsync=1\n[Video]\nscale=1\n\n[Paths]\niso=C:\\a b\n");
    CHECK(editConfig("[a.b]\r\nx = 1\r\n", "toml", {{"a/b/x", "true", false, false}, {"a/b/y", "C:\\g", true, false}, {"top", "word", false, false}}) ==
          "top = \"word\"\r\n[a.b]\r\nx = true\r\ny = \"C:\\\\g\"\r\n");
    CHECK(editConfig("{\"keep\":1}", "json", {{"a/b", "2", false, false}, {"p", "C:\\x", true, false}}) == R"({"a":{"b":2},"keep":1,"p":"C:\\x"})");
    CHECK(editConfig("not json", "json", {{"a", "2", false, false}}) == "not json");
    CHECK(manifest->config.size() == 1 && configFile(manifest->config[0], context) == (root / "g" / "game.ini").lexically_normal());

    // A pack: one of its games is enough.
    const auto pack = parseManifest(R"({"format":1,"start":{"program":["a.exe"]},"games":[{"id":"one","name":"One","inputs":["d1"],"args":["--one"]},{"id":"two","name":"Two","inputs":["d2"]}],
        "inputs":[{"id":"d1","label":"1"},{"id":"d2","label":"2"}]})", System::windows);
    CHECK(pack && !complete(*pack, {}) && complete(*pack, {{"d2", "x"}}) && playable(*pack, {{"d2", "x"}}).size() == 1);
}

// Tiny images with only what the readers look at.
std::string xboxDisc(uint32_t title) {
    std::string image(0x10000 + 64 * 2048, '\0');
    const auto put32 = [&](size_t at, uint32_t value) { for (int i = 0; i < 4; ++i) image[at + static_cast<size_t>(i)] = static_cast<char>(value >> (8 * i)); };
    const auto big32 = [&](size_t at, uint32_t value) { for (int i = 0; i < 4; ++i) image[at + static_cast<size_t>(i)] = static_cast<char>(value >> (24 - 8 * i)); };
    std::memcpy(image.data() + 0x10000, "MICROSOFT*XBOX*MEDIA", 20);
    put32(0x10014, 33); put32(0x10018, 2048);
    const size_t table = 33 * 2048;
    std::memset(image.data() + table, 0xFF, 2048);
    const auto entry = [&](size_t at, uint16_t right, uint32_t sector, uint32_t size, uint8_t attributes, std::string_view name) {
        image[at] = image[at + 1] = 0; image[at + 2] = static_cast<char>(right); image[at + 3] = static_cast<char>(right >> 8);
        put32(at + 4, sector); put32(at + 8, size); image[at + 12] = static_cast<char>(attributes); image[at + 13] = static_cast<char>(name.size());
        std::memcpy(image.data() + at + 14, name.data(), name.size());
    };
    entry(table, 8, 34, 256, 0, "default.xex");
    entry(table + 32, 0, 35, 2048, 0x10, "data");
    std::memset(image.data() + 35 * 2048, 0xFF, 2048);
    entry(35 * 2048, 0, 36, 5, 0, "a.bin");
    std::memcpy(image.data() + 36 * 2048, "hello", 5);
    const size_t xex = 34 * 2048;
    std::memcpy(image.data() + xex, "XEX2", 4);
    big32(xex + 20, 1); big32(xex + 24, 0x00040006); big32(xex + 28, 64); big32(xex + 64 + 12, title);
    return image;
}

void mediaTests(const fs::path& root) {
    put(root / "halo.iso", xboxDisc(0x4D5307DF));
    CHECK(contentIds(root / "halo.iso") == std::vector<std::string>{"4D5307DF"});
    const auto disc = XboxDisc::open(root / "halo.iso");
    CHECK(disc && disc->find("DEFAULT.XEX") && disc->find("data/a.bin"));
    if (disc) { CHECK(disc->extract(root / "out", {}, {})); CHECK(get(root / "out" / "data" / "a.bin") == "hello"); }
    std::string rom(0x1000, '\0');
    std::memcpy(rom.data(), "\x80\x37\x12\x40", 4); std::memcpy(rom.data() + 0x3B, "NZLE", 4);
    put(root / "z.z64", rom);
    const auto ids = contentIds(root / "z.z64");
    CHECK(!ids.empty() && ids[0] == "NZLE");
    for (size_t i = 0; i + 1 < rom.size(); i += 2) std::swap(rom[i], rom[i + 1]);
    put(root / "z.v64", rom); CHECK(contentIds(root / "z.v64") == ids);
    std::string gc(0x9000, '\0'); std::memcpy(gc.data(), "GZ2E01", 6); std::memcpy(gc.data() + 0x1C, "\xC2\x33\x9F\x3D", 4);
    put(root / "gc.iso", gc); CHECK(contentIds(root / "gc.iso") == std::vector<std::string>{"GZ2E01"});
    CHECK(sameId("GZ2", "GZ2E01") && sameId("SLUS-00797", "slus_007.97") && !sameId("GZ2P01", "GZ2E01"));
    put(root / "cd.cue", "FILE \"C:\\dump\\Track 1.BIN\" BINARY\n  TRACK 01 MODE2/2352\n"); put(root / "track 1.bin", "x");
    CHECK(dataTrack(root / "cd.cue").filename().wstring() == L"track 1.bin" || dataTrack(root / "cd.cue").filename().wstring() == L"Track 1.BIN");
    CHECK(contentIds(root / "missing").empty() && contentIds(root / "cd.cue").empty());

    const auto manifest = parseManifest(manifest_text, System::windows);
    CHECK(checkInput(manifest->inputs[0], root / "halo.iso").verdict == Verdict::good);
    put(root / "other.iso", xboxDisc(0x11111111));
    const auto other = checkInput(manifest->inputs[0], root / "other.iso");
    CHECK(other.verdict == Verdict::wrong_game && other.found == "11111111");
    CHECK(checkInput(manifest->inputs[0], root / "z.z64").verdict == Verdict::wrong_kind && checkInput(manifest->inputs[0], root / "none.iso").verdict == Verdict::missing);
    CHECK(inputFor(*manifest, root / "halo.iso", {}) == 0 && inputFor(*manifest, root / "z.z64", {}) == 1);
}

std::string zipOf(const fs::path& file, const std::vector<std::pair<std::string, std::string>>& entries) {
    zip_archive::Writer zip;
    CHECK(zip.open(file));
    for (const auto& [name, bytes] : entries) CHECK(zip.add(name, bytes));
    CHECK(zip.finish());
    return hashing::fileHex(hashing::Algorithm::sha256, file);
}

void installTests(const fs::path& root) {
    const auto disc = root / "halo.iso";
    put(disc, xboxDisc(0x4D5307DF));
    // The system the test runs on decides which program name counts.
    const auto system = hostSystem();
    const std::string game = system == System::windows ? "game.exe" : "game.sh", tool = system == System::windows ? "tool.exe" : "tool.sh";
    std::string archive_bytes; int prepared = 0; bool prepare_good = true, network = true, cancel = false;
    std::vector<std::wstring> given; std::vector<Phase> phases;
    Services services;
    services.now = [] { return int64_t{5000}; };
    services.cancelled = [&] { return cancel; };
    services.unpack = [](const fs::path& archive, const fs::path& folder) { // A Mac's own tool there.
        zip_archive::Reader zip;
        if (!zip.open(archive)) return false;
        for (size_t i = 0; i < zip.entries().size(); ++i) if (!zip.extract(static_cast<int>(i), folder / zip.entries()[i].name)) return false;
        return true;
    };
    services.download = [&](const std::wstring&, const fs::path& file, const std::function<void(uint64_t)>& progress) { if (!network) return false; put(file, archive_bytes); progress(archive_bytes.size()); return true; };
    services.progress = [&](const Progress& progress) { if (phases.empty() || phases.back() != progress.phase) phases.push_back(progress.phase); };
    services.run = [&](const fs::path& program, const fs::path& folder, const std::vector<std::wstring>& arguments, const helper_process::Environment&, const std::function<void(std::string_view)>& line) {
        ++prepared; given = arguments;
        CHECK(program.filename().string() == tool);
        line("progress 0.5 Half way");
        helper_process::Result result; result.started = true; result.ok = prepare_good;
        if (prepare_good) put(folder / "recompdata" / "build" / "ok", "1"); else line("wrong-input game Not this disc");
        return result;
    };
    Request request;
    request.system = system; request.root = root / "games"; request.config = root / "config";
    request.app.id = "best"; request.app.repo = "a/best"; request.app.name = L"Best"; request.app.version = "1"; request.app.size = "1 KB";
    auto& build = system == System::windows ? request.app.windows : system == System::mac ? request.app.mac : request.app.gnu;
    build.file = "best.zip"; build.tag = "v1";
    const auto pack = [&](std::vector<std::pair<std::string, std::string>> entries) { build.sha256 = zipOf(root / "made.zip", entries); archive_bytes = file_io::readText(root / "made.zip", 1 << 20); };
    pack({{"Best-1/" + game, "one"}, {"Best-1/" + tool, "t"}, {"Best-1/old.txt", "old"}, {"Best-1/recomplauncher.json", manifest_text}});

    // Without the player's copy: unpacked, and it says what is missing.
    auto outcome = install(request, services);
    CHECK(outcome.ok() && outcome.needs_inputs && !outcome.game.ready && prepared == 0);
    request.previous = outcome.game; request.download = false; request.inputs["game"] = disc; request.options = {"hd"};
    outcome = install(request, services);
    CHECK(outcome.ok() && outcome.game.ready && prepared == 1 && outcome.game.program.filename().string() == game);
    CHECK(!given.empty() && given.back() == L"--hd" && given.front() == L"--iso");
    CHECK(get(root / "games" / "best" / "game.ini").find("iso=") != std::string::npos && get(root / "games" / "best" / "game.ini").find("scale=2") != std::string::npos);
    CHECK(phases.back() == Phase::finish);

    // An update: the release's files change, the game's own and the settings stay, saves are copied.
    const auto folder = root / "games" / "best";
    put(folder / "recompdata" / "saves" / "slot1", "save"); put(folder / "recompdata" / "a.sav", "s"); put(folder / "mine.txt", "mine");
    put(folder / "game.ini", "vsync=0\n");
    request.previous = outcome.game; request.download = true; request.app.version = "2"; build.tag = "v2";
    CHECK(updateAvailable(outcome.game, request.app));
    pack({{game, "two"}, {tool, "t"}, {"game.ini", "vsync=1\nshipped=1\n"}, {"recomplauncher.json", manifest_text}});
    outcome = install(request, services);
    CHECK(outcome.ok() && get(folder / game) == "two" && !fs::exists(folder / "old.txt") && get(folder / "mine.txt") == "mine");
    CHECK(get(folder / "game.ini").starts_with("vsync=0") && get(folder / "recompdata" / "saves" / "slot1") == "save");
    CHECK(get(root / "config" / "saves" / "best" / "5000" / "recompdata" / "saves" / "slot1") == "save" && fs::exists(root / "config" / "saves" / "best" / "5000" / "recompdata" / "a.sav"));
    CHECK(!fs::exists(root / "games" / ".launchme-best.old") && !fs::exists(root / "games" / ".launchme-best.new"));

    // A wrong checksum, a name that leaves the folder, no network, a red scan: the game stays as it was.
    request.previous = outcome.game;
    build.sha256 = std::string(64, 'a');
    CHECK(install(request, services).error == Error::checksum && get(folder / game) == "two");
    network = false; build.sha256.clear(); build.tag = "v3"; CHECK(install(request, services).error == Error::network); network = true;
    build.scan = "red"; CHECK(install(request, services).error == Error::blocked); build.scan.clear();
    cancel = true; CHECK(install(request, services).error == Error::cancelled); cancel = false;
    // The setup step refuses the disc.
    prepare_good = false; request.download = false;
    outcome = install(request, services);
    CHECK(outcome.error == Error::input && outcome.input == "game" && outcome.detail == L"Not this disc");

    // Swapping back when a file cannot be placed.
    put(root / "s" / "new" / "a", "new"); put(root / "s" / "game" / "a", "old"); put(root / "s" / "game" / "b" , "file");
    put(root / "s" / "new" / "b" / "c", "x");
    std::vector<std::string> files;
    const bool swapped = swapFiles(root / "s" / "new", root / "s" / "game", root / "s" / "back", {}, {}, files);
    CHECK(!swapped && get(root / "s" / "game" / "a") == "old" && get(root / "s" / "game" / "b") == "file");

    // The state survives a round trip.
    State state; state.root = root / L"Gry żółw"; state.games.push_back(*request.previous); state.games[0].library[""] = "abc";
    CHECK(saveState(state, root / "config"));
    const auto loaded = loadState(root / "config");
    CHECK(loaded.root == state.root && loaded.games.size() == 1 && loaded.games[0].files == state.games[0].files && loaded.games[0].library.at("") == "abc" &&
          loaded.games[0].inputs.at("game") == disc && loaded.games[0].ready && loaded.games[0].environment.size() == state.games[0].environment.size());

    // Removal: only a folder it made, saves first.
    Installed foreign = *request.previous; foreign.folder = root / "s" / "game";
    CHECK(!uninstall(foreign, root / "config", 6000) && fs::exists(foreign.folder));
    CHECK(uninstall(*request.previous, root / "config", 6000) && !fs::exists(folder) && fs::exists(root / "config" / "saves" / "best" / "6000"));
}
}

// Native Mac builds of the catalogue: chosen on a Mac, never offered elsewhere.
void macTests() {
    const auto catalog = parseCatalog(R"JSON({"catalogVersion":1,"updated":"2026-12-20","apps":[
{"id":"both","name":"Both","repo":"a/both","tag":"v1","assets":{"windows":"b.zip","macos":"b.dmg"},"files":{"windows":{"name":"b.zip"},"macos":{"name":"b.dmg"}}},
{"id":"win","name":"Win","repo":"a/win","tag":"v1","assets":{"windows":"w.zip"}},
{"id":"mac","name":"Mac","repo":"a/mac","tag":"v1","assets":{"macos":"m.zip"}}]})JSON");
    CHECK(catalog && catalog->apps.size() == 3);
    if (!catalog) return;
    CHECK(catalog->find("both")->mac.file == "b.dmg" && systemFor(*catalog->find("both"), System::mac) == System::mac);
    CHECK(systemFor(*catalog->find("win"), System::mac) == System::windows && systemFor(*catalog->find("both"), System::windows) == System::windows);
    CHECK(select(*catalog, {}, System::mac, {}).size() == 3 && select(*catalog, {}, System::windows, {}).size() == 2);
    Filter native; native.native = true;
    CHECK(select(*catalog, native, System::mac, {}).size() == 2);
}

// The Switch tab's portable half: the list, the player's files, a build with every outside effect replaced.
constexpr const char* switch_list = R"JSON({"games":[
{"name":"Kite & Star","id":"0100AAAA00010000","update":"1.4.1 (v393216)","switch2":false,"tier":"Plays on Mac","platforms":["Mac","iPhone"],"fps":"60","notes":["Fine"],
 "issues":[{"r":"nx","n":7,"open":true,"t":"Dark"},{"r":"app","n":8,"open":true,"t":"Icon"},{"r":"nx","n":9,"open":false,"t":"Old"},{"r":"else","n":1,"open":true,"t":"?"}],"engine":"Plays.","profileDate":"2026-12-06T13:55:47Z"},
{"name":"Harbor","id":"0400BBBB00020000","update":"None","switch2":true,"tier":"Profile only","platforms":[]},
{"name":"Phone Only","id":"0100CCCC00030000","tier":"Playable","platforms":["iPhone"]},
{"name":"Kite again","id":"0100AAAA00010000","tier":"Verified"},{"name":"Bad","id":"../etc","tier":"Verified"}]})JSON";

std::string package(const std::vector<std::string>& names) { // A PFS0 archive with empty files.
    std::string table, out = "PFS0";
    for (const auto& name : names) { table += name; table += '\0'; }
    const auto word = [&](uint32_t value) { for (int i = 0; i < 4; ++i) out += static_cast<char>(value >> (8 * i)); };
    word(static_cast<uint32_t>(names.size())); word(static_cast<uint32_t>(table.size())); word(0);
    return out + std::string(names.size() * 24, '\0') + table;
}
void bundle(const fs::path& app, const std::string& id) {
    put(app / "Contents" / "Info.plist", "<plist><dict><key>CFBundleExecutable</key><string>nxnative</string><key>CFBundleName</key><string>Kite &amp; Star</string>"
        "<key>CFBundleIdentifier</key><string>org.nxnative." + id + "</string><key>DMTitleID</key><string>" + id + "</string></dict></plist>");
    put(app / "Contents" / "MacOS" / "nxnative", "x");
}

void switchTests(const fs::path& root) {
    const std::string kite = "0100AAAA00010000";
    const auto list = nxnative::parseList(switch_list);
    CHECK(list && list->apps.size() == 2 && !nxnative::parseList("{}") && !nxnative::parseList("<html>"));
    if (!list) return;
    const auto* app = list->find(nxnative::gameId(kite));
    CHECK(app && app->origin == "switch" && app->genre == "works" && app->issues.size() == 2 && app->issues[0].second.ends_with(L"seedds/nxnative/issues/7") && app->issues[1].second.ends_with(L"NX2Apple/issues/8"));
    CHECK(list->apps[1].origin == "switch2" && list->apps[1].genre == "listed" && list->apps[1].version.empty());
    CHECK(nxnative::recommended("1.4.1 (v393216)") == 393216 && nxnative::recommended("1.0") == -1);
    CHECK(select(*list, {}, System::mac, {}).size() == 2 && select(*list, {}, System::windows, {}).empty());

    // The player's files: by name, by ticket, an update in the game's place, another game, unknown.
    const auto files = root / "dumps";
    const auto base = files / ("Kite [" + kite + "][v0].nsp"), update = files / "Kite [0100AAAA00010800][v393216].nsp", ticket = files / "ticket.nsp", unknown = files / "unknown.xci";
    put(base, "x"); put(update, "x"); put(files / "Kite [0100AAAA00011001][v0].nsp", "x"); put(ticket, package({"0100dddd000400000000000000000005.tik", "a.nca"})); put(unknown, "x");
    CHECK(nxnative::titleIds(ticket) == std::vector<std::string>{"0100DDDD00040000"} && nxnative::titleIds(unknown).empty());
    CHECK(nxnative::partOf("0100AAAA00010800") == nxnative::Part::update && nxnative::partOf("0100AAAA00011001") == nxnative::Part::dlc && nxnative::sameGame(kite, "0100AAAA00011001") && !nxnative::sameGame(kite, "nonsense"));
    const auto manifest = parseManifest(app->mac.manifest, System::mac);
    CHECK(manifest && manifest->inputs.size() == 4 && manifest->input("keys") && manifest->input("game"));
    if (!manifest) return;
    const auto& game = *manifest->input("game");
    CHECK(checkInput(game, base).verdict == Verdict::good && checkInput(game, update).verdict == Verdict::wrong_kind && checkInput(game, ticket).verdict == Verdict::wrong_game && checkInput(game, unknown).verdict == Verdict::unchecked);
    const auto keys = root / "prod.keys";
    put(root / "notes.keys", "hello = 1\n"); put(keys, "header_key = 00\n");
    CHECK(checkInput(*manifest->input("keys"), keys).usable() && !checkInput(*manifest->input("keys"), root / "notes.keys").usable());
    CHECK(manifest->inputs[static_cast<size_t>(inputFor(*manifest, update, {}))].id == "update" && manifest->inputs[static_cast<size_t>(inputFor(*manifest, keys, {}))].id == "keys");
    const auto owned = nxnative::scan(files);
    const auto mine = owned.find(app->id);
    CHECK(owned.size() == 2 && mine != owned.end() && mine->second.base == base && mine->second.update == update && mine->second.version == 393216 && mine->second.add_ons == 1);

    // Pictures: by ID, by name for another edition; only the shop's own addresses.
    const std::string titledb = "{\n    \"1\": {\n        \"bannerUrl\": \"https://img-eshop.cdn.nintendo.net/i/b.jpg\",\n        \"category\": [\n            \"Action\",\n            \"Other\"\n        ],\n        \"iconUrl\": \"https://evil.example/i.jpg\",\n"
        "        \"id\": \"" + kite + "\",\n        \"name\": \"Kite\",\n        \"publisher\": \"Studio\",\n        \"releaseDate\": 20240102\n    },\n    \"2\": {\n        \"iconUrl\": \"https://img-eshop.cdn.nintendo.net/i/h.jpg\",\n        \"id\": \"0100EEEE00050000\",\n        \"name\": \"Harbor\\u2122\"\n    }\n}\n";
    const auto art = nxnative::reduceArt(titledb, *list);
    CHECK(art.size() == 2 && art.at(app->id).banner.ends_with("/b.jpg") && art.at(app->id).icon.empty() && art.at(app->id).genres == "Action" && art.at(list->apps[1].id).icon.ends_with("/h.jpg"));
    bool stale = false;
    const auto fetched = nxnative::fetchArt(root / "art", *list, 1000, [&](const std::wstring&, const fs::path& file) { put(file, titledb); return true; });
    CHECK(fetched.size() == 2 && nxnative::keptArt(root / "art", 2000, stale).at(app->id).publisher == "Studio" && !stale && !fs::exists(root / "art" / "titledb.new"));
    nxnative::keptArt(root / "art", 1000 + 40 * 86400, stale); CHECK(stale);
    auto dressed = *list; nxnative::applyArt(dressed, fetched);
    CHECK(dressed.apps[0].released == "2024-01-02" && dressed.apps[0].hero == art.at(app->id).banner);

    // What a Mac needs.
    nxnative::Machine machine;
    CHECK(!nxnative::able(machine) && nxnative::atLeast("26.6", 26, 6) && !nxnative::atLeast("26.5.2", 26, 6) && nxnative::atLeast("27.0", 26, 6));
    machine.known = machine.apple_silicon = machine.metal = true; machine.system = "26.6"; machine.xcode = "/Xcode"; machine.xcode_version = "27.0"; machine.brew = "/b/brew"; machine.python = "/b/python3";
    CHECK(nxnative::able(machine));

    // The progress lines.
    nxnative::Follow follow;
    CHECK(follow.line(R"({"ev":"stage","k":2,"n":7,"name":"Shaders","step":"Compile"})") && follow.progress().total == 0);
    CHECK(follow.line(R"({"ev":"progress","k":2,"name":"Shaders","step":"Compile","frac":0.5,"eta":120})") && follow.progress().done == 500 && follow.progress().text.starts_with(L"2/7"));
    CHECK(!follow.line(R"({"ev":"say","msg":"[RED] No space"})") && follow.error == "No space" && !follow.line("plain text"));

    // A game's settings: schema, saved choices, only differences written.
    const std::string settings_text = R"({"schema":1,"game":"0100AAAA00010000","settings":[
{"env":"DM_FPS","kind":"choice","section":"Game","label":"Frame rate","note":"","default":"60","options":[["30","30 fps"],["60","60 fps"]]},
{"env":"DM_SCALE","kind":"range","section":"Performance","label":"Scale","note":"","default":"1.0","min":0.5,"max":2,"step":0.25},
{"env":"DM_MOTION","kind":"toggle","section":"Controls","label":"Motion","note":"","default":"1","on":"1","off":"0"},
{"env":"DM_SENS","kind":"choice","section":"Controls","label":"Sensitivity","note":"","default":"a","options":[["a","A"],["b","B"]],"needs":"DM_MOTION=1"},
{"env":"PATH","kind":"toggle","section":"Game","label":"No","note":"","default":"1","on":"1","off":"0"}]})";
    auto settings = nxnative::parseSettings(settings_text);
    CHECK(settings.size() == 4 && nxnative::parseSettings(R"({"schema":2,"settings":[]})").empty());
    if (settings.size() != 4) return;
    settings[0].move(1); CHECK(settings[0].value == "30" && settings[0].shown() == L"30 fps");
    settings[1].move(1); CHECK(settings[1].value == "1.25"); settings[1].move(-1); CHECK(settings[1].value == "1.0");
    for (int i = 0; i < 9; ++i) settings[1].move(1);
    CHECK(settings[1].value == "2.0" && settings[1].valid("0.75") && !settings[1].valid("9") && !settings[1].valid("x"));
    CHECK(nxnative::visible(settings, settings[3])); settings[2].move(1); CHECK(!settings[2].on() && !nxnative::visible(settings, settings[3]));
    const auto made = root / "Kite.app";
    bundle(made, kite); put(made / "Contents" / "Resources" / "dm" / "launcher.json", settings_text);
    std::vector<std::wstring> calls;
    const nxnative::Run defaults = [&](const fs::path&, const std::vector<std::wstring>& arguments, const helper_process::Environment&) {
        helper_process::Result result; result.ok = result.started = true;
        if (arguments[0] == L"export") result.output = "<dict><key>launcher.DM_FPS</key><string>30</string><key>launcher.DM_SCALE</key><string>99</string></dict>";
        else { std::wstring call; for (const auto& one : arguments) call += one + L' '; calls.push_back(call); }
        return result;
    };
    auto loaded = nxnative::loadSettings(made, defaults);
    CHECK(loaded.size() == 4 && loaded[0].value == "30" && loaded[1].value == "1.0"); // One that is out of range is not taken.
    if (loaded.size() != 4) return;
    loaded[0].value = "60"; loaded[2].value = "0";
    CHECK(nxnative::saveSettings(made, loaded, defaults) && calls.size() == 2 && calls[0] == L"delete org.nxnative.0100AAAA00010000 launcher.DM_FPS " && calls[1] == L"write org.nxnative.0100AAAA00010000 launcher.DM_MOTION -string 0 ");

    // Applications made elsewhere.
    fs::create_directories(root / "Apps");
    bundle(root / "Apps" / "Kite.app", kite); put(root / "Apps" / "Other.app" / "Contents" / "Info.plist", "<plist></plist>");
    const auto found = nxnative::findApps({root / "Apps"});
    CHECK(found.size() == 1 && found[0].name == L"Kite & Star" && nxnative::installedOf(found[0]).foreign && nxnative::installedOf(found[0]).id == app->id);
    CHECK(uninstall(nxnative::installedOf(found[0]), root / "config", 1) && fs::exists(found[0].app)); // Only forgotten.

#ifndef _WIN32 // Links to the player's files need no rights there.
    int builds = 0; bool good = true; std::vector<std::wstring> linked; helper_process::Environment environment;
    Services services;
    uint64_t room = 1ull << 40; services.free_space = [&](const fs::path&) { return std::optional<uint64_t>(room); }; // Not this computer's disk.
    services.now = [] { return int64_t{77}; };
    services.fetch = [](const std::wstring&) { const std::string body = R"({"tag_name":"gui-v1"})"; HttpResponse reply; reply.status = 200; reply.body.assign(body.begin(), body.end()); return reply; };
    services.download = [](const std::wstring&, const fs::path& file, const std::function<void(uint64_t)>&) { put(file, "tar"); return true; };
    services.unpack = [](const fs::path&, const fs::path& folder) { put(folder / "nxnative-gui-v1" / "scripts" / "build_ipa_from_nsp.py", "#"); put(folder / "nxnative-gui-v1" / "README.md", "#"); return true; };
    services.run = [&](const fs::path&, const fs::path&, const std::vector<std::wstring>& arguments, const helper_process::Environment& given, const std::function<void(std::string_view)>& line) {
        helper_process::Result result; result.started = result.ok = true;
        const auto at = [&](const wchar_t* name) { const auto it = std::find(arguments.begin(), arguments.end(), name); return it == arguments.end() ? std::wstring{} : *std::next(it); };
        if (at(L"--platform").empty()) { if (arguments.size() > 2 && arguments[1] == L"venv") put(fs::path(arguments[2]) / "bin" / "python3", "x"); return result; }
        ++builds; environment = given; linked.clear();
        for (const auto& one : fs::directory_iterator(arguments[1])) linked.push_back(one.path().filename().wstring());
        CHECK(at(L"-k") == keys.wstring() && at(L"--expect-title-id") == L"0100AAAA00010000");
        if (good) bundle(at(L"-o"), kite); else { line(R"({"ev":"say","msg":"[RED] Wrong keys"})"); result.ok = false; }
        return result;
    };
    Request request;
    request.app = *app; request.system = System::mac; request.root = root / "switch"; request.config = root / "switch-config";
    request.inputs = {{"game", files}, {"keys", keys}};
    CHECK(nxnative::build(request, services, {}).error == Error::needs && builds == 0);
    room = 1ull << 30;
    CHECK(nxnative::build(request, services, machine).error == Error::space && builds == 0); // Under 10 GB free: said before anything runs.
    room = 1ull << 40;
    auto outcome = nxnative::build(request, services, machine);
    if (!outcome.ok()) std::cerr << "build error " << static_cast<int>(outcome.error) << ' ' << outcome.input << ' ' << text_encoding::utf8Lenient(outcome.detail) << '\n';
    CHECK(outcome.ok() && outcome.game.ready && outcome.game.tag == "gui-v1" && outcome.game.installed_at == 77 && outcome.game.program.filename() == "nxnative" && outcome.game.environment.size() == 1);
    CHECK(linked.size() == 4 && std::find(linked.begin(), linked.end(), L"ticket.nsp") == linked.end()); // Another game's file stays out.
    CHECK(fs::exists(base) && !fs::exists(root / "switch" / app->id / "source") && !fs::exists(root / "switch" / app->id / "build"));
    CHECK(std::any_of(environment.begin(), environment.end(), [](const auto& one) { return one.first == L"DEVELOPER_DIR" && one.second == L"/Xcode"; }));
    // A failed rebuild says why and leaves the game playable.
    request.previous = outcome.game; good = false;
    outcome = nxnative::build(request, services, machine);
    CHECK(outcome.error == Error::prepare && outcome.detail == L"Wrong keys" && fs::exists(request.previous->program));
    // Someone else's folder is not taken over.
    request.previous.reset(); fs::remove_all(root / "switch"); put(root / "switch" / app->id / "mine.txt", "mine");
    CHECK(nxnative::build(request, services, machine).error == Error::storage && get(root / "switch" / app->id / "mine.txt") == "mine");
#endif
    State state; state.switch_folder = files;
    CHECK(saveState(state, root / "folder") && loadState(root / "folder").switch_folder == files);
}

// The screen's geometry on Tryb TV and in small and large windows: nothing overlaps or leaves the
// screen, and the arrows reach everything the mouse can.
void layoutTests() {
    using namespace recomps_ui;
    const auto apart = [](const Rect& a, const Rect& b) { return a.right <= b.left + 0.5f || b.right <= a.left + 0.5f || a.bottom <= b.top + 0.5f || b.bottom <= a.top + 0.5f; };
    for (const auto& [width, height] : {std::pair{1600.0f, 900.0f}, {1279.0f, 814.0f}, {2100.0f, 900.0f}, {1600.0f, 1200.0f}, {2980.0f, 1674.0f}})
        for (const auto stage : {Stage::game, Stage::files, Stage::running, Stage::done, Stage::settings}) for (const int buttons : {1, 3, 6}) for (const int rows : {0, 2, 9}) {
            if (stage != Stage::game && buttons == 6) continue;
            const Layout layout{width, height};
            recomps_ui::State state;
            state.stage = stage;
            state.status = L"…"; state.progress = stage == Stage::running ? -2.0f : -1.0f;
            for (int i = 0; i < buttons; ++i) state.buttons.push_back({Act::play, L"Zmień pliki gry", i == 0});
            for (int i = 0; i < rows; ++i) state.rows.push_back({Act::version, i, L"Port", {}, {}, Mark::none, i == 0 && rows == 9});
            std::vector<Rect> boxes{layout.back(state)};
            for (int i = 0; i < buttons; ++i) boxes.push_back(layout.button(state, i));
            boxes.push_back(layout.status(state));
            for (int i = 0; i < rows; ++i) if (layout.shown(state, i)) boxes.push_back(layout.row(state, i));
            bool fine = true;
            for (size_t i = 0; i < boxes.size(); ++i) {
                fine &= boxes[i].left >= 0 && boxes[i].top >= 0 && boxes[i].right <= width && boxes[i].bottom <= height;
                for (size_t k = i + 1; k < boxes.size(); ++k) fine &= apart(boxes[i], boxes[k]);
            }
            if (!fine) std::cerr << "layout " << width << 'x' << height << " stage " << static_cast<int>(stage) << " buttons " << buttons << " rows " << rows << '\n';
            CHECK(fine);
            std::set<int> seen{0}; std::vector<int> open{0};
            while (!open.empty()) {
                state.focus = open.back(); open.pop_back(); layout.reveal(state);
                for (const auto& [dx, dy] : {std::pair{-1, 0}, {1, 0}, {0, -1}, {0, 1}}) if (const int next = layout.step(state, dx, dy); seen.insert(next).second) open.push_back(next);
            }
            size_t wanted = 1 + static_cast<size_t>(buttons);
            for (const auto& row : state.rows) wanted += row.actionable();
            if (seen.size() != wanted) std::cerr << "reach " << width << 'x' << height << " stage " << static_cast<int>(stage) << " buttons " << buttons << " rows " << rows << ": " << seen.size() << " of " << wanted << '\n';
            CHECK(seen.size() == wanted);
        }
}

int main(int argc, char** argv) {
    if (argc > 1) { // A real catalogue given by hand: how much of it reads.
        const auto bytes = file_io::readText(argv[1], max_catalog);
        const auto catalog = parseCatalog(bytes);
        if (!catalog) return 1;
        size_t manifests = 0, broken = 0, urls = 0;
        for (const auto& app : catalog->apps) for (const auto system : {System::windows, System::gnu_linux, System::mac}) {
            const auto& build = app.build(system);
            if (!build.file.empty() && !downloadUrl(app, build, build.file).empty()) ++urls;
            if (build.manifest.empty()) continue;
            ++manifests;
            const auto manifest = parseManifest(build.manifest, system);
            if (!manifest || !manifest->start) ++broken;
        }
        std::cout << catalog->apps.size() << " ports, " << select(*catalog, {}, System::windows, {}).size() << " games on Windows, " << select(*catalog, {}, System::gnu_linux, {}).size()
                  << " on Linux, " << manifests << " manifests (" << broken << " unreadable), " << urls << " addresses\n";
        return 0;
    }
    const auto root = fs::temp_directory_path() / ("launchme-recomps-" + std::to_string(static_cast<unsigned long long>(std::hash<std::string>{}(fs::current_path().string()))));
    std::error_code ec; fs::remove_all(root, ec); fs::create_directories(root, ec);
    catalogTests();
    layoutTests();
    loadTests(root / "catalog");
    manifestTests(root);
    mediaTests(root / "media");
    installTests(root / "install");
    macTests();
    switchTests(root / "nx");
    fs::remove_all(root, ec);
    if (failures) { std::cerr << failures << " checks failed\n"; return 1; }
    return 0;
}
