#include "game_shortcuts.hpp"
#include "text_encoding.hpp"

#ifdef _WIN32
#include <Windows.h>
#include <objbase.h> // CoInitializeEx (Windows.h leaves COM out under WIN32_LEAN_AND_MEAN).
#include <shlobj.h>
#include <shobjidl.h>
#include <wrl/client.h>
#else
#include "file_listing.hpp"
#include "process_spawn.hpp"
#include "system.hpp"
#include "../library/mac_build.hpp"
#include "../library/xdg_paths.hpp"
#include <sys/stat.h>
#endif

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <sstream>
#include <vector>

namespace game_shortcuts {
namespace {
std::wstring hex(const std::string& bytes) {
    static constexpr wchar_t digits[] = L"0123456789abcdef";
    std::wstring text;
    for (const unsigned char c : bytes) { text += digits[c >> 4]; text += digits[c & 15]; }
    return text;
}

uint32_t fnv(std::string_view text) {
    uint32_t hash = 2166136261u;
    for (const unsigned char c : text) { hash ^= c; hash *= 16777619u; }
    return hash;
}
} // namespace

std::wstring arguments(const std::string& key) { return L"--jump=launch:" + hex(key); }

bool address(std::wstring_view target) {
    if (target.starts_with(L"shell:")) return true;
    const auto colon = target.find(L"://");
    return colon != std::wstring_view::npos && colon > 1 && std::all_of(target.begin(), target.begin() + static_cast<ptrdiff_t>(colon), [](wchar_t c) {
        return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') || c == L'.' || c == L'-' || c == L'+';
    });
}

std::string slug(const std::string& key) {
    std::string text;
    for (const unsigned char c : key) {
        if (std::isalnum(c)) text += static_cast<char>(std::tolower(c));
        else if (!text.empty() && text.back() != '-') text += '-';
        if (text.size() >= 60) break;
    }
    while (!text.empty() && text.back() == '-') text.pop_back();
    char suffix[12]{};
    std::snprintf(suffix, sizeof suffix, "%08x", fnv(key));
    return (text.empty() ? std::string("game") : text) + "-" + suffix;
}

#ifdef _WIN32
using Microsoft::WRL::ComPtr;

namespace {
// The calling thread's COM, for the shell's link objects (the UI thread already has it).
struct Com {
    HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ~Com() { if (SUCCEEDED(result)) CoUninitialize(); }
};

std::filesystem::path knownPath(REFKNOWNFOLDERID id) {
    PWSTR raw = nullptr;
    std::filesystem::path path;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DEFAULT, nullptr, &raw)) && raw) path = raw;
    CoTaskMemFree(raw);
    return path;
}

// A title as a file name: no characters Windows refuses, no trailing dots or spaces.
std::wstring fileName(const std::wstring& title) {
    std::wstring name;
    for (const wchar_t c : title) name += (c < 32 || std::wstring_view(L"<>:\"/\\|?*").find(c) != std::wstring_view::npos) ? L' ' : c;
    while (!name.empty() && (name.back() == L' ' || name.back() == L'.')) name.pop_back();
    while (!name.empty() && name.front() == L' ') name.erase(name.begin());
    if (name.size() > 120) name.resize(120);
    return name.empty() ? std::wstring(L"Game") : name;
}

// The name it gets, else the one beside it when a shortcut that is not Launchme's has the name.
std::vector<std::filesystem::path> candidates(Place place, const std::wstring& title) {
    const auto base = folder(place);
    if (base.empty()) return {};
    const auto name = fileName(title);
    return {base / (name + L".lnk"), base / (name + L" (launchme).lnk")};
}

// The end of the description of every shortcut Launchme makes: whose it is, whatever it starts.
std::wstring markOf(const std::string& key) {
    wchar_t text[32]{};
    std::swprintf(text, std::size(text), L"(launchme %08x)", fnv(key));
    return text;
}

