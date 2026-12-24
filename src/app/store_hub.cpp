// The Stores' first two built-in tabs (Recompy: recomps.cpp; Pluginy: plugin_catalogue.cpp), before the store plugins' own (Settings → System → Funkcje):
//   Launchery  the store clients, streaming apps and front ends of src/store/launchers.hpp as tiles, the
//              installed ones first, chips above to narrow them; a tile opens its card, which installs
//              one (winget or the vendor's signed installer; on Linux a question first: the native
//              Flatpak, or the Windows build in a Wine prefix), an installed one opens;
//   Promocje   a shop front (src/net/promos.hpp): games free to keep, the next free ones, discounts,
//              always free games and free add-ons, in sections led by a big tile; chips, filters and a
//              search turn it into one list. A tile opens the offer's page.
// Both are grid pages of the plugin page screen (plugin_ui::Page::tiled) whose owner is one of
// store_hub's ids instead of a plugin, so the tabs, the frame, the keys and the desktop sheet are the
// stores'. Detection, downloads and installations run on workers and come back as RemoteMessages.
#include "launcher.hpp"
#include "../artwork/platform_logo.hpp"
#include "../platform/file_io.hpp"
#include "../platform/unix_time.hpp"
#include "../ui/desktop_sheet.hpp"
#include <chrono>
#include <cmath>
#include <ctime>
#ifndef _WIN32
#include "../library/launch_options_store.hpp" // Wine prefixes exist on Linux only.
#endif

namespace {
using launcher_install::Phase;

plugin_ui::Row heading(std::wstring title, std::wstring meta = {}) {
    plugin_ui::Row row{std::move(title), {}, {}, {}, true};
    row.meta = std::move(meta);
    return row;
}
plugin_ui::Row chip(std::wstring title, std::string command, bool selected) {
    plugin_ui::Row row;
    row.chip = true; row.title = std::move(title); row.command = std::move(command); row.selected = selected;
    return row;
}

// Noon of the time's local day, for counting days between two times.
std::time_t noonOf(int64_t time) {
    const std::time_t value = static_cast<std::time_t>(time);
    std::tm local{};
#ifdef _WIN32
    if (localtime_s(&local, &value) != 0) return value;
#else
    if (!localtime_r(&value, &local)) return value;
#endif
    local.tm_hour = 12; local.tm_min = local.tm_sec = 0; local.tm_isdst = -1;
    return std::mktime(&local);
}
// A limit as a shop writes it: "20 zł", "$5".
std::wstring roundMoney(int64_t cents, std::string_view currency) {
    auto text = promos::money(cents, currency);
    for (const auto* zeros : {L",00", L".00"}) if (const auto at = text.find(zeros); at != text.npos) text.erase(at, 3);
    return text;
}

// "12.11": the day an offer ends or begins, in local time.
std::wstring dayOf(int64_t time) {
    const std::time_t value = static_cast<std::time_t>(time);
    std::tm local{};
#ifdef _WIN32
    if (localtime_s(&local, &value) != 0) return {};
#else
    if (!localtime_r(&value, &local)) return {};
#endif
    wchar_t text[16];
    swprintf(text, std::size(text), L"%d.%02d", local.tm_mday, local.tm_mon + 1);
    return text;
}
// "kończy się dziś", "jeszcze 3 dni", "do 12.11"; empty without an end.
std::wstring untilText(int64_t ends, int64_t now) {
    if (ends <= now) return {};
    const auto days = std::lround(std::difftime(noonOf(ends), noonOf(now)) / 86400.0);
    if (days <= 0) return tr(L"kończy się dziś");
    if (days == 1) return tr(L"kończy się jutro");
    if (days <= 14) return std::wstring(tr(L"jeszcze ")) + std::to_wstring(days) + tr(L" dni");
    return std::wstring(tr(L"do ")) + dayOf(ends);
}

std::string fnv(std::string_view text) {
    uint64_t hash = 1469598103934665603ull;
    for (const unsigned char c : text) { hash ^= c; hash *= 1099511628211ull; }
    char out[17];
    snprintf(out, sizeof(out), "%016llx", static_cast<unsigned long long>(hash));
    return out;
}

bool picture(const std::vector<uint8_t>& bytes) {
    return bytes.size() > 128 && ((bytes[0] == 0x89 && bytes[1] == 'P') || (bytes[0] == 0xff && bytes[1] == 0xd8));
}

// A tile's picture (a worker's): a shipped or cached mark, or a store picture kept in <config>/store-hub/images.
}

std::vector<uint8_t> store_hub::tileImage(const std::string& image, const std::filesystem::path& config) {
    if (image.starts_with("logo:")) return platformLogo(text_encoding::wideLenient(image.substr(5)), config / L"platforms");
    if (image.starts_with("system:")) {
        wchar_t exe[32768]{};
        GetModuleFileNameW(nullptr, exe, static_cast<DWORD>(std::size(exe)));
        const auto folder = std::filesystem::path(exe).parent_path();
        const auto name = text_encoding::wideLenient(image.substr(7));
        for (const auto& place : {folder / L"assets" / L"systems", folder / L".." / L"share" / L"launchme" / L"assets" / L"systems"})
            if (auto bytes = file_io::readBytes(place / name, 2 * 1024 * 1024); picture(bytes)) return bytes;
        return {};
    }
    if (image.starts_with("file:")) { auto bytes = file_io::readBytes(text_encoding::wideLenient(image.substr(5)), 4 * 1024 * 1024); return picture(bytes) ? bytes : std::vector<uint8_t>{}; }
    if (!image.starts_with("https://")) return {};
    const auto file = config / L"store-hub" / L"images" / (text_encoding::wideLenient(fnv(image)) + L".img");
    if (auto bytes = file_io::readBytes(file, 4 * 1024 * 1024); picture(bytes)) return bytes;
    const auto reply = httpGet(text_encoding::wideLenient(image), L"Accept: image/jpeg,image/png\r\n", 4 * 1024 * 1024);
    if (reply.status != 200 || reply.truncated || !picture(reply.body)) return {};
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    atomic_file::write(file, reply.body);
    return reply.body;
}

// Pictures nobody asked the network for in a month go: yesterday's deals are not looked at again.
void store_hub::forgetOldPictures(const std::filesystem::path& folder) {
    std::error_code ec;
    const auto old = std::filesystem::file_time_type::clock::now() - std::chrono::hours(24 * 30);
    for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code one;
        if (it->path().extension() == L".img" && it->is_regular_file(one) && it->last_write_time(one) < old && !one) std::filesystem::remove(it->path(), one);
    }
}

int Launcher::storeHubTabs() const { return settings_.store_hub ? store_hub::tab_count + (romm_.server.connected() ? 1 : 0) : 0; }
int Launcher::storeTabCount() const { return storeHubTabs() + static_cast<int>(plugin_menu_.size()); }
bool Launcher::storeHubPage() const { return screen_ == ScreenMode::plugin_page && !plugin_drawer_active_ && store_hub::builtin(plugin_page_.plugin); }

