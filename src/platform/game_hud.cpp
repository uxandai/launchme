#include "game_hud.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <cwchar>
#ifdef __linux__
#include <cerrno>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace game_hud {
namespace {
bool pinned(const Look& look, std::string_view id) { return std::find(look.pins.begin(), look.pins.end(), id) != look.pins.end(); }
std::optional<double> number(std::string_view text) {
    // strtod, not from_chars: libc++ on macOS has none for floating point.
    const std::string copy(text);
    char* end = nullptr;
    const double value = std::strtod(copy.c_str(), &end);
    if (end == copy.c_str() || !std::isfinite(value)) return std::nullopt;
    return value;
}
}

Variables metal(const Look& look) {
    Variables result;
    if (!look.measure && (!look.shown || look.own)) return result;
    result.emplace_back(L"MTL_HUD_ENABLED", L"1");
    if (look.measure) { // The name changed between systems; each knows its own.
        result.emplace_back(L"MTL_HUD_LOG_ENABLED", L"1");
        result.emplace_back(L"MTL_HUD_LOGGING_ENABLED", L"1");
    }
    if (look.own) return result;
    result.emplace_back(L"MTL_HUD_DISABLE_MENU_BAR", L"1");
    std::wstring elements;
    const auto add = [&](const wchar_t* name) { elements += (elements.empty() ? L"" : L",") + std::wstring(name); };
    if (pinned(look, "fps")) {
        add(L"fps");
        if (look.frametime) add(L"frameinterval");
        if (look.graph) add(L"frameintervalgraph");
    }
    if (pinned(look, "cpu")) add(L"thermal");
    if (pinned(look, "gpu")) add(L"gputime");
    if (pinned(look, "ram") || pinned(look, "vram")) add(L"memory");
    if (!look.shown || elements.empty()) { result.emplace_back(L"MTL_HUD_OPACITY", L"0"); return result; }
    result.emplace_back(L"MTL_HUD_ELEMENTS", elements);
    static constexpr const wchar_t* corners[]{L"topleft", L"topright", L"bottomleft", L"bottomright"}; // AppSettings::HudCorner.
    result.emplace_back(L"MTL_HUD_ALIGNMENT", corners[static_cast<size_t>(look.corner)]);
    wchar_t scale[16]{};
    swprintf(scale, 16, L"0.%02d", std::clamp(look.size, 50, 150) / 5); // Of the picture's width.
    result.emplace_back(L"MTL_HUD_SCALE", scale);
    return result;
}

