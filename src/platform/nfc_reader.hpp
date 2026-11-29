#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>

// PC/SC NFC tag reader (WinSCard on Windows, libpcsclite on Linux, loaded dynamically so systems
// without smart-card services stay clean). Watches connected readers on a background thread and
// reports reader changes, card taps (UID via PC/SC Get Data FF CA 00 00 00) and card removals.
namespace nfc {

struct Event {
    enum class Kind { reader_changed, card_present, card_removed } kind = Kind::reader_changed;
    std::string uid;     // Normalized uppercase hex with colons ("04:A2:3F:11:9B:5C:80").
    std::wstring reader; // Connected reader's name; empty when no reader is present.
    bool operator==(const Event&) const = default;
};

namespace detail {
inline constexpr size_t min_uid_bytes = 4, max_uid_bytes = 20;

inline int hexNibble(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}
} // namespace detail

inline std::string formatUid(std::span<const uint8_t> bytes) {
    if (bytes.size() < detail::min_uid_bytes || bytes.size() > detail::max_uid_bytes) return {};
    static constexpr char hex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(bytes.size() * 3 - 1);
    for (size_t i = 0; i < bytes.size(); ++i) {
        if (i) out += ':';
        out += hex[bytes[i] >> 4];
        out += hex[bytes[i] & 0x0F];
    }
    return out;
}

inline std::string normalizeUid(std::string_view raw) {
    std::string digits;
    digits.reserve(detail::max_uid_bytes * 2);
    for (const char ch : raw) {
        if (ch == ':' || ch == '-' || ch == ' ' || ch == '\t') continue;
        if (detail::hexNibble(ch) < 0) return {};
        digits += ch;
        if (digits.size() > detail::max_uid_bytes * 2) return {};
    }
    if ((digits.size() & 1u) != 0 || digits.size() < detail::min_uid_bytes * 2) return {};
    uint8_t bytes[detail::max_uid_bytes]{};
    const size_t count = digits.size() / 2;
    for (size_t i = 0; i < count; ++i)
        bytes[i] = static_cast<uint8_t>((detail::hexNibble(digits[i * 2]) << 4) | detail::hexNibble(digits[i * 2 + 1]));
    return formatUid({bytes, count});
}

inline bool validUid(std::string_view uid) {
    return !uid.empty() && normalizeUid(uid) == uid;
}

// Parses a PC/SC Get Data (FF CA 00 00 00) response: 4..20 UID bytes followed by SW1=0x90, SW2=0x00.
inline std::string parseGetUidResponse(std::span<const uint8_t> response) {
    if (response.size() < detail::min_uid_bytes + 2 || response.size() > detail::max_uid_bytes + 2) return {};
    const size_t n = response.size();
    if (response[n - 2] != 0x90 || response[n - 1] != 0x00) return {};
    return formatUid(response.subspan(0, n - 2));
}

class Reader {
public:
    using Callback = std::function<void(Event)>;
    Reader();
    ~Reader();
    Reader(const Reader&) = delete;
    Reader& operator=(const Reader&) = delete;
    bool start(Callback on_event);
    void stop();
    bool running() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace nfc
