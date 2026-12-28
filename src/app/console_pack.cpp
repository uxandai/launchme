// Gablota's consoles in 3D (src/ui/console_model.hpp): a pack of models by Open Console CAD (MIT, its licence inside) and others (CC BY, CREDITS.txt) on the
// `companion-assets` release, downloaded by the button in Gablota's options and unpacked under <config>/companion-assets/
// consoles/. A build may carry assets/consoles.zip beside the program: it is unpacked from there. Once it is here, the tiles
// of the consoles it knows (src/library/console_models.hpp) show them instead of their logos.
#include "launcher.hpp"
#include "../library/console_models.hpp"
#include "../net/companion_assets.hpp"
#include "../platform/file_io.hpp"
#include "../platform/system.hpp"
#include "../platform/updater.hpp"

namespace {
constexpr size_t most_kept = 4; // Models in memory, some 5 MB each, with textures up to 50.
constexpr size_t largest_file = 8 * 1024 * 1024;
constexpr std::string_view pack_version = "3.1"; // version.txt in it (tools/consoles/consoles.py); another one is downloaded again. 1.4.7 takes any that begins with 3.
std::filesystem::path carriedPack() { return system_info::executablePath().parent_path() / L"assets" / L"consoles.zip"; }
}

bool Launcher::consolePackPresent() const {
    if (console_pack_.present < 0) {
        const auto root = companionAssetsRoot();
        const auto version = file_io::readBytes(root / companion_assets::folderName(companion_assets::Pack::consoles) / L"version.txt", 16);
        console_pack_.present = companion_assets::has(root, companion_assets::installed(root), companion_assets::Pack::consoles) &&
                                std::string_view(reinterpret_cast<const char*>(version.data()), version.size()).starts_with(pack_version) ? 1 : 0;
    }
    return console_pack_.present == 1;
}

std::wstring Launcher::consolePackCaption() const {
    const auto& state = console_pack_;
    if (state.busy) return state.total ? std::to_wstring(std::min<uint64_t>(100, state.received * 100 / state.total)) + L"%" : std::wstring(tr(L"Pobieranie…"));
    return state.failure.empty() ? std::wstring(tr(L"Pobierz")) : state.failure;
}

