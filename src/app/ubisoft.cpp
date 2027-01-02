#ifdef _WIN32
#include "launcher.hpp"
#include "ubisoft.hpp"
#include "../platform/helper_process.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"
#include "../net/json.hpp"
#include "../net/http_download.hpp"
#include <mutex>
#include <sstream>

namespace {
namespace fs = std::filesystem;
using Method = AppSettings::UbisoftMethod;
using namespace settings_ui;
using text_encoding::wideLenient;
fs::path helper(const fs::path& config, const std::function<bool()>& cancel) {
    using namespace ubisoft_direct;
    const auto name = L"launchme-ubisoft-" + std::wstring(helper_version) + L".exe";
    const auto exe = config / L"tools" / name;
    std::error_code ec;
    const auto valid = [&](const fs::path& path) {
        return fs::is_regular_file(path, ec) && fs::file_size(path, ec) == helper_bytes && updater::sha256File(path) == helper_digest;
    };
    if (valid(exe)) return exe;
    // A local development build may have the pinned binary beside Launchme.
    wchar_t file[32768]{};
    const auto n = GetModuleFileNameW(nullptr, file, 32768);
    if (n && n < 32768) {
        const auto local = fs::path(file).parent_path() / L"launchme-ubisoft.exe";
        if (valid(local)) return local;
    }
    if (cancel()) return {};
    fs::create_directories(exe.parent_path(), ec);
    if (ec) return {};
    const auto url = L"https://github.com/uxandai/launchme/releases/download/ubisoft-helper-v" + std::wstring(helper_version) + L"/" + name;
    const fs::path part = exe.native() + L".part";
    const auto result = httpDownload(url, part, helper_bytes, cancel, [](uint64_t) {}, [&](std::wstring_view next) {
        return next == url || next.starts_with(L"https://release-assets.githubusercontent.com/") ||
               next.starts_with(L"https://objects.githubusercontent.com/");
    });
    if (cancel() || result != DownloadError::none) return {};
    if (!valid(part)) { fs::remove(part, ec); return {}; }
    if (!MoveFileExW(part.c_str(), exe.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return {};
    return exe;
}
fs::path dataRoot() { return userConfigDirectory() / L"ubisoft-direct"; }
bool validId(const std::string& id) {
    return !id.empty() && id.size() <= 10 && id.front() != '0' && id.find_first_not_of("0123456789") == std::string::npos;
}
std::string field(const json::Value& row, const char* name) {
    const auto* v = row.get(name);
    return v ? v->stringOr() : std::string{};
}
std::wstring problem(unsigned long code) {
    if (code == 2) return tr(L"Zamknij Ubisoft Connect i spróbuj ponownie.");
    if (code == 3) return tr(L"Zaloguj się ponownie do Ubisoft w Launchme.");
    if (code == 4) return tr(L"Ta gra nie jest dostępna do pobrania na tym koncie.");
    if (code == 5) return tr(L"Sprawdź folder gry i wolne miejsce na dysku.");
    if (code == 6) return tr(L"Nie udało się pobrać lub zweryfikować pomocnika Ubisoft.");
    if (code == 7) return tr(L"Anulowano");
    return tr(L"Nie udało się połączyć z usługą Ubisoft.");
}
}

bool ubisoft_direct::linked() {
    std::error_code ec;
    return fs::is_regular_file(dataRoot() / L"session.bin", ec);
}

void ubisoft_direct::merge(std::vector<Game>& games, const fs::path& root, bool direct) {
    const auto dir = root / L"ubisoft-direct";
    std::map<std::string, Game> owned;
    std::map<std::string, std::string> versions;
    if (direct) {
        const auto catalog = json::parse(file_io::readText(dir / L"games.json", 2 << 20));
        if (catalog) for (const auto& row : catalog->elements) {
            const auto id = field(row, "id");
            if (!validId(id)) continue;
            auto& g = owned[id];
            g.kind = GameKind::store; g.source = GameSource::ubisoft; g.source_id = id;
            g.name = wideLenient(field(row, "name")); g.account_id = "ubisoft-direct";
            g.installed = false;
            g.install_action = GameAction{L"uplay://install/" + wideLenient(id), {}, {}, ActionKind::install};
            versions[id] = field(row, "build");
        }
    }
    std::error_code ec;
    for (fs::directory_iterator it(dir / L"installed", ec), end; !ec && it != end; it.increment(ec)) {
        const auto path = it->path();
        if (path.extension() != L".json") continue;
        const auto record = json::parse(file_io::readText(path, 65536));
        if (!record) continue;
        const auto id = field(*record, "id");
        const auto folder = fs::path(wideLenient(field(*record, "folder")));
        const auto relative = fs::path(wideLenient(field(*record, "exe")));
        if (!validId(id) || path.stem() != wideLenient(id) || !folder.is_absolute() || relative.has_root_path() ||
            relative.extension() != L".exe" || std::find(relative.begin(), relative.end(), L"..") != relative.end()) continue;
        std::error_code error;
        if (!fs::is_regular_file(folder / relative, error)) continue;
        auto& g = owned[id];
        g.kind = GameKind::store; g.source = GameSource::ubisoft; g.source_id = id;
        g.account_id = "ubisoft-direct"; g.installed = true;
        g.install_directory = folder; g.executable = folder / relative;
        g.name = wideLenient(field(*record, "name"));
        g.play_action = GameAction{(folder / relative).wstring(), {}, (folder / relative).parent_path()};
        g.client_update_waiting = !versions[id].empty() && versions[id] != field(*record, "build");
    }
    for (auto& [id, g] : owned) {
        const auto old = std::find_if(games.begin(), games.end(), [&](const Game& row) {
            return row.source == GameSource::ubisoft && row.source_id == id;
        });
        if (old != games.end() && old->installed) continue;
        if (old != games.end()) {
            g.name = old->name; g.last_played = old->last_played;
            g.store_tall_art = old->store_tall_art; g.store_wide_art = old->store_wide_art;
            *old = std::move(g);
        } else {
            if (g.name.empty()) g.name = L"Ubisoft " + wideLenient(id);
            games.push_back(std::move(g));
        }
    }
}

void Launcher::ubiSettings() {
    const auto current = settings_.ubisoft_method;
    const auto direct = tr(L"Osobne logowanie, pobieranie, aktualizacje i naprawa gier.");
    const auto connect = tr(L"Instalacją i aktualizacjami zajmuje się oficjalny klient.");
    const auto add = [&](Row row) {
        row.source = GameSource::ubisoft;
        row.locked = ubi_busy_ || !!ubi_job_;
        settings_rows_.push_back(std::move(row));
    };
    if (current == Method::ask) {
        Row first{Id::ubi_direct, Control::action, tr(L"Launchme (eksperymentalne)"), direct, tr(L"Wybierz")};
        first.section = tr(L"Gdzie chcesz instalować i aktualizować gry?");
        add(std::move(first));
        add({Id::ubi_connect, Control::action, L"Ubisoft Connect", connect, tr(L"Wybierz")});
        return;
    }
    Row method{Id::ubi_direct, Control::choice, tr(L"Instalacja i aktualizacje"),
               current == Method::direct ? tr(L"Tryb eksperymentalny. Launchme pobiera i naprawia gry.") : connect};
    method.choices = {{L"Launchme"}, {L"Ubisoft Connect"}};
    method.choice = current == Method::direct ? 0 : 1;
    method.value = method.choices[method.choice].label;
    add(std::move(method));
}

bool Launcher::ubiActivate(const Row& row) {
    if (row.id != Id::ubi_direct && row.id != Id::ubi_connect && row.id != Id::ubi_login &&
        row.id != Id::ubi_refresh && row.id != Id::ubi_logout && row.id != Id::ubi_repair) return false;
    if (row.locked || ubi_busy_ || ubi_job_) return true;
    if (row.id == Id::ubi_direct || row.id == Id::ubi_connect) {
        const bool picker = row.control == Control::choice;
        if (picker && !settings_state_.editing) return false; // Open the standard settings picker.
        const bool direct = picker ? settings_state_.choice == 0 : row.id == Id::ubi_direct;
        settings_state_.editing = false;
        settings_.ubisoft_method = direct ? Method::direct : Method::connect;
        if (ubi_enabling_) settings_.enabled_pc_sources.insert("ubisoft");
        ubi_enabling_ = false;
        ubi_status_.clear();
        settingsChanged(true); refreshPcLibraries();
    } else if (row.id == Id::ubi_logout) {
        std::error_code error;
        fs::remove(dataRoot() / L"session.bin", error);
        if (!error) fs::remove(dataRoot() / L"games.json", error);
        ubi_status_ = error ? problem(5) : std::wstring{};
        refreshPcLibraries();
    } else if (row.id == Id::ubi_repair) {
        for (const auto& game : store_library_) if (game.source == GameSource::ubisoft && game.source_id == row.key) {
            ubiInstall(game); break;
        }
        return true;
    } else if (row.id == Id::ubi_login) {
        if (aurelia_ui_.open) return true;
        ++aurelia_page_generation_;
        aurelia_ui_ = {};
        aurelia_ui_.open = aurelia_ui_.ubisoft = true;
        aurelia_ui_.login = aurelia_ui::State::Login::form;
        ubiForm();
    } else ubiAccount(false);
    buildSettingsRows(); audio_.context();
    return true;
}

// Only one request at a time. The challenge stays in the helper until the user supplies a code.
struct Launcher::UbiSignIn {
    std::atomic_bool cancelled{false};
    std::mutex mutex;
    std::string pending;
    ~UbiSignIn() { clear(); }
    void clear() {
        SecureZeroMemory(pending.data(), pending.size());
        pending.clear();
    }
    void push(std::wstring_view value) {
        std::lock_guard lock(mutex);
        auto bytes = text_encoding::utf8(value);
        pending.append(bytes).push_back('\n');
        SecureZeroMemory(bytes.data(), bytes.size());
    }
    bool pump(const helper_process::Write& write) {
        std::lock_guard lock(mutex);
        if (pending.empty()) return true;
        const bool ok = write(pending);
        clear();
        return ok;
    }
};

void Launcher::ubiForm() {
    auto& s = aurelia_ui_;
    using Login = aurelia_ui::State::Login;
    const bool code = s.login == Login::guard;
    const bool password = !code && !s.login_account.empty();
    s.title = code ? tr(L"Weryfikacja Ubisoft") : tr(L"Zaloguj się do Ubisoft");
    s.subtitle = code ? tr(L"Wpisz kod weryfikacyjny Ubisoft.") : password ? s.login_account :
        tr(L"Zamknij Ubisoft Connect. Logowanie może zakończyć sesję w kliencie.");
    s.input_hint = code ? tr(L"Kod weryfikacyjny") : password ? tr(L"Hasło") : tr(L"Adres e-mail");
    s.submit = code ? tr(L"Potwierdź") : password ? tr(L"Zaloguj") : tr(L"Dalej");
    s.input_secret = password || code;
    s.busy = s.back_focus = false;
    s.input_focus = true;
    s.input.reserve(512);
    s.status = desktop_mode_ ? tr(L"Launchme zapisuje tylko sesję.") : tr(L"X na padzie otwiera klawiaturę.");
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::ubiClose() {
    auto& s = aurelia_ui_;
    if (ubi_sign_in_) ubi_sign_in_->cancelled = true;
    SecureZeroMemory(s.input.data(), s.input.size() * sizeof(wchar_t));
    closeKeyboard();
    s = {};
    aurelia_closing_ = {};
    ++aurelia_page_generation_;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::ubiSubmit() {
    auto& s = aurelia_ui_;
    using Login = aurelia_ui::State::Login;
    if (!s.open || s.busy || s.input.empty()) return;
    if (s.login_account.empty()) {
        const auto at = s.input.find(L'@');
        if (at == std::wstring::npos || !at || at + 1 == s.input.size() ||
            s.input.find(L'@', at + 1) != std::wstring::npos || s.input.find_first_of(L" :") != std::wstring::npos) {
            s.status = tr(L"Wpisz poprawny adres e-mail.");
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        s.login_account = s.input;
        s.input.clear();
        ubiForm();
        return;
    }
    const bool code = s.login == Login::guard;
    if (!code) {
        ubi_sign_in_ = std::make_shared<UbiSignIn>();
        ubi_sign_in_->pending.reserve(4096);
        ubi_sign_in_->push(s.login_account);
    }
    if (!ubi_sign_in_) return;
    ubi_sign_in_->push(s.input);
    SecureZeroMemory(s.input.data(), s.input.size() * sizeof(wchar_t));
    s.input.clear(); s.input_hint.clear(); s.input_focus = false;
    s.login = Login::waiting; s.busy = true;
    s.status = code ? tr(L"Sprawdzanie kodu…") : tr(L"Przygotowywanie pomocnika Ubisoft…");
    if (!code) ubiAccount(true);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::ubiAccount(bool login) {
    const auto root = dataRoot();
    const auto session = login ? ubi_sign_in_ : nullptr;
    auto finish = [session](Launcher& app, std::optional<unsigned long> result) {
        if (session && session != app.ubi_sign_in_) return;
        app.ubi_busy_ = false;
        app.ubi_sign_in_.reset();
        const bool cancelled = session && session->cancelled;
        app.ubi_status_ = cancelled ? std::wstring{} : result == 0 ? tr(L"Połączono z Ubisoft") : problem(result.value_or(1));
        if (session && app.aurelia_ui_.ubisoft) {
            if (result == 0 || cancelled) app.ubiClose();
            else {
                app.aurelia_ui_.login = aurelia_ui::State::Login::form;
                app.ubiForm();
                app.aurelia_ui_.status = app.ubi_status_;
            }
        }
        if (result == 0) app.refreshPcLibraries();
        if (app.settingsOpen()) app.buildSettingsRows();
        InvalidateRect(app.hwnd_, nullptr, FALSE);
    };
    ubi_busy_ = runOnWorker([root, session, post = uiPost(), alive = alive_] {
        const auto cancel = [&] { return !alive->load() || (session && session->cancelled.load()); };
        const auto exe = helper(root.parent_path(), cancel);
        if (exe.empty() || cancel()) return 6ul;
        if (!session) {
            const auto result = helper_process::run(exe, exe.parent_path(), {root.wstring(), L"refresh"}, {}, cancel);
            return result.started ? result.exit_code : 6ul;
        }
        post([session](Launcher& app) {
            if (app.ubi_sign_in_ == session && app.aurelia_ui_.ubisoft) {
                app.aurelia_ui_.status = tr(L"Łączenie…");
                InvalidateRect(app.hwnd_, nullptr, FALSE);
            }
        });
        const auto result = helper_process::runInteractive(exe, exe.parent_path(), {root.wstring(), L"login"}, {}, cancel, {},
            [session, post](std::string_view message) {
                if (message != "2fa") return;
                post([session](Launcher& app) {
                    if (app.ubi_sign_in_ != session || !app.aurelia_ui_.ubisoft || session->cancelled) return;
                    app.aurelia_ui_.login = aurelia_ui::State::Login::guard;
                    app.ubiForm();
                });
            }, [session](const helper_process::Write& write) { return session->pump(write); });
        return result.started ? result.exit_code : 6ul;
    }, finish);
    if (!ubi_busy_) finish(*this, 6ul);
}

void Launcher::ubiInstall(Game game) {
    if (!profileMay(profiles::Action::install) || gameInUse(game) || !validId(game.source_id)) return;
    if (settings_.ubisoft_method != Method::direct || !ubisoft_direct::linked()) {
        if (!settingsOpen()) openSettings();
        openPlatformSettings(GameSource::ubisoft);
        settings_state_.options = true;
        return;
    }
    auto& ui = gog_install_ui_;
    if (ui.game.source == GameSource::ubisoft && ui.game.source_id == game.source_id && ubi_job_) {
        ui.open = true; return;
    }
    if (ubi_busy_) { navigationBoundary(); return; }
    if (storeInstallBusy()) {
        if (!game.installed || gameUpdateAvailable(game)) queueInstall(game);
        else showNotification(NotificationKind::error, game.name, tr(L"Najpierw dokończ lub anuluj bieżące pobieranie."));
        return;
    }
    dismissMenu(); closeQuick(); closeCategoryMenu(); closeFriends(); cancelEnterHold();
    ui = {}; ui.game = game; ui.open = true; ui.row = 3; ui.update = game.installed;
    ui.snapshot.product = ui.request.product = game.source_id;
    if (game.installed) ui.request.install_directory = game.install_directory;
    else ui.request.install_directory = storeInstallRoot(game.source) / amazon::folderName(game.name, game.source_id);
    ui.snapshot.state = gog::InstallState::ready;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::ubiAccept() {
    auto& ui = gog_install_ui_;
    if (ubi_job_) { ubi_job_->store(false); return; }
    if (ui.snapshot.state == gog::InstallState::completed) { gogInstallKey(VK_ESCAPE, false); return; }
    if (!profileMay(profiles::Action::install) || gameInUse(ui.game) || ubi_busy_ || !ubisoft_direct::linked() ||
        settings_.ubisoft_method != Method::direct || !validId(ui.game.source_id)) { navigationBoundary(); return; }
    const auto job = ubi_job_ = std::make_shared<std::atomic_bool>(true);
    ui.snapshot.state = gog::InstallState::downloading;
    ui.snapshot.error = gog::InstallError::none;
    ui.snapshot.done = ui.snapshot.total = 0;
    downloadQueued(ui.game.name);
    applyGogInstallProgress();
    const auto root = dataRoot(), folder = ui.request.install_directory;
    const auto id = wideLenient(ui.game.source_id);
    const auto finish = [job](Launcher& app, std::optional<unsigned long> result) {
        if (app.ubi_job_ != job) return;
        app.ubi_job_.reset();
        auto& current = app.gog_install_ui_;
        if (current.game.source != GameSource::ubisoft) return;
        const auto code = result.value_or(1ul);
        current.snapshot.state = !code ? gog::InstallState::completed : !job->load() ? gog::InstallState::cancelled : gog::InstallState::error;
        if (current.snapshot.state == gog::InstallState::error) {
            current.snapshot.error = code == 5 ? gog::InstallError::storage : code == 3 ? gog::InstallError::account :
                code == 4 ? gog::InstallError::unavailable : gog::InstallError::network;
            app.showNotification(NotificationKind::error, current.game.name, problem(code));
        }
        app.applyGogInstallProgress();
        if (!code) {
            app.markCompletedInstall(current.game);
            app.downloadFinished(current.game.name, &current.game);
        }
        app.refreshPcLibraries(); app.buildShelves(); app.refreshDownloads();
        InvalidateRect(app.hwnd_, nullptr, FALSE);
    };
    if (!runOnWorker([job, root, folder, id, post = uiPost(), alive = alive_, limit = settings_.download_limit] {
        const auto exe = helper(root.parent_path(), [alive, job] { return !alive->load() || !job->load(); });
        if (exe.empty()) return 6ul;
        auto result = helper_process::run(exe, exe.parent_path(), {root.wstring(), L"install", id, folder.wstring(), std::to_wstring(limit)}, {},
            [alive, job] { return !alive->load() || !job->load(); }, {}, [job, post](std::string_view line) {
                std::istringstream input{std::string(line)};
                uint64_t done = 0, total = 0;
                if (!(input >> done >> total) || !total || done > total) return;
                post([job, done, total](Launcher& app) {
                    if (app.ubi_job_ != job) return;
                    auto& s = app.gog_install_ui_.snapshot;
                    s.done = done; s.total = total;
                    app.applyGogInstallProgress();
                    InvalidateRect(app.hwnd_, nullptr, FALSE);
                });
            });
        return result.ok ? 0ul : result.started && result.exit_code ? result.exit_code : result.started ? 1ul : 6ul;
    }, finish)) finish(*this, std::nullopt);
}
#endif
