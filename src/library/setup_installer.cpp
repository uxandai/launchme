#include "setup_installer.hpp"
#include "drm_free.hpp"
#include "../platform/ascii_text.hpp"
#include "../platform/command_line.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <cwctype>
#include <fstream>
#include <vector>

namespace setup_installer {
namespace {

constexpr size_t sniff_limit = 8u * 1024u * 1024u;
constexpr int max_scan_depth = 6;

std::string lowerUtf8(std::wstring_view s) {
    return ascii_text::lower(text_encoding::utf8Lenient(s));
}

bool containsNeedle(const uint8_t* data, size_t size, std::string_view needle) {
    if (needle.empty() || size < needle.size()) return false;
    const auto* begin = data;
    const auto* end = data + size;
    const auto* n_begin = reinterpret_cast<const uint8_t*>(needle.data());
    const auto* n_end = n_begin + needle.size();
    return std::search(begin, end, n_begin, n_end) != end;
}

std::string normKey(const std::filesystem::path& p) {
    std::string k = text_encoding::utf8Lenient(p.lexically_normal().wstring());
#ifdef _WIN32
    k = ascii_text::lower(k);
#endif
    return k;
}

uint64_t entryStamp(const std::filesystem::directory_entry& e) {
    std::error_code ec;
    const auto t = e.last_write_time(ec);
    if (ec) return 0;
    return static_cast<uint64_t>(t.time_since_epoch().count());
}

bool isWindowsSystemFolder(std::string_view lower_path) {
    return lower_path.find("/windows/") != std::string_view::npos ||
           lower_path.find("\\windows\\") != std::string_view::npos ||
           lower_path.find("/common files/") != std::string_view::npos ||
           lower_path.find("\\common files\\") != std::string_view::npos ||
           lower_path.find("/internet explorer/") != std::string_view::npos ||
           lower_path.find("\\internet explorer\\") != std::string_view::npos;
}

} // namespace

bool isIgnoredHelperName(std::wstring_view filename) {
    const std::string base = lowerUtf8(filename);
    if (base.empty()) return true;
    constexpr std::string_view prefixes[] = {
        "unins", "vcredist", "vc_redist", "dxsetup", "dxwebsetup", "ue4prereq", "ueprereq",
        "dotnet", "ndp4", "oalinst", "openal", "physx", "directx", "crashreport", "unitycrash",
        "cefsharp", "qtwebengine", "webhelper", "steamwebhelper", "vc_runtime", "xnafx", "redist"
    };
    for (const auto p : prefixes) {
        if (base.starts_with(p)) return true;
    }
    constexpr std::string_view tokens[] = {
        "uninstall", "crashhandler", "crashreporter", "crashreportclient", "bugsplat", "bsndrpt",
        "senddmp", "cleanup", "redist", "prereq", "activationui", "eac_launcher", "easyanticheat_setup",
        "battleye_install", "install_battleye", "pbsvc", "firewall", "dxdiag", "notepad"
    };
    for (const auto t : tokens) {
        if (base.find(t) != std::string::npos) return true;
    }
    return false;
}

Kind classifyBytes(std::wstring_view filename, const uint8_t* data, size_t size) {
    if (isIgnoredHelperName(filename) || !data || size < 4) return Kind::none;
    const std::string low = lowerUtf8(filename);
    if (low.ends_with(".msi")) {
        if (size >= 4 && data[0] == 0xD0 && data[1] == 0xCF && data[2] == 0x11 && data[3] == 0xE0)
            return Kind::msi;
        return Kind::none;
    }
    if (!low.ends_with(".exe")) return Kind::none;
    if (data[0] != 'M' || data[1] != 'Z') return Kind::none;
    if (containsNeedle(data, size, "Inno Setup")) return Kind::inno;
    if (containsNeedle(data, size, "NullsoftInst") || containsNeedle(data, size, "Nullsoft.NSIS")) return Kind::nsis;
    return Kind::generic_exe;
}

Kind detect(const std::filesystem::path& file) {
    if (file.empty() || isIgnoredHelperName(file.filename().wstring())) return Kind::none;
    std::ifstream in(file, std::ios::binary);
    if (!in) return Kind::none;
    std::vector<uint8_t> head(sniff_limit);
    in.read(reinterpret_cast<char*>(head.data()), static_cast<std::streamsize>(head.size()));
    const auto read_n = static_cast<size_t>(in.gcount());
    head.resize(read_n);
    return classifyBytes(file.filename().wstring(), head.data(), head.size());
}

std::wstring windowsPath(const std::filesystem::path& path, bool wine_mode) {
    std::wstring text = path.lexically_normal().wstring();
    std::replace(text.begin(), text.end(), L'/', L'\\');
    if (wine_mode && !text.empty() && text.front() == L'\\') return L"Z:" + text;
    return text;
}

Command buildCommand(Kind kind, const std::filesystem::path& installer_file,
                     const std::filesystem::path& target_dir, bool silent, bool wine_mode) {
    const std::wstring win_file = windowsPath(installer_file, wine_mode);
    const std::wstring win_dir = target_dir.empty() ? std::wstring{} : windowsPath(target_dir, wine_mode);
    Command cmd;
    if (kind == Kind::msi) {
        cmd.program = L"msiexec.exe";
        cmd.arguments = L"/i " + command_line::quoteArgument(win_file);
        if (silent) cmd.arguments += L" /qn /norestart";
        if (!win_dir.empty()) cmd.arguments += L" TARGETDIR=" + command_line::quoteArgument(win_dir);
        return cmd;
    }
    cmd.program = win_file;
    if (kind == Kind::inno) {
        if (silent) cmd.arguments = L"/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /SP-";
        if (!win_dir.empty()) {
            if (!cmd.arguments.empty()) cmd.arguments += L" ";
            cmd.arguments += L"/DIR=" + command_line::quoteArgument(win_dir);
        }
    } else if (kind == Kind::nsis) {
        if (silent) cmd.arguments = L"/S";
        if (!win_dir.empty()) {
            if (!cmd.arguments.empty()) cmd.arguments += L" ";
            // NSIS requires /D= to be the last argument and unquoted.
            cmd.arguments += L"/D=" + win_dir;
        }
    }
    return cmd;
}

Snapshot captureSnapshot(const std::vector<std::filesystem::path>& roots) {
    Snapshot snap;
    for (const auto& root : roots) {
        std::error_code ec;
        if (root.empty() || !std::filesystem::is_directory(root, ec)) continue;
        std::filesystem::recursive_directory_iterator it(root, std::filesystem::directory_options::skip_permission_denied, ec);
        std::filesystem::recursive_directory_iterator end;
        for (; !ec && it != end; it.increment(ec)) {
            if (it.depth() > max_scan_depth) { it.disable_recursion_pending(); continue; }
            if (!it->is_regular_file(ec)) continue;
            const auto ext = lowerUtf8(it->path().extension().wstring());
            if (ext != ".exe") continue;
            const auto sz = it->file_size(ec);
            snap.emplace(normKey(it->path()), SnapshotEntry{ec ? 0 : sz, entryStamp(*it)});
        }
    }
    return snap;
}

std::vector<Candidate> rankNewExecutables(const Snapshot& before,
                                          const std::vector<std::filesystem::path>& roots,
                                          const std::filesystem::path& installer_file) {
    std::vector<Candidate> out;
    const std::string installer_key = installer_file.empty() ? std::string{} : normKey(installer_file);
    const std::string inferred_low = lowerUtf8(inferTitleFromInstaller(installer_file));

    for (const auto& root : roots) {
        std::error_code ec;
        if (root.empty() || !std::filesystem::is_directory(root, ec)) continue;
        std::filesystem::recursive_directory_iterator it(root, std::filesystem::directory_options::skip_permission_denied, ec);
        std::filesystem::recursive_directory_iterator end;
        for (; !ec && it != end; it.increment(ec)) {
            if (it.depth() > max_scan_depth) { it.disable_recursion_pending(); continue; }
            if (!it->is_regular_file(ec)) continue;
            const auto& p = it->path();
            if (lowerUtf8(p.extension().wstring()) != ".exe") continue;
            const std::string key = normKey(p);
            if (!installer_key.empty() && key == installer_key) continue;
            if (isWindowsSystemFolder(lowerUtf8(p.wstring()))) continue;
            if (isIgnoredHelperName(p.filename().wstring())) continue;

            const uint64_t sz = it->file_size(ec);
            const uint64_t stamp = entryStamp(*it);
            if (const auto prev = before.find(key); prev != before.end() && prev->second.bytes == sz && prev->second.mtime == stamp) {
                continue; // Unchanged file that already existed before running the installer.
            }

            int score = 100;
            const std::string stem = lowerUtf8(p.stem().wstring());
            const std::string parent = lowerUtf8(p.parent_path().filename().wstring());
            if (stem.find("setup") != std::string::npos || stem.find("install") != std::string::npos) score -= 90;
            if (stem.find("config") != std::string::npos || stem.find("settings") != std::string::npos ||
                stem.find("updater") != std::string::npos || stem.find("benchmark") != std::string::npos) score -= 45;
            if (stem.find("launcher") != std::string::npos) score -= 12;
            if (stem.find("-win64-shipping") != std::string::npos) score += 35;
            if (!parent.empty() && (stem.find(parent) != std::string::npos || parent.find(stem) != std::string::npos)) score += 30;
            if (!inferred_low.empty() && stem.size() >= 3 && inferred_low.find(stem) != std::string::npos) score += 25;
            score -= it.depth() * 6;
            if (sz >= 5ull * 1024 * 1024) score += 20;
            else if (sz >= 1024ull * 1024) score += 10;
            else if (sz < 128ull * 1024) score -= 20;

            std::error_code rel_ec;
            const auto rel = std::filesystem::relative(p, root, rel_ec);
            Candidate c;
            c.executable = p;
            c.relative_label = rel_ec ? p.filename().wstring() : rel.wstring();
            const auto clean = drm_free::cleanTitle(p.parent_path().filename().wstring());
            c.inferred_title = !clean.text.empty() ? clean.text : drm_free::cleanTitle(p.stem().wstring()).text;
            c.bytes = sz;
            c.score = score;
            out.push_back(std::move(c));
        }
    }

    std::sort(out.begin(), out.end(), [](const Candidate& a, const Candidate& b) {
        if (a.score != b.score) return a.score > b.score;
        return a.bytes > b.bytes;
    });
    return out;
}

std::wstring inferTitleFromInstaller(const std::filesystem::path& installer_file) {
    if (installer_file.empty()) return {};
    const std::string stem = lowerUtf8(installer_file.stem().wstring());
    if (stem == "setup" || stem == "install" || stem == "installer" || stem.starts_with("setup_") || stem.starts_with("setup-")) {
        const auto parent = installer_file.parent_path().filename().wstring();
        if (!parent.empty()) return drm_free::cleanTitle(parent).text;
    }
    return drm_free::cleanTitle(installer_file.stem().wstring()).text;
}

} // namespace setup_installer
