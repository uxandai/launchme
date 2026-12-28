// Lossless Scaling's shortcut from its settings, where it is, and the steps to a scaled game
// (src/platform/lossless_scaling.hpp). The program, the game, the keys and the clock are all invented here.
#include "../src/platform/lossless_engine.hpp"

#include <fstream>
#include <iostream>

#define CHECK(...) do { if (!(__VA_ARGS__)) { std::cerr << "lossless scaling: line " << __LINE__ << ": " #__VA_ARGS__ "\n"; return 1; } } while (false)

using namespace lossless_scaling;

namespace {
int shortcuts() {
    CHECK(keyOf("S") == 'S' && keyOf("s") == 'S' && keyOf("D1") == '1' && keyOf("NumPad0") == 0x60 && keyOf("F1") == 0x70 && keyOf("F24") == 0x87);
    CHECK(keyOf("D") == 'D' && keyOf("F") == 'F' && keyOf("OemTilde") == 0xC0 && keyOf("PageUp") == 0x21 && keyOf("Prior") == 0x21);
    CHECK(!keyOf("") && !keyOf("None") && !keyOf("F25") && !keyOf("F0") && !keyOf("D10") && !keyOf("NumPad10") && !keyOf("LeftCtrl") && !keyOf("1"));

    const Hotkey usual{'S', true, true};
    CHECK(parseHotkey("") == usual && parseHotkey("<Settings></Settings>") == usual); // Its own defaults.
    CHECK(parseHotkey("<?xml version=\"1.0\"?>\r\n<Settings>\r\n  <Hotkey>S</Hotkey>\r\n  <HotkeyModifierKeys>Alt Control</HotkeyModifierKeys>\r\n</Settings>") == usual);
    CHECK((parseHotkey("<HotkeyModifierKeys>Shift Windows</HotkeyModifierKeys><Hotkey>F10</Hotkey>") == Hotkey{0x79, false, false, true, true}));
    CHECK((parseHotkey("<Hotkey> D5 </Hotkey><HotkeyModifierKeys>None</HotkeyModifierKeys>") == Hotkey{'5', false, false}));
    CHECK((parseHotkey("<HotkeyModifierKeys>Control</HotkeyModifierKeys>") == Hotkey{'S', true, false}));
    CHECK((parseHotkey("<!-- <Hotkey>Q</Hotkey> --><Hotkey />") == usual));
    CHECK(!parseHotkey("<Hotkey>None</Hotkey>") && !parseHotkey("<Hotkey>Whatever</Hotkey>") && !parseHotkey("<HotkeyModifierKeys>Hyper</HotkeyModifierKeys>")); // Not guessed.
    CHECK(hotkeyText(usual) == L"Ctrl+Alt+S" && hotkeyText({0x79, false, false, true, true}) == L"Win+Shift+F10" && hotkeyText({0x65, false, false}) == L"Num 5");

    CHECK((strokes(usual, true) == std::vector<Stroke>{{0x11, true}, {0x12, true}, {'S', true}}));
    CHECK((strokes(usual, false) == std::vector<Stroke>{{'S', false}, {0x12, false}, {0x11, false}})); // The other way round.
    CHECK((strokes({0x2D, false, false}, true) == std::vector<Stroke>{{0x2D, true, true}})); // Insert, not the numeric pad's 0.
    return 0;
}

int installation() {
    const auto root = std::filesystem::temp_directory_path() / L"launchme-lossless-tests";
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    const auto steam = root / L"Steam", library = root / L"Library";
    std::filesystem::create_directories(steam / L"steamapps");
    std::filesystem::create_directories(library / L"steamapps/common/Lossless Scaling");
    CHECK(find(steam).empty() && find({}).empty());
    std::ofstream(steam / L"steamapps/libraryfolders.vdf", std::ios::binary) << "\"libraryfolders\"\n{\n\"1\"\n{\n\"path\" \"" << library.generic_string() << "\"\n}\n}\n";
    std::ofstream(library / L"steamapps/appmanifest_993090.acf", std::ios::binary) << "\"AppState\"\n{\n\"appid\" \"993090\"\n\"name\" \"Lossless Scaling\"\n\"installdir\" \"Lossless Scaling\"\n}\n";
    CHECK(find(steam).empty()); // Its manifest, not its program.
    const auto program = library / L"steamapps/common/Lossless Scaling/LosslessScaling.exe";
    std::ofstream(program, std::ios::binary) << "x";
    CHECK(std::filesystem::equivalent(find(steam), program));
    std::ofstream(library / L"steamapps/appmanifest_993090.acf", std::ios::binary) << "\"AppState\"\n{\n\"installdir\" \"../common/Lossless Scaling\"\n}\n";
    CHECK(find(steam).empty()); // Never out of the library's folder.
    std::filesystem::remove_all(root, ec);
    return 0;
}

int steps() {
    Moment m;
    CHECK(next(m) == Step::start);
    m.asked = true; CHECK(next(m) == Step::wait);
    m.waited_ms = start_limit_ms + 1; CHECK(next(m) == Step::not_started);
    m.waited_ms = 100; m.refused = true; CHECK(next(m) == Step::not_started);
    m = {}; m.running = m.in_front = true; m.front_ms = steady_ms; CHECK(next(m) == Step::send);
    m.asked = true; m.running_ms = settle_ms - 1; CHECK(next(m) == Step::wait); // Started just now: not listening yet.
    m.running_ms = settle_ms; CHECK(next(m) == Step::send);
    m.front_ms = steady_ms - 1; CHECK(next(m) == Step::wait);
    m.front_ms = steady_ms; m.held = true; CHECK(next(m) == Step::wait);
    m.held = m.in_front = false; m.front_ms = 0; m.running_ms = front_limit_ms + 1; CHECK(next(m) == Step::not_in_front);
    m.alive = false; CHECK(next(m) == Step::game_gone);
    return 0;
}

int scaling() {
    struct World {
        uint64_t clock = 1000;
        uint64_t runs_at = 0, front_at = 0, held_until = 0; // 0: never.
        int starts = 0;
        bool starts_well = true;
        std::vector<Stroke> keys;
        uint64_t pressed_at = 0;
    } world;
    Backend backend;
    backend.program = [] { return std::filesystem::path(L"C:\\Lossless Scaling\\LosslessScaling.exe"); };
    backend.hotkey = [] { return std::optional<Hotkey>(Hotkey{}); };
    backend.running = [&] { return world.runs_at && world.clock >= world.runs_at; };
    backend.start = [&](const std::filesystem::path&) { ++world.starts; if (world.starts_well) world.runs_at = world.clock + 1000; return world.starts_well; };
    backend.held = [&] { return world.clock < world.held_until; };
    backend.send = [&](const std::vector<Stroke>& list) { if (world.keys.empty()) world.pressed_at = world.clock; world.keys.insert(world.keys.end(), list.begin(), list.end()); return true; };
    backend.now = [&] { return world.clock; };
    backend.sleep = [&](int ms) { world.clock += static_cast<uint64_t>(ms); };
    const Game game{[] { return true; }, [&] { return world.front_at && world.clock >= world.front_at; }};
    const auto never = [] { return false; };
    const auto one_press = [&] { return world.keys.size() == 6 && world.keys[2] == Stroke{'S', true} && world.keys[3] == Stroke{'S', false}; };

    world.runs_at = 1; world.front_at = 1400; // Running; the game comes back as Guide goes.
    CHECK(scale(backend, game, never) == Result::sent && !world.starts && one_press() && world.pressed_at >= 1400 + steady_ms);
    world = {}; world.front_at = 1; // Not running: started, given its moment, and only then.
    CHECK(scale(backend, game, never) == Result::sent && world.starts == 1 && one_press() && world.pressed_at >= world.runs_at + settle_ms);
    world = {}; world.runs_at = 1; world.front_at = 1; world.held_until = 3000; // The player still holds Shift.
    CHECK(scale(backend, game, never) == Result::sent && one_press() && world.pressed_at >= 3000);
    world = {}; world.runs_at = 1; // The game never comes to the front: nothing is pressed.
    CHECK(scale(backend, game, never) == Result::not_in_front && world.keys.empty());
    world = {}; world.front_at = 1; world.starts_well = false;
    CHECK(scale(backend, game, never) == Result::not_started && world.starts == 1 && world.keys.empty());
    world = {}; world.runs_at = 1;
    CHECK(scale(backend, {[] { return false; }, [] { return true; }}, never) == Result::game_gone && world.keys.empty());
    CHECK(scale(backend, game, [] { return true; }) == Result::stopped && world.keys.empty());
    auto other = backend;
    other.hotkey = [] { return std::optional<Hotkey>{}; };
    CHECK(scale(other, game, never) == Result::no_hotkey && world.keys.empty());
    other.program = [] { return std::filesystem::path{}; };
    CHECK(scale(other, game, never) == Result::not_installed && startBefore(other) == Result::not_installed && !world.starts);

    world = {}; CHECK(startBefore(backend) == Result::sent && world.starts == 1);
    world = {}; world.runs_at = 1; CHECK(startBefore(backend) == Result::sent && !world.starts); // Already there.
    world = {}; world.starts_well = false; CHECK(startBefore(backend) == Result::not_started && world.keys.empty());
    return 0;
}

#ifdef _WIN32 // Its paths are Windows'.
std::string profileText(const std::string& title, const std::string& path, const std::string& frames) {
    return "    <Profile>\r\n      <Title>" + title + "</Title>\r\n" + (path.empty() ? "" : "      <Path>" + path + "</Path>\r\n") +
           "      <AutoScale>false</AutoScale>\r\n      <AutoScaleDelay>0</AutoScaleDelay>\r\n      <ScalingType>Off</ScalingType>\r\n      <LSFG3Mode1>FIXED</LSFG3Mode1>\r\n"
           "      <LSFG3Multiplier>2</LSFG3Multiplier>\r\n      <LSFG3Target>60</LSFG3Target>\r\n      <FrameGeneration>" + frames + "</FrameGeneration>\r\n      <NewThing>7</NewThing>\r\n    </Profile>\r\n";
}
std::string settingsText(const std::string& profiles, const std::string& tray = "false") {
    return "<?xml version=\"1.0\" encoding=\"utf-8\"?>\r\n<Settings>\r\n  <Hotkey>S</Hotkey>\r\n  <CloseToTray>" + tray + "</CloseToTray>\r\n"
           "  <FrameGenerationCollapsed>false</FrameGenerationCollapsed>\r\n  <GameProfiles>\r\n" + profiles + "  </GameProfiles>\r\n</Settings>";
}

int gameProfiles() {
    const auto first = profileText("Domy\xC5\x9Blne", "", "Off"), split = profileText("Split", "C:\\Gry\\Split\\Split.exe", "LSFG3");
    const auto xml = settingsText(first + split);
    const ProfileGame known{L"Split", L"C:\\gry\\split\\", {}}, fresh{L"R&D <1>", L"D:\\Steam\\steamapps\\common\\R&D", {}};
    CHECK(known.usable() && fresh.usable() && !ProfileGame{L"x", L"D:\\", {}}.usable() && !ProfileGame{L"x", {}, {}}.usable() && !ProfileGame{L"x", L"D:\\a;b", {}}.usable());
    CHECK((profileOf(xml, known) == Profile{"Off", "LSFG3", false, 2, 60, false}) && (profileOf(xml, fresh) == Profile{}));
    // Its own profile: only the changed values, in place.
    const Profile wanted{"LS1", "LSFG3", true, 2, 120, true};
    const auto changed = withProfile(xml, known, wanted);
    CHECK(changed && profileOf(*changed, known) == wanted && profileOf(*changed, fresh) == Profile{} && changed->find("<Path>") == changed->rfind("<Path>"));
    CHECK(changed->starts_with(xml.substr(0, xml.find("<Title>Split"))) && withProfile(*changed, known, *profileOf(xml, known)) == xml); // And back, byte for byte.
    // None yet: a copy of the default one, last, for everything in the game's folder.
    const auto added = withProfile(xml, fresh, wanted);
    CHECK(added && profileOf(*added, fresh) == wanted && profileOf(*added, known) == profileOf(xml, known));
    CHECK(added->find("    <Profile>\r\n      <Title>R&amp;D &lt;1&gt;</Title>\r\n      <Path>D:\\Steam\\steamapps\\common\\R&amp;D\\*</Path>\r\n      <AutoScale>true</AutoScale>") != std::string::npos);
    CHECK(added->starts_with(xml.substr(0, xml.find("  </GameProfiles>") - 2)) && added->ends_with("    </Profile>\r\n  </GameProfiles>\r\n</Settings>"));
    CHECK(withProfile(*added, fresh, Profile{}) && withProfile(*added, fresh, Profile{})->find("R&amp;D &lt;1&gt;") == added->find("R&amp;D &lt;1&gt;")); // The same one again.
    // By its program, or a file's bare name among several paths.
    const ProfileGame program{L"Split", L"C:\\Gry\\Split", L"C:\\Gry\\Split\\Split.exe"}, other{L"Other", L"C:\\Gry\\Split", L"C:\\Gry\\Split\\Other.exe"};
    CHECK(profileOf(xml, program)->frames == "LSFG3" && profileOf(xml, other)->frames == "Off");
    CHECK(profileOf(settingsText(first + profileText("Two", "a.exe; SPLIT.EXE", "LSFG2")), program)->frames == "LSFG2");
    CHECK(withProfile(xml, other, wanted)->find("<Path>C:\\Gry\\Split\\Other.exe</Path>") != std::string::npos);
    // Not understood: left alone.
    CHECK(!profileOf("", known) && !profileOf(settingsText(""), known) && !profileOf(settingsText(split), known) && !withProfile("<Settings />", known, wanted));
    CHECK(!profileOf(settingsText("    <Profile>\r\n      <Title>Old</Title>\r\n      <ScalingType>Off</ScalingType>\r\n    </Profile>\r\n"), known));
    CHECK(!staysOnClose(xml) && staysOnClose(settingsText(first, "true")));

    struct World { std::string file; bool running = false, closes = true, writes = true, starts_well = true; int starts = 0, stores = 0, quits = 0; uint64_t clock = 0; } world;
    Backend backend;
    backend.program = [] { return std::filesystem::path(L"C:\\Lossless Scaling\\LosslessScaling.exe"); };
    backend.running = [&] { return world.running; };
    backend.start = [&](const std::filesystem::path&) { ++world.starts; return world.running = world.starts_well; };
    backend.now = [&] { return world.clock; };
    backend.sleep = [&](int ms) { world.clock += static_cast<uint64_t>(ms); };
    CHECK(apply(backend, known, wanted) == Applied::unreadable);
    backend.settings = [&]() -> std::optional<std::string> { return world.file.empty() ? std::nullopt : std::optional(world.file); };
    backend.store = [&](const std::string& text) { ++world.stores; if (world.writes) world.file = text; return world.writes; };
    backend.quit = [&] { ++world.quits; if (world.closes) { world.running = false; world.file.insert(world.file.find("<Hotkey>"), "<Closed>1</Closed>"); } return true; };
    CHECK(apply(backend, known, wanted) == Applied::unreadable && !world.stores);
    world.file = xml; CHECK(apply(backend, known, wanted) == Applied::done && world.file == *changed && !world.starts && !world.quits);
    CHECK(apply(backend, known, wanted) == Applied::done && world.stores == 1); // Nothing to change.
    world = {xml, true}; // Running: closed, then what it wrote on its way out is changed, and it is back.
    CHECK(apply(backend, known, wanted) == Applied::done && world.quits == 1 && world.starts == 1 && world.running && world.file.find("<Closed>1</Closed>") != std::string::npos && profileOf(world.file, known) == wanted);
    world = {xml, true, false}; CHECK(apply(backend, known, wanted) == Applied::running && world.file == xml && !world.starts && !world.stores);
    world = {settingsText(first, "true"), true}; CHECK(apply(backend, known, wanted) == Applied::running && !world.quits); // Its X only hides it.
    world = {xml, true, true, false}; CHECK(apply(backend, known, wanted) == Applied::not_written && world.starts == 1);
    world = {xml, true, true, true, false}; CHECK(apply(backend, known, wanted) == Applied::not_started && world.stores == 1);
    return 0;
}
#else
int gameProfiles() { return 0; }
#endif
}

