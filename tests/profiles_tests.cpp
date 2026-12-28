// Profiles: the file, PINs, what a child may do and see, the time limits, and the split of settings.ini.
#include "../src/platform/profiles.hpp"
#include "../src/platform/settings_owner.hpp"
#include "../src/platform/user_config.hpp"

#include <fstream>
#include <iostream>
#include <iterator>

using namespace profiles;

namespace {
int fail(int line) { std::cerr << "profiles: line " << line << '\n'; return 1; }
#define CHECK(what) do { if (!(what)) return fail(__LINE__); } while (false)

int file(const std::filesystem::path& root) {
    CHECK(load(root).store.people.size() == 1 && !load(root).damaged && load(root).store.owner().kind == Kind::owner);
    auto store = initial();
    store.people[0].name = L"Paweł";
    Profile child;
    child.id = newId(); child.name = L"Zosia"; child.kind = Kind::child; child.avatar = "fox"; child.steam_account = 76561198000000001ULL;
    child.pin = *makePin("1234");
    child.rules.collections = {"kids", "platformers"};
    child.rules.friends = true; child.rules.time = {60, 120, 480, 1200};
    store.people.push_back(child);
    store.sign_in = SignIn::chosen; store.chosen = child.id;
    CHECK(save(store, root));
    const auto back = load(root);
    CHECK(!back.damaged && back.store.people.size() == 2 && back.store.owner().name == L"Paweł");
    const auto* zosia = back.store.find(child.id);
    CHECK(zosia && zosia->kind == Kind::child && zosia->steam_account == child.steam_account && zosia->rules.collections == child.rules.collections);
    CHECK(zosia->rules.friends && !zosia->rules.chat && zosia->rules.pin_to_leave && zosia->rules.time.weekend_minutes == 120 && zosia->rules.time.to == 1200);
    CHECK(checkPin(zosia->pin, "1234") && !checkPin(zosia->pin, "1235") && signsInByItself(back.store) == child.id);
    CHECK(serialize(back.store).find("1234") == std::string::npos); // Not in the file as typed.
    CHECK(folder(root, "owner") == root && folder(root, child.id).parent_path().filename() == L"profiles");
    CHECK(folder(root, "../../etc") == root && !validId("..") && !validId("ABCDEF0123456789"));
    // Damage never opens anything: the owner is there, an unknown kind is a child, a broken PIN matches nothing.
    CHECK(parse("{").damaged && parse("{").store.people.size() == 1);
    const auto odd = parse(R"({"people":[{"id":"0123456789abcdef","name":"X","kind":"guest","pin":{"salt":"zz"}},{"id":"0123456789abcdef","name":"Y"},{"id":"bad","name":"Z"}]})");
    CHECK(odd.damaged && odd.store.people.size() == 2 && odd.store.owner().id == "owner" && odd.store.people[1].kind == Kind::child);
    CHECK(odd.store.people[1].pin.set() && !checkPin(odd.store.people[1].pin, "1234") && !checkPin(odd.store.people[1].pin, ""));
    return 0;
}

int pins() {
    CHECK(!makePin("123") && !makePin("123456789") && !makePin("12a4") && checkPin({}, ""));
    auto store = initial();
    const auto pin = *makePin("2580");
    CHECK(pin.salt != makePin("2580")->salt);
    for (int i = 0; i < 4; ++i) CHECK(tryPin(store, pin, "0000", 1000) == Try::wrong && !store.locked_until);
    CHECK(tryPin(store, pin, "0000", 1000) == Try::wrong && store.locked_until == 1030);
    CHECK(tryPin(store, pin, "2580", 1010) == Try::locked && tryPin(store, pin, "0000", 1031) == Try::wrong && store.locked_until == 1091);
    CHECK(tryPin(store, pin, "2580", 1100) == Try::right && !store.wrong_pins && !store.locked_until);
    store.locked_until = 900000; // The clock went back: no pause of days.
    CHECK(tryPin(store, pin, "2580", 1000) == Try::right);
    return 0;
}

int gate() {
    Profile owner = initial().people[0], adult, child;
    child.kind = Kind::child;
    for (const auto action : {Action::settings, Action::game_properties, Action::scripts, Action::mods, Action::uninstall, Action::stores, Action::plugins, Action::add_game,
                              Action::edit_collections, Action::browse_files, Action::browse_web, Action::private_games, Action::manage_profiles, Action::friends, Action::chat,
                              Action::screenshots, Action::companion, Action::phone, Action::install, Action::computer_settings})
        CHECK(allows(child, action) == Answer::no && allows(owner, action) == Answer::yes);
    for (const auto action : {Action::play, Action::see_details, Action::favourite, Action::volume, Action::appearance, Action::controllers, Action::avatar}) CHECK(allows(child, action) == Answer::yes);
    CHECK(allows(child, Action::leave) == Answer::ask_pin && allows(adult, Action::leave) == Answer::yes && allows(adult, Action::manage_profiles) == Answer::ask_pin);
    // A second administrator, and an adult who is not one.
    CHECK(allows(adult, Action::settings) == Answer::yes && allows(adult, Action::computer_settings) == Answer::ask_pin);
    adult.admin = true; CHECK(allows(adult, Action::manage_profiles) == Answer::yes && allows(adult, Action::computer_settings) == Answer::yes);
    child.admin = true; CHECK(!child.administrator() && allows(child, Action::settings) == Answer::no); child.admin = false;
    auto store = initial();
    adult.id = newId(); adult.name = L"Ola"; adult.pin = *makePin("4321"); child.id = newId(); child.name = L"Z"; child.pin = *makePin("1111");
    store.people.push_back(adult);
    CHECK(pinsMissing(store).empty());
    store.people.push_back(child);
    CHECK(pinsMissing(store) == std::vector<std::string>{"owner"}); // The owner has none yet, and an empty one opens nothing.
    CHECK(tryAdministrator(store, "4321", 1) == Try::right && tryAdministrator(store, "1111", 1) == Try::wrong && tryAdministrator(store, "", 1) == Try::wrong);
    CHECK(parse(serialize(store)).store.people[1].administrator() && !parse(R"({"people":[{"id":"0123456789abcdef","name":"X","kind":"child","admin":true}]})").store.people[1].administrator());
    child.rules.chat = true; CHECK(allows(child, Action::chat) == Answer::no); // Not without friends.
    child.rules.friends = true; CHECK(allows(child, Action::chat) == Answer::yes);
    // Games: only the chosen collections, and never a hidden, private or adult one, even in them.
    child.rules.collections = {"kids"};
    const std::vector<std::string> kids{"other", "kids"}, other{"other"};
    CHECK(sees(child, {.collections = &kids}) && !sees(child, {.collections = &other}) && !sees(child, {}));
    CHECK(!sees(child, {.hidden = true, .collections = &kids}) && !sees(child, {.private_game = true, .collections = &kids}) && !sees(child, {.adult = true, .collections = &kids}));
    CHECK(sees(adult, {.hidden = true}));
    return 0;
}

int time() {
    Profile child;
    child.kind = Kind::child;
    CHECK(!timeLeft(child, {}, {3, 600}).limited);
    child.rules.time = {60, 120, 0, 0};
    CHECK(timeLeft(child, {"", 15 * 60, 0}, {3, 600}).minutes == 45 && timeLeft(child, {"", 15 * 60, 0}, {6, 600}).minutes == 105);
    CHECK(timeLeft(child, {"", 3600, 0}, {3, 600}).over() && timeLeft(child, {"", 3600, 30}, {3, 600}).minutes == 30);
    child.rules.time = {0, 0, 8 * 60, 20 * 60};
    CHECK(timeLeft(child, {}, {3, 19 * 60 + 50}).minutes == 10 && timeLeft(child, {}, {3, 20 * 60}).over() && timeLeft(child, {}, {3, 479}).over());
    child.rules.time = {60, 60, 8 * 60, 20 * 60};
    CHECK(timeLeft(child, {}, {3, 19 * 60 + 50}).minutes == 10 && timeLeft(child, {}, {3, 600}).minutes == 60); // The sooner of the two.
    child.rules.time = {0, 0, 22 * 60, 6 * 60}; // Over midnight.
    CHECK(timeLeft(child, {}, {3, 23 * 60}).minutes == 7 * 60 && timeLeft(child, {}, {3, 5 * 60}).minutes == 60 && timeLeft(child, {}, {3, 12 * 60}).over());
    child.kind = Kind::adult;
    CHECK(!timeLeft(child, {}, {3, 12 * 60}).limited);
    return 0;
}

int settings(const std::filesystem::path& root) {
    using settings_owner::Owner;
    // Every setting Launchme writes is on one of the two lists.
    AppSettings all;
    all.fps_game_limits["steam:1"] = 60; all.fullscreen_told.insert("steam:1"); all.overlay_keeps_focus.insert("steam:1"); all.fullscreen_layers[L"C:\\Game.exe"] = L"~ DISABLEDXMAXIMIZEDWINDOWEDMODE"; all.companion_costumes["rin"] = "a"; all.companion_voice_ids["rin"] = "b"; all.companion_cities["rin"] = "c";
    const auto path = root / L"settings.ini";
    CHECK(saveAppSettings(all, path));
    std::ifstream input(path, std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(input), {}};
    input.close(); // Release the handle on Windows before saveAppSettings replaces path atomically.
    size_t lines = 0;
    for (size_t at = 0; at < text.size();) {
        const auto end = text.find('\n', at), equals = text.find('=', at);
        CHECK(end != std::string::npos && equals < end);
        const auto key = text.substr(at, equals - at);
        if (settings_owner::of(key) == Owner::unknown) { std::cerr << "No owner for the setting " << key << ": src/platform/settings_owner.cpp\n"; return fail(__LINE__); }
        ++lines; at = end + 1;
    }
    CHECK(lines > 300);
    // One person's choice stays theirs; the computer's is everyone's.
    const std::string owners = "language=pl\nautostart=1\nfuture_setting=7\nui_volume=80\n";
    const auto parts = settings_owner::split("language=en\nautostart=0\nfuture_setting=7\nui_volume=20\n", owners);
    CHECK(parts.persons_file == "language=en\nui_volume=20\n");
    CHECK(parts.computers_file == "language=pl\nui_volume=80\nautostart=0\nfuture_setting=7\n");
    CHECK(settings_owner::join(parts.computers_file, parts.persons_file) == "autostart=0\nfuture_setting=7\nlanguage=en\nui_volume=20\n");
    CHECK(settings_owner::of("dualsense_color_054c") == Owner::computer);
    // Two people, one computer: a volume is one's own, a ROM folder everybody's.
    const auto theirs = root / L"profiles" / L"0123456789abcdef" / L"settings.ini";
#ifdef _WIN32
    const std::wstring roms = L"C:\\roms", other = L"C:\\other";
#else
    const std::wstring roms = L"/roms", other = L"/other";
#endif
    AppSettings owner;
    owner.ui_volume = 80; owner.emulation_roms = roms; owner.tour_done = true;
    CHECK(saveAppSettings(owner, path));
    auto child = loadPersonSettings(path, theirs);
    CHECK(!child.load_failed && !child.first_start && child.tour_done && child.emulation_roms == roms && child.ui_volume == AppSettings{}.ui_volume);
    child.ui_volume = 20; child.emulation_roms = other;
    CHECK(savePersonSettings(child, path, theirs));
    const auto again = loadPersonSettings(path, theirs), owners_now = loadAppSettings(path);
    CHECK(again.ui_volume == 20 && again.emulation_roms == other);
    CHECK(owners_now.ui_volume == 80 && owners_now.emulation_roms == other);
    // An owner's file that cannot be read is never replaced by somebody else's save.
    std::ofstream(path, std::ios::binary | std::ios::trunc) << std::string("ui_volume=80\n\0\0\0", 16);
    CHECK(loadPersonSettings(path, theirs).load_failed && !savePersonSettings(child, path, theirs) && std::filesystem::file_size(path) == 16);
    CHECK(profileDirectory() == userConfigDirectory());
    setProfileDirectory(theirs.parent_path()); CHECK(profileDirectory() == theirs.parent_path()); setProfileDirectory({});
    return 0;
}
}

int main() {
    const auto root = std::filesystem::temp_directory_path() / ("launchme-profiles-" + newId());
    std::filesystem::create_directories(root);
    const int failed = file(root) + pins() + gate() + time() + settings(root);
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    if (!failed) std::cout << "Profiles: file, PINs, the gate, time and the split of settings passed\n";
    return failed;
}
