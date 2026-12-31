// What the plugins have for the player's games (src/plugins/badges.hpp): asked quietly after the start and when the library
// changes, kept in plugins/badges.json; a badge and a line on the game's page, and a notification for what is new.
#include "launcher.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <utility>

using namespace plugins::wire;

namespace {
std::string collectionId(const std::string& plugin, const plugins::badges::Collection& list) { return "plugin:" + plugin + '/' + list.id; }
constexpr uint64_t asked_again = 12 * 60 * 60 * 1000ull;
std::filesystem::path badgesFile() { return userConfigDirectory() / L"plugins" / L"badges.json"; }
}

void Launcher::loadPluginBadges() {
    if (std::exchange(plugin_badges_.loaded, true)) return;
    plugin_badges_.known = plugins::badges::read(file_io::readText(badgesFile(), 8 * 1024 * 1024));
}

std::vector<SteamCollection> Launcher::pluginCollections() const {
    std::vector<SteamCollection> out;
    if (!profileAllows(profiles::Action::plugins)) return out;
    for (const auto& provider : plugins_.contributions("badges"))
        if (const auto known = plugin_badges_.known.find(provider.plugin); known != plugin_badges_.known.end())
            for (const auto& list : known->second.collections) out.push_back({list.title, {}, collectionId(provider.plugin, list)});
    return out;
}

void Launcher::pluginCollectionMembers() { // After refreshSmartMembers: the shelves take both the same way.
    for (const auto& [plugin, known] : plugin_badges_.known)
        for (const auto& list : known.collections) smart_members_[collectionId(plugin, list)] = {list.games.begin(), list.games.end()};
}

wchar_t Launcher::pluginCollectionGlyph(const std::string& id) const {
    if (!id.starts_with("plugin:")) return 0;
    for (const auto& [plugin, known] : plugin_badges_.known)
        for (const auto& list : known.collections) if (collectionId(plugin, list) == id) return plugins::icons::find(list.icon);
    return 0;
}

std::wstring Launcher::pluginCollectionOwner(const std::string& id) const {
    if (!id.starts_with("plugin:")) return {};
    const auto* plugin = plugins_.find(id.substr(7, id.find('/') - 7));
    return plugin ? plugin->manifest.name.localized() : std::wstring(tr(L"Pluginy"));
}

// The games go along only as far as the plugin's contribution asks (`source`, `platform`). An unchanged library is not asked
// about again before `asked_again`, except after the plugin's own change (`force`).
void Launcher::refreshPluginBadges(bool force) {
    auto& state = plugin_badges_;
    if (plugins_busy_ || scanning_ || !profileAllows(profiles::Action::plugins)) return;
    const auto providers = plugins_.contributions("badges");
    if (providers.empty()) return;
    loadPluginBadges();
    for (const auto& provider : providers) {
        const auto* plugin = plugins_.find(provider.plugin);
        if (!plugin) continue;
        std::vector<const Game*> games;
        size_t mark = std::hash<std::string>{}(plugin->manifest.version) ^ std::hash<std::wstring>{}(std::wstring(i18n::localeName()));
        for (const auto& game : public_library_) if (game.visibility == GameVisibility::public_game && plugins::matches(provider.item, game)) {
            games.push_back(&game);
            mark = mark * 1099511628211ull ^ std::hash<std::string>{}(gameKey(game)) ^ std::hash<std::wstring>{}(game.name) << 1;
            if (plugin->manifest.sdk >= 4) mark = mark * 1099511628211ull ^ game.last_played; // Its lists may follow what was played.
        }
        auto& asked = state.asked[provider.plugin];
        const auto now = GetTickCount64();
        if (!force && asked.at && asked.mark == mark && now - asked.at < asked_again) continue;
        asked = {now, mark};
        if (games.empty()) continue;
        plugins::Job job; job.kind = plugins::Job::Kind::badges; job.plugin = provider.plugin; job.generation = ++state.generation;
        asked.generation = job.generation;
        job.value = object(); job.value.properties["command"] = string(provider.item.command);
        auto& library = job.value.properties["library"] = json::array();
        size_t bytes = 0;
        for (const auto* game : games) {
            auto encoded = plugins::gameJson(*game, plugin->manifest.sdk);
            if ((bytes += encoded.size()) > 1500 * 1024) break; // Room for the envelope, as pluginLibrary.
            if (auto value = json::parse(encoded)) library.elements.push_back(std::move(*value));
        }
        submitPlugin(std::move(job));
    }
}

