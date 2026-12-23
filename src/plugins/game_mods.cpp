#include "game_mods.hpp"
#include "json.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <system_error>

namespace fs = std::filesystem;
namespace plugins::game_mods {
using namespace wire;
namespace {
// The note in a mod's folder: {"plugin": …, "version": …}.
std::optional<std::string> versionOf(const fs::path& folder, const std::string& plugin) {
    const auto note = json::parse(file_io::readText(folder / note_name, 4096));
    if (!note || text(*note, "plugin") != plugin) return std::nullopt;
    return text(*note, "version");
}
bool there(const fs::path& path) { std::error_code ec; return fs::exists(fs::symlink_status(path, ec)); }
}

bool safeName(std::string_view name) {
    return !name.empty() && name.size() <= 80 && name.front() != '.' && name.front() != ' ' && name.back() != '.' && name.back() != ' ' &&
        std::all_of(name.begin(), name.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '-' || c == '_' || c == '.'; });
}

Place place(const emulator_mods::Profile& profile, const std::string& plugin) {
    Place out;
    if (profile.format != emulator_mods::Format::yuzu && profile.format != emulator_mods::Format::ryujinx) return out;
    out.title_id = text_encoding::utf8Lenient(profile.serial);
    if (!profile.folder.is_absolute() || profile.serial.empty()) return out;
    out.folder = profile.folder;
    std::error_code ec;
    for (fs::directory_iterator it(profile.folder, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        const auto name = text_encoding::utf8Lenient(it->path().filename().wstring());
        if (!safeName(name) || !file_io::isFolder(it->path())) continue;
        const auto version = versionOf(it->path(), plugin);
        if (!version) continue;
        const auto shown = std::find_if(profile.options.begin(), profile.options.end(), [&](const auto& option) { return option.source == it->path(); });
        out.mods.push_back({name, *version, shown == profile.options.end() || shown->enabled});
    }
    std::sort(out.mods.begin(), out.mods.end(), [](const auto& a, const auto& b) { return a.name < b.name; });
    return out;
}

Error install(const Place& place, const std::string& plugin, const Mod& mod, const fs::path& prepared) {
    if (!place.ready() || !safeName(mod.name)) return Error::no_place;
    std::error_code ec;
    if (!file_io::isFolder(prepared) || fs::is_empty(prepared, ec)) return Error::empty;
    const auto target = place.folder / mod.name;
    if (there(target) && !versionOf(target, plugin)) return Error::taken;
    const auto fresh = place.folder / ("." + mod.name + ".new"), old = place.folder / ("." + mod.name + ".old");
    fs::create_directories(place.folder, ec);
    fs::remove_all(fresh, ec); fs::remove_all(old, ec);
    const auto fail = [&] { std::error_code ignored; fs::remove_all(fresh, ignored); return Error::disk; };
    fs::copy(prepared, fresh, fs::copy_options::recursive | fs::copy_options::skip_symlinks, ec);
    if (ec) return fail();
    auto note = object();
    note.properties["plugin"] = string(plugin); note.properties["version"] = string(mod.version);
    if (!atomic_file::write(fresh / note_name, encode(note))) return fail();
    if (there(target)) { fs::rename(target, old, ec); if (ec) return fail(); }
    fs::rename(fresh, target, ec);
    if (ec) { std::error_code back; if (there(old)) fs::rename(old, target, back); return fail(); }
    fs::remove_all(old, ec);
    return Error::none;
}

Error remove(const Place& place, const std::string& plugin, const std::string& name) {
    if (!place.ready() || !safeName(name)) return Error::no_place;
    const auto target = place.folder / name;
    if (!there(target)) return Error::none;
    if (!versionOf(target, plugin)) return Error::taken;
    std::error_code ec;
    fs::remove_all(target, ec);
    return ec ? Error::disk : Error::none;
}
} // namespace plugins::game_mods
