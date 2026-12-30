// "Gdzie skończyłeś" (Ustawienia → Integracje i AI): reads local save progress for supported games
// on a worker thread, caches results by game ID, optionally enriches entries with a cached 1-2
// sentence AI story synopsis (via the configured Companion AI provider), and feeds them to the
// description slot across TV and desktop layouts.
#include "launcher.hpp"
#include "../platform/unix_time.hpp"

#include <algorithm>

void Launcher::saveResumeEnsureCatalog() {
    if (!save_resume_.catalog_user_loaded) {
        save_resume_.catalog_user_loaded = true;
#ifndef LAUNCHME_UI_TEST
        save_resume::setUserCatalogDirectory(userConfigDirectory() / L"save_resume");
#endif
    }
    if (!save_resume_.synopsis_cache_loaded) {
        save_resume_.synopsis_cache_loaded = true;
#ifndef LAUNCHME_UI_TEST
        save_resume_.synopsis_cache.load(profileDirectory() / L"save_resume_cache.json");
#endif
    }
}

const save_resume::Entry* Launcher::saveResumeFor(const Game& game) {
    if (!settings_.save_resume || !isGame(game)) return nullptr;
    saveResumeEnsureCatalog();
    const auto* spec = save_resume::match(game);
    if (!spec) return nullptr;
    const std::string id(spec->id);
    if (const auto it = save_resume_.entries.find(id); it != save_resume_.entries.end()) {
        if (it->second && !it->second->empty()) {
            if (settings_.save_resume_ai && it->second->synopsis.empty()) {
                saveResumeRequestSynopsis(id, *it->second);
            }
            return &*it->second;
        }
        return nullptr;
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
    saveResumeEnsureCatalog();
    if (!save_resume_.reader || save_resume_.pending.contains(id)) return;
    save_resume_.pending.insert(id);
    const uint32_t generation = save_resume_.generation;
    auto reader = save_resume_.reader;
    runOnWorker(
        [reader = std::move(reader), id]() { return reader(id); },
        [generation, id](Launcher& app, std::optional<std::optional<save_resume::Entry>> result) {
            app.save_resume_.pending.erase(id);
            if (generation != app.save_resume_.generation) return;
            auto entry = result ? *result : std::nullopt;
            if (entry && !entry->empty()) {
                const auto key = save_resume::synopsis::keyFor(*entry, i18n::language());
                if (const auto cached = app.save_resume_.synopsis_cache.find(key)) {
                    entry->synopsis = *cached;
                }
            }
            app.save_resume_.entries[id] = entry;
            if (app.settings_.save_resume_ai && entry && !entry->empty() && entry->synopsis.empty()) {
                app.saveResumeRequestSynopsis(id, *entry);
            }
            if (app.settings_state_.at(settings_ui::Page::save_resume)) app.buildSettingsRows();
            InvalidateRect(app.hwnd_, nullptr, FALSE);
        });
}

void Launcher::saveResumeRequestSynopsis(const std::string& id, const save_resume::Entry& entry) {
    if (!settings_.save_resume_ai || entry.empty()) return;
    saveResumeEnsureCatalog();
    const auto lang = i18n::language();
    const auto cache_key = save_resume::synopsis::keyFor(entry, lang);
    if (const auto cached = save_resume_.synopsis_cache.find(cache_key)) {
        if (const auto it = save_resume_.entries.find(id); it != save_resume_.entries.end() && it->second) {
            it->second->synopsis = *cached;
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return;
    }
    const std::string pending_key = cache_key.serialize();
    if (save_resume_.synopsis_pending.contains(pending_key)) return;
    const auto* spec = save_resume::findById(id);
    if (!spec) return;

    save_resume_.synopsis_pending.insert(pending_key);
    const uint32_t generation = save_resume_.generation;
    const std::wstring game_name = spec->name;
    auto custom_gen = save_resume_.synopsis_generator;
    auto access = companionAccess();
    auto transport = companion_.post;

    runOnWorker(
        [custom_gen = std::move(custom_gen), access = std::move(access), transport = std::move(transport),
         game_name, entry, lang]() -> std::optional<std::wstring> {
            if (custom_gen) {
                auto raw = custom_gen(game_name, entry, lang);
                if (!raw || raw->empty()) return std::nullopt;
                auto clean = save_resume::synopsis::cleanReply(*raw);
                return clean.empty() ? std::nullopt : std::optional<std::wstring>(std::move(clean));
            }
#ifdef LAUNCHME_UI_TEST
            return std::nullopt;
#else
            const auto connection = access.resolve();
            if (!connection.ready()) return std::nullopt;
            const auto prompt = save_resume::synopsis::buildPrompt(game_name, entry, lang);
            std::vector<companion::Turn> turns;
            turns.push_back({true, prompt.user});
            const auto reply = companion::ask(connection, prompt.system, turns, transport, 180, 0.35f);
            if (!reply.ok || reply.text.empty()) return std::nullopt;
            auto clean = save_resume::synopsis::cleanReply(reply.text);
            return clean.empty() ? std::nullopt : std::optional<std::wstring>(std::move(clean));
#endif
        },
        [generation, id, cache_key, pending_key](Launcher& app, std::optional<std::optional<std::wstring>> result) {
            app.save_resume_.synopsis_pending.erase(pending_key);
            if (generation != app.save_resume_.generation) return;
            if (!result || !*result || (*result)->empty()) return;
            const std::wstring text = **result;
            app.save_resume_.synopsis_cache.put(cache_key, text, unix_time::now());
#ifndef LAUNCHME_UI_TEST
            app.save_resume_.synopsis_cache.save(app.profileDirectory() / L"save_resume_cache.json");
#endif
            if (const auto it = app.save_resume_.entries.find(id); it != app.save_resume_.entries.end() && it->second) {
                if (it->second->saved_at == cache_key.saved_at && it->second->save_size == cache_key.save_size) {
                    it->second->synopsis = text;
                }
            }
            if (app.settings_state_.at(settings_ui::Page::save_resume)) app.buildSettingsRows();
            InvalidateRect(app.hwnd_, nullptr, FALSE);
        });
}

void Launcher::saveResumeRefreshAll() {
    ++save_resume_.generation;
    save_resume_.entries.clear();
    save_resume_.pending.clear();
    save_resume_.synopsis_pending.clear();
    save_resume_.catalog_scanned = false;
    save_resume_.catalog_scanning = false;
#ifndef LAUNCHME_UI_TEST
    save_resume_.catalog_user_loaded = true;
    save_resume::setUserCatalogDirectory(userConfigDirectory() / L"save_resume");
#endif
    if (!save_resume_.reader) {
        if (settings_state_.at(settings_ui::Page::save_resume)) buildSettingsRows();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    saveResumeScanCatalog(true);
}

void Launcher::saveResumeScanCatalog(bool force) {
    saveResumeEnsureCatalog();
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
                for (auto& [id, entry] : *result) {
                    if (entry && !entry->empty()) {
                        const auto key = save_resume::synopsis::keyFor(*entry, i18n::language());
                        if (const auto cached = app.save_resume_.synopsis_cache.find(key)) entry->synopsis = *cached;
                    }
                    app.save_resume_.entries[id] = std::move(entry);
                }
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
    rows.push_back({Id::save_resume_ai, Control::toggle, tr(L"Streszczenie fabuły AI"),
        tr(L"Generuje 1–2 zdania podsumowania („co zrobiłeś i co teraz”) przez skonfigurowane AI. Zapisywane w pamięci podręcznej do kolejnej zmiany zapisu."),
        {}, settings_.save_resume_ai});

    // Build a quick lookup of supported games present in the player's library.
    std::set<std::string> in_library;
    for (const auto& game : grouped_library_) {
        if (!isGame(game)) continue;
        if (const auto* spec = save_resume::match(game)) in_library.insert(spec->id);
    }

    // Order games: local save found first, then owned in library, then other supported games.
    const auto all_games = save_resume::catalog();
    struct OrderedGame { const save_resume::SupportedGame* spec; int rank; };
    std::vector<OrderedGame> ordered;
    ordered.reserve(all_games.size());
    for (const auto& spec : all_games) {
        const auto found = save_resume_.entries.find(spec.id);
        int rank = 2;
        if (found != save_resume_.entries.end() && found->second && !found->second->empty()) rank = 0;
        else if (in_library.contains(spec.id)) rank = 1;
        ordered.push_back({&spec, rank});
    }
    std::stable_sort(ordered.begin(), ordered.end(), [](const OrderedGame& a, const OrderedGame& b) {
        return a.rank < b.rank;
    });

    const std::wstring section_title = std::wstring(tr(L"Rozpoznane gry")) + L" (" + std::to_wstring(ordered.size()) + L")";
    bool first_game = true;
    for (const auto& item : ordered) {
        const auto& spec = *item.spec;
        std::wstring value;
        std::wstring desc;
        const auto found = save_resume_.entries.find(spec.id);
        if (save_resume_.catalog_scanning && found == save_resume_.entries.end()) {
            value = tr(L"Sprawdzanie…");
        } else if (found != save_resume_.entries.end() && found->second && !found->second->empty()) {
            value = tr(L"Zapis znaleziony");
            desc = found->second->title;
            const auto& sub = !found->second->synopsis.empty() ? found->second->synopsis : found->second->detail;
            if (!sub.empty()) desc += L" \u00B7 " + sub;
            for (const auto& stat : found->second->stats) desc += L" \u00B7 " + stat;
        } else if (in_library.contains(spec.id)) {
            value = tr(L"Brak zapisu");
            desc = tr(L"Gra w bibliotece — nie znaleziono jeszcze zapisu na dysku.");
        } else {
            value = tr(L"Obsługiwana");
            desc = tr(L"Obsługiwany format zapisu gry.");
        }
        Row row{Id::save_resume_game, Control::action, spec.name, std::move(desc), std::move(value)};
        row.key = spec.id;
        if (first_game) { row.section = section_title; first_game = false; }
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
