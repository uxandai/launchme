#include "phone_access.hpp"
#include "json.hpp"
#include "../platform/ascii_text.hpp"
#include "../platform/hashing.hpp"
#include "../platform/system.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <array>

namespace phone_access {
namespace {
constexpr size_t max_name = 40;

std::string random(size_t length) { // 32 letters: every byte gives one without a bias.
    static constexpr char letters[] = "abcdefghijklmnopqrstuvwxyz234567";
    std::vector<uint8_t> bytes(length);
    if (!system_info::randomBytes(bytes.data(), bytes.size())) return {};
    std::string text;
    for (const auto byte : bytes) text += letters[byte & 31];
    return text;
}
std::string hashOf(std::string_view key) { return hashing::bytesHex(hashing::Algorithm::sha256, {reinterpret_cast<const uint8_t*>(key.data()), key.size()}); }
// Takes as long for a near miss as for a far one.
bool same(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    unsigned char difference = 0;
    for (size_t i = 0; i < a.size(); ++i) difference |= static_cast<unsigned char>(a[i] ^ b[i]);
    return !difference;
}
std::wstring cleanName(std::wstring_view name) {
    std::wstring result;
    for (const wchar_t c : name) if (c >= L' ' && c != 0x7f && result.size() < max_name) result += c;
    while (!result.empty() && result.back() == L' ') result.pop_back();
    while (!result.empty() && result.front() == L' ') result.erase(result.begin());
    return result.empty() ? std::wstring(L"Telefon") : result;
}
bool word(std::string_view text, size_t least, size_t most) {
    return text.size() >= least && text.size() <= most && std::all_of(text.begin(), text.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); });
}
}

std::string Access::open(int64_t now) {
    if (now < locked_until_) return {};
    close();
    uint32_t number = 0;
    do if (!system_info::randomBytes(&number, sizeof(number))) return {}; while (number >= 4294000000u); // Every PIN as likely as another.
    auto text = std::to_string(number % 1000000);
    pin_ = std::string(6 - text.size(), '0') + text;
    pin_until_ = now + pin_seconds;
    return pin_;
}
void Access::close() { pin_.clear(); pin_until_ = 0; tries_ = 0; }
bool Access::opened(int64_t now) const { return !pin_.empty() && now < pin_until_; }

Join Access::join(std::string_view pin, std::wstring_view name, int64_t now, std::string& key) {
    if (now < locked_until_) return Join::locked;
    if (!opened(now)) { close(); return Join::closed; }
    if (!same(pin, pin_)) {
        if (++tries_ < pin_tries) return Join::wrong;
        close();
        if (++spent_ >= locks_after) { spent_ = 0; locked_until_ = now + lock_seconds; return Join::locked; }
        return Join::closed;
    }
    if (phones_.size() >= max_phones) return Join::full;
    Phone phone{random(12), {}, cleanName(name), now, now};
    key = random(40); // 200 bits.
    if (phone.id.empty() || key.empty()) { key.clear(); return Join::failed; }
    phone.hash = hashOf(key);
    phones_.push_back(std::move(phone));
    close(); // Once.
    spent_ = 0;
    changed_ = true;
    return Join::joined;
}

const Phone* Access::check(std::string_view key, int64_t now) {
    if (!word(key, 40, 40)) return nullptr;
    const auto hash = hashOf(key);
    for (auto& phone : phones_) if (same(phone.hash, hash)) {
        if (now - phone.seen >= 3600) { phone.seen = now; changed_ = true; }
        return &phone;
    }
    return nullptr;
}

bool Access::remove(std::string_view id) {
    std::erase_if(tickets_, [&](const auto& entry) { return entry.second.phone == id; });
    const bool gone = std::erase_if(phones_, [&](const auto& phone) { return phone.id == id; }) > 0;
    changed_ = changed_ || gone;
    return gone;
}
bool Access::rename(std::string_view id, std::wstring_view name) {
    for (auto& phone : phones_) if (phone.id == id) { phone.name = cleanName(name); changed_ = true; return true; }
    return false;
}

