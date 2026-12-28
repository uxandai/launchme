// Lossless Scaling's shortcut from its settings, where it is, and the steps to a scaled game
// (src/platform/lossless_scaling.hpp). The program, the game, the keys and the clock are all invented here.
#include "../src/platform/lossless_scaling.hpp"

#include <fstream>
#include <iostream>

#define CHECK(condition) do { if (!(condition)) { std::cerr << "lossless scaling: line " << __LINE__ << ": " #condition "\n"; return 1; } } while (false)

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
}

int main() {
    if (shortcuts() || installation() || steps() || scaling()) return 1;
    std::cout << "Lossless Scaling: its shortcut, its place and the steps passed\n";
    return 0;
}