// Quiet from end to end: no status, no error; what could not be asked today is asked another time.
void Launcher::receivePluginBadges(plugins::Result& message) {
    auto& state = plugin_badges_;
    const auto id = message.job.plugin;
    const auto* plugin = plugins_.find(id);
    if (!plugin || !plugin->enabled || !message.error.empty() || message.job.epoch != plugin_epoch_ || state.asked[id].generation != message.job.generation) return;
    if (message.response.get("requests")) {
        namespace requests = plugins::host_requests;
        auto job = std::move(message.job);
        job.value = std::move(message.asked);
        requests::Batch batch;
        try { batch = requests::parse(message.response, plugin->manifest); } catch (const std::exception&) { return; }
        if (++job.round > requests::max_rounds) return;
        const auto data = userConfigDirectory() / L"plugins" / L"data" / std::filesystem::path(id);
        runOnWorker([batch, data, transport = plugin_transport_] { return requests::perform(batch, data, transport); },
                    [job, state = batch.state](Launcher& app, std::optional<json::Value> responses) mutable {
            if (job.epoch != app.plugin_epoch_ || app.plugins_busy_ || app.plugin_badges_.asked[job.plugin].generation != job.generation) return;
            job.value.properties["responses"] = responses ? std::move(*responses) : json::array();
            job.value.properties["state"] = std::move(state);
            app.submitPlugin(std::move(job));
        });
        return;
    }
    auto badges = plugins::badges::parse(message.response);
    if (!badges) return;
    auto& known = state.known[id];
    const bool first = !known.asked;
    const auto previous = known.badges;
    const auto told = known.told.size();
    const auto lists = std::exchange(known.collections, plugin->manifest.sdk >= 4 ? plugins::badges::parseCollections(message.response) : std::vector<plugins::badges::Collection>{});
    const bool relisted = lists != known.collections;
    for (const auto& list : known.collections) // A new one is in the library; the home screen has it once the player says so.
        if (known.told.insert("collection:" + list.id).second && settings_.hidden_collections.insert(collectionId(id, list)).second) saveSettings();
    const auto news = plugins::badges::receive(known, std::move(*badges));
    if (first || relisted || known.badges != previous || known.told.size() != told) atomic_file::write(badgesFile(), plugins::badges::write(state.known));
    if (relisted) refreshRecentGames();
    InvalidateRect(hwnd_, nullptr, FALSE);
    if (news.empty() || !settings_.plugin_notices) return;
    const auto name = plugin->manifest.name.localized();
    if (news.size() > 1) {
        showNotification(NotificationKind::launch, name, std::wstring(tr(L"Nowe dodatki do Twoich gier: ")) + std::to_wstring(news.size()), 0, {NoticeTarget::Action::plugins});
        return;
    }
    const auto game = std::find_if(public_library_.begin(), public_library_.end(), [&](const auto& one) { return gameKey(one) == news[0]; });
    if (game == public_library_.end()) return;
    const auto& badge = known.badges[news[0]];
    showNotification(NotificationKind::launch, game->name, badge.tip.empty() ? badge.label : badge.tip, 0, {NoticeTarget::Action::details, news[0], account_});
}

std::vector<Launcher::PluginBadge> Launcher::pluginBadges(const Game& game) const {
    std::vector<PluginBadge> out;
    if (plugin_badges_.known.empty() || !profileAllows(profiles::Action::plugins)) return out;
    const auto key = gameKey(game);
    if (key.empty()) return out;
    for (const auto& provider : plugins_.contributions("badges", &game))
        if (const auto known = plugin_badges_.known.find(provider.plugin); known != plugin_badges_.known.end())
            if (const auto badge = known->second.badges.find(key); badge != known->second.badges.end()) out.push_back({provider.plugin, &badge->second});
    return out;
}

// Badges with a matching game command become buttons. The Backlog picker can also start an empty list.
std::vector<Launcher::PluginBadge> Launcher::pluginPills(const Game& game) const {
    auto pills = pluginBadges(game);
    const auto actions = plugins_.contributions("context", &game);
    std::erase_if(pills, [&](const PluginBadge& one) {
        return !one.badge->installed || std::none_of(actions.begin(), actions.end(), [&](const auto& action) { return action.plugin == one.plugin; });
    });
    if (screen_ == ScreenMode::details && game.visibility == GameVisibility::public_game &&
        profileAllows(profiles::Action::plugins) && !gameKey(game).empty()) {
        const auto backlog = std::find_if(actions.begin(), actions.end(), [](const auto& action) {
            return action.plugin == "launchme.backlog" && action.item.command == "state";
        });
        if (backlog != actions.end()) {
            // Keep the same slot when the first status arrives, without creating a badge in the library.
            const auto found = std::find_if(pills.begin(), pills.end(), [&](const PluginBadge& one) { return one.plugin == backlog->plugin; });
            if (found != pills.end()) std::rotate(pills.begin(), found, found + 1);
            else {
                static const plugins::badges::Badge unset{L"Backlog", {}, false, "bookmark"};
                pills.insert(pills.begin(), PluginBadge{backlog->plugin, &unset});
            }
        }
    }
    if (pills.size() > details_layout::max_pills) pills.resize(details_layout::max_pills);
    return pills;
}

void Launcher::openPluginBadge(const Game& game, const std::string& plugin) {
    for (const auto& action : plugins_.contributions("context", &game)) if (action.plugin == plugin) { pluginAction(action, game); return; }
}

// The line under the buttons: the recommended mods first, then what a plugin has and the game does not.
Launcher::DetailTip Launcher::detailTip(const Game& game) const {
    if (auto mods = modTip(game); !mods.empty()) {
        const auto& profile = mods_.scanned.at(gameKey(game)).profile;
        return {profile.format == emulator_mods::Format::pcsx2 ? tr(L"Łatki PCSX2") : tr(L"Polecane mody"), std::move(mods), {}};
    }
    if (!game.installed) return {};
    for (const auto& one : pluginBadges(game)) {
        if (one.badge->installed || library_state_.dismissed_mod_tips.contains("plugin:" + one.plugin + ":" + gameKey(game))) continue;
        const auto actions = plugins_.contributions("context", &game);
        if (std::none_of(actions.begin(), actions.end(), [&](const auto& action) { return action.plugin == one.plugin; })) continue;
        const auto* plugin = plugins_.find(one.plugin);
        return {plugin ? plugin->manifest.name.localized() : std::wstring{}, one.badge->tip.empty() ? one.badge->label : one.badge->tip, one.plugin};
    }
    return {};
}