void Launcher::consolePackDownload() {
    auto& state = console_pack_;
    if (state.busy || consolePackPresent()) return;
    state.busy = true; state.received = state.total = 0; state.failure.clear();
    const auto alive = alive_; const auto hwnd = hwnd_;
    const auto post = [alive, hwnd](std::function<void(Launcher&)> run) {
        if (!alive->load()) return;
        auto message = std::make_unique<RemoteMessage>();
        message->run = std::move(run);
        if (PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    };
    const auto shown = [](Launcher& app) {
        if (app.themeStudioOpen()) app.themeBuildOptions();
        if (app.settingsOpen()) app.buildSettingsRows();
        InvalidateRect(app.hwnd_, nullptr, FALSE);
    };
    if (!work_.start([=, root = companionAssetsRoot(), get = companion_assets_.get, download = companion_assets_.download] {
        using companion_assets::Result;
        auto result = Result::network;
        try {
            const auto gone = [alive] { return !alive->load(); };
            companion_assets::Entry entry;
            auto fetch = download;
            std::error_code ec;
            if (const auto carried = carriedPack(); file_io::isFile(carried)) {
                entry = {"consoles", L"consoles.zip", std::filesystem::file_size(carried, ec), updater::sha256File(carried)};
                fetch = [carried](const std::wstring&, const std::filesystem::path& partial, uint64_t, const std::function<bool()>&, const std::function<void(uint64_t)>&, const std::function<bool(std::wstring_view)>&) {
                    std::error_code failed;
                    std::filesystem::copy_file(carried, partial, std::filesystem::copy_options::overwrite_existing, failed);
                    return failed ? DownloadError::storage : DownloadError::none;
                };
            } else if (const auto manifest = companion_assets::fetchManifest(get, gone))
                if (const auto* found = companion_assets::find(*manifest, companion_assets::Pack::consoles)) entry = *found;
            if (entry.size) {
                uint64_t last = 0;
                result = companion_assets::install(root, companion_assets::Pack::consoles, entry, fetch, gone, [&](uint64_t received) {
                    const auto now = GetTickCount64();
                    if (now - last < 150 && received != entry.size) return;
                    last = now;
                    post([received, total = entry.size, shown](Launcher& app) { app.console_pack_.received = received; app.console_pack_.total = total; shown(app); });
                });
            }
        } catch (...) { result = Result::storage; }
        post([result, shown](Launcher& app) {
            auto& pack = app.console_pack_;
            pack.busy = false; pack.present = -1; pack.models.clear();
            if (result == Result::ok) {
                app.settings_.showcase_consoles = true;
                app.settingsChanged(false);
                app.showNotification(NotificationKind::download, tr(L"Konsole 3D"), tr(L"Konsole są pobrane."));
            } else if (result != Result::cancelled) {
                pack.failure = result == Result::storage ? tr(L"Błąd zapisu") : tr(L"Nie pobrano");
                app.showNotification(NotificationKind::download, tr(L"Konsole 3D"), tr(L"Nie udało się pobrać konsol. Spróbuj ponownie."));
            }
            shown(app);
        });
    })) { state.busy = false; state.failure = tr(L"Nie pobrano"); }
}

std::string_view Launcher::showcaseConsole() const {
    if (!showcaseActive() || !settings_.showcase_consoles || selected_ >= cards_.size()) return {};
    const auto model = console_models::modelOf(cards_[selected_].game);
    if (model.empty() || !consolePackPresent()) return {};
    const auto found = console_pack_.models.find(std::string(model));
    return found != console_pack_.models.end() && !found->second ? std::string_view{} : model; // A damaged one: the logo.
}

// Whether it can be turned: a model, not a picture.
bool Launcher::showcaseConsoleTurns() const {
    const auto found = console_pack_.models.find(std::string(showcaseConsole()));
    return found != console_pack_.models.end() && found->second.model;
}

// The focused tile's model, read by a worker; one at a time, so running down the list reads only what it stops at.
void Launcher::requestConsoleModel() {
    auto& state = console_pack_;
    // A pack from before this version, chosen once already: the new one comes by itself.
    if (runtime_started_ && !state.renewed && showcaseActive() && settings_.showcase_consoles) {
        state.renewed = true;
        if (const auto root = companionAssetsRoot(); !consolePackPresent() && companion_assets::has(root, companion_assets::installed(root), companion_assets::Pack::consoles)) consolePackDownload();
    }
    const std::string name(showcaseConsole());
    if (name.empty() || !state.reading.empty() || state.models.contains(name)) return;
    state.reading = name;
    const auto alive = alive_; const auto hwnd = hwnd_;
    if (!work_.start([alive, hwnd, name, folder = companionAssetsRoot() / companion_assets::folderName(companion_assets::Pack::consoles)] {
        console_model::Exhibit model;
        try {
#ifdef _WIN32
            if (auto parsed = console_model::parse(file_io::readBytes(folder / (name + ".lmc"), largest_file)); parsed && console_model::decodeTextures(*parsed)) model.model = std::move(parsed);
#endif
            if (auto bytes = file_io::readBytes(folder / (name + ".webp"), largest_file); !bytes.empty()) model.picture = std::make_shared<const std::vector<uint8_t>>(std::move(bytes));
        } catch (...) {}
        if (!alive->load()) return;
        auto message = std::make_unique<RemoteMessage>();
        message->run = [name, model](Launcher& app) {
            auto& state = app.console_pack_;
            state.reading.clear();
            if (state.models.size() >= most_kept) {
                const auto shown = app.showcaseConsole();
                std::erase_if(state.models, [&](const auto& one) { return one.second && one.first != shown; });
            }
            state.models[name] = model;
            InvalidateRect(app.hwnd_, nullptr, FALSE);
        };
        if (PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    })) state.reading.clear();
}
