// PC settings: one store row on the overview; its account/library actions behind the cog.
#include "launcher.hpp"
#include "../library/openbnet.hpp"
#ifdef _WIN32
#include "ubisoft.hpp"
#else
#include "../platform/process_spawn.hpp"
#include "../platform/system.hpp"
#endif
#include "../net/json.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/unix_time.hpp"
#include <algorithm>

using namespace settings_ui;
namespace {
template<class State> bool signing(State state) {
    return state == State::preparing || state == State::signing_in || state == State::verifying;
}
template<class State> bool working(State state) { return signing(state) || state == State::syncing; }
// The Xbox helper signs in in its own window: no separate verification step.
bool xboxSigning(xbox_account::State state) { return state == xbox_account::State::preparing || state == xbox_account::State::signing_in; }
bool xboxWorking(xbox_account::State state) { return xboxSigning(state) || state == xbox_account::State::syncing; }
std::wstring syncedAt(uint64_t seconds) {
    if (!seconds) return {};
    const time_t time = static_cast<time_t>(seconds); tm local{}; localtime_s(&local, &time);
    wchar_t text[64]{}; wcsftime(text, std::size(text), L"%Y-%m-%d %H:%M", &local);
    return tr(L"Ostatnia synchronizacja: ") + std::wstring(text);
}
}