int engine() {
    CHECK(known("3.3.0.0") && known("3.3.1.0") && !known("3.2.2.0") && !known("3.30.0.0") && !known("3.4.0.0") && !known(""));
    CHECK(std::string_view(generatorOf("3.3.0.0")) == "LSFG4" && std::string_view(generatorOf("3.2.2.0")) == "LSFG3" && std::string_view(generatorOf("")) == "LSFG3");
    // The call as one line, and back.
    EngineSettings s;
    s.type = 2; s.factor = 1.75f; s.vrs = true; s.frames = 1; s.multiplier = 3; s.gpu = 2; s.setup = 5; s.hdr = true;
    const auto line = engineLine(s);
    CHECK(parseEngineLine(line) == s && std::count(line.begin(), line.end(), ' ') == 32);
    CHECK(!parseEngineLine("") && !parseEngineLine("1 2 3") && !parseEngineLine(line + " 1") && !parseEngineLine(line.substr(0, line.size() - 1) + "x"));

#ifdef _WIN32 // Its paths are Windows'.
    // What the player set in its window is kept, what is chosen here goes on top; the numbers are the library's.
    const std::string xml = "<Settings>\n  <GameProfiles>\n    <Profile>\n      <Title>Default</Title>\n      <AutoScale>false</AutoScale>\n      <ScalingType>Off</ScalingType>\n"
        "      <ScalingFitMode>Fullscreen</ScalingFitMode>\n      <FSRType>OPTIMIZED</FSRType>\n      <LS1Type>PERFORMANCE</LS1Type>\n      <Sharpness>7</Sharpness>\n      <LS1Sharpness>2</LS1Sharpness>\n"
        "      <LSFG2Mode>X3</LSFG2Mode>\n      <LSFG3Mode1>FIXED</LSFG3Mode1>\n      <LSFG3Multiplier>2</LSFG3Multiplier>\n      <LSFG3Target>60</LSFG3Target>\n      <FrameGeneration>Off</FrameGeneration>\n"
        "      <LSFGFlowScale>50</LSFGFlowScale>\n      <SyncMode>VSYNC1</SyncMode>\n      <DrawFps>true</DrawFps>\n      <CaptureApi>DXGI</CaptureApi>\n      <PreferredGpuId>1</PreferredGpuId>\n      <MaxFrameLatency>999</MaxFrameLatency>\n"
        "    </Profile>\n  </GameProfiles>\n</Settings>";
    const ProfileGame game{L"Split", L"C:\\Gry\\Split", {}};
    auto wanted = *profileOf(xml, game);
    CHECK(wanted.flow == 50 && wanted.sync == "VSYNC1" && !wanted.light && wanted.latency == 3); // 999: not one it has.
    wanted.scaling = "FSR"; wanted.frames = "LSFG4"; wanted.adaptive = true; wanted.target = 120;
    auto chosen = engineSettings(xml, game, wanted);
    CHECK(chosen.type == 2 && chosen.subtype == 1 && chosen.sharpness == 7 && chosen.fit == 1 && chosen.frames == 1 && chosen.frame_mode == 1 && chosen.target == 120);
    CHECK(chosen.flow == 50 && chosen.sync == 2 && !chosen.fps && chosen.gpu == 1 && chosen.latency == 3 && chosen.capture == 0);
    chosen = engineSettings(xml, game, {"LS1", "LSFG2", true, 3, 60, false});
    CHECK(chosen.type == 1 && chosen.subtype == 1 && chosen.sharpness == 2 && chosen.frames == 3 && chosen.frame_mode == 1 && chosen.multiplier == 3);
    wanted.flow = 75; wanted.sync = "OFF"; wanted.latency = 1; // Written and read back; the graphics card stays.
    const auto advanced = withProfile(xml, game, wanted);
    CHECK(advanced && profileOf(*advanced, game) == wanted && advanced->find("<LSFGFlowScale>75<") != std::string::npos);
    chosen = engineSettings(*advanced, game, wanted);
    CHECK(chosen.flow == 75 && chosen.sync == 0 && chosen.latency == 1 && chosen.gpu == 1);
    wanted.light = true;
    CHECK(engineSettings(*advanced, game, wanted).size == 1 && !withProfile(*advanced, game, wanted)); // An element that file has not.
#endif
    const auto fresh = engineSettings("", {}, {"Off", "LSFG4", false, 2, 60, false}); // Never run: its usual values.
    CHECK(fresh.type == 0 && fresh.frames == 1 && fresh.frame_mode == 0 && fresh.gsync && fresh.sync == 1);
    return 0;
}

