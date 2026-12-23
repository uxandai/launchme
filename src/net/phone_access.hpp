#pragma once
// Phones allowed into launchme (docs/PHONE.md): a six-digit PIN shown on the screen lets one in, once and for a
// short while; from then on the phone shows a key of its own, of which only the hash is kept. Pure data and time:
// the server (src/net/remote_server.hpp) asks, the settings page lists and removes. Used on one thread at a time.
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace phone_access {
inline constexpr int64_t pin_seconds = 120, ticket_seconds = 600, lock_seconds = 300;
inline constexpr int pin_tries = 5;      // For all phones together: then the PIN is gone.
inline constexpr int locks_after = 3;    // PINs spent on wrong tries, one after another, before a pause.
inline constexpr size_t max_phones = 12;

struct Phone {
    std::string id;           // Public: names the phone in lists and on its page.
    std::string hash;         // SHA-256 of its key.
    std::wstring name;        // "iPhone", as its browser says; the player may rename it.
    int64_t joined = 0, seen = 0;
    bool operator==(const Phone&) const = default;
};

enum class Join { joined, wrong, closed, locked, full, failed };

class Access {
public:
    // A new PIN, the old one is gone; empty while joining is locked or when the system gives no random numbers.
    std::string open(int64_t now);
    void close();
    bool opened(int64_t now) const;
    int64_t pinUntil() const { return pin_until_; }
    int64_t lockedUntil() const { return locked_until_; }
    // joined: `key` is the phone's from now on and is never seen here again.
    Join join(std::string_view pin, std::wstring_view name, int64_t now, std::string& key);
    // The phone whose key this is; notes the visit.
    const Phone* check(std::string_view key, int64_t now);
    bool remove(std::string_view id);
    bool rename(std::string_view id, std::wstring_view name);
    void removeAll() { phones_.clear(); tickets_.clear(); changed_ = true; }
    const std::vector<Phone>& phones() const { return phones_; }

    // For pictures, whose addresses carry no header: a short-lived ticket in place of the key.
    std::string ticket(const Phone& phone, int64_t now);
    bool ticketValid(std::string_view ticket, int64_t now);

    // Once per change worth keeping (joined, removed, renamed; a visit counts once an hour).
    bool takeChanged() { const bool was = changed_; changed_ = false; return was; }
    std::string format() const;
    void parse(std::string_view text); // Never throws; damaged entries are skipped.

private:
    struct Ticket { std::string phone; int64_t until = 0; };
    std::vector<Phone> phones_;
    std::map<std::string, Ticket, std::less<>> tickets_;
    std::string pin_;
    int64_t pin_until_ = 0, locked_until_ = 0;
    int tries_ = 0, spent_ = 0;
    bool changed_ = false;
};

// A browser's User-Agent as a name: "iPhone", "iPad", "Android", "Telefon" for the rest (translated by the page).
std::wstring deviceName(std::string_view user_agent);

// Requests from pages of other sites stop here. `host`: the Host header must be an address (or a name) of this
// computer, against DNS rebinding; `origin`: empty on plain reads, else it has to be this same host.
bool hostAllowed(std::string_view host, uint16_t port, const std::vector<std::string>& names);
bool originAllowed(std::string_view origin, std::string_view host, bool changes_something);
}