// The tab an owner's page belongs to; -1 for an owner without one.
int Launcher::storeTabOf(const std::string& owner) const {
    if (storeHubTabs() && owner == store_hub::launchers_id) return 0;
    if (storeHubTabs() && owner == store_hub::promos_id) return 1;
    if (storeHubTabs() && owner == store_hub::recomps_id) return 2;
    if (storeHubTabs() && store_hub::plugins_tab > 3 && owner == store_hub::switch_id) return 3;
    if (storeHubTabs() && owner == store_hub::plugins_id) return store_hub::plugins_tab;
    if (storeHubTabs() > store_hub::tab_count && owner == store_hub::romm_id) return store_hub::tab_count;
    const auto found = std::find_if(plugin_menu_.begin(), plugin_menu_.end(), [&](const auto& entry) { return entry.plugin == owner; });
    return found == plugin_menu_.end() ? -1 : storeHubTabs() + static_cast<int>(found - plugin_menu_.begin());
}

void Launcher::openStoreTab(int tab) {
    if (!profileMay(profiles::Action::stores)) return;
    tab = std::clamp(tab, 0, std::max(0, storeTabCount() - 1));
    store_tab_ = tab;
    if (tab < storeHubTabs()) { openStoreHub(tab); return; }
    pluginAction(plugin_menu_[static_cast<size_t>(tab - storeHubTabs())]);
}

plugin_ui::Page Launcher::launchersPage() const {
    using View = launcher_state::StoreHub::View;
    const auto& hub = store_hub_;
    plugin_ui::Page page;
    page.plugin = store_hub::launchers_id;
    page.title = tr(L"Launchery");
    page.tiled = true;
    page.refresh_command = "refresh";
    page.loading = hub.detecting;
    const auto machine = hub.machine_known ? hub.machine : launchers::Machine{launcher_windows_, false, false, false, !launcher_windows_ && launchers::systemMac(), false};
    if (!hub.machine_known) page.status = tr(L"Sprawdzam zainstalowane launchery…");
    // Before the machine is known every program of this system shows; then only what can be had here.
    auto probe = machine;
    if (!hub.machine_known) probe.winget = probe.flatpak = probe.wine = probe.brew = true;

    std::map<GameSource, size_t> owned; // How many of the library's games each store brought.
    for (const auto& game : public_library_)
        if (game.visibility == GameVisibility::public_game && (game.kind == GameKind::steam || game.kind == GameKind::store)) ++owned[game.source];
    static constexpr std::pair<std::string_view, GameSource> sources[]{{"steam", GameSource::steam}, {"gog", GameSource::gog}, {"epic", GameSource::epic}, {"ea", GameSource::ea},
        {"ubisoft", GameSource::ubisoft}, {"battlenet", GameSource::battlenet}, {"amazon", GameSource::amazon}, {"prism", GameSource::multimc}};

    struct Section { const wchar_t* title; std::vector<plugin_ui::Row> rows; };
    Section installed{tr(L"Zainstalowane"), {}};
    Section groups[]{{tr(L"Sklepy i klienty"), {}}, {tr(L"Granie w chmurze i streaming"), {}}, {tr(L"Emulacja"), {}}};
    size_t counts[5]{};
    for (const auto& entry : launchers::catalog()) {
        const std::string id(entry.id);
        const bool here = hub.found.contains(id);
        if (launchers::methods(entry, probe).empty() && !here) continue;
        ++counts[0]; ++counts[here ? 1 : 2];
        if (entry.group == launchers::Group::emulation) ++counts[3];
        if (entry.group == launchers::Group::streaming) ++counts[4];
        if ((hub.view == View::installed && !here) || (hub.view == View::available && here) || (hub.view == View::emulation && entry.group != launchers::Group::emulation) ||
            (hub.view == View::streaming && entry.group != launchers::Group::streaming)) continue;
        plugin_ui::Row row;
        row.tile = true;
        row.id = id;
        row.title = std::wstring(entry.name);
        row.subtitle = tr(entry.about);
        row.image = text_encoding::utf8Lenient(entry.image);
        row.tone = entry.tone;
        row.command = "launcher";
        if (const auto job = hub.jobs.find(id); job != hub.jobs.end()) {
            row.busy = true; row.progress = -2;
            row.badge = job->second.removing ? tr(L"Odinstalowywanie…") : job->second.phase == Phase::downloading ? tr(L"Pobieranie…") : job->second.phase == Phase::verifying ? tr(L"Sprawdzanie podpisu…") :
                        job->second.phase == Phase::waiting ? tr(L"Instalator otwarty") : tr(L"Instalowanie…");
        } else if (here) {
            row.badge = tr(L"Zainstalowany");
            if (const auto source = std::find_if(std::begin(sources), std::end(sources), [&](const auto& one) { return one.first == entry.id; }); source != std::end(sources))
                if (const auto games = owned.find(source->second); games != owned.end()) row.corner = std::wstring(tr(L"Gry: ")) + std::to_wstring(games->second);
        } else if (hub.handed.contains(id)) { row.busy = true; row.progress = -2; row.badge = tr(L"Instalator otwarty"); }
        if (const auto note = hub.notes.find(id); note != hub.notes.end() && !row.busy) row.subtitle = note->second;
        (here ? installed : groups[static_cast<size_t>(entry.group)]).rows.push_back(std::move(row));
    }
    if (hub.machine_known) {
        const auto view = [&](const wchar_t* title, const char* command, View which) {
            const auto count = counts[static_cast<size_t>(which)];
            if (count || which == hub.view) page.rows.push_back(chip(title + (which == View::all ? std::wstring{} : L"  " + std::to_wstring(count)), command, hub.view == which));
        };
        view(tr(L"Wszystkie"), "view-all", View::all);
        view(tr(L"Zainstalowane"), "view-installed", View::installed);
        view(tr(L"Do zainstalowania"), "view-available", View::available);
        view(tr(L"Emulacja"), "view-emulation", View::emulation);
        view(tr(L"Streaming"), "view-streaming", View::streaming);
    }
    const auto place = [&](Section& section) {
        if (section.rows.empty()) return;
        page.rows.push_back(heading(section.title));
        for (auto& row : section.rows) page.rows.push_back(std::move(row));
    };
    place(installed);
    for (auto& group : groups) place(group);
    if (std::none_of(page.rows.begin(), page.rows.end(), [](const auto& row) { return row.tile; })) page.rows.push_back(heading(tr(L"Nic tu jeszcze nie ma.")));
    page.focus = page.firstTile();
    return page;
}

