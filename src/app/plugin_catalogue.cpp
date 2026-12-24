// The plugin shop, the Stores' last built-in tab: what github.com/uxandai/launchme-plugins offers (src/plugins/catalogue.hpp), what is
// installed and what came with Launchme. A tile opens the plugin's page (Recompy's screen: recomps.cpp, src/ui/recomps_view.hpp): who
// made it, what it uses and its installation, which goes the way of a ZIP chosen by hand. Ustawienia → Pluginy opens the same shop.
#include "launcher.hpp"
#include "launcher_internal.hpp"
#include "../i18n/size_text.hpp"
#include "../plugins/package.hpp"
#include "../library/search.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>

namespace {
using settings_ui::Control;
using settings_ui::Id;
using settings_ui::Page;
using settings_ui::Row;
using recomps_ui::Act;

constexpr const char* offer_prefix = "plugin:"; // recomps_ui::State::id of a plugin's page.
constexpr const wchar_t* own_plugin_page = L"https://github.com/uxandai/launchme/blob/main/docs/plugins/README.md";
constexpr uint64_t catalogue_age = 60ull * 60 * 1000;

std::filesystem::path packageFile(const std::string& id) { return userConfigDirectory() / L"plugins" / L"download" / std::filesystem::path(id + ".zip"); }
std::wstring languageName(const std::string& code) {
    static constexpr std::pair<std::string_view, const wchar_t*> names[]{{"pl", L"Polski"}, {"en", L"English"}, {"de", L"Deutsch"}, {"es", L"Español"}, {"fr", L"Français"}, {"pt", L"Português"},
        {"it", L"Italiano"}, {"cs", L"Čeština"}, {"uk", L"Українська"}, {"ru", L"Русский"}, {"ja", L"日本語"}, {"zh", L"中文"}, {"ko", L"한국어"}, {"tr", L"Türkçe"}};
    for (const auto& [id, name] : names) if (code.starts_with(id)) return name;
    return text_encoding::wideLenient(code);
}
bool forThisLanguage(const std::vector<std::string>& languages) {
    if (languages.empty()) return true;
    const auto now = text_encoding::utf8(std::wstring(i18n::localeName()));
    return std::any_of(languages.begin(), languages.end(), [&](const auto& one) { return now == one || now.starts_with(one + "-"); });
}
template <typename Items, typename Text> std::wstring listed(const Items& items, Text text) {
    std::wstring out;
    for (const auto& item : items) out += (out.empty() ? L"" : L", ") + text(item);
    return out;
}
// Without a thumbnail: a quiet colour of its own, the same every time.
uint32_t toneOf(const std::string& id) {
    static constexpr uint32_t tones[]{0x35507A, 0x4A3F86, 0x2C6B62, 0x7A4330, 0x6B2F52, 0x3E5C2F, 0x2F5F86, 0x5E4A2A};
    uint32_t sum = 2166136261u;
    for (const unsigned char c : id) sum = (sum ^ c) * 16777619u;
    return tones[sum % std::size(tones)];
}
}

const plugins::catalogue::Entry* Launcher::pluginOffer(const std::string& id) const {
    const auto found = std::find_if(plugin_catalogue_.list.begin(), plugin_catalogue_.list.end(), [&](const auto& entry) { return entry.id == id; });
    return found == plugin_catalogue_.list.end() ? nullptr : &*found;
}

