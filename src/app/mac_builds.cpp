// macOS: tells the games built for Apple silicon from Intel ones (Rosetta) and Windows ones (Wine).
#include "launcher.hpp"
#include "../library/mac_build.hpp"

namespace {
#ifdef __APPLE__
std::wstring placeOf(const Game& game) { return game.executable.wstring() + L"|" + game.install_directory.wstring(); }
bool readable(const Game& game) {
    return game.installed && (!game.executable.empty() || !game.install_directory.empty()) && game.rom.empty();
}
#endif
}

MacBuild Launcher::macBuildFor(const Game& game) const {
    const auto found = mac_builds_.find(gameKey(game));
    return found != mac_builds_.end() && game.installed ? found->second.build : MacBuild::unknown;
}

std::wstring Launcher::macBuildLabel(MacBuild build) {
    switch (build) {
    case MacBuild::apple_silicon: return tr(L"Natywna · Apple Silicon");
    case MacBuild::intel: return tr(L"Intel · przez Rosettę");
    case MacBuild::windows: return tr(L"Windows · przez Wine");
    case MacBuild::intel32: return tr(L"32 bity · nie działa w tym systemie");
    default: return {};
    }
}

void Launcher::stampMacBuilds() {
#ifdef __APPLE__
    for (auto& card : cards_) {
        auto& game = card.game;
        game.mac_build = MacBuild::unknown;
        if (!isGame(game) || !readable(game)) continue;
        const auto place = placeOf(game);
        auto& known = mac_builds_[gameKey(game)];
        if (known.place != place) { // New, moved or installed anew.
            known = {place};
            mac_build_queue_.push_back(game);
        }
        game.mac_build = known.build;
    }
    readMacBuilds();
#endif
}

void Launcher::readMacBuilds() {
#ifdef __APPLE__
    if (mac_build_busy_ || mac_build_queue_.empty()) return;
    mac_build_busy_ = true;
    const auto alive = alive_; const auto hwnd = hwnd_;
    if (!work_.start([alive, hwnd, games = std::exchange(mac_build_queue_, {})] {
        std::vector<std::pair<std::string, KnownMacBuild>> results;
        for (const auto& game : games) {
            if (!alive->load()) return;
            KnownMacBuild known{placeOf(game), MacBuild::unknown, true};
            try { known.build = mac_build::ofInstallation(game.executable, game.install_directory); } catch (...) {} // An unreadable folder: unknown.
            results.emplace_back(gameKey(game), std::move(known));
        }
        auto message = std::make_unique<RemoteMessage>();
        message->run = [results = std::move(results)](Launcher& app) {
            app.mac_build_busy_ = false;
            for (const auto& [key, known] : results)
                if (auto& entry = app.mac_builds_[key]; entry.place == known.place) entry = known;
            app.stampMacBuilds(); // Draws them, and reads what came meanwhile.
            InvalidateRect(app.hwnd_, nullptr, FALSE);
        };
        if (PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    })) mac_build_busy_ = false;
#endif
}
