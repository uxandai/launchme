#pragma once
#include "../model/game_system.hpp"
#include "../model/installation.hpp"
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace gog {
enum class InstallState { none, loading, ready, downloading, verifying, installing, completed, cancelled, error };
// device_limit: the Microsoft Store's limit of linked devices (Xbox). no_wine: nothing here runs a Windows installer.
enum class InstallError { none, account, unavailable, network, manifest, storage, checksum, installer, detection, cleanup, device_limit, no_wine };
struct InstallerChoice {
    std::string id;
    std::wstring language, version;
    uint64_t bytes = 0;
    GameSystem system = GameSystem::windows; // Windows' on macOS and Linux: through Wine or Proton.
    // The account's DLC that have an installer of their own for this build.
    struct Dlc { std::string product; std::wstring name; uint64_t bytes = 0; };
    std::vector<Dlc> dlc;
    bool dlc_on_site = false; // It has some, but only GOG's own installer can add them (macOS packages).
};
struct InstallerVariant {
    InstallerChoice choice;
    std::vector<std::wstring> downlinks; // API endpoints, not signed download URLs.
    std::vector<std::vector<std::wstring>> dlc_downlinks; // Of each choice.dlc.
};
struct InstallerPart {
    std::wstring name, url; // URL is short-lived, backend-only, never persisted.
    std::string md5;
    uint64_t bytes = 0;
};
// What goes on the disk besides the game itself (Epic; epic_extras.hpp).
struct ExtrasChoice {
    std::vector<std::string> tags, dlc; // Install tags ("": files without one; none: everything), DLC by app name.
    bool operator==(const ExtrasChoice&) const = default;
};
struct InstallRequest {
    std::string product, variant; // Empty variant requests the language/version list.
    std::filesystem::path download_root, install_directory;
    uintptr_t owner_window = 0;
    std::wstring version; // The chosen variant's version (the account worker sets it): Aktualizuj compares it.
    GameSystem system = GameSystem::windows; // The chosen variant's.
    std::optional<ExtrasChoice> extras;      // Unset: an installed game keeps its own, a new one gets the usual ones.
    bool extras_only = false;                // An installed, current game: only its extras change.
    std::string dlc_of;                      // `product` is a DLC of this GOG game, installed into its folder.
};
struct InstallSnapshot {
    std::string product;
    uint64_t generation = 0;
    InstallState state = InstallState::none;
    InstallError error = InstallError::none;
    std::vector<InstallerChoice> choices;
    std::vector<std::string> dlc; // GOG: what the game's folder has already.
    uint64_t done = 0, total = 0;
    bool playable = false, waiting_for_game = false; // OpenBNet streams remaining assets into a separate cache.
    bool busy() const { return state == InstallState::loading || state == InstallState::downloading || state == InstallState::verifying || state == InstallState::installing; }
    Installation progress() const {
        return {state == InstallState::downloading ? InstallPhase::downloading :
            state == InstallState::verifying ? InstallPhase::verifying :
            state == InstallState::installing ? InstallPhase::staging : InstallPhase::none,
            state == InstallState::downloading ? done : 0, state == InstallState::downloading ? total : 0, true, false, false, playable};
    }
};
using InstallCancel = std::function<bool()>;
using InstallProgress = std::function<void(InstallState, uint64_t, uint64_t)>;
struct InstallOperations {
    // Downloads into a task-owned .part file, resuming only a confirmed range.
    std::function<InstallError(const InstallerPart&, const std::filesystem::path&, const InstallCancel&, const std::function<void(uint64_t)>&)> download;
    std::function<bool(const std::filesystem::path&, const std::string&, const InstallCancel&)> checksum;
    std::function<InstallError(const std::filesystem::path&, const InstallRequest&, const InstallCancel&)> execute;
    std::function<bool(const InstallRequest&)> detect;
    // Before anything is downloaded: can this build be installed here? Empty: yes.
    std::function<InstallError(const InstallRequest&)> prepare;
    // The DLC the game in that folder has already. Empty: none are known.
    std::function<std::vector<std::string>(const InstallRequest&)> dlc;
    // GOG listed the product's installers: whether the account has DLC for it (its menu then offers Dodatki).
    std::function<void(const std::string& product, bool has_dlc)> listed;
};
bool installerFilename(std::wstring_view name);
bool installerDownloadUrl(std::wstring_view url);
std::optional<InstallerPart> parseInstallerChecksum(std::string_view xml, std::wstring url);
// The installers `host` can use: its own system's first, then Windows' ones. `owned`: the account's DLC; each
// installer gets those of them made for the same system, in its language when there is one.
std::optional<std::vector<InstallerVariant>> parseInstallers(std::string_view json, const std::string& product, GameSystem host = hostGameSystem(),
                                                             const std::vector<std::string>& owned = {});
// The DLC in a game's folder: what Launchme installed there and what GOG's installers left a note of.
std::vector<std::string> installedDlc(const std::filesystem::path& config, const std::string& product, const std::filesystem::path& directory);
InstallOperations nativeInstallOperations();
#ifndef _WIN32
// The installer's arguments under Proton or Wine: the game's folder as a path of its prefix.
std::vector<std::string> wineInstallerArguments(const std::filesystem::path& directory, const std::filesystem::path& prefix);
#endif
// A game GOG made for this system, as its installer leaves it: the program to start and the folder it starts
// in (macOS: the application; Linux: start.sh). Empty: none, or a Windows game.
struct NativeGame { std::filesystem::path program, directory; std::wstring name; };
NativeGame nativeGame(const std::filesystem::path& directory);
// A game Launchme installed (its marker names that folder), and its removal: the whole folder and the marker.
bool ownInstall(const std::filesystem::path& config, const std::string& product, const std::filesystem::path& directory);
bool uninstallOwn(const std::filesystem::path& config, const std::string& product, const std::filesystem::path& directory);
InstallError runOfflineInstaller(const InstallRequest&, const std::vector<InstallerPart>&,
    const InstallOperations&, const InstallCancel&, const InstallProgress&);
std::wstring installStatusText(const InstallSnapshot&);
std::wstring silentInstallerArguments(const std::filesystem::path& directory);
}