// One plugin from the three places that know of it; nothing when none does.
std::optional<Launcher::PluginInfo> Launcher::pluginInfo(const std::string& id) const {
    PluginInfo out; out.id = id;
    out.offer = pluginOffer(id); out.here = plugins_.find(id);
    const auto* shipped = plugins_.shippedAs(id);
    if (!out.offer && !out.here && !shipped) return {};
    const auto* manifest = out.here ? &out.here->manifest : shipped ? &shipped->manifest : nullptr;
    out.shipped = shipped && !out.here;
    if (manifest) {
        out.name = manifest->name.localized(); out.about = manifest->description.localized();
        out.version = manifest->version; out.network = manifest->network;
    }
    if (shipped) { out.author = L"uxandai"; out.homepage = "https://github.com/uxandai/launchme/tree/main/plugins"; } // Launchme's own.
    if (const auto* offer = out.offer) {
        out.name = offer->name.localized(); out.about = offer->description.localized();
        if (!offer->author.empty()) out.author = offer->author;
        if (!out.here) out.version = offer->version;
        if (out.network.empty()) out.network = offer->network;
        if (!offer->homepage.empty()) out.homepage = offer->homepage;
        out.license = offer->license; out.languages = offer->languages; out.credits = offer->credits; out.size = offer->size; out.image = offer->image;
        out.newer = out.here && offer->usable() && plugins::catalogue::newer(offer->version, out.here->manifest.version);
    }
    if (const auto& file = out.here ? out.here->thumbnail : shipped ? shipped->thumbnail : std::filesystem::path{}; !file.empty()) out.image = "file:" + text_encoding::utf8Lenient(file.wstring());
    out.busy = plugin_catalogue_.installing == id;
    return out;
}

std::vector<Launcher::PluginInfo> Launcher::pluginInfos() const {
    std::vector<PluginInfo> out;
    const auto add = [&](const std::string& id) {
        if (std::none_of(out.begin(), out.end(), [&](const auto& one) { return one.id == id; })) if (auto info = pluginInfo(id)) out.push_back(std::move(*info));
    };
    for (const auto& plugin : plugins_.plugins) add(plugin.manifest.id);
    for (const auto& offer : plugin_catalogue_.list) add(offer.id);
    for (const auto& one : plugins_.shipped) add(one.manifest.id);
    return out;
}

int Launcher::pluginUpdates() const {
    int count = 0;
    for (const auto& plugin : plugins_.plugins) if (const auto info = pluginInfo(plugin.manifest.id); info && info->newer) ++count;
    return count;
}

// Whatever shows plugins now shows them as they are.
void Launcher::pluginsChanged() {
    if (settingsOpen() && settings_state_.category == static_cast<int>(settings_ui::Category::plugins)) buildSettingsRows();
    if (recomps_.ui.open && recomps_.ui.id.starts_with(offer_prefix)) composeRecomp();
    if (storeHubPage() && plugin_page_.plugin == store_hub::plugins_id) showPluginShop(true);
    InvalidateRect(hwnd_, nullptr, FALSE);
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
        if (!catalogue.failed) { catalogue.list = std::move(**result); catalogue.read = true; catalogue.read_at = GetTickCount64(); }
        app.pluginsChanged();
    });
}

// ---- The shop -----------------------------------------------------------------------------------