void Launcher::pcSettingsRows() {
    const auto steamInstalled = [&] {
        const auto steam_installed = std::count_if(installed_library_.begin(), installed_library_.end(), [](const auto& game) {
            return game.source == GameSource::steam && game.kind == GameKind::steam && game.installed;
        });
        return tr(L"Zainstalowane: ") + std::to_wstring(steam_installed);
    };
    const auto installed = [&](GameSource source) {
        return std::count_if(store_library_.begin(), store_library_.end(), [&](const auto& game) { return game.source == source && game.installed; });
    };
#ifdef _WIN32
    const bool direct = settings_.ubisoft_method == AppSettings::UbisoftMethod::direct;
    const bool linked_ubi = direct && settings_state_.platform().value_or(GameSource::ubisoft) == GameSource::ubisoft
                            && ubisoft_direct::linked();
#else
    constexpr bool direct = false, linked_ubi = false;
#endif
    const auto library = [&](GameSource source) {
        if (pc_scanning_) return std::wstring(tr(L"Skanowanie…"));
        const auto local = tr(L"Zainstalowane: ") + std::to_wstring(installed(source));
        if (source == GameSource::ubisoft && !direct && ubisoft_unreadable_) return local + L" · " + tr(L"Nie udało się odczytać listy z Ubisoft Connect");
        if ((source == GameSource::ubisoft && (direct ? linked_ubi : ubisoft_account_)) || (source == GameSource::ea && ea_import_.snapshot)) {
            size_t owned = 0;
            for (const auto* list : {&store_library_, &store_private_library_})
                owned += std::count_if(list->begin(), list->end(), [&](const auto& game) { return game.source == source; });
            return tr(L"Biblioteka: ") + std::to_wstring(owned) + L" · " + local;
        }
        if (source == GameSource::battlenet) return battlenet_available_ ? tr(L"Lokalne instalacje: ") + std::to_wstring(installed(source)) : std::wstring(tr(L"Lokalne instalacje: stan niedostępny"));
        return local;
    };
    const auto account = [&](GameSource source) {
        if (source == GameSource::gog)
            return gog_state_.state == gog::State::disconnected && gog_state_.failure == gog::Failure::none ? std::wstring(tr(L"Konto niepołączone")) : gog::statusText(gog_state_);
        if (source == GameSource::epic)
            return epic_state_.state == epic::State::disconnected && epic_state_.failure == epic::Failure::none ? std::wstring(tr(L"Konto niepołączone")) : epic::statusText(epic_state_);
        if (source == GameSource::amazon) return amazon::statusText(amazon_state_);
        if (source == GameSource::itch) {
            if (itch_syncing_) return std::wstring(tr(L"Synchronizacja…"));
            if (!itch_status_.empty()) return itch_status_;
            const bool has_key = !userSecret(L"ITCH_API_KEY", L"itch_api_key.txt").empty();
            if (!has_key) return std::wstring(tr(L"Konto niepołączone"));
            return tr(L"Biblioteka: ") + std::to_wstring(itch_library_.size());
        }
        if (source == GameSource::xbox && (xbox_state_.state != xbox_account::State::disconnected || xbox_state_.failure != xbox_account::Failure::none))
            return xbox_account::statusText(xbox_state_);
        if (source == GameSource::ea) return ea_import_.busy ? std::wstring(tr(L"Importowanie…")) : ea_import_.awaiting ?
            std::wstring(tr(L"Oczekiwanie na dane logowania")) : ea_import_.snapshot ? library(source) : std::wstring(tr(L"Konto niepołączone"));
        return library(source);
    };
    const auto platformRow = [&](GameSource source, int indent) {
        auto summary = account(source);
        if (source == GameSource::gog || source == GameSource::epic || source == GameSource::amazon ||
            (source == GameSource::xbox && (xbox_state_.state != xbox_account::State::disconnected || xbox_state_.failure != xbox_account::Failure::none)) ||
            (source == GameSource::ea && (!ea_import_.snapshot || ea_import_.busy || ea_import_.awaiting))) summary += L" · " + library(source);
        if (source == GameSource::battlenet && battlenet_import_.snapshot)
            summary += L" · " + std::wstring(tr(L"Gry konta: ")) + std::to_wstring(battlenet_import_.snapshot->games.size());
        if (source == GameSource::ubisoft && direct)
            summary = std::wstring(L"Launchme · ") + (linked_ubi ? summary : tr(L"Konto niepołączone"));
        Row row{Id::pc_platform, Control::platform, source == GameSource::ubisoft && direct ? L"Ubisoft" : sourceName(source), std::move(summary), tr(L"Opcje"), settings_.enabled_pc_sources.contains(sourceSlug(source))};
        row.source = source; row.indent = indent;
        settings_rows_.push_back(std::move(row));
    };
    if (!settings_state_.platform()) {
        // A single fold holds every disabled source, including the local catalogues.
        const size_t first = settings_rows_.size();
        std::vector<Row> inactive;
        const auto sourceRow = [&](Row row) {
            if (row.checked) settings_rows_.push_back(std::move(row));
            else {
                row.indent = 1;
                inactive.push_back(std::move(row));
            }
        };
        {
            auto summary = steamInstalled();
            if (aurelia_active_) summary += L" · Aurelia";
            Row steam{Id::pc_platform, Control::platform, L"Steam", std::move(summary), tr(L"Opcje"), settings_.steam_enabled};
            steam.source = GameSource::steam;
            sourceRow(std::move(steam));
        }
        {
            auto summary = drmSummary();
            if (!custom_games_.empty()) summary += L" · " + (tr(L"Dodane ręcznie: ") + std::to_wstring(custom_games_.size()));
            Row drm{Id::pc_platform, Control::platform, tr(L"Katalog DRM-free"), std::move(summary), tr(L"Opcje"),
                    settings_.enabled_pc_sources.contains(sourceSlug(GameSource::drmfree))};
            drm.source = GameSource::drmfree; sourceRow(std::move(drm));
        }
        {
            Row own{Id::pc_platform, Control::platform, tr(L"Aplikacje"), appsSummary(), tr(L"Opcje"), appsShown()};
            own.source = GameSource::app; sourceRow(std::move(own));
        }
        // The stores that are on, then the others in a fold: most players use two or three of them. A store
        // switched on or off moves at once (pcSettingsActivate keeps the focus on it).
        std::vector<GameSource> off;
        for (const auto source : platformOrder()) {
            if (source == GameSource::steam || source == GameSource::drmfree || source == GameSource::app) continue;
            if (!settings_.enabled_pc_sources.contains(sourceSlug(source))) { off.push_back(source); continue; }
            platformRow(source, 0);
        }
        const auto count = inactive.size() + off.size();
        if (!count) {
            settings_rows_[first].section = tr(L"Platformy PC");
            return;
        }
        // What is inside, by name (three, then how many more).
        std::wstring names;
        for (size_t i = 0; i < count && i < 3; ++i)
            names += (i ? L", " : L"") + (i < inactive.size() ? inactive[i].title : std::wstring(sourceName(off[i - inactive.size()])));
        if (count > 3) names += L" +" + std::to_wstring(count - 3);
        Row fold{Id::platforms_more, Control::fold, tr(L"Więcej platform"), names + L" · " + tr(L"Włącz, żeby dodać ich gry."),
                 std::to_wstring(count), platforms_all_};
        settings_rows_.push_back(std::move(fold));
        settings_rows_[first].section = tr(L"Platformy PC");
        if (platforms_all_) {
            for (auto& row : inactive) settings_rows_.push_back(std::move(row));
            for (const auto source : off) platformRow(source, 1);
        }
        return;
    }

    const auto source = *settings_state_.platform();
    if (source == GameSource::drmfree) { drmSettingsRows(); return; }
    if (source == GameSource::app) { appsSettingsRows(); return; }
    const auto add = [&](Row row) { row.source = source; settings_rows_.push_back(std::move(row)); };
    const auto addExcluded = [&] {
        const auto prefix = std::string(sourceSlug(source)) + ':';
        const auto count = std::count_if(library_state_.excluded_games.begin(), library_state_.excluded_games.end(),
            [&](const auto& entry) { return entry.first.starts_with(prefix); });
        add({Id::pc_excluded, Control::action, tr(L"Wykluczone gry"),
             count ? tr(L"Poza wyszukiwaniem i listą ukrytych gier: ") + std::to_wstring(count)
                   : std::wstring(tr(L"Brak wykluczonych gier")), tr(L"Zarządzaj")});
    };
    const auto addInstallFolder = [&] {
        const auto* custom = storeInstallFolderSetting(source);
        if (!custom) return;
        const bool empty = custom->empty();
        add({Id::store_install_folder, Control::action, tr(L"Folder instalacji"),
             empty ? defaultStoreInstallRoot(source).wstring() : custom->wstring(),
             tr(L"Zmień…")});
        if (!empty) add({Id::store_install_reset, Control::action, tr(L"Przywróć domyślny folder"),
                         defaultStoreInstallRoot(source).wstring(), tr(L"Przywróć")});
    };
    if (source == GameSource::steam) {
        // The Steam client's library and launch options, then Aurelia: optional, and only for the
        // games it is chosen for (or every game, with its default), the client keeps the rest.
        // Silent Steam launch and hiding Steam's transient "Launching…" window stay always on.
        auto status = steamSyncStatus();
        if (steam_sync_error_.empty()) status = steamInstalled() + L" · " + status;
        add({Id::steam_sync, Control::action, tr(L"Biblioteka"), std::move(status), refreshLabel(Id::steam_sync, source)});
        {
            std::error_code ec;
            const auto root = findSteamRoot();
            const bool has_root = !root.empty() && std::filesystem::is_directory(root, ec);
            const bool cef_installed = has_root && std::filesystem::exists(root / L".cef-enable-remote-debugging", ec);
            const bool connected = steam_sync_snapshot_ && steam_sync_snapshot_->account == account_ && steam_sync_error_.empty();
            std::wstring desc;
            if (!has_root) desc = tr(L"Nie znaleziono folderu instalacji Steam.");
            else if (cef_installed && connected) desc = tr(L"Połączono. Zmiany kolekcji i prywatności trafiają od razu do Steam.");
            else if (cef_installed) desc = tr(L"Uruchom Steam ponownie, aby połączyć mostek.");
            else desc = tr(L"Synchronizuje kolekcje i prywatność gier. Włącza debugowanie CEF po restarcie Steam.");
            Row bridge{Id::steam_cef_bridge, Control::toggle, tr(L"Mostek Steam (CEF)"), std::move(desc), {}, cef_installed};
            bridge.locked = !has_root;
            add(std::move(bridge));
        }
        add({Id::steam_account_switch, Control::toggle, tr(L"Automatyczna zmiana konta"),
            tr(L"Jeśli gra należy do innego konta, Steam uruchomi się ponownie na tym koncie."),
            {}, settings_.steam_account_switch});
        add({Id::steam_install_dialog, Control::toggle, tr(L"Wybór dysku w Launchme"),
            tr(L"Wybierz bibliotekę przed instalacją. Steam zrestartuje się w tle i pobierze grę."),
            {}, settings_.steam_install_dialog});
        add({Id::steam_collection_fallback, Control::toggle, tr(L"Gry bez potwierdzonej licencji"),
            tr(L"Pokaż też niezainstalowane gry z kolekcji, dla których Steam nie zgłasza licencji."),
            {}, settings_.steam_collection_fallback});
        if (aurelia_authenticated_) {
            Row integration{Id::aurelia, Control::toggle, tr(L"Włącz integrację"),
                tr(L"Instalacja, aktualizacje, zapisy w chmurze, DLC i Warsztat bez klienta Steam."), {}, settings_.aurelia};
            integration.section = L"Aurelia"; add(std::move(integration));
            // Aurelia instead of the Steam client: the library comes from it too (after a restart, as the
            // library worker starts once), and every game installs, updates and starts through it.
            std::wstring replaces = tr(L"Zmiana biblioteki po restarcie Launchme. Family Sharing w Windows wymaga Steam.");
            if (settings_.aurelia && settings_.aurelia_default != aurelia_library_source_ && aurelia_steam_client_)
                replaces = tr(L"Uruchom Launchme ponownie. Family Sharing w Windows wymaga Steam.");
            Row managed{Id::aurelia_default, Control::toggle, tr(L"Domyślnie używaj Aurelii"), std::move(replaces), {}, settings_.aurelia_default};
            managed.locked = !settings_.aurelia; add(std::move(managed));
            Row cloud{Id::aurelia_cloud, Control::toggle, tr(L"Zapisy w chmurze"),
                tr(L"Synchronizuj zapisy gier obsługiwanych przez Aurelię."), {}, settings_.aurelia_cloud};
            cloud.locked = !settings_.aurelia; add(std::move(cloud));
        }
        // Its version and who is signed in (or that nobody is).
        std::wstring state = aurelia_version_.empty() ? std::wstring(tr(L"Instaluj gry i synchronizuj zapisy bez klienta Steam.")) : aurelia_version_;
        if (aurelia::support(aurelia_version_) == aurelia::Support::outdated)
            state += L" · " + std::wstring(tr(L"Wymagana aktualizacja Aurelii do ")) + std::wstring(aurelia::pinned_version);
        if (!aurelia_version_.empty() && aurelia_authenticated_)
            state += L" · " + (aurelia_account_name_.empty() ? std::wstring(tr(L"Zalogowano")) : tr(L"Zalogowano: ") + aurelia_account_name_);
        else if (!aurelia_version_.empty() && aurelia_session_known_) state += L" · " + std::wstring(tr(L"Nie zalogowano"));
        Row open{Id::aurelia_open, Control::action, aurelia_authenticated_ ? tr(L"Konto i wersja") : L"Aurelia", std::move(state), tr(L"Otwórz")};
        add(std::move(open));
        return;
    }
    if (source == GameSource::gog || source == GameSource::epic) {
        const bool is_gog = source == GameSource::gog;
        const bool busy = is_gog ? working(gog_state_.state) : working(epic_state_.state);
        const bool connected = is_gog ? !gog_state_.account.empty() : !epic_state_.account.empty();
        const bool callback = is_gog ? gog_state_.state == gog::State::signing_in : epic_state_.state == epic::State::signing_in;
        add({Id::pc_connect, Control::action, tr(L"Konto"), account(source), busy ? tr(L"Anuluj") : connected ? (is_gog ? tr(L"Zmień konto") : tr(L"Dodaj konto")) : tr(L"Połącz")});
        if (callback) add({is_gog ? Id::gog_callback : Id::epic_callback, Control::secret,
            is_gog ? tr(L"Adres powrotu") : tr(L"Kod logowania"),
            is_gog ? tr(L"Wklej tutaj cały adres z przeglądarki po logowaniu.") : tr(L"Wklej authorizationCode lub całą odpowiedź JSON po logowaniu."),
            is_gog ? tr(L"Wklej adres") : tr(L"Wklej kod")});
        const auto sync = syncedAt(is_gog ? gog_state_.synced_at : epic_state_.synced_at);
        const auto refresh = connected ? (is_gog ? Id::gog_refresh : Id::epic_refresh) : Id::pc_refresh;
        add({refresh, Control::action, tr(L"Biblioteka"), library(source) + (sync.empty() ? L"" : L" · " + sync), refreshLabel(refresh, source)});
        addExcluded();
        addInstallFolder();
        if (!is_gog) {
            Row gifts{Id::epic_free_games, Control::toggle, tr(L"Darmowe gry w bibliotece"),
                tr(L"Pokaż czasowe promocje. Wybierz „Odbierz”, aby otworzyć stronę gry w Epic."), {}, settings_.epic_free_games};
            add(std::move(gifts));
        }
        if (is_gog) {
            // Comet: the games' Galaxy features with this account, without the Galaxy client.
            Row comet{Id::gog_comet, Control::toggle, tr(L"Osiągnięcia bez Galaxy"),
                tr(L"Comet obsługuje też statystyki i rankingi. Jednorazowe pobranie ok. 14 MB."),
                {}, settings_.gog_comet};
            add(std::move(comet));
            std::vector<Row> service;
#ifndef __APPLE__ // galaxy-helper, its way into Wine, is a Linux library.
            gogOverlayRow(service);
#endif
            gogGalaxyServiceRow(service);
            for (auto& row : service) add(std::move(row));
        }
        if (!is_gog && !epic_state_.accounts.empty()) {
            for (const auto& user : epic_state_.accounts) {
                Row logout{Id::epic_logout, Control::action, epic_state_.accountLabel(user.id),
                    tr(L"Usuń lokalną sesję i bibliotekę kontową."), tr(L"Wyloguj")};
                logout.key = user.id;
                add(std::move(logout));
            }
        } else if (connected || (!is_gog && epic_state_.failure == epic::Failure::storage)) add({is_gog ? Id::gog_logout : Id::epic_logout, Control::action, tr(L"Sesja w Launchme"),
            tr(L"Usuń lokalną sesję i bibliotekę kontową."), tr(L"Wyloguj")});
        return;
    }
    if (source == GameSource::amazon) {
        // Nile first: downloaded only when asked, needed for the account, downloads and updates.
        const auto& state = amazon_state_;
        const bool busy = working(state.state), connected = !state.account.empty();
        Row helper{Id::amazon_helper, Control::action, tr(L"Pomocnik Amazon Games"),
            state.downloading ? amazon::statusText(state) : state.helper ?
                std::wstring(L"Nile · ") + std::wstring(amazon::helper_version) :
                std::wstring(tr(L"Nile umożliwia logowanie i pobieranie gier (ok. 12 MB).")),
            state.downloading ? tr(L"Pobieranie…") : state.helper ? tr(L"Usuń") : tr(L"Pobierz")};
        helper.locked = state.downloading || (state.helper && amazon_service_ && amazon_service_->busy()); add(std::move(helper));
        add({Id::pc_connect, Control::action, tr(L"Konto"), account(source), busy ? tr(L"Anuluj") : connected ? tr(L"Zmień konto") : tr(L"Połącz")});
        if (state.state == amazon::State::signing_in) add({Id::amazon_callback, Control::secret, tr(L"Adres po logowaniu"),
            tr(L"Zaloguj się na stronie Amazon, potem wklej tutaj cały adres z paska przeglądarki."), tr(L"Wklej adres")});
        const auto sync = syncedAt(state.synced_at);
        const auto refresh = connected ? Id::amazon_refresh : Id::pc_refresh;
        add({refresh, Control::action, tr(L"Biblioteka"), library(source) + (sync.empty() ? L"" : L" · " + sync), refreshLabel(refresh, source)});
        addExcluded();
        addInstallFolder();
        if (connected) add({Id::amazon_logout, Control::action, tr(L"Sesja w Launchme"), tr(L"Usuń lokalną sesję i bibliotekę kontową."), tr(L"Wyloguj")});
        return;
    }
    if (source == GameSource::gacha) {
        add({Id::pc_refresh, Control::action, tr(L"Biblioteka"), library(source), refreshLabel(Id::pc_refresh, source)});
        const auto location = [&](Id id, const wchar_t* name, const std::filesystem::path& path) {
            add({id, Control::action, name, path.empty() ? std::wstring(tr(L"Wykrywanie automatyczne")) : path.wstring(),
                 path.empty() ? tr(L"Wskaż…") : tr(L"Wyczyść")});
        };
        location(Id::gacha_folder, tr(L"Folder gier Gacha"), settings_.gacha_folder);
        location(Id::gacha_hoyo, L"HoYoPlay", settings_.gacha_hoyo);
        location(Id::gacha_kuro, L"Kuro Games", settings_.gacha_kuro);
        add({Id::gacha_pin, Control::action, tr(L"Przypnij grę do Gacha"),
             tr(L"Wykryte gry otwierają oficjalnego klienta. Możesz też wskazać własny skrót lub program."), tr(L"Wskaż…")});
        for (const auto& game : store_library_) {
            if (game.source != GameSource::gacha || game.source_id.starts_with("pin")) continue;
#ifdef _WIN32
            const auto status = tr(L"Wykryto grę i klienta Windows");
#else
            const auto status = tr(L"Klient Windows · zgodność z Wine niezweryfikowana");
#endif
            Row detected{Id::pc_refresh, Control::action, game.name, status,
                         game.source_id == "wuwa" ? L"Kuro Games" : L"HoYoPlay"};
            detected.key = gameKey(game);
            detected.locked = true;
            add(std::move(detected));
        }
        for (const auto& pin : settings_.gacha_pins) {
            Row item{Id::gacha_unpin, Control::action, pin.stem().wstring(), pin.wstring(), tr(L"Odepnij")};
            item.key = text_encoding::utf8Lenient(pin.wstring());
            add(std::move(item));
        }
        return;
    }
#ifdef _WIN32
    if (source == GameSource::ubisoft) {
        ubiSettings();
        if (direct) {
            const bool busy = ubi_busy_ || !!ubi_job_;
            const auto info = linked_ubi ? tr(L"Konto połączone") : tr(L"W razie potrzeby Launchme pobierze pomocnika (5 MB).");
            Row login{Id::ubi_login, Control::action, tr(L"Konto Ubisoft"),
                ubi_busy_ ? tr(L"Łączenie…") : !ubi_status_.empty() ? ubi_status_ : info,
                linked_ubi ? tr(L"Zmień konto") : tr(L"Połącz")};
            login.locked = busy;
            add(std::move(login));
            if (linked_ubi) {
                Row sync{Id::ubi_refresh, Control::action, tr(L"Biblioteka i aktualizacje"), library(source), tr(L"Odśwież")};
                sync.locked = busy;
                add(std::move(sync));
            }
            addInstallFolder();
            if (!linked_ubi) return;
            Row logout{Id::ubi_logout, Control::action, tr(L"Sesja w Launchme"), tr(L"Zainstalowane gry pozostaną na dysku."), tr(L"Wyloguj")};
            logout.locked = busy;
            add(std::move(logout));
            bool first = true;
            for (const auto& game : store_library_) {
                if (game.source != source || !game.installed || game.account_id != "ubisoft-direct") continue;
                Row repair{Id::ubi_repair, Control::action, game.name, tr(L"Sprawdź pliki i pobierz brakujące lub uszkodzone części."), tr(L"Napraw")};
                if (first) repair.section = tr(L"Zainstalowane gry");
                first = false;
                repair.key = game.source_id;
                repair.locked = busy;
                add(std::move(repair));
            }
            return;
        }
        if (settings_.ubisoft_method == AppSettings::UbisoftMethod::ask) return;
    }
#endif
    if (source == GameSource::itch) {
        const bool has_key = !userSecret(L"ITCH_API_KEY", L"itch_api_key.txt").empty();
        add({Id::itch_key, Control::secret, tr(L"Klucz API itch.io"),
            tr(L"Z itch.io → Settings → API keys. Zapisywany w postaci zaszyfrowanej."),
            has_key ? std::wstring(tr(L"Zapisane")) : std::wstring(tr(L"Brak"))});
        add({Id::itch_refresh, Control::action, tr(L"Biblioteka"),
            itch_syncing_ ? std::wstring(tr(L"Synchronizacja z itch.io…"))
                          : (!itch_status_.empty() ? itch_status_
                                                   : (tr(L"Gry konta: ") + std::to_wstring(itch_library_.size()))),
            refreshLabel(Id::itch_refresh, source)});
        addExcluded();
        addInstallFolder();
        if (has_key || !itch_library_.empty())
            add({Id::itch_logout, Control::action, tr(L"Sesja w Launchme"), tr(L"Usuń klucz API i lokalną listę gier itch.io."), tr(L"Wyloguj")});
        return;
    }
    if (source == GameSource::xbox) {
        // The Xbox app's installs need nothing; the account (and Launchme's own installs) need the
        // Xodus-based helper, downloaded only when asked.
        const auto& state = xbox_state_;
        const bool busy = xboxWorking(state.state), connected = !state.account.empty();
        Row helper{Id::xbox_helper, Control::action, tr(L"Pomocnik Xbox"),
            state.downloading ? xbox_account::statusText(state) : state.helper ?
                tr(L"Konto Xbox przez Xodus, wersja ") + std::wstring(xbox_account::helper_version) :
                std::wstring(tr(L"Xodus obsługuje logowanie, bibliotekę i Game Pass (ok. 15 MB).")),
            state.downloading ? tr(L"Pobieranie…") : state.helper ? tr(L"Usuń") : tr(L"Pobierz")};
        helper.locked = state.downloading || (state.helper && xbox_service_ && xbox_service_->busy()); add(std::move(helper));
        add({Id::pc_connect, Control::action, tr(L"Konto"), xbox_account::statusText(state), busy ? tr(L"Anuluj") : connected ? tr(L"Zmień konto") : tr(L"Połącz")});
        const auto sync = syncedAt(state.synced_at);
        const auto refresh = connected ? Id::xbox_refresh : Id::pc_refresh;
        add({refresh, Control::action, tr(L"Biblioteka"), library(source) + (sync.empty() ? L"" : L" · " + sync), refreshLabel(refresh, source)});
#ifdef _WIN32 // Elsewhere there is no Xbox app: the helper is the only way (xboxOwnInstall).
        Row own{Id::xbox_own_install, Control::toggle, tr(L"Instaluj przez Launchme"),
            tr(L"Tryb eksperymentalny. Niektóre gry wymagają Gaming Services."),
            {}, settings_.xbox_own_install};
        own.locked = !connected; add(std::move(own));
#endif
        if (connected) {
            // The account's offline PC: Microsoft keeps one per account and limits changes, so a
            // change needs a second press, with the changes left shown.
            const bool armed = drm_confirm_ == "xbox-offline";
            const auto& offline = state.offline;
            auto description = xbox_account::offlineText(state, unix_time::now());
            if (armed) {
                description = tr(L"Naciśnij ponownie, aby potwierdzić. Microsoft pozwala zmienić komputer offline tylko kilka razy w roku");
                if (offline.remaining && offline.max) description += std::wstring(L" (") + tr(L"zostało ") + std::to_wstring(*offline.remaining) + L"/" + std::to_wstring(*offline.max) + L")";
                description += L".";
            }
            Row row{Id::xbox_offline, Control::action, tr(L"Gra offline na tym PC"), std::move(description),
                state.offline_busy ? std::wstring(tr(L"Czekaj…")) : !offline.enabled ? std::wstring(tr(L"Sprawdź")) : armed ? std::wstring(tr(L"Potwierdź")) :
                *offline.enabled ? std::wstring(tr(L"Wyłącz")) : std::wstring(tr(L"Włącz"))};
            row.key = "xbox-offline";
            row.locked = state.offline_busy || (offline.enabled && !*offline.enabled && offline.remaining && !*offline.remaining && !armed);
            add(std::move(row));
        }
        addExcluded();
        addInstallFolder();
        if (connected) add({Id::xbox_logout, Control::action, tr(L"Sesja w Launchme"), tr(L"Usuń lokalną sesję i bibliotekę kontową."), tr(L"Wyloguj")});
    } else if (source == GameSource::ea) {
        add({Id::pc_connect, Control::action, tr(L"Konto"), account(source), ea_import_.busy ? tr(L"Importowanie…") :
            ea_import_.awaiting ? tr(L"Anuluj") : ea_import_.snapshot ? tr(L"Zmień konto") : tr(L"Połącz")});
        if (ea_import_.awaiting) add({Id::ea_callback, Control::secret, tr(L"Dane logowania"),
            tr(L"Zaloguj się na ea.com, odśwież kartę z access_token, skopiuj całą stronę i wklej tutaj."), tr(L"Wklej odpowiedź")});
        add({ea_import_.snapshot ? Id::ea_refresh : Id::pc_refresh, Control::action, tr(L"Biblioteka"),
            ea_import_.snapshot ? syncedAt(ea_import_.snapshot->synced_at) : library(source), ea_import_.snapshot ? std::wstring(tr(L"Odśwież")) : refreshLabel(Id::pc_refresh, source)});
        if (ea_import_.snapshot) add({Id::ea_remove, Control::action, tr(L"Zapisana biblioteka"), tr(L"Usuń zapisaną bibliotekę konta."), tr(L"Usuń")});
    } else if (source == GameSource::battlenet) {
        const bool enabled = settings_.openbnet_enabled;
        const auto& state = battlenet_import_;
        const bool linked = state.snapshot && state.snapshot->account.starts_with("openbnet:");
        const auto tag = linked ? text_encoding::wideLenient(state.snapshot->account.substr(9)) : std::wstring{};
        Row toggle{Id::openbnet_toggle, Control::toggle, tr(L"Używaj OpenBNet"),
#ifdef _WIN32
            tr(L"Połącz konto, instaluj i uruchamiaj zgodne gry bez oficjalnego klienta."),
#elif defined(__APPLE__)
            tr(L"Instaluj i uruchamiaj zgodne gry przez Wine, bez oficjalnego klienta."),
#else
            tr(L"Importuj instalacje z OpenBNet i uruchamiaj je przez umu i Proton."),
#endif
            {}, enabled};
        toggle.locked = state.busy || openbnet_pause_ != nullptr;
        add(std::move(toggle));
#ifdef _WIN32
        if (enabled) {
            Row login{Id::pc_connect, Control::action, tag.empty() ? std::wstring(tr(L"Konto Battle.net")) : tag,
                linked ? syncedAt(state.snapshot->synced_at) : std::wstring(tr(L"Zaloguj się w oknie Battle.net, aby pobrać swoje gry.")),
                state.busy ? tr(L"Łączenie…") : linked ? tr(L"Odśwież") : tr(L"Zaloguj się")};
            login.locked = state.busy;
            add(std::move(login));
        }
#elif !defined(__APPLE__) // macOS: Launchme's own helper, nothing to build or open.
        if (enabled) {
            const auto paths = openbnet::locations();
            Row client_row{Id::openbnet_client, Control::action, tr(L"Klient OpenBNet"),
                openbnet_building_ ? std::wstring(tr(L"Kompilacja w tle może potrwać kilka minut.")) :
                paths.program.empty() ? std::wstring(tr(L"Budowa ze źródeł wymaga Rust 1.92+, Cargo i kompilatora C.")) :
                std::wstring(tr(L"Gry i aktualizacje w kliencie OpenBNet.")), openbnet_building_ ? tr(L"Instalowanie…") :
                paths.program.empty() ? tr(L"Pobierz i zbuduj") : tr(L"Otwórz")};
            client_row.locked = openbnet_building_;
            add(std::move(client_row));
        }
#endif
        if (state.snapshot || installed(source)) {
            const auto counts = (state.snapshot ? tr(L"Gry konta: ") + std::to_wstring(state.snapshot->games.size()) + L" · " : std::wstring{}) +
                tr(L"Zainstalowane: ") + std::to_wstring(installed(source));
            Row games{Id::openbnet_library, Control::action, tr(L"Biblioteka Battle.net"), counts, tr(L"Otwórz")};
            games.locked = state.busy || pc_scanning_;
            add(std::move(games));
        }
#ifdef __APPLE__
        // No sign-in window of OpenBNet's here: the account's games come from the pasted page.
        const bool by_hand = !linked;
#else
        const bool by_hand = !enabled && !linked;
#endif
        if (by_hand) {
            add({Id::battlenet_import, Control::action, tr(L"Ręczny import gier"),
                state.snapshot ? syncedAt(state.snapshot->synced_at) : std::wstring(tr(L"Skopiuj listę gier ze strony konta lub włącz OpenBNet.")),
                state.busy ? tr(L"Importowanie…") : state.awaiting ? tr(L"Anuluj") : state.snapshot ? tr(L"Odśwież") : tr(L"Importuj")});
            if (state.awaiting) add({Id::battlenet_callback, Control::secret, tr(L"Lista gier"),
                tr(L"Po zalogowaniu odśwież kartę games-and-subs, skopiuj całą stronę i wklej tutaj."), tr(L"Wklej listę")});
        }
        add({Id::openbnet_more, Control::fold, tr(L"Więcej opcji"), tr(L"Instalacje, oficjalny klient i projekt OpenBNet"), {}, openbnet_more_});
        if (!openbnet_more_) return;
        const auto first = settings_rows_.size();
#if defined(_WIN32) || defined(__APPLE__)
        if (enabled) {
            const auto paths = openbnet::locations(settings_.openbnet_folder);
            Row folder{Id::openbnet_folder, Control::action, tr(L"Folder gier OpenBNet"),
                paths.program.empty() ? std::wstring(tr(L"Brakuje programu launchme-openbnet obok Launchme.")) :
                settings_.openbnet_folder.empty() ? std::wstring(tr(L"Wykrywanie automatyczne lub folder z plikiem .build.info.")) :
                settings_.openbnet_folder.wstring(), settings_.openbnet_folder.empty() ? tr(L"Wskaż…") : tr(L"Wyczyść")};
            folder.locked = paths.program.empty();
            add(std::move(folder));
        }
#endif
        add({Id::pc_refresh, Control::action, tr(L"Zainstalowane gry"), library(source), refreshLabel(Id::pc_refresh, source)});
        const bool client = std::any_of(pc_clients_.begin(), pc_clients_.end(), [&](const auto& entry) { return entry.source == source && !entry.executable.empty(); });
        add({Id::pc_client, Control::action, tr(L"Oficjalny klient Battle.net"), tr(L"Instalacja i aktualizacja gier."),
            client ? tr(L"Otwórz") : tr(L"Pobierz")});
        add({Id::openbnet_source, Control::action, tr(L"Projekt OpenBNet"), L"GloriousEggroll / openbnet", L"GitHub"});
#ifdef _WIN32
        if (linked || enabled)
            add({Id::battlenet_remove, Control::action, tr(L"Wyloguj z OpenBNet"), tr(L"Usuń lokalną sesję OpenBNet i gry pobrane z konta. Instalacje zostaną."), tr(L"Wyloguj")});
        else
#endif
        if (state.snapshot) add({Id::battlenet_remove, Control::action, tr(L"Zapisana biblioteka"), tr(L"Usuń zaimportowaną listę gier."), tr(L"Usuń")});
        for (auto i = first; i < settings_rows_.size(); ++i) settings_rows_[i].indent = 1;
        return;
    } else if (source == GameSource::multimc) {
        // Every instance is a game; MultiMC itself is portable, so it can be pointed at by hand.
        add({Id::pc_refresh, Control::action, tr(L"Instancje"), library(source), refreshLabel(Id::pc_refresh, source)});
        std::wstring found;
        for (const auto& client : pc_clients_) if (client.source == source && !client.executable.empty()) found = client.executable.wstring();
        auto description = settings_.multimc_path.empty() ? (found.empty() ? std::wstring(tr(L"Nie znaleziono Prism Launcher ani MultiMC")) :
            tr(L"Znaleziono: ") + found) : settings_.multimc_path.wstring();
        add({Id::multimc_path, Control::action, tr(L"Launcher"), std::move(description),
             settings_.multimc_path.empty() ? tr(L"Wskaż…") : tr(L"Wyczyść")});
    } else {
        add({Id::pc_refresh, Control::action, tr(L"Biblioteka"), library(source), refreshLabel(Id::pc_refresh, source)});
    }
#ifndef _WIN32
    if (source == GameSource::xbox) return; // The Xbox app is Windows' own.
#endif
    const bool client = std::any_of(pc_clients_.begin(), pc_clients_.end(), [&](const auto& entry) { return entry.source == source && !entry.executable.empty(); });
    add({Id::pc_client, Control::action, tr(L"Oficjalny klient"), client ? tr(L"Zainstalowany na tym komputerze") : tr(L"Nie wykryto instalacji"), client ? tr(L"Otwórz") : tr(L"Pobierz")});
}