Variables mango(const Look& look, const std::filesystem::path& folder) {
    Variables result;
    if (!wanted(look)) return result;
    std::wstring config;
    const auto add = [&](const std::wstring& option) { config += (config.empty() ? L"" : L",") + option; };
    const auto frames = [&] {
        if (look.limit > 0) { add(L"fps_limit=" + std::to_wstring(look.limit)); add(look.smooth ? L"fps_limit_method=early" : L"fps_limit_method=late"); }
        if (look.measure && !folder.empty()) { add(L"output_folder=" + folder.wstring()); add(L"autostart_log=1"); add(L"log_interval=0"); } // A line a frame.
    };
    if (look.own) { // Over the user's MangoHud.conf.
        if (look.limit <= 0 && (!look.measure || folder.empty())) return result;
        add(L"read_cfg"); frames();
        result.emplace_back(L"MANGOHUD_CONFIG", config);
        return result;
    }
    // Everything off first: the user's own MangoHud.conf is another widget.
    add(L"legacy_layout=0"); add(L"no_display=" + std::wstring(look.shown && (!look.pins.empty() || look.cpu_load || look.gpu_load) ? L"0" : L"1"));
    const auto put = [&](const wchar_t* name, bool on) { add(std::wstring(name) + (on ? L"" : L"=0")); };
    put(L"fps", pinned(look, "fps"));
    put(L"frametime", pinned(look, "fps") && look.frametime);
    put(L"frame_timing", pinned(look, "fps") && look.graph);
    // MangoHud draws the temperature inside the load row. Old pins keep both readings.
    put(L"cpu_stats", look.cpu_load || pinned(look, "cpu")); if (pinned(look, "cpu")) add(L"cpu_temp");
    put(L"gpu_stats", look.gpu_load || pinned(look, "gpu")); if (pinned(look, "gpu")) add(L"gpu_temp");
    if (pinned(look, "ram")) add(L"ram");
    if (pinned(look, "vram")) add(L"vram");
    if (look.strip) add(L"horizontal");
    if (look.docked) { add(L"horizontal_stretch"); add(L"hud_no_margin"); }
    static constexpr const wchar_t* corners[]{L"top-left", L"top-right", L"bottom-left", L"bottom-right"}; // AppSettings::HudCorner.
    add(L"position=" + std::wstring(corners[static_cast<size_t>(look.corner)])); add(look.docked ? L"round_corners=0" : L"round_corners=8");
    // The default 62 % is MangoHud's 0.45, as it always was here; up to 1 above it, down to 0 below.
    const int ground = std::clamp(look.background, 0, 100), alpha = ground <= 62 ? ground * 45 / 62 : 45 + (ground - 62) * 55 / 38;
    wchar_t number[16]{};
    swprintf(number, 16, L"%d.%02d", alpha / 100, alpha % 100);
    add(L"background_alpha=" + std::wstring(number));
    add(L"font_size=" + std::to_wstring(24 * std::clamp(look.size, 50, 150) / 100));
    if (look.text_rgb) { swprintf(number, 16, L"%06X", look.text_rgb & 0xFFFFFFu); add(L"text_color=" + std::wstring(number)); }
    if (!look.colours) for (const auto* name : {L"gpu_color", L"cpu_color", L"ram_color", L"vram_color", L"engine_color", L"frametime_color"}) add(std::wstring(name) + L"=B8BEC6");
    frames();
    result.emplace_back(L"MANGOHUD", L"1");
    result.emplace_back(L"MANGOHUD_CONFIG", config);
    return result;
}

std::filesystem::path framesFolder() {
#ifdef __linux__
    return "/tmp/launchme-frames-" + std::to_string(::getuid());
#else
    return {};
#endif
}

bool prepareFrames() {
#ifdef __linux__
    const auto folder = framesFolder();
    if (::mkdir(folder.c_str(), 0700) && errno != EEXIST) return false;
    struct stat info{};
    if (::lstat(folder.c_str(), &info) || !S_ISDIR(info.st_mode) || info.st_uid != ::getuid() || (info.st_mode & 077)) return false;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code own;
        if (it->path().extension() == ".csv") std::filesystem::remove(it->path(), own);
    }
    return true;
#else
    return false;
#endif
}

std::string dxmtLimit(std::string config, int limit) {
    constexpr std::string_view option = "d3d11.preferredMaxFrameRate";
    if (limit <= 0 || config.find(option) != std::string::npos) return config;
    if (!config.empty() && config.back() != ';') config += ';';
    return config + std::string(option) + "=" + std::to_string(limit);
}
Variables variables([[maybe_unused]] const Look& look) {
#if defined(__APPLE__)
    return metal(look);
#elif defined(__linux__)
    return mango(look, look.measure && prepareFrames() ? framesFolder() : std::filesystem::path());
#else
    return {};
#endif
}

