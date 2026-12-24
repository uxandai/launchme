#include "web_socket.hpp"

#include <array>
#include <bit>

namespace web_socket {
namespace {
std::array<uint8_t, 20> sha1(std::string data) { // Only the handshake asks for it; nothing is kept safe by it.
    std::array<uint32_t, 5> h{0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u};
    const uint64_t bits = static_cast<uint64_t>(data.size()) * 8;
    data += static_cast<char>(0x80);
    while (data.size() % 64 != 56) data += '\0';
    for (int shift = 56; shift >= 0; shift -= 8) data += static_cast<char>(bits >> shift);
    for (size_t block = 0; block < data.size(); block += 64) {
        std::array<uint32_t, 80> w{};
        for (size_t i = 0; i < 16; ++i)
            for (size_t j = 0; j < 4; ++j) w[i] = w[i] << 8 | static_cast<uint8_t>(data[block + i * 4 + j]);
        for (size_t i = 16; i < 80; ++i) w[i] = std::rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        auto [a, b, c, d, e] = h;
        for (size_t i = 0; i < 80; ++i) {
            const uint32_t f = i < 20 ? (b & c) | (~b & d) : i < 40 ? b ^ c ^ d : i < 60 ? (b & c) | (b & d) | (c & d) : b ^ c ^ d;
            const uint32_t k = i < 20 ? 0x5A827999u : i < 40 ? 0x6ED9EBA1u : i < 60 ? 0x8F1BBCDCu : 0xCA62C1D6u;
            const uint32_t next = std::rotl(a, 5) + f + e + k + w[i];
            e = d; d = c; c = std::rotl(b, 30); b = a; a = next;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    std::array<uint8_t, 20> out{};
    for (size_t i = 0; i < out.size(); ++i) out[i] = static_cast<uint8_t>(h[i / 4] >> (24 - 8 * (i % 4)));
    return out;
}
}

std::string acceptKey(std::string_view key) {
    if (key.size() != 24 || !key.ends_with("==")) return {}; // Sixteen bytes in Base64.
    const auto digest = sha1(std::string(key) + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11");
    static constexpr char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (size_t i = 0; i < digest.size(); i += 3) {
        const auto at = [&](size_t n) { return n < digest.size() ? static_cast<uint32_t>(digest[n]) : 0u; };
        const uint32_t three = at(i) << 16 | at(i + 1) << 8 | at(i + 2);
        out += digits[three >> 18]; out += digits[three >> 12 & 63]; out += digits[three >> 6 & 63];
        out += i + 2 < digest.size() ? digits[three & 63] : '='; // Twenty bytes: one sign to fill.
    }
    return out;
}

std::string frame(Kind kind, std::string_view payload) {
    std::string out;
    out.reserve(payload.size() + 10);
    out += static_cast<char>(0x80 | static_cast<uint8_t>(kind));
    if (payload.size() < 126) out += static_cast<char>(payload.size());
    else {
        const bool wide = payload.size() > 0xFFFF;
        out += static_cast<char>(wide ? 127 : 126);
        for (int shift = wide ? 56 : 8; shift >= 0; shift -= 8) out += static_cast<char>(static_cast<uint64_t>(payload.size()) >> shift);
    }
    out += payload;
    return out;
}

std::optional<Reader::Message> Reader::next() {
    while (!broken_ && data_.size() >= 2) {
        const auto byte = [&](size_t at) { return static_cast<uint8_t>(data_[at]); };
        const bool last = byte(0) & 0x80, masked = byte(1) & 0x80;
        const uint8_t code = byte(0) & 15;
        uint64_t length = byte(1) & 127;
        size_t head = 2;
        if (length >= 126) {
            const size_t more = length == 126 ? 2 : 8;
            if (data_.size() < head + more) return std::nullopt;
            length = 0;
            for (size_t i = 0; i < more; ++i) length = length << 8 | byte(head + i);
            head += more;
        }
        const bool control = code >= 8;
        if ((byte(0) & 0x70) || !masked || length > most || joined_.size() + length > most || (control && (!last || length > 125))) { broken_ = true; break; }
        if (data_.size() < head + 4 + length) return std::nullopt;
        std::string payload = data_.substr(head + 4, static_cast<size_t>(length));
        for (size_t i = 0; i < payload.size(); ++i) payload[i] = static_cast<char>(payload[i] ^ data_[head + i % 4]);
        data_.erase(0, head + 4 + static_cast<size_t>(length));
        if (control) {
            if (code > 10) { broken_ = true; break; }
            return Message{static_cast<Kind>(code), std::move(payload)};
        }
        if ((code == 0) != (joining_ != 0) || code > 2) { broken_ = true; break; } // The rest of a message, or a new one.
        if (code) joining_ = code;
        joined_ += payload;
        if (!last) continue;
        Message out{static_cast<Kind>(joining_), std::move(joined_)};
        joined_.clear(); joining_ = 0;
        return out;
    }
    return std::nullopt;
}
}