// The overview's order: the DRM-free folders, Steam, then the stores by their (translated) names
// (Emulacja's tile sits between the first two rows, outside this list).
std::vector<GameSource> Launcher::platformOrder() const {
    std::vector<GameSource> stores(pc_sources.begin(), pc_sources.end());
    std::sort(stores.begin(), stores.end(), [](GameSource a, GameSource b) {
        return CompareStringEx(LOCALE_NAME_USER_DEFAULT, LINGUISTIC_IGNORECASE, sourceName(a), -1, sourceName(b), -1, nullptr, nullptr, 0) == CSTR_LESS_THAN;
    });
    stores.insert(stores.begin(), {GameSource::steam, GameSource::drmfree, GameSource::app});
    return stores;
}

void Launcher::openPlatformSettings(GameSource source) {
    openbnet_more_ = false;
#ifdef _WIN32
    ubi_enabling_ = false;
#endif
    const auto order = platformOrder();
    const auto found = std::find(order.begin(), order.end(), source);
    if (found == order.end()) return;
    const int index = static_cast<int>(found - order.begin()); // Platformy PC's rows (a folded store is found again by its row).
    if (settings_state_.category != static_cast<int>(settings_ui::Category::library))
        settings_state_.selectCategory(static_cast<int>(settings_ui::Category::library));
    settings_state_.closeAll(); // Another platform's page replaces this one; Back leads to the overview.
    drm_confirm_.clear();
    settings_ui::Row opener{Id::pc_platform, Control::platform};
    opener.source = source;
    settings_state_.open(Page::platform, {}, static_cast<int>(source), RowRef::of(opener));
    // Overview rows in platformOrder (if the row is not found again).
    settings_state_.pages.back().parent_row = index;
    clearSecretInput(); settings_motion_.valid = false; settingsPreviewFocus(); buildSettingsRows(); audio_.context();
}