plugin_ui::Page Launcher::pluginShopPage() const {
    using View = PluginCatalogue::View;
    const auto& catalogue = plugin_catalogue_;
    plugin_ui::Page page;
    page.plugin = store_hub::plugins_id;
    page.title = tr(L"Pluginy");
    page.tiled = true;
    page.wide = true;
    page.about_lines = desktop_mode_ ? 4 : 3; // 160 characters at most.
    page.refresh_command = "refresh";
    page.loading = catalogue.loading || !catalogue.installing.empty();
    page.query = catalogue.query;
    if (catalogue.loading && !catalogue.read) page.status = tr(L"Wczytywanie listy…");
    else if (catalogue.failed) page.status = tr(L"Nie udało się pobrać katalogu z GitHuba. Sprawdź połączenie; F5 ponawia.");

    plugin_ui::Row search;
    search.input = true; search.command = "search"; search.extent = 0.001f;
    search.title = tr(L"Szukaj pluginu…");
    page.rows.push_back(std::move(search));

    const auto all = pluginInfos();
    const auto installed = std::count_if(all.begin(), all.end(), [](const auto& one) { return one.here != nullptr; });
    const auto updates = std::count_if(all.begin(), all.end(), [](const auto& one) { return one.newer; });
    const auto chip = [&](std::wstring title, const char* command, View view) {
        plugin_ui::Row row;
        row.chip = true; row.title = std::move(title); row.command = command; row.selected = catalogue.view == view;
        page.rows.push_back(std::move(row));
    };
    chip(tr(L"Wszystkie"), "view-all", View::all);
    if (installed || catalogue.view == View::installed) chip(std::wstring(tr(L"Zainstalowane")) + L"  " + std::to_wstring(installed), "view-installed", View::installed);
    if (updates || catalogue.view == View::updates) chip(std::wstring(tr(L"Aktualizacje")) + L"  " + std::to_wstring(updates), "view-updates", View::updates);

    const auto wanted = foldGameTitle(catalogue.query);
    const auto fits = [&](const PluginInfo& one) {
        if (catalogue.view == View::installed && !one.here) return false;
        if (catalogue.view == View::updates && !one.newer) return false;
        if (wanted.empty()) return true;
        const auto words = foldGameTitle(one.name + L" " + one.about + L" " + one.author + L" " + listed(one.credits, [](const auto& credit) { return credit.name; }));
        for (size_t at = 0; at < wanted.size();) { // Every word somewhere.
            const auto end = std::min(wanted.find(L' ', at), wanted.size());
            if (words.find(wanted.substr(at, end - at)) == words.npos) return false;
            at = end + 1;
        }
        return true;
    };
    const auto tile = [&](const PluginInfo& one) {
        plugin_ui::Row row;
        row.tile = true; row.id = one.id; row.title = one.name; row.subtitle = one.about; row.command = "plugin";
        row.image = one.image; row.tone = toneOf(one.id); row.corner = one.author;
        if (one.busy) { row.busy = true; row.progress = -2; row.badge = tr(L"Pobieranie…"); }
        else if (one.newer) { row.badge = tr(L"Aktualizacja"); row.badge_strong = true; }
        else if (one.here) row.badge = !one.here->error.empty() ? tr(L"Nie działa") : one.here->enabled ? tr(L"Zainstalowany") : tr(L"Wyłączony");
        else if (one.offer && !one.offer->usable() && !one.shipped) row.badge = one.offer->url.empty() ? tr(L"Brak na ten system") : tr(L"Wymaga nowszego Launchme");
        page.rows.push_back(std::move(row));
    };
    const auto section = [&](const wchar_t* title, auto belongs) {
        bool first = true;
        for (const auto& one : all) {
            if (!fits(one) || !belongs(one)) continue;
            if (std::exchange(first, false)) page.rows.push_back({title, {}, {}, {}, true});
            tile(one);
        }
    };
    const auto mine = [](const PluginInfo& one) { return forThisLanguage(one.languages); };
    if (!wanted.empty()) section(tr(L"Wyniki"), [](const auto&) { return true; });
    else {
        section(tr(L"Aktualizacje"), [](const auto& one) { return one.newer; });
        const auto elsewhere = [](const PluginInfo& one) { return !one.here && !one.shipped && one.offer && one.offer->url.empty(); }; // Only for other systems.
        section(tr(L"Do pobrania"), [&](const auto& one) { return !one.here && mine(one) && !elsewhere(one); });
        section(tr(L"Zainstalowane"), [](const auto& one) { return one.here && !one.newer; });
        section(tr(L"Dla innych języków"), [&](const auto& one) { return !one.here && !mine(one) && !elsewhere(one); });
        section(tr(L"Dla innych systemów"), elsewhere);
    }
    if (std::none_of(page.rows.begin(), page.rows.end(), [](const auto& row) { return row.tile; })) {
        plugin_ui::Row none{wanted.empty() ? tr(L"Nic tu jeszcze nie ma.") : tr(L"Nic nie pasuje. Wpisz inną nazwę."), {}, {}, {}};
        none.enabled = false;
        page.rows.push_back(std::move(none));
    }
    if (wanted.empty() && catalogue.view == View::all) {
        page.rows.push_back({tr(L"Własne pluginy"), {}, {}, {}, true});
        const auto line = [&](const wchar_t* title, const wchar_t* about, const char* command) {
            plugin_ui::Row row{title, about, {}, {}};
            row.command = command;
            page.rows.push_back(std::move(row));
        };
        line(plugins_busy_ ? tr(L"Przetwarzanie…") : tr(L"Zainstaluj plugin z ZIP"), tr(L"Plik od autora, którego znasz. Launchme sprawdza jego budowę, ale nie to, co robi."), "zip");
        line(tr(L"Zrób własny plugin"), tr(L"Opis API i przykład na GitHubie. Gotowy plugin możesz zgłosić do katalogu."), "docs");
    }
    page.focus = page.firstTile();
    return page;
}

