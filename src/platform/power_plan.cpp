#include "power_plan.hpp"
#include "ascii_text.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <fstream>

namespace power_plan {
std::optional<Mode> modeOf(std::string_view name) {
    const auto lower = ascii_text::lower(std::string(name));
    if (lower == "power-saver" || lower == "low-power" || lower == "quiet" || lower == "cool") return Mode::saver;
    if (lower == "balanced") return Mode::balanced;
    if (lower == "performance") return Mode::performance;
    if (lower == "custom") return Mode::custom;
    return std::nullopt; // "balanced-performance", "max-power": between or beyond the three.
}

std::vector<std::string> namesByMode(const std::vector<std::string>& names, std::vector<Mode>& modes) {
    std::vector<std::string> result;
    modes.clear();
    for (const auto wanted : {Mode::saver, Mode::balanced, Mode::performance, Mode::custom})
        for (const auto& name : names)
            if (modeOf(name) == wanted) { modes.push_back(wanted); result.push_back(name); break; }
    return result;
}

std::vector<Mode> modesOf(const std::vector<std::string>& names) {
    std::vector<Mode> modes;
    namesByMode(names, modes);
    return modes;
}

namespace {
constexpr std::array<const char*, 4> keys{"saver", "balanced", "performance", "custom"};
}
const char* key(Mode mode) { return keys[static_cast<size_t>(mode)]; }
std::optional<Mode> modeOfKey(std::string_view text) {
    for (size_t i = 0; i < keys.size(); ++i) if (text == keys[i]) return static_cast<Mode>(i);
    return std::nullopt;
}

std::optional<AllyLimits> allyLimits(std::string_view model, bool plugged) {
    const auto name = ascii_text::lower(std::string(model));
    const auto is = [&](std::string_view part) { return name.find(part) != std::string::npos; };
    if (is("rc71") || is("rc72")) return AllyLimits{7, plugged ? 30 : 25, 15, 15}; // ROG Ally, ROG Ally X.
    if (is("rc73xa") || is("rc74xa")) return AllyLimits{7, 35, plugged && is("rc73") ? 14 : 13, 19}; // ROG Xbox Ally X.
    return std::nullopt; // The ROG Xbox Ally (RC73YA) and the ones to come: not known, not offered.
}

namespace {
std::string line(const std::filesystem::path& file) {
    std::ifstream input(file, std::ios::binary);
    std::string text;
    std::getline(input, text);
    while (!text.empty() && (text.back() == '\r' || text.back() == ' ')) text.pop_back();
    return text;
}
double number(const std::filesystem::path& file) {
    const auto text = line(file);
    long long value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    return error == std::errc{} && end != text.data() ? static_cast<double>(value) : 0;
}
}

void readSupply(const std::filesystem::path& power_supply, Status& status) {
    std::error_code ec;
    double watts = 0, left = 0, missing = 0; // Watts; watt hours.
    bool charging = false;
    for (std::filesystem::directory_iterator entry(power_supply, ec), end; !ec && entry != end; entry.increment(ec)) {
        const auto folder = entry->path();
        const auto type = line(folder / "type");
        if (type == "Mains" || type == "USB") { status.plugged = status.plugged || line(folder / "online") == "1"; continue; }
        if (type != "Battery" || line(folder / "scope") == "Device") continue; // A mouse's, a pad's.
        const double volts = number(folder / "voltage_now") / 1e6;
        const double current = std::abs(number(folder / "current_now")) / 1e6;
        const double power = std::abs(number(folder / "power_now")) / 1e6;
        watts += power > 0 ? power : volts * current;
        std::error_code missing_file;
        const bool energy = std::filesystem::exists(folder / "energy_now", missing_file);
        const double unit = energy ? 1 : volts; // Watt hours, or ampere hours to be made such.
        const double now = number(folder / (energy ? "energy_now" : "charge_now")) / 1e6 * unit;
        const double full = number(folder / (energy ? "energy_full" : "charge_full")) / 1e6 * unit;
        left += now; missing += std::max(0.0, full - now);
        charging = charging || line(folder / "status") == "Charging";
    }
    // Under half a watt: resting on the charger, and a time from it would be days.
    if (watts < 0.5) return;
    status.watts = watts;
    const double hours = (charging ? missing : left) / watts;
    if (hours > 0 && hours < 48) status.minutes = static_cast<int>(std::lround(hours * 60));
}

std::wstring duration(int minutes) {
    if (minutes <= 0) return {};
    const int hours = minutes / 60, rest = minutes % 60;
    if (!hours) return std::to_wstring(rest) + L" min";
    return std::to_wstring(hours) + L" h" + (rest ? L" " + std::to_wstring(rest) + L" min" : L"");
}
}
