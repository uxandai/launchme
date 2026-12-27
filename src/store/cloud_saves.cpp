#include "cloud_saves.hpp"
#include "epic_identifier.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/hashing.hpp"
#include "../platform/system.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/unicode_text.hpp"
#ifdef _WIN32
#include <Windows.h>
#include <shlobj.h>
#endif
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <sstream>

namespace cloud_saves {
namespace fs = std::filesystem;
namespace {
constexpr uint64_t max_bytes = 512ull * 1024 * 1024;
constexpr size_t max_files = 20000;

std::string replaced(std::string text, std::string_view token, const std::string& value) {
    const auto wanted = lowered(token);
    for (size_t at = 0; (at = lowered(text).find(wanted, at)) != std::string::npos; at += value.size()) text.replace(at, token.size(), value);
    return text;
}
std::string text(const fs::path& path) { return text_encoding::utf8Lenient(path.generic_wstring()); }

// A folder a store named: whole, known and not one that holds more than one game's saves.
fs::path checked(std::string resolved, const Folders& folders) {
    std::replace(resolved.begin(), resolved.end(), '\\', '/');
    if (resolved.empty() || resolved.find_first_of("%{}<>$?*\t\r\n", 0) != std::string::npos) return {};
    auto path = fs::path(text_encoding::wideLenient(resolved)).lexically_normal();
    if (!path.has_filename()) path = path.parent_path(); // A trailing slash.
    if (!path.is_absolute() || path == path.root_path()) return {};
    path = asOnDisk(path);
    // Legendary clears its download destination. Require a game-specific subfolder of a known
    // location, even when the store supplied an absolute path or a path with parent components.
    bool inside = false;
    for (const auto* shared : {&folders.install, &folders.home, &folders.documents, &folders.local, &folders.roaming, &folders.local_low,
                               &folders.saved_games, &folders.support, &folders.library}) {
        if (shared->empty()) continue;
        auto base = shared->lexically_normal();
        if (!base.has_filename()) base = base.parent_path();
        const auto [a, b] = std::mismatch(path.begin(), path.end(), base.begin(), base.end(), [](const fs::path& x, const fs::path& y) {
            return unicode_text::equalIgnoreCase(x.wstring(), y.wstring());
        });
        if (a == path.end()) return {}; // A shared folder or one of its parents.
        if (b == base.end() && base != base.root_path()) inside = true;
    }
    return inside ? path : fs::path{};
}
// `value` for `token`; a folder this computer does not know leaves the token, which `checked` refuses.
void fill(std::string& location, std::string_view token, const fs::path& value) {
    if (!value.empty()) location = replaced(std::move(location), token, text(value));
}
}

std::string lowered(std::string_view text) {
    std::string result(text);
    for (auto& ch : result) if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    return result;
}

Folders systemFolders(const fs::path& install) {
    Folders f;
    f.install = install;
#ifdef _WIN32
    const auto known = [](REFKNOWNFOLDERID id) {
        PWSTR found = nullptr;
        fs::path path;
        if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &found))) path = found;
        CoTaskMemFree(found);
        return path;
    };
    f.home = known(FOLDERID_Profile);
    f.documents = known(FOLDERID_Documents);
    f.local = known(FOLDERID_LocalAppData);
    f.roaming = known(FOLDERID_RoamingAppData);
    f.local_low = known(FOLDERID_LocalAppDataLow);
    f.saved_games = known(FOLDERID_SavedGames);
#else
    f.windows = false;
    f.home = system_info::environment(L"HOME", 4095).value_or(std::wstring{});
    if (!f.home.empty()) {
        f.documents = f.home / L"Documents";
        f.library = f.home / L"Library";
        f.support = f.library / L"Application Support";
    }
#endif
    return f;
}