void Launcher::showPluginShop(bool refreshed) {
    if (!profileMay(profiles::Action::stores) || !profileMay(profiles::Action::plugins)) return;
    auto& catalogue = plugin_catalogue_;
    if (!refreshed && !catalogue.loading && (!catalogue.read || GetTickCount64() - catalogue.read_at > catalogue_age)) loadPluginCatalogue();
    // A plugin just installed changes its section: the focus goes with it.
    const bool shown = refreshed && storeHubPage() && plugin_page_.plugin == store_hub::plugins_id && plugin_page_.focus >= 0 && plugin_page_.focus < static_cast<int>(plugin_page_.rows.size());
    const bool listed = shown && plugin_page_.status.empty(); // The first list to arrive (until then a line says so) starts at its first tile.
    const auto held = listed && plugin_page_.rows[static_cast<size_t>(plugin_page_.focus)].tile ? plugin_page_.rows[static_cast<size_t>(plugin_page_.focus)].id : std::string{};
    catalogue.page.clear();
    showPluginPage(store_hub::plugins_id, pluginShopPage(), false, refreshed);
    if (shown && !listed && catalogue.read) { plugin_page_.focus = plugin_page_.firstTile(); selected_ = static_cast<size_t>(std::max(0, plugin_page_.focus)); }
    if (held.empty()) return;
    const auto row = std::find_if(plugin_page_.rows.begin(), plugin_page_.rows.end(), [&](const auto& one) { return one.tile && one.id == held; });
    plugin_page_.focus = row != plugin_page_.rows.end() ? static_cast<int>(row - plugin_page_.rows.begin()) : plugin_page_.firstTile();
    selected_ = static_cast<size_t>(std::max(0, plugin_page_.focus));
}

// From Ustawienia → Pluginy, a plugin's settings or its page: the shop opens also when the Stores' built-in tabs are off.
void Launcher::openPluginShop(bool from_settings) {
    if (!profileMay(profiles::Action::stores)) return;
    auto& catalogue = plugin_catalogue_;
    if (from_settings) { catalogue.view = PluginCatalogue::View::all; catalogue.query.clear(); saveSettings(); }
    store_tab_ = storeHubTabs() ? store_hub::plugins_tab : 0;
    stores_opening_ = true;
    showPluginShop(false);
    stores_open_ = true;
    if (from_settings) catalogue.from_settings = true;
}

void Launcher::pluginShopCommand(const std::string& command, const std::wstring* query) {
    using View = PluginCatalogue::View;
    auto& catalogue = plugin_catalogue_;
    if (command == "refresh") { storeHubReload(); return; }
    if (command == "search") catalogue.query = query ? *query : plugin_page_.query;
    else if (command == "view-all") catalogue.view = View::all;
    else if (command == "view-installed") catalogue.view = View::installed;
    else if (command == "view-updates") catalogue.view = View::updates;
    else return;
    catalogue.query_at = 0;
    plugin_page_.scroll = 0; desktop_sheet_scroll_ = desktop_sheet_scroll_target_ = 0;
    showPluginShop(true);
}

void Launcher::pluginShopAccept(const plugin_ui::Row& row) {
    if (row.input) {
        closeKeyboard();
        const auto query = plugin_page_.query;
        pluginShopCommand("search", &query);
        plugin_page_.focus = plugin_page_.firstTile();
        selected_ = static_cast<size_t>(std::max(0, plugin_page_.focus));
    } else if (row.command == "zip") {
        if (plugins_busy_) navigationBoundary(); else { audio_.navigate(); installPluginZip(); }
    } else if (row.command == "docs") openGlanceBrowser(own_plugin_page);
    else if (row.tile) openPluginOffer(row.id);
    else { pluginShopCommand(row.command, nullptr); audio_.navigate(); }
}

