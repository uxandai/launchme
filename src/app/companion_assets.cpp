// Ustawienia → Asystent → "Pobierz wymagane pliki" / "Zaktualizuj": her semantic memory (ONNX Runtime, the
// MiniLM model, its tokenizer) and her pictures, downloaded from the `companion-assets` release
// (src/net/companion_assets.hpp) with a progress bar under the row, in Tryb TV and the desktop window alike.
// She cannot be switched on before they are here. A build that carries them (development, the Linux
// AppImage: the model beside the program, the pictures inside it) needs no download.
#include "launcher.hpp"
#include "../platform/embedded_resources.hpp"
#include "../platform/file_io.hpp"
#include "../ui/companion_view.hpp"

namespace {
std::wstring megabytes(uint64_t bytes) {
    if (bytes < 1024 * 1024) return std::to_wstring((bytes + 1023) / 1024) + L" KB";
    return std::to_wstring((bytes + 512 * 1024) / (1024 * 1024)) + L" MB";
}
std::filesystem::path programFolder() {
    wchar_t exe[32768]{};
    return GetModuleFileNameW(nullptr, exe, 32768) ? std::filesystem::path(exe).parent_path() : std::filesystem::path{};
}
const wchar_t* packName(companion_assets::Pack pack) {
    return pack == companion_assets::Pack::memory ? trKey(L"Model pamięci asystentki (ONNX)") : trKey(L"Grafiki postaci");
}
} // namespace

std::filesystem::path Launcher::companionAssetsRoot() const {
    return companion_assets_.root.empty() ? userConfigDirectory() / L"companion-assets" : companion_assets_.root;
}

// Her memory's folder: the downloaded pack, else the one beside the program (a build that carries it).
std::filesystem::path Launcher::companionMemoryFolder() const {
    const auto root = companionAssetsRoot();
    if (companion_assets::has(root, companion_assets::installed(root), companion_assets::Pack::memory)) return root / companion_assets::folderName(companion_assets::Pack::memory);
    return programFolder() / L"assets/companion-embeddings";
}

bool Launcher::companionAssetPresent(companion_assets::Pack pack) const {
    const auto root = companionAssetsRoot();
    if (companion_assets::has(root, companion_assets::installed(root), pack)) return true;
    if (!companion_assets_.root.empty()) return false; // A test's own root: only what was downloaded there counts.
    if (pack == companion_assets::Pack::characters) {
        // Pictures inside the program (tests, Linux): her first character's calm face.
        const auto& list = companion::characters();
        return !list.empty() && embedded_resources::find(companion_ui::spriteId(companion::Look{}, companion_ui::Frame::base, companion::calm)).has_value();
    }
    const auto folder = programFolder();
#ifdef _WIN32
    if (!file_io::isFile(folder / L"onnxruntime.dll")) return false;
#endif
    return file_io::isFile(folder / L"assets/companion-embeddings/model.onnx") && file_io::isFile(folder / L"assets/companion-embeddings/sentencepiece.bpe.model");
}

bool Launcher::companionAssetsReady() const {
    if (companion_assets_.ready < 0)
        companion_assets_.ready = companionAssetPresent(companion_assets::Pack::memory) && companionAssetPresent(companion_assets::Pack::characters) ? 1 : 0;
    return companion_assets_.ready == 1;
}

// Packs the manifest has a newer build of (installed ones only; a carried one is the program's own).
std::vector<companion_assets::Pack> Launcher::companionAssetUpdates() const {
    std::vector<companion_assets::Pack> out;
    if (!companion_assets_.manifest) return out;
    const auto done = companion_assets::installed(companionAssetsRoot());
    for (const auto pack : companion_assets::all_packs)
        if (companion_assets::newer(*companion_assets_.manifest, done, pack)) out.push_back(pack);
    return out;
}

// At start: her switch on and her files missing (an update that stopped carrying them, a profile brought
// from another PC) → off until they are here, fetched now.
void Launcher::companionAssetsStart() {
    if (!settings_.companion || companionAssetsReady()) return;
    settings_.companion = false;
    companion_assets_.enable_after = true;
#ifndef LAUNCHME_UI_TEST
    companionAssetsDownload();
#endif
}