Folders prefixFolders(const fs::path& install, const fs::path& prefix) {
    Folders f;
    f.install = install;
    const auto users = asOnDisk(prefix / L"drive_c" / L"users");
    std::error_code ec;
    // Proton's user is steamuser; Wine's has the name of this system's one.
    auto user = users / L"steamuser";
    if (!fs::is_directory(user, ec)) {
        user.clear();
        const auto own = system_info::environment(L"USER", 255).value_or(std::wstring{});
        if (!own.empty() && fs::is_directory(users / own, ec)) user = users / own;
        else for (fs::directory_iterator it(users, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code one;
            if (it->is_directory(one) && !unicode_text::equalIgnoreCase(it->path().filename().wstring(), L"Public")) { user = it->path(); break; }
        }
    }
    if (user.empty()) return f; // Never started: its folders are not there yet.
    f.home = user;
    f.documents = asOnDisk(user / L"Documents");
    // Older prefixes: "My Documents" is the folder.
    if (!fs::exists(f.documents, ec) && fs::exists(user / L"My Documents", ec)) f.documents = user / L"My Documents";
    f.local = asOnDisk(user / L"AppData" / L"Local");
    f.roaming = asOnDisk(user / L"AppData" / L"Roaming");
    f.local_low = asOnDisk(user / L"AppData" / L"LocalLow");
    f.saved_games = asOnDisk(user / L"Saved Games");
    return f;
}

fs::path asOnDisk(const fs::path& path) {
#ifdef _WIN32
    return path; // Names there have one spelling.
#else
    fs::path result = path.root_path();
    bool there = true;
    for (const auto& part : path.relative_path()) {
        auto next = result / part;
        std::error_code ec;
        if (there && !fs::exists(next, ec)) {
            there = false;
            for (fs::directory_iterator it(result, ec), end; !ec && it != end; it.increment(ec))
                if (unicode_text::equalIgnoreCase(it->path().filename().wstring(), part.wstring())) { next = it->path(); there = true; break; }
        }
        result = std::move(next);
    }
    return result;
#endif
}

bool safeRelative(std::string_view path) {
    if (path.empty() || path.size() > 1024 || path.front() == '/' || path.find_first_of("\\:*?\"<>|") != path.npos) return false;
    if (std::any_of(path.begin(), path.end(), [](char ch) { return static_cast<unsigned char>(ch) < 32; })) return false;
    for (size_t at = 0; at <= path.size();) {
        const auto end = std::min(path.find('/', at), path.size());
        const auto part = path.substr(at, end - at);
        if (part.empty() || part == "." || part == ".." || part.back() == '.' || part.back() == ' ') return false;
        at = end + 1;
    }
    return true;
}

fs::path gogLocation(std::string_view location, const Folders& f) {
    std::string path(location);
    fill(path, "<?INSTALL?>", f.install);
    fill(path, "<?DOCUMENTS?>", f.documents);
    if (f.windows) {
        fill(path, "<?SAVED_GAMES?>", f.saved_games);
        fill(path, "<?APPLICATION_DATA_LOCAL_LOW?>", f.local_low);
        fill(path, "<?APPLICATION_DATA_LOCAL?>", f.local);
        fill(path, "<?APPLICATION_DATA_ROAMING?>", f.roaming);
        fill(path, "%LocalAppData%", f.local);
        fill(path, "%AppData%", f.roaming);
        fill(path, "%UserProfile%", f.home);
    } else fill(path, "<?APPLICATION_SUPPORT?>", f.support);
    return checked(std::move(path), f);
}

fs::path epicLocation(std::string_view location, const Folders& f, std::string_view account) {
    std::string path(location);
    fill(path, "{InstallDir}", f.install);
    fill(path, "{UserDir}", f.documents);
    if (!account.empty()) path = replaced(std::move(path), "{EpicID}", std::string(account));
    if (f.windows) {
        fill(path, "{AppData}", f.local);
        fill(path, "{UserProfile}", f.home);
        fill(path, "{UserSavedGames}", f.saved_games);
    } else {
        fill(path, "{AppData}", f.support);
        fill(path, "{UserLibrary}", f.library);
        fill(path, "{UserProfile}", f.home);
    }
    return checked(std::move(path), f);
}

// The two clocks compared now: std::filesystem's own epoch differs between the systems.
int64_t fileTime(const fs::path& file) {
    std::error_code ec;
    const auto time = fs::last_write_time(file, ec);
    if (ec) return 0;
    const auto system = std::chrono::system_clock::now() + std::chrono::duration_cast<std::chrono::system_clock::duration>(time - fs::file_time_type::clock::now());
    return std::chrono::round<std::chrono::seconds>(system.time_since_epoch()).count();
}
void setFileTime(const fs::path& file, int64_t seconds) {
    if (seconds <= 0) return;
    const auto wanted = std::chrono::system_clock::time_point(std::chrono::seconds(seconds));
    std::error_code ec;
    fs::last_write_time(file, fs::file_time_type::clock::now() + std::chrono::duration_cast<fs::file_time_type::duration>(wanted - std::chrono::system_clock::now()), ec);
}

std::optional<std::vector<LocalFile>> localFiles(const fs::path& folder) {
    std::vector<LocalFile> files;
    std::error_code ec;
    if (!fs::exists(folder, ec)) return ec ? std::nullopt : std::optional(files);
    uint64_t total = 0;
    fs::recursive_directory_iterator it(folder, ec), end;
    if (ec) return {};
    for (; it != end; it.increment(ec)) {
        if (ec) return {};
        std::error_code one;
        if (it->is_symlink(one) || !it->is_regular_file(one)) continue;
        LocalFile file;
        file.path = it->path();
        file.relative = text(file.path.lexically_relative(folder));
        file.bytes = it->file_size(one);
        if (one) return {};
        file.time = fileTime(file.path);
        total += file.bytes;
        files.push_back(std::move(file));
        if (files.size() > max_files || total > max_bytes) return {};
    }
    if (ec) return {};
    std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) { return a.relative < b.relative; });
    return files;
}