// Back: out of a search, out of a narrowed list, then to the settings that opened the shop.
bool Launcher::pluginShopBack() {
    using View = PluginCatalogue::View;
    auto& catalogue = plugin_catalogue_;
    if (!catalogue.query.empty() || !plugin_page_.query.empty() || catalogue.view != View::all) {
        closeKeyboard();
        if (!catalogue.query.empty() || !plugin_page_.query.empty()) { plugin_page_.query.clear(); plugin_page_.search_open = false; catalogue.query.clear(); }
        else catalogue.view = View::all;
        const std::wstring none = catalogue.query;
        plugin_page_.focus = plugin_page_.firstTile();
        pluginShopCommand("search", &none);
        plugin_page_.search_open = false;
        audio_.navigate();
        return true;
    }
    if (!std::exchange(catalogue.from_settings, false)) return false;
    openSettings();
    settings_state_.selectCategory(static_cast<int>(settings_ui::Category::plugins));
    settings_state_.options = true;
    buildSettingsRows();
    return true;
}

// ---- A plugin's page ----------------------------------------------------------------------------

bool Launcher::pluginOfferOpen() const { return recomps_.ui.open && recomps_.ui.id.starts_with(offer_prefix); }

void Launcher::openPluginOffer(const std::string& id) { if (pluginInfo(id)) openRecomp(offer_prefix + id); }

// Its name and picture, for the code Recompy's screen shares.
std::optional<recomp::App> Launcher::pluginOfferApp(const std::string& page) const {
    if (!page.starts_with(offer_prefix)) return {};
    const auto info = pluginInfo(page.substr(std::string_view(offer_prefix).size()));
    if (!info) return {};
    recomp::App app;
    app.id = page; app.name = info->name; app.version = info->version; app.cover = info->image;
    return app;
}

