// The power modes' names, a handheld's limits, a battery's draw and time from /sys (src/platform/power_plan.hpp),
// and the drawer page's rows and geometry (src/ui/drawer_page.hpp).
#include "../src/platform/library_state.hpp"
#include "../src/platform/power_plan.hpp"
#include "../src/ui/drawer_page.hpp"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>

using namespace power_plan;
namespace fs = std::filesystem;
static int failures = 0;
#define CHECK(condition) do { if (!(condition)) { ++failures; std::printf("FAIL %d: %s\n", __LINE__, #condition); } } while (0)

static void put(const fs::path& file, const char* text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text << '\n';
}

static void names() {
    CHECK(modeOf("power-saver") == Mode::saver && modeOf("low-power") == Mode::saver && modeOf("quiet") == Mode::saver);
    CHECK(modeOf("Balanced") == Mode::balanced && modeOf("performance") == Mode::performance && modeOf("custom") == Mode::custom);
    CHECK(!modeOf("balanced-performance") && !modeOf(""));
    std::vector<Mode> modes;
    // The daemons' own order does not matter; two names of one mode are one mode, the first.
    const auto kept = namesByMode({"performance", "custom", "low-power", "balanced", "quiet", "max-power"}, modes);
    CHECK((modes == std::vector<Mode>{Mode::saver, Mode::balanced, Mode::performance, Mode::custom}));
    CHECK((kept == std::vector<std::string>{"low-power", "balanced", "performance", "custom"}));
    CHECK(modesOf({}).empty());
    for (const auto mode : {Mode::saver, Mode::balanced, Mode::performance, Mode::custom}) CHECK(modeOfKey(key(mode)) == mode);
    CHECK(!modeOfKey("") && !modeOfKey("turbo"));
}

static void limits() {
    const auto ally = allyLimits("ROG Ally RC71L_RC71L", false);
    CHECK(ally && ally->minimum == 7 && ally->maximum == 25 && ally->slow_minimum == 15 && ally->fast_minimum == 15);
    CHECK(allyLimits("ROG Ally X RC72LA_RC72LA", true)->maximum == 30);
    const auto xbox = allyLimits("ROG Xbox Ally X RC73XA_RC73XA", false);
    CHECK(xbox && xbox->maximum == 35 && xbox->slow_minimum == 13 && xbox->fast_minimum == 19);
    // Not known, never guessed: laptops, another maker's, the smaller Xbox Ally.
    CHECK(!allyLimits("ROG Strix G614JV_G614JV", true) && !allyLimits("83E1", true) && !allyLimits("", true) && !allyLimits("ROG Xbox Ally RC73YA_RC73YA", true));
}

static void supply() {
    const auto root = fs::temp_directory_path() / "launchme-power-plan-tests";
    std::error_code ec;
    fs::remove_all(root, ec);
    // A Steam Deck on its battery: charge and current, no power_now.
    put(root / "deck/ACAD/type", "Mains"); put(root / "deck/ACAD/online", "0");
    put(root / "deck/BAT1/type", "Battery"); put(root / "deck/BAT1/status", "Discharging");
    put(root / "deck/BAT1/voltage_now", "8000000"); put(root / "deck/BAT1/current_now", "1500000");
    put(root / "deck/BAT1/charge_now", "3000000"); put(root / "deck/BAT1/charge_full", "5000000");
    put(root / "deck/pad/type", "Battery"); put(root / "deck/pad/scope", "Device"); put(root / "deck/pad/power_now", "9000000");
    Status deck;
    readSupply(root / "deck", deck);
    CHECK(!deck.plugged && std::abs(deck.watts - 12.0) < 0.01 && deck.minutes == 120);
    // A laptop charging: energy and power; the time is until it is full. Some drivers give the current below zero.
    put(root / "laptop/AC/type", "Mains"); put(root / "laptop/AC/online", "1");
    put(root / "laptop/BAT0/type", "Battery"); put(root / "laptop/BAT0/status", "Charging"); put(root / "laptop/BAT0/power_now", "-30000000");
    put(root / "laptop/BAT0/energy_now", "40000000"); put(root / "laptop/BAT0/energy_full", "60000000");
    Status laptop;
    readSupply(root / "laptop", laptop);
    CHECK(laptop.plugged && std::abs(laptop.watts - 30.0) < 0.01 && laptop.minutes == 40);
    // Full on the charger: nothing goes in or out, and no time is made up.
    put(root / "full/BAT0/type", "Battery"); put(root / "full/BAT0/status", "Full"); put(root / "full/BAT0/power_now", "0"); put(root / "full/BAT0/energy_now", "60000000");
    Status full;
    readSupply(root / "full", full);
    CHECK(full.watts == 0 && full.minutes == 0);
    Status none;
    readSupply(root / "missing", none);
    CHECK(none == Status{});
    fs::remove_all(root, ec);
    CHECK(duration(0).empty() && duration(45) == L"45 min" && duration(60) == L"1 h" && duration(130) == L"2 h 10 min");
}

