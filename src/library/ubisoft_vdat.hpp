#pragma once
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Ubisoft Connect 175 (October 2026) keeps its cache in encrypted .vdat files: a protobuf envelope around
// AES-256-GCM ciphertext. The key lies in store/<key id>.bin beside the cache folder, sealed for the Windows
// user by CryptProtectData: DPAPI on Windows, Wine's own implementation in a prefix. Everything is read on this
// computer, for this user, and nothing is kept.
// The format is known from https://github.com/RafaelGoulartB/Heronite/pull/615 and
// https://github.com/BellezaEmporium/galaxy-integration-uplay/pull/3.
namespace ubisoft_vdat {
struct Envelope {
    std::string key_id;          // 32 letters and digits: the key's file name.
    std::string_view nonce, tag; // 12 and 16 bytes.
    std::string_view cipher;
};
// nullopt: not such a file, or one of a version or cipher Launchme does not know.
std::optional<Envelope> parse(std::string_view bytes);
std::optional<std::string> decrypt(const Envelope& envelope, std::string_view key);
// The file's contents, its key looked for in the client's `stores` folders. nullopt: unreadable or no usable key.
std::optional<std::string> read(const std::filesystem::path& file, const std::vector<std::filesystem::path>& stores, size_t limit);

#ifndef _WIN32
// What Wine's CryptProtectData sealed (dlls/crypt32/protectdata.c, without entropy) for one of `users`.
std::optional<std::string> wineUnprotect(std::string_view blob, const std::vector<std::string>& users);
// The Windows user names of the prefix `path` lies in (its drive_c/users folders), then Proton's.
std::vector<std::string> wineUsers(const std::filesystem::path& path);
#endif
}
