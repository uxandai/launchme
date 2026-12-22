#pragma once
// Installs a game from itch.io: the chosen upload is downloaded, unpacked into the game's folder and its
// program found there. A build for this system comes first; a Windows one runs through Wine or Proton on
// macOS and Linux. <config>/installed/itch/<id>.json remembers each installation. Worker threads only.
#include "../model/game.hpp"
#include "gog_install.hpp" // The shared install progress and dialog types.
#include "itch.hpp"

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace itch {
struct InstallOperations {
    std::function<std::vector<Upload>(uint64_t game, uint64_t key, ApiError&)> uploads;
    std::function<std::wstring(uint64_t upload, uint64_t key, ApiError&)> address; // Short-lived; never kept.
    std::function<gog::InstallError(const std::wstring& url, const std::filesystem::path& file, uint64_t bytes,
                                    const gog::InstallCancel&, const std::function<void(uint64_t)>&)> download;
};
InstallOperations nativeInstallOperations(const std::string& api_key);

// What can be installed here, the best first: this system's builds, then Windows' ones. Soundtracks, manuals
// and builds for other systems are left out.
std::vector<gog::InstallerChoice> installChoices(const std::vector<Upload>& uploads, GameSystem host = hostGameSystem());

struct Installed {
    uint64_t game = 0, upload = 0;
    std::wstring title, arguments;
    std::filesystem::path folder, program, directory;
    GameSystem system = GameSystem::windows;
    std::string version; // Which file it was (fileVersion); empty for one installed before that was kept.
};
std::vector<Installed> installedGames(const std::filesystem::path& config);

// What tells an upload from its next version: butler's build, else the file's hash, else its size.
std::string fileVersion(const Upload& upload);
// Whether the page has something newer than what is installed; nullopt when it cannot be told.
std::optional<bool> updated(const Installed& item, const std::vector<Upload>& uploads);

// `request.product`: the game's id; `request.variant`: the upload's.
gog::InstallError install(const std::filesystem::path& config, const std::wstring& title, uint64_t download_key, const gog::InstallRequest& request,
                          const InstallOperations& operations, const gog::InstallCancel& cancel, const gog::InstallProgress& progress);
// Deletes the folder `install` made, and its record.
bool uninstall(const std::filesystem::path& config, uint64_t game, const std::filesystem::path& folder);
std::wstring installStatusText(const gog::InstallSnapshot& state);
}