std::string fingerprint(const std::vector<LocalFile>& files) {
    if (files.empty()) return {};
    std::string all;
    for (const auto& file : files) all += file.relative + '\n' + std::to_string(file.bytes) + '\n' + std::to_string(file.time) + '\n';
    return hashing::bytesHex(hashing::Algorithm::sha256, {reinterpret_cast<const uint8_t*>(all.data()), all.size()});
}

namespace {
// "- Cloud save date: 2026-12-26 18:03:11" (UTC, as Legendary prints both) after the label.
int64_t dateAfter(std::string_view line, std::string_view label) {
    const auto at = line.find(label);
    if (at == line.npos) return 0;
    int y = 0, mo = 0, d = 0, h = 0, mi = 0, s = 0;
    const std::string value(line.substr(at + label.size()));
    if (std::sscanf(value.c_str(), " %4d-%2d-%2d %2d:%2d:%2d", &y, &mo, &d, &h, &mi, &s) != 6) return 0;
    const std::chrono::year_month_day day{std::chrono::year(y), std::chrono::month(static_cast<unsigned>(mo)), std::chrono::day(static_cast<unsigned>(d))};
    if (!day.ok()) return 0;
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::sys_days(day).time_since_epoch()).count() + h * 3600 + mi * 60 + s;
}
bool said(const std::vector<std::string>& lines, std::string_view text) {
    return std::any_of(lines.begin(), lines.end(), [&](const auto& line) { return line.find(text) != line.npos; });
}
// Legendary itself calls two saves within a minute the same.
bool sameTime(int64_t a, int64_t b) { return std::abs(a - b) < 60; }
}

EpicProbe epicProbe(const std::vector<std::string>& lines) {
    using S = EpicProbe::State;
    EpicProbe probe;
    if (said(lines, "Login failed!")) { probe.state = S::unreachable; return probe; }
    for (const auto& line : lines) {
        if (const auto date = dateAfter(line, "Cloud save date:")) probe.cloud = date;
        if (const auto date = dateAfter(line, "Local save date:")) probe.local = date;
    }
    if (said(lines, "No cloud or local savegame found")) probe.state = S::none;
    else if (said(lines, "is up to date, skipping")) probe.state = S::same;
    else if (said(lines, "Cloud save for ") && probe.cloud) probe.state = S::cloud_newer;
    else if (said(lines, "Local save for ") && probe.local) probe.state = S::local_newer;
    else if (!said(lines, "Checking \"") && said(lines, "remote save game(s)")) probe.state = S::unsupported;
    return probe;
}

Step epicStep(const EpicProbe& probe, const std::optional<EpicState>& before, std::string_view print, Side side) {
    using S = EpicProbe::State;
    if (probe.state == S::none) return Step::nothing;
    if (probe.state == S::same) return side == Side::automatic && before && before->fingerprint != print && !print.empty() ? Step::upload : Step::nothing;
    // One side has nothing: it takes the other's, whatever was asked. Nothing is ever deleted for an empty side.
    if (!probe.cloud) return print.empty() ? Step::nothing : Step::upload;
    if (!probe.local || print.empty()) return Step::download;
    if (side != Side::automatic) return side == Side::cloud ? Step::download : Step::upload;
    if (!before) return Step::conflict; // Both have saves and nobody knows which is the player's.
    const bool here = before->fingerprint != print, there = !sameTime(before->cloud, probe.cloud);
    return here && there ? Step::conflict : here ? Step::upload : there ? Step::download : Step::nothing;
}

