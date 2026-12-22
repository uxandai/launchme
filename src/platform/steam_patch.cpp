#include "steam_patch.hpp"
#include "../i18n/i18n.hpp"
#include "../net/http.hpp"
#include "hashing.hpp"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <iterator>

#ifdef __APPLE__
#include "helper_process.hpp"
#include <cstdlib>
#include <sys/sysctl.h>
#include <sys/xattr.h>
#endif

namespace steam_patch {
namespace {
constexpr Way wine_way{trKey(L"Osobny Steam dla Windows"), trKey(L"Dla większości. Najprostszy start."),
    {trKey(L"Steam na Macu bez zmian"), trKey(L"Grasz prosto z Launchme")},
    {trKey(L"Drugie logowanie do Steama"), trKey(L"Wymaga Rosetty i silnika Soju")}};

constexpr Project table[] = {
    {"steamplay-mac", L"steamplay-mac", L"2026.10.13",
     {trKey(L"Patch zwykłego Steama, wydanie próbne"), trKey(L"Dla zaawansowanych, którzy chcą mieć wszystko w jednym Steamie."),
      {trKey(L"Jedno logowanie i jedna biblioteka"), trKey(L"Darmowe Wine, opcje grafiki w Steamie")},
      {trKey(L"Zmienia Steam.app i podpis Valve"), trKey(L"Aktualizacja Steama może go cofnąć")}},
     trKey(L"Otwórz „Install steamplay-mac” w oknie, które się pojawiło."), trKey(L"Otwórz „Uninstall steamplay-mac” w oknie, które się pojawiło."),
     L"https://github.com/Drustburn/steamplay-mac/releases/download/v2026.10.13/steamplay-mac-2026.10.13-e350a87.dmg",
     L"steamplay-mac-2026.10.13-e350a87.dmg", "4d2446faa89f8c72838ca419df5b76d76a8d9ac52bea11cb47dd731ea83f85a8", 340773295, 14,
     L"https://github.com/Drustburn/steamplay-mac"},
    {"notproton", L"NotProton", L"1.3.2",
     {trKey(L"Patch zwykłego Steama z silnikiem CrossOver"), trKey(L"Dla tych, którzy mają już CrossOver."),
      {trKey(L"Jedno logowanie i jedna biblioteka"), trKey(L"Wine od twórców CrossOver")},
      {trKey(L"CrossOver jest płatny"), trKey(L"Zmienia Steam.app, aktualizacja może to cofnąć")}},
     trKey(L"Otwórz rozpakowany NotProton i wybierz instalację."), trKey(L"Otwórz rozpakowany NotProton i wybierz przywrócenie Steama."),
     L"https://github.com/NotProtonNot/NotProton/releases/download/v1.3.2/NotProton.zip",
     L"NotProton-1.3.2.zip", "56c8effa916fe5a733a0b94d175ca5974fbc562dfc34e7b78774c3c2faa65b05", 73895500, 15,
     L"https://github.com/NotProtonNot/NotProton"},
};
}

const Way& wineWay() { return wine_way; }
std::span<const Project> projects() { return table; }
const Project* project(std::string_view id) {
    const auto found = std::find_if(std::begin(table), std::end(table), [&](const Project& item) { return item.id == id; });
    return found == std::end(table) ? nullptr : found;
}
std::string_view mode(std::string_view saved) {
    const auto* found = project(saved);
    return found ? found->id : wine_mode;
}

Status inspect(const std::filesystem::path& application, const std::filesystem::path& support) {
    Status status;
    std::error_code ec;
    std::ifstream file(application / "Contents" / "Info.plist", std::ios::binary);
    status.steam = file.is_open();
    if (status.steam) {
        // XML or binary: ASCII strings read the same in both.
        std::string text(1024 * 1024, '\0');
        file.read(text.data(), static_cast<std::streamsize>(text.size()));
        text.resize(static_cast<size_t>(file.gcount()));
        status.patched = text.find("DYLD_INSERT_LIBRARIES") != std::string::npos && text.find("notproton") != std::string::npos;
    }
    // Every project of this family keeps its files here.
    status.leftovers = !status.patched && std::filesystem::is_regular_file(support / "notproton" / "notproton.dylib", ec);
    return status;
}

#ifdef __APPLE__
Status inspect() {
    const char* home = std::getenv("HOME");
    return inspect("/Applications/Steam.app", home && *home ? std::filesystem::path(home) / "Library" / "Application Support" : std::filesystem::path{});
}
int macosVersion() {
    char text[32]{};
    size_t size = sizeof text - 1;
    return sysctlbyname("kern.osproductversion", text, &size, nullptr, 0) == 0 ? std::atoi(text) : 0;
}
Result open(const Project& project, const std::filesystem::path& config, const std::function<bool()>& cancel) {
    const auto cancelled = [&] { return cancel && cancel(); };
    const auto folder = config / "steam-patch";
    const auto file = folder / project.file;
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    const auto verified = [&] { return hashing::fileHex(hashing::Algorithm::sha256, file, cancel) == project.sha256; };
    if (!std::filesystem::is_regular_file(file, ec) || !verified()) {
        if (cancelled()) return Result::cancelled;
        std::filesystem::remove(file, ec);
        bool complete = false;
        // Each call streams for up to five minutes and continues the partial file.
        for (int attempt = 0; attempt < 6 && !cancelled() && !complete; ++attempt) {
            const auto reply = httpDownloadFile(project.url, L"", file, project.size + 1, 5 * 60 * 1000, false);
            complete = reply.status == 200;
            if (reply.status >= 400 && reply.status < 500) break;
        }
        if (cancelled()) return Result::cancelled;
        if (!complete) return Result::network;
        if (!verified()) {
            if (cancelled()) return Result::cancelled;
            std::filesystem::remove(file, ec);
            return Result::checksum;
        }
    }
    // As a browser marks a download: macOS then runs its own checks when the package is opened.
    char mark[64];
    const int length = std::snprintf(mark, sizeof mark, "0081;%08lx;Launchme;", static_cast<unsigned long>(std::time(nullptr)));
    if (length <= 0 || setxattr(file.c_str(), "com.apple.quarantine", mark, static_cast<size_t>(length), 0, 0) != 0) return Result::failed;
    const auto opened = helper_process::run("/usr/bin/open", {}, {file.wstring()}, {}, cancel);
    return opened.started && opened.exit_code == 0 ? Result::opened : cancelled() ? Result::cancelled : Result::failed;
}
#else
Status inspect() { return {}; }
int macosVersion() { return 0; }
Result open(const Project&, const std::filesystem::path&, const std::function<bool()>&) { return Result::failed; }
#endif
}
