#include "app_marks.hpp"
#include "brand_paths.hpp"

#include <algorithm>
#include <iterator>

namespace app_marks {
namespace {
using namespace brand_paths;
constexpr Mark marks[] = {
    {"steam", L"Steam", steam, 0x1b2838},
    {"gog", L"GOG Galaxy", gog, 0x4b1f6f},
    {"epic", L"Epic Games Launcher", epic, 0x2a2a2e},
    {"ea", L"EA app", ea, 0x8e1b16},
    {"ubisoft", L"Ubisoft Connect", ubisoft, 0x143c8c},
    {"battlenet", L"Battle.net", battlenet, 0x0b3a75},
    {"rockstar", L"Rockstar Games Launcher", rockstar, 0xb87a00},
    {"heroic", L"Heroic Games Launcher", heroic, 0x1f2b4d},
    {"lutris", L"Lutris", lutris, 0x2b2b2b, 0xff9900},
    {"geforcenow", L"GeForce NOW", nvidia, 0x1a1a1a, 0x76b900},
    {"discord", L"Discord", discord, 0x5865f2},
    {"vencord", L"Vesktop", vencord, 0x35263c, 0xeb7396},
    {"spotify", L"Spotify", spotify, 0x191414, 0x1ed760},
    {"applemusic", L"Apple Music", apple_music, 0xfa243c},
    {"youtubemusic", L"YouTube Music", youtube_music, 0xc4001a},
    {"tidal", L"TIDAL", tidal, 0x101010},
    {"deezer", L"Deezer", deezer, 0x7a1fd1},
    {"stremio", L"Stremio", stremio, 0x4a3fb5},
    {"vlc", L"VLC", vlc, 0xe87400},
    {"plex", L"Plex", plex, 0x282a2d, 0xebaf00},
    {"jellyfin", L"Jellyfin", jellyfin, 0x000b25, 0x00a4dc},
    {"kodi", L"Kodi", kodi, 0x0f6f93},
    {"appletv", L"Apple TV", apple_tv, 0x101012},
    {"obs", L"OBS Studio", obs, 0x302e31},
    {"firefox", L"Firefox", firefox, 0x20123a, 0xff7139},
    {"chrome", L"Google Chrome", chrome, 0x2f6fde},
    {"telegram", L"Telegram", telegram, 0x1f88bd},
    {"whatsapp", L"WhatsApp", whatsapp, 0x0b7a3b},
    {"signal", L"Signal", signal_app, 0x3b45fd},
    {"moonlight", L"Moonlight", moonlight, 0x3a3f8f},
    {"teamspeak", L"TeamSpeak", teamspeak, 0x2b3a67},
};

std::string plain(std::wstring_view name) {
    std::string text;
    for (const wchar_t ch : name) {
        if (ch >= L'A' && ch <= L'Z') text += static_cast<char>(ch - L'A' + 'a');
        else if ((ch >= L'a' && ch <= L'z') || (ch >= L'0' && ch <= L'9')) text += static_cast<char>(ch);
    }
    return text;
}
struct Alias { std::string_view name, id; };
constexpr Alias aliases[] = {
    {"vlcmediaplayer", "vlc"}, {"music", "applemusic"}, {"tv", "appletv"}, {"vencord", "vencord"}, {"steam", "steam"}, {"goggalaxy", "gog"},
    {"epicgames", "epic"}, {"heroic", "heroic"}, {"chrome", "chrome"}, {"obs", "obs"}, {"nvidiageforcenow", "geforcenow"},
    {"plexhtpc", "plex"}, {"jellyfinmediaplayer", "jellyfin"}, {"jellyfindesktop", "jellyfin"}, {"telegramdesktop", "telegram"},
    {"mozillafirefox", "firefox"}, {"tidalhifi", "tidal"},
};
} // namespace

const char* const generic = "M3 3H11V11H3ZM13 3H21V11H13ZM3 13H11V21H3ZM13 13H21V21H13Z";

const Mark* find(std::string_view id) {
    const auto found = std::find_if(std::begin(marks), std::end(marks), [&](const Mark& mark) { return mark.id == id; });
    return found == std::end(marks) ? nullptr : &*found;
}

const Mark* named(std::wstring_view name) {
    const auto key = plain(name);
    if (key.empty()) return nullptr;
    for (const auto& mark : marks) if (plain(mark.name) == key) return &mark;
    for (const auto& alias : aliases) if (alias.name == key) return find(alias.id);
    return nullptr;
}

std::string slug(std::wstring_view name) {
    std::string text;
    for (const wchar_t ch : name) {
        // Its own spelling of the signs that are part of a name; a letter outside ASCII has no safe one.
        if (ch == L'+') text += "plus";
        else if (ch == L'.') text += "dot";
        else if (ch == L'&') text += "and";
        else if (ch > 127) return {};
        else text += plain(std::wstring_view(&ch, 1));
    }
    return text.size() >= 2 && text.size() <= 60 ? text : std::string{};
}
} // namespace app_marks