void Launcher::composePluginOffer() {
    using recomps_ui::Mark;
    auto& r = recomps_;
    auto& ui = r.ui;
    const auto found = pluginInfo(ui.id.substr(std::string_view(offer_prefix).size()));
    if (!found) return;
    const auto& info = *found;
    const auto button = [&](Act act, std::wstring label, bool primary = false, bool danger = false, bool enabled = true) { ui.buttons.push_back({act, std::move(label), primary, danger, enabled}); };
    const bool failed = info.here && !info.here->error.empty();
    ui.wide = true;
    ui.title = info.name; ui.eyebrow = tr(L"Plugin"); ui.tone = toneOf(info.id);
    ui.subtitle = info.author.empty() ? std::wstring{} : std::wstring(tr(L"Autor: ")) + info.author;
    ui.description = info.about;
    if (info.here) ui.badges.push_back(failed ? tr(L"Nie działa") : info.here->enabled ? tr(L"Zainstalowany") : tr(L"Wyłączony"));
    if (info.newer) ui.badges.push_back(tr(L"Aktualizacja"));
    if (!info.here && info.shipped) ui.badges.push_back(tr(L"Z Launchme"));
    for (const auto& language : info.languages) if (ui.badges.size() < 5) ui.badges.push_back(languageName(language));

    const auto fact = [&](const wchar_t* name, std::wstring value) { if (!value.empty()) ui.facts.emplace_back(name, std::move(value)); };
    fact(tr(L"Wersja"), text_encoding::wideLenient(info.version) + (info.newer ? L" → " + text_encoding::wideLenient(info.offer->version) : std::wstring{}));
    fact(tr(L"Rozmiar pobierania"), info.size ? size_text::of(info.size) : std::wstring{});
    fact(tr(L"Systemy"), info.offer ? listed(info.offer->systems, [](const auto& name) { return name; }) : std::wstring{});
    fact(tr(L"Licencja"), text_encoding::wideLenient(info.license));
    fact(tr(L"Łączy się z"), info.network.empty() ? std::wstring{} : listed(info.network, [](const auto& site) { return text_encoding::wideLenient(site); }));

    const bool can = info.offer && info.offer->usable(), idle = !plugins_busy_ && plugin_catalogue_.installing.empty();
    if (r.confirm && info.here) {
        ui.status = tr(L"Odinstalować ten plugin? Jego ustawienia zostaną usunięte.");
        button(Act::back, tr(L"Anuluj")); button(Act::uninstall_yes, tr(L"Odinstaluj"), false, true, idle);
    } else if (info.busy) {
        ui.status = plugins_busy_ ? tr(L"Instalowanie…") : tr(L"Pobieranie…"); ui.progress = -2;
    } else {
        if (!info.here) {
            const bool offered = can || info.shipped;
            button(Act::install, tr(L"Zainstaluj"), true, false, offered && idle);
            if (!offered) { ui.status = info.offer && info.offer->url.empty() ? tr(L"Ten plugin nie ma wersji dla Twojego systemu.") : tr(L"Ten plugin potrzebuje nowszego Launchme."); ui.notice = true; }
        } else {
            if (info.newer) button(Act::update, tr(L"Zaktualizuj"), true, false, idle);
            if (info.here->enabled && !failed) for (const auto& c : info.here->manifest.contributions) if (c.kind == "page") { button(Act::play, tr(L"Otwórz"), !info.newer, false, idle); break; }
            if (!info.here->manifest.settings.empty()) button(Act::settings, tr(L"Ustawienia"));
            button(Act::option, info.here->enabled ? tr(L"Wyłącz") : tr(L"Włącz"), !info.here->enabled && !info.newer, false, idle);
            if (failed) { ui.status = text_encoding::wideLenient(info.here->error); ui.failed = true; }
        }
        if (!info.homepage.empty()) button(Act::page, tr(L"Strona pluginu"));
        if (info.here) button(Act::uninstall, tr(L"Odinstaluj"), false, true, idle);
    }
    if (!info.credits.empty()) {
        recomps_ui::Row title; title.heading = true; title.title = tr(L"Korzysta z"); ui.rows.push_back(std::move(title));
        for (size_t i = 0; i < info.credits.size(); ++i)
            ui.rows.push_back({Act::issue, static_cast<int>(i), info.credits[i].name, text_encoding::wideLenient(info.credits[i].url), {}, Mark::none, false});
    }
}

void Launcher::pluginOfferAct(Act act, int index) {
    auto& r = recomps_;
    const auto id = r.ui.id.substr(std::string_view(offer_prefix).size());
    const auto info = pluginInfo(id);
    if (!info) return;
    const auto manage = [&](plugins::Job::Kind kind, json::Value value = {}) {
        if (plugins_busy_) return;
        plugins::Job job; job.kind = kind; job.plugin = id; job.value = std::move(value);
        submitPlugin(std::move(job));
        pluginsChanged();
    };
    switch (act) {
    case Act::install: case Act::update: installPluginOffer(id); return;
    case Act::play: {
        if (!info->here || plugins_busy_ || plugin_command_pending_) return;
        const auto& items = info->here->manifest.contributions;
        const auto page = std::find_if(items.begin(), items.end(), [](const auto& c) { return c.kind == "page"; });
        if (page == items.end()) return;
        closeRecomp();
        plugin_catalogue_.page = id; // Back from it returns to the shop.
        pluginAction({id, *page}, {});
        return;
    }
    case Act::settings: closeRecomp(); openPluginSettings(id); plugin_catalogue_.settings_return = true; return;
    case Act::option: if (info->here) manage(plugins::Job::Kind::enable, plugins::wire::boolean(!info->here->enabled)); return;
    case Act::page: openGlanceBrowser(text_encoding::wideLenient(info->homepage)); return;
    case Act::issue: if (index >= 0 && index < static_cast<int>(info->credits.size())) openGlanceBrowser(text_encoding::wideLenient(info->credits[static_cast<size_t>(index)].url)); return;
    case Act::uninstall: r.confirm = true; r.ui.focus = 0; r.ui.buttons.clear(); composeRecomp(); return;
    case Act::uninstall_yes: r.confirm = false; r.ui.focus = 0; r.ui.buttons.clear(); manage(plugins::Job::Kind::remove); return;
    case Act::back: recompBack(); return;
    default: return;
    }
}

