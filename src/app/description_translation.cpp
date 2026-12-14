// Tłumacz opisy gier (Ustawienia → Media i dane): a game's description shown in the chosen language,
// whether its sources wrote it (RAWG, GOG, the stores, ScreenScraper) or Edytuj metadane's "Znajdź" kept
// it. DeepL translates it with the player's free key, or the assistant's model with "Niech model asystentki
// tłumaczy opisy gier" while she is on. One text at a time on a worker: what is on screen first, then the
// games around the focus (the dashboard's recently played row among them). Each text is translated once per
// language and kept on disk (src/library/description_translation.hpp); one already in that language (the
// player's own Polish, say) is never sent.
#include "launcher.hpp"
#include "../library/description_translation.hpp"

namespace dt = description_translation;

namespace {
struct TranslationJob {
    std::string id;
    std::wstring text;
    dt::Language target = dt::Language::pl;
    bool model = false;
    CompanionAccess access;
    companion::Post model_post;
    std::function<HttpResponse(const std::wstring&, const std::wstring&, const std::string&)> post;
    std::function<std::wstring()> key;
    std::filesystem::path folder;
};
dt::Result translate(const TranslationJob& job, bool& cached) {
    cached = false;
    if (auto stored = dt::load(job.folder, job.target, job.text)) { cached = true; return {true, std::move(*stored)}; }
    dt::Result result;
    if (job.model) {
        const auto connection = job.access.resolve();
        if (!connection.ready()) { result.error = tr(L"Asystentka nie ma połączenia z modelem."); return result; }
        const auto reply = companion::ask(connection, dt::modelPrompt(job.target), {{true, job.text}}, job.model_post, dt::modelTokens(job.text), 0.2f);
        if (!reply.ok) {
            result.error = reply.error.empty() ? std::wstring(tr(L"Asystentka nie przetłumaczyła opisu.")) : reply.error;
            result.status = reply.status;
            return result;
        }
        result = dt::modelRead(reply.raw.empty() ? reply.text : reply.raw, job.text);
    } else {
        const auto key = job.key ? job.key() : std::wstring{};
        if (key.empty()) { result.error = tr(L"Dodaj darmowy klucz DeepL w Ustawieniach → Media i dane → Klucze usług."); return result; }
        result = dt::deeplRead(job.post(dt::deeplEndpoint(key), dt::deeplHeaders(key), dt::deeplBody(job.text, job.target)), job.text, job.target);
    }
    if (result.ok) dt::save(job.folder, job.target, job.text, result.text);
    return result;
}
std::wstring grouped(uint64_t value) { // 123 456 (a narrow no-break space between thousands).
    auto digits = std::to_wstring(value);
    for (ptrdiff_t at = static_cast<ptrdiff_t>(digits.size()) - 3; at > 0; at -= 3) digits.insert(static_cast<size_t>(at), 1, L' ');
    return digits;
}
constexpr size_t waiting_cap = 24;
constexpr size_t prefetch_reach = 8; // Games on each side of the focus translated ahead.
} // namespace

dt::Language Launcher::descriptionLanguage() const {
    if (const auto chosen = dt::fromCode(settings_.translate_language)) return *chosen;
    switch (i18n::language()) {
    case i18n::Language::en: return dt::Language::en;
    case i18n::Language::de: return dt::Language::de;
    case i18n::Language::es: return dt::Language::es;
    case i18n::Language::fr: return dt::Language::fr;
    case i18n::Language::pt_br: return dt::Language::pt_br;
    default: return dt::Language::pl;
    }
}

bool Launcher::descriptionsByModel() const { return settings_.companion && settings_.companion_translates; }

