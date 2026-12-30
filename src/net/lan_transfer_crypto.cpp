#include "lan_transfer_crypto.hpp"
#include "../platform/system.hpp"

#include <algorithm>
#include <cstring>

#ifdef _WIN32
#include <Windows.h>
#include <bcrypt.h>
#pragma comment(lib, "bcrypt.lib")
#else
#include <openssl/bn.h>
#include <openssl/core_names.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/param_build.h>
#include <openssl/params.h>
#endif

namespace lan_transfer::crypto {
void wipe(void* data, size_t size) {
    if (!data || !size) return;
    volatile auto* bytes = static_cast<volatile uint8_t*>(data);
    while (size--) *bytes++ = 0;
}

bool randomBytes(std::span<uint8_t> out) {
    return out.empty() || system_info::randomBytes(out.data(), out.size());
}

bool constantTimeEqual(std::span<const uint8_t> a, std::span<const uint8_t> b) {
    if (a.size() != b.size()) return false;
    uint8_t diff = 0;
    for (size_t i = 0; i < a.size(); ++i) diff |= static_cast<uint8_t>(a[i] ^ b[i]);
    return diff == 0;
}

std::optional<std::string> randomPin() {
    // Rejection sampling from 32-bit CSPRNG into [0, 1'000'000) to avoid modulo bias.
    constexpr uint32_t range = 1000000u;
    constexpr uint32_t limit = (0xFFFFFFFFu / range) * range;
    for (int tries = 0; tries < 64; ++tries) {
        uint32_t value = 0;
        if (!system_info::randomBytes(reinterpret_cast<uint8_t*>(&value), sizeof(value))) return std::nullopt;
        if (value < limit) {
            const uint32_t code = value % range;
            char text[8]{};
            for (int i = 5; i >= 0; --i) {
                static constexpr uint32_t pow10[6] = {100000u, 10000u, 1000u, 100u, 10u, 1u};
                text[i] = static_cast<char>('0' + ((code / pow10[i]) % 10u));
            }
            return std::string(text, 6);
        }
    }
    return std::nullopt;
}

#ifdef _WIN32
struct KeyPair::Impl {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_KEY_HANDLE key = nullptr;
    ~Impl() {
        if (key) BCryptDestroyKey(key);
        if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    }
};

KeyPair::KeyPair() = default;
KeyPair::~KeyPair() = default;
KeyPair::KeyPair(KeyPair&&) noexcept = default;
KeyPair& KeyPair::operator=(KeyPair&&) noexcept = default;

std::optional<KeyPair> generateKeyPair() {
    KeyPair kp;
    kp.impl = std::make_unique<KeyPair::Impl>();
    if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&kp.impl->alg, BCRYPT_ECDH_P256_ALGORITHM, nullptr, 0))) return std::nullopt;
    if (!BCRYPT_SUCCESS(BCryptGenerateKeyPair(kp.impl->alg, &kp.impl->key, 256, 0))) return std::nullopt;
    if (!BCRYPT_SUCCESS(BCryptFinalizeKeyPair(kp.impl->key, 0))) return std::nullopt;
    ULONG needed = 0;
    if (!BCRYPT_SUCCESS(BCryptExportKey(kp.impl->key, nullptr, BCRYPT_ECCPUBLIC_BLOB, nullptr, 0, &needed, 0))) return std::nullopt;
    if (needed != sizeof(BCRYPT_ECCKEY_BLOB) + pubkey_size) return std::nullopt;
    std::vector<uint8_t> blob(needed);
    if (!BCRYPT_SUCCESS(BCryptExportKey(kp.impl->key, nullptr, BCRYPT_ECCPUBLIC_BLOB, blob.data(), needed, &needed, 0))) return std::nullopt;
    std::memcpy(kp.pub.data(), blob.data() + sizeof(BCRYPT_ECCKEY_BLOB), pubkey_size);
    return kp;
}

std::optional<KeyPair> keyPairFromRaw(const std::array<uint8_t, 32>& priv_d, const std::array<uint8_t, pubkey_size>& pub_xy) {
    KeyPair kp;
    kp.impl = std::make_unique<KeyPair::Impl>();
    if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&kp.impl->alg, BCRYPT_ECDH_P256_ALGORITHM, nullptr, 0))) return std::nullopt;
    std::vector<uint8_t> blob(sizeof(BCRYPT_ECCKEY_BLOB) + pubkey_size + 32);
    BCRYPT_ECCKEY_BLOB header{BCRYPT_ECDH_PRIVATE_P256_MAGIC, 32};
    std::memcpy(blob.data(), &header, sizeof(header));
    std::memcpy(blob.data() + sizeof(header), pub_xy.data(), pubkey_size);
    std::memcpy(blob.data() + sizeof(header) + pubkey_size, priv_d.data(), 32);
    const NTSTATUS status = BCryptImportKeyPair(kp.impl->alg, nullptr, BCRYPT_ECCPRIVATE_BLOB, &kp.impl->key,
                                                blob.data(), static_cast<ULONG>(blob.size()), 0);
    wipe(blob.data(), blob.size());
    if (!BCRYPT_SUCCESS(status)) return std::nullopt;
    kp.pub = pub_xy;
    return kp;
}

