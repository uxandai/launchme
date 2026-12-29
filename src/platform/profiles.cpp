#include "profiles.hpp"

#include "../net/json.hpp"
#include "atomic_file.hpp"
#include "file_io.hpp"
#include "password_crypto.hpp"
#include "text_encoding.hpp"

#include <algorithm>
#include <cmath>
#include <random>

namespace profiles {
namespace {
constexpr uint32_t pin_iterations = 300000;
constexpr size_t max_people = 16, max_file = 1024 * 1024;

template <size_t Size> std::string hex(const std::array<uint8_t, Size>& bytes) {
    constexpr char digits[] = "0123456789abcdef";
    std::string out;
    for (const uint8_t byte : bytes) { out += digits[byte >> 4]; out += digits[byte & 15]; }
    return out;
}
template <size_t Size> bool unhex(std::string_view text, std::array<uint8_t, Size>& bytes) {
    if (text.size() != Size * 2) return false;
    const auto digit = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
    for (size_t i = 0; i < Size; ++i) {
        const int high = digit(text[2 * i]), low = digit(text[2 * i + 1]);
        if (high < 0 || low < 0) return false;
        bytes[i] = static_cast<uint8_t>(high * 16 + low);
    }
    return true;
}
template <size_t Size> std::array<uint8_t, Size> randomBytes() {
    std::random_device device;
    std::array<uint8_t, Size> bytes{};
    for (auto& byte : bytes) byte = static_cast<uint8_t>(device());
    return bytes;
}
std::string textOf(const json::Value& value, std::string_view name) {
    const auto* found = value.get(name);
    return found ? found->stringOr() : std::string{};
}
bool flagOf(const json::Value& value, std::string_view name, bool otherwise = false) {
    const auto* found = value.get(name);
    return found && found->type == json::Value::Type::boolean ? found->flag : otherwise;
}
int64_t wholeOf(const json::Value& value, std::string_view name, int64_t lowest, int64_t highest) {
    const auto* found = value.get(name);
    if (!found || found->type != json::Value::Type::number || !std::isfinite(found->numeric)) return std::clamp<int64_t>(0, lowest, highest);
    return static_cast<int64_t>(std::clamp(found->numeric, static_cast<double>(lowest), static_cast<double>(highest)));
}
const char* nameOf(Kind kind) { return kind == Kind::owner ? "owner" : kind == Kind::child ? "child" : "adult"; }

std::optional<Profile> person(const json::Value& value) {
    Profile out;
    out.id = textOf(value, "id");
    out.name = text_encoding::wideLenient(textOf(value, "name"));
    if (!validId(out.id) || out.name.empty()) return std::nullopt;
    if (out.name.size() > 40) out.name.resize(40);
    out.avatar = textOf(value, "avatar");
    // Pictures of 1.5.0 and before that have no namesake now: the nearest one.
    for (const auto& [old, now] : {std::pair{"knight", "royal"}, {"potion", "genie"}, {"slime", "octopus"}, {"narwhal", "dolphin"}, {"walrus", "seal"},
                                   {"alien-green", "alien"}, {"alien-blue", "invader"}, {"alien-pink", "alien"}})
        if (out.avatar == old) { out.avatar = now; break; }
    // A kind this version does not know is the one that may do least.
    const auto kind = textOf(value, "kind");
    out.kind = out.id == "owner" ? Kind::owner : kind == "adult" ? Kind::adult : Kind::child;
    out.admin = out.kind == Kind::adult && flagOf(value, "admin");
    const auto account = textOf(value, "steam_account"); // 64 bits do not fit a JSON number.
    if (!account.empty() && account.size() <= 20 && std::all_of(account.begin(), account.end(), [](char c) { return c >= '0' && c <= '9'; }))
        for (const char c : account) out.steam_account = out.steam_account * 10 + static_cast<uint64_t>(c - '0');
    if (const auto* pin = value.get("pin")) {
        out.pin.length = static_cast<int>(wholeOf(*pin, "length", 0, 8));
        if (out.pin.length < 4) out.pin.length = 0;
        out.pin.iterations = static_cast<uint32_t>(wholeOf(*pin, "iterations", 0, 10'000'000));
        // A PIN that cannot be read must not become no PIN: nothing matches this one.
        if (!unhex(textOf(*pin, "salt"), out.pin.salt) || !unhex(textOf(*pin, "hash"), out.pin.hash) || !out.pin.iterations) { out.pin = {}; out.pin.iterations = 1; }
    }
    if (const auto* rules = value.get("child")) {
        if (const auto* list = rules->get("collections"))
            for (const auto& item : list->elements) if (auto id = item.stringOr(); !id.empty()) out.rules.collections.push_back(std::move(id));
        out.rules.friends = flagOf(*rules, "friends"); out.rules.chat = flagOf(*rules, "chat"); out.rules.screenshots = flagOf(*rules, "screenshots");
        out.rules.phone = flagOf(*rules, "phone"); out.rules.install = flagOf(*rules, "install");
        out.rules.pin_to_leave = flagOf(*rules, "pin_to_leave", true);
        out.rules.time.weekday_minutes = static_cast<int>(wholeOf(*rules, "weekday_minutes", 0, 1440));
        out.rules.time.weekend_minutes = static_cast<int>(wholeOf(*rules, "weekend_minutes", 0, 1440));
        out.rules.time.from = static_cast<int>(wholeOf(*rules, "from", 0, 1439));
        out.rules.time.to = static_cast<int>(wholeOf(*rules, "to", 0, 1439));
    }
    return out;
}

json::Value written(const Profile& profile) {
    auto out = json::object();
    out.properties["id"] = json::string(profile.id);
    out.properties["name"] = json::string(text_encoding::utf8(profile.name));
    out.properties["kind"] = json::string(nameOf(profile.kind));
    if (profile.kind == Kind::adult && profile.admin) out.properties["admin"] = json::boolean(true);
    if (!profile.avatar.empty()) out.properties["avatar"] = json::string(profile.avatar);
    if (profile.steam_account) out.properties["steam_account"] = json::string(std::to_string(profile.steam_account));
    if (profile.pin.set()) {
        auto pin = json::object();
        if (profile.pin.length) pin.properties["length"] = json::number(profile.pin.length);
        pin.properties["salt"] = json::string(hex(profile.pin.salt));
        pin.properties["hash"] = json::string(hex(profile.pin.hash));
        pin.properties["iterations"] = json::number(profile.pin.iterations);
        out.properties["pin"] = std::move(pin);
    }
    if (profile.kind == Kind::child) {
        const auto& rules = profile.rules;
        auto child = json::object(), list = json::array();
        for (const auto& id : rules.collections) list.elements.push_back(json::string(id));
        child.properties["collections"] = std::move(list);
        const std::pair<const char*, bool> switches[] = {{"friends", rules.friends}, {"chat", rules.chat}, {"screenshots", rules.screenshots},
            {"phone", rules.phone}, {"install", rules.install}, {"pin_to_leave", rules.pin_to_leave}};
        for (const auto& [name, on] : switches) child.properties[name] = json::boolean(on);
        const std::pair<const char*, int> numbers[] = {{"weekday_minutes", rules.time.weekday_minutes}, {"weekend_minutes", rules.time.weekend_minutes}, {"from", rules.time.from}, {"to", rules.time.to}};
        for (const auto& [name, number] : numbers) child.properties[name] = json::number(number);
        out.properties["child"] = std::move(child);
    }
    return out;
}
}

const Profile* Store::find(std::string_view id) const {
    const auto found = std::find_if(people.begin(), people.end(), [&](const Profile& one) { return one.id == id; });
    return found == people.end() ? nullptr : &*found;
}

Store initial() {
    Store store;
    Profile owner;
    owner.id = "owner"; owner.kind = Kind::owner;
    store.people.push_back(std::move(owner));
    return store;
}

bool validId(std::string_view id) {
    return id == "owner" || (id.size() == 16 && std::all_of(id.begin(), id.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }));
}
std::string newId() { return hex(randomBytes<8>()); }