void Launcher::launchersCommand(const std::string& command) {
    using View = launcher_state::StoreHub::View;
    if (command == "refresh") { storeHubReload(); return; }
    store_hub_.view = command == "view-installed" ? View::installed : command == "view-available" ? View::available : command == "view-emulation" ? View::emulation :
                      command == "view-streaming" ? View::streaming : View::all;
    plugin_page_.scroll = 0; desktop_sheet_scroll_ = desktop_sheet_scroll_target_ = 0;
    openStoreHub(0, true);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// The shop's front (sections, each opened by a big tile where it has the art), or with any filter or
// search one list of results. The chips stay above both.
plugin_ui::Page Launcher::promosPage() {
    using promos::Offer;
    using promos::Show;
    using promos::Sort;
    auto& hub = store_hub_;
    const auto& filter = hub.filter;
    plugin_ui::Page page;
    page.plugin = store_hub::promos_id;
    page.title = tr(L"Promocje");
    page.tiled = true;
    page.refresh_command = "refresh";
    page.loading = hub.feed_loading;
    hub.offers.clear();
    const int64_t now = static_cast<int64_t>(unix_time::now());
    if (hub.feed_loading && hub.feed.empty()) page.status = tr(L"Sprawdzam sklepy…");
    else if (hub.feed_loaded && hub.feed.unavailable) page.status = tr(L"Nie udało się pobrać promocji. Sprawdź połączenie; F5 ponawia.");
    else if (hub.feed_loaded && hub.feed.empty()) page.status = tr(L"Dziś sklepy nic nie rozdają ani nie przeceniają.");
    if (hub.feed.empty()) {
        page.rows.push_back(heading(hub.feed_loading || !hub.feed_loaded ? tr(L"Ładowanie…") : tr(L"Brak promocji")));
        page.focus = page.next(1);
        return page;
    }
    plugin_ui::Row search;
    search.input = true; search.command = "search"; search.extent = 0.001f;
    search.title = tr(L"Szukaj gry albo sklepu…");
    page.rows.push_back(std::move(search));
    page.query = filter.query;
    page.search_open = !page.query.empty();

    std::set<std::wstring> owned;
    for (const auto& game : public_library_)
        if (game.visibility == GameVisibility::public_game && (game.kind == GameKind::steam || game.kind == GameKind::store || game.kind == GameKind::nonsteam)) owned.insert(promos::titleKey(game.name));
    owned.erase(std::wstring{});
    const auto shops = promos::shops(hub.feed);
    const auto currency = promos::priceLimit(hub.currency, 1) ? hub.currency : std::string("USD");
    const auto limit = [&](int level) { return std::wstring(tr(L"Do ")) + roundMoney(promos::priceLimit(currency, level), currency); };

    // The chips: a category each, then the big stores.
    const bool plain = !filter.level && !filter.discount, deals = filter.show == Show::deals;
    page.rows.push_back(chip(tr(L"Wszystko"), "show-all", !filter.narrowed()));
    if (!hub.feed.free_now.empty()) page.rows.push_back(chip(std::wstring(tr(L"Za darmo")) + L"  " + std::to_wstring(hub.feed.free_now.size()), "show-free", filter.show == Show::free));
    if (!hub.feed.deals.empty()) {
        page.rows.push_back(chip(tr(L"Przeceny"), "show-deals", deals && plain));
        page.rows.push_back(chip(limit(1), "show-cheap", deals && filter.level == 1 && !filter.discount));
        page.rows.push_back(chip(tr(L"Od −75%"), "show-deep", deals && filter.discount == 75 && !filter.level));
    }
    if (!hub.feed.online.empty()) page.rows.push_back(chip(tr(L"Zawsze darmowe"), "show-online", filter.show == Show::online));
    if (!hub.feed.addons.empty()) page.rows.push_back(chip(tr(L"Dodatki"), "show-addons", filter.show == Show::addons));
    for (const auto* name : {L"Steam", L"GOG", L"Epic Games", L"itch.io"})
        if (std::any_of(shops.begin(), shops.end(), [&](const auto& shop) { return shop.first == name; }))
            page.rows.push_back(chip(name, "shop-" + text_encoding::utf8Lenient(name), filter.shop == name));

    const auto tile = [&](const Offer& offer, bool big) {
        plugin_ui::Row row;
        row.tile = true;
        row.span = big ? 2 : 1;
        row.id = std::to_string(hub.offers.size());
        row.title = offer.title;
        row.image = text_encoding::utf8Lenient(promos::tilePicture(big && !offer.hero.empty() ? offer.hero : offer.image, big));
        row.command = "offer";
        const bool soon = offer.starts > now;
        row.badge = soon ? tr(L"Wkrótce") : offer.free ? tr(L"Za darmo") : L"-" + std::to_wstring(offer.discount) + L"%";
        row.badge_strong = !soon;
        if (owned.contains(promos::titleKey(offer.title))) row.corner = tr(L"W bibliotece");
        else if (offer.rating) row.corner = L"★ " + std::to_wstring(offer.rating) + L"%";
        if (!offer.free) row.price = offer.price;
        row.was = offer.regular;
        // "Epic Games · jeszcze 3 dni", "GOG".
        row.subtitle = offer.where;
        const auto when = soon ? std::wstring(tr(L"od ")) + dayOf(offer.starts) : untilText(offer.ends, now);
        if (!when.empty()) { // Before an aggregator's name: that is the part a narrow tile may cut.
            const auto by = row.subtitle.rfind(L" · ");
            if (by != row.subtitle.npos) row.subtitle.insert(by, L" · " + when); else row.subtitle += (row.subtitle.empty() ? L"" : L" · ") + when;
        }
        hub.offers.push_back(offer);
        return row;
    };

    if (filter.narrowed()) {
        const auto found = promos::select(hub.feed, filter, owned, now);
        const auto* title = !filter.query.empty() || filter.show == Show::all ? tr(L"Wyniki") : filter.show == Show::free ? tr(L"Za darmo na zawsze") : filter.show == Show::deals ? tr(L"Przeceny") :
                            filter.show == Show::online ? tr(L"Zawsze darmowe") : tr(L"Darmowe dodatki");
        page.rows.push_back(heading(title, std::to_wstring(found.size())));
        for (const auto* offer : found) page.rows.push_back(tile(*offer, false));
        if (found.empty()) {
            plugin_ui::Row none{tr(L"Nic nie pasuje. Zmień filtry albo wpisz inny tytuł."), {}, {}, {}};
            none.enabled = false;
            page.rows.push_back(std::move(none));
        }
    } else {
        const auto [width, minimum] = storeHubRoom(desktop_mode_, false);
        const size_t columns = static_cast<size_t>(plugin_ui::Page::columnsFor(width, minimum));
        std::set<const Offer*> shown; // A game stands in one section of the front.
        const auto section = [&](std::wstring title, std::vector<const Offer*> list, const char* all, bool front) {
            const size_t total = list.size();
            std::erase_if(list, [&](const Offer* offer) { return shown.contains(offer); });
            if (list.empty()) return;
            // The big tile is a game with a large picture, if one is near the top.
            const bool big = front && list.size() >= 3;
            if (big) {
                const auto front = list.begin() + static_cast<std::ptrdiff_t>(std::min<size_t>(list.size(), 6));
                auto hero = std::find_if(list.begin(), front, [](const Offer* offer) { return !offer->hero.empty(); });
                if (hero == front) hero = std::find_if(list.begin(), front, [](const Offer* offer) { return promos::tilePicture(offer->image, true) != offer->image; });
                if (hero != front) std::rotate(list.begin(), hero, hero + 1);
            }
            const size_t room = !big ? columns : columns > 2 ? 1 + (columns - 2) * 2 : 3;
            const bool more = list.size() > room;
            page.rows.push_back(heading(std::move(title), total > room ? std::to_wstring(total) : std::wstring{}));
            for (size_t i = 0; i < std::min(list.size(), more ? room - 1 : room); ++i) { shown.insert(list[i]); page.rows.push_back(tile(*list[i], big && i == 0)); }
            if (more) {
                plugin_ui::Row rest;
                rest.tile = rest.more = true; rest.command = all; rest.title = tr(L"Pokaż wszystkie");
                page.rows.push_back(std::move(rest));
            }
        };
        const auto pick = [&](Show show, Sort sort = Sort::popular, int level = 0, int discount = 0) {
            promos::Filter one; one.show = show; one.sort = sort; one.level = level; one.discount = discount; one.hide_owned = filter.hide_owned;
            return promos::select(hub.feed, one, owned, now);
        };
        auto free = pick(Show::free), soon = free;
        std::erase_if(free, [&](const Offer* offer) { return offer->starts > now; });
        std::erase_if(soon, [&](const Offer* offer) { return offer->starts <= now; });
        section(tr(L"Za darmo teraz"), std::move(free), "show-free", true);
        section(tr(L"Wkrótce za darmo"), std::move(soon), "show-free", false);
        section(tr(L"Hity w promocji"), pick(Show::deals), "show-deals", true);
        auto ending = pick(Show::deals, Sort::ending);
        std::erase_if(ending, [&](const Offer* offer) { return offer->ends <= now || offer->ends > now + 3 * 86400; });
        section(tr(L"Kończą się wkrótce"), std::move(ending), "show-ending", false);
        section(limit(1), pick(Show::deals, Sort::popular, 1), "show-cheap", false);
        section(tr(L"Najgłębsze przeceny"), pick(Show::deals, Sort::discount, 0, 75), "show-deep", false);
        section(tr(L"Zawsze darmowe"), pick(Show::online), "show-online", false);
        section(tr(L"Darmowe dodatki"), pick(Show::addons), "show-addons", false);
        page.rows.push_back({std::wstring(tr(L"Źródła ofert")) + L": Steam, GOG, Epic Games, itch.io, GamerPower, CheapShark, FreeToGame",
                             tr(L"Ceny innych sklepów w dolarach, z CheapShark. Ostateczną cenę pokazuje sklep."), {}, {}});
    }

    // The filter menu: what to show, whose, for how much and in what order.
    const auto item = [](std::wstring title, std::string command, bool checked) { plugin_ui::FilterItem one; one.title = std::move(title); one.command = std::move(command); one.checked = checked; return one; };
    plugin_ui::FilterGroup show{tr(L"Pokaż"), {item(tr(L"Wszystko"), "show-all", !filter.narrowed()), item(tr(L"Za darmo na zawsze"), "show-free", filter.show == Show::free),
        item(tr(L"Przeceny"), "show-deals", deals), item(tr(L"Zawsze darmowe"), "show-online", filter.show == Show::online), item(tr(L"Darmowe dodatki"), "show-addons", filter.show == Show::addons),
        item(tr(L"Ukryj gry z biblioteki"), "owned", filter.hide_owned), item(tr(L"Wyczyść filtry"), "clear", false)}};
    plugin_ui::FilterGroup stores{tr(L"Sklep"), {item(tr(L"Wszystkie"), "shop-", filter.shop.empty())}};
    for (const auto& [name, count] : shops) if (stores.items.size() < 12) stores.items.push_back(item(name + L"  (" + std::to_wstring(count) + L")", "shop-" + text_encoding::utf8Lenient(name), filter.shop == name));
    plugin_ui::FilterGroup price{tr(L"Cena i kolejność"), {}};
    for (int level = 1; level <= 3; ++level) price.items.push_back(item(limit(level), "price-" + std::to_string(level), filter.level == level));
    for (const int off : {50, 75}) price.items.push_back(item(off == 50 ? tr(L"Od −50%") : tr(L"Od −75%"), "off-" + std::to_string(off), filter.discount == off));
    price.items.push_back(item(tr(L"Najpopularniejsze"), "sort-popular", filter.sort == Sort::popular));
    price.items.push_back(item(tr(L"Największa zniżka"), "sort-discount", filter.sort == Sort::discount));
    price.items.push_back(item(tr(L"Najniższa cena"), "sort-price", filter.sort == Sort::price));
    price.items.push_back(item(tr(L"Kończące się najszybciej"), "sort-ending", filter.sort == Sort::ending));
    price.items.push_back(item(tr(L"Najwyżej oceniane"), "sort-rating", filter.sort == Sort::rating));
    price.items.push_back(item(tr(L"Alfabetycznie"), "sort-name", filter.sort == Sort::name));
    page.filter_label = tr(L"Filtry");
    page.filter_count = filter.active();
    page.filter_groups = {std::move(show), std::move(stores), std::move(price)};
    page.focus = page.firstTile();
    return page;
}

// A chip, a "Pokaż wszystkie" tile, a line of the filter menu or the search field.
void Launcher::promosCommand(const std::string& command, const std::wstring* query) {
    using promos::Show;
    using promos::Sort;
    if (command == "refresh") { storeHubReload(); return; }
    auto& hub = store_hub_;
    auto& filter = hub.filter;
    const auto category = [&](Show show, int level = 0, int discount = 0) { filter.show = show; filter.level = level; filter.discount = discount; };
    const auto priced = [&] { if (filter.show == Show::online || filter.show == Show::addons) filter.show = Show::deals; }; // Those have no prices.
    if (command == "search") filter.query = query ? *query : plugin_page_.query;
    else if (command == "show-all") filter = {.hide_owned = filter.hide_owned};
    else if (command == "clear") { auto typed = std::move(filter.query); filter = {}; filter.query = std::move(typed); }
    else if (command == "show-free") category(Show::free);
    else if (command == "show-deals") category(Show::deals);
    else if (command == "show-cheap") category(Show::deals, 1);
    else if (command == "show-deep") category(Show::deals, 0, 75);
    else if (command == "show-ending") { category(Show::deals); filter.sort = Sort::ending; }
    else if (command == "show-online") category(Show::online);
    else if (command == "show-addons") category(Show::addons);
    else if (command.starts_with("shop-")) { auto name = text_encoding::wideLenient(command.substr(5)); filter.shop = filter.shop == name ? std::wstring{} : std::move(name); }
    else if (command == "price-1" || command == "price-2" || command == "price-3") { const int level = command.back() - '0'; filter.level = filter.level == level ? 0 : level; priced(); }
    else if (command == "off-50" || command == "off-75") { const int off = command == "off-50" ? 50 : 75; filter.discount = filter.discount == off ? 0 : off; priced(); }
    else if (command == "sort-popular") filter.sort = Sort::popular;
    else if (command == "sort-discount") filter.sort = Sort::discount;
    else if (command == "sort-price") filter.sort = Sort::price;
    else if (command == "sort-ending") filter.sort = Sort::ending;
    else if (command == "sort-rating") filter.sort = Sort::rating;
    else if (command == "sort-name") filter.sort = Sort::name;
    else if (command == "owned") filter.hide_owned = !filter.hide_owned;
    else return;
    hub.query_at = 0;
    const int focus = plugin_page_.focus;
    const bool from_tile = focus >= 0 && focus < static_cast<int>(plugin_page_.rows.size()) && plugin_page_.rows[static_cast<size_t>(focus)].tile;
    plugin_page_.scroll = 0; desktop_sheet_scroll_ = desktop_sheet_scroll_target_ = 0;
    openStoreHub(1, true);
    if (focus < 0) plugin_page_.focus = focus; // The filter button keeps it.
    else if (from_tile) { plugin_page_.focus = plugin_page_.firstTile(); selected_ = static_cast<size_t>(std::max(0, plugin_page_.focus)); }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// The field was edited: the list follows once the typing rests for a moment.
void Launcher::storeHubTyped() {
    if (!storeHubPage()) return;
    if (plugin_page_.plugin == store_hub::promos_id) store_hub_.query_at = GetTickCount64() + 220;
    else if (plugin_page_.plugin == store_hub::plugins_id) plugin_catalogue_.query_at = GetTickCount64() + 220;
    else if (plugin_page_.plugin == store_hub::romm_id) romm_.query_at = GetTickCount64() + 220;
    else recompsTyped();
}

// Shows a built-in tab (0 Launchery, 1 Promocje, 2 Recompy, macOS: 3 Switch, then Pluginy; the last one RomM). refreshed: the same tab again with new facts; its
// focus and scroll stay.
void Launcher::openStoreHub(int tab, bool refreshed) {
    if (!profileMay(profiles::Action::stores)) return;
    if (!storeHubTabs()) return;
    tab = std::clamp(tab, 0, storeHubTabs() - 1);
    if (tab == 0) {
        if (!refreshed) storeHubDetect();
        // A launcher just installed changes its section: the focus goes with it.
        const auto held = refreshed && plugin_page_.focus >= 0 && plugin_page_.focus < static_cast<int>(plugin_page_.rows.size()) ? plugin_page_.rows[static_cast<size_t>(plugin_page_.focus)].id : std::string{};
        showPluginPage(store_hub::launchers_id, launchersPage(), false, refreshed);
        if (!held.empty()) {
            const auto row = std::find_if(plugin_page_.rows.begin(), plugin_page_.rows.end(), [&](const auto& one) { return one.id == held; });
            plugin_page_.focus = row != plugin_page_.rows.end() ? static_cast<int>(row - plugin_page_.rows.begin()) : plugin_page_.firstTile(); // Not offered here after all.
            selected_ = static_cast<size_t>(std::max(0, plugin_page_.focus));
        }
    } else if (tab == store_hub::tab_count) {
        if (!refreshed) rommLoad(false);
        showPluginPage(store_hub::romm_id, rommPage(), false, refreshed);
    } else if (tab == store_hub::plugins_tab) {
        if (!refreshed) plugin_catalogue_.from_settings = false;
        showPluginShop(refreshed);
    } else if (tab == 3) {
        if (!refreshed) switchLoad(false);
        showPluginPage(store_hub::switch_id, switchPage(), false, refreshed);
    } else if (tab == 2) {
        if (!refreshed) recompsLoad(false);
        showPluginPage(store_hub::recomps_id, recompsPage(), false, refreshed);
    } else {
        if (!refreshed) storeHubLoadPromos(false);
        showPluginPage(store_hub::promos_id, promosPage(), false, refreshed);
    }
    plugin_page_action_.clear();
    plugin_page_game_ = {};
}

// New facts for the tab on screen (not for the question over it: its rows are answered as they stand).
void Launcher::storeHubRefresh() {
    if (!storeHubPage() || plugin_page_.dialog) return;
    // A page that had nothing to pick yet (still loading) hands the focus to the first tile that arrives.
    if (plugin_page_.plugin == store_hub::plugins_id) { showPluginShop(true); return; } // Shown without the tabs as well.
    const bool waiting = std::none_of(plugin_page_.rows.begin(), plugin_page_.rows.end(), [](const auto& row) { return row.actionable(); });
    openStoreHub(std::max(0, storeTabOf(plugin_page_.plugin)), true);
    if (waiting && plugin_page_.focus < 0) { plugin_page_.focus = plugin_page_.firstTile(); selected_ = static_cast<size_t>(std::max(0, plugin_page_.focus)); }
}

// F5: the launchers are looked for again, the promotions fetched again.
void Launcher::storeHubReload() {
    if (!storeHubPage() || plugin_page_.dialog) return;
    recomps_.picture_failed.clear(); // Pictures that did not come get another try.
    if (plugin_page_.plugin == store_hub::recomps_id) recompsLoad(true);
    else if (plugin_page_.plugin == store_hub::switch_id) switchLoad(true);
    else if (plugin_page_.plugin == store_hub::romm_id) rommLoad(true);
    else if (plugin_page_.plugin == store_hub::plugins_id) loadPluginCatalogue();
    else if (plugin_page_.plugin == store_hub::promos_id) storeHubLoadPromos(true); else storeHubDetect();
    storeHubRefresh();
}

void Launcher::storeHubDetect() {
    auto& hub = store_hub_;
    if (hub.detecting) { hub.detect_again = true; return; }
    hub.detecting = true;
    const auto alive = alive_; const auto hwnd = hwnd_;
    const bool known = hub.machine_known;
    if (!work_.start([alive, hwnd, known, machine_of = launcher_machine_, probe_of = launcher_probe_, prefixes_of = launcher_prefixes_, config = userConfigDirectory()] {
        std::optional<launchers::Machine> machine;
        if (!known) machine = machine_of ? machine_of() : launcher_install::machine();
        const auto probe = probe_of ? probe_of() : launchers::systemProbe(config);
        std::map<std::string, launchers::Found> found;
        for (const auto& entry : launchers::catalog())
            if (auto place = launchers::detect(entry, probe)) found.emplace(std::string(entry.id), std::move(*place));
        // Linux: the prefixes the question offers.
        std::vector<std::filesystem::path> prefixes;
        if (prefixes_of) prefixes = prefixes_of();
#ifndef _WIN32
        else for (const auto& prefix : launch_options_store::prefixes()) prefixes.push_back(prefix.path);
#endif
        if (!alive->load()) return;
        auto message = std::make_unique<RemoteMessage>();
        message->run = [machine, found = std::move(found), prefixes = std::move(prefixes)](Launcher& app) mutable {
            auto& hub = app.store_hub_;
            hub.detecting = false;
            if (machine) { hub.machine = *machine; hub.machine_known = true; }
            if (std::exchange(hub.detect_again, false)) { // This look began before the last change.
                if (machine && app.settings_.show_launchers) app.buildShelves();
                app.storeHubDetect();
                return;
            }
            // The installer the user was finishing is done once its launcher is there.
            for (auto it = hub.handed.begin(); it != hub.handed.end();) {
                if (!found.contains(*it)) { ++it; continue; }
                if (const auto* entry = launchers::find(*it)) app.showNotification(NotificationKind::download, tr(L"Zainstalowano"), std::wstring(entry->name), 0, {NoticeTarget::Action::history});
                hub.notes.erase(*it);
                it = hub.handed.erase(it);
            }
            const bool changed = hub.found.size() != found.size() ||
                !std::equal(hub.found.begin(), hub.found.end(), found.begin(), [](const auto& a, const auto& b) { return a.first == b.first; });
            hub.found = std::move(found);
            hub.choice_prefixes = std::move(prefixes);
            if (app.settings_.show_launchers && (changed || machine)) app.buildShelves(); // The home screen's Launchery row.
            app.storeHubRefresh();
        };
        if (PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    })) hub.detecting = false;
}

void Launcher::storeHubLoadPromos(bool refresh) {
    auto& hub = store_hub_;
    if (hub.feed_loading) return;
    // A feed shown within the cache's time is not asked for again (F5 does).
    if (!refresh && hub.feed_loaded && GetTickCount64() - hub.feed_at < static_cast<uint64_t>(promos::cache_seconds) * 1000) return;
    hub.feed_loading = true;
    const auto generation = ++hub.feed_generation;
    const auto alive = alive_; const auto hwnd = hwnd_;
    const auto region = promos_region_ ? promos_region_() : promos::systemRegion(i18n::steamLanguage(), i18n::localeName());
    hub.currency = region.currency;
    if (!work_.start([alive, hwnd, generation, refresh, region, images = userConfigDirectory() / L"store-hub" / L"images", get = promos_get_, cache = userConfigDirectory() / L"store-hub" / L"promos"] {
        auto feed = promos::load(cache, region, refresh, static_cast<int64_t>(unix_time::now()), get);
        store_hub::forgetOldPictures(images);
        if (!alive->load()) return;
        auto message = std::make_unique<RemoteMessage>();
        message->run = [generation, feed = std::move(feed)](Launcher& app) mutable {
            auto& hub = app.store_hub_;
            if (generation != hub.feed_generation) return;
            hub.feed_loading = false; hub.feed_loaded = true; hub.feed_at = GetTickCount64();
            // A failed refresh keeps what is on screen.
            if (!feed.unavailable || hub.feed.empty()) hub.feed = std::move(feed);
            app.storeHubRefresh();
        };
        if (PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    }, workFailed([generation](Launcher& app) {
        auto& hub = app.store_hub_;
        if (generation != hub.feed_generation) return;
        hub.feed_loading = false;
        if (hub.feed.empty()) hub.feed.unavailable = true;
        app.storeHubRefresh();
    }))) hub.feed_loading = false;
}

// A tile or a row of a launcher's card was chosen.
void Launcher::storeHubAccept() {
    if (plugin_page_.focus < 0 || plugin_page_.focus >= static_cast<int>(plugin_page_.rows.size())) return;
    const auto row = plugin_page_.rows[static_cast<size_t>(plugin_page_.focus)]; // A copy: the page may be replaced below.
    if (!row.actionable()) return;
    if (plugin_page_.plugin == store_hub::recomps_id || plugin_page_.plugin == store_hub::switch_id) { recompsAccept(row); return; }
    if (plugin_page_.plugin == store_hub::romm_id) { rommAccept(row); return; }
    if (plugin_page_.plugin == store_hub::plugins_id) { pluginShopAccept(row); return; }
    if (plugin_page_.plugin == store_hub::promos_id && row.input) {
        closeKeyboard();
        const auto query = plugin_page_.query;
        promosCommand("search", &query);
        plugin_page_.focus = plugin_page_.firstTile(); // On to the results.
        selected_ = static_cast<size_t>(std::max(0, plugin_page_.focus));
        return;
    }
    if (row.chip || row.more) { pluginPageCommand(row.command); audio_.navigate(); return; }
    if (row.command == "offer") {
        size_t index = 0;
        try { index = static_cast<size_t>(std::stoul(row.id)); } catch (...) { return; }
        if (index < store_hub_.offers.size()) openGlanceBrowser(store_hub_.offers[index].url);
        return;
    }
    if (plugin_page_.dialog) storeHubChoice(row.command);
    else openLauncherCard(row.id); // Nothing is installed by the tile itself: its card asks first.
}

// The card of a launcher, a dialog over the tab: what it is and what can be done with it now. Installed:
// open it, remove it (after one more question), its page. Not installed: install it (Linux: the native
// build or the Windows one in a prefix), its page. While something runs for it, only that.
void Launcher::openLauncherCard(const std::string& id, bool confirm) {
    auto& hub = store_hub_;
    const auto* entry = launchers::find(id);
    if (!entry) return;
    hub.choosing = id;
    plugin_ui::Page card;
    card.plugin = store_hub::launchers_id;
    card.dialog = true;
    card.title = std::wstring(entry->name);
    card.status = tr(entry->about);
    const auto choice = [&](std::wstring title, std::wstring subtitle, std::string command) {
        plugin_ui::Row item{std::move(title), std::move(subtitle), {}, {}};
        item.command = std::move(command);
        card.rows.push_back(std::move(item));
    };
    const auto found = hub.found.find(id);
    const auto job = hub.jobs.find(id);
    if (job != hub.jobs.end()) {
        card.rows.push_back(heading(job->second.removing ? tr(L"Odinstalowywanie…") : tr(L"Instalacja trwa…")));
    } else if (!hub.machine_known) {
        card.rows.push_back(heading(tr(L"Sprawdzam zainstalowane launchery…")));
    } else if (found != hub.found.end() && confirm) {
        card.rows.push_back(heading(std::wstring(tr(L"Odinstalować ")) + std::wstring(entry->name) + L"?"));
        choice(tr(L"Odinstaluj"), tr(L"Gry zainstalowane przez ten launcher mogą przestać się uruchamiać."), "uninstall-yes");
    } else if (found != hub.found.end()) {
        card.rows.push_back(heading(tr(L"Zainstalowany")));
        choice(tr(L"Otwórz"), found->second.prefix.empty() ? found->second.program.wstring() + (found->second.arguments.empty() ? L"" : L" " + found->second.arguments) :
                                                             found->second.prefix.wstring(), "open");
        const auto removal = launchers::removal(*entry, hub.machine, found->second);
        if (removal == launchers::Removal::winget) choice(tr(L"Odinstaluj"), L"winget uninstall " + text_encoding::wide(entry->winget), "uninstall");
        else if (removal == launchers::Removal::flatpak) choice(tr(L"Odinstaluj"), L"flatpak uninstall --user " + text_encoding::wide(entry->flatpak), "uninstall");
        else if (removal == launchers::Removal::brew) choice(tr(L"Odinstaluj"), L"brew uninstall --cask " + text_encoding::wide(launchers::macBuild(*entry)->cask), "uninstall");
        else if (hub.machine.windows) choice(tr(L"Odinstaluj w Ustawieniach Windows"), tr(L"Otwiera listę zainstalowanych aplikacji."), "apps");
    } else {
        const auto methods = launchers::methods(*entry, hub.machine);
        const auto has = [&](launchers::Method method) { return std::find(methods.begin(), methods.end(), method) != methods.end(); };
        if (hub.machine.windows && (has(launchers::Method::winget) || has(launchers::Method::installer))) {
            card.rows.push_back(heading(tr(L"Instalacja")));
            choice(tr(L"Zainstaluj"), has(launchers::Method::winget) ? L"winget install " + text_encoding::wide(entry->winget) :
                                                                     std::wstring(tr(L"Oficjalny instalator producenta; jego podpis jest sprawdzany przed uruchomieniem.")), "install");
        }
        if (has(launchers::Method::flatpak)) {
            card.rows.push_back(heading(tr(L"Natywny klient")));
            choice(tr(L"Zainstaluj z Flathuba"), L"flatpak install --user flathub " + text_encoding::wide(entry->flatpak), "native");
        }
        if (has(launchers::Method::brew)) {
            card.rows.push_back(heading(tr(L"Natywny klient")));
            choice(tr(L"Zainstaluj z Homebrew"), L"brew install --cask " + text_encoding::wide(launchers::macBuild(*entry)->cask), "brew");
        }
        if (has(launchers::Method::soju)) {
            const bool engine = entry->id == "soju";
            card.rows.push_back(heading(engine ? tr(L"Instalacja") : tr(L"Wersja dla Windows (Soju)")));
            choice(engine ? tr(L"Zainstaluj silnik") : tr(L"Zainstaluj przez Soju"),
                   engine ? tr(L"Potrzebny do gier z Windows. Instalacja biegnie w oknie Terminala.") :
                            tr(L"Zapasowo, gdy gra wymaga oficjalnego klienta. Instalacja biegnie w oknie Terminala."), "soju");
        }
        if (has(launchers::Method::wine)) {
            card.rows.push_back(heading(tr(L"Wersja dla Windows (Wine / Proton)")));
            choice(tr(L"Zainstaluj w nowym prefiksie"), tr(L"Osobny prefiks tylko dla tego launchera (zalecane)."), "prefix-new");
            for (size_t i = 0; i < hub.choice_prefixes.size() && i < 12; ++i)
                choice(std::wstring(tr(L"Zainstaluj w prefiksie ")) + hub.choice_prefixes[i].filename().wstring(), hub.choice_prefixes[i].wstring(), "prefix-" + std::to_string(i));
        }
    }
    if (const auto note = hub.notes.find(id); note != hub.notes.end() && job == hub.jobs.end() && !confirm) card.status = note->second;
    card.rows.push_back(heading({}));
    if (!confirm && !entry->page.empty()) choice(tr(L"Strona pobierania"), std::wstring(entry->page), "page");
    choice(confirm ? tr(L"Anuluj") : tr(L"Zamknij"), {}, confirm ? "back" : "cancel");
    for (auto& item : card.rows) { item.top = card.total; card.total += item.height(); }
    card.focus = card.next(1);
    // The question opens on "Anuluj": removing takes a deliberate step up.
    if (confirm) for (int i = 0; i < static_cast<int>(card.rows.size()); ++i) if (card.rows[static_cast<size_t>(i)].command == "back") card.focus = i;
    showPluginPage(store_hub::launchers_id, std::move(card), false, false);
}

// Starts an installed launcher (its card's Otwórz, its tile in the home screen's Launchery row).
void Launcher::openLauncher(const std::string& id) {
    const auto* entry = launchers::find(id);
    const auto found = store_hub_.found.find(id);
    if (!entry || found == store_hub_.found.end()) return;
    GameAction action{found->second.program.wstring(), found->second.arguments, {}, ActionKind::open_client};
#ifndef _WIN32
    if (!found->second.prefix.empty()) { // A Windows build: through its prefix, with the default options.
        auto launch = launch_options_store::defaultCompatLaunch();
        launch.game_key = "launcher:" + id; launch.title = std::wstring(entry->name); launch.prefix = found->second.prefix;
        action.compat = std::make_shared<const CompatLaunch>(std::move(launch));
    }
#endif
    if (execute_(hwnd_, action) <= 32) showNotification(NotificationKind::error, tr(L"Nie można uruchomić launchera"), std::wstring(entry->name));
    else audio_.launch();
}

// The Launchery row's tiles, in the catalogue's order: each a stand-in "game" that opens its launcher.
std::vector<Game> Launcher::launcherTiles() const {
    std::vector<Game> tiles;
    for (const auto& entry : launchers::catalog()) {
        const auto found = store_hub_.found.find(std::string(entry.id));
        if (found == store_hub_.found.end()) continue;
        Game tile;
        tile.kind = GameKind::store; tile.source = GameSource::custom;
        tile.source_id = "launcher:" + std::string(entry.id);
        tile.name = std::wstring(entry.name);
        tile.installed = true;
        tile.play_action = GameAction{found->second.program.wstring(), found->second.arguments, {}, ActionKind::open_client};
        tiles.push_back(std::move(tile));
    }
    return tiles;
}

// A row of the open card.
void Launcher::storeHubChoice(const std::string& choice) {
    auto& hub = store_hub_;
    const auto id = hub.choosing;
    const auto* entry = launchers::find(id);
    if (choice == "uninstall") { openLauncherCard(id, true); return; } // One more question.
    if (choice == "back") { openLauncherCard(id); return; }
    openStoreHub(0); // Every other answer closes the card onto the tab.
    if (!entry || choice == "cancel" || hub.jobs.contains(id)) return;
    if (choice == "page") { openGlanceBrowser(std::wstring(entry->page)); return; }
    const auto found = hub.found.find(id);
    if (choice == "open") { openLauncher(id); return; }
    if (choice == "apps") {
        if (execute_(hwnd_, GameAction{L"ms-settings:appsfeatures", {}, {}, ActionKind::open_client}) <= 32)
            showNotification(NotificationKind::error, tr(L"Nie można otworzyć Ustawień Windows"), std::wstring(entry->name));
        return;
    }
    if (choice == "uninstall-yes" && found != hub.found.end()) { storeHubUninstall(*entry, launchers::removal(*entry, hub.machine, found->second)); return; }
    if (found != hub.found.end() || !hub.machine_known) return; // Installing what is there already: nothing to do.
    if (choice == "install") { storeHubInstall(*entry, launchers::methods(*entry, hub.machine), {}, false); return; }
    if (choice == "native") { storeHubInstall(*entry, {launchers::Method::flatpak}, {}, false); return; }
    if (choice == "brew") { storeHubInstall(*entry, {launchers::Method::brew}, {}, false); return; }
    if (choice == "soju") { storeHubInstall(*entry, {launchers::Method::soju}, {}, false); return; }
    if (choice == "prefix-new") { storeHubInstall(*entry, {launchers::Method::wine}, {}, true); return; }
    if (choice.starts_with("prefix-")) {
        size_t index = 0;
        try { index = static_cast<size_t>(std::stoul(choice.substr(7))); } catch (...) { return; }
        if (index < hub.choice_prefixes.size()) storeHubInstall(*entry, {launchers::Method::wine}, hub.choice_prefixes[index], false);
    }
}

void Launcher::storeHubUninstall(const launchers::Entry& entry, launchers::Removal removal) {
    auto& hub = store_hub_;
    const std::string id(entry.id);
    if (removal == launchers::Removal::none || hub.jobs.contains(id)) return;
    auto cancel = std::make_shared<std::atomic_bool>(false);
    hub.jobs[id] = {Phase::installing, cancel, true};
    hub.notes.erase(id);
    const auto alive = alive_; const auto hwnd = hwnd_;
    const bool started = work_.start([alive, hwnd, cancel, id, entry = &entry, removal, backend_of = launcher_backend_] {
        const auto backend = backend_of ? backend_of() : launcher_install::systemBackend();
        const auto result = launcher_install::uninstall(*entry, removal, backend, [&] { return cancel->load() || !alive->load(); });
        auto message = std::make_unique<RemoteMessage>();
        message->run = [id, result](Launcher& app) {
            auto& hub = app.store_hub_;
            hub.jobs.erase(id);
            const auto* entry = launchers::find(id);
            const std::wstring name = entry ? std::wstring(entry->name) : std::wstring{};
            if (result.ok()) { hub.found.erase(id); app.showNotification(NotificationKind::download, tr(L"Odinstalowano"), name); }
            else if (result.error != launcher_install::Error::cancelled) {
                hub.notes[id] = tr(L"Nie udało się odinstalować.");
                app.showNotification(NotificationKind::error, name, tr(L"Nie udało się odinstalować."));
            }
            app.storeHubDetect();
            app.storeHubRefresh();
        };
        if (alive->load() && PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    });
    if (!started) hub.jobs.erase(id);
    else audio_.context();
    storeHubRefresh();
}

void Launcher::storeHubInstall(const launchers::Entry& entry, std::vector<launchers::Method> methods, std::filesystem::path prefix, bool new_prefix) {
    auto& hub = store_hub_;
    const std::string id(entry.id);
    if (hub.jobs.contains(id)) return;
    auto cancel = std::make_shared<std::atomic_bool>(false);
    hub.jobs[id] = {Phase::installing, cancel};
    hub.notes.erase(id); hub.handed.erase(id);
    const auto alive = alive_; const auto hwnd = hwnd_;
    const auto post = [alive, hwnd](std::function<void(Launcher&)> run) {
        auto message = std::make_unique<RemoteMessage>();
        message->run = std::move(run);
        if (alive->load() && PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    };
    const bool started = work_.start([post, alive, cancel, id, entry = &entry, methods = std::move(methods), prefix = std::move(prefix), new_prefix,
                                      backend_of = launcher_backend_, make_prefix = launcher_new_prefix_, config = userConfigDirectory()]() mutable {
        launcher_install::Request request{entry, std::move(methods), config, std::move(prefix)};
        if (new_prefix && make_prefix) request.prefix = make_prefix(std::wstring(entry->name));
#ifndef _WIN32
        else if (new_prefix) request.prefix = launch_options_store::newPrefix(std::wstring(entry->name), "default");
#endif
        // Remembered before it runs: the launcher is looked for in this prefix from now on.
        if (!request.prefix.empty()) launchers::rememberWinePrefix(config, id, request.prefix);
        const auto backend = backend_of ? backend_of() : launcher_install::systemBackend();
        const auto result = launcher_install::install(request, backend, [&] { return cancel->load() || !alive->load(); }, [&](Phase phase) {
            post([id, phase](Launcher& app) {
                if (const auto job = app.store_hub_.jobs.find(id); job != app.store_hub_.jobs.end()) { job->second.phase = phase; app.storeHubRefresh(); }
            });
        });
        post([id, result](Launcher& app) { app.storeHubInstalled(id, result); });
    });
    if (!started) hub.jobs.erase(id);
    else audio_.context();
    storeHubRefresh();
}

void Launcher::storeHubInstalled(const std::string& id, const launcher_install::Result& result) {
    auto& hub = store_hub_;
    hub.jobs.erase(id);
    const auto* entry = launchers::find(id);
    const std::wstring name = entry ? std::wstring(entry->name) : std::wstring{};
    using launcher_install::Error;
    if (result.ok() && result.handed_over) {
        // The vendor's installer has its own window now: the launcher is looked for until it is there.
        hub.handed.insert(id);
        hub.notes[id] = tr(L"Dokończ instalację w oknie instalatora.");
        hub.detect_at = GetTickCount64() + 4000;
        showNotification(NotificationKind::download, name, tr(L"Instalator jest otwarty: dokończ instalację w jego oknie."));
    } else if (result.ok()) {
        // Found by the detection below when it is really there (Wine installers report little).
        if (result.method != launchers::Method::wine) showNotification(NotificationKind::download, tr(L"Zainstalowano"), name, 0, {NoticeTarget::Action::history});
        else hub.handed.insert(id), hub.detect_at = GetTickCount64() + 1000;
    } else if (result.error != Error::cancelled) {
        const auto reason = result.error == Error::network ? tr(L"Nie udało się pobrać instalatora.") :
                            result.error == Error::signature ? tr(L"Instalator nie ma ważnego podpisu producenta: nie został uruchomiony.") :
                            result.error == Error::untrusted ? tr(L"Adres instalatora nie należy do producenta.") :
                            result.error == Error::unavailable ? tr(L"Na tym systemie nie ma czym go zainstalować.") :
                            result.error == Error::start ? tr(L"Nie udało się uruchomić instalatora.") : tr(L"Instalacja nie powiodła się.");
        hub.notes[id] = reason;
        showNotification(NotificationKind::error, name, reason);
    }
    storeHubDetect();
    storeHubRefresh();
}

// While an installer's own window is open the launcher is looked for every few seconds, on its tab.
void Launcher::pollStoreHub() {
    auto& hub = store_hub_;
    if (hub.query_at && GetTickCount64() >= hub.query_at) {
        hub.query_at = 0;
        if (storeHubPage() && plugin_page_.plugin == store_hub::promos_id && plugin_page_.query != hub.filter.query) promosCommand("search");
    }
    if (plugin_catalogue_.query_at && GetTickCount64() >= plugin_catalogue_.query_at) {
        plugin_catalogue_.query_at = 0;
        if (storeHubPage() && plugin_page_.plugin == store_hub::plugins_id && plugin_page_.query != plugin_catalogue_.query) pluginShopCommand("search", nullptr);
    }
    if (hub.handed.empty() || hub.detecting || !storeHubPage() || plugin_page_.plugin != store_hub::launchers_id) return;
    const auto now = GetTickCount64();
    if (now < hub.detect_at) return;
    hub.detect_at = now + 5000;
    storeHubDetect();
}

// A grid page's columns follow the room it is drawn in: the TV screen's column or the desktop sheet's.
std::pair<float, float> Launcher::storeHubRoom(bool desktop, bool posters, bool wide) const {
    if (desktop) {
        const auto view = renderer_.desktopViewport();
        const auto panel = desktop_ui::artworkSheet(view.width, view.height, desktopSheetDock()).panel();
        return {panel.right - panel.left - 48, posters ? 148.0f : wide ? 270.0f : 190.0f};
    }
    const auto view = drawerViewport();
    return {plugin_ui::Layout{view.width, view.height}.contentWidth(), posters ? 196.0f : wide ? 400.0f : plugin_ui::Page::tile_minimum};
}
void Launcher::arrangeStoreHub() {
    if (!plugin_page_.tiled || plugin_drawer_active_) return;
    const float before = plugin_page_.arranged_width;
    plugin_page_.compact = desktopStorePage();
    const auto [width, minimum] = storeHubRoom(plugin_page_.compact, plugin_page_.posters, plugin_page_.wide);
    plugin_page_.arrange(width, minimum);
    if (plugin_page_.arranged_width != before) requestStoreHubArt();
}

// The built-in tabs' pictures come through one loader (recomps.cpp): only those near the screen.
void Launcher::requestStoreHubArt() {
    if (plugin_page_.tiled && storeHubPage()) requestRecompArt();
}
