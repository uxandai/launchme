// Letting a phone in (src/net/phone_access.hpp): the PIN's time and tries, keys kept as hashes, tickets for
// pictures, the kept list, and requests other sites' pages would send.
#include "../src/net/phone_access.hpp"

#include <iostream>

namespace {
using namespace phone_access;
int run() {
    Access access;
    std::string key;
    if (access.join("123456", L"x", 100, key) != Join::closed) return 1;
    auto pin = access.open(100);
    if (pin.size() != 6 || pin.find_first_not_of("0123456789") != pin.npos || !access.opened(100 + pin_seconds - 1) || access.opened(100 + pin_seconds)) return 2;
    const std::string wrong = pin == "000000" ? "000001" : "000000";
    if (access.join(wrong, L"x", 101, key) != Join::wrong || !key.empty()) return 3;
    if (access.join(pin, L"  Kasia\n's iPhone ", 101, key) != Join::joined || key.size() != 40) return 4;
    if (access.phones().size() != 1 || access.phones()[0].name != L"Kasia's iPhone" || !access.takeChanged() || access.takeChanged()) return 5;
    std::string second;
    if (access.join(pin, L"y", 102, second) != Join::closed) return 6; // Once.
    if (!access.check(key, 200) || access.check(key + "a", 200) || access.check(std::string(40, 'a'), 200) || access.check("", 200)) return 7;
    if (access.takeChanged() || !access.check(key, 101 + 3600) || !access.takeChanged()) return 8; // A visit counts once an hour.

    // The file has no key, only what recognises it.
    const auto kept = access.format();
    if (kept.find(key) != kept.npos) return 9;
    Access later;
    later.parse(kept);
    if (later.phones() != access.phones() || !later.check(key, 300)) return 10;
    later.parse("{\"phones\":[{\"id\":\"x\"},5,{\"id\":\"abcdefghijkl\",\"hash\":\"short\"}]}");
    if (!later.phones().empty()) return 11;
    later.parse("[");

    // Pictures.
    const auto ticket = access.ticket(access.phones()[0], 1000);
    if (ticket.empty() || access.ticket(access.phones()[0], 1001) != ticket || !access.ticketValid(ticket, 1000 + ticket_seconds - 1) || access.ticketValid(ticket, 1000 + ticket_seconds) ||
        access.ticketValid("", 1000) || access.ticket(access.phones()[0], 1000 + ticket_seconds / 2) == ticket) return 12;
    const auto id = access.phones()[0].id;
    if (!access.rename(id, L"Telefon Kasi") || access.phones()[0].name != L"Telefon Kasi" || access.rename("nobody", L"x")) return 13;
    if (!access.remove(id) || access.check(key, 1002) || access.ticketValid(ticket, 1002) || access.remove(id)) return 14;

    // Guessing: five tries spend a PIN, three such PINs lock joining for a while.
    int64_t now = 5000;
    for (int round = 1; round <= locks_after; ++round) {
        pin = access.open(now);
        for (int i = 1; i < pin_tries; ++i) if (access.join("x", L"", now, key) != Join::wrong) return 15;
        if (access.join("x", L"", now, key) != (round < locks_after ? Join::closed : Join::locked) || access.opened(now)) return 16;
        if (access.join(pin, L"", now, key) == Join::joined) return 17;
    }
    if (!access.open(now + lock_seconds - 1).empty() || access.open(now + lock_seconds).empty()) return 18;
    now += lock_seconds;
    for (size_t i = 0; i < max_phones; ++i) if (access.join(access.open(now), L"", now, key) != Join::joined) return 19;
    if (access.join(access.open(now), L"", now, key) != Join::full) return 20;

    if (deviceName("Mozilla/5.0 (iPhone; CPU iPhone OS 26_0 like Mac OS X)") != L"iPhone" || deviceName("Mozilla/5.0 (Linux; Android 16)") != L"Android" || deviceName("") != L"Telefon") return 21;

    const std::vector<std::string> names{"192.168.1.5", "komputer.tail1234.ts.net", "localhost"};
    if (!hostAllowed("192.168.1.5:47811", 47811, names) || hostAllowed("192.168.1.5:80", 47811, names) || hostAllowed("evil.example:47811", 47811, names) ||
        hostAllowed("192.168.1.5", 47811, names) || !hostAllowed("Komputer.tail1234.ts.net", 47811, names) || hostAllowed("other.ts.net", 47811, names) || hostAllowed("", 47811, names)) return 22;
    if (!originAllowed("", "a:1", false) || originAllowed("", "a:1", true) || !originAllowed("http://a:1", "A:1", true) || !originAllowed("https://a", "a", true) ||
        originAllowed("https://evil.example", "a:1", true) || originAllowed("null", "a:1", true) || originAllowed("https://evil.example", "a:1", false)) return 23;
    return 0;
}
}
int main() {
    const int result = run();
    if (result) std::cerr << "phone_access_tests failed at " << result << '\n';
    return result;
}
