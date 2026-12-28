#include "lossless_engine.hpp"

#include <algorithm>
#include <charconv>
#include <iterator>
#include <type_traits>

namespace lossless_scaling {
namespace {
constexpr uint64_t calm_ms = 100, retry_ms = 600, return_ms = 2500, behind_ms = 1000, held_ms = 150, blank_ms = 1500, stable_ms = 8000;
constexpr uint64_t answer_ms = 2500, first_picture_ms = 10000; // The second: shaders made for a choice never used before.
constexpr int tries_limit = 3;

// Every value in the order of the call.
template <class Settings, class Visit> void each(Settings& s, Visit&& visit) {
    visit(s.mode); visit(s.fit); visit(s.type); visit(s.subtype); visit(s.factor); visit(s.resize_before); visit(s.sharpness); visit(s.vrs);
    visit(s.frames); visit(s.size); visit(s.frame_mode); visit(s.multiplier); visit(s.target); visit(s.flow);
    visit(s.clip_cursor); visit(s.cursor_speed); visit(s.hide_cursor); visit(s.scale_cursor); visit(s.sync); visit(s.latency);
    visit(s.gsync); visit(s.hdr); visit(s.capture); visit(s.queue); visit(s.fps); visit(s.gpu); visit(s.display);
    visit(s.left); visit(s.top); visit(s.right); visit(s.bottom); visit(s.multi_display); visit(s.setup);
}
constexpr std::string_view types[] = {"Off", "LS1", "FSR", "NIS", "SGSR", "BicubicCAS", "Anime4K", "XBR", "SharpBilinear", "Integer", "Nearest"};
constexpr std::string_view generators[] = {"Off", "LSFG4", "LSFG3", "LSFG2", "LSFG1", "LSFI", "LSFI1"};
constexpr std::string_view animes[] = {"S", "M", "L", "VL", "UL"};
constexpr std::string_view older_modes[] = {"X2", "X3", "X4"};
template <class Text, size_t N> int place(const Text (&list)[N], std::string_view value, int otherwise) {
    const auto found = std::find(std::begin(list), std::end(list), value);
    return found == std::end(list) ? otherwise : static_cast<int>(found - std::begin(list));
}
}

bool known(std::string_view version) { return version.starts_with("3.3."); }
const char* generatorOf(std::string_view version) { return known(version) ? "LSFG4" : "LSFG3"; }

EngineSettings engineSettings(std::string_view xml, const ProfileGame& game, const Profile& profile) {
    EngineSettings s;
    const auto text = [&](std::string_view name) { return profileValue(xml, game, name); };
    const auto number = [&](std::string_view name, auto& into, auto low, auto high) {
        const auto value = text(name);
        std::remove_reference_t<decltype(into)> read{};
        const auto [at, error] = std::from_chars(value.data(), value.data() + value.size(), read);
        if (error == std::errc{} && at == value.data() + value.size() && read >= low && read <= high) into = read;
    };
    const auto flag = [&](std::string_view name, bool& into) { if (const auto value = text(name); !value.empty()) into = value == "true"; };
    s.mode = text("ScalingMode") == "Custom";
    s.fit = text("ScalingFitMode") == "Fullscreen";
    number("ScaleFactor", s.factor, 1.0f, 20.0f);
    flag("ResizeBeforeScaling", s.resize_before);
    s.type = place(types, profile.scaling, 0);
    if (profile.scaling == "FSR") s.subtype = text("FSRType") == "OPTIMIZED";
    else if (profile.scaling == "LS1") s.subtype = text("LS1Type") == "PERFORMANCE";
    else if (profile.scaling == "Anime4K") s.subtype = place(animes, text("Anime4kType"), 0);
    number(profile.scaling == "LS1" ? "LS1Sharpness" : "Sharpness", s.sharpness, 0, 10);
    flag("VRS", s.vrs);
    s.frames = place(generators, profile.frames, 0);
    s.size = profile.light;
    s.frame_mode = profile.frames == "LSFG3" || profile.frames == "LSFG4" ? int{profile.adaptive} : place(older_modes, text("LSFG2Mode"), 0);
    s.multiplier = static_cast<float>(std::clamp(profile.multiplier, 2, 20));
    s.target = static_cast<float>(std::clamp(profile.target, 30, 1000));
    s.flow = std::clamp(profile.flow, 25, 100);
    flag("ClipCursor", s.clip_cursor); flag("AdjustCursorSpeed", s.cursor_speed); flag("HideCursor", s.hide_cursor); flag("ScaleCursor", s.scale_cursor);
    s.sync = place(sync_modes, profile.sync, 1);
    s.latency = std::clamp(profile.latency, 1, 16);
    flag("GsyncSupport", s.gsync); flag("HdrSupport", s.hdr);
    number("QueueTarget", s.queue, 0, 16);
    number("PreferredGpuId", s.gpu, 0, 64); number("OutputDisplayId", s.display, 0, 64);
    number("CropInputLeft", s.left, 0, 16384); number("CropInputTop", s.top, 0, 16384);
    number("CropInputRight", s.right, 0, 16384); number("CropInputBottom", s.bottom, 0, 16384);
    flag("MultiDisplayMode", s.multi_display);
    return s;
}

std::string engineLine(const EngineSettings& settings) {
    std::string line;
    each(settings, [&](const auto& value) {
        char text[32];
        std::to_chars_result end{};
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(value)>, bool>) end = std::to_chars(text, text + sizeof(text), int{value});
        else end = std::to_chars(text, text + sizeof(text), value);
        if (!line.empty()) line += ' ';
        line.append(text, end.ptr);
    });
    return line;
}