static void page() {
    using namespace drawer_page;
    State state{Page::power, {}, -1, 0};
    Row battery{Id::battery, Kind::battery, L"82%"}, mode{Id::mode, Kind::choice, L"Mode"}, limit{Id::limit, Kind::toggle, L"Limit", L"note"}, watts{Id::watts, Kind::slider, L"15 W"};
    mode.options = {L"a", L"b", L"c"}; watts.value = 15; watts.minimum = 7; watts.maximum = 30;
    const Row system{Id::system, Kind::action, L"System"};
    state.rebuild({battery, mode, limit, watts, system});
    state.reset();
    CHECK(state.focused() && state.focused()->id == Id::mode); // Past the battery, which is only shown.
    CHECK(state.move(-1) && state.focus == -1 && !state.move(-1)); // Back is above it.
    CHECK(state.move(1) && state.move(1) && state.move(1) && state.focused()->id == Id::watts);
    state.rebuild({battery, mode, limit, system}); // The limit switched off: its slider is gone, the focus goes up to the switch.
    CHECK(state.focused() && state.focused()->id == Id::limit);
    state.rebuild({battery, mode, limit, watts, system});
    CHECK(state.focused()->id == Id::limit);
    const Layout layout{state, 100, 900};
    for (int i = 0; i + 1 < static_cast<int>(state.rows.size()); ++i) CHECK(layout.row(i).bottom + gap == layout.row(i + 1).top);
    for (int i = 0; i < 3; ++i) {
        const auto o = layout.option(1, i);
        CHECK(o.left >= layout.row(1).left && o.right <= layout.row(1).right && o.top > layout.row(1).top && o.bottom < layout.row(1).bottom);
        CHECK(layout.hit((o.left + o.right) / 2, (o.top + o.bottom) / 2) == 1);
    }
    CHECK(layout.valueAt(3, layout.track(3).left - 50) == 7 && layout.valueAt(3, layout.track(3).right + 50) == 30);
    CHECK(layout.valueAt(3, (layout.track(3).left + layout.track(3).right) / 2) == 19); // 18.5
    CHECK(layout.hit(layout.row(0).left + 5, layout.row(0).top + 5) == -2); // The battery takes no click.
    const auto back = Layout::back(100);
    CHECK(layout.hit(back.left + 4, back.top + 4) == -1);
    CHECK(layout.maxScroll() == 0);
    // A low window: the last row scrolls into view, the first one back up with the battery over it.
    state.focus = 4;
    Layout low{state, 0, 420};
    state.scroll = low.ensureVisible();
    CHECK(state.scroll > 0 && low.row(4).bottom <= 420 - foot + 0.5f);
    state.focus = 0;
    CHECK(low.ensureVisible() == 0);
}

static void remembered() {
    const auto file = fs::temp_directory_path() / "launchme-power-plan-state.ini";
    LibraryState state;
    state.game_power["steam:620"] = {"performance", 18};
    state.game_power["gog:123"] = {"", 0};
    CHECK(saveLibraryState(state, file));
    const auto read = loadLibraryState(file);
    CHECK(read && read->game_power == state.game_power);
    std::error_code ec;
    fs::remove(file, ec);
}

int main() {
    names();
    limits();
    supply();
    page();
    remembered();
    std::printf(failures ? "%d failures\n" : "power plan: ok\n", failures);
    return failures ? 1 : 0;
}