// ---- Installing ---------------------------------------------------------------------------------

void Launcher::installPluginZip() {
    if (plugins_busy_) return;
    plugins::Job job; job.kind = plugins::Job::Kind::install;
    if (!pick_plugin_) {
        file_browser::Request request;
        request.title = tr(L"Zainstaluj plugin z ZIP");
        request.extensions = {L".zip"};
        request.native = [this] { return pickPluginPackage(hwnd_); };
        openFileBrowser(std::move(request), [this, job](const std::filesystem::path& picked) mutable {
            if (plugins_busy_ || picked.empty()) return;
            job.file = picked;
            submitPlugin(std::move(job)); pluginsChanged();
        });
        return;
    }
    job.file = pick_plugin_(hwnd_); if (job.file.empty()) return; // Tests: an injected picker.
    submitPlugin(std::move(job)); pluginsChanged();
}

void Launcher::installPluginOffer(const std::string& id) {
    const auto* entry = pluginOffer(id);
    if (plugins_busy_ || !plugin_catalogue_.installing.empty()) return;
    if (!entry || !entry->usable()) { // One that came with Launchme and was uninstalled.
        const auto* shipped = plugins_.shippedAs(id);
        if (!shipped || plugins_.find(id)) return;
        plugins::Job job; job.kind = plugins::Job::Kind::install; job.file = shipped->zip;
        plugin_catalogue_.installing = plugin_catalogue_.switch_on = id;
        submitPlugin(std::move(job)); pluginsChanged();
        return;
    }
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
            app.showNotification(NotificationKind::error, entry ? entry->name.localized() : std::wstring(tr(L"Pluginy")),
                                 error == Error::disk ? tr(L"Nie udało się zapisać pliku na dysku.") : error == Error::changed ? tr(L"Pobrany plik nie zgadza się z katalogiem. Odśwież listę i spróbuj ponownie.") :
                                 error == Error::none ? tr(L"Pluginy są zajęte") : tr(L"Nie udało się pobrać pluginu. Sprawdź połączenie."), 0, {NoticeTarget::Action::temporary});
        }
        app.pluginsChanged();
    });
    pluginsChanged();
}

void Launcher::pluginOfferInstalled(const plugins::Result& message) {
    const auto* shipped = plugins_.shippedAs(plugin_catalogue_.installing);
    if (plugin_catalogue_.installing.empty() || (message.job.file != packageFile(plugin_catalogue_.installing) && !(shipped && message.job.file == shipped->zip)))
        return; // A ZIP chosen by hand, perhaps while one from the shop is still on its way.
    const auto id = std::exchange(plugin_catalogue_.installing, {});
    std::error_code ignored;
    std::filesystem::remove(packageFile(id), ignored);
    if (!message.error.empty()) plugin_catalogue_.switch_on.clear();
}

// ---- Ustawienia → Pluginy -----------------------------------------------------------------------

