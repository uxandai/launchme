#include "login_item_mac.hpp"
#include "../platform/atomic_file.hpp"

namespace login_item {
namespace {
constexpr const char* label = "app.launchme.launcher"; // tools/mac/make_app.py's bundle identifier.
std::string escaped(std::string_view text) {
    std::string out;
    for (const char c : text) {
        if (c == '&') out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else out += c;
    }
    return out;
}
}

std::string plist(const std::filesystem::path& program) {
    return std::string("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
        "<plist version=\"1.0\">\n<dict>\n"
        "    <key>Label</key><string>") + label + "</string>\n"
        "    <key>AssociatedBundleIdentifiers</key><string>" + label + "</string>\n"
        "    <key>ProgramArguments</key><array><string>" + escaped(program.string()) + "</string><string>--minimized</string></array>\n"
        "    <key>RunAtLoad</key><true/>\n"
        "    <key>ProcessType</key><string>Interactive</string>\n"
        "    <key>LimitLoadToSessionType</key><string>Aqua</string>\n"
        "</dict>\n</plist>\n";
}

bool apply(bool enabled, const std::filesystem::path& program, const std::filesystem::path& agents) {
    const auto file = agents / (std::string(label) + ".plist");
    std::error_code error;
    if (!enabled) { std::filesystem::remove(file, error); return !error; }
    if (program.empty()) return false;
    std::filesystem::create_directories(agents, error);
    return !error && atomic_file::write(file, plist(program));
}
}
