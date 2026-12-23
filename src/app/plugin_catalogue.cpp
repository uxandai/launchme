// Ustawienia → Pluginy → Katalog pluginów: what github.com/uxandai/launchme-plugins offers (src/plugins/catalogue.hpp). A row opens
// the plugin's page: who made it, what it uses and its installation, which goes the way of a ZIP chosen by hand.
#include "launcher.hpp"
#include "launcher_internal.hpp"
#include "../i18n/size_text.hpp"
#include "../plugins/package.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>

namespace {
using settings_ui::Control;
using settings_ui::Id;
using settings_ui::Page;
using settings_ui::Row;

bool forThisLanguage(const plugins::catalogue::Entry& entry) {
    if (entry.languages.empty()) return true;
    const auto now = text_encoding::utf8(std::wstring(i18n::localeName()));
    return std::any_of(entry.languages.begin(), entry.languages.end(), [&](const auto& one) { return now == one || now.starts_with(one + "-"); });
}
std::filesystem::path packageFile(const std::string& id) { return userConfigDirectory() / L"plugins" / L"download" / std::filesystem::path(id + ".zip"); }
}

const plugins::catalogue::Entry* Launcher::pluginOffer(const std::string& id) const {
    const auto found = std::find_if(plugin_catalogue_.list.begin(), plugin_catalogue_.list.end(), [&](const auto& entry) { return entry.id == id; });
    return found == plugin_catalogue_.list.end() ? nullptr : &*found;
}

void Launcher::loadPluginCatalogue() {
    auto& catalogue = plugin_catalogue_;
    if (catalogue.loading) return;
    catalogue.failed = false;
    auto get = plugin_catalogue_get_;
#ifndef LAUNCHME_UI_TEST
    if (!get) get = [](const std::wstring& url, size_t limit) { return httpGet(url, L"", limit); };
#endif
    if (!get) { catalogue.failed = true; return; }
    catalogue.loading = true;
    runOnWorker([get] {
        const auto got = get(std::wstring(plugins::catalogue::address), 2 * 1024 * 1024);
        return got.status == 200 ? plugins::catalogue::parse(std::string(got.body.begin(), got.body.end())) : std::nullopt;
    }, [](Launcher& app, std::optional<std::optional<std::vector<plugins::catalogue::Entry>>> result) {
        auto& catalogue = app.plugin_catalogue_;
        catalogue.loading = false;
        catalogue.failed = !result || !*result;
        if (!catalogue.failed) { catalogue.list = std::move(**result); catalogue.read = true; }
        if (app.settingsOpen() && app.settings_state_.category == static_cast<int>(settings_ui::Category::plugins)) app.buildSettingsRows();
        InvalidateRect(app.hwnd_, nullptr, FALSE);
    });
}

bool Launcher::pluginCatalogueRows() {
    auto& catalogue = plugin_catalogue_;
    if (!catalogue.read && !catalogue.loading && !catalogue.failed) loadPluginCatalogue();
    const auto add = [&](Row row) -> Row& { settings_rows_.push_back(std::move(row)); return settings_rows_.back(); };
    const auto newer = [&](const plugins::catalogue::Entry& entry) {
        const auto* here = plugins_.find(entry.id);
        return here && entry.usable() && plugins::catalogue::newer(entry.version, here->manifest.version);
    };
    if (settings_state_.at(Page::plugin_offer)) {
        const auto id = settings_state_.pages.back().key;
        const auto* entry = pluginOffer(id);
        if (!entry) { settings_state_.close(Page::plugin_offer); return pluginCatalogueRows(); }
        const auto* here = plugins_.find(id);
        const auto version = text_encoding::wideLenient(entry->version);
        const bool busy = catalogue.installing == id;
        if (!here || newer(*entry)) {
            Row install{Id::plugin_offer_install, Control::action, here ? tr(L"Aktualizacja") : tr(L"Zainstaluj plugin"), entry->description.localized()};
            install.key = id; install.lines = 3;
            install.locked = !entry->usable();
            install.value = busy ? tr(L"Pobieranie…") : !entry->usable() ? (entry->url.empty() ? tr(L"Brak na ten system") : tr(L"Wymaga nowszego Launchme")) :
                            here ? tr(L"Zaktualizuj") : tr(L"Zainstaluj");
            add(std::move(install));
        }
        if (here) {
            Row settings{Id::plugin_offer, Control::page, tr(L"Ustawienia pluginu"), here->enabled ? std::wstring{} : std::wstring(tr(L"Plugin jest wyłączony."))};
            settings.page = Page::plugin; settings.key = id;
            add(std::move(settings));
        }
        std::wstring line = version;
        if (entry->size) line += L" · " + size_text::of(entry->size);
        if (!entry->license.empty()) line += L" · " + text_encoding::wideLenient(entry->license);
        Row about{Id::plugin_link, Control::action, entry->author.empty() ? std::wstring(tr(L"Strona pluginu")) : tr(L"Autor: ") + entry->author, std::move(line), entry->homepage.empty() ? L"" : tr(L"Otwórz")};
        about.key = entry->homepage; about.locked = entry->homepage.empty();
        about.section = tr(L"O pluginie");
        add(std::move(about));
        bool first = true;
        for (const auto& credit : entry->credits) {
            Row link{Id::plugin_link, Control::action, credit.name, text_encoding::wideLenient(credit.url), tr(L"Otwórz")};
            link.key = credit.url;
            if (std::exchange(first, false)) link.section = tr(L"Korzysta z");
            add(std::move(link));
        }
        return true;
    }
    if (settings_state_.at(Page::plugin_catalogue)) {
        const auto list = [&](bool mine, const wchar_t* heading) {
            bool first = true;
            for (const auto& entry : catalogue.list) {
                if (forThisLanguage(entry) != mine) continue;
                Row row{Id::plugin_offer, Control::page, entry.name.localized(), entry.description.localized()};
                row.page = Page::plugin_offer; row.key = entry.id;
                row.value = catalogue.installing == entry.id ? tr(L"Pobieranie…") : newer(entry) ? tr(L"Aktualizacja") : plugins_.find(entry.id) ? tr(L"Zainstalowany") :
                            entry.url.empty() ? tr(L"Brak na ten system") : !entry.usable() ? tr(L"Wymaga nowszego Launchme") : L"";
                if (std::exchange(first, false) && heading) row.section = heading;
                add(std::move(row));
            }
        };
        list(true, nullptr);
        list(false, tr(L"Dla innych języków"));
        if (catalogue.loading) { Row wait{Id::plugin_catalogue_retry, Control::action, tr(L"Wczytywanie listy…"), L"github.com/uxandai/launchme-plugins", {}}; wait.locked = true; add(std::move(wait)); }
        else if (catalogue.failed) add({Id::plugin_catalogue_retry, Control::action, tr(L"Lista jest niedostępna"), tr(L"Nie udało się jej pobrać z GitHuba. Sprawdź połączenie."), tr(L"Ponów")});
        else if (catalogue.list.empty()) { Row none{Id::plugin_catalogue_retry, Control::action, tr(L"Katalog jest jeszcze pusty"), {}, tr(L"Odśwież")}; add(std::move(none)); }
        return true;
    }
    const auto updates = std::count_if(catalogue.list.begin(), catalogue.list.end(), newer);
    Row open{Id::page, Control::page, tr(L"Katalog pluginów"), tr(L"Pluginy do pobrania, z podanym autorem i źródłem."), updates ? tr(L"Aktualizacje: ") + std::to_wstring(updates) : std::wstring{}};
    open.page = Page::plugin_catalogue; open.key = std::to_string(static_cast<int>(Page::plugin_catalogue));
    add(std::move(open));
    return false;
}

