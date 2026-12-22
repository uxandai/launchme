#include "ubisoft_vdat.hpp"
#include "protobuf_fields.hpp"
#include "../platform/file_io.hpp"
#include "../platform/password_crypto.hpp"
#include "../platform/text_encoding.hpp"
#ifdef _WIN32
#include "../platform/protected_file.hpp"
#pragma comment(lib, "crypt32.lib")
#else
#include <openssl/evp.h>
#include <array>
#include <cstring>
#endif
#include <algorithm>

namespace ubisoft_vdat {
namespace {
constexpr size_t key_size = 32, key_id_size = 32, max_key_file = 64 * 1024;

const protobuf::Field* field(const std::vector<protobuf::Field>& fields, unsigned id, unsigned wire) {
    const auto found = std::find_if(fields.begin(), fields.end(), [&](const auto& item) { return item.id == id && item.wire == wire; });
    return found == fields.end() ? nullptr : &*found;
}

#ifndef _WIN32
constexpr size_t sha1_size = 20, block_size = 8;
using Sha1 = std::array<uint8_t, sha1_size>;
std::optional<Sha1> sha1(std::string_view bytes) {
    Sha1 out{};
    unsigned size = 0;
    if (EVP_Digest(bytes.data(), bytes.size(), out.data(), &size, EVP_sha1(), nullptr) != 1 || size != out.size()) return std::nullopt;
    return out;
}
// Wine's 3DES key: SHA-1 of the user's name with its NUL, a constant and the salt, stretched as CryptDeriveKey does.
std::optional<std::array<uint8_t, 24>> wineKey(const std::string& user, std::string_view salt) {
    std::string seed = user;
    seed += '\0';
    seed += "I'm hunting wabbits";
    seed += salt;
    const auto base = sha1(seed);
    if (!base) return std::nullopt;
    const auto half = [&](char with) {
        std::string block(64, with);
        for (size_t i = 0; i < base->size(); ++i) block[i] = static_cast<char>(block[i] ^ static_cast<char>((*base)[i]));
        return sha1(block);
    };
    const auto first = half('\x36'), second = half('\x5c');
    if (!first || !second) return std::nullopt;
    std::array<uint8_t, 24> key{};
    std::copy(first->begin(), first->end(), key.begin());
    std::copy_n(second->begin(), key.size() - first->size(), key.begin() + first->size());
    return key;
}
std::optional<std::string> tripleDes(const std::array<uint8_t, 24>& key, std::string_view cipher) {
    std::string plain(cipher.size() + block_size, '\0');
    const std::array<uint8_t, block_size> iv{};
    auto* context = EVP_CIPHER_CTX_new();
    int length = 0, rest = 0;
    auto* out = reinterpret_cast<uint8_t*>(plain.data());
    const bool ok = context && EVP_DecryptInit_ex(context, EVP_des_ede3_cbc(), nullptr, key.data(), iv.data()) == 1 &&
        EVP_DecryptUpdate(context, out, &length, reinterpret_cast<const uint8_t*>(cipher.data()), static_cast<int>(cipher.size())) == 1 &&
        EVP_DecryptFinal_ex(context, out + length, &rest) == 1; // Fails on wrong padding: another user's key.
    EVP_CIPHER_CTX_free(context);
    if (!ok) return std::nullopt;
    plain.resize(static_cast<size_t>(length + rest));
    return plain;
}
struct Reader {
    std::string_view rest;
    bool ok = true;
    std::string_view take(size_t size) {
        if (!ok || size > rest.size()) { ok = false; return {}; }
        const auto part = rest.substr(0, size);
        rest.remove_prefix(size);
        return part;
    }
    uint32_t dword() {
        const auto part = take(4);
        uint32_t value = 0;
        for (size_t i = 0; i < part.size(); ++i) value |= static_cast<uint32_t>(static_cast<uint8_t>(part[i])) << (8 * i);
        return value;
    }
    std::string_view sized() { return take(dword()); }
};
#endif

std::optional<std::string> unseal(const std::filesystem::path& file) {
#ifdef _WIN32
    return protected_file::read(file, max_key_file); // DPAPI, as this Windows user.
#else
    return wineUnprotect(file_io::readText(file, max_key_file), wineUsers(file));
#endif
}
}

std::optional<Envelope> parse(std::string_view bytes) {
    const auto top = protobuf::decode(bytes);
    const auto* outer = top ? field(*top, 1, 2) : nullptr;
    const auto envelope = outer ? protobuf::decode(outer->bytes) : std::nullopt;
    const auto* head = envelope ? field(*envelope, 1, 2) : nullptr;
    const auto* cipher = envelope ? field(*envelope, 2, 2) : nullptr;
    const auto header = head ? protobuf::decode(head->bytes) : std::nullopt;
    const auto* version = header ? field(*header, 1, 0) : nullptr;
    const auto* sealed = header ? field(*header, 2, 2) : nullptr;
    const auto key = sealed ? protobuf::decode(sealed->bytes) : std::nullopt;
    if (!cipher || !version || version->number != 1 || !key) return std::nullopt;
    const auto* algorithm = field(*key, 1, 0);
    const auto* id = field(*key, 2, 2);
    const auto* nonce = field(*key, 3, 2);
    const auto* tag = field(*key, 4, 2);
    if (!algorithm || algorithm->number != 1 || !id || !nonce || !tag) return std::nullopt; // 1: AES-256-GCM.
    // The ID becomes a file name: letters and digits only.
    if (id->bytes.size() != key_id_size || !std::all_of(id->bytes.begin(), id->bytes.end(), [](char ch) {
            return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z'); })) return std::nullopt;
    if (nonce->bytes.size() != password_crypto::nonce_size || tag->bytes.size() != password_crypto::tag_size) return std::nullopt;
    return Envelope{std::string(id->bytes), nonce->bytes, tag->bytes, cipher->bytes};
}

std::optional<std::string> decrypt(const Envelope& envelope, std::string_view key) {
    if (key.size() != key_size) return std::nullopt;
    std::string sealed(envelope.cipher);
    sealed += envelope.tag;
    return password_crypto::aesGcmDecrypt(reinterpret_cast<const uint8_t*>(key.data()), reinterpret_cast<const uint8_t*>(envelope.nonce.data()), sealed);
}

std::optional<std::string> read(const std::filesystem::path& file, const std::vector<std::filesystem::path>& stores, size_t limit) {
    const auto bytes = file_io::readText(file, limit);
    const auto envelope = parse(bytes);
    if (!envelope) return std::nullopt;
    for (const auto& store : stores) {
        const auto key_file = store / (envelope->key_id + ".bin");
        std::error_code ec;
        if (!std::filesystem::is_regular_file(key_file, ec)) continue;
        if (const auto key = unseal(key_file))
            if (auto plain = decrypt(*envelope, *key)) return plain;
    }
    return std::nullopt;
}

#ifndef _WIN32
std::optional<std::string> wineUnprotect(std::string_view blob, const std::vector<std::string>& users) {
    constexpr std::string_view magic("Wine Crypt32 ok\0", 16);
    Reader in{blob};
    const auto count = in.dword();
    const auto info = in.take(16);
    const auto count_again = in.dword();
    in.take(16);
    const auto null = in.dword();
    in.sized(); // The description.
    const auto cipher_algorithm = in.dword(), cipher_bits = in.dword();
    in.sized(); // Wine's mark again.
    const auto null_again = in.dword(), hash_algorithm = in.dword();
    in.dword(); // The hash's length.
    const auto salt = in.sized(), cipher = in.sized(), fingerprint = in.sized();
    // 3DES (168 bits, stored in 192) and SHA-1: all Wine writes.
    if (!in.ok || count != 1 || count_again != 1 || null || null_again || info != magic || cipher_algorithm != 0x6603 ||
        (cipher_bits != 168 && cipher_bits != 192) || hash_algorithm != 0x8004 || cipher.empty() || cipher.size() % block_size) return std::nullopt;
    for (const auto& user : users) {
        const auto key = wineKey(user, salt);
        auto plain = key ? tripleDes(*key, cipher) : std::nullopt;
        const auto print = plain ? sha1(*plain) : std::nullopt;
        if (print && fingerprint == std::string_view(reinterpret_cast<const char*>(print->data()), print->size())) return plain;
    }
    return std::nullopt;
}

std::vector<std::string> wineUsers(const std::filesystem::path& path) {
    std::vector<std::string> users;
    const auto add = [&](std::string name) { if (!name.empty() && std::find(users.begin(), users.end(), name) == users.end()) users.push_back(std::move(name)); };
    auto drive = path;
    while (drive.has_relative_path() && drive.filename() != "drive_c") drive = drive.parent_path();
    std::error_code ec;
    size_t count = 0;
    if (drive.filename() == "drive_c")
        for (std::filesystem::directory_iterator it(drive / "users", ec), end; !ec && it != end && count++ < 64; it.increment(ec)) {
            const auto name = it->path().filename().string();
            add(name);
            // GetUserNameA answers in an ANSI code page: Latin-1 where the name fits it.
            std::string latin;
            bool fits = true;
            for (const wchar_t ch : text_encoding::wide(name)) { fits = fits && static_cast<uint32_t>(ch) < 256; latin += static_cast<char>(ch); }
            if (fits) add(std::move(latin));
        }
    add("steamuser");
    return users;
}
#endif
}
