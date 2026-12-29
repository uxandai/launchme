// Ustawienia → Integracje i AI → Model AI with Ollama chosen: the models worth having on this computer, each
// downloaded and chosen with one press, how much memory hers takes now, and what happens to it while a
// game runs. A game gets the memory back before it starts: the model leaves it, nothing else does (her
// conversations, notes, play history and play time live in files and never depended on it).
#include "launcher.hpp"
#include "../net/companion_providers.hpp"
#include "../platform/hardware_profile.hpp"

namespace ollama = companion::ollama;
using settings_ui::Control;
using settings_ui::Id;
using settings_ui::Row;

namespace {
constexpr const wchar_t* ollama_download_page = L"https://ollama.com/download";

std::wstring gigabytes(uint64_t bytes) {
    const auto tenths = (bytes + 50'000'000) / 100'000'000;
    return std::to_wstring(tenths / 10) + (i18n::english() ? L"." : L",") + std::to_wstring(tenths % 10) + L" GB";
}
ollama::Memory thisComputer() {
    const auto machine = readHardwareProfile();
    ollama::Memory memory{machine.ram_mb, machine.vram_mb, false};
#if defined(__APPLE__) && defined(__aarch64__)
    memory.shared = true;
#endif
    return memory;
}
const wchar_t* fitText(ollama::Fit fit, bool shared) {
    if (shared && fit != ollama::Fit::heavy) return fit == ollama::Fit::good ? trKey(L"Zmieści się w pamięci.") : trKey(L"Zmieści się na styk, dla gry zostanie mało pamięci.");
    return fit == ollama::Fit::good ? trKey(L"Zmieści się na twojej karcie.") : fit == ollama::Fit::tight ? trKey(L"Nie zmieści się cały na karcie, będzie wolniejszy.")
                                                                             : trKey(L"Za duży na ten komputer.");
}
}

bool Launcher::companionOllamaHere() const {
    return settings_.companion && settings_.companion_provider == AppSettings::CompanionProvider::ollama && ollama::here(companionAccess().resolve().host);
}

// A game has the computer now and her model was asked to make room: only what the player writes to her
// wakes it. Everything she does on her own waits, or comes from her offline words.
bool Launcher::companionModelRests() const {
    return companion_ollama_.resting && (pending_launch_ || anyActiveSession()) &&
        settings_.companion_model_in_game != AppSettings::CompanionModelInGame::keep && companionOllamaHere();
}

// Before a game starts. The launch never waits for it: the request goes out at once, and the server drops
// the model as soon as the answer in progress (if any) ends, long before the game asks for memory.
void Launcher::companionModelRelease() {
    if ((companion_ollama_.resting && anyActiveSession()) || settings_.companion_model_in_game == AppSettings::CompanionModelInGame::keep || !companionOllamaHere()) return;
    companion_ollama_.resting = true;
    companion_ollama_.released.clear();
    companionModelUnload(true);
}

void Launcher::companionModelUnload(bool for_game) {
    const auto post = uiPost();
    work_.start([post, for_game, access = companionAccess(), transport = companion_.post] {
        const auto connection = access.resolve();
        const auto server = ollama::look(connection, transport);
        // Only hers: another program's model on the same server is not ours to stop.
        const auto name = connection.model.empty() ? ollama::pick(server.installed) : connection.model;
        const auto* loaded = server.inMemory(name);
        const bool freed = loaded && ollama::release(connection, loaded->name, transport);
        post([for_game, freed, name = loaded ? loaded->name : std::string{}](Launcher& app) {
            if (for_game && freed) app.companion_ollama_.released = name;
            if (for_game && freed && !app.companion_ollama_.resting) app.companionModelReturn(); // The game was over before the answer came.
            app.companionOllamaLook(true);
        });
    });
}

// The last game ended. "Wraca po grze": the model it pushed out is loaded again; otherwise it comes back
// with the next message.
void Launcher::companionModelReturn() {
    companion_ollama_.resting = false;
    pumpDescriptionTranslations(); // Those that waited for the game to end.
    const auto name = std::exchange(companion_ollama_.released, {});
    if (name.empty() || settings_.companion_model_in_game != AppSettings::CompanionModelInGame::reload || !companionOllamaHere()) return;
    const auto post = uiPost();
    work_.start([post, name, access = companionAccess(), transport = companion_.post] {
        ollama::load(access.resolve(), name, transport);
        post([](Launcher& app) { app.companionOllamaLook(true); });
    });
}

