#pragma once
// Scans installed and owned Steam soundtracks (appinfo.vdf type == "music") across all Steam
// library folders on Windows and Linux. Installed soundtracks expose local tracks (FLAC/MP3/...)
// ready for immediate offline playback; owned-but-uninstalled ones can be installed via
// steam://install/<appid>.
#include "../store/soundtrack_catalog.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_set>
#include <vector>

namespace steam_soundtracks {

// Cleans an audio filename into a readable track title (strips extension and leading "01 - " / "01. ").
std::wstring cleanTrackFilename(const std::filesystem::path& file);

// Scans a local soundtrack directory (preferring FLAC over duplicate MP3 subfolders when both exist).
std::vector<soundtrack_catalog::Track> scanAudioFolder(const std::filesystem::path& folder,
                                                       const std::wstring& artist = {},
                                                       std::wstring* detected_format = nullptr);

// Scans Steam libraries under `steam_root` for installed soundtracks and (when provided) owned
// Steam app IDs whose appinfo type is "music".
std::vector<soundtrack_catalog::Album> scan(const std::filesystem::path& steam_root,
                                            const std::unordered_set<uint32_t>& owned_app_ids = {});

// Builds the steam://install/<appid> URI to trigger Steam download of an owned soundtrack.
std::wstring installUri(uint32_t app_id);

// Probe only the requested manifests. Return albums once their audio is available.
std::vector<soundtrack_catalog::Album> installedAlbums(const std::filesystem::path& steam_root,
                                                       std::vector<soundtrack_catalog::Album> pending);

} // namespace steam_soundtracks
