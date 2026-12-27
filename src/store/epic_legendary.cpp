#include "epic_legendary.hpp"
#include "../platform/unix_descriptors.hpp"
#include "../platform/file_io.hpp"
#include "../platform/hashing.hpp"
#include "../platform/unicode_text.hpp"
#include "../net/http_download.hpp"
#include "../net/url_encoding.hpp"
#include "../net/limit_tunnel.hpp"
#include "../i18n/i18n.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/command_line.hpp"
#include "../platform/text_encoding.hpp"
#ifdef _WIN32
#include <Windows.h>
#include <bcrypt.h>
#include <sddl.h>
#include <shellapi.h>
#else
#include "../platform/process_spawn.hpp"
#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
extern char** environ;
#endif
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <map>

namespace epic {
namespace {
using text_encoding::wide;
using text_encoding::utf8;
#ifdef _WIN32
struct Handle {
    HANDLE h = nullptr;
    explicit Handle(HANDLE value = nullptr) : h(value) {}
    ~Handle() { if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    explicit operator bool() const { return h && h != INVALID_HANDLE_VALUE; }
};
// The profile's launchme.lock, held while Legendary works in it.
Handle lockProfile(const std::filesystem::path& profile) {
    return Handle(CreateFileW((profile / L"launchme.lock").c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
}
#else
struct ProfileLock {
    atomic_file::ExclusiveLock lock;
    explicit operator bool() const { return lock.locked(); }
};
ProfileLock lockProfile(const std::filesystem::path& profile) { return ProfileLock{atomic_file::ExclusiveLock(profile / L"launchme.lock")}; }
#endif
std::string field(const json::Value& v, const char* key) { const auto p = v.get(key); return p ? p->stringOr() : std::string{}; }
bool flag(const json::Value& v, const char* key) { const auto p = v.get(key); return p && p->type == json::Value::Type::boolean && p->flag; }
std::string readText(const std::filesystem::path& p, size_t limit = 8 * 1024 * 1024) {
    std::ifstream f(p, std::ios::binary | std::ios::ate); if (!f || f.tellg() < 0 || f.tellg() > static_cast<std::streamoff>(limit)) return {};
    std::string text(static_cast<size_t>(f.tellg()), '\0'); f.seekg(0);
    return f.read(text.data(), static_cast<std::streamsize>(text.size())) ? text : std::string{};
}
bool regular(const std::filesystem::path& p) { return file_io::isFile(p); }
std::filesystem::path childPath(const std::filesystem::path& root, std::wstring_view relative) {
    const std::filesystem::path part(relative);
    if (!root.is_absolute() || part.empty() || part.is_absolute() || part.has_root_name()) return {};
    for (const auto& segment : part) if (segment == L".." || segment.wstring().find(L':') != std::wstring::npos) return {};
    const auto full = root / part;
    // A reparse point must not redirect an executable outside the selected installation.
    std::error_code ec;
    const auto canonical_root = std::filesystem::weakly_canonical(root, ec); if (ec) return {};
    const auto canonical = std::filesystem::weakly_canonical(full, ec); if (ec) return {};
    auto r = canonical_root.begin(), p = canonical.begin();
    for (; r != canonical_root.end(); ++r, ++p) if (p == canonical.end() || !unicode_text::equalIgnoreCase(r->wstring(), p->wstring())) return {};
    return full;
}
#ifndef _WIN32
// Only this user may enter the folder (0700); no ACLs needed.
bool privateDirectory(const std::filesystem::path& p) {
    std::error_code ec; std::filesystem::create_directories(p, ec); if (ec) return false;
    std::filesystem::permissions(p, std::filesystem::perms::owner_all, std::filesystem::perm_options::replace, ec);
    return !ec;
}
// As the Windows run below: stdout collected (8 MiB at most), stderr passed on line by line, the
// helper and everything it started killed on cancellation.
// A download keeps to the player's speed limit, set while it starts.
std::unique_ptr<LimitTunnel> limited(const std::vector<std::wstring>& args) {
    return args.size() > 1 && (args[1] == L"install" || args[1] == L"repair") ? LimitTunnel::wanted() : nullptr;
}
ProcessResult run(const std::filesystem::path& exe, const std::filesystem::path& profile, const std::vector<std::wstring>& args,
                  const Cancel& cancel, const std::function<void(std::string_view)>& line = {}) {
    if (cancel()) return {};
    int out[2]{-1, -1}, err[2]{-1, -1};
    struct Pipes { int* fds[2]; ~Pipes() { for (auto* pair : fds) for (int i = 0; i < 2; ++i) if (pair[i] >= 0) ::close(pair[i]); } } pipes{{out, err}};
    if (!unix_descriptors::pipe(out) || !unix_descriptors::pipe(err)) return {};
    std::vector<std::string> environment;
    for (char** entry = environ; *entry; ++entry) {
        const std::string_view text(*entry);
        const auto key = text.substr(0, text.find('='));
        if (key != "LEGENDARY_CONFIG_PATH" && key != "PYTHONIOENCODING" && key != "LEGENDARY_WRAPPER_EXE") environment.emplace_back(text);
    }
    environment.push_back("LEGENDARY_CONFIG_PATH=" + profile.string());
    environment.push_back("PYTHONIOENCODING=utf-8");
    const auto tunnel = limited(args);
    if (tunnel) environment.push_back("HTTPS_PROXY=" + tunnel->proxy());
    std::vector<std::string> command{exe.string()};
    for (const auto& arg : args) command.push_back(text_encoding::utf8Lenient(arg));
    process_spawn::Options options;
    options.directory = profile; options.session = true; options.output = out[1]; options.error = err[1]; options.environment = &environment;
    pid_t pid = 0;
    if (process_spawn::spawn(command, options, pid) != 0) return {};
    ::close(out[1]); out[1] = -1; ::close(err[1]); err[1] = -1;
    ProcessResult result; std::string pending; bool overflow = false, data = false;
    const auto consume = [&](bool output, const char* data, size_t size) {
        if (output) {
            if (result.output.size() + size > 8 * 1024 * 1024) overflow = true;
            else result.output.append(data, size);
        } else if (line) {
            pending.append(data, size);
            for (size_t end; (end = pending.find_first_of("\r\n")) != pending.npos;) {
                line(std::string_view(pending).substr(0, end)); pending.erase(0, end + 1);
            }
            if (pending.size() > 65536) pending.clear();
        }
    };
    // Reads what is there now; false once both pipes are closed.
    const auto drain = [&](int timeout) {
        pollfd fds[2]{{out[0], POLLIN, 0}, {err[0], POLLIN, 0}};
        if (::poll(fds, 2, timeout) < 0) return errno == EINTR;
        bool open = false;
        for (int i = 0; i < 2; ++i) {
            int& fd = i ? err[0] : out[0];
            if (fd < 0) continue;
            if (fds[i].revents & (POLLIN | POLLHUP | POLLERR)) {
                char buffer[16384];
                const ssize_t got = ::read(fd, buffer, sizeof(buffer));
                if (got > 0) { data = true; consume(i == 0, buffer, static_cast<size_t>(got)); }
                else if (got == 0 || errno != EINTR) { ::close(fd); fd = -1; continue; }
            }
            open = true;
        }
        return open;
    };
    std::optional<int> code;
    for (bool open = true;;) {
        if (open) open = drain(40);
        if (cancel() || overflow) { process_spawn::killGroup(pid); return {}; }
        if (!code) code = process_spawn::waitExit(pid, std::chrono::milliseconds(open ? 0 : 40));
        if (code && !open) break;
        // A helper it left running may keep the pipes open: read what is left, then stop.
        if (code) { do { data = false; drain(0); } while (data); break; }
    }
    if (line && !pending.empty()) line(pending);
    result.ok = !overflow && *code == 0 && !cancel(); return result;
}
#else
bool privateDirectory(const std::filesystem::path& p) {
    std::error_code ec; std::filesystem::create_directories(p, ec); if (ec) return false;
    Handle token; if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token.h)) return false;
    DWORD size = 0; GetTokenInformation(token.h, TokenUser, nullptr, 0, &size);
    std::vector<uint8_t> bytes(size); if (!GetTokenInformation(token.h, TokenUser, bytes.data(), size, &size)) return false;
    LPWSTR sid = nullptr; if (!ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(bytes.data())->User.Sid, &sid)) return false;
    const auto sddl = L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;" + std::wstring(sid) + L")"; LocalFree(sid);
    PSECURITY_DESCRIPTOR sd = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &sd, nullptr)) return false;
    const bool ok = SetFileSecurityW(p.c_str(), DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION, sd) != FALSE;
    LocalFree(sd); return ok;
}
#endif
bool sha256(const std::filesystem::path& path, std::string_view expected, const Cancel& cancel) {
    const auto digest = hashing::fileHex(hashing::Algorithm::sha256, path, cancel);
    return !digest.empty() && !cancel() && digest == expected;
}
#ifdef _WIN32
std::unique_ptr<LimitTunnel> limited(const std::vector<std::wstring>& args) {
    return args.size() > 1 && (args[1] == L"install" || args[1] == L"repair") ? LimitTunnel::wanted() : nullptr;
}
ProcessResult run(const std::filesystem::path& exe, const std::filesystem::path& profile, const std::vector<std::wstring>& args,
                  const Cancel& cancel, const std::function<void(std::string_view)>& line = {}) {
    if (cancel()) return {};
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    Handle out_read, out_write, err_read, err_write;
    if (!CreatePipe(&out_read.h, &out_write.h, &sa, 0) || !CreatePipe(&err_read.h, &err_write.h, &sa, 0)) return {};
    SetHandleInformation(out_read.h, HANDLE_FLAG_INHERIT, 0); SetHandleInformation(err_read.h, HANDLE_FLAG_INHERIT, 0);
    Handle input(CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr)); if (!input) return {};
    std::map<std::wstring, std::wstring> env;
    auto original = GetEnvironmentStringsW(); if (!original) return {};
    for (const wchar_t* p = original; *p; p += wcslen(p) + 1) {
        std::wstring entry(p); const auto pos = entry.find(L'=', 1); if (pos == entry.npos) continue;
        auto key = entry.substr(0, pos); std::transform(key.begin(), key.end(), key.begin(), towupper);
        if (key != L"LEGENDARY_CONFIG_PATH" && key != L"PYTHONIOENCODING" && key != L"LEGENDARY_WRAPPER_EXE") env[key] = entry.substr(pos + 1);
    }
    FreeEnvironmentStringsW(original);
    env[L"LEGENDARY_CONFIG_PATH"] = profile.wstring(); env[L"PYTHONIOENCODING"] = L"utf-8";
    const auto tunnel = limited(args);
    if (tunnel) env[L"HTTPS_PROXY"] = wide(tunnel->proxy());
    std::vector<wchar_t> environment;
    for (const auto& [key, value] : env) { const auto entry = key + L'=' + value; environment.insert(environment.end(), entry.begin(), entry.end()); environment.push_back(0); }
    environment.push_back(0);
    std::wstring command = quoteArgument(exe.wstring()); for (const auto& arg : args) command += L' ' + quoteArgument(arg);
    STARTUPINFOEXW start{}; start.StartupInfo.cb = sizeof(start); start.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    start.StartupInfo.hStdInput = input.h; start.StartupInfo.hStdOutput = out_write.h; start.StartupInfo.hStdError = err_write.h;
    SIZE_T size = 0; InitializeProcThreadAttributeList(nullptr, 1, 0, &size); std::vector<uint8_t> attributes(size);
    start.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.data());
    if (!InitializeProcThreadAttributeList(start.lpAttributeList, 1, 0, &size)) return {};
    HANDLE handles[]{input.h, out_write.h, err_write.h};
    const bool attr_ok = UpdateProcThreadAttribute(start.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, handles, sizeof(handles), nullptr, nullptr) != FALSE;
    Handle job(CreateJobObjectW(nullptr, nullptr)); JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    PROCESS_INFORMATION pi{};
    const bool created = attr_ok && job && SetInformationJobObject(job.h, JobObjectExtendedLimitInformation, &limits, sizeof(limits)) &&
        CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT,
                       environment.data(), profile.c_str(), &start.StartupInfo, &pi);
    DeleteProcThreadAttributeList(start.lpAttributeList);
    if (!created) return {};
    Handle process(pi.hProcess), thread(pi.hThread);
    if (!AssignProcessToJobObject(job.h, process.h)) { TerminateProcess(process.h, 1); WaitForSingleObject(process.h, INFINITE); return {}; }
    CloseHandle(out_write.h); out_write.h = nullptr; CloseHandle(err_write.h); err_write.h = nullptr;
    ResumeThread(thread.h);
    ProcessResult result; std::string pending; bool overflow = false;
    const auto drain = [&](HANDLE pipe, bool output) {
        for (;;) {
            DWORD available = 0, received = 0; if (!PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr) || !available) break;
            char buffer[16384]; if (!ReadFile(pipe, buffer, std::min<DWORD>(available, sizeof(buffer)), &received, nullptr) || !received) break;
            if (output) {
                if (result.output.size() + received > 8 * 1024 * 1024) overflow = true;
                else result.output.append(buffer, received);
            } else if (line) {
                pending.append(buffer, received);
                for (size_t end; (end = pending.find_first_of("\r\n")) != pending.npos;) {
                    line(std::string_view(pending).substr(0, end)); pending.erase(0, end + 1);
                }
                if (pending.size() > 65536) pending.clear();
            }
        }
    };
    while (true) {
        drain(out_read.h, true); drain(err_read.h, false);
        if (cancel() || overflow) { TerminateJobObject(job.h, 1); WaitForSingleObject(process.h, 5000); return {}; }
        if (WaitForSingleObject(process.h, 40) == WAIT_OBJECT_0) break;
    }
    drain(out_read.h, true); drain(err_read.h, false); if (line && !pending.empty()) line(pending);
    DWORD exit = 1; GetExitCodeProcess(process.h, &exit); result.ok = !overflow && exit == 0 && !cancel(); return result;
}
#endif
class Credentials {
    std::filesystem::path profile_;
public:
    explicit Credentials(std::filesystem::path profile) : profile_(std::move(profile)) {}
    bool write(const Tokens& t) { auto text = sessionJson(t, false); const auto ok = atomic_file::write(profile_ / L"user.json", text); SecureZeroMemory(text.data(), text.size()); return ok; }
    ~Credentials() {
        std::error_code ec;
        // The helper never receives a refresh token. Clear its short-lived bearer
        // and account-derived lists, including after timeout/cancellation/error.
        for (const auto* name : {L"user.json", L"user.json.lock", L"assets.json", L"entitlements.json", L"achievements.json", L"aliases.json"}) std::filesystem::remove(profile_ / name, ec);
    }
};
// Legendary's settings in Launchme's own profile; with a game's chosen tags, which its `verify` reads there
// (without them it calls every part left out a missing file).
bool configure(const std::filesystem::path& profile, const std::string& app = {}, const std::vector<std::string>& tags = {}) {
    std::string text = "[Legendary]\ndisable_update_check = true\ndisable_update_notice = true\ndisable_auto_aliasing = true\negl_sync = false\n";
    if (!tags.empty()) {
        text += "\n[" + app + "]\ninstall_tags = ";
        for (size_t i = 0; i < tags.size(); ++i) text += (i ? "," : "") + tags[i];
        text += '\n';
    }
    return atomic_file::write(profile / L"config.ini", text);
}
std::filesystem::path extrasMark(const std::filesystem::path& root, const std::string& app) {
    return root / L"installed" / L"epic" / (key_codec::encode(app) + ".extras");
}
// The tags an installed game was installed with, sorted; none: all of its files.
std::vector<std::string> installTags(const json::Value& item) {
    std::vector<std::string> tags;
    if (const auto* list = item.get("install_tags"); list && list->type == json::Value::Type::array)
        for (const auto& tag : list->elements) if (auto text = tag.stringOr(); extraTag(text)) tags.push_back(std::move(text));
    std::sort(tags.begin(), tags.end());
    return tags;
}
// The DLC installed into a game's folder.
std::vector<std::string> installedDlc(const json::Value& installed, const std::string& app) {
    std::vector<std::string> found;
    const auto* game = installed.get(app);
    const auto folder = game ? field(*game, "install_path") : std::string{};
    if (folder.empty()) return found;
    for (const auto& [id, item] : installed.properties)
        if (id != app && identifier(id) && flag(item, "is_dlc") && field(item, "install_path") == folder) found.push_back(id);
    std::sort(found.begin(), found.end());
    return found;
}
// Legendary deletes the files without a tag and those whose tags it wrote down. A game installed whole has
// none written down, so its tagged files would stay on the disk: all of the build's tags are named first.
void writeAllTags(const std::filesystem::path& exe, const std::filesystem::path& profile, const std::string& app, const LegendaryOperations& operations, const Cancel& cancel) {
    const auto file = profile / L"installed.json";
    auto installed = json::parse(readText(file));
    const auto item = installed ? installed->properties.find(app) : decltype(installed->properties.end()){};
    if (!installed || item == installed->properties.end() || !installTags(item->second).empty()) return;
    const auto platform = field(item->second, "platform");
    const auto proc = operations.invoke(exe, profile, {L"info", wide(app), L"--offline", L"--json", L"--platform", platform == "Mac" ? L"Mac" : L"Windows"}, cancel, {});
    const auto info = proc.ok ? json::parse(proc.output) : std::nullopt;
    const auto* manifest = info ? info->get("manifest") : nullptr;
    const auto* tags = manifest ? manifest->get("install_tags") : nullptr;
    if (!tags || tags->type != json::Value::Type::array || tags->elements.size() < 2) return;
    item->second.properties["install_tags"] = *tags;
    atomic_file::write(file, json::serialize(*installed));
}
class LegendaryRunner final : public Runner {
    std::filesystem::path root_, profile_;
    LegendaryOperations operations_;
    Result setup(std::filesystem::path& exe, const Cancel& cancel) {
        if (!privateDirectory(profile_)) return {Failure::storage};
        // Private Launchme profile: never read/import a Legendary, Heroic or EGL login.
        if (!configure(profile_)) return {Failure::storage};
        exe = operations_.prepare(root_, cancel); return exe.empty() ? Result{Failure::helper} : Result{};
    }
    // The published names of a game's tags ("Fortnite": which of them are the game, which are textures).
    std::string names(const std::string& app, GameSystem system, const Cancel& cancel) {
        const auto name = app + (system == GameSystem::mac ? "_Mac" : "");
        const auto kept = root_ / L"epic" / L"extras" / (key_codec::encode(name) + ".json");
        auto text = operations_.fetch && !cancel() ? operations_.fetch(L"https://api.legendary.gl/v1/sdl/" + url_encoding::component(std::string_view(name)) + L".json") : std::string{};
        const auto list = text.empty() ? std::nullopt : json::parse(text);
        if (list && list->type == json::Value::Type::object) { atomic_file::write(kept, text); return text; }
        return readText(kept, 2 * 1024 * 1024);
    }
    // What of this game is optional. The profile is locked and the login written.
    Result ask(const std::filesystem::path& exe, const std::string& app, GameSystem system, const Cancel& cancel, Extras& out) {
        const auto proc = operations_.invoke(exe, profile_, {L"info", wide(app), L"--json", L"--platform", system == GameSystem::mac ? L"Mac" : L"Windows"}, cancel, {});
        if (!proc.ok) return {cancel() ? Failure::cancelled : Failure::helper};
        const auto installed = json::parse(readText(profile_ / L"installed.json"));
        const auto* here = installed ? &*installed : nullptr;
        auto found = readExtras(proc.output, {}, here, app, {});
        if (!found) return {Failure::invalid};
        if (found->sizes.size() > 1) { // It has tags: worth asking what they are called.
            const auto language = text_encoding::utf8(std::wstring(i18n::localeName()).substr(0, 2));
            if (auto named = readExtras(proc.output, names(app, system, cancel), here, app, language)) found = std::move(named);
        }
        out = std::move(*found);
        atomic_file::write(extrasMark(root_, app), out.items.empty() ? "0" : "1"); // Whether its menu offers Dodatki.
        return {};
    }
public:
    LegendaryRunner(std::filesystem::path root, LegendaryOperations operations) : root_(std::move(root)), profile_(root_ / L"epic" / L"legendary"), operations_(std::move(operations)) {}
    void cleanup() override {
        auto lock = lockProfile(profile_);
        if (lock) { Credentials credentials(profile_); }
    }
    Result install(const Tokens& t, const Game& game, const gog::InstallRequest& request, const Cancel& cancel, const gog::InstallProgress& progress) override {
        if (!game.epic_partner.empty()) return {Failure::unsupported};
        if (!identifier(game.source_id) || !request.install_directory.is_absolute()) return {Failure::invalid};
        std::filesystem::path exe; auto result = setup(exe, cancel); if (!result) return result;
        auto lock = lockProfile(profile_); if (!lock) return {Failure::storage};
        Credentials credentials(profile_); if (!credentials.write(t)) return {Failure::storage};
        const auto app = wide(game.source_id);
        const auto marker = root_ / L"installed" / L"epic" / (key_codec::encode(game.source_id) + ".path");
        const auto installed = json::parse(readText(profile_ / L"installed.json"));
        // Only its extras change: the game stays installed whatever becomes of them.
        auto owner = marker; owner.replace_extension(".owner");
        const auto previous_owner = regular(marker) ? readText(owner, 128) : std::string{};
        const bool extras_only = request.extras_only && request.extras && installed && installed->get(game.source_id) && regular(marker);
        std::error_code ec; if (!extras_only) std::filesystem::remove(marker, ec);
        const auto* before = installed ? installed->get(game.source_id) : nullptr;
        const bool repair = before && !extras_only;
        const std::wstring platform = request.system == GameSystem::mac ? L"Mac" : L"Windows";
        // The game's optional parts: the player's choice; else an installed game keeps what it has, and a
        // new one gets the usual ones (not Fortnite's 60 GB of extra textures).
        const auto old_tags = before ? installTags(*before) : std::vector<std::string>{};
        const auto old_dlc = installed ? installedDlc(*installed, game.source_id) : std::vector<std::string>{};
        auto extras = request.extras;
        if (!extras && before) extras = gog::ExtrasChoice{old_tags, old_dlc};
        if (!extras) {
            progress(gog::InstallState::loading, 0, 0);
            if (Extras usual; ask(exe, game.source_id, request.system, cancel, usual)) extras = extrasChoice(usual);
            if (cancel()) return {Failure::cancelled};
        }
        if (!extras) extras.emplace();
        if (!std::all_of(extras->tags.begin(), extras->tags.end(), extraTag) || !std::all_of(extras->dlc.begin(), extras->dlc.end(), identifier)) return {Failure::invalid};
        if (!configure(profile_, game.source_id, extras->tags)) return {Failure::storage}; // `verify` reads the tags there.
        std::vector<std::wstring> args{L"-y", repair ? L"repair" : L"install", app, L"--base-path", request.install_directory.parent_path().wstring(),
            L"--game-folder", request.install_directory.filename().wstring(), L"--platform", platform, L"--skip-dlcs"};
        if (extras->tags.empty()) args.push_back(L"--disable-sdl");
        else for (const auto& tag : extras->tags) args.push_back(L"--install-tag=" + wide(tag));
        if (repair) args.push_back(L"--repair-and-update");
        progress(gog::InstallState::downloading, 0, 0);
        DownloadLines lines;
        auto proc = operations_.invoke(exe, profile_, args, cancel, [&](auto line) { if (lines.feed(line)) progress(gog::InstallState::downloading, lines.done(), lines.total()); });
        if (!proc.ok) return {cancel() ? Failure::cancelled : Failure::helper};
        // DLC of their own: the chosen ones in, the others out.
        bool dlc_ok = true;
        for (const auto& dlc : old_dlc) if (std::find(extras->dlc.begin(), extras->dlc.end(), dlc) == extras->dlc.end()) {
            writeAllTags(exe, profile_, dlc, operations_, cancel);
            operations_.invoke(exe, profile_, {L"-y", L"uninstall", wide(dlc)}, cancel, {});
            if (cancel()) return {Failure::cancelled};
        }
        for (const auto& dlc : extras->dlc) {
            DownloadLines own;
            progress(gog::InstallState::downloading, 0, 0);
            proc = operations_.invoke(exe, profile_, {L"-y", L"install", wide(dlc), L"--platform", platform, L"--skip-dlcs"}, cancel,
                [&](auto line) { if (own.feed(line)) progress(gog::InstallState::downloading, own.done(), own.total()); });
            if (cancel()) return {Failure::cancelled};
            const auto now = json::parse(readText(profile_ / L"installed.json"));
            dlc_ok = dlc_ok && proc.ok && now && now->get(dlc);
        }
        // Parts only taken away: nothing new to check.
        if (extras_only && dlc_ok && (old_tags.empty() || std::includes(old_tags.begin(), old_tags.end(), extras->tags.begin(), extras->tags.end()))) return {};
        // Legendary may exit 0 after a failed child download. A full verification
        // and valid executable are required before our local installation marker.
        progress(gog::InstallState::verifying, 0, 0); bool verified = false;
        proc = operations_.invoke(exe, profile_, {L"-y", L"verify", app}, cancel, [&](auto line) { if (line.find("Verification finished successfully.") != line.npos) verified = true; });
        const auto data = json::parse(readText(profile_ / L"installed.json")); const auto item = data ? data->get(game.source_id) : nullptr;
        if (!proc.ok || !verified || !item || flag(*item, "needs_verification") || flag(*item, "is_preloaded")) return {Failure::invalid};
        const std::filesystem::path dir(wide(field(*item, "install_path")));
        const auto executable = childPath(dir, wide(field(*item, "executable")));
        if (!regular(executable)) return {Failure::invalid};
        if (const auto prereq = item->get("prereq_info"); prereq && !extras_only && !flag(*prereq, "installed")) {
            const auto path = childPath(dir, wide(field(*prereq, "path")));
            if (!path.empty() && regular(path)) {
                if (cancel()) return {Failure::cancelled};
                progress(gog::InstallState::installing, 0, 0);
                const auto arguments = wide(field(*prereq, "args"));
#ifdef _WIN32
                SHELLEXECUTEINFOW info{sizeof(info)}; info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
                info.hwnd = reinterpret_cast<HWND>(request.owner_window); info.lpFile = path.c_str(); info.lpParameters = arguments.c_str();
                const auto cwd = path.parent_path(); info.lpDirectory = cwd.c_str(); info.nShow = SW_SHOWNORMAL;
                if (!ShellExecuteExW(&info)) return {Failure::helper};
                Handle process(info.hProcess); if (!process) return {Failure::helper};
                while (WaitForSingleObject(process.h, 100) == WAIT_TIMEOUT) if (cancel()) return {Failure::cancelled};
                DWORD code = 1; GetExitCodeProcess(process.h, &code); if (code != 0 && code != 3010) return {Failure::helper};
#else
                // Windows redistributables: only Wine or Proton could run them, as they do the game.
                (void)arguments;
#endif
            } else if (!field(*prereq, "path").empty()) return {Failure::invalid};
        }
        if (cancel()) return {Failure::cancelled};
        if (!identifier(previous_owner) && !atomic_file::write(owner, t.account)) return {Failure::storage};
        if (!atomic_file::write(marker, utf8(dir.wstring()))) return {Failure::storage};
        return dlc_ok ? Result{} : Result{Failure::helper}; // The game can be played; Ponów asks for its DLC again.
    }
    Result extras(const Tokens& t, const Game& game, GameSystem system, Extras& out, const Cancel& cancel, const std::function<void(const Extras&)>& early) override {
        if (!game.epic_partner.empty() || !identifier(game.source_id)) return {Failure::unsupported};
        std::filesystem::path exe; auto result = setup(exe, cancel); if (!result) return result;
        auto lock = lockProfile(profile_); if (!lock) return {Failure::storage};
        Credentials credentials(profile_); if (!credentials.write(t)) return {Failure::storage};
        result = ask(exe, game.source_id, system, cancel, out);
        if (!result) return result;
        // A DLC's size is only in its own build: a few seconds for each, so the list itself does not wait.
        const auto unknown = [](const Extra& item) { return item.dlc && !item.disk; };
        if (std::none_of(out.items.begin(), out.items.end(), unknown)) return {};
        if (early) early(out);
        constexpr int most = 24;
        int asked = 0;
        for (auto& item : out.items) {
            if (!unknown(item) || asked++ >= most) continue;
            if (cancel()) return {Failure::cancelled};
            const auto proc = operations_.invoke(exe, profile_, {L"info", wide(item.id), L"--json", L"--platform", system == GameSystem::mac ? L"Mac" : L"Windows"}, cancel, {});
            if (proc.ok) readDlcSize(proc.output, item);
        }
        return {};
    }
    Result launch(const Tokens& t, const Game& game, GameAction& action, const Cancel& cancel, bool offline) override {
        if (!game.epic_managed || !identifier(game.source_id)) return {Failure::unsupported};
        std::filesystem::path exe; auto result = setup(exe, cancel); if (!result) return result;
        auto lock = lockProfile(profile_); if (!lock) return {Failure::storage};
        Credentials credentials(profile_); if (!credentials.write(t)) return {Failure::storage};
        const auto installed = json::parse(readText(profile_ / L"installed.json")); const auto item = installed ? installed->get(game.source_id) : nullptr;
        if (!item || (offline && !flag(*item, "can_run_offline"))) return {Failure::offline};
        std::vector<std::wstring> args{L"launch", wide(game.source_id), L"--json", L"--skip-version-check"};
#ifndef _WIN32
        args.push_back(L"--no-wine"); // Launchme starts a Windows game in Wine or Proton itself, with the game's own options.
#endif
        if (offline) args.push_back(L"--offline");
        auto proc = operations_.invoke(exe, profile_, args, cancel, {});
        const auto parsed = proc.ok ? json::parse(proc.output) : std::nullopt;
        const auto next = parsed ? launchAction(*parsed, game.install_directory) : std::nullopt;
        SecureZeroMemory(proc.output.data(), proc.output.size());
        if (!next) return {Failure::helper};
        action = *next; return {};
    }
    cloud_saves::Result saves(const Tokens& t, const Game& game, const cloud_saves::EpicRequest& request, const Cancel& cancel) override {
        using cloud_saves::Outcome;
        if (!game.epic_managed || !identifier(game.source_id)) return {Outcome::unsupported};
        std::filesystem::path exe; if (!setup(exe, cancel)) return {cancel() ? Outcome::cancelled : Outcome::unreachable};
        auto lock = lockProfile(profile_); if (!lock) return {Outcome::unreachable};
        // Where its saves lie, as Epic says in the game's metadata.
        const auto metadata = json::parse(readText(profile_ / L"metadata" / (game.source_id + ".json")), 8 * 1024 * 1024);
        const auto* about = metadata ? metadata->get("metadata") : nullptr;
        const auto* attributes = about ? about->get("customAttributes") : nullptr;
        const auto* folder = attributes ? attributes->get(request.folders.windows ? "CloudSaveFolder" : "CloudSaveFolder_MAC") : nullptr;
        const auto location = folder ? field(*folder, "value") : std::string{};
        if (location.empty()) return {Outcome::unsupported};
        Credentials credentials(profile_); if (!credentials.write(t)) return {Outcome::failed};
        return cloud_saves::syncEpic(game.source_id, t.account, location, request, [&](const std::vector<std::wstring>& args) -> std::optional<std::vector<std::string>> {
            std::vector<std::string> lines;
            const auto proc = operations_.invoke(exe, profile_, args, cancel, [&](std::string_view line) { if (lines.size() < 10000) lines.emplace_back(line); });
            if (!proc.ok) return {};
            return lines;
        }, cancel);
    }
};
}
std::wstring quoteArgument(std::wstring_view text) {
    return command_line::quoteArgument(text);
}
std::optional<unsigned> downloadPercent(std::string_view line) {
    const auto begin = line.find("Progress: "); if (begin == line.npos) return {};
    line.remove_prefix(begin + 10); const auto end = line.find('%'); if (end == line.npos || end > 7) return {};
    const auto value = std::string(line.substr(0, end)); char* tail = nullptr; const double percent = strtod(value.c_str(), &tail);
    if (tail != value.c_str() + value.size() || !std::isfinite(percent) || percent < 0 || percent > 100) return {};
    return static_cast<unsigned>(std::round(percent * 100));
}
namespace {
// "<label>1234.56 MiB" anywhere in the line.
std::optional<uint64_t> mebibytes(std::string_view line, std::string_view label) {
    const auto begin = line.find(label); if (begin == line.npos) return {};
    line.remove_prefix(begin + label.size()); const auto end = line.find(" MiB"); if (end == line.npos || !end || end > 16) return {};
    const auto value = std::string(line.substr(0, end)); char* tail = nullptr; const double size = strtod(value.c_str(), &tail);
    if (tail != value.c_str() + value.size() || !std::isfinite(size) || size < 0 || size > 1e9) return {};
    return static_cast<uint64_t>(size * 1024 * 1024);
}
}
bool DownloadLines::feed(std::string_view line) {
    if (const auto size = mebibytes(line, "Download size: ")) { total_ = *size; done_ = 0; return true; }
    if (const auto bytes = mebibytes(line, "Downloaded: ")) { done_ = *bytes; return total_ != 0; }
    if (const auto percent = downloadPercent(line)) { percent_ = *percent; return !total_; }
    return false;
}
std::optional<GameAction> launchAction(const json::Value& json, const std::filesystem::path& install) {
    if (wide(field(json, "game_directory")) != install.wstring() || !field(json, "pre_launch_command").empty()) return {};
    const auto executable = childPath(install, wide(field(json, "game_executable")));
    if (!regular(executable)) return {};
    if (const auto command = json.get("launch_command"); command && !command->elements.empty()) return {};
    if (const auto env = json.get("environment"); env && !env->properties.empty()) return {};
    GameAction action{executable.wstring(), {}, executable.parent_path(), ActionKind::play};
    for (const auto name : {"game_parameters", "user_parameters", "egl_parameters"}) {
        const auto args = json.get(name); if (!args || args->type != json::Value::Type::array) return {};
        for (const auto& arg : args->elements) {
            if (arg.type != json::Value::Type::string || arg.text.find('\0') != arg.text.npos) return {};
            if (!action.arguments.empty()) action.arguments += L' ';
            auto text = wide(arg.text);
            // shlex(posix=False) preserves enclosing quotes in manifest args.
            if (text.size() >= 2 && text.front() == L'"' && text.back() == L'"') text = text.substr(1, text.size() - 2);
            action.arguments += quoteArgument(text);
            if (action.arguments.size() > 30000) return {};
        }
    }
    return action;
}
std::filesystem::path prepareLegendary(const std::filesystem::path& root, const Cancel& cancel) {
#ifdef _WIN32
    constexpr auto digest = "6be77857dc0a6dd33ea7442ce8b5291944ec6da53757f81ca95b57ce794baf5b";
    const auto bin = root / L"tools" / L"legendary-0.21.1.exe";
    constexpr auto url = L"https://github.com/legendary-gl/legendary/releases/download/0.21.1/legendary_windows_x64.exe";
    constexpr uint64_t bytes = 17654404;
#elif defined(__APPLE__) && defined(__aarch64__)
    constexpr auto digest = "d87978321dba9cb731fab40c72f0a30bed55baca8b5341ab21024c5733cd837e";
    const auto bin = root / L"tools" / L"legendary-0.21.1";
    constexpr auto url = L"https://github.com/legendary-gl/legendary/releases/download/0.21.1/legendary_macOS_arm64";
    constexpr uint64_t bytes = 15275984;
#elif defined(__APPLE__)
    constexpr auto digest = "3dfab50277284b5bb0104f8710e4ff1d9ff00c992e44f5843fd0c977c5cc99c4";
    const auto bin = root / L"tools" / L"legendary-0.21.1";
    constexpr auto url = L"https://github.com/legendary-gl/legendary/releases/download/0.21.1/legendary_macOS_x64";
    constexpr uint64_t bytes = 15566864;
#elif defined(__aarch64__)
    constexpr auto digest = "e901cb52ada10d5cef6ffb2a0985099958124457bfb455a571023d1e042143d9";
    const auto bin = root / L"tools" / L"legendary-0.21.1";
    constexpr auto url = L"https://github.com/legendary-gl/legendary/releases/download/0.21.1/legendary_linux_arm64";
    constexpr uint64_t bytes = 2999455;
#else
    constexpr auto digest = "dbed33bbe96031e65858233e4badf0a1d401bb6cb0cc995d1237cf3a0c826a45";
    const auto bin = root / L"tools" / L"legendary-0.21.1";
    constexpr auto url = L"https://github.com/legendary-gl/legendary/releases/download/0.21.1/legendary_linux_x64";
    constexpr uint64_t bytes = 3093622;
#endif
    if (regular(bin) && sha256(bin, digest, cancel)) {
#ifndef _WIN32
        std::error_code mode; std::filesystem::permissions(bin, std::filesystem::perms::owner_all, std::filesystem::perm_options::replace, mode);
        if (mode) return {};
#endif
        return bin;
    }
    if (cancel()) return {};
    std::error_code ec; std::filesystem::create_directories(bin.parent_path(), ec); if (ec) return {};
    const auto part = bin.wstring() + L".part";
    const auto error = httpDownload(url, part, bytes, cancel, [](auto) {},
        [](std::wstring_view url) { return url.starts_with(L"https://github.com/legendary-gl/legendary/releases/download/0.21.1/") || url.starts_with(L"https://release-assets.githubusercontent.com/"); });
    if (error != DownloadError::none || cancel()) return {};
    if (!sha256(part, digest, cancel)) { if (!cancel()) std::filesystem::remove(part, ec); return {}; }
#ifdef _WIN32
    if (!MoveFileExW(part.c_str(), bin.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return {};
#else
    std::filesystem::permissions(part, std::filesystem::perms::owner_all, std::filesystem::perm_options::replace, ec);
    if (ec || !atomic_file::replace(part, bin)) return {};
#endif
    return bin;
}
namespace {
// Legendary's platforms this system can start: Windows' everywhere (Wine, Proton), macOS' own on a Mac.
bool hostBuild(std::string_view platform) {
    return platform == "Windows" || (hostGameSystem() == GameSystem::mac && platform == "Mac");
}
}
std::vector<Game> installedGames(const std::filesystem::path& root) {
    const auto profile = root / L"epic" / L"legendary";
    std::vector<Game> games;
    const auto json = json::parse(readText(profile / L"installed.json")); if (!json || json->type != json::Value::Type::object) return games;
    for (const auto& [id, item] : json->properties) {
        if (!identifier(id) || field(item, "app_name") != id || flag(item, "is_dlc") || flag(item, "needs_verification") || flag(item, "is_preloaded") || !hostBuild(field(item, "platform"))) continue;
        const auto marker = root / L"installed" / L"epic" / (key_codec::encode(id) + ".path");
        const std::filesystem::path dir(wide(field(item, "install_path")));
        if (readText(marker, 32768) != utf8(dir.wstring())) continue;
        const auto executable = childPath(dir, wide(field(item, "executable"))); if (!regular(executable)) continue;
        Game g; g.kind = GameKind::store; g.source = GameSource::epic; g.source_id = id; g.epic_managed = true;
        g.name = text_encoding::wideLenient(field(item, "title")); if (g.name.empty()) continue;
        g.install_directory = dir; g.executable = executable; g.manifest_path = marker;
        auto owner = marker; owner.replace_extension(".owner");
        if (auto player = readText(owner, 128); identifier(player)) g.epic_installer = std::move(player);
        g.extras = readText(extrasMark(root, id), 16) != "0"; // Not asked yet: it may have some.
        if (const auto* sz = item.get("install_size"); sz && sz->type == json::Value::Type::number && sz->numeric > 0)
            g.size_bytes = static_cast<uint64_t>(sz->numeric);
        g.play_action = {executable.wstring(), {}, executable.parent_path(), ActionKind::play};
        games.push_back(std::move(g));
    }
    return games;
}
std::map<std::string, std::string> installedVersions(const std::filesystem::path& root, GameSystem system) {
    std::map<std::string, std::string> versions;
    const auto json = json::parse(readText(root / L"epic" / L"legendary" / L"installed.json")); if (!json || json->type != json::Value::Type::object) return versions;
    for (const auto& [id, item] : json->properties) {
        // The games installedGames() lists: Launchme's own installations, not a DLC or a preload.
        if (!identifier(id) || field(item, "app_name") != id || flag(item, "is_dlc") || flag(item, "needs_verification") || flag(item, "is_preloaded") || !hostBuild(field(item, "platform"))) continue;
        const auto marker = root / L"installed" / L"epic" / (key_codec::encode(id) + ".path");
        if (readText(marker, 32768) != utf8(std::filesystem::path(wide(field(item, "install_path"))).wstring())) continue;
        if ((field(item, "platform") == "Mac") != (system == GameSystem::mac)) continue;
        if (auto version = field(item, "version"); !version.empty() && version.size() <= 256) versions.emplace(id, std::move(version));
    }
    return versions;
}
bool uninstallManaged(const std::filesystem::path& root, const Game& game, const Cancel& cancel) { return uninstallManaged(root, game, cancel, {prepareLegendary, run, {}}); }
bool uninstallManaged(const std::filesystem::path& root, const Game& game, const Cancel& cancel, const LegendaryOperations& operations) {
    if (!game.epic_managed || !identifier(game.source_id)) return false;
    const auto profile = root / L"epic" / L"legendary";
    const auto exe = operations.prepare(root, cancel);
    if (exe.empty() || cancel()) return false;
    auto lock = lockProfile(profile);
    if (!lock) return false;
    const auto marker = root / L"installed" / L"epic" / (key_codec::encode(game.source_id) + ".path");
    const auto installed = json::parse(readText(profile / L"installed.json"));
    const auto* item = installed ? installed->get(game.source_id) : nullptr;
    if (!item) return false;
    const std::filesystem::path folder(wide(field(*item, "install_path")));
    // Legendary removes the files and its installed.json entry; no login is needed for that. Without one it
    // does not know the game's DLC either: they go first, each on its own.
    auto apps = installedDlc(*installed, game.source_id);
    apps.push_back(game.source_id);
    for (const auto& app : apps) {
        writeAllTags(exe, profile, app, operations, cancel);
        if (cancel() || !operations.invoke(exe, profile, {L"-y", L"uninstall", wide(app)}, cancel, {}).ok) return false;
    }
    const auto left = json::parse(readText(profile / L"installed.json"));
    if (left && left->get(game.source_id)) return false;
    std::error_code ec;
    // What the game wrote there itself (logs, shaders). Only the folder Launchme made for it: "Epic-" and its name.
    const bool own = folder.is_absolute() && folder.filename() == std::filesystem::path(L"Epic-" + wide(game.source_id)) && folder == std::filesystem::path(wide(readText(marker, 32768)));
    if (own && std::filesystem::exists(folder, ec)) std::filesystem::remove_all(folder, ec);
    const bool gone = !own || !std::filesystem::exists(folder, ec);
    std::filesystem::remove(marker, ec);
    auto owner = marker; owner.replace_extension(".owner");
    std::filesystem::remove(owner, ec);
    std::filesystem::remove(extrasMark(root, game.source_id), ec);
    return gone; // Files something still holds open: said, so that the player can look.
}
std::unique_ptr<Runner> makeRunner(const std::filesystem::path& root, LegendaryOperations operations) { return std::make_unique<LegendaryRunner>(root, std::move(operations)); }
std::unique_ptr<Runner> makeRunner(const std::filesystem::path& root) {
    return makeRunner(root, {prepareLegendary, run, [](const std::wstring& url) {
        const auto answer = httpGet(url, {}, 1024 * 1024);
        return answer.status == 200 && !answer.truncated ? std::string(answer.body.begin(), answer.body.end()) : std::string{};
    }});
}
}