std::string Access::ticket(const Phone& phone, int64_t now) {
    std::erase_if(tickets_, [&](const auto& entry) { return entry.second.until <= now; });
    // The one it has serves while half of its time is left: the browser keeps its pictures.
    for (const auto& [text, one] : tickets_) if (one.phone == phone.id && one.until - now > ticket_seconds / 2) return text;
    auto text = random(24);
    if (!text.empty()) tickets_[text] = {phone.id, now + ticket_seconds};
    return text;
}
bool Access::ticketValid(std::string_view ticket, int64_t now) {
    const auto found = tickets_.find(ticket);
    return found != tickets_.end() && now < found->second.until;
}

std::string Access::format() const {
    auto list = json::array();
    for (const auto& phone : phones_) {
        auto one = json::object();
        one.properties["id"] = json::string(phone.id); one.properties["hash"] = json::string(phone.hash);
        one.properties["name"] = json::string(text_encoding::utf8Lenient(phone.name));
        one.properties["joined"] = json::number(static_cast<double>(phone.joined)); one.properties["seen"] = json::number(static_cast<double>(phone.seen));
        list.elements.push_back(std::move(one));
    }
    auto root = json::object();
    root.properties["phones"] = std::move(list);
    return json::serialize(root);
}

void Access::parse(std::string_view text) {
    phones_.clear(); tickets_.clear(); changed_ = false;
    const auto root = json::parse(text, 256 * 1024);
    const auto* list = root ? root->get("phones") : nullptr;
    if (!list) return;
    for (const auto& one : list->elements) {
        const auto field = [&](const char* name) { const auto* value = one.get(name); return value ? value->stringOr() : std::string{}; };
        const auto time = [&](const char* name) { const auto* value = one.get(name); return value && value->numeric > 0 && value->numeric < 1e12 ? static_cast<int64_t>(value->numeric) : int64_t{0}; };
        Phone phone{field("id"), field("hash"), cleanName(text_encoding::wideLenient(field("name"))), time("joined"), time("seen")};
        if (!word(phone.id, 12, 12) || !word(phone.hash, 64, 64) || phones_.size() >= max_phones) continue;
        if (std::none_of(phones_.begin(), phones_.end(), [&](const auto& other) { return other.id == phone.id; })) phones_.push_back(std::move(phone));
    }
}

std::wstring deviceName(std::string_view agent) {
    for (const auto& [mark, name] : {std::pair{"iPhone", L"iPhone"}, std::pair{"iPad", L"iPad"}, std::pair{"Android", L"Android"}, std::pair{"Macintosh", L"Mac"},
                                     std::pair{"Windows", L"Windows"}, std::pair{"Linux", L"Linux"}})
        if (agent.find(mark) != agent.npos) return name;
    return L"Telefon";
}

bool hostAllowed(std::string_view host, uint16_t port, const std::vector<std::string>& names) {
    if (const auto colon = host.rfind(':'); colon != host.npos) {
        if (host.substr(colon + 1) != std::to_string(port)) return false;
        host = host.substr(0, colon);
    } else if (port != 80 && port != 443 && !host.ends_with(".ts.net")) return false; // Tailscale's proxy stands on 443.
    const auto wanted = ascii_text::lower(host);
    return std::any_of(names.begin(), names.end(), [&](const auto& name) { return ascii_text::lower(name) == wanted; });
}

bool originAllowed(std::string_view origin, std::string_view host, bool changes_something) {
    if (origin.empty()) return !changes_something;
    const auto at = origin.find("://");
    if (at == origin.npos || (origin.substr(0, at) != "http" && origin.substr(0, at) != "https")) return false;
    return !host.empty() && ascii_text::lower(origin.substr(at + 3)) == ascii_text::lower(host);
}
}
