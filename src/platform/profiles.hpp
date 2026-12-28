#pragma once
// The people who use this Launchme: who they are, how they sign in, and what a child may
// do. Everything here is pure or a small file, so it is unit-tested without the launcher.
//
// A child's profile is a fence, not a safe: whoever opens the file manager or Steam goes round it.
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace profiles {
enum class Kind { owner, adult, child };

struct Pin {
    int length = 0; // Older profiles require explicit confirmation.
    std::array<uint8_t, 16> salt{};
    std::array<uint8_t, 32> hash{}; // PBKDF2-HMAC-SHA256.
    uint32_t iterations = 0;        // 0: no PIN.
    bool set() const { return iterations != 0; }
};

// Hours are local minutes after midnight; from == to: any hour. from > to runs over midnight.
struct TimeRules {
    int weekday_minutes = 0, weekend_minutes = 0; // A day's play; 0: no limit.
    int from = 0, to = 0;
};

// What an administrator opened for a child. All of it starts closed; the assistant is never there.
struct ChildRules {
    std::vector<std::string> collections; // The only games there are.
    bool friends = false, chat = false, screenshots = false, phone = false, install = false;
    bool pin_to_leave = true; // Another profile, closing Launchme and leaving Tryb TV ask for an administrator's PIN.
    TimeRules time;
};

struct Profile {
    std::string id; // "owner", else 16 hex digits: its folder's name.
    std::wstring name;
    std::string avatar;         // A built-in picture's name, or "file": avatar.png in its folder.
    Kind kind = Kind::adult;
    bool admin = false;         // An adult who runs this Launchme with the owner: profiles, children's rules, the computer's settings.
    Pin pin;
    uint64_t steam_account = 0; // The Steam account its games start with; 0: as for everyone.
    ChildRules rules;           // A child's.

    bool administrator() const { return kind == Kind::owner || (kind == Kind::adult && admin); }
};

enum class SignIn { ask, last, chosen };
struct Store {
    std::vector<Profile> people; // The owner is always there, and first.
    SignIn sign_in = SignIn::ask;
    std::string last, chosen;
    int wrong_pins = 0;
    int64_t locked_until = 0; // Unix seconds: no PIN is tried before.

    const Profile* find(std::string_view id) const;
    const Profile& owner() const { return people.front(); }
};

// A file that is missing or damaged gives the owner alone; `damaged` tells the two apart.
struct Loaded { Store store; bool damaged = false; };
Store initial();
Loaded parse(std::string_view json);
std::string serialize(const Store& store);
Loaded load(const std::filesystem::path& root); // <root>/profiles.json
bool save(const Store& store, const std::filesystem::path& root);
// A forgotten PIN: "launchme --reset-pins" takes every PIN off (whoever can run it can open the files anyway).
bool resetPins(const std::filesystem::path& root);
bool validId(std::string_view id);
std::string newId();
// The owner's files stay where they always were; the others' are in <root>/profiles/<id>.
std::filesystem::path folder(const std::filesystem::path& root, std::string_view id);

// Who comes in without being asked; empty: the sign-in screen. A PIN is still asked for.
std::string signsInByItself(const Store& store);

// Somebody let in goes on in a new process (another person's data is never read by a running one). It finds a ticket:
// one use, two minutes. Not a word on the command line, which a shortcut could carry past the PIN.
bool writeTicket(const std::filesystem::path& root, std::string_view id, uint64_t now);
std::string takeTicket(const std::filesystem::path& root, uint64_t now); // Empty: none, or too old. Always removed.
// Whose data this start reads, and whether somebody has to be asked before anything is shown.
struct Start { std::string id = "owner"; bool ask = false; };
Start start(const Store& store, std::string_view ticket);

bool validPin(std::string_view digits); // 4 to 8 digits.
std::optional<Pin> makePin(std::string_view digits);
bool checkPin(const Pin& pin, std::string_view digits);
// Counts a try. After five wrong ones a pause that doubles from 30 s to an hour, kept over a restart.
enum class Try { right, wrong, locked };
Try tryPin(Store& store, const Pin& pin, std::string_view digits, int64_t now);
// The same for Answer::ask_pin: any administrator's PIN will do. One without a PIN opens nothing.
Try tryAdministrator(Store& store, std::string_view digits, int64_t now);
// Administrators who still have no PIN while there is a child: each is asked to set one.
std::vector<std::string> pinsMissing(const Store& store);

// ---- What the person may do -------------------------------------------------------------------------
// Asked where a thing is done, not only where its button is drawn: links, shortcuts, NFC cards, the phone,
// the tray and the assistant all come by here.
enum class Action {
    play, see_details, favourite, volume, appearance, controllers, avatar, // Always a child's.
    friends, chat, screenshots, phone, install,                            // An administrator's switches.
    settings, game_properties, scripts, mods, uninstall, stores, plugins, add_game, edit_collections, browse_files, browse_web,
    companion, private_games,           // Never.
    computer_settings, manage_profiles, // Administrators; another adult with an administrator's PIN.
    leave,                              // With an administrator's PIN, unless that is off.
};
enum class Answer { yes, no, ask_pin };
Answer allows(const Profile& profile, Action action);

struct GameFacts {
    bool hidden = false, private_game = false, adult = false;
    const std::vector<std::string>* collections = nullptr; // The ids of those it is in.
};
bool sees(const Profile& profile, const GameFacts& game);

// ---- Time ------------------------------------------------------------------------------------------
struct Clock { int weekday = 0; /* 0 Sunday */ int minute = 0; }; // Local.
struct Today { std::string day; int64_t played_seconds = 0; int extra_minutes = 0; }; // "2026-12-22"; extra: given by the owner.
struct TimeLeft {
    bool limited = false;
    int minutes = 0; // Until the day's play or the allowed hours run out, whichever is first; 0: over.
    bool over() const { return limited && minutes <= 0; }
};
TimeLeft timeLeft(const Profile& profile, const Today& today, Clock clock);
}
