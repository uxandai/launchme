#pragma once
// Cryptographic primitives for direct LAN profile transfer (src/net/lan_transfer.hpp):
// ephemeral P-256 ECDH, HMAC-SHA256, HKDF-SHA256 (RFC 5869), constant-time comparison,
// CSPRNG 6-digit PIN generation and AES-256-GCM chunk nonces.
// Windows CNG (bcrypt.lib) and OpenSSL 3.x (libcrypto) produce identical bytes.
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lan_transfer::crypto {
inline constexpr size_t pubkey_size = 64;   // Uncompressed P-256 (X || Y), 32B big-endian each.
inline constexpr size_t shared_size = 32;   // Big-endian P-256 ECDH X coordinate.
inline constexpr size_t nonce_size = 16;    // Handshake random nonce.
inline constexpr size_t mac_size = 32;      // HMAC-SHA256 output.
inline constexpr size_t key_size = 32;      // AES-256 / auth key.
inline constexpr size_t gcm_nonce_size = 12;

void wipe(void* data, size_t size);
inline void wipe(std::string& s) { if (!s.empty()) wipe(s.data(), s.size()); s.clear(); }

struct KeyPair {
    struct Impl;
    std::unique_ptr<Impl> impl;
    std::array<uint8_t, pubkey_size> pub{};

    KeyPair();
    ~KeyPair();
    KeyPair(KeyPair&&) noexcept;
    KeyPair& operator=(KeyPair&&) noexcept;
};

// Ephemeral P-256 key pair for one handshake.
std::optional<KeyPair> generateKeyPair();
// Fixed P-256 key pair from raw big-endian (d, X, Y), for RFC/NIST cross-platform test vectors.
std::optional<KeyPair> keyPairFromRaw(const std::array<uint8_t, 32>& priv_d, const std::array<uint8_t, pubkey_size>& pub_xy);
// Big-endian 32-byte ECDH shared secret with a peer's uncompressed (X || Y) public key.
std::optional<std::array<uint8_t, shared_size>> sharedSecret(const KeyPair& own, std::span<const uint8_t, pubkey_size> peer_pub);

std::optional<std::array<uint8_t, mac_size>> hmacSha256(std::span<const uint8_t> key, std::span<const uint8_t> data);
std::optional<std::vector<uint8_t>> hkdfSha256(std::span<const uint8_t> ikm, std::span<const uint8_t> salt,
                                               std::string_view info, size_t length);

bool constantTimeEqual(std::span<const uint8_t> a, std::span<const uint8_t> b);
// 6 decimal digits ("000000".."999999") using OS CSPRNG without modulo bias.
std::optional<std::string> randomPin();
bool randomBytes(std::span<uint8_t> out);

struct SessionKeys {
    std::array<uint8_t, key_size> enc_key{};
    std::array<uint8_t, key_size> auth_key{};
    std::string zip_secret; // 64 hex chars (256 bits) derived from the handshake for profile_transfer sealing.

    ~SessionKeys() {
        wipe(enc_key.data(), enc_key.size());
        wipe(auth_key.data(), auth_key.size());
        wipe(zip_secret);
    }
};

std::optional<SessionKeys> deriveSessionKeys(std::span<const uint8_t, shared_size> shared,
                                             std::span<const uint8_t, nonce_size> client_nonce,
                                             std::span<const uint8_t, nonce_size> server_nonce,
                                             std::string_view pin);

std::optional<std::array<uint8_t, mac_size>> handshakeMac(std::span<const uint8_t, key_size> auth_key,
                                                          std::string_view label,
                                                          std::span<const uint8_t, pubkey_size> client_pub,
                                                          std::span<const uint8_t, pubkey_size> server_pub,
                                                          std::span<const uint8_t, nonce_size> client_nonce,
                                                          std::span<const uint8_t, nonce_size> server_nonce);

// Unique 12-byte GCM nonce from direction (1 = client->server, 2 = server->client) and monotonic counter.
std::array<uint8_t, gcm_nonce_size> chunkNonce(uint8_t direction, uint64_t counter);
} // namespace lan_transfer::crypto
