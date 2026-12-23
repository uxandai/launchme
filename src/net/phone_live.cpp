#include "phone_live.hpp"
#include "../platform/system.hpp"

#include <array>

namespace phone_live {
namespace {
constexpr Page known[] = {
    {L"satisfactory", L"Satisfactory LiveMap", L"github.com/TheTrollGod/Satisfactory-LiveMap", 8086, "/"},
    {L"runescape dragonwilds", L"RSDragonwilds LiveMap", L"github.com/weisuoyuzai/RSDragonwilds-LiveMap", 8765, "/"},
};
constexpr size_t most = 64;

std::string token() {
    std::array<uint8_t, 24> bytes{};
    if (!system_info::randomBytes(bytes.data(), bytes.size())) return {};
    static constexpr char digits[] = "0123456789abcdef";
    std::string out;
    for (const auto byte : bytes) { out += digits[byte >> 4]; out += digits[byte & 15]; }
    return out;
}
template <typename Map>
void tidy(Map& map, int64_t now) {
    std::erase_if(map, [now](const auto& entry) { return entry.second.until < now; });
    while (map.size() >= most) map.erase(map.begin());
}
}

std::span<const Page> pages() { return known; }

std::vector<const Page*> pagesOf(std::wstring_view folded_title) {
    std::vector<const Page*> out;
    for (const auto& page : known) if (folded_title == page.game) out.push_back(&page);
    return out;
}

std::string Sessions::ticket(uint16_t port, std::string path, int64_t now) {
    auto name = token();
    if (name.empty() || !portAllowed(port)) return {};
    tidy(tickets_, now);
    if (!path.starts_with('/') || path.starts_with("//")) path = "/"; // Only a place on the same page.
    tickets_[name] = {port, std::move(path), now + ticket_seconds};
    return name;
}

std::optional<Sessions::Opened> Sessions::open(std::string_view ticket, int64_t now) {
    const auto found = tickets_.find(ticket);
    if (found == tickets_.end()) return std::nullopt;
    const auto entry = found->second;
    tickets_.erase(found);
    auto session = token();
    if (entry.until < now || session.empty()) return std::nullopt;
    tidy(sessions_, now);
    sessions_[session] = {entry.port, {}, now + session_seconds};
    return Opened{std::move(session), entry.path};
}

std::optional<uint16_t> Sessions::port(std::string_view session, int64_t now) const {
    const auto found = sessions_.find(session);
    return found == sessions_.end() || found->second.until < now ? std::nullopt : std::optional{found->second.port};
}

std::string cookieOf(std::string_view header, std::string_view name) {
    while (!header.empty()) {
        const auto end = header.find(';');
        auto pair = header.substr(0, end);
        while (pair.starts_with(' ')) pair.remove_prefix(1);
        if (pair.size() > name.size() && pair.starts_with(name) && pair[name.size()] == '=') return std::string(pair.substr(name.size() + 1));
        if (end == header.npos) break;
        header.remove_prefix(end + 1);
    }
    return {};
}
}