int session() {
    using Process = Seen::Process;
    struct World {
        Seen seen;
        int opens = 0, closes = 0, applies = 0, scales = 0;
        bool starts = true, takes = true;
        EngineSettings last;
    } world;
    Engine fake;
    fake.open = [&] { ++world.opens; world.seen = {}; if (world.starts) world.seen.process = Process::ready; else world.seen.failed = true; };
    fake.close = [&] { ++world.closes; world.seen = {}; };
    fake.apply = [&](const EngineSettings& s) { ++world.applies; world.last = s; };
    fake.scale = [&](uintptr_t window, const EngineSettings& s) { ++world.scales; world.last = s; world.seen.window = window; if (world.takes) { world.seen.status = 2; world.seen.picture = true; } else world.seen.error = 3; };
    fake.seen = [&] { return world.seen; };
    uint64_t now = 1000;
    const Session::Look game{true, 7, false}, panel{true, 0, true}, held{true, 7, true}, elsewhere{true, 0, false};
    const auto run = [&](Session& one, const Session::Look& look, uint64_t ms) { for (const auto end = now + ms; now < end; now += 50) one.tick(look, now); };
    EngineSettings first, second;
    first.frames = 1; second.frames = 1; second.multiplier = 3;

    Session one(fake); // From the panel: ready behind it, asked for once the game is in front, exactly once.
    one.tick(game, now); CHECK(!world.opens && !one.wanted());
    one.want(first, 0); run(one, held, 500); CHECK(world.opens == 1 && !world.scales && !one.on());
    run(one, game, 600); CHECK(world.scales == 1 && one.on() && world.last == first);
    run(one, game, 20000); CHECK(world.scales == 1 && world.opens == 1 && !world.closes);
    // Over the panel it is set aside: a change goes in at once and it comes back by itself.
    world.seen.status = 1; world.seen.picture = false; one.change(second); run(one, panel, 500);
    CHECK(world.applies == 1 && world.last == second && !world.closes);
    world.seen.status = 2; world.seen.picture = true; run(one, game, 3000); CHECK(world.scales == 1 && !world.closes && one.on());
    // A game that keeps the front under the panel: closed at once, ready again behind it, and asked anew after it.
    one.change(first); run(one, held, 1000); CHECK(world.closes == 1 && world.opens == 2 && world.scales == 1 && one.wanted() && one.generates());
    run(one, game, 1000); CHECK(world.closes == 1 && world.opens == 2 && world.scales == 2 && world.last == first && one.on());
    one.change(first); run(one, game, 500); CHECK(world.closes == 1); // The same again: nothing.
    // Behind another program it lets go by itself; when it does not, it is closed, and back with the game.
    run(one, elsewhere, 1500); CHECK(world.closes == 2 && one.wanted());
    run(one, game, 1000); CHECK(world.scales == 3 && one.on());
    // Another window of the same game.
    run(one, {true, 8, false}, 1500); CHECK(world.scales == 4 && world.seen.window == 8);
    one.tick({false, 0, false}, now); CHECK(!one.wanted() && one.takeProblem() == Session::Problem::none && world.seen.process == Process::none);

    world = {}; Session late(fake); // With the game: a while in front first.
    late.want(first, 5000); run(late, game, 4900); CHECK(!world.scales); run(late, game, 1000); CHECK(world.scales == 1 && late.on());
    late.stop(); CHECK(!late.wanted() && world.closes == 1);

    world = {}; world.takes = false; Session refused(fake); // Three times, further apart, and it is said once.
    refused.want(first, 0); run(refused, game, 20000);
    CHECK(world.scales == 3 && !refused.wanted() && refused.takeProblem() == Session::Problem::not_taken && refused.takeProblem() == Session::Problem::none);
    world = {}; world.starts = false; Session broken(fake);
    broken.want(first, 0); run(broken, game, 5000);
    CHECK(world.opens == 1 && !broken.wanted() && broken.takeProblem() == Session::Problem::not_started);
    Session none; none.want(first, 0); CHECK(!none.wanted()); // No engine here.
    return 0;
}

int main() {
    if (shortcuts() || installation() || steps() || scaling() || gameProfiles() || engine() || session()) return 1;
    std::cout << "Lossless Scaling: its shortcut, its place and the steps passed\n";
    return 0;
}
