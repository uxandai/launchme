// "Gdzie skończyłeś" (Ustawienia → Integracje i AI): reads local save progress for supported games
// on a worker thread, caches results by game ID, optionally enriches entries with a cached 1-2
// sentence AI story synopsis (via the configured Companion AI provider), and feeds them to the
// description slot across TV and desktop layouts.
#include "launcher.hpp"
#include "../platform/unix_time.hpp"

#include <algorithm>

namespace {
auto synopsisKey(const save_resume::Entry& entry, uint64_t account) {
    auto key = save_resume::synopsis::keyFor(entry, i18n::language());
    key.game_id = std::to_string(account) + ":" + key.game_id;
    return key;
}
}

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
    if (save_resume_.pending.contains(id)) return;
    auto reader = save_resume_.readerFor(account_);
    if (!reader) return;
    save_resume_.pending.insert(id);
    const uint32_t generation = save_resume_.generation;
    runOnWorker(
        [reader = std::move(reader), id]() { return reader(id); },
        [generation, id](Launcher& app, std::optional<std::optional<save_resume::Entry>> result) {
            if (generation != app.save_resume_.generation) return;
            app.save_resume_.pending.erase(id);
            auto entry = result ? *result : std::nullopt;
            if (entry && !entry->empty()) {
                const auto key = synopsisKey(*entry, app.account_);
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
    const auto cache_key = synopsisKey(entry, account_);
    if (const auto cached = save_resume_.synopsis_cache.find(cache_key)) {
        if (const auto it = save_resume_.entries.find(id); it != save_resume_.entries.end() && it->second) {
            it->second->synopsis = *cached;
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return;
    }
    const std::string pending_key = cache_key.serialize();
    if (save_resume_.synopsis_pending.contains(pending_key)) return;
    // The paint path asks on every frame. Retry a failed save twice, after 30 and 60 seconds.
    if (const auto retry = save_resume_.synopsis_retries.find(pending_key); retry != save_resume_.synopsis_retries.end() &&
        (retry->second.failures >= 3 || GetTickCount64() < retry->second.next_at)) return;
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
            if (generation != app.save_resume_.generation) return;
            app.save_resume_.synopsis_pending.erase(pending_key);
            if (!result || !*result || (*result)->empty()) {
                auto& retry = app.save_resume_.synopsis_retries[pending_key];
                retry.next_at = GetTickCount64() + 30000ull * ++retry.failures;
                return;
            }
            app.save_resume_.synopsis_retries.erase(pending_key);
            const std::wstring text = **result;
            app.save_resume_.synopsis_cache.put(cache_key, text, unix_time::now());
#ifndef LAUNCHME_UI_TEST
            app.save_resume_.synopsis_cache.save(profileDirectory() / L"save_resume_cache.json");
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
    save_resume_.resetReads();
#ifndef LAUNCHME_UI_TEST
    save_resume_.catalog_user_loaded = true;
    save_resume::setUserCatalogDirectory(userConfigDirectory() / L"save_resume");
#endif
    if (!save_resume_.readerFor(account_)) {
        if (settings_state_.at(settings_ui::Page::save_resume)) buildSettingsRows();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    saveResumeScanCatalog(true);
}

void Launcher::saveResumeScanCatalog(bool force) {
    saveResumeEnsureCatalog();
    auto reader = save_resume_.readerFor(account_);
    if (!reader) { save_resume_.catalog_scanned = true; return; }
    if (!force && (save_resume_.catalog_scanned || save_resume_.catalog_scanning)) return;
    save_resume_.catalog_scanning = true;
    const uint32_t generation = save_resume_.generation;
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
                        const auto key = synopsisKey(*entry, app.account_);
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
    if (settings_.save_resume) {
        rows.push_back({Id::save_resume_ai, Control::toggle, tr(L"Streszczenie fabuły AI"),
            tr(L"Generuje 1–2 zdania podsumowania („co zrobiłeś i co teraz”) przez skonfigurowane AI. Zapisywane w pamięci podręcznej do kolejnej zmiany zapisu."),
            {}, settings_.save_resume_ai});
    }

    const size_t total_games = save_resume::catalog().size();
    size_t found_saves = 0;
    for (const auto& [_, entry] : save_resume_.entries) {
        if (entry && !entry->empty()) ++found_saves;
    }
    std::wstring refresh_desc = std::wstring(tr(L"Ponownie sprawdza lokalne zapisy obsługiwanych gier."));
    if (total_games > 0) {
        refresh_desc += L" (" + std::to_wstring(total_games) + L" · " +
                        std::wstring(tr(L"Zapis znaleziony")) + L": " + std::to_wstring(found_saves) + L")";
    }
    {
        Row refresh{Id::save_resume_refresh, Control::action, tr(L"Odśwież zapisy"),
            std::move(refresh_desc),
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