std::optional<std::array<uint8_t, shared_size>> sharedSecret(const KeyPair& own, std::span<const uint8_t, pubkey_size> peer_pub) {
    if (!own.impl || !own.impl->alg || !own.impl->key) return std::nullopt;
    std::array<uint8_t, sizeof(BCRYPT_ECCKEY_BLOB) + pubkey_size> blob{};
    BCRYPT_ECCKEY_BLOB header{BCRYPT_ECDH_PUBLIC_P256_MAGIC, 32};
    std::memcpy(blob.data(), &header, sizeof(header));
    std::memcpy(blob.data() + sizeof(header), peer_pub.data(), pubkey_size);
    BCRYPT_KEY_HANDLE peer = nullptr;
    if (!BCRYPT_SUCCESS(BCryptImportKeyPair(own.impl->alg, nullptr, BCRYPT_ECCPUBLIC_BLOB, &peer,
                                            blob.data(), static_cast<ULONG>(blob.size()), 0))) return std::nullopt;
    BCRYPT_SECRET_HANDLE secret = nullptr;
    const NTSTATUS agreed = BCryptSecretAgreement(own.impl->key, peer, &secret, 0);
    BCryptDestroyKey(peer);
    if (!BCRYPT_SUCCESS(agreed)) return std::nullopt;
    std::array<uint8_t, shared_size> out{};
    ULONG written = 0;
    const NTSTATUS derived = BCryptDeriveKey(secret, BCRYPT_KDF_RAW_SECRET, nullptr, out.data(), static_cast<ULONG>(out.size()), &written, 0);
    BCryptDestroySecret(secret);
    if (!BCRYPT_SUCCESS(derived) || written != shared_size) {
        wipe(out.data(), out.size());
        return std::nullopt;
    }
    // CNG's BCRYPT_KDF_RAW_SECRET returns the X coordinate in little-endian order; reverse to big-endian SEC1/OpenSSL order.
    std::reverse(out.begin(), out.end());
    return out;
}

std::optional<std::array<uint8_t, mac_size>> hmacSha256(std::span<const uint8_t> key, std::span<const uint8_t> data) {
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (!BCRYPT_SUCCESS(BCryptCreateHash(BCRYPT_HMAC_SHA256_ALG_HANDLE, &hash, nullptr, 0,
                                         const_cast<PUCHAR>(key.data()), static_cast<ULONG>(key.size()), 0))) return std::nullopt;
    std::array<uint8_t, mac_size> out{};
    const bool ok = (data.empty() || BCRYPT_SUCCESS(BCryptHashData(hash, const_cast<PUCHAR>(data.data()), static_cast<ULONG>(data.size()), 0))) &&
        BCRYPT_SUCCESS(BCryptFinishHash(hash, out.data(), static_cast<ULONG>(out.size()), 0));
    BCryptDestroyHash(hash);
    if (!ok) { wipe(out.data(), out.size()); return std::nullopt; }
    return out;
}
#else
struct KeyPair::Impl {
    EVP_PKEY* key = nullptr;
    ~Impl() { if (key) EVP_PKEY_free(key); }
};

KeyPair::KeyPair() = default;
KeyPair::~KeyPair() = default;
KeyPair::KeyPair(KeyPair&&) noexcept = default;
KeyPair& KeyPair::operator=(KeyPair&&) noexcept = default;

namespace {
EVP_PKEY* importPeerPublic(std::span<const uint8_t, pubkey_size> peer_pub) {
    std::array<uint8_t, 1 + pubkey_size> uncompressed{};
    uncompressed[0] = 0x04;
    std::memcpy(uncompressed.data() + 1, peer_pub.data(), pubkey_size);
    OSSL_PARAM params[3];
    params[0] = OSSL_PARAM_construct_utf8_string(OSSL_PKEY_PARAM_GROUP_NAME, const_cast<char*>("prime256v1"), 0);
    params[1] = OSSL_PARAM_construct_octet_string(OSSL_PKEY_PARAM_PUB_KEY, uncompressed.data(), uncompressed.size());
    params[2] = OSSL_PARAM_construct_end();
    EVP_PKEY_CTX* ctx = EVP_PKEY_CTX_new_from_name(nullptr, "EC", nullptr);
    if (!ctx) return nullptr;
    EVP_PKEY* peer = nullptr;
    if (EVP_PKEY_fromdata_init(ctx) != 1 || EVP_PKEY_fromdata(ctx, &peer, EVP_PKEY_PUBLIC_KEY, params) != 1) {
        if (peer) EVP_PKEY_free(peer);
        peer = nullptr;
    }
    EVP_PKEY_CTX_free(ctx);
    return peer;
}
} // namespace

