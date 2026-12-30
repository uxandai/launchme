#include "screen_capture.hpp"
#include "../library/xdg_paths.hpp"
#include "system.hpp"
#include "text_encoding.hpp"

#include <systemd/sd-bus.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace screen_capture {
namespace {

std::atomic<uint64_t> token_counter{1};

std::string percentDecode(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    const auto hex = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
        if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
        return -1;
    };
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '%' && i + 2 < text.size()) {
            const int hi = hex(text[i + 1]), lo = hex(text[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out.push_back(static_cast<char>((hi << 4) | lo));
                i += 2;
                continue;
            }
        }
        out.push_back(text[i]);
    }
    return out;
}

struct PortalResponse {
    bool done = false;
    uint32_t code = 1;
    std::string uri;
};

int onPortalResponse(sd_bus_message* msg, void* userdata, sd_bus_error*) {
    auto* state = static_cast<PortalResponse*>(userdata);
    uint32_t response = 1;
    if (sd_bus_message_read(msg, "u", &response) < 0) {
        state->done = true;
        return 0;
    }
    state->code = response;
    if (sd_bus_message_enter_container(msg, 'a', "{sv}") > 0) {
        while (sd_bus_message_enter_container(msg, 'e', "sv") > 0) {
            const char* key = nullptr;
            if (sd_bus_message_read(msg, "s", &key) > 0 && key && std::strcmp(key, "uri") == 0) {
                const char* val = nullptr;
                if (sd_bus_message_read(msg, "v", "s", &val) > 0 && val) state->uri = val;
            } else {
                sd_bus_message_skip(msg, "v");
            }
            sd_bus_message_exit_container(msg);
        }
        sd_bus_message_exit_container(msg);
    }
    state->done = true;
    return 0;
}

Result decodeTempImage(const std::filesystem::path& file, bool remove_after) {
    Result out;
    auto decoded = image_codec::decodeFile(file);
    if (remove_after) {
        std::error_code ec;
        std::filesystem::remove(file, ec);
    }
    if (!decoded) return out;
    out.image = std::move(*decoded);
    out.ok = true;
    return out;
}

// XDG Desktop Portal Screenshot (org.freedesktop.portal.Screenshot, interactive = false).
// Screenshot portal v3 can capture the active native Wayland window. A compositor may offer
// only some targets. Do not send an unsupported target or silently capture more after cancellation.
Result capturePortal(bool active_window = false, bool* requested = nullptr) {
    Result out;
    sd_bus* bus = nullptr;
    if (sd_bus_open_user(&bus) < 0 || !bus) return out;
    struct BusGuard {
        sd_bus* b;
        ~BusGuard() { if (b) sd_bus_unref(b); }
    } bus_guard{bus};

    constexpr uint32_t active = 8;
    if (active_window) {
        sd_bus_set_method_call_timeout(bus, 1500000);
        uint32_t targets = 0;
        if (sd_bus_get_property_trivial(bus, "org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
                                        "org.freedesktop.portal.Screenshot", "AvailableTargets", nullptr, 'u', &targets) < 0 ||
            !(targets & active)) return out;
    }
    const char* unique = nullptr;
    if (sd_bus_get_unique_name(bus, &unique) < 0 || !unique) return out;
    std::string sender(unique);
    if (!sender.empty() && sender.front() == ':') sender.erase(sender.begin());
    for (char& c : sender) if (c == '.') c = '_';

    const std::string token = "launchme_shot_" + std::to_string(getpid()) + "_" + std::to_string(token_counter.fetch_add(1));
    const std::string handle_path = "/org/freedesktop/portal/desktop/request/" + sender + "/" + token;

    PortalResponse response;
    sd_bus_slot* slot = nullptr;
    const std::string match = "type='signal',sender='org.freedesktop.portal.Desktop',interface='org.freedesktop.portal.Request',member='Response',path='" + handle_path + "'";
    if (sd_bus_add_match(bus, &slot, match.c_str(), onPortalResponse, &response) < 0) return out;
    struct SlotGuard {
        sd_bus_slot* s;
        ~SlotGuard() { if (s) sd_bus_slot_unref(s); }
    } slot_guard{slot};

    sd_bus_message* call = nullptr;
    if (sd_bus_message_new_method_call(bus, &call, "org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
                                       "org.freedesktop.portal.Screenshot", "Screenshot") < 0) {
        return out;
    }
    struct MsgGuard {
        sd_bus_message* m;
        ~MsgGuard() { if (m) sd_bus_message_unref(m); }
    } call_guard{call};

    sd_bus_message_append(call, "s", "");
    sd_bus_message_open_container(call, 'a', "{sv}");
    sd_bus_message_open_container(call, 'e', "sv");
    if (active_window) {
        if (sd_bus_message_append(call, "s", "target") < 0 ||
            sd_bus_message_append(call, "v", "u", active) < 0) return out;
        sd_bus_message_close_container(call);
        sd_bus_message_open_container(call, 'e', "sv");
    }
    sd_bus_message_append(call, "s", "handle_token");
    sd_bus_message_append(call, "v", "s", token.c_str());
    sd_bus_message_close_container(call);
    sd_bus_message_open_container(call, 'e', "sv");
    sd_bus_message_append(call, "s", "interactive");
    sd_bus_message_append(call, "v", "b", 0);
    sd_bus_message_close_container(call);
    sd_bus_message_open_container(call, 'e', "sv");
    sd_bus_message_append(call, "s", "modal");
    sd_bus_message_append(call, "v", "b", 0);
    sd_bus_message_close_container(call);
    sd_bus_message_close_container(call);

    sd_bus_error error = SD_BUS_ERROR_NULL;
    sd_bus_message* reply = nullptr;
    const int rc = sd_bus_call(bus, call, 3000000, &error, &reply);
    sd_bus_error_free(&error);
    if (reply) sd_bus_message_unref(reply);
    if (rc < 0) return out;
    if (requested) *requested = true;

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(4);
    while (!response.done && std::chrono::steady_clock::now() < deadline) {
        const int p = sd_bus_process(bus, nullptr);
        if (p < 0) break;
        if (p > 0) continue;
        sd_bus_wait(bus, 100000);
    }

    if (!response.done || response.code != 0 || !response.uri.starts_with("file://")) return out;
    const std::string decoded_path = percentDecode(std::string_view(response.uri).substr(7));
    const std::filesystem::path file(decoded_path);
    const bool in_tmp = decoded_path.starts_with("/tmp/") || decoded_path.starts_with("/run/user/");
    return decodeTempImage(file, in_tmp);
}