std::optional<EpicState> readEpicState(const fs::path& file, std::string_view account) {
    std::istringstream lines(file_io::readText(file, 4096));
    std::string head;
    EpicState state;
    if (!std::getline(lines, head) || head != "launchme-epic-saves-1" || !std::getline(lines, state.account) || state.account.empty() || (!account.empty() && state.account != account) ||
        !std::getline(lines, state.fingerprint) || !(lines >> state.cloud)) return {};
    return state;
}
bool writeEpicState(const fs::path& file, const EpicState& state) {
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    return atomic_file::write(file, "launchme-epic-saves-1\n" + state.account + '\n' + state.fingerprint + '\n' + std::to_string(state.cloud) + '\n');
}

Result syncEpic(const std::string& app, const std::string& account, std::string_view location, const EpicRequest& request, const Legendary& run, const Cancel& cancel) {
    if (location.empty() || !epic::identifier(account)) return {Outcome::unsupported};
    const auto folder = epicLocation(location, request.folders, account);
    if (folder.empty()) return {Outcome::unsupported};
    auto files = localFiles(folder);
    if (!files) return {Outcome::failed};
    const auto id = text_encoding::wideLenient(app), path = folder.wstring();
    const auto asked = run({L"-y", L"sync-saves", L"--skip-upload", L"--skip-download", L"--save-path", path, id});
    if (cancel()) return {Outcome::cancelled};
    if (!asked) return {Outcome::unreachable};
    const auto probe = epicProbe(*asked);
    using S = EpicProbe::State;
    if (probe.state == S::unsupported) return {Outcome::unsupported};
    if (probe.state == S::unreachable) return {Outcome::unreachable};
    if (probe.state == S::failed) return {Outcome::failed};
    int64_t newest = 0;
    for (const auto& file : *files) newest = std::max(newest, file.time);
    const auto print = fingerprint(*files);
    if (!files->empty() && print.empty()) return {Outcome::failed};
    // Per-user save paths have independent baselines. A shared directory must retain
    // the last writer's identity even if the player changes accounts.
    auto state_file = request.state;
    const bool separate = lowered(location).find("{epicid}") != std::string::npos;
    if (separate) state_file += "." + account;
    auto before = readEpicState(state_file, {});
    if (separate && !before) before = readEpicState(request.state, account); // Legacy baseline.
    if (before && before->account != account) {
        // Never seed another account's empty cloud with this player's saves.
        if (!print.empty() && (!probe.cloud || !probe.local)) return {Outcome::failed};
        before.reset(); // With two versions, request an explicit choice.
    }
    const auto step = epicStep(probe, before, print, request.side);
    const auto revision = account + ':' + print + ':' + std::to_string(probe.cloud);
    if (step == Step::conflict || (!request.expected_revision.empty() && request.expected_revision != revision)) {
        if (!probe.cloud || !probe.local || print.empty()) return {Outcome::failed};
        return {Outcome::conflict, 0, probe.cloud, newest, revision};
    }
    if (step == Step::nothing) {
        if (probe.state != S::none) writeEpicState(state_file, {account, print, probe.cloud ? probe.cloud : newest});
        return {Outcome::synced};
    }
    if (step == Step::upload) {
        const auto sent = run({L"-y", L"sync-saves", L"--skip-download", L"--force-upload", L"--save-path", path, id});
        if (!sent) return {cancel() ? Outcome::cancelled : Outcome::failed};
        if (!said(*sent, "Uploading local savegame") || said(*sent, "ERROR") || said(*sent, "CRITICAL")) return {Outcome::failed};
        // Legendary names the cloud's save by the newest file's time.
        writeEpicState(state_file, {account, print, newest});
        return {Outcome::uploaded, static_cast<uint32_t>(files->size())};
    }
    // Legendary clears the folder before it downloads: a copy first, and the copy back when anything went wrong.
    if (!files->empty() && (!request.safety.backup || !request.safety.backup({folder}))) return {Outcome::failed};
    if (cancel()) return {Outcome::cancelled};
    std::error_code ec;
    fs::create_directories(folder, ec);
    if (ec) return {Outcome::failed};
    const auto received = run({L"-y", L"sync-saves", L"--skip-upload", L"--force-download", L"--save-path", path, id});
    const auto after = localFiles(folder);
    if (!received || !said(*received, "Downloading remote savegame") || said(*received, "ERROR") || said(*received, "CRITICAL") || !after || after->empty()) {
        if (!files->empty() && request.safety.undo) request.safety.undo();
        return {cancel() ? Outcome::cancelled : Outcome::failed};
    }
    writeEpicState(state_file, {account, fingerprint(*after), probe.cloud});
    return {Outcome::downloaded, static_cast<uint32_t>(after->size())};
}
}