std::filesystem::path folder(const std::filesystem::path& root, std::string_view id) {
    // An id that is not one never reaches a path.
    return id == "owner" || !validId(id) ? root : root / L"profiles" / std::filesystem::path(std::string(id));
}

Loaded parse(std::string_view text) {
    const auto document = json::parse(text);
    const auto* people = document ? document->get("people") : nullptr;
    if (!people || people->type != json::Value::Type::array) return {initial(), true};
    Loaded out;
    auto& store = out.store;
    for (const auto& item : people->elements) {
        auto one = person(item);
        if (!one || store.find(one->id) || store.people.size() >= max_people) { out.damaged = true; continue; }
        if (one->kind == Kind::owner) store.people.insert(store.people.begin(), std::move(*one));
        else store.people.push_back(std::move(*one));
    }
    if (store.people.empty() || store.people.front().kind != Kind::owner) { store.people.insert(store.people.begin(), initial().people.front()); out.damaged = true; }
    const auto mode = textOf(*document, "sign_in");
    store.sign_in = mode == "last" ? SignIn::last : mode == "chosen" ? SignIn::chosen : SignIn::ask;
    store.last = textOf(*document, "last"); store.chosen = textOf(*document, "chosen");
    store.wrong_pins = static_cast<int>(wholeOf(*document, "wrong_pins", 0, 1000));
    store.locked_until = wholeOf(*document, "locked_until", 0, 1LL << 40);
    return out;
}