std::optional<KeyPair> generateKeyPair() {
    KeyPair kp;
    kp.impl = std::make_unique<KeyPair::Impl>();
    kp.impl->key = EVP_PKEY_Q_keygen(nullptr, nullptr, "EC", "P-256");
    if (!kp.impl->key) return std::nullopt;
    std::array<uint8_t, 1 + pubkey_size> uncompressed{};
    size_t out_len = 0;
    if (EVP_PKEY_get_octet_string_param(kp.impl->key, OSSL_PKEY_PARAM_PUB_KEY, uncompressed.data(), uncompressed.size(), &out_len) != 1 ||
        out_len != uncompressed.size() || uncompressed[0] != 0x04) return std::nullopt;
    std::memcpy(kp.pub.data(), uncompressed.data() + 1, pubkey_size);
    return kp;
}

std::optional<KeyPair> keyPairFromRaw(const std::array<uint8_t, 32>& priv_d, const std::array<uint8_t, pubkey_size>& pub_xy) {
    BIGNUM* bn = BN_bin2bn(priv_d.data(), static_cast<int>(priv_d.size()), nullptr);
    if (!bn) return std::nullopt;
    std::array<uint8_t, 1 + pubkey_size> uncompressed{};
    uncompressed[0] = 0x04;
    std::memcpy(uncompressed.data() + 1, pub_xy.data(), pubkey_size);
    OSSL_PARAM_BLD* bld = OSSL_PARAM_BLD_new();
    OSSL_PARAM* params = nullptr;
    if (bld && OSSL_PARAM_BLD_push_utf8_string(bld, OSSL_PKEY_PARAM_GROUP_NAME, "prime256v1", 0) == 1 &&
        OSSL_PARAM_BLD_push_octet_string(bld, OSSL_PKEY_PARAM_PUB_KEY, uncompressed.data(), uncompressed.size()) == 1 &&
        OSSL_PARAM_BLD_push_BN(bld, OSSL_PKEY_PARAM_PRIV_KEY, bn) == 1) {
        params = OSSL_PARAM_BLD_to_param(bld);
    }
    if (bld) OSSL_PARAM_BLD_free(bld);
    BN_clear_free(bn);
    if (!params) return std::nullopt;

    EVP_PKEY_CTX* ctx = EVP_PKEY_CTX_new_from_name(nullptr, "EC", nullptr);
    KeyPair kp;
    kp.impl = std::make_unique<KeyPair::Impl>();
    const bool ok = ctx && EVP_PKEY_fromdata_init(ctx) == 1 && EVP_PKEY_fromdata(ctx, &kp.impl->key, EVP_PKEY_KEYPAIR, params) == 1;
    if (ctx) EVP_PKEY_CTX_free(ctx);
    OSSL_PARAM_free(params);
    if (!ok || !kp.impl->key) return std::nullopt;
    kp.pub = pub_xy;
    return kp;
}

std::optional<std::array<uint8_t, shared_size>> sharedSecret(const KeyPair& own, std::span<const uint8_t, pubkey_size> peer_pub) {
    if (!own.impl || !own.impl->key) return std::nullopt;
    EVP_PKEY* peer = importPeerPublic(peer_pub);
    if (!peer) return std::nullopt;
    EVP_PKEY_CTX* ctx = EVP_PKEY_CTX_new(own.impl->key, nullptr);
    std::array<uint8_t, shared_size> out{};
    size_t out_len = out.size();
    const bool ok = ctx && EVP_PKEY_derive_init(ctx) == 1 && EVP_PKEY_derive_set_peer(ctx, peer) == 1 &&
        EVP_PKEY_derive(ctx, out.data(), &out_len) == 1 && out_len == shared_size;
    if (ctx) EVP_PKEY_CTX_free(ctx);
    EVP_PKEY_free(peer);
    if (!ok) { wipe(out.data(), out.size()); return std::nullopt; }
    return out;
}

std::optional<std::array<uint8_t, mac_size>> hmacSha256(std::span<const uint8_t> key, std::span<const uint8_t> data) {
    std::array<uint8_t, mac_size> out{};
    unsigned int out_len = 0;
    if (!HMAC(EVP_sha256(), key.data(), static_cast<int>(key.size()),
              data.data(), data.size(), out.data(), &out_len) || out_len != mac_size) {
        wipe(out.data(), out.size());
        return std::nullopt;
    }
    return out;
}
#endif