bool ours(const std::filesystem::path& file, const std::string& key) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(file, ec)) return false;
    ComPtr<IShellLinkW> link;
    ComPtr<IPersistFile> persist;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(link.GetAddressOf()))) ||
        FAILED(link.As(&persist)) || FAILED(persist->Load(file.c_str(), STGM_READ))) return false;
    wchar_t buffer[INFOTIPSIZE]{};
    if (SUCCEEDED(link->GetArguments(buffer, static_cast<int>(std::size(buffer)))) && arguments(key) == buffer) return true;
    return SUCCEEDED(link->GetDescription(buffer, static_cast<int>(std::size(buffer)))) && std::wstring_view(buffer).ends_with(markOf(key));
}
} // namespace

std::filesystem::path folder(Place place) { return knownPath(place == Place::desktop ? FOLDERID_Desktop : FOLDERID_Programs); }

std::filesystem::path find(Place place, const std::string& key, const std::wstring& title) {
    const Com com;
    for (const auto& file : candidates(place, title)) if (ours(file, key)) return file;
    return {};
}

std::filesystem::path create(Place place, const Shortcut& shortcut) {
    const Com com;
    const auto names = candidates(place, shortcut.title);
    std::filesystem::path target;
    std::error_code ec;
    for (const auto& file : names) if (ours(file, shortcut.key)) { target = file; break; }
    if (target.empty()) for (const auto& file : names) if (!std::filesystem::exists(file, ec)) { target = file; break; }
    if (target.empty() || shortcut.program.empty()) return {};
    std::filesystem::create_directories(target.parent_path(), ec);
    ComPtr<IShellLinkW> link;
    ComPtr<IPersistFile> persist;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(link.GetAddressOf()))) || FAILED(link.As(&persist))) return {};
    const auto& direct = shortcut.direct;
    if (direct.target.empty()) {
        link->SetPath(shortcut.program.c_str());
        link->SetArguments(arguments(shortcut.key).c_str());
        link->SetWorkingDirectory(shortcut.program.parent_path().c_str());
    } else if (address(direct.target)) {
        // A link's target is a file: Explorer opens the address with the program registered for it.
        wchar_t windows[MAX_PATH]{};
        GetWindowsDirectoryW(windows, MAX_PATH);
        link->SetPath((std::filesystem::path(windows) / L"explorer.exe").c_str());
        link->SetArguments((L"\"" + direct.target + L"\"").c_str());
    } else {
        const std::filesystem::path program(direct.target);
        link->SetPath(program.c_str());
        link->SetArguments(direct.arguments.c_str());
        link->SetWorkingDirectory((direct.directory.empty() ? program.parent_path() : direct.directory).c_str());
    }
    link->SetDescription((shortcut.title.substr(0, 200) + L" " + markOf(shortcut.key)).c_str());
    link->SetIconLocation((shortcut.icon.empty() ? shortcut.program : shortcut.icon).c_str(), 0);
    if (FAILED(persist->Save(target.c_str(), TRUE))) return {};
    SHChangeNotify(SHCNE_CREATE, SHCNF_PATHW | SHCNF_FLUSHNOWAIT, target.c_str(), nullptr);
    return target;
}

bool remove(Place place, const std::string& key, const std::wstring& title) {
    const auto file = find(place, key, title);
    if (file.empty()) return true;
    if (!DeleteFileW(file.c_str())) return false;
    SHChangeNotify(SHCNE_DELETE, SHCNF_PATHW | SHCNF_FLUSHNOWAIT, file.c_str(), nullptr);
    return true;
}

#else

