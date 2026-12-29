#pragma once
// Discord inside Launchme (experimental): what the official web client, open in a WebView2 of its own (src/ui/web_window.hpp),
// shows on its page, and its own buttons pressed from the side panel. Only what is drawn is read, as a screen reader would;
// the account's token, Discord's private API and the client's code are never touched. Discord can change its page at any time:
// everything here is optional, and what cannot be found is simply not offered. Pure: the script's text and its answer.
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace discord_page {
// Not /channels/@me: with Discord's own program running, that one asks first which of the two to open.
inline constexpr wchar_t home[] = L"https://discord.com/app";
struct Chat { std::string id; std::wstring name, avatar, line; int unread = 0; }; // line: what stands under the name there.
// A server's channel, as last seen open.
struct Channel { std::string server, id; std::wstring name, place, icon; bool operator==(const Channel&) const = default; };
struct Voice { std::wstring channel; bool operator==(const Voice&) const = default; };
enum class Page { loading, login, asking, app }; // asking: a question or an error over all of it, for the player to answer.
struct State {
    Page page = Page::loading;
    int unread = 0;                    // From the page's title.
    std::optional<Voice> voice;        // In a call or a voice channel.
    bool muted = false, deafened = false;
    std::optional<std::wstring> caller; // Somebody is calling.
    std::vector<Chat> chats;           // The recent conversations; none while a server's page stands in their place.
    std::optional<Channel> here;       // The server's channel open now.
};
// The answer to read(): nullopt when it is not one.
std::optional<State> parse(std::string_view json);

enum class Press { microphone, sound, leave, answer, decline };
std::wstring read();
std::wstring press(Press what);          // true when its button was there.
std::wstring openChat(std::string_view channel, bool call = false); // A conversation, by its id; `call`: and its voice call.
std::wstring openChannel(std::string_view server, std::string_view channel);

inline bool snowflake(std::string_view id) { return id.size() >= 16 && id.size() <= 20 && id.find_first_not_of("0123456789") == id.npos; }
// https://discord.com only, without a port or a name in it: the one page that may use the microphone.
bool own(std::wstring_view url);
// Their pictures' own server.
inline bool picture(std::wstring_view url) { return url.starts_with(L"https://cdn.discordapp.com/") && url.find_first_of(L"\r\n\t \"|") == url.npos; }
std::wstring thumbnail(std::wstring_view url); // The same picture as a PNG of 128 px.
}
