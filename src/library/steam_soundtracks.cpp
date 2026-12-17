#include "steam_soundtracks.hpp"
#include "steam_appinfo.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/unicode_text.hpp"

#include <algorithm>
#include <charconv>
#include <cwctype>
#include <fstream>
#include <map>
#include <optional>
#include <string_view>
#include <tuple>

namespace steam_soundtracks {
namespace {

std::optional<std::pair<std::string, std::string>> pairOnLine(std::string_view line) {
    size_t pos = 0;
    auto quoted = [&]() -> std::optional<std::string> {
        while (pos < line.size() && (line[pos] == ' ' || line[pos] == '\t')) ++pos;
        if (pos == line.size() || line[pos++] != '"') return std::nullopt;
        std::string value;
        while (pos < line.size()) {
            const char ch = line[pos++];
            if (ch == '"') return value;
            if (ch == '\\' && pos < line.size() && (line[pos] == '\\' || line[pos] == '"')) value += line[pos++];
            else value += ch;
        }
        return std::nullopt;
    };
    auto k = quoted();
    if (!k) return std::nullopt;
    auto v = quoted();
    if (!v) return std::nullopt;
    return std::pair{*k, *v};
}

uint64_t parseU64(const std::string& s) {
    uint64_t v = 0;
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    return ec == std::errc{} && end == s.data() + s.size() ? v : 0;
}

std::wstring lowerExt(const std::filesystem::path& p) {
    auto ext = p.extension().wstring();
    for (auto& ch : ext) ch = static_cast<wchar_t>(std::towlower(ch));
    return ext;
}

bool isAudioExt(std::wstring_view ext) {
    return ext == L".flac" || ext == L".mp3" || ext == L".m4a" || ext == L".wav" || ext == L".ogg" || ext == L".wma";
}

bool isLosslessExt(std::wstring_view ext) {
    return ext == L".flac" || ext == L".wav";
}

bool sameFolder(const std::filesystem::path& a, const std::filesystem::path& b) {
    const auto norm = [](const std::filesystem::path& p) {
        auto s = p.lexically_normal().wstring();
        while (s.size() > 3 && (s.back() == L'\\' || s.back() == L'/')) s.pop_back();
        return s;
    };
    return unicode_text::equalIgnoreCase(norm(a), norm(b));
}

std::vector<std::filesystem::path> libraryFolders(const std::filesystem::path& steam_root) {
    std::vector<std::filesystem::path> roots{steam_root};
    const std::filesystem::path vdfs[] = {
        steam_root / L"steamapps" / L"libraryfolders.vdf",
        steam_root / L"config" / L"libraryfolders.vdf",
    };
    for (const auto& vdf : vdfs) {
        std::ifstream in(vdf, std::ios::binary);
        std::string line;
        while (std::getline(in, line)) {
            const auto kv = pairOnLine(line);
            if (!kv || kv->first != "path") continue;
            const auto p = std::filesystem::path(text_encoding::wideLegacy(kv->second));
            if (p.empty()) continue;
            const bool dup = std::any_of(roots.begin(), roots.end(), [&](const auto& existing) {
                return sameFolder(existing, p);
            });
            if (!dup) roots.push_back(p);
        }
    }
    return roots;
}

struct ManifestInfo {
    uint32_t app_id = 0;
    std::wstring name;
    std::wstring install_dir;
    std::filesystem::path steamapps;
    bool installed = false;
};

std::optional<ManifestInfo> parseManifest(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return std::nullopt;
    ManifestInfo info;
    info.steamapps = file.parent_path();
    uint64_t state = 0;
    int depth = 0;
    std::string line;
    while (std::getline(in, line)) {
        const auto first = line.find_first_not_of(" \t\r");
        if (first != std::string::npos && line[first] == '{') { ++depth; continue; }
        if (first != std::string::npos && line[first] == '}') { --depth; continue; }
        if (depth != 1) continue;
        const auto kv = pairOnLine(line);
        if (!kv) continue;
        if (kv->first == "appid") info.app_id = static_cast<uint32_t>(parseU64(kv->second));
        else if (kv->first == "name") info.name = text_encoding::wideLegacy(kv->second);
        else if (kv->first == "installdir") info.install_dir = text_encoding::wideLegacy(kv->second);
        else if (kv->first == "StateFlags") state = parseU64(kv->second);
    }
    if (!info.app_id) return std::nullopt;
    info.installed = (state & 4) != 0 && (state & 2048) == 0;
    return info;
}

std::filesystem::path findSteamCover(const std::filesystem::path& steam_root, uint32_t app_id, uint32_t parent_id) {
    const auto cache = steam_root / L"appcache" / L"librarycache";
    std::error_code ec;
    const auto tryId = [&](uint32_t id) -> std::filesystem::path {
        if (!id) return {};
        const auto sid = std::to_wstring(id);
        const std::filesystem::path candidates[] = {
            cache / (sid + L"_library_600x900.jpg"),
            cache / sid / L"library_600x900.jpg",
            cache / (sid + L"_library_capsule.jpg"),
            cache / sid / L"library_capsule.jpg",
            cache / (sid + L"_header.jpg"),
            cache / sid / L"header.jpg",
        };
        for (const auto& c : candidates)
            if (std::filesystem::is_regular_file(c, ec)) return c;
        // Modern Steam caches assets inside hash subfolders: librarycache/<appid>/<sha1>/<asset>.jpg.
        const auto app_dir = cache / sid;
        if (std::filesystem::is_directory(app_dir, ec)) {
            const wchar_t* preferred[] = {L"library_600x900.jpg", L"library_capsule.jpg", L"header.jpg", L"library_hero.jpg"};
            std::filesystem::path best;
            int best_rank = 99;
            for (std::filesystem::directory_iterator it(app_dir, std::filesystem::directory_options::skip_permission_denied, ec), end;
                 !ec && it != end; it.increment(ec)) {
                if (!it->is_directory(ec)) continue;
                for (int r = 0; r < 4 && r < best_rank; ++r) {
                    const auto p = it->path() / preferred[r];
                    if (std::filesystem::is_regular_file(p, ec)) {
                        best = p;
                        best_rank = r;
                        break;
                    }
                }
            }
            if (!best.empty()) return best;
        }
        return {};
    };
    if (auto p = tryId(app_id); !p.empty()) return p;
    return tryId(parent_id);
}

std::filesystem::path findMusicOnlyFolder(const std::filesystem::path& steamapps,
                                          const std::wstring& install_dir,
                                          const std::wstring& name) {
    std::error_code ec;
    const auto safeRel = [](const std::wstring& dir) {
        if (dir.empty()) return false;
        const std::filesystem::path p(dir);
        if (p.has_root_path()) return false;
        for (const auto& part : p) if (part == L"..") return false;
        return true;
    };
    if (safeRel(install_dir)) {
        const auto candidate = steamapps / L"music" / install_dir;
        if (std::filesystem::is_directory(candidate, ec)) return candidate;
    }
    if (safeRel(name)) {
        const auto candidate = steamapps / L"music" / name;
        if (std::filesystem::is_directory(candidate, ec)) return candidate;
    }
    return {};
}

std::filesystem::path findInstalledMusicFolder(const std::filesystem::path& steamapps,
                                               const std::wstring& install_dir,
                                               const std::wstring& name) {
    std::error_code ec;
    const auto safeRel = [](const std::wstring& dir) {
        if (dir.empty()) return false;
        const std::filesystem::path p(dir);
        if (p.has_root_path()) return false;
        for (const auto& part : p) if (part == L"..") return false;
        return true;
    };
    if (safeRel(install_dir)) {
        for (const auto* sub : {L"music", L"common"}) {
            const auto candidate = steamapps / sub / install_dir;
            if (std::filesystem::is_directory(candidate, ec)) return candidate;
        }
    }
    if (safeRel(name)) {
        const auto candidate = steamapps / L"music" / name;
        if (std::filesystem::is_directory(candidate, ec)) return candidate;
    }
    return {};
}

} // namespace

std::wstring cleanTrackFilename(const std::filesystem::path& file) {
    std::wstring stem = file.stem().wstring();
    size_t i = 0;
    // Strip leading track/disc numbers like "01 - ", "01. ", "1-02 ", "03_".
    while (i < stem.size() && std::iswdigit(stem[i])) ++i;
    if (i > 0 && i < stem.size() && (stem[i] == L'-' || stem[i] == L'.') && i + 1 < stem.size() && std::iswdigit(stem[i + 1])) {
        ++i;
        while (i < stem.size() && std::iswdigit(stem[i])) ++i;
    }
    if (i > 0 && i < stem.size()) {
        size_t j = i;
        while (j < stem.size() && (stem[j] == L' ' || stem[j] == L'-' || stem[j] == L'.' || stem[j] == L'_')) ++j;
        if (j > i && j < stem.size()) stem = stem.substr(j);
    }
    while (!stem.empty() && std::iswspace(stem.front())) stem.erase(stem.begin());
    while (!stem.empty() && std::iswspace(stem.back())) stem.pop_back();
    return stem.empty() ? file.filename().wstring() : stem;
}

std::vector<soundtrack_catalog::Track> scanAudioFolder(const std::filesystem::path& folder,
                                                       const std::wstring& artist,
                                                       std::wstring* detected_format) {
    std::vector<std::filesystem::path> lossless, lossy;
    std::error_code ec;
    if (folder.empty() || !std::filesystem::is_directory(folder, ec)) return {};

    for (std::filesystem::recursive_directory_iterator it(folder, std::filesystem::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        const auto ext = lowerExt(it->path());
        if (!isAudioExt(ext)) continue;
        if (isLosslessExt(ext)) lossless.push_back(it->path());
        else lossy.push_back(it->path());
        if (lossless.size() + lossy.size() >= 600) break;
    }

    // Steam soundtracks frequently ship both MP3 and FLAC copies in sibling folders: prefer lossless
    // when it covers the album so tracks are never listed twice.
    std::vector<std::filesystem::path>& chosen =
        (!lossless.empty() && (lossy.empty() || lossless.size() * 2 >= lossy.size())) ? lossless : lossy;
    if (chosen.empty()) return {};

    auto fileSortKey = [](const std::filesystem::path& p) -> std::tuple<int, int, std::wstring> {
        const std::wstring name = p.filename().wstring();
        int disc = 1, track = 1000000;
        size_t i = 0;
        while (i < name.size() && std::iswspace(name[i])) ++i;
        if (i < name.size() && std::iswdigit(name[i])) {
            int n1 = 0;
            size_t e1 = i;
            while (e1 < name.size() && std::iswdigit(name[e1]) && e1 - i < 4) { n1 = n1 * 10 + (name[e1] - L'0'); ++e1; }
            if (e1 < name.size() && (name[e1] == L'-' || name[e1] == L'.') && e1 + 1 < name.size() && std::iswdigit(name[e1 + 1])) {
                int n2 = 0;
                size_t e2 = e1 + 1;
                while (e2 < name.size() && std::iswdigit(name[e2]) && e2 - (e1 + 1) < 4) { n2 = n2 * 10 + (name[e2] - L'0'); ++e2; }
                disc = n1;
                track = n2;
            } else {
                track = n1;
            }
        }
        return {disc, track, name};
    };

    std::sort(chosen.begin(), chosen.end(), [&](const std::filesystem::path& a, const std::filesystem::path& b) {
        const auto ka = fileSortKey(a), kb = fileSortKey(b);
        if (std::get<0>(ka) != std::get<0>(kb)) return std::get<0>(ka) < std::get<0>(kb);
        if (std::get<1>(ka) != std::get<1>(kb)) return std::get<1>(ka) < std::get<1>(kb);
        const int cmp = unicode_text::compareNatural(std::get<2>(ka), std::get<2>(kb));
        return cmp != 0 ? (cmp < 0) : (unicode_text::compareNatural(a.wstring(), b.wstring()) < 0);
    });

    if (detected_format) {
        auto ext = lowerExt(chosen.front());
        if (!ext.empty() && ext.front() == L'.') ext.erase(ext.begin());
        for (auto& ch : ext) ch = static_cast<wchar_t>(std::towupper(ch));
        *detected_format = ext;
    }

    std::vector<soundtrack_catalog::Track> tracks;
    tracks.reserve(chosen.size());
    for (size_t idx = 0; idx < chosen.size(); ++idx) {
        soundtrack_catalog::Track t;
        t.id = "local:" + std::to_string(idx) + ":" + text_encoding::utf8(chosen[idx].filename().wstring());
        t.title = cleanTrackFilename(chosen[idx]);
        t.artist = artist;
        t.local_file = chosen[idx];
        tracks.push_back(std::move(t));
    }
    return tracks;
}

std::vector<soundtrack_catalog::Album> scan(const std::filesystem::path& steam_root,
                                            const std::unordered_set<uint32_t>& owned_app_ids) {
    std::vector<soundtrack_catalog::Album> albums;
    if (steam_root.empty()) return albums;

    const auto libs = libraryFolders(steam_root);
    std::map<uint32_t, ManifestInfo> manifests;
    std::unordered_set<uint32_t> candidates = owned_app_ids;
    std::error_code ec;
    for (const auto& lib : libs) {
        const auto steamapps = lib / L"steamapps";
        if (!std::filesystem::is_directory(steamapps, ec)) continue;
        for (std::filesystem::directory_iterator it(steamapps, std::filesystem::directory_options::skip_permission_denied, ec), end;
             !ec && it != end; it.increment(ec)) {
            if (!it->is_regular_file(ec)) continue;
            const auto name = it->path().filename().wstring();
            if (!name.starts_with(L"appmanifest_") || !name.ends_with(L".acf")) continue;
            if (auto m = parseManifest(it->path())) {
                candidates.insert(m->app_id);
                manifests.insert_or_assign(m->app_id, std::move(*m));
            }
        }
    }

    // Optional metadata enrichment from appinfo (works with both monolithic v27-v29 and sharded v30).
    // Never abort if appinfo is missing or unreadable: installed music manifests and steamapps/music folders
    // still give us full offline soundtracks.
    std::map<uint32_t, steam_appinfo::App> info_by_id;
    if (!candidates.empty()) {
        if (const auto info = steam_appinfo::read(steam_root, [&](uint32_t id) { return candidates.contains(id); })) {
            for (const auto& app : *info) info_by_id.insert_or_assign(app.app_id, app);
        }
    }

    std::unordered_set<uint32_t> handled_ids;
    std::vector<std::filesystem::path> handled_dirs;
    const auto markDir = [&](const std::filesystem::path& dir) {
        if (!dir.empty()) handled_dirs.push_back(dir);
    };

    // 1. All music apps known from appinfo (installed + owned "Do instalacji").
    for (const auto& [app_id, app] : info_by_id) {
        if (app.type != L"music") continue;
        const auto m_it = manifests.find(app_id);
        const bool has_manifest = m_it != manifests.end();
        const bool owned = owned_app_ids.contains(app_id) || has_manifest;
        if (!owned) continue;

        soundtrack_catalog::Album album;
        album.id = "steam:" + std::to_string(app_id);
        album.title = !app.name.empty() ? app.name : (has_manifest ? m_it->second.name : (L"Steam OST " + std::to_wstring(app_id)));
        album.steam_appid = app_id;
        album.parent_steam_appid = app.parent_app_id;
        album.steam_owned = true;
        album.source = "steam";
        album.cover_file = findSteamCover(steam_root, app_id, app.parent_app_id);

        if (has_manifest && m_it->second.installed) {
            const auto dir = findInstalledMusicFolder(
                m_it->second.steamapps,
                !m_it->second.install_dir.empty() ? m_it->second.install_dir : app.install_dir,
                album.title);
            std::wstring fmt;
            album.tracks = scanAudioFolder(dir, album.title, &fmt);
            album.steam_installed = !album.tracks.empty();
            if (album.steam_installed) markDir(dir);
            album.subtitle = album.steam_installed
                                 ? (fmt.empty() ? L"Steam OST" : (L"Steam OST · " + fmt))
                                 : L"Steam OST";
        } else {
            album.steam_installed = false;
            album.subtitle = L"Steam OST";
        }
        handled_ids.insert(app_id);
        albums.push_back(std::move(album));
    }

    // 2. Installed manifests whose folder lives under <lib>/steamapps/music/ (discovered even if appinfo is absent/stale).
    for (const auto& [app_id, m] : manifests) {
        if (handled_ids.contains(app_id) || !m.installed) continue;
        const auto dir = findMusicOnlyFolder(m.steamapps, m.install_dir, m.name);
        if (dir.empty()) continue;
        std::wstring fmt;
        const auto title = !m.name.empty() ? m.name : dir.filename().wstring();
        auto tracks = scanAudioFolder(dir, title, &fmt);
        if (tracks.empty()) continue;

        soundtrack_catalog::Album album;
        album.id = "steam:" + std::to_string(app_id);
        album.title = title;
        album.steam_appid = app_id;
        if (const auto it = info_by_id.find(app_id); it != info_by_id.end())
            album.parent_steam_appid = it->second.parent_app_id;
        album.steam_owned = true;
        album.steam_installed = true;
        album.source = "steam";
        album.cover_file = findSteamCover(steam_root, app_id, album.parent_steam_appid);
        album.subtitle = fmt.empty() ? L"Steam OST" : (L"Steam OST · " + fmt);
        album.tracks = std::move(tracks);
        handled_ids.insert(app_id);
        markDir(dir);
        albums.push_back(std::move(album));
    }

    // 3. Direct subdirectories inside <lib>/steamapps/music/ with audio files not covered by any manifest.
    for (const auto& lib : libs) {
        const auto music_root = lib / L"steamapps" / L"music";
        if (!std::filesystem::is_directory(music_root, ec)) continue;
        for (std::filesystem::directory_iterator it(music_root, std::filesystem::directory_options::skip_permission_denied, ec), end;
             !ec && it != end; it.increment(ec)) {
            if (!it->is_directory(ec)) continue;
            const auto dir = it->path();
            const bool already = std::any_of(handled_dirs.begin(), handled_dirs.end(), [&](const auto& d) {
                return sameFolder(d, dir);
            });
            if (already) continue;
            const auto title = dir.filename().wstring();
            std::wstring fmt;
            auto tracks = scanAudioFolder(dir, title, &fmt);
            if (tracks.empty()) continue;

            soundtrack_catalog::Album album;
            album.id = "steam:dir:" + text_encoding::utf8(title);
            album.title = title;
            album.steam_owned = true;
            album.steam_installed = true;
            album.source = "steam";
            album.subtitle = fmt.empty() ? L"Steam OST" : (L"Steam OST · " + fmt);
            album.tracks = std::move(tracks);
            markDir(dir);
            albums.push_back(std::move(album));
        }
    }

    std::sort(albums.begin(), albums.end(), [](const auto& a, const auto& b) {
        if (a.steam_installed != b.steam_installed) return a.steam_installed > b.steam_installed;
        return unicode_text::compareIgnoreCase(a.title, b.title) < 0;
    });
    return albums;
}

std::vector<soundtrack_catalog::Album> installedAlbums(const std::filesystem::path& steam_root,
                                                       std::vector<soundtrack_catalog::Album> pending) {
    if (steam_root.empty() || pending.empty()) return {};
    const auto libs = libraryFolders(steam_root);
    std::vector<soundtrack_catalog::Album> ready;
    for (auto& album : pending) {
        const auto id = album.steam_appid;
        if (!id || album.source != "steam") continue;
        const auto file = L"appmanifest_" + std::to_wstring(id) + L".acf";
        for (const auto& lib : libs) {
            const auto m = parseManifest(lib / L"steamapps" / file);
            if (!m || m->app_id != id || !m->installed) continue;
            const auto dir = findInstalledMusicFolder(m->steamapps, m->install_dir, album.title);
            std::wstring fmt;
            album.tracks = scanAudioFolder(dir, album.title, &fmt);
            if (album.tracks.empty()) continue;
            album.steam_installed = true;
            album.subtitle = fmt.empty() ? L"Steam OST" : (L"Steam OST · " + fmt);
            ready.push_back(std::move(album));
            break;
        }
    }
    return ready;
}

std::wstring installUri(uint32_t app_id) {
    return app_id ? (L"steam://install/" + std::to_wstring(app_id)) : std::wstring{};
}

} // namespace steam_soundtracks