std::optional<MetalFrames> metalFrames(std::string_view line) {
    constexpr std::string_view mark = "metal-HUD: ";
    const auto at = line.find(mark);
    if (at == std::string_view::npos) return std::nullopt;
    MetalFrames result;
    // "name[97147:4157790]" before it; a name may have brackets of its own.
    for (auto open = line.rfind('[', at); open != std::string_view::npos && open > 0; open = line.rfind('[', open - 1)) {
        uint32_t pid = 0;
        const auto parsed = std::from_chars(line.data() + open + 1, line.data() + at, pid);
        if (parsed.ec == std::errc{} && *parsed.ptr == ':') { result.pid = pid; break; }
    }
    auto values = line.substr(at + mark.size());
    result.cut = line.size() >= 1000;
    std::vector<double> numbers;
    while (!values.empty()) {
        const auto comma = values.find(',');
        const auto value = number(values.substr(0, comma));
        if (!value) break;
        if (comma == std::string_view::npos && result.cut) break; // Its last number may be half of one.
        numbers.push_back(*value);
        if (comma == std::string_view::npos) break;
        values.remove_prefix(comma + 1);
    }
    if (numbers.size() < 5) return std::nullopt;
    result.first = static_cast<uint64_t>(std::max(0.0, numbers[0]));
    for (size_t i = 3; i < numbers.size(); i += 2)
        if (numbers[i] > 0 && numbers[i] < 10000) result.intervals.push_back(numbers[i] / 1000);
    if (result.intervals.empty()) return std::nullopt;
    return result;
}

void MetalClock::add(game_fps::History& history, uint64_t chain, const MetalFrames& frames, double arrived) {
    double sum = 0;
    for (const auto interval : frames.intervals) sum += interval;
    // A gap (the game paused, another line lost): the axis goes on as the clock did.
    if (arrived_ >= 0 && arrived - arrived_ > sum + 0.75) time_ += arrived - arrived_ - sum;
    else if (arrived_ < 0) history.present(chain, time_);
    for (const auto interval : frames.intervals) { time_ += interval; history.present(chain, time_); }
    if (frames.cut) { // The rest of the second, at the pace of what is known.
        const double mean = sum / static_cast<double>(frames.intervals.size()), rest = std::min(1.2, arrived_ < 0 ? 1.0 : arrived - arrived_) - sum;
        for (int i = 0; i < static_cast<int>(rest / mean); ++i) { time_ += mean; history.present(chain, time_); }
    }
    arrived_ = arrived;
}

void MangoLines::feed(game_fps::History& history, std::string_view text) {
    rest_.append(text);
    size_t from = 0;
    for (auto end = rest_.find('\n'); end != std::string::npos; end = rest_.find('\n', from)) {
        line(history, std::string_view(rest_).substr(from, end - from));
        from = end + 1;
    }
    rest_.erase(0, from);
    if (rest_.size() > 65536) rest_.clear();
}

void MangoLines::line(game_fps::History& history, std::string_view text) {
    if (!text.empty() && text.back() == '\r') text.remove_suffix(1);
    std::vector<std::string_view> cells;
    for (size_t from = 0;;) {
        const auto comma = text.find(',', from);
        cells.push_back(text.substr(from, comma == std::string_view::npos ? std::string_view::npos : comma - from));
        if (comma == std::string_view::npos) break;
        from = comma + 1;
    }
    if (const auto found = std::find(cells.begin(), cells.end(), "frametime"); found != cells.end()) {
        header_ = true;
        frametime_ = static_cast<int>(found - cells.begin());
        const auto elapsed = std::find(cells.begin(), cells.end(), "elapsed");
        elapsed_ = elapsed == cells.end() ? -1 : static_cast<int>(elapsed - cells.begin());
        return;
    }
    if (!header_) return;
    const auto cell = [&](int index) { return index >= 0 && index < static_cast<int>(cells.size()) ? number(cells[static_cast<size_t>(index)]) : std::nullopt; };
    if (elapsed_ >= 0) {
        const auto elapsed = cell(elapsed_);
        if (!elapsed) return;
        if (first_ < 0) first_ = *elapsed;
        time_ = 1 + (*elapsed - first_) / 1e9;
    } else {
        const auto frame = cell(frametime_);
        if (!frame || *frame <= 0) return;
        time_ += *frame > 1000 ? *frame / 1e6 : *frame / 1e3; // Microseconds in old versions.
    }
    history.present(1, time_);
}
}
