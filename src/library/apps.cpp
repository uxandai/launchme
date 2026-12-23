#include "apps.hpp"

#include "app_marks.hpp"
#include "custom_games.hpp"
#include "../net/json.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>

namespace apps {
namespace {
constexpr Known known[] = {
    {"discord", L"Discord", true, {L"%LOCALAPPDATA%\\Discord\\Update.exe", L""}, L"--processStart Discord.exe",
     {L"Discord.app", L""}, {"com.discordapp.Discord", ""}, {L"discord", L"Discord"}},
    {"vencord", L"Vesktop", true, {L"%LOCALAPPDATA%\\vesktop\\vesktop.exe", L"%LOCALAPPDATA%\\Programs\\vesktop\\vesktop.exe"}, L"",
     {L"Vesktop.app", L""}, {"dev.vencord.Vesktop", ""}, {L"vesktop", L""}},
    {"spotify", L"Spotify", true, {L"%APPDATA%\\Spotify\\Spotify.exe", L"%LOCALAPPDATA%\\Microsoft\\WindowsApps\\Spotify.exe"}, L"",
     {L"Spotify.app", L""}, {"com.spotify.Client", ""}, {L"spotify", L""}},
    {"applemusic", L"Apple Music", true, {L"%LOCALAPPDATA%\\Microsoft\\WindowsApps\\AppleMusic.exe", L""}, L"", {L"Music.app", L""}, {}, {}},
    {"youtubemusic", L"YouTube Music", true, {L"%LOCALAPPDATA%\\Programs\\youtube-music\\YouTube Music.exe", L""}, L"",
     {L"YouTube Music.app", L""}, {"com.github.th_ch.youtube_music", ""}, {L"youtube-music", L""}},
    {"tidal", L"TIDAL", true, {L"%LOCALAPPDATA%\\TIDAL\\TIDAL.exe", L""}, L"", {L"TIDAL.app", L""}, {"com.mastermindzh.tidal-hifi", ""}, {L"tidal-hifi", L""}},
    {"deezer", L"Deezer", true, {L"%LOCALAPPDATA%\\Programs\\deezer-desktop\\Deezer.exe", L""}, L"", {L"Deezer.app", L""}, {"dev.aunetx.deezer", ""}, {L"deezer", L""}},
    {"stremio", L"Stremio", true, {L"%LOCALAPPDATA%\\Programs\\Stremio\\stremio-shell-ng.exe", L"%LOCALAPPDATA%\\Programs\\LNV\\Stremio-4\\stremio.exe"}, L"",
     {L"Stremio.app", L""}, {"com.stremio.Stremio", ""}, {L"stremio", L""}},
    {"nuvio", L"Nuvio", true, {L"%ProgramFiles%\\Nuvio\\Nuvio.exe", L"%LOCALAPPDATA%\\Nuvio\\Nuvio.exe"}, L"", {L"Nuvio.app", L""}, {}, {L"nuvio", L"Nuvio"}},
    {"vlc", L"VLC", true, {L"%ProgramFiles%\\VideoLAN\\VLC\\vlc.exe", L"%ProgramFiles(x86)%\\VideoLAN\\VLC\\vlc.exe"}, L"",
     {L"VLC.app", L""}, {"org.videolan.VLC", ""}, {L"vlc", L""}},
    {"plex", L"Plex", true, {L"%ProgramFiles%\\Plex\\Plex HTPC\\Plex HTPC.exe", L"%ProgramFiles%\\Plex\\Plex\\Plex.exe"}, L"",
     {L"Plex HTPC.app", L"Plex.app"}, {"tv.plex.PlexHTPC", "tv.plex.PlexDesktop"}, {}},
    {"jellyfin", L"Jellyfin", true, {L"%ProgramFiles%\\Jellyfin\\Jellyfin Desktop\\Jellyfin Desktop.exe", L"%ProgramFiles%\\Jellyfin\\Jellyfin Media Player\\JellyfinMediaPlayer.exe"}, L"",
     {L"Jellyfin Desktop.app", L"Jellyfin Media Player.app"}, {"org.jellyfin.JellyfinDesktop", "com.github.iwalton3.jellyfin-media-player"}, {L"jellyfin-desktop", L"jellyfinmediaplayer"}},
    {"kodi", L"Kodi", true, {L"%ProgramFiles%\\Kodi\\kodi.exe", L"%ProgramFiles(x86)%\\Kodi\\kodi.exe"}, L"", {L"Kodi.app", L""}, {"tv.kodi.Kodi", ""}, {L"kodi", L""}},
    {"appletv", L"Apple TV", true, {L"%LOCALAPPDATA%\\Microsoft\\WindowsApps\\AppleTV.exe", L""}, L"", {L"TV.app", L""}, {}, {}},
    {"obs", L"OBS Studio", false, {L"%ProgramFiles%\\obs-studio\\bin\\64bit\\obs64.exe", L""}, L"", {L"OBS.app", L""}, {"com.obsproject.Studio", ""}, {L"obs", L""}},
    {"firefox", L"Firefox", false, {L"%ProgramFiles%\\Mozilla Firefox\\firefox.exe", L"%LOCALAPPDATA%\\Mozilla Firefox\\firefox.exe"}, L"",
     {L"Firefox.app", L""}, {"org.mozilla.firefox", ""}, {L"firefox", L""}},
    {"chrome", L"Google Chrome", false, {L"%ProgramFiles%\\Google\\Chrome\\Application\\chrome.exe", L"%ProgramFiles(x86)%\\Google\\Chrome\\Application\\chrome.exe"}, L"",
     {L"Google Chrome.app", L""}, {"com.google.Chrome", ""}, {L"google-chrome", L"google-chrome-stable"}},
    {"telegram", L"Telegram", false, {L"%APPDATA%\\Telegram Desktop\\Telegram.exe", L""}, L"", {L"Telegram.app", L"Telegram Desktop.app"}, {"org.telegram.desktop", ""}, {L"telegram-desktop", L"Telegram"}},
    {"whatsapp", L"WhatsApp", false, {L"%LOCALAPPDATA%\\Microsoft\\WindowsApps\\WhatsApp.exe", L"%LOCALAPPDATA%\\WhatsApp\\WhatsApp.exe"}, L"", {L"WhatsApp.app", L""}, {}, {}},
    {"signal", L"Signal", false, {L"%LOCALAPPDATA%\\Programs\\signal-desktop\\Signal.exe", L""}, L"", {L"Signal.app", L""}, {"org.signal.Signal", ""}, {L"signal-desktop", L""}},
    {"teamspeak", L"TeamSpeak", false, {L"%ProgramFiles%\\TeamSpeak\\TeamSpeak.exe", L"%ProgramFiles%\\TeamSpeak 3 Client\\ts3client_win64.exe"}, L"",
     {L"TeamSpeak.app", L"TeamSpeak 3 Client.app"}, {"com.teamspeak.TeamSpeak", "com.teamspeak.TeamSpeak3"}, {L"teamspeak", L"ts3client"}},
};

std::optional<Found> locate(const Known& app, const launchers::Probe& probe) {
    const auto there = [&](const std::filesystem::path& file) { return !file.empty() && probe.exists && probe.exists(file); };
    const auto answer = [&](std::filesystem::path program, std::wstring arguments = {}) {
        return Found{std::string(app.id), std::wstring(app.name), std::move(program), std::move(arguments), app.offered};
    };
    if (probe.mac) {
        for (const auto bundle : app.mac)
            for (const auto& folder : probe.applications)
                if (const auto file = folder / std::wstring(bundle); !bundle.empty() && there(file)) return answer(file);
        return std::nullopt;
    }
    if (probe.windows) {
        for (const auto place : app.windows)
            if (const std::filesystem::path file(launchers::expand(place, probe)); !place.empty() && there(file)) return answer(file, std::wstring(app.windows_arguments));
        return std::nullopt;
    }
    for (const auto id : app.flatpak)
        for (const auto& folder : probe.flatpak_apps)
            if (!id.empty() && there(folder / std::string(id))) return answer(L"flatpak", L"run " + text_encoding::wide(id));
    if (probe.which)
        for (const auto command : app.commands)
            if (!command.empty()) if (const auto file = probe.which(command); !file.empty()) return answer(file);
    return std::nullopt;
}

std::string field(const json::Value& item, std::string_view name) {
    const auto* value = item.get(name);
    return value && value->type == json::Value::Type::string ? value->text : std::string{};
}
constexpr size_t max_document = 512 * 1024;
bool plainText(std::wstring_view text) { return std::none_of(text.begin(), text.end(), [](wchar_t ch) { return ch < L' ' || ch == 127; }); }
} // namespace

std::span<const Known> catalog() { return known; }

std::vector<Found> detect(const launchers::Probe& probe) {
    std::vector<Found> result;
    for (const auto& entry : launchers::catalog()) {
        if (entry.group == launchers::Group::emulation) continue;
        if (auto place = launchers::detect(entry, probe); place && place->prefix.empty()) // One in a Wine prefix starts from the Stores.
            result.push_back({std::string(entry.id), std::wstring(entry.name), std::move(place->program), std::move(place->arguments), true});
    }
    for (const auto& app : known) if (auto place = locate(app, probe)) result.push_back(std::move(*place));
    return result;
}

bool shown(const Choice& choice, const Found& app) {
    const auto answer = choice.shown.find(app.id);
    return answer == choice.shown.end() ? app.offered : answer->second;
}

bool valid(const Added& app) {
    return custom_games::validId(app.id) && !custom_games::trim(app.name).empty() && app.name.size() <= custom_games::max_name && plainText(app.name) &&
           app.path.is_absolute() && app.path.native().size() <= custom_games::max_path &&
           app.arguments.size() <= custom_games::max_arguments && plainText(app.arguments);
}

Choice parse(std::string_view bytes) {
    Choice result;
    const auto root = bytes.size() <= max_document ? json::parse(bytes) : std::nullopt;
    const auto* version = root ? root->get("version") : nullptr;
    if (!version || version->type != json::Value::Type::number || version->numeric != 1) { result.readable = false; return result; }
    if (const auto* answers = root->get("shown"); answers && answers->type == json::Value::Type::object)
        for (const auto& [id, value] : answers->properties)
            if (value.type == json::Value::Type::boolean && id.size() <= 40 && result.shown.size() < 200) result.shown[id] = value.flag;
    if (const auto* list = root->get("added"); list && list->type == json::Value::Type::array)
        for (const auto& item : list->elements) {
            if (item.type != json::Value::Type::object) continue;
            Added app{field(item, "id"), text_encoding::wide(field(item, "name")), text_encoding::wide(field(item, "path")), text_encoding::wide(field(item, "arguments"))};
            const bool twice = std::any_of(result.added.begin(), result.added.end(), [&](const Added& other) { return other.id == app.id; });
            if (valid(app) && !twice && result.added.size() < max_added) result.added.push_back(std::move(app));
        }
    return result;
}

std::string format(const Choice& choice) {
    auto root = json::object();
    root.properties["version"] = json::number(1);
    auto answers = json::object();
    for (const auto& [id, value] : choice.shown) answers.properties[id] = json::boolean(value);
    root.properties["shown"] = std::move(answers);
    auto list = json::array();
    for (const auto& app : choice.added) {
        auto item = json::object();
        item.properties["id"] = json::string(app.id);
        item.properties["name"] = json::string(text_encoding::utf8Lenient(app.name));
        item.properties["path"] = json::string(text_encoding::utf8Lenient(app.path.wstring()));
        if (!app.arguments.empty()) item.properties["arguments"] = json::string(text_encoding::utf8Lenient(app.arguments));
        list.elements.push_back(std::move(item));
    }
    root.properties["added"] = std::move(list);
    return json::serialize(root) + "\n";
}

Choice load(const std::filesystem::path& file) {
    std::error_code ec;
    if (!std::filesystem::exists(file, ec)) return {};
    auto result = parse(file_io::readText(file, max_document));
    if (!result.readable) { // Kept beside it: the next choice writes a new file.
        auto copy = file; copy += L".bak";
        std::filesystem::copy_file(file, copy, std::filesystem::copy_options::overwrite_existing, ec);
    }
    return result;
}

bool save(const Choice& choice, const std::filesystem::path& file) {
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    return atomic_file::write(file, format(choice));
}

std::wstring nameOf(const std::filesystem::path& program) {
    const auto stem = program.stem().wstring();
    const auto* mark = app_marks::named(stem);
    return mark ? std::wstring(mark->name) : stem.substr(0, custom_games::max_name);
}

namespace {
Game entry(std::string id, std::wstring name, const std::filesystem::path& program, std::wstring arguments, bool installed) {
    Game game;
    game.kind = GameKind::store;
    game.source = GameSource::app;
    game.source_id = std::move(id);
    game.name = std::move(name);
    game.installed = installed;
    game.play_action = GameAction{program.wstring(), std::move(arguments), program.is_absolute() ? program.parent_path() : std::filesystem::path{}, ActionKind::open_client};
    return game;
}
}
Game makeGame(const Found& app) { return entry(app.id, app.name, app.program, app.arguments, true); }
Game makeGame(const Added& app, bool installed) { return entry(app.id, app.name, app.path, app.arguments, installed); }
} // namespace apps