std::string serialize(const Store& store) {
    auto document = json::object(), people = json::array();
    for (const auto& one : store.people) {
        auto value = written(one);
        // The owner has no name until there is someone to tell them from.
        if (one.kind == Kind::owner && one.name.empty()) value.properties["name"] = json::string("Launchme");
        people.elements.push_back(std::move(value));
    }
    document.properties["people"] = std::move(people);
    document.properties["sign_in"] = json::string(store.sign_in == SignIn::last ? "last" : store.sign_in == SignIn::chosen ? "chosen" : "ask");
    document.properties["last"] = json::string(store.last);
    document.properties["chosen"] = json::string(store.chosen);
    if (store.wrong_pins) document.properties["wrong_pins"] = json::number(store.wrong_pins);
    if (store.locked_until) document.properties["locked_until"] = json::number(static_cast<double>(store.locked_until));
    return json::serialize(document);
}

Loaded load(const std::filesystem::path& root) {
    const auto file = root / L"profiles.json";
    std::error_code ec;
    if (!std::filesystem::exists(file, ec) && !ec) return {initial(), false};
    return parse(file_io::readTextWithoutBom(file, max_file));
}
bool save(const Store& store, const std::filesystem::path& root) {
    std::error_code ec;
    std::filesystem::create_directories(root, ec);
    return atomic_file::writeDurable(root / L"profiles.json", serialize(store), 0600);
}

bool resetPins(const std::filesystem::path& root) {
    auto loaded = load(root);
    if (loaded.damaged) return false;
    for (auto& person : loaded.store.people) person.pin = {};
    loaded.store.wrong_pins = 0;
    return save(loaded.store, root);
}

std::string signsInByItself(const Store& store) {
    if (store.people.size() == 1) return store.people.front().id;
    const auto& wanted = store.sign_in == SignIn::last ? store.last : store.chosen;
    return store.sign_in != SignIn::ask && store.find(wanted) ? wanted : std::string{};
}

bool writeTicket(const std::filesystem::path& root, std::string_view id, uint64_t now) {
    if (id != "owner" && !validId(id)) return false;
    std::ofstream out(root / L"sign-in.ticket", std::ios::binary | std::ios::trunc);
    out << id << ' ' << now;
    out.close();
    return static_cast<bool>(out);
}
std::string takeTicket(const std::filesystem::path& root, uint64_t now) {
    const auto path = root / L"sign-in.ticket";
    std::string id;
    uint64_t written = 0;
    {
        std::ifstream in(path, std::ios::binary);
        if (!(in >> id >> written)) id.clear();
    }
    std::error_code ec;
    std::filesystem::remove(path, ec);
    if (ec || written > now || now - written > 120) return {}; // One that cannot be removed would open the door every time.
    return id;
}
Start start(const Store& store, std::string_view ticket) {
    if (!ticket.empty() && store.find(ticket)) return {std::string(ticket), false};
    const auto alone = signsInByItself(store);
    if (const auto* person = store.find(alone)) return {alone, person->pin.set()};
    return {store.find(store.last) ? store.last : store.owner().id, true}; // The last person's launcher waits under the question.
}

