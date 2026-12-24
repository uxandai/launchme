#pragma once
// The phone app's side of the launcher (src/app/phone.cpp, docs/PHONE.md): who may in, and the server.
#include "../net/phone_access.hpp"
#include "../net/phone_live.hpp"
#include "../library/screenshots.hpp"
#include "../net/glance.hpp"
#include "../net/remote_server.hpp"
#include "../net/second_screen.hpp"
#include "../store/aurelia.hpp"

#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace launcher_state {
// Asked on the server's threads and on the UI thread, always under its mutex.
struct PhoneGate {
    std::mutex mutex;
    phone_access::Access access;
    std::vector<std::string> names; // This computer's addresses and names, as a Host header has them.
    uint16_t port = 0;
};
// What the server read for the phone and is asked for again in pictures. Its threads share it, under its mutex.
struct PhoneShelf {
    std::mutex mutex;
    phone_live::Sessions live;
    std::shared_ptr<second_screen::Hub> screen; // While the phone is on.
    std::vector<screenshots::Entry> shots;
    int64_t shots_read = 0;
    std::map<std::string, glance::Item> articles; // By their links, as shown.
};
struct PhoneChat {
    uint64_t id = 0; // The friend's.
    std::vector<aurelia::ChatMessage> messages;
    std::wstring why;
    int64_t read = 0;
    bool busy = false;
};
struct Phone {
    std::shared_ptr<PhoneGate> gate = std::make_shared<PhoneGate>();
    std::shared_ptr<PhoneShelf> shelf = std::make_shared<PhoneShelf>();
    PhoneChat chat;
    int64_t friends_until = 0, friends_at = 0; // The phone looks at the friends; when to read them again.
    std::unique_ptr<remote::Server> server, live; // live: mods' pages, on the next port (phone_live.cpp).
    std::vector<remote::Address> addresses;
    std::string pin;            // Shown in Settings while it works.
    int64_t pin_until = 0;
    std::shared_ptr<const std::vector<uint8_t>> qr; // Modules of the address with the PIN.
    int qr_size = 0;
    int64_t save_at = 0;
    std::wstring typed;         // What the phone's text field last put into the one on the screen.
    bool failed = false;        // The port was taken.
    bool read = false;          // phones.json was read.
    bool loopback = false;      // UI tests.
};
}