std::optional<EngineSettings> parseEngineLine(std::string_view line) {
    EngineSettings settings;
    bool whole = true;
    each(settings, [&](auto& value) {
        while (!line.empty() && line.front() == ' ') line.remove_prefix(1);
        const auto word = line.substr(0, std::min(line.find(' '), line.size()));
        line.remove_prefix(word.size());
        const auto read = [&](auto& into) {
            const auto [at, error] = std::from_chars(word.data(), word.data() + word.size(), into);
            if (word.empty() || error != std::errc{} || at != word.data() + word.size()) whole = false;
        };
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(value)>, bool>) { int one = 0; read(one); value = one != 0; }
        else read(value);
    });
    return whole && line.find_first_not_of(' ') == std::string_view::npos ? std::optional(settings) : std::nullopt;
}

// ---- When ---------------------------------------------------------------------------------------------------
void Session::want(const EngineSettings& settings, uint64_t delay_ms) {
    if (!engine_.open) return;
    if (wanted_) { change(settings); return; }
    settings_ = settings;
    wanted_ = true;
    on_ = changed_ = false;
    problem_ = Problem::none;
    window_ = 0;
    settle_ = std::max(delay_ms, calm_ms);
    front_at_ = asked_at_ = behind_at_ = blank_at_ = 0;
    tries_ = 0;
}

void Session::change(const EngineSettings& settings) {
    if (!wanted_ || settings == settings_) return;
    settings_ = settings;
    changed_ = true;
    changed_at_ = 0; // Its time is taken at the next look.
}

void Session::stop() {
    if (!wanted_) return;
    wanted_ = on_ = changed_ = false;
    engine_.close();
}

void Session::again() {
    engine_.close();
    on_ = false;
    asked_at_ = blank_at_ = 0;
}
void Session::giveUp(Problem why) {
    stop();
    problem_ = why;
}
void Session::retry(uint64_t now) {
    if (tries_ >= tries_limit) { giveUp(Problem::not_taken); return; }
    again();
    settle_ = retry_ms * static_cast<uint64_t>(tries_);
    front_at_ = now;
}

void Session::tick(const Look& look, uint64_t now) {
    if (!wanted_) return;
    using Process = Seen::Process;
    if (!look.alive) { stop(); return; }
    const auto seen = engine_.seen();
    if (changed_ && !changed_at_) changed_at_ = now;
    if (seen.status == 2 && engine_.below) engine_.below();

    if (look.aside || !look.window) {
        front_at_ = 0;
        if (asked_at_) { asked_at_ = 0; tries_ = std::max(0, tries_ - 1); } // Interrupted, not refused.
        // Ready behind the panel: as it goes, only the game is left to be asked for.
        if (look.aside && seen.process == Process::none && !seen.failed) engine_.open();
        // It reads its settings as it comes back to the game. A list stepped through changes many times: when it rests.
        if (changed_ && seen.process == Process::ready && seen.status == 1 && now - changed_at_ >= 100) { engine_.apply(settings_); changed_ = false; }
        // It lets go by itself when the game loses the front; should it not, whatever came there would be under its picture.
        // A game that keeps the front under the panel: it would go on, its picture and the panel flickering over each other.
        if (seen.status != 2) behind_at_ = 0;
        else if (!behind_at_) behind_at_ = now;
        else if (now - behind_at_ > (look.window ? held_ms : behind_ms)) { behind_at_ = 0; again(); }
        return;
    }
    behind_at_ = 0;
    if (!front_at_ || window_ != look.window) {
        if (asked_at_) { asked_at_ = 0; tries_ = std::max(0, tries_ - 1); }
        window_ = look.window;
        front_at_ = now;
        blank_at_ = 0;
    }
    const auto steady = now - front_at_;
    if (steady < settle_ || seen.process == Process::closing) return;

    if (asked_at_) {
        if (seen.status == 2 && seen.picture) { asked_at_ = 0; on_ = true; settle_ = calm_ms; }
        else if (seen.process == Process::none || seen.error || now - asked_at_ > (seen.status == 2 ? first_picture_ms : answer_ms)) retry(now);
        return;
    }
    if (changed_ && seen.status) { again(); changed_ = false; tries_ = 0; return; } // On the game it takes none: asked anew.
    if (seen.status == 2) {
        if (seen.window != window_) { again(); return; }
        on_ = true;
        if (steady > stable_ms) tries_ = 0;
        if (seen.picture) blank_at_ = 0;
        else if (!blank_at_) blank_at_ = now;
        else if (now - blank_at_ > blank_ms) again();
        return;
    }
    if (seen.status) { if (steady > return_ms) again(); return; } // On its way back.
    on_ = false;
    if (seen.process == Process::none) {
        if (seen.failed) giveUp(Problem::not_started);
        else engine_.open();
        return;
    }
    if (seen.process != Process::ready) return;
    if (tries_ >= tries_limit) { giveUp(Problem::not_taken); return; }
    ++tries_;
    asked_at_ = now;
    changed_ = false;
    engine_.scale(window_, settings_);
}

} // namespace lossless_scaling
