#pragma once
// Pages a game's mod serves on this computer while it runs (a live map, the inventory), shown on the phone beside the
// game (docs/PHONE.md, "Beside a game"). launchme puts nothing into the game: it asks the ports it knows, and passes the
// page on through a server of its own, on another port than the app's, so that the page cannot reach the app's key.
// Which ports: the list here and the one the player typed on the computer; never one named by the phone.
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace phone_live {
struct Page {
    const wchar_t* game;  // As its title folds (foldGameTitle).
    const wchar_t* name;  // The mod's.
    const wchar_t* about; // Its project, for the player to find it.
    uint16_t port;
    const char* path;
};
std::span<const Page> pages();
std::vector<const Page*> pagesOf(std::wstring_view folded_title);
constexpr bool portAllowed(int port) { return port >= 1024 && port <= 65535; }

// Who may look at which port: a ticket from the app opens a session, kept in the page's cookie.
class Sessions {
public:
    static constexpr int64_t ticket_seconds = 60, session_seconds = 12 * 3600;
    // Empty without random numbers from the system.
    std::string ticket(uint16_t port, std::string path, int64_t now);
    struct Opened { std::string session, path; };
    std::optional<Opened> open(std::string_view ticket, int64_t now); // Once per ticket.
    std::optional<uint16_t> port(std::string_view session, int64_t now) const;
    void clear() { tickets_.clear(); sessions_.clear(); }
private:
    struct Entry { uint16_t port = 0; std::string path; int64_t until = 0; };
    std::map<std::string, Entry, std::less<>> tickets_, sessions_;
};
inline constexpr const char* cookie_name = "launchme_live";
std::string cookieOf(std::string_view header, std::string_view name); // From a Cookie header; empty: not there.
}
