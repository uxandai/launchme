#pragma once
// Her downloaded files in Launcher (src/app/companion_assets.cpp, src/net/companion_assets.hpp): the
// semantic memory's model and runtime and her pictures, fetched from GitHub before she can be switched on.
#include "../net/companion_assets.hpp"
#include "../net/http.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>

namespace launcher_state {
struct CompanionAssetsState {
    bool busy = false;          // Downloading or unpacking (one job at a time).
    bool checking = false;      // companion-assets.json is being read.
    uint64_t checked_at = 0;    // When it was last asked for (a tick; 0: not yet).
    uint64_t received = 0, total = 0; // Bytes of this job, every pack in it together.
    std::wstring step;          // While busy: what is being fetched ("Model pamięci (ONNX)…").
    std::wstring status;        // The last outcome or failure, shown under the button.
    std::optional<companion_assets::Manifest> manifest; // This run's companion-assets.json (nullopt: not read yet).
    bool enable_after = false;  // Her switch was on before her files went missing: turned back on once they are here.
    uint32_t generation = 0;
    mutable int ready = -1;     // companionAssetsReady's answer (-1: look again).
    std::filesystem::path root; // Empty: <config>/companion-assets (tests set their own).
    // The release's transport; tests replace both (nothing reaches GitHub from a test: offline by default there).
#ifdef LAUNCHME_UI_TEST
    std::function<HttpResponse(const std::wstring& url, const std::wstring& headers, size_t max_bytes)> get =
        [](const std::wstring&, const std::wstring&, size_t) { return HttpResponse{}; };
    companion_assets::Download download = [](const std::wstring&, const std::filesystem::path&, uint64_t, const std::function<bool()>&,
                                             const std::function<void(uint64_t)>&, const std::function<bool(std::wstring_view)>&) { return DownloadError::network; };
#else
    std::function<HttpResponse(const std::wstring& url, const std::wstring& headers, size_t max_bytes)> get =
        [](const std::wstring& url, const std::wstring& headers, size_t max_bytes) { return httpGet(url, headers, max_bytes); };
    companion_assets::Download download = httpDownload;
#endif
};
} // namespace launcher_state