bool Launcher::pcSettingsActivate(const Row& row) {
#ifdef _WIN32
    if (ubiActivate(row)) return true;
#endif
    if (drmSettingsActivate(row) || (row.id != Id::pc_platform && appsSettingsActivate(row))) return true;
    if (row.id == Id::pc_platform) {
        if (settings_state_.editing) openPlatformSettings(row.source);
        else {
            const auto source = row.source;
#ifdef _WIN32
            if (source == GameSource::ubisoft && !row.checked && settings_.ubisoft_method == AppSettings::UbisoftMethod::ask) {
                openPlatformSettings(source);
                ubi_enabling_ = true;
                settings_state_.options = true;
                return true;
            }
#endif
            bool enabled;
            if (source == GameSource::steam) {
                enabled = settings_.steam_enabled = !settings_.steam_enabled;
            } else {
                const auto key = sourceSlug(source);
                enabled = !settings_.enabled_pc_sources.erase(key);
                if (enabled) settings_.enabled_pc_sources.insert(key);
                if (enabled && source == GameSource::app) refreshApps();
            }
            settingsChanged(true);
            if (source == GameSource::steam) rebuildCards(true);
            audio_.context();
            // On, it joins the stores above "Więcej platform"; off, it goes into it: the focus goes with it
            // (onto the fold while that is closed).
            buildSettingsRows();
            const auto at = [&](auto wanted) { return std::find_if(settings_rows_.begin(), settings_rows_.end(), wanted); };
            auto moved = at([&](const Row& r) { return r.id == Id::pc_platform && r.source == source; });
            if (moved == settings_rows_.end()) moved = at([](const Row& r) { return r.id == Id::platforms_more; });
            if (moved != settings_rows_.end()) {
                settings_state_.selected[settings_state_.category] = static_cast<int>(moved - settings_rows_.begin());
                ensureSettingVisible();
            }
            // Amazon Games needs Nile: switching it on offers the download (its page, the button first);
            // going back is a normal answer, the button stays there.
            if (enabled && source == GameSource::amazon && !amazon_state_.helper && amazon_state_.account.empty()) {
                openPlatformSettings(GameSource::amazon);
                settings_state_.selected[settings_state_.category] = 0; settings_state_.options = true; ensureSettingVisible();
            }
        }
    } else if (row.id == Id::pc_connect) {
#ifdef _WIN32
        if (row.source == GameSource::battlenet && settings_.openbnet_enabled) { openBnetAccount(false); return true; }
#endif
        if (row.source == GameSource::gog) gogCommand(working(gog_state_.state) ? gog::Command::cancel : gog::Command::connect);
        else if (row.source == GameSource::epic) epicCommand(working(epic_state_.state) ? epic::Command::cancel : epic::Command::connect);
        else if (row.source == GameSource::amazon) amazonCommand(working(amazon_state_.state) ? amazon::Command::cancel : amazon::Command::connect);
        else if (row.source == GameSource::xbox) xboxCommand(xboxWorking(xbox_state_.state) ? xbox_account::Command::cancel : xbox_account::Command::connect);
        else if (row.source == GameSource::ea) { if (ea_import_.awaiting) cancelWebImport(row.source); else startWebImport(row.source); }
    } else if (row.id == Id::pc_excluded) openExcludedGames(row.source);
    else if (row.id == Id::store_install_folder || row.id == Id::store_install_reset) {
        const auto source = row.source;
        auto* target = storeInstallFolderSetting(source);
        if (!target) return true;
        const auto update = [this, source](const std::filesystem::path& path) {
            if (auto* slot = storeInstallFolderSetting(source)) *slot = path;
            settingsChanged(true);
            if (settingsOpen()) buildSettingsRows();
        };
        if (row.id == Id::store_install_reset) { update({}); return true; }
        file_browser::Request request;
        request.mode = file_browser::Mode::folder;
        request.title = std::wstring(sourceName(source)) + L" — " + std::wstring(tr(L"Domyślny folder instalacji"));
        request.initial = storeInstallRoot(source);
        request.native = [this, title = request.title, initial = request.initial] { return pickPath(hwnd_, true, title, {}, {}, false, initial); };
        openFileBrowser(std::move(request), [update](const std::filesystem::path& picked) {
            if (picked.is_absolute()) update(picked);
        });
    }
    else if (row.id == Id::openbnet_more) {
        openbnet_more_ = !openbnet_more_;
        buildSettingsRows(); audio_.context(); ensureSettingVisible();
    }
    else if (row.id == Id::openbnet_library) {
        if (row.locked) return true;
        if (pcSourceGames(GameSource::battlenet).empty()) {
            showNotification(NotificationKind::launch, L"Battle.net", tr(L"Brak widocznych gier. Sprawdź filtry biblioteki."));
            return true;
        }
        saveSettings();
        settings_state_.closeAll();
        showCategory(category_);
        if (desktop_mode_) desktopShowSection("source:battlenet");
        else openPcLibrary(GameSource::battlenet);
    }
    else if (row.id == Id::openbnet_source) {
        if (execute_(hwnd_, GameAction{openbnet::repository, {}, {}, ActionKind::open_client}) <= 32)
            showNotification(NotificationKind::error, tr(L"Nie można otworzyć klienta"), L"GitHub");
    }
    else if (row.id == Id::openbnet_toggle) {
        if (battlenet_import_.busy || openbnet_pause_) return true;
        if (battlenet_import_.awaiting) cancelWebImport(GameSource::battlenet);
        openbnet_more_ = false;
        settings_.openbnet_enabled = !settings_.openbnet_enabled;
        if (settings_.openbnet_enabled) settings_.enabled_pc_sources.insert("battlenet");
        settingsChanged(true);
        refreshPcLibraries();
        buildSettingsRows();
        audio_.context();
    }
#if defined(_WIN32) || defined(__APPLE__)
    else if (row.id == Id::openbnet_folder) {
        const auto update = [this](const std::filesystem::path& path) {
            settings_.openbnet_folder = path;
            settingsChanged(true);
            refreshPcLibraries();
            if (settingsOpen()) buildSettingsRows();
        };
        if (!settings_.openbnet_folder.empty()) { update({}); return true; }
        file_browser::Request request;
        request.mode = file_browser::Mode::folder;
        request.title = tr(L"Folder gier OpenBNet");
        request.native = [this, title = request.title] { return pickPath(hwnd_, true, title, {}, {}, false, {}); };
        openFileBrowser(std::move(request), [update](const std::filesystem::path& picked) {
            if (picked.is_absolute()) update(picked);
        });
    }
#else
    else if (row.id == Id::openbnet_client) {
        if (openbnet_building_) return true;
        const auto program = openbnet::locations().program;
        if (!program.empty()) {
            GameAction open{program.wstring(), {}, program.parent_path(), ActionKind::open_client};
            open.environment.emplace_back(L"LD_LIBRARY_PATH", L"");
            if (execute_(hwnd_, open) <= 32)
                showNotification(NotificationKind::error, tr(L"Nie można otworzyć klienta"), L"OpenBNet");
            return true;
        }
        openbnet_building_ = true;
        buildSettingsRows();
        runOnWorker([alive = alive_] {
            const auto script = system_info::executablePath().parent_path() / "assets/install-openbnet.sh";
            if (!script.is_absolute() || !file_io::isFile(script)) return false;
            pid_t pid{};
            process_spawn::Options options;
            options.session = true;
            if (process_spawn::spawn({"/bin/bash", script.string()}, options, pid)) return false;
            while (alive->load()) {
                const auto status = process_spawn::waitExit(pid, std::chrono::milliseconds(500));
                if (status) return *status == 0 && !openbnet::locations().program.empty();
            }
            process_spawn::reapLater(pid);
            return false;
        }, [](Launcher& app, std::optional<bool> result) {
            app.openbnet_building_ = false;
            const bool ok = result.value_or(false);
            app.showNotification(ok ? NotificationKind::download : NotificationKind::error, L"OpenBNet",
                ok ? tr(L"Klient OpenBNet jest gotowy.") : tr(L"Instalacja nie powiodła się. Sprawdź launchme/openbnet/build.log w katalogu danych."));
            if (ok) app.refreshPcLibraries();
            if (app.settingsOpen()) app.buildSettingsRows();
        });
    }
#endif
    else if (row.id == Id::pc_refresh) {
        if (row.locked) { navigationBoundary(); return true; } // Gacha's found games: only listed.
        refreshAsked(row.id, row.source, [this] { refreshPcLibraries(); });
    }
    else if (row.id == Id::gacha_folder || row.id == Id::gacha_hoyo || row.id == Id::gacha_kuro ||
             row.id == Id::gacha_pin || row.id == Id::gacha_unpin) {
        const auto id = row.id;
        const auto update = [this, id, key = row.key](const std::filesystem::path& path) {
            if (id == Id::gacha_unpin) std::erase(settings_.gacha_pins, std::filesystem::path(text_encoding::wide(key)));
            else if (id == Id::gacha_pin) {
                auto& pins = settings_.gacha_pins;
                if (!path.is_absolute() || std::find(pins.begin(), pins.end(), path) != pins.end()) return;
                if (pins.size() >= 128) { navigationBoundary(); return; }
                pins.push_back(path);
            } else if (id == Id::gacha_folder) settings_.gacha_folder = path;
            else if (id == Id::gacha_hoyo) settings_.gacha_hoyo = path;
            else settings_.gacha_kuro = path;
            if (!path.empty()) settings_.enabled_pc_sources.insert("gacha");
            settingsChanged(true);
            refreshPcLibraries();
            if (settingsOpen()) buildSettingsRows();
        };
        if (id == Id::gacha_unpin || (id == Id::gacha_folder && !settings_.gacha_folder.empty()) ||
            (id == Id::gacha_hoyo && !settings_.gacha_hoyo.empty()) || (id == Id::gacha_kuro && !settings_.gacha_kuro.empty())) {
            update({});
            return true;
        }
        file_browser::Request request;
        request.mode = id == Id::gacha_folder ? file_browser::Mode::folder : file_browser::Mode::file;
        request.title = id == Id::gacha_pin ? tr(L"Przypnij grę do Gacha") : id == Id::gacha_folder ? tr(L"Folder gier Gacha") :
                        id == Id::gacha_hoyo ? L"HoYoPlay" : L"Kuro Games";
        if (id != Id::gacha_folder) {
            request.extensions = {L".exe"};
            if (id == Id::gacha_pin) request.extensions.push_back(L".lnk");
        }
        openFileBrowser(std::move(request), update);
    }
    else if (row.id == Id::multimc_path) {
        if (!settings_.multimc_path.empty()) { setMultimcPath({}); return true; }
        file_browser::Request request;
        request.mode = file_browser::Mode::file;
        request.title = tr(L"Wskaż Prism Launcher lub MultiMC");
#ifdef _WIN32
        request.extensions = {L".exe"};
        request.filter_label = tr(L"Programy (.exe)");
#endif
        openFileBrowser(std::move(request), [this](const std::filesystem::path& picked) { setMultimcPath(mac_build::launchable(picked)); });
    }
    else if (row.id == Id::pc_client) {
        const auto action = connectPcClient(row.source, pc_clients_);
        if (execute_(hwnd_, action) <= 32) showNotification(NotificationKind::error, tr(L"Nie można otworzyć klienta"), sourceName(row.source));
        else if (!action.target.starts_with(L"https://")) { settings_.enabled_pc_sources.insert(sourceSlug(row.source)); settingsChanged(true); }
    }
    // Store accounts: sync and sign-out, the website imports.
    else if (row.id == Id::gog_refresh) refreshAsked(row.id, row.source, [this] { gogCommand(gog::Command::sync); });
    else if (row.id == Id::gog_logout) gogCommand(gog::Command::logout);
    else if (row.id == Id::gog_galaxy_service) {
        if (row.locked) { navigationBoundary(); return true; }
        gogGalaxyServiceActivate();
    }
    else if (row.id == Id::gog_overlay) {
        if (row.locked) { navigationBoundary(); return true; }
        gogOverlayActivate();
    }
    else if (row.id == Id::epic_refresh) refreshAsked(row.id, row.source, [this] { epicCommand(epic::Command::sync); });
    else if (row.id == Id::epic_logout) epicCommand(epic::Command::logout, row.key);
    else if (row.id == Id::amazon_helper) {
        // Nile on request only: "Pobierz" fetches it, "Usuń" removes the file again (the account stays signed in).
        if (amazon_state_.downloading) return true;
        if (!amazon_state_.helper) amazonCommand(amazon::Command::download);
        else if (!amazon_service_ || !amazon_service_->busy()) {
            std::error_code ec; std::filesystem::remove(amazon::helperPath(userConfigDirectory()), ec);
            amazon_state_.helper = amazon::helperInstalled(userConfigDirectory());
            buildSettingsRows(); audio_.context();
        }
    }
    else if (row.id == Id::amazon_refresh) refreshAsked(row.id, row.source, [this] { amazonCommand(amazon::Command::sync); });
    else if (row.id == Id::xbox_helper) {
        // The helper on request only: "Pobierz" fetches it, "Usuń" removes the file (the account stays signed in).
        if (xbox_state_.downloading) return true;
        if (!xbox_state_.helper) xboxCommand(xbox_account::Command::download);
        else if (!xbox_service_ || !xbox_service_->busy()) {
            std::error_code ec; std::filesystem::remove(xbox_account::helperPath(userConfigDirectory()), ec);
            xbox_state_.helper = xbox_account::helperInstalled(userConfigDirectory());
            buildSettingsRows(); audio_.context();
        }
    }
    else if (row.id == Id::xbox_refresh) refreshAsked(row.id, row.source, [this] { xboxCommand(xbox_account::Command::sync); });
    else if (row.id == Id::xbox_logout) xboxCommand(xbox_account::Command::logout);
    else if (row.id == Id::xbox_offline) {
        if (row.locked) { navigationBoundary(); return true; }
        xboxOfflineAction();
    }
    else if (row.id == Id::xbox_own_install) {
        if (row.locked) { navigationBoundary(); return true; }
        // Read when Instaluj is chosen: the shelves only need their actions recomputed.
        settings_.xbox_own_install = !settings_.xbox_own_install;
        settingsChanged(); buildSettingsRows(); audio_.context();
    }
    else if (row.id == Id::amazon_logout) amazonCommand(amazon::Command::logout);
    else if (row.id == Id::itch_refresh) syncItchLibrary();
    else if (row.id == Id::itch_logout) {
        saveUserSecret(L"itch_api_key.txt", L"");
        std::error_code ec;
        std::filesystem::remove(userConfigDirectory() / L"cache" / L"itch_library.json", ec);
        itch_library_.clear();
        itch_status_.clear();
        buildShelves();
        if (settingsOpen()) buildSettingsRows();
        audio_.context();
    }
    else if (row.id == Id::ea_refresh) startWebImport(GameSource::ea);
    else if (row.id == Id::ea_remove) clearWebImport(GameSource::ea);
    else if (row.id == Id::battlenet_import) {
        if (battlenet_import_.awaiting) cancelWebImport(GameSource::battlenet); else startWebImport(GameSource::battlenet);
    }
    else if (row.id == Id::battlenet_remove) {
#ifdef _WIN32
        if (settings_.openbnet_enabled || (battlenet_import_.snapshot && battlenet_import_.snapshot->account.starts_with("openbnet:"))) {
            openBnetAccount(true); return true;
        }
#endif
        clearWebImport(GameSource::battlenet);
    }
    // Sign-in codes and pasted store pages: an empty field opens, the second Enter submits it.
    else if (row.id == Id::gog_callback || row.id == Id::epic_callback || row.id == Id::ea_callback || row.id == Id::battlenet_callback ||
             row.id == Id::amazon_callback) {
        if (settings_state_.editing) {
            if (row.id == Id::gog_callback) gogCommand(gog::Command::complete);
            else if (row.id == Id::epic_callback) epicCommand(epic::Command::complete);
            else if (row.id == Id::amazon_callback) amazonCommand(amazon::Command::complete);
            else submitWebImport(row.id == Id::ea_callback ? GameSource::ea : GameSource::battlenet);
            return true;
        }
        clearSecretInput();
        settings_secret_selected_ = true;
        settings_state_.editing = true;
        audio_.context();
        InvalidateRect(hwnd_, nullptr, FALSE);
    } else return false;
    return true;
}