// "Katalog pluginów" leads to the shop; below it the plugins at work, then those switched off: a switch, the options and "Odinstaluj" on every row.
void Launcher::pluginListRows() {
    auto& catalogue = plugin_catalogue_;
    if (!catalogue.read && !catalogue.loading && !catalogue.failed) loadPluginCatalogue(); // For the number of updates.
    const auto updates = pluginUpdates();
    const auto offered = std::count_if(catalogue.list.begin(), catalogue.list.end(), [&](const auto& entry) { return !plugins_.find(entry.id) && forThisLanguage(entry.languages); });
    Row shop{Id::plugin_shop, Control::action, tr(L"Katalog pluginów"), tr(L"Dodatki do Launchme: opisy, autorzy i instalacja jednym przyciskiem."), tr(L"Otwórz")};
    shop.icon = 0xEA86;
    if (updates) shop.badge = std::wstring(tr(L"Aktualizacje: ")) + std::to_wstring(updates);
    else if (offered) shop.badge = std::wstring(tr(L"Do pobrania: ")) + std::to_wstring(offered);
    settings_rows_.push_back(std::move(shop));
    for (const bool active : {true, false}) {
        const auto first = settings_rows_.size();
        for (const auto& p : plugins_.plugins) {
            if (p.enabled != active) continue;
            const auto info = pluginInfo(p.manifest.id);
            Row row{Id::plugin_enabled, Control::platform, p.manifest.name.localized(), p.error.empty() ? (info ? info->about : p.manifest.description.localized()) : text_encoding::wideLenient(p.error), {}, p.enabled};
            row.key = p.manifest.id;
            row.badge = catalogue.confirm_remove == p.manifest.id ? std::wstring(tr(L"Potwierdź?")) : std::wstring(L"\uE74D");
            row.badge_danger = true; row.reset = "plugin-remove:" + p.manifest.id;
            settings_rows_.push_back(std::move(row));
            if (!p.enabled || !p.error.empty()) continue;
            for (const auto& c : p.manifest.contributions) { // Its own screen opens from here.
                if (c.kind != "page") continue;
                Row open{Id::plugin_open_page, Control::action, c.title.localized(), c.text.localized().empty() ? p.manifest.name.localized() : c.text.localized(), tr(L"Otwórz")};
                open.key = p.manifest.id; open.plugin_setting = c.id;
                settings_rows_.push_back(std::move(open));
            }
        }
        if (settings_rows_.size() > first) settings_rows_[first].section = active ? tr(L"Aktywne pluginy") : tr(L"Wyłączone");
    }
    if (!plugins_.contributions("badges").empty())
        settings_rows_.push_back({Id::plugin_notices, Control::toggle, tr(L"Powiadomienia o dodatkach do gier"), tr(L"Gdy plugin ma coś nowego do gry z Twojej biblioteki, np. tłumaczenie."), {}, settings_.plugin_notices});
    Row zip{Id::plugin_install, Control::action, tr(L"Zainstaluj plugin z ZIP"), tr(L"Plik od autora, którego znasz. Launchme sprawdza jego budowę, ale nie to, co robi."), plugins_busy_ ? tr(L"Przetwarzanie…") : tr(L"Zainstaluj")};
    zip.section = tr(L"Własne pluginy");
    settings_rows_.push_back(std::move(zip));
}

// "Odinstaluj" on a row: the second press does it.
bool Launcher::pluginRemoveRow(const std::string& id) {
    if (plugins_busy_ || !plugins_.find(id)) return true;
    auto& catalogue = plugin_catalogue_;
    if (catalogue.confirm_remove != id) {
        catalogue.confirm_remove = id;
        settings_state_.editing = true; settings_state_.subcontrol = 1;
        buildSettingsRows();
        audio_.context();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    catalogue.confirm_remove.clear();
    settings_state_.editing = false; settings_state_.subcontrol = 0;
    plugins::Job job; job.kind = plugins::Job::Kind::remove; job.plugin = id;
    submitPlugin(std::move(job));
    buildSettingsRows();
    return true;
}

bool Launcher::pluginCatalogueActivate(const Row& row) {
    if (row.id == Id::plugin_shop) { openPluginShop(true); return true; }
    if (row.id == Id::plugin_install) { installPluginZip(); return true; }
    if (row.id == Id::plugin_notices) { settings_.plugin_notices = !settings_.plugin_notices; saveSettings(); buildSettingsRows(); InvalidateRect(hwnd_, nullptr, FALSE); return true; }
    if (row.id == Id::plugin_offer_install) { installPluginOffer(row.key); return true; }
    if (row.id == Id::plugin_open_page) {
        if (const auto* plugin = plugins_.find(row.key))
            for (const auto& c : plugin->manifest.contributions) if (c.id == row.plugin_setting && c.kind == "page") { pluginAction({row.key, c}, {}); break; }
        return true;
    }
    return false;
}