bool runTool(const std::filesystem::path& program, const std::vector<std::string>& args) {
    if (program.empty()) return false;
    const pid_t pid = fork();
    if (pid < 0) return false;
    if (pid == 0) {
        std::vector<char*> argv;
        std::string prog = program.string();
        argv.push_back(prog.data());
        std::vector<std::string> copy = args;
        for (auto& a : copy) argv.push_back(a.data());
        argv.push_back(nullptr);
        execv(prog.c_str(), argv.data());
        _exit(127);
    }
    int status = 0;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (std::chrono::steady_clock::now() < deadline) {
        const pid_t r = waitpid(pid, &status, WNOHANG);
        if (r == pid) return WIFEXITED(status) && WEXITSTATUS(status) == 0;
        if (r < 0) return false;
        usleep(20000);
    }
    return false;
}

Result captureViaTool(const std::filesystem::path& program, const std::vector<std::string>& args,
                      const std::filesystem::path& tmp_file) {
    if (!runTool(program, args)) {
        std::error_code ec;
        std::filesystem::remove(tmp_file, ec);
        return {};
    }
    return decodeTempImage(tmp_file, true);
}

} // namespace

LinuxSession linuxSession() {
    if (const auto wl = system_info::environment(L"WAYLAND_DISPLAY"); wl && !wl->empty()) return LinuxSession::wayland;
    if (const auto st = system_info::environment(L"XDG_SESSION_TYPE"); st) {
        if (*st == L"wayland") return LinuxSession::wayland;
        if (*st == L"x11") return LinuxSession::x11;
    }
    if (const auto x = system_info::environment(L"DISPLAY"); x && !x->empty()) return LinuxSession::x11;
    return LinuxSession::unknown;
}

Result capture(const Request& request) {
    if (request.crop_to_window && !request.processes.empty())
        if (auto window = captureX11(request.processes); window.ok) return window;
    const auto session = linuxSession();
    const auto tmp = std::filesystem::temp_directory_path() /
                     ("launchme-shot-" + std::to_string(getpid()) + "-" + std::to_string(token_counter.fetch_add(1)) + ".png");
    const std::string tmp_s = tmp.string();

    if (session == LinuxSession::wayland) {
        if (request.crop_to_window && !request.processes.empty()) {
            bool requested = false;
            auto window = capturePortal(true, &requested);
            if (requested) {
                if (!window.ok) window.error = L"The active window was not captured.";
                return window;
            }
        }
        // 1. wlroots compositors (Sway, Hyprland) often have grim: instant & silent.
        if (const auto grim = xdg_paths::findProgram({L"grim"}); !grim.empty()) {
            if (auto r = captureViaTool(grim, {"-t", "png", tmp_s}, tmp); r.ok) return r;
        }
        // 2. XDG Desktop Portal (KDE Plasma, GNOME, universal Wayland).
        if (auto r = capturePortal(); r.ok) return r;
        // 3. Desktop-specific silent fallbacks.
        if (const auto spectacle = xdg_paths::findProgram({L"spectacle"}); !spectacle.empty()) {
            if (auto r = captureViaTool(spectacle, {"-b", "-n", "-o", tmp_s}, tmp); r.ok) return r;
        }
        if (const auto gnome = xdg_paths::findProgram({L"gnome-screenshot"}); !gnome.empty()) {
            if (auto r = captureViaTool(gnome, {"-f", tmp_s}, tmp); r.ok) return r;
        }
    } else if (session == LinuxSession::x11) {
        if (const auto maim = xdg_paths::findProgram({L"maim"}); !maim.empty()) {
            if (auto r = captureViaTool(maim, {tmp_s}, tmp); r.ok) return r;
        }
        if (const auto scrot = xdg_paths::findProgram({L"scrot"}); !scrot.empty()) {
            if (auto r = captureViaTool(scrot, {tmp_s}, tmp); r.ok) return r;
        }
        if (auto r = capturePortal(); r.ok) return r;
    } else {
        if (auto r = capturePortal(); r.ok) return r;
    }

    Result fail;
    fail.error = L"Could not capture the screen on this session.";
    return fail;
}

} // namespace screen_capture
