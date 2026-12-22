// macOS, "Gry Windows ze Steam" (Aurelia's setup page): how Steam's Windows games run. One of the ways
// at a time: the Windows Steam client in Wine, or a community patch of the Mac's own client
// (platform/steam_patch.hpp says what each does to Steam.app).
#include "launcher.hpp"
#include "../platform/steam_patch.hpp"
#include "../platform/text_encoding.hpp"

namespace {
using A = aurelia_ui::Action;
using P = aurelia_ui::Page;
}

void Launcher::aureliaWindowsRows() {
#ifdef __APPLE__
    auto& s = aurelia_ui_;
    s.title = tr(L"Gry Windows ze Steam");
    s.subtitle = tr(L"Wybierz jeden sposób. Gry sieciowe z anti-cheatem mogą nie działać w żadnym z nich.");
    const auto add = [&](A action, std::wstring title, std::wstring description, std::wstring value = {}) -> aurelia_ui::Row& {
        s.rows.push_back({std::move(title), std::move(description), std::move(value), action});
        return s.rows.back();
    };
    const auto mode = steam_patch::mode(settings_.steam_windows_mode);
    const int system = steam_patch::macosVersion();
    const auto way = [&](std::string_view id, std::wstring title, const steam_patch::Way& about, int needs) {
        auto& row = add(A::windows_mode, std::move(title), tr(about.what), needs > system ? tr(L"Wymaga macOS ") + std::to_wstring(needs) : std::wstring{});
        row.payload = text_encoding::wide(id);
        row.checked = mode == id;
        row.card = true;
        row.audience = tr(about.audience);
        for (const auto* gain : about.gains) row.facts.push_back({true, tr(gain)});
        for (const auto* cost : about.costs) row.facts.push_back({false, tr(cost)});
    };
    way(steam_patch::wine_mode, tr(L"Steam w Wine"), steam_patch::wineWay(), 0);
    for (const auto& project : steam_patch::projects()) way(project.id, project.name, project.way, project.needs_macos);

    if (const auto* project = steam_patch::project(mode)) {
        const auto status = steam_patch::inspect();
        const bool late = project->needs_macos > system;
        auto& install = add(A::patch_install, status.patched || status.leftovers ? tr(L"Zainstaluj patch ponownie") : tr(L"Zainstaluj patch"),
                            !status.steam ? tr(L"Najpierw zainstaluj Steam na Macu") :
                            status.leftovers ? tr(L"Steam działa teraz bez patcha: mogła go cofnąć aktualizacja") :
                            status.patched ? tr(L"Steam działa z patchem") : tr(L"Pobiera wersję ") + std::wstring(project->version) + tr(L" i otwiera jej instalator"),
                            steam_patch_busy_ ? tr(L"Pobieranie…") : std::wstring{});
        install.locked = late || !status.steam || steam_patch_busy_;
        if (status.patched || status.leftovers) {
            auto& undo = add(A::patch_undo, tr(L"Cofnij patch"), tr(L"Przywraca zwykły Steam. Gry zostają na dysku."));
            undo.danger = true; undo.locked = steam_patch_busy_;
        }
        add(A::patch_page, tr(L"Strona projektu"), {}, L"GitHub").payload = project->page;
        return;
    }
    if (!aurelia_authenticated_) {
        auto& row = add(A::none, tr(L"Steam dla Windows"), tr(L"Najpierw zaloguj się w Aurelii: to ona go instaluje i uruchamia"));
        row.locked = true;
        return;
    }
    if (settings_.aurelia_stand_in) { // Without the Steam client: nothing to install or sign in to.
        aureliaStandInRow();
        aureliaWindowsBuildsRow();
        return;
    }
    const auto& client = aurelia_steam_wine_;
    auto& row = add(A::steam_wine, tr(L"Steam dla Windows"), tr(L"Działa w Wine (Soju) i ma własne logowanie"),
                    aurelia_steam_wine_busy_ ? tr(L"Czekam na okno Steam…") : !client.known ? tr(L"Sprawdzanie…") :
                    !client.installed ? tr(L"Zainstaluj") : !client.signed_in ? tr(L"Zaloguj") : tr(L"Gotowy"));
    row.locked = !settings_.aurelia || aurelia_steam_wine_busy_ || !client.known;
    aureliaStandInRow();
    aureliaWindowsBuildsRow();
    if (client.installed) {
        auto& remove = add(A::steam_wine_remove, tr(L"Usuń Steam dla Windows"), {});
        remove.danger = true; remove.locked = aurelia_steam_wine_busy_;
    }
#endif
}

void Launcher::aureliaWindowsBuildsRow() {
    aurelia_ui::Row row{tr(L"Zawsze wersja dla Windows"), tr(L"Także wtedy, gdy gra ma wersję na Maca"), {}, A::windows_builds};
    row.toggle = true; row.checked = settings_.aurelia_windows_builds; row.locked = !settings_.aurelia;
    aurelia_ui_.rows.push_back(std::move(row));
}

// Downloads the project's package (kept for the undo) and opens it; its own window does the rest.
void Launcher::steamPatchOpen(bool undo) {
#ifdef __APPLE__
    const auto* project = steam_patch::project(settings_.steam_windows_mode);
    if (!project || steam_patch_busy_) return;
    steam_patch_busy_ = true;
    aurelia_ui_.status = tr(L"Pobieranie i sprawdzanie instalatora…");
    aureliaRows(); audio_.context();
    const auto alive = alive_; const auto hwnd = hwnd_;
    const auto done = [alive, hwnd, project, undo](steam_patch::Result result) {
        if (!alive->load()) return;
        auto message = std::make_unique<RemoteMessage>();
        message->run = [project, undo, result](Launcher& app) {
            using R = steam_patch::Result;
            app.steam_patch_busy_ = false;
            const std::wstring text = result == R::opened ? tr(undo ? project->undo_hint : project->install_hint) :
                                      result == R::network ? tr(L"Nie udało się pobrać instalatora. Sprawdź połączenie.") :
                                      result == R::checksum ? tr(L"Pobrany plik ma inną sumę kontrolną i został usunięty.") :
                                      result == R::failed ? tr(L"Nie udało się otworzyć instalatora.") : std::wstring{};
            if (app.aurelia_ui_.open && app.aurelia_ui_.page == P::windows) { app.aurelia_ui_.status = text; app.aureliaRows(); }
            else if (!text.empty()) app.showNotification(result == R::opened ? NotificationKind::launch : NotificationKind::error, project->name, text);
        };
        if (PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    };
    if (!work_.start([=, config = userConfigDirectory()] {
        try { done(steam_patch::open(*project, config, [alive] { return !alive->load(); })); }
        catch (...) { done(steam_patch::Result::failed); }
    })) done(steam_patch::Result::failed);
#else
    (void)undo;
#endif
}
