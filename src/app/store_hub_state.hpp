#pragma once
// The Stores' built-in tabs, in their order: Promocje (src/app/store_hub.cpp), Recompy (src/app/recomps.cpp),
// on macOS Switch (src/app/nxnative.cpp), Pluginy (plugin_catalogue.cpp), Launchery (store_hub.cpp) and, with a
// server connected, RomM (src/app/romm.cpp).
#include "../net/audioloader.hpp"
#include "../net/promos.hpp"
#include "../store/launcher_install.hpp"

#include <atomic>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace store_hub {
// The tabs' owners, where a plugin page has its plugin's id.
inline constexpr const char* launchers_id = "launchme.launchers";
inline constexpr const char* promos_id = "launchme.promos";
inline constexpr const char* recomps_id = "launchme.recomps";
inline constexpr const char* switch_id = "launchme.switch"; // macOS only.
inline constexpr const char* plugins_id = "launchme.plugins"; // The plugin shop (plugin_catalogue.cpp).
inline constexpr const char* romm_id = "launchme.romm"; // With a RomM server connected; after the others.
#ifdef __APPLE__
inline constexpr int tab_count = 5;
#else
inline constexpr int tab_count = 4;
#endif
inline constexpr int promos_tab = 0, recomps_tab = 1;
inline constexpr int switch_tab = tab_count > 4 ? 2 : -1; // macOS only.
inline constexpr int plugins_tab = tab_count - 2, launchers_tab = tab_count - 1;
inline constexpr int romm_tab = tab_count; // With a server connected.
inline bool builtin(const std::string& owner) { return owner == launchers_id || owner == promos_id || owner == recomps_id || owner == switch_id || owner == plugins_id || owner == romm_id; }
// A tile's picture, for a worker: "logo:<platform mark>", "system:<assets/systems file>", "file:<path>" (a
// built game's icon) or an https picture
// kept in <config>/store-hub/images. Empty when there is none.
std::vector<uint8_t> tileImage(const std::string& image, const std::filesystem::path& config);
void forgetOldPictures(const std::filesystem::path& folder); // A worker's.
}

namespace launcher_state {
struct StoreHub {
    // Launchery: what this machine can install with, what is installed, what is being installed.
    launchers::Machine machine;
    bool machine_known = false, detecting = false;
    bool detect_again = false;                  // Something changed while a look was under way: its answer is old.
    std::map<std::string, launchers::Found> found;
    struct Job {
        launcher_install::Phase phase = launcher_install::Phase::installing;
        std::shared_ptr<std::atomic_bool> cancel;
        bool removing = false; // An uninstallation.
    };
    std::map<std::string, Job> jobs;
    std::set<std::string> handed;               // Their own installer window is open: looked for again while the tab shows.
    std::map<std::string, std::wstring> notes;  // The last result under a tile ("Nie udało się zainstalować").
    uint64_t detect_at = 0;                     // GetTickCount64 of the next look while `handed` waits.
    enum class View { all, installed, available, emulation, streaming } view = View::all; // Launchery's chips.
    // Linux: the question before an installation (native or Wine, and the prefix).
    std::string choosing;                       // The launcher whose card (the dialog over the tab) is open.
    std::vector<std::filesystem::path> choice_prefixes; // The prefixes its rows offer, by row command "prefix-<n>".
    // Promocje.
    promos::Feed feed;
    std::vector<promos::Offer> offers;          // As the page's tiles index them (Row::id).
    bool feed_loaded = false, feed_loading = false;
    uint64_t feed_at = 0;                       // GetTickCount64 when it arrived.
    uint32_t feed_generation = 0;
    promos::Filter filter;                      // The chips, the filter menu and the search.
    std::string currency = "USD";               // The region's: what "Do 20 zł" is counted in.
    uint64_t query_at = 0;                      // The typed text is applied when it rests until this time.
    // The tiles' pictures are kept with Recompy's (Recomps::pictures).
};
}
