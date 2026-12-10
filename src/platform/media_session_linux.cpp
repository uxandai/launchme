// Linux MPRIS media session reader and transport commands (via playerctl when installed).
#include "media_session.hpp"
#include "text_encoding.hpp"

#include <cstdio>
#include <cstdlib>
#include <string>

namespace media_session {
namespace {

std::string runPlayerctl(const char* args) {
    std::string cmd = std::string("playerctl ") + args + " 2>/dev/null";
    FILE* pipe = popen(cmd.c_str(), "r");
    if (!pipe) return {};
    std::string out;
    char buf[256];
    while (fgets(buf, sizeof(buf), pipe)) {
        out += buf;
        if (out.size() > 2048) break;
    }
    const int rc = pclose(pipe);
    if (rc != 0) return {};
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    return out;
}

} // namespace

State poll() {
    State out;
    const auto status = runPlayerctl("status");
    if (status != "Playing" && status != "Paused") return out;
    out.active = true;
    out.playing = status == "Playing";
    out.can_play_pause = out.can_next = out.can_previous = true;
    const auto meta = runPlayerctl("metadata --format '{{title}}\t{{artist}}\t{{playerName}}'");
    const auto t1 = meta.find('\t');
    if (t1 != std::string::npos) {
        out.title = text_encoding::wideLenient(meta.substr(0, t1));
        const auto t2 = meta.find('\t', t1 + 1);
        if (t2 != std::string::npos) {
            out.artist = text_encoding::wideLenient(meta.substr(t1 + 1, t2 - t1 - 1));
            out.app_name = text_encoding::wideLenient(meta.substr(t2 + 1));
        } else {
            out.artist = text_encoding::wideLenient(meta.substr(t1 + 1));
        }
    } else if (!meta.empty()) {
        out.title = text_encoding::wideLenient(meta);
    }
    return out;
}

bool send(Command command) {
    const char* verb = command == Command::next ? "next" : command == Command::previous ? "previous" : "play-pause";
    const std::string cmd = std::string("playerctl ") + verb + " >/dev/null 2>&1";
    return std::system(cmd.c_str()) == 0;
}

} // namespace media_session