namespace {
std::string utf8(const std::wstring& text) { return text_encoding::utf8Lenient(text); }

std::string read(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// Written beside, then moved over it: never a half-written file.
bool write(const std::filesystem::path& file, const std::string& text, mode_t mode) {
    const auto part = file.string() + ".part";
    {
        std::ofstream out(part, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out << text;
        if (!out.flush()) return false;
    }
    ::chmod(part.c_str(), mode);
    std::error_code ec;
    std::filesystem::rename(part, file, ec);
    if (ec) std::filesystem::remove(part, ec);
    return !ec;
}

// What a direct shortcut starts, as separate words: the system's opener for an address, else the program.
std::vector<std::string> directCommand(const Shortcut::Direct& direct) {
    const auto target = utf8(direct.target);
    std::vector<std::string> words;
#ifdef __APPLE__
    if (address(direct.target)) return {"/usr/bin/open", target};
    if (std::filesystem::path(target).extension() == ".app") words = {"/usr/bin/open", target, "--args"};
    else words = {target};
#else
    if (address(direct.target)) return {"xdg-open", target};
    words = {target};
#endif
    for (auto& argument : process_spawn::splitArguments(utf8(direct.arguments))) words.push_back(std::move(argument));
    return words;
}

#ifdef __APPLE__
// One application per game, <Title>.app: Finder, Launchpad and the Dock know nothing else. It holds a
// script that starts Launchme; its Info.plist says whose it is.
constexpr std::string_view key_entry = "LaunchmeGame";

std::string xml(const std::string& text) {
    std::string result;
    for (const char c : text) {
        if (c == '&') result += "&amp;";
        else if (c == '<') result += "&lt;";
        else if (c == '>') result += "&gt;";
        else if (static_cast<unsigned char>(c) >= 32) result += c;
    }
    return result;
}

bool ours(const std::filesystem::path& bundle, const std::string& key) {
    return !bundle.empty() && mac_build::property(bundle, key_entry) == utf8(hex(key));
}

// A name Finder can show: no separators, no leading dot.
std::filesystem::path nameOf(const Shortcut& shortcut) {
    std::wstring name;
    for (const wchar_t c : shortcut.title.substr(0, 80)) if (c >= 32) name += c == L'/' || c == L':' || c == L'\\' ? L'-' : c;
    while (!name.empty() && (name.back() == L' ' || name.back() == L'.')) name.pop_back();
    while (!name.empty() && (name.front() == L' ' || name.front() == L'.')) name.erase(name.begin());
    return std::filesystem::path(name.empty() ? L"Launchme " + text_encoding::wideLenient(slug(shortcut.key)) : name);
}

// An .icns holding the one 256x256 PNG.
std::string icnsOf(const std::string& png) {
    const auto big = [](size_t value) { return std::string{static_cast<char>(value >> 24), static_cast<char>(value >> 16), static_cast<char>(value >> 8), static_cast<char>(value)}; };
    return "icns" + big(png.size() + 16) + "ic08" + big(png.size() + 8) + png;
}
} // namespace

std::filesystem::path folder(Place place) {
    if (place == Place::desktop) return file_listing::knownFolder(file_listing::Known::desktop);
    const auto home = xdg_paths::home();
    return home.empty() ? home : home / "Applications"; // The user's own; Launchpad and Spotlight read it too.
}

std::filesystem::path find(Place place, const std::string& key, const std::wstring& title) {
    const auto base = folder(place);
    if (base.empty()) return {};
    if (const auto usual = base / (nameOf({title, key, {}, {}, {}}).string() + ".app"); ours(usual, key)) return usual;
    std::error_code ec; // Renamed, or the game was.
    int seen = 0;
    for (std::filesystem::directory_iterator item(base, std::filesystem::directory_options::skip_permission_denied, ec), end; !ec && item != end && ++seen <= 2000; item.increment(ec))
        if (item->path().extension() == ".app" && ours(item->path(), key)) return item->path();
    return {};
}

std::filesystem::path create(Place place, const Shortcut& shortcut) {
    const auto base = folder(place);
    if (base.empty() || shortcut.program.empty()) return {};
    std::error_code ec;
    auto bundle = find(place, shortcut.key, shortcut.title);
    const auto name = nameOf(shortcut).string();
    for (int number = 1; bundle.empty() && number < 100; ++number) // Someone else's application of that name: kept.
        if (auto free = base / (name + (number == 1 ? "" : " " + std::to_string(number)) + ".app"); !std::filesystem::exists(std::filesystem::symlink_status(free, ec))) bundle = free;
    if (bundle.empty()) return {};
    const auto contents = bundle / "Contents";
    std::filesystem::create_directories(contents / "MacOS", ec);
    std::filesystem::create_directories(contents / "Resources", ec);
    const auto png = shortcut.icon.empty() ? std::string{} : read(shortcut.icon);
    const bool icon = png.starts_with("\x89PNG") && write(contents / "Resources" / "game.icns", icnsOf(png), 0644);
    const auto entry = [](std::string_view key, const std::string& value) { return "  <key>" + std::string(key) + "</key><string>" + xml(value) + "</string>\n"; };
    std::string plist = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n<plist version=\"1.0\"><dict>\n";
    plist += entry("CFBundleExecutable", "play") + entry("CFBundleIdentifier", "app.launchme.game." + slug(shortcut.key)) + entry("CFBundleName", utf8(shortcut.title));
    plist += entry("CFBundlePackageType", "APPL") + entry("CFBundleVersion", "1") + entry("CFBundleShortVersionString", "1.0") + entry("LSApplicationCategoryType", "public.app-category.games");
    if (icon) plist += entry("CFBundleIconFile", "game");
    plist += entry(key_entry, utf8(hex(shortcut.key))) + "  <key>LSUIElement</key><true/>\n</dict></plist>\n"; // The script itself needs no place in the Dock.
    std::string script = "#!/bin/sh\n";
    if (shortcut.direct.target.empty()) script += "exec " + process_spawn::shellQuote(shortcut.program.string()) + " " + utf8(arguments(shortcut.key)) + "\n";
    else {
        if (!shortcut.direct.directory.empty()) script += "cd " + process_spawn::shellQuote(shortcut.direct.directory.string()) + " || exit 1\n";
        script += "exec";
        for (const auto& word : directCommand(shortcut.direct)) script += " " + process_spawn::shellQuote(word);
        script += "\n";
    }
    if (!write(contents / "MacOS" / "play", script, 0755) || !write(contents / "Info.plist", plist, 0644)) return {};
    std::filesystem::last_write_time(bundle, std::filesystem::file_time_type::clock::now(), ec); // Finder reads the icon again.
    return bundle;
}

bool remove(Place place, const std::string& key, const std::wstring& title) {
    const auto bundle = find(place, key, title);
    if (bundle.empty()) return true;
    std::error_code ec;
    return std::filesystem::remove_all(bundle, ec) != static_cast<std::uintmax_t>(-1);
}

#else
// One .desktop file per game: launchme-<slug>.desktop.
std::filesystem::path fileOf(Place place, const std::string& key) {
    const auto base = folder(place);
    return base.empty() ? base : base / ("launchme-" + slug(key) + ".desktop");
}

bool ours(const std::filesystem::path& file, const std::string& key) {
    if (file.empty()) return false;
    const auto text = read(file);
    return text.find("\nX-Launchme-Game=" + utf8(hex(key)) + "\n") != std::string::npos;
}

// A value of the Desktop Entry spec: one line, its backslashes escaped.
std::string value(const std::string& text) {
    std::string result;
    for (const char c : text) {
        if (c == '\n' || c == '\r' || c == '\t') result += ' ';
        else if (c == '\\') result += "\\\\";
        else result += c;
    }
    return result;
}

// An Exec argument: quoted, with ", `, $ and \ escaped, then as a value (\ doubled again); % as %%.
std::string execArgument(const std::string& text) {
    std::string quoted = "\"";
    for (const char c : text) {
        if (c == '"' || c == '`' || c == '$' || c == '\\') quoted += '\\';
        quoted += c;
    }
    quoted += '"';
    std::string result;
    for (const char c : quoted) {
        if (c == '\\') result += "\\\\";
        else if (c == '%') result += "%%";
        else result += c;
    }
    return result;
}

} // namespace

std::filesystem::path folder(Place place) {
    if (place == Place::desktop) return file_listing::knownFolder(file_listing::Known::desktop);
    const auto data = xdg_paths::dataHome();
    return data.empty() ? data : data / "applications";
}

std::filesystem::path find(Place place, const std::string& key, const std::wstring&) {
    const auto file = fileOf(place, key);
    return ours(file, key) ? file : std::filesystem::path{};
}

std::filesystem::path create(Place place, const Shortcut& shortcut) {
    const auto file = fileOf(place, shortcut.key);
    if (file.empty() || shortcut.program.empty()) return {};
    std::error_code ec;
    if (std::filesystem::exists(file, ec) && !ours(file, shortcut.key)) return {}; // Someone else's file: kept.
    std::filesystem::create_directories(file.parent_path(), ec);
    std::string text = "[Desktop Entry]\nType=Application\nVersion=1.0\n";
    text += "Name=" + value(utf8(shortcut.title)) + "\n";
    text += "Comment=Launchme\n";
    if (shortcut.direct.target.empty()) text += "Exec=" + execArgument(shortcut.program.string()) + " " + utf8(arguments(shortcut.key)) + "\n";
    else {
        text += "Exec=";
        bool first = true;
        for (const auto& word : directCommand(shortcut.direct)) { text += (first ? "" : " ") + execArgument(word); first = false; }
        text += "\n";
        if (!shortcut.direct.directory.empty()) text += "Path=" + value(shortcut.direct.directory.string()) + "\n";
    }
    text += "Icon=" + (shortcut.icon.empty() ? std::string("applications-games") : value(shortcut.icon.string())) + "\n";
    text += "Terminal=false\nCategories=Game;\nStartupNotify=false\n";
    text += "X-Launchme-Game=" + utf8(hex(shortcut.key)) + "\n";
    // The desktop's launchers run only when executable (and, on GNOME's desktop, trusted).
    if (!write(file, text, 0755)) return {};
    if (place == Place::desktop)
        if (const auto gio = xdg_paths::findProgram({L"gio"}); !gio.empty()) {
            pid_t pid = 0;
            if (process_spawn::spawn({gio.string(), "set", file.string(), "metadata::trusted", "true"}, {}, pid) == 0) process_spawn::reapLater(pid);
        }
    return file;
}

bool remove(Place place, const std::string& key, const std::wstring& title) {
    const auto file = find(place, key, title);
    std::error_code ec;
    return file.empty() || std::filesystem::remove(file, ec);
}

#endif

std::filesystem::path helper(const std::filesystem::path& data, const std::filesystem::path& program, bool create) {
    if (data.empty() || program.empty()) return {};
    const auto file = data / "bin" / "launchme";
    std::error_code ec;
    if (!create && !std::filesystem::exists(file, ec)) return {};
    std::string text = "#!/bin/sh\n"
        "# Launchme's shortcuts (desktop, applications menu, Steam) start it through this script;\n"
        "# Launchme rewrites it when it moves (a new AppImage), so they keep working.\n";
    if (const auto config = system_info::environment(L"LAUNCHME_CONFIG_DIR", 4095); config && !config->empty())
        text += "export LAUNCHME_CONFIG_DIR=" + process_spawn::shellQuote(utf8(*config)) + "\n";
    text += "exec " + process_spawn::shellQuote(program.string()) + " \"$@\"\n";
    if (read(file) == text) return file;
    std::filesystem::create_directories(file.parent_path(), ec);
    return write(file, text, 0755) ? file : std::filesystem::path{};
}
#endif
} // namespace game_shortcuts
