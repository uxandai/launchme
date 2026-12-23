// Mod pages beside a game (src/net/phone_live.hpp): the list, tickets that work once, sessions and the cookie.
#include "../src/net/phone_live.hpp"
#include <iostream>
static int run() {
    using namespace phone_live;
    if (pages().empty()) return 1;
    for (const auto& page : pages()) if (!portAllowed(page.port) || page.path[0] != '/') return 2;
    if (pagesOf(L"satisfactory").size() != 1 || !pagesOf(L"hades").empty()) return 3;
    Sessions sessions;
    if (!sessions.ticket(80, "/", 100).empty()) return 4; // Never a system service's port.
    const auto ticket = sessions.ticket(8086, "/map?x=1", 100);
    if (ticket.size() != 48 || sessions.open("nothing", 100)) return 5;
    const auto opened = sessions.open(ticket, 110);
    if (!opened || opened->path != "/map?x=1" || opened->session == ticket || sessions.open(ticket, 110)) return 6;
    if (sessions.port(opened->session, 110) != 8086 || sessions.port(ticket, 110) || sessions.port(opened->session, 110 + Sessions::session_seconds + 1)) return 7;
    if (sessions.open(sessions.ticket(8086, "/", 100), 100 + Sessions::ticket_seconds + 1)) return 8;
    for (const auto* path : {"//evil.example/", "https://evil.example/", ""}) if (sessions.open(sessions.ticket(8086, path, 100), 100)->path != "/") return 9;
    if (cookieOf("a=1; launchme_live=abc; b=2", cookie_name) != "abc" || !cookieOf("xlaunchme_live=abc", cookie_name).empty() || !cookieOf("", cookie_name).empty()) return 10;
    return 0;
}
int main() { const int result = run(); if (result) std::cerr << "phone_live_tests failed at " << result << '\n'; return result; }