std::wstring Launcher::descriptionTranslationNote() {
    auto& state = description_translation_;
    std::wstring note = tr(L"Opisy gier (także te z Właściwości gry → Ogólne) w wybranym języku; te już w nim napisane zostają bez zmian.");
    note += L" ";
    const bool key = storedUserSecret(L"deepl_api_key.txt");
    if (descriptionsByModel()) note += tr(L"Tłumaczy model asystentki.");
    else if (key) note += tr(L"Tłumaczy DeepL.");
    else note += tr(L"Potrzebny darmowy klucz DeepL (Klucze usług) albo model asystentki (jej ustawienia).");
    if (!settings_.translate_descriptions) return note;
    // What is done so far, and what is left of DeepL's month: read on a worker, the row rebuilt when known.
    const auto now = std::chrono::steady_clock::now();
    if (!state.stats_busy && runtime_started_ && now - state.stats_at >= std::chrono::seconds(20)) {
        state.stats_busy = true;
        state.stats_at = now;
        const bool ask_deepl = key && !descriptionsByModel();
        const auto folder = userConfigDirectory() / L"translations";
        const auto target = descriptionLanguage();
        const auto post = uiPost();
        const auto get = state.get;
        const auto read_key = state.key;
        const bool started = work_.start([post, folder, target, ask_deepl, get, read_key] {
            const auto count = dt::cachedCount(folder, target);
            std::optional<dt::Usage> usage;
            if (ask_deepl) {
                const auto secret = read_key ? read_key() : std::wstring{};
                if (!secret.empty()) usage = dt::deeplUsageRead(get(dt::deeplUsageEndpoint(secret), dt::deeplHeaders(secret)));
            }
            post([count, usage](Launcher& app) {
                auto& stats = app.description_translation_;
                stats.stats_busy = false;
                stats.cached = count;
                stats.usage = usage;
                if (app.settingsOpen()) app.buildSettingsRows();
            });
        }, [post](std::exception_ptr) { post([](Launcher& app) { app.description_translation_.stats_busy = false; }); });
        if (!started) state.stats_busy = false;
    }
    if (state.cached) note += L" " + std::wstring(tr(L"Przetłumaczone opisy:")) + L" " + grouped(state.cached) + L".";
    if (state.usage && !descriptionsByModel())
        note += L" " + std::wstring(tr(L"DeepL w tym miesiącu:")) + L" " + grouped(state.usage->used) + L" / " + grouped(state.usage->limit) + L" " + tr(L"znaków") + L".";
    return note;
}

bool Launcher::queueDescriptionTranslation(const std::wstring& text, bool first) {
    auto& state = description_translation_;
    const auto target = descriptionLanguage();
    const auto id = std::string(dt::code(target)) + ":" + dt::fingerprint(text);
    if (const auto found = state.known.find(id); found != state.known.end()) {
        if (found->second || !first) return false;
        // Waiting behind the games around the focus: the one on screen goes first.
        const auto waiting = std::find_if(state.waiting.begin(), state.waiting.end(), [&](const auto& item) { return item.first == id; });
        if (waiting != state.waiting.end() && waiting != state.waiting.begin()) { auto item = std::move(*waiting); state.waiting.erase(waiting); state.waiting.push_front(std::move(item)); }
        return false;
    }
    // Stopped (no key, the limit...): nothing is asked, so the text is not even read for its language.
    if (state.stopped) return false;
    if (!dt::needsTranslation(text, target)) { state.known.emplace(id, std::wstring{}); return false; }
    if (state.waiting.size() >= waiting_cap) {
        if (!first) return false;
        // Never leave the visible description out of a full queue.
        state.known.erase(state.waiting.back().first);
        state.waiting.pop_back();
    }
    state.known.emplace(id, std::nullopt);
    if (first) state.waiting.emplace_front(id, text);
    else state.waiting.emplace_back(id, text);
    return true;
}

std::wstring Launcher::translatedDescription(const std::wstring& text) {
    if (!settings_.translate_descriptions || text.empty()) return text;
    auto& state = description_translation_;
    const auto target = descriptionLanguage();
    // Asked every frame by the screens that show it: the same text answers as before without being
    // hashed and read for its language again, until something it depends on changes.
    for (const auto& answer : state.answers)
        if (answer.valid && answer.revision == state.revision && answer.target == target && answer.text == text) return answer.shown;
    auto shown = translatedDescriptionNow(text, target);
    auto& answer = state.answers[state.next_answer++ % state.answers.size()];
    answer = {text, shown, target, state.revision, true};
    return shown;
}

std::wstring Launcher::translatedDescriptionNow(const std::wstring& text, description_translation::Language target) {
    auto& state = description_translation_;
    const auto id = std::string(dt::code(target)) + ":" + dt::fingerprint(text);
    const auto shown = [&]() -> std::optional<std::wstring> {
        const auto found = state.known.find(id);
        if (found == state.known.end() || !found->second) return std::nullopt;
        return found->second->empty() ? text : *found->second; // Empty: it needs none.
    };
    if (const auto known = shown()) return *known;
    const bool probe = runtime_started_ && (state.busy || state.stopped) && !state.known.contains(id);
    const bool queued = queueDescriptionTranslation(text, true);
    if (probe && (queued || state.stopped)) {
        // A slow request for another game (or a refused key) must not block a disk hit.
        // On a miss the existing serial queue still owns all network work.
        state.known.try_emplace(id, std::nullopt);
        runOnWorker([folder = userConfigDirectory() / L"translations", target, text] {
            return dt::load(folder, target, text).value_or(std::wstring{});
        }, [generation = state.generation, id](Launcher& app, std::optional<std::wstring> cached) {
            auto& current = app.description_translation_;
            if (generation != current.generation || !cached || cached->empty()) return;
            const auto found = current.known.find(id);
            if (found == current.known.end() || found->second) return;
            std::erase_if(current.waiting, [&](const auto& item) { return item.first == id; });
            found->second = std::move(*cached);
            ++current.revision;
            app.desktop_details_key_.clear();
            InvalidateRect(app.hwnd_, nullptr, FALSE);
        });
    }
    pumpDescriptionTranslations();
    return shown().value_or(text); // UI tests answer at once.
}