std::optional<std::vector<uint8_t>> hkdfSha256(std::span<const uint8_t> ikm, std::span<const uint8_t> salt,
                                               std::string_view info, size_t length) {
    if (!length || length > 255 * mac_size) return std::nullopt;
    static constexpr std::array<uint8_t, mac_size> zero_salt{};
    const auto effective_salt = salt.empty() ? std::span<const uint8_t>(zero_salt) : salt;
    auto prk = hmacSha256(effective_salt, ikm);
    if (!prk) return std::nullopt;
    std::vector<uint8_t> okm;
    okm.reserve(length);
    std::array<uint8_t, mac_size> prev{};
    bool has_prev = false;
    uint8_t counter = 1;
    std::vector<uint8_t> block;
    while (okm.size() < length) {
        block.clear();
        if (has_prev) block.insert(block.end(), prev.begin(), prev.end());
        block.insert(block.end(), reinterpret_cast<const uint8_t*>(info.data()),
                     reinterpret_cast<const uint8_t*>(info.data() + info.size()));
        block.push_back(counter++);
        auto step = hmacSha256(*prk, block);
        if (!step) {
            wipe(prk->data(), prk->size());
            wipe(okm.data(), okm.size());
            return std::nullopt;
        }
        prev = *step;
        has_prev = true;
        const size_t take = std::min(mac_size, length - okm.size());
        okm.insert(okm.end(), prev.begin(), prev.begin() + static_cast<ptrdiff_t>(take));
    }
    wipe(prk->data(), prk->size());
    wipe(prev.data(), prev.size());
    wipe(block.data(), block.size());
    return okm;
}

std::optional<SessionKeys> deriveSessionKeys(std::span<const uint8_t, shared_size> shared,
                                             std::span<const uint8_t, nonce_size> client_nonce,
                                             std::span<const uint8_t, nonce_size> server_nonce,
                                             std::string_view pin) {
    if (pin.size() != 6) return std::nullopt;
    std::array<uint8_t, nonce_size * 2> salt{};
    std::memcpy(salt.data(), client_nonce.data(), nonce_size);
    std::memcpy(salt.data() + nonce_size, server_nonce.data(), nonce_size);
    std::vector<uint8_t> ikm(shared.size() + pin.size());
    std::memcpy(ikm.data(), shared.data(), shared.size());
    std::memcpy(ikm.data() + shared.size(), pin.data(), pin.size());
    auto material = hkdfSha256(ikm, salt, "launchme-lan-transfer-v1", 96);
    wipe(ikm.data(), ikm.size());
    if (!material || material->size() != 96) return std::nullopt;

    SessionKeys keys;
    std::memcpy(keys.enc_key.data(), material->data(), key_size);
    std::memcpy(keys.auth_key.data(), material->data() + key_size, key_size);
    static constexpr char hex[] = "0123456789abcdef";
    keys.zip_secret.reserve(64);
    for (size_t i = 0; i < 32; ++i) {
        const uint8_t b = (*material)[64 + i];
        keys.zip_secret.push_back(hex[b >> 4]);
        keys.zip_secret.push_back(hex[b & 0x0F]);
    }
    wipe(material->data(), material->size());
    return keys;
}

std::optional<std::array<uint8_t, mac_size>> handshakeMac(std::span<const uint8_t, key_size> auth_key,
                                                          std::string_view label,
                                                          std::span<const uint8_t, pubkey_size> client_pub,
                                                          std::span<const uint8_t, pubkey_size> server_pub,
                                                          std::span<const uint8_t, nonce_size> client_nonce,
                                                          std::span<const uint8_t, nonce_size> server_nonce) {
    std::vector<uint8_t> transcript;
    transcript.reserve(label.size() + pubkey_size * 2 + nonce_size * 2);
    transcript.insert(transcript.end(), reinterpret_cast<const uint8_t*>(label.data()),
                      reinterpret_cast<const uint8_t*>(label.data() + label.size()));
    transcript.insert(transcript.end(), client_pub.begin(), client_pub.end());
    transcript.insert(transcript.end(), server_pub.begin(), server_pub.end());
    transcript.insert(transcript.end(), client_nonce.begin(), client_nonce.end());
    transcript.insert(transcript.end(), server_nonce.begin(), server_nonce.end());
    return hmacSha256(auth_key, transcript);
}

std::array<uint8_t, gcm_nonce_size> chunkNonce(uint8_t direction, uint64_t counter) {
    std::array<uint8_t, gcm_nonce_size> nonce{};
    nonce[3] = direction;
    for (int i = 0; i < 8; ++i) nonce[4 + i] = static_cast<uint8_t>((counter >> (8 * i)) & 0xFFu);
    return nonce;
}
} // namespace lan_transfer::crypto