bool validPin(std::string_view digits) {
    return digits.size() >= 4 && digits.size() <= 8 && std::all_of(digits.begin(), digits.end(), [](char c) { return c >= '0' && c <= '9'; });
}
std::optional<Pin> makePin(std::string_view digits) {
    if (!validPin(digits)) return std::nullopt;
    Pin pin;
    pin.length = static_cast<int>(digits.size());
    pin.salt = randomBytes<16>(); pin.iterations = pin_iterations;
    const auto hash = password_crypto::pbkdf2Sha256(digits, pin.salt.data(), pin.salt.size(), pin.iterations, pin.hash.size());
    if (!hash || hash->size() != pin.hash.size()) return std::nullopt;
    std::copy(hash->begin(), hash->end(), pin.hash.begin());
    return pin;
}
bool checkPin(const Pin& pin, std::string_view digits) {
    if (!pin.set()) return true;
    if (!validPin(digits)) return false;
    const auto hash = password_crypto::pbkdf2Sha256(digits, pin.salt.data(), pin.salt.size(), pin.iterations, pin.hash.size());
    if (!hash || hash->size() != pin.hash.size()) return false;
    uint8_t differs = 0;
    for (size_t i = 0; i < pin.hash.size(); ++i) differs |= static_cast<uint8_t>((*hash)[i] ^ pin.hash[i]);
    return !differs;
}
namespace {
template <class Check> Try counted(Store& store, int64_t now, Check&& right) {
    // A clock set back does not make the pause longer than it was.
    if (store.locked_until > now && store.locked_until - now <= 3600) return Try::locked;
    if (right()) { store.wrong_pins = 0; store.locked_until = 0; return Try::right; }
    ++store.wrong_pins;
    if (store.wrong_pins >= 5) store.locked_until = now + std::min<int64_t>(3600, 30LL << std::min(store.wrong_pins - 5, 7));
    return Try::wrong;
}
}
Try tryPin(Store& store, const Pin& pin, std::string_view digits, int64_t now) {
    return counted(store, now, [&] { return checkPin(pin, digits); });
}
Try tryAdministrator(Store& store, std::string_view digits, int64_t now) {
    return counted(store, now, [&] {
        for (auto& one : store.people) {
            if (!one.administrator() || !one.pin.set() || !checkPin(one.pin, digits)) continue;
            one.pin.length = static_cast<int>(digits.size());
            return true;
        }
        return false;
    });
}
std::vector<std::string> pinsMissing(const Store& store) {
    std::vector<std::string> out;
    if (std::none_of(store.people.begin(), store.people.end(), [](const Profile& one) { return one.kind == Kind::child; })) return out;
    for (const auto& one : store.people) if (one.administrator() && !one.pin.set()) out.push_back(one.id);
    return out;
}

Answer allows(const Profile& profile, Action action) {
    if (profile.administrator()) return Answer::yes;
    if (profile.kind != Kind::child) return action == Action::manage_profiles || action == Action::computer_settings ? Answer::ask_pin : Answer::yes;
    const auto& rules = profile.rules;
    switch (action) {
    case Action::play: case Action::see_details: case Action::favourite: case Action::volume: case Action::appearance: case Action::controllers: case Action::avatar: return Answer::yes;
    case Action::friends: return rules.friends ? Answer::yes : Answer::no;
    case Action::chat: return rules.friends && rules.chat ? Answer::yes : Answer::no; // A chat needs its list.
    case Action::screenshots: return rules.screenshots ? Answer::yes : Answer::no;
    case Action::phone: return rules.phone ? Answer::yes : Answer::no;
    case Action::install: return rules.install ? Answer::yes : Answer::no;
    case Action::leave: return rules.pin_to_leave ? Answer::ask_pin : Answer::yes;
    case Action::settings: case Action::game_properties: case Action::scripts: case Action::mods: case Action::uninstall: case Action::stores: case Action::plugins:
    case Action::add_game: case Action::edit_collections: case Action::browse_files: case Action::browse_web: case Action::companion: case Action::private_games:
    case Action::computer_settings: case Action::manage_profiles: return Answer::no;
    }
    return Answer::no;
}

bool sees(const Profile& profile, const GameFacts& game) {
    if (profile.kind != Kind::child) return true;
    if (game.hidden || game.private_game || game.adult || !game.collections) return false;
    return std::any_of(game.collections->begin(), game.collections->end(), [&](const std::string& id) {
        return std::find(profile.rules.collections.begin(), profile.rules.collections.end(), id) != profile.rules.collections.end();
    });
}

TimeLeft timeLeft(const Profile& profile, const Today& today, Clock clock) {
    if (profile.kind != Kind::child) return {};
    const auto& rules = profile.rules.time;
    TimeLeft left;
    const auto until = [&](int minutes) { left.minutes = left.limited ? std::min(left.minutes, minutes) : minutes; left.limited = true; };
    const bool weekend = clock.weekday == 0 || clock.weekday == 6;
    if (const int day = weekend ? rules.weekend_minutes : rules.weekday_minutes)
        until(std::max(0, day + today.extra_minutes - static_cast<int>(today.played_seconds / 60)));
    if (rules.from != rules.to) {
        const bool inside = rules.from < rules.to ? clock.minute >= rules.from && clock.minute < rules.to : clock.minute >= rules.from || clock.minute < rules.to;
        // Outside the hours only what the owner has just given counts.
        until(inside ? (rules.to - clock.minute + 1440) % 1440 + today.extra_minutes : today.extra_minutes);
    }
    return left;
}
}