std::wstring Launcher::storedDescription(const Game& game) const {
    if (const auto* own = metadataOverride(game); own && !own->description.empty()) return own->description;
    if (const auto* local = localDetails(game); local && !local->description.empty()) return local->description;
    if (steamArtwork(game) && game.app_id)
        if (const auto* preview = preview_.find(game); preview && !preview->description.empty()) return preview->description;
    return {};
}

void Launcher::prefetchDescriptionTranslations() {
    auto& state = description_translation_;
    if (!settings_.translate_descriptions || state.stopped || state.busy || !state.waiting.empty() || cards_.empty() || settingsOpen()) return;
    const auto now = std::chrono::steady_clock::now();
    if (now - state.prefetch_at < std::chrono::milliseconds(700)) return;
    state.prefetch_at = now;
    // The focus outwards: the focused game, then its neighbours one step at a time.
    const auto focus = std::min(selected_, cards_.size() - 1);
    bool queued = false;
    for (size_t step = 0; step <= prefetch_reach && !queued; ++step) {
        for (const int side : {1, -1}) {
            if (step == 0 && side < 0) continue;
            const auto at = static_cast<ptrdiff_t>(focus) + side * static_cast<ptrdiff_t>(step);
            if (at < 0 || at >= static_cast<ptrdiff_t>(cards_.size())) continue;
            const auto& game = cards_[static_cast<size_t>(at)].game;
            if (!isGame(game)) continue;
            if (const auto text = storedDescription(game); !text.empty() && queueDescriptionTranslation(text, false)) { queued = true; break; }
        }
    }
    if (queued) pumpDescriptionTranslations();
}

void Launcher::pumpDescriptionTranslations() {
    auto& state = description_translation_;
    if (state.busy || state.stopped || state.waiting.empty()) return;
    TranslationJob job;
    job.id = std::move(state.waiting.front().first);
    job.text = std::move(state.waiting.front().second);
    state.waiting.pop_front();
    job.target = descriptionLanguage();
    job.model = descriptionsByModel();
    if (job.model) { job.access = companionAccess(); job.model_post = companion_.post; }
    job.post = state.post;
    job.key = state.key;
    job.folder = userConfigDirectory() / L"translations";
    state.busy = true;
    const auto generation = state.generation;
    if (!runtime_started_) { // UI tests: their transport answers at once.
        bool cached = false;
        auto result = translate(job, cached);
        descriptionTranslated(generation, job.id, std::move(result), cached);
        return;
    }
    const auto post = uiPost();
    const auto id = job.id;
    const bool started = work_.start([job = std::move(job), generation, post] {
        bool cached = false;
        auto result = translate(job, cached);
        post([generation, id = job.id, result = std::move(result), cached](Launcher& app) mutable { app.descriptionTranslated(generation, id, std::move(result), cached); });
    }, [generation, id, post](std::exception_ptr) {
        post([generation, id](Launcher& app) { app.descriptionTranslated(generation, id, dt::Result{false, {}, tr(L"Nie udało się przetłumaczyć opisu.")}, false); });
    });
    if (!started) state.busy = false;
}

void Launcher::descriptionTranslated(uint32_t generation, const std::string& id, dt::Result result, bool cached) {
    auto& state = description_translation_;
    state.busy = false; // The worker is free, whatever generation it answered for.
    if (generation != state.generation) { pumpDescriptionTranslations(); return; } // Settings changed meanwhile: the next one.
    ++state.revision;
    if (result.ok) {
        state.known[id] = std::move(result.text);
        if (!cached) ++state.cached; // DeepL's usage is read again with the next look at Media i dane.
        desktop_details_key_.clear(); // The pane, the cards and Krótki opis read it again.
        InvalidateRect(hwnd_, nullptr, FALSE);
    } else {
        // No key, a refused one, the month's limit, no network or no model: nothing more this run (or until
        // the settings change); the descriptions stay as they were written.
        state.stopped = true;
        state.waiting.clear();
        if (!result.error.empty()) showNotification(NotificationKind::error, tr(L"Tłumaczenie opisów gier"), result.error);
    }
    pumpDescriptionTranslations();
}

void Launcher::descriptionTranslationReset() {
    auto& state = description_translation_;
    ++state.generation;
    ++state.revision;
    state.known.clear(); state.waiting.clear();
    // `busy` stays: a text still with the worker finishes first (its answer is dropped), so two never run at once.
    state.stopped = false;
    state.stats_at = {};
    desktop_details_key_.clear();
    InvalidateRect(hwnd_, nullptr, FALSE);
}