// MultiMC / Prism picked by hand: only one of their EXEs is accepted; the scan starts at once and
// the source is switched on (the user asked for its instances).
void Launcher::setMultimcPath(const std::filesystem::path& picked) {
    if (!picked.empty() && !multimc::flavorOf(picked)) {
        showNotification(NotificationKind::error, tr(L"To nie jest Prism Launcher ani MultiMC"), picked.wstring(), 0, {NoticeTarget::Action::temporary});
        return;
    }
    settings_.multimc_path = picked;
    if (!picked.empty()) settings_.enabled_pc_sources.insert(sourceSlug(GameSource::multimc));
    settingsChanged(true);
    refreshPcLibraries();
    if (settingsOpen()) buildSettingsRows();
    audio_.context();
}

void Launcher::cancelPlatformSignIn(GameSource source) {
    if (source == GameSource::gog && signing(gog_state_.state)) gogCommand(gog::Command::cancel);
    else if (source == GameSource::epic && signing(epic_state_.state)) epicCommand(epic::Command::cancel);
    else if (source == GameSource::amazon && signing(amazon_state_.state)) amazonCommand(amazon::Command::cancel);
    else if (source == GameSource::xbox && xboxSigning(xbox_state_.state)) xboxCommand(xbox_account::Command::cancel);
    else if ((source == GameSource::ea || source == GameSource::battlenet) && webImport(source).awaiting) cancelWebImport(source);
}