// What the server has and holds in memory: when the page opens, and after anything that changes it.
void Launcher::companionOllamaLook(bool again) {
    auto& state = companion_ollama_;
    if (!settings_state_.at(settings_ui::Page::companion_model) || !settingsOpen() || settings_.companion_provider != AppSettings::CompanionProvider::ollama) return;
    const auto host = companionAccess().resolve().host;
    if (state.looking || (state.looked && state.host == host && !again)) return;
    state.looking = true;
    const auto post = uiPost();
    const bool known = state.memory.ram_mb != 0;
    work_.start([post, host, known, measure = state.measure, access = companionAccess(), transport = companion_.post] {
        auto server = ollama::look(access.resolve(), transport);
        const auto memory = known ? ollama::Memory{} : measure ? measure() : thisComputer();
        post([host, known, memory, server = std::move(server)](Launcher& app) mutable {
            auto& state = app.companion_ollama_;
            state.looking = false; state.looked = true; state.host = host;
            state.server = std::move(server);
            if (!known) state.memory = memory;
            if (app.settingsOpen() && !app.settings_state_.editing) app.buildSettingsRows();
            InvalidateRect(app.hwnd_, nullptr, FALSE);
        });
    }, workFailed([](Launcher& app) { app.companion_ollama_.looking = false; }));
}

void Launcher::companionModelChoose(const std::string& name) {
    settings_.companion_ollama_model = name;
    companion_.model_label.clear();
    companion_.status.clear();
    settingsChanged();
}

void Launcher::companionModelPull(const std::string& name) {
    auto& state = companion_ollama_;
    if (!state.pulling.empty() || !state.pull) { navigationBoundary(); return; }
    state.pulling = name; state.progress = {}; state.problem.clear();
    const auto stop = state.stop = std::make_shared<std::atomic_bool>(false);
    const auto post = uiPost();
    work_.start([post, stop, name, access = companionAccess(), pull = state.pull] {
        HttpCancellation cancellation(*stop);
        const auto connection = access.resolve();
        ollama::PullReader reader;
        uint64_t told = 0;
        const auto answer = pull(connection.host + L"api/pull", connection.headers(), ollama::pullBody(name), [&](std::string_view bytes) {
            const auto progress = reader.feed(bytes);
            const auto now = GetTickCount64();
            if (now - told < 250) return;
            told = now;
            post([stop, progress](Launcher& app) {
                if (app.companion_ollama_.stop != stop) return;
                app.companion_ollama_.progress = progress;
                if (app.settingsOpen() && app.settings_state_.at(settings_ui::Page::companion_model) && !app.settings_state_.editing) app.buildSettingsRows();
                InvalidateRect(app.hwnd_, nullptr, FALSE);
            });
        });
        post([stop, name, status = answer.status, progress = reader.finish()](Launcher& app) { app.companionModelPulled(stop, name, status, progress); });
    }, workFailed([stop](Launcher& app) { app.companionModelPulled(stop, {}, 0, {}); }));
    if (settingsOpen()) buildSettingsRows();
}

