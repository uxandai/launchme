#include "lossless_profiles.hpp"
#include "ascii_text.hpp"
#include "text_encoding.hpp"
#include "unicode_text.hpp"

#include <algorithm>
#include <charconv>

namespace lossless_scaling {
namespace {
constexpr uint64_t close_limit_ms = 8000;
struct Range { size_t from = 0, to = 0; };

// The whole <name>…</name> (or <name />) between `from` and `to`; its text in `inner`. The file is written by .NET's
// XmlSerializer: no attributes, comments or CDATA on these.
struct Element { Range all, inner; bool closed = false; };
std::optional<Element> element(std::string_view xml, std::string_view name, Range in) {
    const std::string open = "<" + std::string(name) + ">", empty = "<" + std::string(name) + " />", close = "</" + std::string(name) + ">";
    const auto at = xml.find(open, in.from), none = xml.find(empty, in.from);
    if (none < in.to && (at == std::string_view::npos || none < at)) return Element{{none, none + empty.size()}, {none, none}, true};
    if (at == std::string_view::npos || at >= in.to) return std::nullopt;
    const auto end = xml.find(close, at);
    if (end == std::string_view::npos || end >= in.to) return std::nullopt;
    return Element{{at, end + close.size()}, {at + open.size(), end}};
}
std::string unescaped(std::string_view text) {
    std::string out;
    constexpr std::pair<std::string_view, char> marks[] = {{"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''}};
    for (size_t i = 0; i < text.size();) {
        const auto mark = std::find_if(std::begin(marks), std::end(marks), [&](const auto& one) { return text.substr(i).starts_with(one.first); });
        if (mark == std::end(marks)) out += text[i++];
        else { out += mark->second; i += mark->first.size(); }
    }
    return out;
}
std::string escaped(std::string_view text) {
    std::string out;
    for (const char c : text) {
        if (c == '&') out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else if (static_cast<unsigned char>(c) >= 0x20) out += c;
    }
    return out;
}
std::string valueOf(std::string_view xml, std::string_view name, Range in) {
    const auto found = element(xml, name, in);
    return found && !found->closed ? unescaped(ascii_text::trim(xml.substr(found->inner.from, found->inner.to - found->inner.from))) : std::string{};
}
void put(std::string& xml, std::string_view name, const std::string& value, size_t from) {
    const auto block = xml.find("</Profile>", from);
    if (const auto found = element(xml, name, {from, block == std::string::npos ? xml.size() : block}))
        xml.replace(found->all.from, found->all.to - found->all.from, "<" + std::string(name) + ">" + escaped(value) + "</" + std::string(name) + ">");
}
std::optional<int> number(std::string_view text) {
    int value = 0;
    const auto [at, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    return error == std::errc{} && at == text.data() + text.size() && value > 0 ? std::optional(value) : std::nullopt;
}

constexpr std::string_view needed[] = {"Title", "AutoScale", "ScalingType", "FrameGeneration", "LSFG3Mode1", "LSFG3Multiplier", "LSFG3Target"};

std::vector<Range> profiles(std::string_view xml) {
    std::vector<Range> list;
    const auto all = element(xml, "GameProfiles", {0, xml.size()});
    if (!all || all->closed) return {};
    for (size_t at = all->inner.from;;) {
        const auto one = element(xml, "Profile", {at, all->inner.to});
        if (!one || one->closed) return list;
        if (std::any_of(std::begin(needed), std::end(needed), [&](std::string_view name) { return !element(xml, name, one->inner); })) return {}; // Another version's.
        list.push_back(one->all);
        at = one->all.to;
    }
}

std::wstring trimmedFolder(const std::filesystem::path& path) {
    auto text = path.wstring();
    std::replace(text.begin(), text.end(), L'/', L'\\');
    while (text.size() > 3 && text.back() == L'\\') text.pop_back();
    return text;
}
std::wstring pattern(const ProfileGame& game) { return game.program.empty() ? trimmedFolder(game.folder) + L"\\*" : trimmedFolder(game.program); }

// The first profile that names the game's program or something in its folder, as the program itself would take it.
std::optional<Range> own(std::string_view xml, const std::vector<Range>& list, const ProfileGame& game) {
    const auto folder = trimmedFolder(game.folder) + L"\\", program = trimmedFolder(game.program), file = game.program.filename().wstring();
    for (const auto& one : list) {
        const auto paths = text_encoding::wideLenient(valueOf(xml, "Path", one));
        for (size_t at = 0; at < paths.size();) {
            const auto end = std::min(paths.find(L';', at), paths.size());
            const auto path = ascii_text::trim(std::wstring_view(paths).substr(at, end - at));
            at = end + 1;
            if (path.empty()) continue;
            if ((!program.empty() && (unicode_text::equalIgnoreCase(path, program) || unicode_text::equalIgnoreCase(path, file))) ||
                (!game.folder.empty() && path.size() > folder.size() && unicode_text::equalIgnoreCase(path.substr(0, folder.size()), folder) &&
                 (program.empty() || path.substr(folder.size()) == L"*"))) return one;
        }
    }
    return std::nullopt;
}
// The default one is the first, and has no path.
std::optional<Range> usual(std::string_view xml, const std::vector<Range>& list) {
    const auto found = std::find_if(list.begin(), list.end(), [&](const Range& one) { return valueOf(xml, "Path", one).empty(); });
    return found == list.end() ? std::nullopt : std::optional(*found);
}
}

bool ProfileGame::usable() const {
    const auto fits = [](const std::filesystem::path& path) { return path.is_absolute() && path.has_relative_path() && path.wstring().find_first_of(L";*?") == std::wstring::npos; };
    return program.empty() ? fits(folder) : fits(program) && (folder.empty() || fits(folder));
}

std::optional<Profile> profileOf(std::string_view xml, const ProfileGame& game) {
    if (!game.usable()) return std::nullopt;
    const auto list = profiles(xml);
    auto from = own(xml, list, game);
    if (!usual(xml, list)) return std::nullopt; // Nothing to copy from.
    if (!from) from = usual(xml, list);
    Profile profile;
    profile.scaling = valueOf(xml, "ScalingType", *from);
    profile.frames = valueOf(xml, "FrameGeneration", *from);
    profile.adaptive = valueOf(xml, "LSFG3Mode1", *from) == "ADAPTIVE";
    profile.multiplier = number(valueOf(xml, "LSFG3Multiplier", *from)).value_or(2);
    profile.target = number(valueOf(xml, "LSFG3Target", *from)).value_or(60);
    profile.automatic = valueOf(xml, "AutoScale", *from) == "true";
    if (const auto flow = number(valueOf(xml, "LSFGFlowScale", *from)); flow && *flow >= 25 && *flow <= 100) profile.flow = *flow;
    profile.light = valueOf(xml, "LSFGSize", *from) == "PERFORMANCE";
    if (auto sync = valueOf(xml, "SyncMode", *from); !sync.empty()) profile.sync = std::move(sync);
    if (const auto latency = number(valueOf(xml, "MaxFrameLatency", *from)); latency && *latency >= 1 && *latency <= 16) profile.latency = *latency;
    if (profile.scaling.empty() || profile.frames.empty()) return std::nullopt;
    return profile;
}

std::string profileValue(std::string_view xml, const ProfileGame& game, std::string_view name) {
    const auto list = profiles(xml);
    auto from = game.usable() ? own(xml, list, game) : std::nullopt;
    if (!from) from = usual(xml, list);
    return from ? valueOf(xml, name, *from) : std::string{};
}

std::optional<std::string> withProfile(std::string_view settings, const ProfileGame& game, const Profile& profile) {
    const auto before = profileOf(settings, game);
    if (!before) return std::nullopt;
    std::string xml(settings);
    const auto list = profiles(xml);
    size_t from = 0;
    if (const auto there = own(xml, list, game)) from = there->from;
    else {
        const auto base = *usual(xml, list);
        const auto last = list.back().to;
        const auto line = xml.rfind('\n', base.from);
        const auto indent = line == std::string::npos ? std::string{} : xml.substr(line + 1, base.from - line - 1);
        const bool plain = indent.find_first_not_of(" \t") == std::string::npos;
        const std::string newline = xml.find("\r\n") == std::string::npos ? "\n" : "\r\n", lead = line != std::string::npos && plain ? newline + indent : std::string{};
        auto copy = xml.substr(base.from, base.to - base.from);
        if (const auto path = element(copy, "Path", {0, copy.size()})) copy.erase(path->all.from, path->all.to - path->all.from);
        put(copy, "Title", text_encoding::utf8Lenient(game.name), 0);
        const auto title = element(copy, "Title", {0, copy.size()});
        copy.insert(title->all.to, (lead.empty() ? std::string{} : lead + "  ") + "<Path>" + escaped(text_encoding::utf8Lenient(pattern(game))) + "</Path>");
        xml.insert(last, lead + copy);
        from = last + lead.size();
    }
    // Only what changed: a value of a version this does not know stays.
    if (profile.scaling != before->scaling) put(xml, "ScalingType", profile.scaling, from);
    if (profile.frames != before->frames) put(xml, "FrameGeneration", profile.frames, from);
    if (profile.adaptive != before->adaptive) put(xml, "LSFG3Mode1", profile.adaptive ? "ADAPTIVE" : "FIXED", from);
    if (profile.multiplier != before->multiplier) put(xml, "LSFG3Multiplier", std::to_string(profile.multiplier), from);
    if (profile.target != before->target) put(xml, "LSFG3Target", std::to_string(profile.target), from);
    if (profile.automatic != before->automatic) put(xml, "AutoScale", profile.automatic ? "true" : "false", from);
    if (profile.flow != before->flow) put(xml, "LSFGFlowScale", std::to_string(profile.flow), from);
    if (profile.light != before->light) put(xml, "LSFGSize", profile.light ? "PERFORMANCE" : "BALANCED", from);
    if (profile.sync != before->sync) put(xml, "SyncMode", profile.sync, from);
    if (profile.latency != before->latency) put(xml, "MaxFrameLatency", std::to_string(profile.latency), from);
    if (profileOf(xml, game) != profile) return std::nullopt;
    return xml;
}

bool staysOnClose(std::string_view xml) { return valueOf(xml, "CloseToTray", {0, xml.size()}) == "true"; }

Applied apply(const Backend& backend, const ProfileGame& game, const Profile& profile) {
    if (!backend.settings || !backend.store) return Applied::unreadable;
    auto xml = backend.settings();
    if (!xml) return Applied::unreadable;
    if (const auto now = profileOf(*xml, game); !now) return Applied::unreadable;
    else if (*now == profile) return Applied::done;
    const bool was_running = backend.running();
    if (was_running) {
        if (staysOnClose(*xml) || !backend.quit || !backend.quit()) return Applied::running;
        for (const auto begun = backend.now(); backend.running(); backend.sleep(100))
            if (backend.now() - begun > close_limit_ms) return Applied::running;
        xml = backend.settings(); // As it wrote them on its way out.
        if (!xml) return Applied::unreadable;
    }
    const auto changed = withProfile(*xml, game, profile);
    const bool written = changed && backend.store(*changed);
    if (was_running && !backend.start(backend.program())) return Applied::not_started;
    return !changed ? Applied::unreadable : written ? Applied::done : Applied::not_written;
}

} // namespace lossless_scaling
