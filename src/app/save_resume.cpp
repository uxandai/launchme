// "Gdzie skończyłeś" (Ustawienia → Integracje i AI): reads local save progress for supported games
// on a worker thread, caches results by game ID, and feeds them to the description slot across TV
// and desktop layouts.
#include "launcher.hpp"

#include <algorithm>

const save_resume::Entry* Launcher::saveResumeFor(const Game& game) {
    if (!settings_.save_resume || !isGame(game)) return nullptr;
    const auto* spec = save_resume::match(game);
    if (!spec) return nullptr;
    const std::string id(spec->id);
    if (const auto it = save_resume_.entries.find(id); it != save_resume_.entries.end()) {
        return it->second && !it->second->empty() ? &*it->second : nullptr;
    }
    saveResumeRequest(id);
    return nullptr;
}

const save_resume::Entry* Launcher::saveResumePeek(const Game& game) const {
    if (!settings_.save_resume || !isGame(game)) return nullptr;
    const auto* spec = save_resume::match(game);
    if (!spec) return nullptr;
    const auto it = save_resume_.entries.find(spec->id);
    if (it == save_resume_.entries.end() || !it->second || it->second->empty()) return nullptr;
    return &*it->second;
}

void Launcher::saveResumeRequest(const std::string& id) {
    if (!save_resume_.reader || save_resume_.pending.contains(id)) return;
    save_resume_.pending.insert(id);
    const uint32_t generation = save_resume_.generation;
    auto reader = save_resume_.reader;
    runOnWorker(
        [reader = std::move(reader), id]() { return reader(id); },
        [generation, id](Launcher& app, std::optional<std::optional<save_resume::Entry>> result) {
            app.save_resume_.pending.erase(id);
            if (generation != app.save_resume_.generation) return;
            app.save_resume_.entries[id] = result ? *result : std::nullopt;
            if (app.settings_state_.at(settings_ui::Page::save_resume)) app.buildSettingsRows();
            InvalidateRect(app.hwnd_, nullptr, FALSE);
        });
}

void Launcher::saveResumeRefreshAll() {
    ++save_resume_.generation;
    save_resume_.entries.clear();
    save_resume_.pending.clear();
    save_resume_.catalog_scanned = false;
    save_resume_.catalog_scanning = false;
    if (!save_resume_.reader) {
        if (settings_state_.at(settings_ui::Page::save_resume)) buildSettingsRows();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    saveResumeScanCatalog(true);
}

void Launcher::saveResumeScanCatalog(bool force) {
    if (!save_resume_.reader) { save_resume_.catalog_scanned = true; return; }
    if (!force && (save_resume_.catalog_scanned || save_resume_.catalog_scanning)) return;
    save_resume_.catalog_scanning = true;
    const uint32_t generation = save_resume_.generation;
    auto reader = save_resume_.reader;
    std::vector<std::string> ids;
    for (const auto& item : save_resume::catalog()) ids.emplace_back(item.id);
    runOnWorker(
        [reader = std::move(reader), ids = std::move(ids)]() {
            std::map<std::string, std::optional<save_resume::Entry>> out;
            for (const auto& id : ids) out[id] = reader(id);
            return out;
        },
        [generation](Launcher& app, std::optional<std::map<std::string, std::optional<save_resume::Entry>>> result) {
            if (generation != app.save_resume_.generation) return;
            app.save_resume_.catalog_scanning = false;
            app.save_resume_.catalog_scanned = true;
            if (result) {
                for (auto& [id, entry] : *result) app.save_resume_.entries[id] = std::move(entry);
            }
            if (app.settings_state_.at(settings_ui::Page::save_resume)) app.buildSettingsRows();
            InvalidateRect(app.hwnd_, nullptr, FALSE);
        });
}

void Launcher::saveResumeSessionEnded(const Game& game) {
    const auto* spec = save_resume::match(game);
    if (!spec) return;
    const std::string id(spec->id);
    save_resume_.entries.erase(id);
    if (settings_.save_resume) saveResumeRequest(id);
}

std::vector<settings_ui::Row> Launcher::saveResumeSettingsRows() {
    using namespace settings_ui;
    saveResumeScanCatalog(false);
    std::vector<Row> rows;
    rows.push_back({Id::save_resume, Control::toggle, tr(L"Gdzie skończyłeś"),
        tr(L"Zastępuje opis gry misją, lokacją i statystykami z lokalnego zapisu (nawet gdy opis gry jest wyłączony)."),
        {}, settings_.save_resume});

    // Build a quick lookup of supported games present in the player's library.
    std::set<std::string> in_library;
    for (const auto& game : grouped_library_) {
        if (!isGame(game)) continue;
        if (const auto* spec = save_resume::match(game)) in_library.insert(spec->id);
    }

    bool first_game = true;
    for (const auto& spec : save_resume::catalog()) {
        std::wstring value;
        std::wstring desc;
        const auto found = save_resume_.entries.find(spec.id);
        if (save_resume_.catalog_scanning && found == save_resume_.entries.end()) {
            value = tr(L"Sprawdzanie…");
        } else if (found != save_resume_.entries.end() && found->second && !found->second->empty()) {
            value = tr(L"Zapis znaleziony");
            desc = found->second->title;
            if (!found->second->detail.empty()) desc += L" · " + found->second->detail;
            for (const auto& stat : found->second->stats) desc += L" · " + stat;
        } else if (in_library.contains(spec.id)) {
            value = tr(L"Brak zapisu");
            desc = tr(L"Gra w bibliotece — nie znaleziono jeszcze zapisu na dysku.");
        } else {
            value = tr(L"Obsługiwana");
            desc = tr(L"Obsługiwany format zapisu gry.");
        }
        Row row{Id::save_resume_game, Control::action, spec.name, std::move(desc), std::move(value)};
        row.key = spec.id;
        if (first_game) { row.section = tr(L"Rozpoznane gry"); first_game = false; }
        rows.push_back(std::move(row));
    }

    {
        Row refresh{Id::save_resume_refresh, Control::action, tr(L"Odśwież zapisy"),
            tr(L"Ponownie sprawdza lokalne zapisy obsługiwanych gier."),
            save_resume_.catalog_scanning ? tr(L"Sprawdzanie…") : tr(L"Odśwież")};
        rows.push_back(std::move(refresh));
    }
    {
        Row discord{Id::save_resume_discord, Control::action, L"Discord",
            tr(L"Nie ma tu Twojej gry? Zgłoś ją na Discordzie społeczności Launchme."),
            tr(L"Otwórz")};
        discord.section = tr(L"Brakuje Twojej gry?");
        rows.push_back(std::move(discord));
    }
    return rows;
}
