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
enum class Status { offline, online, idle, busy };
struct Person { std::string id; std::wstring name, activity, avatar; Status status = Status::online; };
struct Chat { std::string id; std::wstring name, avatar; int unread = 0; };
struct Voice { std::wstring channel; bool operator==(const Voice&) const = default; };
enum class Page { loading, login, asking, app }; // asking: a question or an error over all of it, for the player to answer.
struct State {
    Page page = Page::loading;
    int unread = 0;                    // From the page's title.
    std::optional<Voice> voice;        // In a call or a voice channel.
    bool muted = false, deafened = false;
    std::optional<std::wstring> caller; // Somebody is calling.
    std::optional<std::vector<Person>> friends; // Those online; empty: their list is not on the page now.
    std::vector<Chat> chats;           // The recent conversations.
};
// The answer to read(): nullopt when it is not one.
std::optional<State> parse(std::string_view json);

enum class Press { microphone, sound, leave, answer, decline };
std::wstring read();
std::wstring press(Press what);          // true when its button was there.
std::wstring openChat(std::string_view channel, bool call = false); // A conversation, by its id; `call`: and its voice call.
std::wstring openPerson(std::string_view user, bool call = false);  // The conversation with a friend from the list.

bool snowflake(std::string_view id);
// https://discord.com only, without a port or a name in it: the one page that may use the microphone.
bool own(std::wstring_view url);
// Their pictures' own server.
bool picture(std::wstring_view url);
}