void Launcher::companionModelPulled(const std::shared_ptr<std::atomic_bool>& stop, const std::string& name, uint32_t status, const ollama::Progress& progress) {
    auto& state = companion_ollama_;
    if (state.stop != stop) return;
    const bool stopped = stop->load();
    state.pulling.clear(); state.progress = {}; state.stop.reset();
    if (progress.finished) {
        companion::wire::forgetModels();
        companionModelChoose(name); // Downloaded from her page to talk with her: hers from now on.
        const auto& list = ollama::offers();
        const auto offer = std::find_if(list.begin(), list.end(), [&](const auto& one) { return ollama::sameModel(one.name, name); });
        showNotification(NotificationKind::download, tr(L"Model pobrany"), offer == list.end() ? text_encoding::wideLenient(name) : std::wstring(offer->label));
    } else if (!stopped) {
        state.problem = !progress.error.empty() ? std::wstring(tr(L"Ollama odpowiada: ")) + text_encoding::wideLenient(progress.error.substr(0, 160))
            : status ? std::wstring(tr(L"Pobieranie nie ruszyło (HTTP ")) + std::to_wstring(status) + L")." : std::wstring(tr(L"Pobieranie przerwane. Wznowi się od miejsca, w którym stanęło."));
        showNotification(NotificationKind::error, tr(L"Nie udało się pobrać modelu"), state.problem);
    }
    companionOllamaLook(true);
    if (settingsOpen() && !settings_state_.editing) buildSettingsRows();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// The model part of the page: the server's state, the models, and her model's memory.
std::vector<Row> Launcher::companionOllamaRows() const {
    const auto& state = companion_ollama_;
    const auto access = companionAccess();
    const auto connection = access.resolve();
    const bool here = ollama::here(connection.host);
    const bool fresh = state.looked && state.host == connection.host;
    const bool answers = fresh && state.server.answered;
    std::vector<Row> rows;
    if (!answers) {
        Row server{Id::companion_ollama, Control::action, fresh ? tr(L"Ollama nie odpowiada") : tr(L"Szukam serwera Ollama…")};
        if (fresh) {
            server.description = here ? tr(L"Zainstaluj ją i uruchom, a tutaj pojawią się modele do pobrania. Jest darmowa i działa na tym komputerze.")
                                      : tr(L"Sprawdź adres poniżej i czy serwer jest włączony.");
            server.value = here ? tr(L"Pobierz Ollama") : tr(L"Sprawdź");
            server.key = here ? "download" : "look";
        }
        server.section = tr(L"Model");
        rows.push_back(std::move(server));
        if (fresh && here) rows.push_back({Id::companion_ollama, Control::action, tr(L"Mam już Ollama"), tr(L"Sprawdza jeszcze raz, czy serwer działa."), tr(L"Sprawdź"), false, 0, {}, 0, GameSource::steam, "look"});
        return rows;
    }
    const auto chosen = access.model.empty() ? ollama::pick(state.server.installed) : access.model;
    const auto model = [&](const std::string& name, std::wstring title, std::wstring description, uint64_t bytes) {
        Row row{Id::companion_offer, Control::action, std::move(title), std::move(description)};
        row.key = name;
        const bool installed = state.server.find(name) != nullptr;
        row.checked = installed && ollama::sameModel(name, chosen);
        if (state.pulling == name) {
            const auto& progress = state.progress;
            row.progress = progress.total ? std::clamp(static_cast<float>(static_cast<double>(progress.done) / static_cast<double>(progress.total)), 0.0f, 1.0f) : 0;
            row.description = std::wstring(tr(L"Pobieranie: ")) + (progress.total ? gigabytes(progress.done) + L" / " + gigabytes(progress.total) : std::wstring(tr(L"łączenie…")));
            row.value = tr(L"Anuluj");
        } else row.value = row.checked ? std::wstring(tr(L"Wybrany")) : installed ? std::wstring(tr(L"Wybierz")) : std::wstring(tr(L"Pobierz")) + L" · " + gigabytes(bytes);
        rows.push_back(std::move(row));
    };
    const bool measured = here && state.memory.ram_mb;
    const auto& best = ollama::recommended(state.memory);
    const size_t first = rows.size();
    std::vector<const ollama::Offer*> offered; // The recommended one first, then from the smallest.
    for (const auto& offer : ollama::offers()) offered.push_back(&offer);
    if (measured) std::stable_partition(offered.begin(), offered.end(), [&](const auto* offer) { return offer == &best; });
    for (const auto* one : offered) {
        const auto& offer = *one;
        const bool installed = state.server.find(offer.name) != nullptr;
        const auto fit = ollama::fit(offer, state.memory);
        // What this computer cannot hold is left out, unless it is already on it.
        if (measured && fit == ollama::Fit::heavy && !installed && state.pulling != offer.name) continue;
        std::wstring text = tr(offer.note);
        if (measured) text += L" " + std::wstring(tr(fitText(fit, state.memory.shared)));
        model(offer.name, offer.label, std::move(text), static_cast<uint64_t>(offer.gb * 1e9f));
        if (measured && &offer == &best) rows.back().badge = tr(L"Polecany");
    }
    if (rows.size() > first) {
        rows[first].section = tr(L"Model");
        if (!state.problem.empty()) rows[first].description = state.problem + L" " + rows[first].description;
    }
    // Whatever else the player has there and can talk with.
    for (const auto& own : state.server.installed) {
        const auto& list = ollama::offers();
        if (!own.chat || std::any_of(list.begin(), list.end(), [&](const auto& offer) { return ollama::sameModel(offer.name, own.name); })) continue;
        model(own.name, text_encoding::wideLenient(own.name), own.cloud ? std::wstring(tr(L"Działa na serwerach Ollama, nie na tym komputerze."))
                                                                        : std::wstring(tr(L"Z twojego serwera, na dysku: ")) + gigabytes(own.bytes) + L".", own.bytes);
    }
    // Her model's memory, here or on the other machine.
    {
        const auto* loaded = state.server.inMemory(chosen);
        // A server that maps the weights from disk (macOS) leaves them out of its count: they are the least it takes.
        const auto* installed = state.server.find(chosen);
        const uint64_t weights = installed ? installed->bytes : 0;
        const bool counted = loaded && loaded->bytes >= weights / 5 * 4;
        Row memory{Id::companion_unload, Control::action, tr(L"Pamięć modelu")};
        if (loaded) {
            memory.description = std::wstring(tr(L"Zajmuje teraz ")) + gigabytes(std::max(loaded->bytes, weights));
            if (counted && (!state.memory.shared || !here))
                memory.description += loaded->vram >= loaded->bytes ? std::wstring(tr(L", cały na karcie graficznej")) :
                    !loaded->vram ? std::wstring(tr(L", cały w zwykłej pamięci RAM, więc odpowiada wolniej")) :
                    std::wstring(tr(L", z tego na karcie graficznej ")) + gigabytes(loaded->vram) + tr(L" (reszta w RAM, więc odpowiada wolniej)");
            memory.description += tr(L". Bez rozmowy zwalnia ją sam po pół godzinie.");
            memory.value = tr(L"Zwolnij teraz");
        } else {
            memory.description = tr(L"Nic teraz nie zajmuje. Wczyta się przy następnej wiadomości, pierwsza odpowiedź trwa wtedy dłużej.");
            memory.value = tr(L"Zwolniona");
        }
        memory.checked = loaded != nullptr;
        memory.section = tr(L"Pamięć i szybkość");
        rows.push_back(std::move(memory));
    }
    if (here) {
        static constexpr std::array<const wchar_t*, 3> choices{trKey(L"Zostaje w pamięci"), trKey(L"Zwalnia pamięć, wraca przy rozmowie"), trKey(L"Zwalnia pamięć, wraca po grze")};
        Row game{Id::companion_model_in_game, Control::choice, tr(L"Model w czasie gry"),
            tr(L"Pamięć oddaje przed startem gry. Rozmowy, historia i czas gry zostają nietknięte, a napisać do niej możesz zawsze.")};
        for (const auto* choice : choices) game.choices.push_back({tr(choice)});
        game.choice = std::clamp(static_cast<int>(settings_.companion_model_in_game), 0, 2);
        game.value = game.choices[game.choice].label;
        rows.push_back(std::move(game));
    }
    rows.push_back({Id::companion_brief, Control::toggle, tr(L"Szybkie odpowiedzi"),
        tr(L"Mały model dostaje krótki opis jej postaci zamiast pełnego i odpowiada w kilka sekund. Wyłącz przy dużym modelu na mocnej karcie."), {}, settings_.companion_brief});
    return rows;
}

// Enter on one of the rows above; false: not one of them.
bool Launcher::companionOllamaSetting(const Row& row) {
    auto& state = companion_ollama_;
    if (row.id == Id::companion_ollama) {
        if (row.key == "download") openGlanceBrowser(ollama_download_page);
        else if (row.key == "look") companionOllamaLook(true);
    } else if (row.id == Id::companion_offer) {
        if (state.pulling == row.key) state.stop->store(true);
        else if (state.server.find(row.key)) companionModelChoose(row.key);
        else companionModelPull(row.key);
    } else if (row.id == Id::companion_unload) {
        if (row.checked) companionModelUnload(false); else navigationBoundary();
    } else if (row.id == Id::companion_brief) {
        settings_.companion_brief = !settings_.companion_brief;
        settingsChanged();
    } else return false;
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}
