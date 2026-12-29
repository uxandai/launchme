#pragma once
// The assistant's files that do not ship with the launcher (Ustawienia → Integracje i AI → "Pobierz wymagane
// pliki"): her semantic memory (ONNX Runtime, the MiniLM model and its tokenizer) and her pictures, each a
// ZIP on the uxandai/launchme release tagged `companion-assets`. That release's companion-assets.json lists
// every pack with its file, size and SHA-256; a pack whose SHA-256 differs from the one installed is an
// update. Packs are unpacked under <config>/companion-assets/<pack>/ and recorded in installed.txt.
// Development builds and the Linux AppImage still carry both (the model next to the program, the pictures
// inside it): they need no download (src/app/companion_assets.cpp).
#include "../net/http.hpp"
#include "../net/http_download.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace companion_assets {
enum class Pack { memory, characters, consoles };
inline constexpr Pack all_packs[]{Pack::memory, Pack::characters}; // Hers; consoles: Gablota's models (src/app/console_pack.cpp).
// Its id in the manifest and installed.txt: "memory-win-x64" (Linux: "memory-linux-x64"), "characters", "consoles".
std::string_view packId(Pack pack);
std::wstring_view folderName(Pack pack); // "memory", "characters", "consoles".

struct Entry {
    std::string id;
    std::wstring file; // Its asset name on the release.
    uint64_t size = 0;
    std::string sha256; // Lower-case hex.
};
using Manifest = std::vector<Entry>;
inline constexpr std::wstring_view manifest_file = L"companion-assets.json";
// {"packs":[{"id":..,"file":..,"size":..,"sha256":..},...]}: entries with a safe file name, a size and a digest.
std::optional<Manifest> parseManifest(std::string_view text);
const Entry* find(const Manifest& manifest, Pack pack);
using Get = std::function<HttpResponse(const std::wstring& url, const std::wstring& headers, size_t max_bytes)>;
std::optional<Manifest> fetchManifest(const Get& get, const std::function<bool()>& cancel); // The release's; its redirects only within allowedUrl.
std::wstring assetUrl(std::wstring_view file); // https://github.com/uxandai/launchme/releases/download/companion-assets/<file>
bool allowedUrl(std::wstring_view url);        // That release and GitHub's asset hosts (its redirects).

// installed.txt: "<pack id>=<sha256>" lines.
using Installed = std::map<std::string, std::string>;
Installed installed(const std::filesystem::path& root);
bool has(const std::filesystem::path& root, const Installed& done, Pack pack); // Recorded and its folder there.
// The manifest has a different build of a pack that is installed.
bool newer(const Manifest& manifest, const Installed& done, Pack pack);

using Download = std::function<DownloadError(const std::wstring& url, const std::filesystem::path& partial, uint64_t total,
    const std::function<bool()>& cancel, const std::function<void(uint64_t)>& progress, const std::function<bool(std::wstring_view)>& allowed)>;
enum class Result { ok, cancelled, network, storage, invalid };
// Downloads `entry` into root (resumed from its .part), checks its size and SHA-256, unpacks it beside its
// folder and swaps the folder in, then records it. `progress` gets the bytes received so far.
Result install(const std::filesystem::path& root, Pack pack, const Entry& entry, const Download& download,
               const std::function<bool()>& cancel, const std::function<void(uint64_t)>& progress);

// A picture of hers in the characters pack: "<key>/<costume folder>/<emotion><frame suffix>.webp".
std::filesystem::path spriteFile(const std::filesystem::path& root, std::string_view key, std::string_view costume,
                                 std::string_view name);
std::filesystem::path root(); // <config>/companion-assets.
// The picture companion_ui::spriteId or poseId names (src/ui/companion_view.hpp), read from the characters
// pack under root(); empty when it is not there.
std::vector<uint8_t> picture(int id);
} // namespace companion_assets
