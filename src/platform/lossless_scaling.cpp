#include "lossless_scaling.hpp"
#include "ascii_text.hpp"
#include "atomic_file.hpp"
#include "file_io.hpp"
#include "text_encoding.hpp"
#include "../library/steam.hpp"

#ifdef _WIN32
#include <Windows.h>
#include <TlHelp32.h>
#include <objbase.h>
#include <shellapi.h>
#endif

#include <algorithm>
#include <array>
#include <charconv>
#include <utility>

namespace lossless_scaling {
namespace {
constexpr size_t settings_limit = 4 * 1024 * 1024;
constexpr uint16_t vk_control = 0x11, vk_alt = 0x12, vk_shift = 0x10, vk_windows = 0x5B;

// The virtual keys of WPF's Key names other than the letters, digits and F keys.
constexpr std::pair<std::string_view, uint16_t> key_names[] = {
    {"Cancel", 0x03}, {"Back", 0x08}, {"Tab", 0x09}, {"Clear", 0x0C}, {"Return", 0x0D}, {"Enter", 0x0D}, {"Pause", 0x13},
    {"Capital", 0x14}, {"CapsLock", 0x14}, {"Escape", 0x1B}, {"Space", 0x20}, {"Prior", 0x21}, {"PageUp", 0x21}, {"Next", 0x22}, {"PageDown", 0x22},
    {"End", 0x23}, {"Home", 0x24}, {"Left", 0x25}, {"Up", 0x26}, {"Right", 0x27}, {"Down", 0x28}, {"Select", 0x29},
    {"Print", 0x2A}, {"Execute", 0x2B}, {"Snapshot", 0x2C}, {"PrintScreen", 0x2C}, {"Insert", 0x2D}, {"Delete", 0x2E}, {"Help", 0x2F},
    {"Apps", 0x5D}, {"Multiply", 0x6A}, {"Add", 0x6B}, {"Separator", 0x6C}, {"Subtract", 0x6D}, {"Decimal", 0x6E}, {"Divide", 0x6F},
    {"NumLock", 0x90}, {"Scroll", 0x91}, {"BrowserBack", 0xA6}, {"BrowserForward", 0xA7}, {"BrowserRefresh", 0xA8}, {"BrowserStop", 0xA9},
    {"BrowserSearch", 0xAA}, {"BrowserFavorites", 0xAB}, {"BrowserHome", 0xAC}, {"VolumeMute", 0xAD}, {"VolumeDown", 0xAE}, {"VolumeUp", 0xAF},
    {"MediaNextTrack", 0xB0}, {"MediaPreviousTrack", 0xB1}, {"MediaStop", 0xB2}, {"MediaPlayPause", 0xB3}, {"LaunchMail", 0xB4}, {"SelectMedia", 0xB5},
    {"LaunchApplication1", 0xB6}, {"LaunchApplication2", 0xB7},
    {"Oem1", 0xBA}, {"OemSemicolon", 0xBA}, {"OemPlus", 0xBB}, {"OemComma", 0xBC}, {"OemMinus", 0xBD}, {"OemPeriod", 0xBE}, {"Oem2", 0xBF}, {"OemQuestion", 0xBF},
    {"Oem3", 0xC0}, {"OemTilde", 0xC0}, {"Oem4", 0xDB}, {"OemOpenBrackets", 0xDB}, {"Oem5", 0xDC}, {"OemPipe", 0xDC}, {"Oem6", 0xDD}, {"OemCloseBrackets", 0xDD},
    {"Oem7", 0xDE}, {"OemQuotes", 0xDE}, {"Oem8", 0xDF}, {"Oem102", 0xE2}, {"OemBackslash", 0xE2},
};
// The number after `prefix`, when that is all there is.
std::optional<int> numbered(std::string_view name, std::string_view prefix) {
    if (name.size() <= prefix.size() || !ascii_text::equalIgnoreCase(name.substr(0, prefix.size()), prefix)) return std::nullopt;
    int value = 0;
    const auto* end = name.data() + name.size();
    const auto [at, error] = std::from_chars(name.data() + prefix.size(), end, value);
    return error == std::errc{} && at == end && value >= 0 ? std::optional(value) : std::nullopt;
}
// Keys of the block between the letters and the numbers share their virtual key with the numeric pad's.
bool extended(uint16_t key) {
    return (key >= 0x21 && key <= 0x28) || key == 0x2C || key == 0x2D || key == 0x2E || key == 0x5B || key == 0x5D || key == 0x6F || key == 0x90 ||
           (key >= 0xA6 && key <= 0xB7);
}
// The text of the first <name>…</name>; nullopt: there is none, or it is empty.
std::optional<std::string> element(std::string_view xml, std::string_view name) {
    for (size_t at = 0; (at = xml.find('<', at)) != std::string_view::npos;) {
        if (xml.substr(at).starts_with("<!--")) {
            const auto end = xml.find("-->", at);
            if (end == std::string_view::npos) return std::nullopt;
            at = end + 3;
            continue;
        }
        ++at;
        const auto rest = xml.substr(at);
        if (!rest.starts_with(name) || rest.size() <= name.size() || std::string_view(" \t\r\n/>").find(rest[name.size()]) == std::string_view::npos) continue;
        const auto close = xml.find('>', at);
        if (close == std::string_view::npos || xml[close - 1] == '/') return std::nullopt;
        const auto end = xml.find('<', close);
        if (end == std::string_view::npos) return std::nullopt;
        const auto text = ascii_text::trim(xml.substr(close + 1, end - close - 1));
        if (text.empty()) return std::nullopt;
        return std::string(text);
    }
    return std::nullopt;
}
} // namespace

std::optional<uint16_t> keyOf(std::string_view name) {
    if (name.size() == 1) {
        const char c = name[0];
        if (c >= 'A' && c <= 'Z') return static_cast<uint16_t>(c);
        if (c >= 'a' && c <= 'z') return static_cast<uint16_t>(c - 'a' + 'A');
        return std::nullopt;
    }
    if (const auto number = numbered(name, "NumPad"); number && *number <= 9) return static_cast<uint16_t>(0x60 + *number);
    if (const auto number = numbered(name, "D"); number && name.size() == 2) return static_cast<uint16_t>('0' + *number);
    if (const auto number = numbered(name, "F"); number && *number >= 1 && *number <= 24) return static_cast<uint16_t>(0x6F + *number);
    for (const auto& [known, key] : key_names) if (ascii_text::equalIgnoreCase(name, known)) return key;
    return std::nullopt;
}

std::optional<Hotkey> parseHotkey(std::string_view settings_xml) {
    Hotkey hotkey;
    if (const auto name = element(settings_xml, "Hotkey")) {
        const auto key = keyOf(*name);
        if (!key) return std::nullopt;
        hotkey.key = *key;
    }
    if (const auto names = element(settings_xml, "HotkeyModifierKeys")) {
        hotkey.control = hotkey.alt = false;
        for (size_t at = 0; at < names->size();) {
            const auto start = names->find_first_not_of(" ,\t\r\n", at);
            if (start == std::string::npos) break;
            const auto end = std::min(names->find_first_of(" ,\t\r\n", start), names->size());
            const auto word = std::string_view(*names).substr(start, end - start);
            if (ascii_text::equalIgnoreCase(word, "Control")) hotkey.control = true;
            else if (ascii_text::equalIgnoreCase(word, "Alt")) hotkey.alt = true;
            else if (ascii_text::equalIgnoreCase(word, "Shift")) hotkey.shift = true;
            else if (ascii_text::equalIgnoreCase(word, "Windows")) hotkey.windows = true;
            else if (!ascii_text::equalIgnoreCase(word, "None")) return std::nullopt;
            at = end;
        }
    }
    return hotkey;
}

std::wstring hotkeyText(const Hotkey& hotkey) {
    std::wstring text;
    if (hotkey.windows) text += L"Win+";
    if (hotkey.control) text += L"Ctrl+";
    if (hotkey.alt) text += L"Alt+";
    if (hotkey.shift) text += L"Shift+";
    const auto key = hotkey.key;
    if ((key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9')) return text + static_cast<wchar_t>(key);
    if (key >= 0x60 && key <= 0x69) return text + L"Num " + std::to_wstring(key - 0x60);
    if (key >= 0x70 && key <= 0x87) return text + L"F" + std::to_wstring(key - 0x6F);
    if (key == 0xC0) return text + L"~";
    for (const auto& [name, code] : key_names) if (code == key) return text + text_encoding::wideLenient(name);
    return text + L"?";
}

std::vector<Stroke> strokes(const Hotkey& hotkey, bool down) {
    std::vector<Stroke> list;
    if (hotkey.windows) list.push_back({vk_windows, down, true});
    if (hotkey.control) list.push_back({vk_control, down});
    if (hotkey.alt) list.push_back({vk_alt, down});
    if (hotkey.shift) list.push_back({vk_shift, down});
    list.push_back({hotkey.key, down, extended(hotkey.key)});
    if (!down) std::reverse(list.begin(), list.end());
    return list;
}

std::filesystem::path find(const std::filesystem::path& steam_root) {
    if (steam_root.empty()) return {};
    const auto folder = steamAppFolder(steam_root, steam_app);
    if (folder.empty()) return {};
    const auto program = folder / executable;
    return file_io::isFile(program) ? program : std::filesystem::path{};
}

Step next(const Moment& moment) {
    if (!moment.alive) return Step::game_gone;
    if (!moment.running) {
        if (!moment.asked) return Step::start;
        return moment.refused || moment.waited_ms > start_limit_ms ? Step::not_started : Step::wait;
    }
    if (moment.asked && moment.running_ms < settle_ms) return Step::wait;
    if (moment.in_front && moment.front_ms >= steady_ms && !moment.held) return Step::send;
    return moment.running_ms > front_limit_ms ? Step::not_in_front : Step::wait;
}

Result scale(const Backend& backend, const Game& game, const std::function<bool()>& stop) {
    const auto program = backend.program();
    if (program.empty()) return Result::not_installed;
    const auto hotkey = backend.hotkey();
    if (!hotkey) return Result::no_hotkey;
    Moment moment;
    const uint64_t begun = backend.now();
    std::optional<uint64_t> running_since, front_since;
    for (;;) {
        if (stop()) return Result::stopped;
        const uint64_t now = backend.now();
        // Its processes are only looked through until it is there.
        if (!moment.running && backend.running()) { moment.running = true; running_since = now; }
        moment.alive = game.alive();
        moment.in_front = moment.alive && game.in_front();
        if (!moment.in_front) front_since.reset(); else if (!front_since) front_since = now;
        moment.held = moment.in_front && backend.held();
        moment.waited_ms = now - begun;
        moment.running_ms = running_since ? now - *running_since : 0;
        moment.front_ms = front_since ? now - *front_since : 0;
        switch (next(moment)) {
        case Step::start:
            moment.asked = true;
            moment.refused = !backend.start(program);
            break;
        case Step::send: {
            const bool pressed = backend.send(strokes(*hotkey, true));
            backend.sleep(50);
            const bool released = backend.send(strokes(*hotkey, false)); // Always: no key stays down.
            return pressed && released ? Result::sent : Result::not_sent;
        }
        case Step::game_gone: return Result::game_gone;
        case Step::not_started: return Result::not_started;
        case Step::not_in_front: return Result::not_in_front;
        case Step::wait: break;
        }
        backend.sleep(100);
    }
}

Result startBefore(const Backend& backend) {
    const auto program = backend.program();
    if (program.empty()) return Result::not_installed;
    return backend.running() || backend.start(program) ? Result::sent : Result::not_started;
}

#ifdef _WIN32
namespace {
std::filesystem::path settingsFile() {
    wchar_t local[MAX_PATH]{};
    const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
    if (!length || length >= MAX_PATH) return {};
    return std::filesystem::path(local) / L"Lossless Scaling" / L"Settings.xml";
}
std::vector<DWORD> processes() {
    std::vector<DWORD> found;
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return found;
    PROCESSENTRY32W entry{sizeof(entry)};
    for (BOOL more = Process32FirstW(snapshot, &entry); more; more = Process32NextW(snapshot, &entry))
        if (_wcsicmp(entry.szExeFile, executable) == 0) found.push_back(entry.th32ProcessID);
    CloseHandle(snapshot);
    return found;
}
}
Backend system() {
    Backend backend;
    backend.program = [] { return find(findSteamRoot()); };
    backend.hotkey = []() -> std::optional<Hotkey> {
        const auto file = settingsFile();
        if (file.empty()) return std::nullopt;
        const auto text = file_io::readTextWithoutBom(file, settings_limit);
        if (text.empty() && file_io::isFile(file)) return std::nullopt; // There, but not to be read: no guess at its keys.
        return parseHotkey(text);
    };
    backend.running = [] { return !processes().empty(); };
    backend.settings = []() -> std::optional<std::string> {
        const auto file = settingsFile();
        auto text = file.empty() ? std::string{} : file_io::readTextWithoutBom(file, settings_limit);
        return text.empty() ? std::nullopt : std::optional(std::move(text));
    };
    backend.store = [](const std::string& text) {
        const auto file = settingsFile();
        if (file.empty()) return false;
        auto old = file; old += L".before-launchme";
        std::error_code error;
        if (!file_io::isFile(old)) std::filesystem::copy_file(file, old, error);
        return !error && atomic_file::write(file, text);
    };
    backend.quit = [] { // WPF's window: titled, without an owner, shown or minimized.
        struct Search { std::vector<DWORD> processes; bool asked = false; } search{processes()};
        EnumWindows([](HWND window, LPARAM data) -> BOOL {
            auto& state = *reinterpret_cast<Search*>(data);
            DWORD pid = 0;
            GetWindowThreadProcessId(window, &pid);
            wchar_t kind[64]{};
            if (std::find(state.processes.begin(), state.processes.end(), pid) == state.processes.end() || !IsWindowVisible(window) || GetWindow(window, GW_OWNER) ||
                !GetWindowTextLengthW(window) || !GetClassNameW(window, kind, 64) || wcsncmp(kind, L"HwndWrapper", 11) != 0) return TRUE;
            state.asked |= PostMessageW(window, WM_CLOSE, 0, 0) != FALSE; // Refused when it runs as administrator.
            return TRUE;
        }, reinterpret_cast<LPARAM>(&search));
        return search.asked;
    };
    backend.start = [](const std::filesystem::path& program) {
        const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));
        const auto folder = program.parent_path();
        SHELLEXECUTEINFOW info{sizeof(info)};
        info.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
        info.lpFile = program.c_str();
        info.lpParameters = L"-StartMinimized";
        info.lpDirectory = folder.c_str();
        info.nShow = SW_SHOWMINNOACTIVE; // The game keeps the foreground.
        const bool started = ShellExecuteExW(&info) != FALSE;
        if (com) CoUninitialize();
        return started;
    };
    backend.held = [] {
        for (const int key : {VK_SHIFT, VK_CONTROL, VK_MENU, VK_LWIN, VK_RWIN}) if (GetAsyncKeyState(key) & 0x8000) return true;
        return false;
    };
    backend.send = [](const std::vector<Stroke>& list) {
        std::vector<INPUT> inputs;
        for (const auto& stroke : list) {
            INPUT input{};
            input.type = INPUT_KEYBOARD;
            input.ki.wVk = stroke.key;
            input.ki.wScan = static_cast<WORD>(MapVirtualKeyW(stroke.key, MAPVK_VK_TO_VSC));
            input.ki.dwFlags = (stroke.down ? 0 : KEYEVENTF_KEYUP) | (stroke.extended ? KEYEVENTF_EXTENDEDKEY : 0);
            inputs.push_back(input);
        }
        return SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT)) == inputs.size();
    };
    backend.now = [] { return static_cast<uint64_t>(GetTickCount64()); };
    backend.sleep = [](int ms) { Sleep(static_cast<DWORD>(ms)); };
    return backend;
}
#else
Backend system() {
    Backend backend;
    backend.program = [] { return std::filesystem::path{}; };
    backend.hotkey = [] { return std::optional<Hotkey>{}; };
    backend.running = backend.held = [] { return false; };
    backend.start = [](const std::filesystem::path&) { return false; };
    backend.send = [](const std::vector<Stroke>&) { return false; };
    backend.now = [] { return uint64_t{0}; };
    backend.sleep = [](int) {};
    return backend;
}
#endif

} // namespace lossless_scaling
