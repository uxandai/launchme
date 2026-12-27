#pragma once
#include "../i18n/size_text.hpp"
#include "../store/amazon.hpp"
#include "../store/epic_account.hpp"
#include "../store/gog_install.hpp"
#include "../store/itch_install.hpp"
#include "../store/xbox_account.hpp"
#include "../library/steam_accounts.hpp"
#include "settings_view.hpp"

#include <algorithm>
#include <cstdio>
#include <map>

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
    // Steam (src/app/steam_install.cpp): the library folders with their free space and the chosen one.
    // steam_busy: the game is being handed to Steam; steam_sent: Steam has it, and steam_progress is what
    // its manifest says; steam_done: installed. steam_download, steam_disk: about how much, 0 unknown.
    bool steam = false, steam_busy = false, steam_sent = false, steam_done = false;
    bool steam_late = false; // Handed over a while ago, and Steam has not started.
    Installation steam_progress;
    // Aurelia downloads it instead of the client (src/app/aurelia_ui.cpp): the same card, paused and resumed
    // here. aurelia_listing: its libraries are being asked for; aurelia_backlog: nothing downloads it now.
    bool aurelia = false, aurelia_listing = false, aurelia_backlog = false;
    std::wstring aurelia_error;
    uint64_t steam_since = 0, steam_download = 0, steam_disk = 0;
    double speed_bps = 0; // What Pobierania measured for this game; 0: not known.
    std::vector<steam_accounts::Folder> libraries;
    int library = 0;
    // The optional parts (store/epic_extras.hpp): Epic's textures, voices and DLC, asked for when the dialog opens;
    // GOG's DLC, which come with its list of installers.
    // `picking`: the card shows them as a list. `extras_only`: Dodatki gry… of an installed game, the list alone.
    enum class Asked { no, waiting, known, failed } asked = Asked::no;
    epic::Extras extras;
    std::map<std::string, bool> dlc_switched; // GOG: kept while another system's installer, with other DLC, is looked at.
    gog::ExtrasChoice extras_before; // As they came: Zastosuj has something to do once they differ.
    bool picking = false, extras_only = false, extras_retried = false;
    int first = 0; // The list's first row on the screen.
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
    if (choice.bytes) add(size_text::of(choice.bytes));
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
// Shorten long install paths so they fit cleanly in the install card without clutter.
inline std::wstring shortPath(const std::filesystem::path& path) {
    if (path.empty()) return {};
    std::wstring text = path.lexically_normal().wstring();
    while (text.size() > 3 && (text.back() == L'\\' || text.back() == L'/')) text.pop_back();
    if (text.size() <= 34) return text;
    const wchar_t sep = std::filesystem::path::preferred_separator;
    // C:\Users\<name>\... -> ~\...
    if (text.size() > 10 && text[1] == L':' && text[2] == L'\\' &&
        (text[3] == L'U' || text[3] == L'u') && (text[4] == L's' || text[4] == L'S') &&
        (text[5] == L'e' || text[5] == L'E') && (text[6] == L'r' || text[6] == L'R') &&
        (text[7] == L's' || text[7] == L'S') && text[8] == L'\\') {
        if (const auto next = text.find(L'\\', 9); next != std::wstring::npos) {
            text = L"~" + text.substr(next);
            if (text.size() <= 38) return text;
        }
    }
    // Keep root + … + last two segments.
    std::vector<std::wstring> parts;
    size_t pos = 0;
    while (pos <= text.size()) {
        const auto slash = text.find_first_of(L"\\/", pos);
        const auto end = slash == std::wstring::npos ? text.size() : slash;
        if (end > pos) parts.push_back(text.substr(pos, end - pos));
        if (slash == std::wstring::npos) break;
        pos = slash + 1;
    }
    if (parts.size() >= 4) {
        std::wstring compact = parts.front() + sep + L"…" + sep + parts[parts.size() - 2] + sep + parts.back();
        if (compact.size() < text.size()) return compact;
    }
    return text;
}
// "812 GB wolne z 1,8 TB" for a library's drive.
inline std::wstring spaceText(uint64_t free, uint64_t total) {
    if (!total) return free ? size_text::of(free) + tr(L" wolne") : std::wstring(tr(L"wolne miejsce nieznane"));
    return size_text::of(free) + tr(L" wolne z ") + size_text::of(total);
}
// Steam's own work, told as the other stores' (install_card.hpp shows both alike).
inline gog::InstallSnapshot steamSnapshot(const State& ui) {
    using gog::InstallState;
    gog::InstallSnapshot out;
    if (ui.steam_done) { out.state = InstallState::completed; return out; }
    if (!ui.steam_busy && !ui.steam_sent) { out.state = ui.aurelia_error.empty() ? InstallState::ready : InstallState::error; return out; }
    switch (ui.steam_busy ? InstallPhase::none : ui.steam_progress.phase) {
    case InstallPhase::downloading: case InstallPhase::paused: out.state = InstallState::downloading; break;
    case InstallPhase::verifying: out.state = InstallState::verifying; break;
    case InstallPhase::staging: out.state = InstallState::installing; break;
    default: out.state = InstallState::loading; break;
    }
    out.done = ui.steam_progress.done; out.total = ui.steam_progress.total;
    return out;
}
inline std::wstring steamInstallStatus(const State& ui) {
    if (ui.steam_busy) return tr(L"Przekazuję grę do Steama. W razie potrzeby uruchomi się ponownie w tle.");
    if (ui.steam_sent && !ui.steam_done) switch (ui.steam_progress.phase) {
    case InstallPhase::paused: return ui.aurelia ? tr(L"Wstrzymano") : tr(L"Wstrzymano w Steamie");
    case InstallPhase::queued: return tr(L"W kolejce");
    case InstallPhase::downloading: case InstallPhase::verifying: case InstallPhase::staging: return gog::installStatusText(steamSnapshot(ui));
    case InstallPhase::allocating: return tr(L"Przygotowywanie…");
    default: if (ui.aurelia) return tr(L"Przygotowywanie…");
             return ui.steam_late ? tr(L"Steam jeszcze nie zaczął pobierania. Zajrzyj do jego okna.") : tr(L"Steam zaraz zacznie pobieranie…");
    }
    if (!ui.steam_done && !ui.aurelia_error.empty()) return ui.aurelia_error;
    std::wstring text;
    if (ui.steam_disk) {
        if (ui.steam_download) text = std::wstring(tr(L"Do pobrania ")) + L"~" + size_text::of(ui.steam_download) + L" · ";
        text += std::wstring(tr(L"na dysku ")) + L"~" + size_text::of(ui.steam_disk);
        if (ui.library >= 0 && ui.library < static_cast<int>(ui.libraries.size()))
            if (const auto& folder = ui.libraries[static_cast<size_t>(ui.library)]; folder.total && folder.free < ui.steam_disk) return text + tr(L" · Za mało miejsca");
        return text;
    }
    if (ui.aurelia) return tr(L"Pobieranie przez Aurelię do wybranej biblioteki.");
    return tr(L"Steam pobierze grę do wybranej biblioteki.");
}
inline std::wstring steamLibraryText(const State& ui) {
    if (ui.aurelia_listing) return tr(L"Wczytywanie…");
    if (ui.library < 0 || ui.library >= static_cast<int>(ui.libraries.size())) return tr(L"Brak bibliotek Steam");
    const auto& folder = ui.libraries[static_cast<size_t>(ui.library)];
    return shortPath(folder.path) + L"  ·  " + spaceText(folder.free, folder.total);
}
inline std::wstring action(const gog::InstallSnapshot& value);
inline std::wstring openBnetStatus(const State& ui) {
    const auto& s = ui.snapshot;
    if (s.waiting_for_game) return tr(L"Pobrano pozostałe pliki. Zamknij grę, aby dokończyć instalację.");
    if (s.state == gog::InstallState::ready || s.state == gog::InstallState::cancelled)
        return ui.resuming ? tr(L"Wstrzymano · wznów w tym samym folderze.") : tr(L"Pobieranie bezpośrednio przez OpenBNet.");
    if (s.state == gog::InstallState::loading) return tr(L"Przygotowywanie…");
    if (s.state == gog::InstallState::completed) return tr(L"Zainstalowana w całości");
    return gog::installStatusText(s);
}
// The chosen build has DLC that only GOG's own installer adds.
inline bool dlcOnSite(const State& ui) {
    const auto& choices = ui.snapshot.choices;
    return ui.game.source == GameSource::gog && ui.variant >= 0 && ui.variant < static_cast<int>(choices.size()) && choices[static_cast<size_t>(ui.variant)].dlc_on_site;
}
// "2,0 GB / 22,6 GB": how much of the optional parts is chosen; empty while no size is known.
inline std::wstring extrasSize(const State& ui) {
    if (ui.asked != State::Asked::known) return {};
    const auto chosen = epic::partSizes(ui.extras, false), all = epic::partSizes(ui.extras, true);
    const bool disk = all.disk != 0; // GOG tells what there is to download, Epic also what it takes.
    const auto now = disk ? chosen.disk : chosen.download, most = disk ? all.disk : all.download;
    if (!most) return {};
    return now == most ? size_text::of(most) : (now ? size_text::of(now) : std::wstring(L"0")) + L" / " + size_text::of(most);
}
inline bool extrasChanged(const State& ui) { return ui.asked == State::Asked::known && epic::extrasChoice(ui.extras) != ui.extras_before; }
// "Tekstury wysokiej jakości, polski": what is chosen beside the game.
inline std::wstring extrasText(const State& ui) {
    if (ui.asked == State::Asked::waiting) return tr(L"Sprawdzam dodatki…");
    if (dlcOnSite(ui)) return tr(L"DLC do wersji na macOS pobierzesz ze strony GOG.");
    std::wstring text;
    for (const auto& item : ui.extras.items) if (item.on) text += (text.empty() ? L"" : L", ") + item.name;
    return text.empty() ? std::wstring(tr(L"Tylko sama gra")) : text;
}
// "Do pobrania 31,2 GB, na dysku 78 GB"; for an installed game, what its new choice changes.
inline std::wstring sizeText(const State& ui) {
    if (ui.asked != State::Asked::known) return {};
    if (ui.game.source == GameSource::gog) { // The game itself again only when it is new or updated; its DLC then too.
        uint64_t bytes = 0;
        if (!ui.extras_only) if (const auto found = ui.extras.sizes.find(""); found != ui.extras.sizes.end()) bytes = found->second.download;
        for (const auto& item : ui.extras.items) if (item.on && !(ui.extras_only && item.fixed)) bytes += item.download;
        return bytes ? std::wstring(tr(L"Do pobrania ")) + size_text::of(bytes) : std::wstring{};
    }
    const auto now = epic::chosenSizes(ui.extras);
    if (ui.extras.installed) {
        auto before = ui.extras;
        for (auto& item : before.items) item.on = item.dlc ? std::find(ui.extras_before.dlc.begin(), ui.extras_before.dlc.end(), item.id) != ui.extras_before.dlc.end() :
            std::all_of(item.tags.begin(), item.tags.end(), [&](const auto& tag) { return std::find(ui.extras_before.tags.begin(), ui.extras_before.tags.end(), tag) != ui.extras_before.tags.end(); });
        const auto was = epic::chosenSizes(before);
        if (now.disk > was.disk) return std::wstring(tr(L"Na dysku przybędzie ")) + size_text::of(now.disk - was.disk);
        if (now.disk < was.disk) return std::wstring(tr(L"Na dysku zwolni się ")) + size_text::of(was.disk - now.disk);
        return {};
    }
    if (!now.disk) return {};
    return (now.download ? std::wstring(tr(L"Do pobrania ")) + size_text::of(now.download) + L" · " : std::wstring{}) + tr(L"na dysku ") + size_text::of(now.disk);
}
inline std::wstring extrasStatus(const State& ui) {
    switch (ui.asked) {
    case State::Asked::waiting: return tr(L"Sprawdzam dodatki…");
    case State::Asked::known: break;
    default: return ui.game.source == GameSource::gog ? gog::installStatusText(ui.snapshot) : std::wstring(tr(L"Nie udało się sprawdzić dodatków. Sprawdź połączenie i konto Epic."));
    }
    if (dlcOnSite(ui) && ui.extras.items.empty()) return extrasText(ui);
    if (ui.extras.items.empty()) return tr(L"Ta gra nie ma dodatków do wyboru.");
    return sizeText(ui);
}
// The line under the game's name.
inline std::wstring statusText(const State& ui) {
    if (ui.extras_only && !ui.snapshot.busy() && ui.snapshot.state != gog::InstallState::completed && ui.snapshot.state != gog::InstallState::error &&
        ui.snapshot.state != gog::InstallState::cancelled) return extrasStatus(ui);
    if (ui.steam) return steamInstallStatus(ui);
    if (updateReady(ui)) return updateStatus();
    switch (ui.game.source) {
    case GameSource::battlenet: return openBnetStatus(ui);
    case GameSource::xbox: return xbox_account::installStatusText(ui.snapshot);
    case GameSource::epic: {
        const auto size = ui.snapshot.state == gog::InstallState::ready || ui.snapshot.state == gog::InstallState::none ? sizeText(ui) : std::wstring{};
        return size.empty() ? epic::installStatusText(ui.snapshot) : size;
    }
    case GameSource::itch: return itch::installStatusText(ui.snapshot);
    default: {
        const auto size = ui.game.source == GameSource::gog && ui.snapshot.state == gog::InstallState::ready ? sizeText(ui) : std::wstring{};
        return size.empty() ? gog::installStatusText(ui.snapshot) : size;
    }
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
// How far the download is, in bytes; Legendary's own percent (hundredths of 10000) until it tells the size. Empty: nothing to say yet.
inline std::wstring progressText(const State& ui) {
    const auto state = ui.steam ? steamSnapshot(ui) : ui.snapshot;
    if (ui.game.source == GameSource::epic && state.total <= 10000) return state.total ? std::to_wstring(state.done / 100) + L"%" : std::wstring{};
    return size_text::of(state.done) + L" / " + size_text::of(state.total);
}
inline std::wstring action(const State& ui) {
    if (ui.game.source == GameSource::battlenet) {
        if (ui.snapshot.busy() && ui.snapshot.state != gog::InstallState::installing) return tr(L"Wstrzymaj");
        if (ui.resuming && !ui.snapshot.busy() && ui.snapshot.state != gog::InstallState::completed) return tr(L"Wznów");
    }
    if (ui.aurelia && !ui.steam_done && ui.steam_sent) return ui.aurelia_backlog ? tr(L"Wznów") : tr(L"Wstrzymaj");
    if (ui.aurelia && !ui.steam_done && !ui.aurelia_error.empty()) return tr(L"Ponów");
    if (ui.steam) return ui.steam_done ? tr(L"Gotowe") : ui.steam_busy || ui.steam_sent ? tr(L"Pokaż w Steamie") : tr(L"Pobierz i zainstaluj");
    if (updateReady(ui)) return tr(L"Aktualizuj");
    if (ui.extras_only && !ui.snapshot.busy() && ui.snapshot.state != gog::InstallState::completed) return tr(L"Zastosuj");
    return action(ui.snapshot);
}
inline std::wstring action(const gog::InstallSnapshot& value) {
    if (value.state == gog::InstallState::installing) return tr(L"Instalowanie…");
    if (value.busy()) return tr(L"Anuluj pobieranie");
    if (value.state == gog::InstallState::completed || value.error == gog::InstallError::cleanup) return tr(L"Gotowe");
    return value.state == gog::InstallState::error || value.state == gog::InstallState::cancelled ? tr(L"Ponów") : tr(L"Pobierz i zainstaluj");
}
}