bool Launcher::pluginCatalogueActivate(const Row& row) {
    if (row.id == Id::plugin_catalogue_retry) { if (!row.locked) { loadPluginCatalogue(); buildSettingsRows(); } return true; }
    if (row.id == Id::plugin_offer_install) { installPluginOffer(row.key); return true; }
    if (row.id == Id::plugin_link) {
        const auto url = text_encoding::wideLenient(row.key);
        if (url.starts_with(L"https://") && execute_(hwnd_, GameAction{url, {}, {}, ActionKind::open_client}) <= 32)
            showNotification(NotificationKind::error, tr(L"Nie można otworzyć strony"), url);
        return true;
    }
    if (row.id == Id::plugin_open_page) {
        if (const auto* plugin = plugins_.find(row.key))
            for (const auto& c : plugin->manifest.contributions) if (c.id == row.plugin_setting && c.kind == "page") { pluginAction({row.key, c}, {}); break; }
        return true;
    }
    return false;
}

void Launcher::installPluginOffer(const std::string& id) {
    const auto* entry = pluginOffer(id);
    if (!entry || !entry->usable() || plugins_busy_ || !plugin_catalogue_.installing.empty()) return;
    auto fetch = plugin_catalogue_fetch_;
#ifndef LAUNCHME_UI_TEST
    if (!fetch) fetch = [](const std::wstring& url, const std::filesystem::path& file, uint64_t size) {
        return httpDownloadFile(url, L"", file, static_cast<size_t>(size), 10 * 60 * 1000, false).status == 200;
    };
#endif
    if (!fetch) return;
    plugin_catalogue_.installing = id;
    runOnWorker([entry = *entry, fetch, file = packageFile(id)] {
        using plugins::catalogue::Error;
        auto error = plugins::catalogue::download(entry, file, fetch);
        if (error == Error::none) try { if (plugins::inspectPackage(file).id != entry.id) error = Error::changed; } catch (const std::exception&) { error = Error::changed; }
        return error;
    }, [id](Launcher& app, std::optional<plugins::catalogue::Error> error) {
        using plugins::catalogue::Error;
        if (error == Error::none && !app.plugins_busy_) {
            plugins::Job job; job.kind = plugins::Job::Kind::install; job.file = packageFile(id);
            app.plugin_catalogue_.switch_on = app.plugins_.find(id) ? std::string{} : id; // An update leaves the switch as it is.
            app.submitPlugin(std::move(job));
        } else {
            app.plugin_catalogue_.installing.clear();
            const auto* entry = app.pluginOffer(id);
            app.showNotification(NotificationKind::error, entry ? entry->name.localized() : std::wstring(tr(L"Katalog pluginów")),
                                 error == Error::disk ? tr(L"Nie udało się zapisać pliku na dysku.") : error == Error::changed ? tr(L"Pobrany plik nie zgadza się z katalogiem. Odśwież listę i spróbuj ponownie.") :
                                 error == Error::none ? tr(L"Wtyczki są zajęte") : tr(L"Nie udało się pobrać pluginu. Sprawdź połączenie."), 0, {NoticeTarget::Action::temporary});
        }
        if (app.settingsOpen()) app.buildSettingsRows();
        InvalidateRect(app.hwnd_, nullptr, FALSE);
    });
    buildSettingsRows();
}

void Launcher::pluginOfferInstalled(const plugins::Result& message) {
    const auto id = std::exchange(plugin_catalogue_.installing, {});
    if (id.empty()) return; // A ZIP chosen by hand.
    std::error_code ignored;
    std::filesystem::remove(packageFile(id), ignored);
    if (!message.error.empty()) plugin_catalogue_.switch_on.clear();
}