// companion-assets.json, once a run (Ustawienia → Asystent asks when it opens): what "Zaktualizuj" offers.
void Launcher::companionAssetsCheck(bool force) {
    auto& state = companion_assets_;
    if (state.checking || state.busy || (state.manifest && !force)) return;
    // No answer (offline): the page is built again with every news, but asks again only after a while.
    const auto now = GetTickCount64();
    if (!force && state.checked_at && now - state.checked_at < 10 * 60 * 1000) return;
    state.checked_at = now;
    state.checking = true;
    const auto get = state.get; const auto alive = alive_; const auto hwnd = hwnd_; const auto generation = state.generation;
    if (!work_.start([=] {
        std::optional<companion_assets::Manifest> manifest;
        try {
            auto url = companion_assets::assetUrl(companion_assets::manifest_file);
            for (int hop = 0; hop < 4 && alive->load(); ++hop) {
                const auto reply = get(url, L"Accept: application/json, application/octet-stream\r\n", 256 * 1024);
                if ((reply.status == 301 || reply.status == 302 || reply.status == 303 || reply.status == 307 || reply.status == 308) && !reply.location.empty()) {
                    if (!companion_assets::allowedUrl(reply.location)) break;
                    url = reply.location;
                    continue;
                }
                if (reply.status == 200 && !reply.truncated) manifest = companion_assets::parseManifest({reinterpret_cast<const char*>(reply.body.data()), reply.body.size()});
                break;
            }
        } catch (...) {}
        if (!alive->load()) return;
        auto message = std::make_unique<RemoteMessage>();
        message->run = [manifest = std::move(manifest), generation](Launcher& app) mutable {
            auto& state = app.companion_assets_;
            state.checking = false;
            if (state.generation != generation) return;
            if (manifest) state.manifest = std::move(manifest);
            if (app.settingsOpen()) app.buildSettingsRows();
            InvalidateRect(app.hwnd_, nullptr, FALSE);
        };
        if (PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    })) state.checking = false;
}

// "Pobierz wymagane pliki" (what is missing) or "Zaktualizuj" (what the manifest has newer): the manifest
// first, then each pack in turn, the bar over all of them together.
void Launcher::companionAssetsDownload() {
    auto& state = companion_assets_;
    if (state.busy) return;
    state.busy = true; state.received = 0; state.total = 0; state.status.clear();
    state.step = tr(L"Sprawdzanie plików asystentki…");
    const uint32_t generation = ++state.generation;
    state.checking = false;
    std::vector<companion_assets::Pack> wanted;
    for (const auto pack : companion_assets::all_packs) if (!companionAssetPresent(pack)) wanted.push_back(pack);
    for (const auto pack : companionAssetUpdates()) if (std::find(wanted.begin(), wanted.end(), pack) == wanted.end()) wanted.push_back(pack);
    const auto root = companionAssetsRoot(); const auto get = state.get; const auto download = state.download;
    const auto alive = alive_; const auto hwnd = hwnd_;
    const auto post = [alive, hwnd](std::function<void(Launcher&)> run) {
        if (!alive->load()) return;
        auto message = std::make_unique<RemoteMessage>();
        message->run = std::move(run);
        if (PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    };
    if (settingsOpen()) buildSettingsRows();
    if (!work_.start([=] {
        companion_assets::Result result = companion_assets::Result::ok;
        std::optional<companion_assets::Manifest> manifest;
        std::vector<companion_assets::Pack> done;
        try {
            auto url = companion_assets::assetUrl(companion_assets::manifest_file);
            for (int hop = 0; hop < 4 && alive->load(); ++hop) {
                const auto reply = get(url, L"Accept: application/json, application/octet-stream\r\n", 256 * 1024);
                if ((reply.status == 301 || reply.status == 302 || reply.status == 303 || reply.status == 307 || reply.status == 308) && !reply.location.empty()) {
                    if (!companion_assets::allowedUrl(reply.location)) break;
                    url = reply.location;
                    continue;
                }
                if (reply.status == 200 && !reply.truncated) manifest = companion_assets::parseManifest({reinterpret_cast<const char*>(reply.body.data()), reply.body.size()});
                break;
            }
            if (!manifest) result = companion_assets::Result::network;
            // Packs this run asked for (missing ones first), and any the manifest has a newer build of.
            auto packs = wanted;
            if (manifest) {
                const auto installed = companion_assets::installed(root);
                for (const auto pack : companion_assets::all_packs)
                    if (companion_assets::newer(*manifest, installed, pack) && std::find(packs.begin(), packs.end(), pack) == packs.end()) packs.push_back(pack);
            }
            std::vector<const companion_assets::Entry*> entries;
            uint64_t total = 0;
            for (const auto pack : packs) {
                if (!manifest) break;
                const auto* entry = companion_assets::find(*manifest, pack);
                if (!entry) { result = companion_assets::Result::invalid; break; }
                entries.push_back(entry); total += entry->size;
            }
            uint64_t before = 0;
            for (size_t i = 0; i < entries.size() && result == companion_assets::Result::ok; ++i) {
                const auto pack = packs[i];
                const auto* entry = entries[i];
                post([=](Launcher& app) {
                    if (app.companion_assets_.generation != generation) return;
                    app.companion_assets_.step = tr(packName(pack));
                    app.companion_assets_.total = total;
                    if (app.settingsOpen()) app.buildSettingsRows();
                });
                uint64_t last = 0; // The first piece is shown at once.
                result = companion_assets::install(root, pack, *entry, download, [alive] { return !alive->load(); }, [&, before](uint64_t received) {
                    const auto now = GetTickCount64();
                    if (now - last < 120 && received != entry->size) return;
                    last = now;
                    const uint64_t sum = before + received;
                    post([=](Launcher& app) {
                        if (app.companion_assets_.generation != generation) return;
                        app.companion_assets_.received = sum;
                        if (app.settingsOpen()) app.buildSettingsRows();
                        InvalidateRect(app.hwnd_, nullptr, FALSE);
                    });
                });
                before += entry->size;
                if (result == companion_assets::Result::ok) done.push_back(pack);
            }
        } catch (...) { result = companion_assets::Result::storage; }
        post([=, manifest = std::move(manifest)](Launcher& app) mutable {
            auto& state = app.companion_assets_;
            if (state.generation != generation) return;
            state.busy = false; state.step.clear();
            if (manifest) state.manifest = std::move(manifest);
            state.ready = -1;
            if (!done.empty()) app.renderer_.companionPicturesChanged();
            const bool ready = app.companionAssetsReady();
            using R = companion_assets::Result;
            state.status = result == R::ok ? std::wstring(tr(L"Pliki asystentki są pobrane."))
                         : result == R::network ? std::wstring(tr(L"Nie udało się pobrać plików asystentki. Sprawdź połączenie i spróbuj ponownie."))
                         : result == R::invalid ? std::wstring(tr(L"Pobrany plik asystentki jest uszkodzony. Spróbuj ponownie."))
                         : result == R::storage ? std::wstring(tr(L"Nie udało się zapisać plików asystentki. Uruchom ponownie Launchme i spróbuj jeszcze raz."))
                                                : std::wstring{};
            if (ready && state.enable_after && !app.settings_.companion) {
                state.enable_after = false;
                app.settings_.companion = true;
                app.companionRemoteSync();
                app.settingsChanged(app.homeWidgets() == home_widgets::Placement::tiles);
            }
            if (result == R::ok && !done.empty())
                app.showNotification(NotificationKind::download, tr(L"Asystentka"), tr(L"Pliki asystentki są pobrane."));
            if (app.settingsOpen()) app.buildSettingsRows();
            InvalidateRect(app.hwnd_, nullptr, FALSE);
        });
    })) { state.busy = false; state.step.clear(); state.status = tr(L"Nie udało się pobrać plików asystentki. Sprawdź połączenie i spróbuj ponownie."); }
}

// The row under her switch: what is missing and the button, the bar while it downloads, then what is here
// and "Zaktualizuj" when the release has newer files.
settings_ui::Row Launcher::companionAssetsRow() const {
    using namespace settings_ui;
    const auto& state = companion_assets_;
    const bool ready = companionAssetsReady();
    const auto updates = companionAssetUpdates();
    const auto size = [&](companion_assets::Pack pack) -> std::wstring {
        const auto* entry = state.manifest ? companion_assets::find(*state.manifest, pack) : nullptr;
        return entry ? L" (" + megabytes(entry->size) + L")" : std::wstring{};
    };
    Row row{Id::companion_assets, Control::action, {}, {}, {}};
    if (state.busy) {
        row.title = tr(L"Pobieranie plików asystentki…");
        row.description = state.step;
        if (state.total) {
            row.progress = std::clamp(static_cast<float>(static_cast<double>(state.received) / static_cast<double>(state.total)), 0.0f, 1.0f);
            row.description += L" · " + megabytes(state.received) + L" / " + megabytes(state.total);
            row.value = std::to_wstring(static_cast<int>(row.progress * 100.0f + 0.5f)) + L"%";
        } else row.progress = 0;
        return row;
    }
    if (!ready) {
        row.title = tr(L"Pobierz wymagane pliki");
        std::wstring what;
        for (const auto pack : companion_assets::all_packs)
            if (!companionAssetPresent(pack)) what += (what.empty() ? L"" : L", ") + std::wstring(tr(packName(pack))) + size(pack);
        row.description = std::wstring(tr(L"Bez nich nie da się włączyć asystentki. Pobierane z GitHuba:")) + L" " + what + L".";
        row.value = tr(L"Niepobrane");
    } else if (!updates.empty()) {
        row.title = tr(L"Zaktualizuj pliki asystentki");
        std::wstring what;
        for (const auto pack : updates) what += (what.empty() ? L"" : L", ") + std::wstring(tr(packName(pack))) + size(pack);
        row.description = std::wstring(tr(L"Nowa wersja: ")) + what + L".";
        row.value = tr(L"Aktualizacja");
    } else {
        row.title = tr(L"Pliki asystentki");
        row.description = tr(L"Model pamięci (ONNX) i grafiki postaci są na tym komputerze. Nowsze wersje pojawią się tu do pobrania.");
        row.value = tr(L"Pobrane");
    }
    if (!state.status.empty() && (!ready || state.status != tr(L"Pliki asystentki są pobrane.")))
        row.description = state.status + L" " + row.description;
    return row;
}
