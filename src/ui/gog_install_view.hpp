#pragma once
#include "../i18n/size_text.hpp"
#include "../store/amazon.hpp"
#include "../store/epic_account.hpp"
#include "../store/gog_install.hpp"
#include "../store/itch_install.hpp"
#include "../store/xbox_account.hpp"
#include "../library/steam_accounts.hpp"
#include "settings_view.hpp"

#include <cstdio>

// The install dialog of the stores' and Steam's games. Its rows: 0 language/version (Steam: its library),
// 1 the game's folder (Steam: Steam's own install window), 2 the download folder (GOG only), 3 the
// action, 4 Powrót, 5 Graj once it is installed. install_card.hpp makes the card of them.
namespace gog_install_ui {
// Epic (Legendary), Amazon Games (Nile), Xbox (launchme-xbox) and itch.io: the download goes straight into
// the game's folder, so there is no installer and no download folder to choose.
inline bool helperInstall(GameSource source) { return source == GameSource::epic || source == GameSource::amazon || source == GameSource::xbox || source == GameSource::battlenet || source == GameSource::itch; }
struct State {
    bool open = false;
    Game game;
    gog::InstallSnapshot snapshot;
    gog::InstallRequest request;
    int row = 0, variant = 0;
    int hover = -1;        // The row under the pointer.
    bool can_play = false; // Installed, and the library already has it.
    // Steam (src/app/steam_install.cpp): the library folders with their free space, the chosen one,
    // and the restart under way.
    bool steam = false, steam_busy = false;
    std::vector<steam_accounts::Folder> libraries;
    int library = 0;
    // Aktualizuj (src/app/store_updates.cpp, xbox.cpp): the installed game, in its own folder.
    bool update = false;
    bool resuming = false;
};
// The build the chosen row installs.
inline GameSystem system(const State& ui) {
    const auto& choices = ui.snapshot.choices;
    return ui.variant >= 0 && ui.variant < static_cast<int>(choices.size()) ? choices[static_cast<size_t>(ui.variant)].system : GameSystem::windows;
}
// "macOS", or how a Windows build runs here: "Windows (Proton / Wine)".
inline std::wstring systemText(GameSystem system) {
    if (system != GameSystem::windows || hostGameSystem() == GameSystem::windows) return gameSystemName(system);
    return hostGameSystem() == GameSystem::mac ? L"Windows (Wine)" : L"Windows (Proton / Wine)";
}
// The first row of a store's dialog: the build's system, language, version and size.
inline std::wstring variantText(const State& ui) {
    const auto& choices = ui.snapshot.choices;
    if (ui.variant < 0 || ui.variant >= static_cast<int>(choices.size())) return tr(L"Brak dostępnych wariantów");
    const auto& choice = choices[static_cast<size_t>(ui.variant)];
    std::wstring text;
    const auto add = [&](const std::wstring& part) { if (!part.empty()) text += (text.empty() ? L"" : L" · ") + part; };
    const bool named = ui.game.source == GameSource::epic && !choice.language.empty(); // Its text names the systems itself.
    if (hostGameSystem() != GameSystem::windows && !named) add(systemText(choice.system));
    add(choice.language); add(choice.version);
    if (choice.bytes) add(std::to_wstring(choice.bytes / (1024 * 1024)) + L" MiB");
    return text;
}
// The heading of that row, and what it says.
inline std::wstring sourceLabel(const State& ui) {
    switch (ui.game.source) {
    case GameSource::battlenet: return L"Battle.net · Windows";
    case GameSource::xbox: return L"Xbox · Windows (Xodus)";
    case GameSource::amazon: return L"Amazon Games · Windows";
    case GameSource::itch: return hostGameSystem() == GameSystem::windows ? L"itch.io" : tr(L"itch.io · wersja gry");
    case GameSource::epic: return ui.snapshot.choices.empty() ? L"Epic Games · Windows" : L"Epic Games · Legendary 0.21.1";
    default: return hostGameSystem() == GameSystem::windows ? tr(L"Język / wersja") : tr(L"System / język / wersja");
    }
}
// Waiting for the player to start the update (not running, not done, not failed).
inline bool updateReady(const State& ui) {
    const auto& v = ui.snapshot;
    return ui.update && !ui.steam && !v.busy() && v.state != gog::InstallState::completed && v.state != gog::InstallState::error &&
           v.state != gog::InstallState::cancelled && v.error != gog::InstallError::cleanup;
}
inline std::wstring updateStatus() { return tr(L"Dostępna nowsza wersja. Zostanie zainstalowana w folderze gry."); }
// "812 GB wolne z 1,8 TB" for a library's drive.
inline std::wstring spaceText(uint64_t free, uint64_t total) {
    if (!total) return tr(L"wolne miejsce nieznane");
    return size_text::of(free) + tr(L" wolne z ") + size_text::of(total);
}
inline std::wstring steamInstallStatus(const State& ui) {
    if (ui.steam_busy) return tr(L"Steam zamyka się i uruchamia ponownie w tle, potem zaczyna pobieranie…");
    return tr(L"Steam pobierze grę do wybranej biblioteki. Jeśli działa, uruchomi się ponownie w tle.");
}
inline std::wstring steamLibraryText(const State& ui) {
    if (ui.library < 0 || ui.library >= static_cast<int>(ui.libraries.size())) return tr(L"Brak bibliotek Steam");
    const auto& folder = ui.libraries[static_cast<size_t>(ui.library)];
    return folder.path.wstring() + L"  ·  " + spaceText(folder.free, folder.total);
}
inline std::wstring action(const gog::InstallSnapshot& value);
inline std::wstring openBnetStatus(const State& ui) {
    const auto& s = ui.snapshot;
    if (s.waiting_for_game) return tr(L"Pobrano pozostałe pliki. Zamknij grę, aby dokończyć instalację.");
    if (s.state == gog::InstallState::ready || s.state == gog::InstallState::cancelled)
        return ui.resuming ? tr(L"Wstrzymano. Wznów pobieranie w tym samym folderze.") : tr(L"Wybierz folder gry. OpenBNet pobierze pliki bezpośrednio od Blizzard.");
    if (s.state == gog::InstallState::loading) return tr(L"Przygotowywanie…");
    if (s.state == gog::InstallState::completed) return tr(L"Zainstalowana w całości");
    return gog::installStatusText(s);
}
// The line under the game's name.
inline std::wstring statusText(const State& ui) {
    if (ui.steam) return steamInstallStatus(ui);
    if (updateReady(ui)) return updateStatus();
    switch (ui.game.source) {
    case GameSource::battlenet: return openBnetStatus(ui);
    case GameSource::xbox: return xbox_account::installStatusText(ui.snapshot);
    case GameSource::epic: return epic::installStatusText(ui.snapshot);
    case GameSource::itch: return itch::installStatusText(ui.snapshot);
    default: return gog::installStatusText(ui.snapshot);
    }
}
// What the first row says under sourceLabel(): the build to choose, or the helper that installs the game.
inline std::wstring sourceValue(const State& ui) {
    switch (ui.game.source) {
    case GameSource::battlenet: return ui.game.source_id == "WoWF" ? std::wstring(tr(L"OpenBNet · Gra wymaga abonamentu WoW lub czasu gry.")) : L"OpenBNet";
    case GameSource::xbox: return L"launchme-xbox " + std::wstring(xbox_account::helper_version);
    case GameSource::amazon: return L"Nile " + std::wstring(amazon::helper_version);
    case GameSource::epic: return ui.snapshot.choices.empty() ? L"Legendary 0.21.1" : variantText(ui);
    default: return variantText(ui);
    }
}
// How far the download is: Legendary reports hundredths of a percent, the others bytes. Empty: nothing to say yet.
inline std::wstring progressText(const State& ui) {
    const auto& state = ui.snapshot;
    if (ui.game.source == GameSource::epic) return state.total ? std::to_wstring(state.done / 100) + L"%" : std::wstring{};
    return std::to_wstring(state.done / (1024 * 1024)) + L" / " + std::to_wstring(state.total / (1024 * 1024)) + L" MiB";
}
inline std::wstring action(const State& ui) {
    if (ui.game.source == GameSource::battlenet) {
        if (ui.snapshot.busy() && ui.snapshot.state != gog::InstallState::installing) return tr(L"Wstrzymaj");
        if (ui.resuming && !ui.snapshot.busy() && ui.snapshot.state != gog::InstallState::completed) return tr(L"Wznów");
    }
    if (ui.steam) return ui.steam_busy ? tr(L"Przygotowywanie…") : tr(L"Zainstaluj");
    if (updateReady(ui)) return tr(L"Aktualizuj");
    return action(ui.snapshot);
}
inline std::wstring action(const gog::InstallSnapshot& value) {
    if (value.state == gog::InstallState::installing) return tr(L"Instalowanie…");
    if (value.busy()) return tr(L"Anuluj pobieranie");
    if (value.state == gog::InstallState::completed || value.error == gog::InstallError::cleanup) return tr(L"Gotowe");
    return value.state == gog::InstallState::error || value.state == gog::InstallState::cancelled ? tr(L"Ponów") : tr(L"Pobierz i zainstaluj");
}
}
