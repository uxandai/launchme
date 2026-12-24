// The phone app beyond games and the remote (docs/PHONE.md): Glance, screenshots, friends with Steam's chat, a game's
// achievements and the assistant. What needs the launcher's state is asked for on the UI thread; files and the
// network are read here, on the server's thread. A switched-off or not allowed part answers 403.
#include "phone_internal.hpp"
#include "launcher_internal.hpp"
#include "../artwork/cover_cache.hpp"
#include "../library/earned_achievements.hpp"
#include "../library/steam_achievements.hpp"
#include "../net/glance.hpp"
#include "../friends/friend_networks.hpp"
#include "../model/key_codec.hpp"
#include "../platform/file_io.hpp"
#include "../platform/hashing.hpp"
#include "../platform/unix_time.hpp"
#include "../store/steam_app_match.hpp"
#include "../ui/glance_view.hpp"

#include <algorithm>

using text_encoding::utf8Lenient;
using text_encoding::wideLenient;
using namespace phone;
namespace {
constexpr size_t most_shots = 400, most_message = 1000;
constexpr int64_t shots_kept = 30, friends_kept = 60, chat_kept = 4; // Seconds before they are read again.
constexpr float volume_step = 0.06f;
constexpr size_t most_picture = 48 * 1024 * 1024;

int64_t now() { return static_cast<int64_t>(unix_time::now()); }
uint64_t numberOf(std::string_view text) {
    uint64_t out = 0;
    if (text.empty() || text.size() > 20) return 0;
    for (const char c : text) { if (c < '0' || c > '9') return 0; out = out * 10 + static_cast<uint64_t>(c - '0'); }
    return out;
}

// ---- Glance ----
using GlanceAsk = Launcher::PhoneGlance;

std::optional<glance::Feed> glanceFeed(const Context& context, const std::atomic_bool& stopping, int section, const std::string& chip) {
    const auto asked = onUi<std::optional<GlanceAsk>>(context, stopping, [section](Launcher& app) { return app.phoneGlance(section); });
    if (!asked || !*asked) return std::nullopt;
    const auto& ask = **asked;
    const auto cache = userConfigDirectory() / L"glance", titles = userConfigDirectory() / L"metadata";
    HttpCancellation cancellation(stopping);
    switch (static_cast<glance::Section>(section)) {
    case glance::Section::owned:
        return glance::loadOwned(ask.games, ask.english, cache, false, ask.get, [&](const glance::OwnedGame& game) {
            return steamAppForTitle(game.title, titles, key_codec::encode(game.key), ask.get);
        });
    case glance::Section::upcoming: return glance::loadUpcoming(cache, false, ask.get, chip);
    case glance::Section::news: return glance::loadNews(ask.language, cache, false, ask.get, chip);
    default: return glance::loadSteam(ask.language, cache, false, ask.get);
    }
}

remote::Response glancePage(const Context& context, const remote::Request& request, const std::atomic_bool& stopping) {
    const auto section = static_cast<int>(numberOf(request.param("section")));
    if (section >= glance::section_count) return refuse(404);
    const auto feed = glanceFeed(context, stopping, section, request.param("chip"));
    if (!feed) return refuse(403);
    auto out = json::object();
    auto chips = json::array(), items = json::array();
    for (const auto& chip : feed->chips) {
        auto one = json::object();
        one.properties["id"] = json::string(chip.key); one.properties["name"] = text(glance_ui::chipLabel(chip));
        chips.elements.push_back(std::move(one));
    }
    for (const auto& item : feed->items) {
        if (!item.url.starts_with(L"https://")) continue;
        auto one = json::object();
        one.properties["title"] = text(item.title); one.properties["url"] = text(item.url); one.properties["source"] = text(item.source);
        one.properties["when"] = text(item.published ? glance_ui::ago(item.published, unix_time::now()) : item.release.raw);
        one.properties["summary"] = text(item.summary);
        items.elements.push_back(std::move(one));
    }
    out.properties["chips"] = std::move(chips); out.properties["chip"] = json::string(feed->chip);
    out.properties["items"] = std::move(items); out.properties["unavailable"] = flag(feed->unavailable);
    {
        // The pictures are asked for by their link: only of what was just shown.
        std::lock_guard lock(context.shelf->mutex);
        auto& shown = context.shelf->articles;
        if (shown.size() > 600) shown.clear();
        for (const auto& item : feed->items) shown.insert_or_assign(utf8Lenient(item.url), item);
    }
    return reply(200, out);
}

// ---- Screenshots ----
std::vector<screenshots::Entry> shots(const Context& context, const std::atomic_bool& stopping) {
    {
        std::lock_guard lock(context.shelf->mutex);
        if (now() - context.shelf->shots_read < shots_kept) return context.shelf->shots;
    }
    const auto options = onUi<std::optional<screenshots::ScanOptions>>(context, stopping, [](Launcher& app) { return app.phoneShotOptions(); });
    if (!options || !*options) return {};
    auto found = screenshots::scanAll(**options);
    std::erase_if(found, [](const screenshots::Entry& entry) { return entry.video; }); // Pictures: the page shows them as they are.
    // Only of games the phone may see.
    std::vector<std::string> keys;
    for (const auto& entry : found) if (keys.empty() || keys.back() != entry.game_key) keys.push_back(entry.game_key);
    const auto seen = onUi<std::vector<std::string>>(context, stopping, [keys](Launcher& app) { return app.phoneSeen(keys); }).value_or(std::vector<std::string>{});
    std::erase_if(found, [&](const screenshots::Entry& entry) { return std::find(seen.begin(), seen.end(), entry.game_key) == seen.end(); });
    if (found.size() > most_shots) found.resize(most_shots);
    std::lock_guard lock(context.shelf->mutex);
    context.shelf->shots = found; context.shelf->shots_read = now();
    return found;
}

remote::Response shotList(const Context& context, const std::atomic_bool& stopping) {
    if (!onUi<bool>(context, stopping, [](Launcher& app) { return app.settingsForPhone().phone_shots && app.profileAllows(profiles::Action::screenshots); }).value_or(false)) return refuse(403);
    auto out = json::object();
    auto list = json::array();
    for (const auto& entry : shots(context, stopping)) {
        auto one = json::object();
        one.properties["id"] = json::string(entry.id); one.properties["game"] = text(entry.game_name);
        one.properties["at"] = json::number(static_cast<double>(entry.captured_at));
        one.properties["w"] = json::number(entry.width); one.properties["h"] = json::number(entry.height);
        list.elements.push_back(std::move(one));
    }
    out.properties["shots"] = std::move(list);
    return reply(200, out);
}
}

std::optional<remote::Response> phone::more(const Context& context, const remote::Request& request, const json::Value& body, const std::atomic_bool& stopping) {
    if (request.path == "/api/live") return live(context, request, body, stopping);
    const auto& path = request.path;
    const bool post = request.method == "POST";
    using Json = std::optional<json::Value>;
    const auto ui = [&](std::function<Json(Launcher&)> work) {
        const auto result = onUi<Json>(context, stopping, [work = std::move(work)](Launcher& app) -> Json { return app.phoneAllowed() ? work(app) : Json{}; });
        return !result ? refuse(503) : !*result ? refuse(403) : reply(200, **result);
    };
    if (!post) {
        if (path == "/api/glance") return glancePage(context, request, stopping);
        if (path == "/api/picture/glance") {
            glance::Item item;
            {
                std::lock_guard lock(context.shelf->mutex);
                const auto found = context.shelf->articles.find(request.param("url"));
                if (found == context.shelf->articles.end()) return refuse(404);
                item = found->second;
            }
            const auto ask = onUi<std::optional<GlanceAsk>>(context, stopping, [](Launcher& app) { return app.phoneGlance(0); });
            if (!ask || !*ask) return refuse(403);
            const auto id = request.param("url");
            const auto name = hashing::bytesHex(hashing::Algorithm::sha256, {reinterpret_cast<const uint8_t*>(id.data()), id.size()}).substr(0, 24);
            HttpCancellation cancellation(stopping);
            return pictureReply(glance::thumbnail(item, userConfigDirectory() / L"glance" / L"phone" / (text_encoding::wide(name) + L".img"), (**ask).get, (**ask).english), "private, max-age=86400");
        }
        if (path == "/api/shots") return shotList(context, stopping);
        if (path == "/api/picture/shot") { // By its id among those listed: the phone never names a file.
            const auto id = request.param("id");
            for (const auto& entry : shots(context, stopping)) {
                if (entry.id != id) continue;
                const bool small_one = request.param("size") == "small" && !entry.thumbnail.empty();
                auto bytes = file_io::readBytes(small_one ? entry.thumbnail : entry.path, most_picture);
                if (bytes.empty()) bytes = file_io::readBytes(entry.path, most_picture);
                return pictureReply(bytes, "private, max-age=86400");
            }
            return refuse(404);
        }
        if (path == "/api/friends") return ui([](Launcher& app) { return app.phoneFriends(); });
        if (path == "/api/chat") return ui([id = numberOf(request.param("id"))](Launcher& app) { return app.phoneChat(id); });
        if (path == "/api/picture/friend") {
            const auto person = onUi<std::optional<FriendInfo>>(context, stopping, [id = numberOf(request.param("id"))](Launcher& app) { return app.phoneFriend(id); });
            if (!person || !*person) return refuse(404);
            return pictureReply(fetchFriendAvatar(**person, coverCacheDirectory().parent_path() / L"avatars", findSteamRoot()), "private, max-age=3600");
        }
        if (path == "/api/achievements") {
            struct Ask { uint32_t app_id = 0; uint64_t account = 0; SteamAchievements known; };
            const auto ask = onUi<std::optional<Ask>>(context, stopping, [id = request.param("id")](Launcher& app) -> std::optional<Ask> {
                const auto game = app.phoneGame(id);
                if (!game) return std::nullopt;
                Ask out;
                out.known = app.phoneKnownAchievements(*game, out.app_id, out.account);
                return out;
            });
            if (!ask || !*ask) return refuse(404);
            auto list = (*ask)->known;
            if (list.items.empty() && (*ask)->app_id) {
                const auto steam = findSteamRoot();
                list = readLocalAchievements(steam, (*ask)->account, (*ask)->app_id, utf8Lenient(i18n::steamLanguage()));
                if (list.items.empty()) list = readCachedAchievements(steam, (*ask)->account, (*ask)->app_id);
                earned::book().apply(earned::steamGame((*ask)->app_id), std::to_string((*ask)->account), list);
            }
            auto out = json::object();
            auto items = json::array();
            // What is left to do first, the likeliest first; hidden ones keep their secret.
            std::stable_sort(list.items.begin(), list.items.end(), [](const SteamAchievement& a, const SteamAchievement& b) {
                return a.achieved != b.achieved ? !a.achieved : a.achieved ? a.unlocked_at > b.unlocked_at : a.global_percent > b.global_percent;
            });
            for (const auto& item : list.items) {
                auto one = json::object();
                const bool secret = item.hidden && !item.achieved;
                one.properties["name"] = text(item.name); one.properties["about"] = text(secret ? std::wstring{} : item.description);
                one.properties["secret"] = flag(secret); one.properties["done"] = flag(item.achieved);
                if (item.global_percent >= 0) one.properties["share"] = json::number(std::round(item.global_percent * 10) / 10);
                items.elements.push_back(std::move(one));
            }
            out.properties["unlocked"] = json::number(list.unlocked); out.properties["total"] = json::number(list.total);
            out.properties["items"] = std::move(items);
            return reply(200, out);
        }
        if (path == "/api/her") return ui([](Launcher& app) -> Json {
            if (!app.phoneHer()) return std::nullopt;
            return json::parse(app.remoteState(), 4 * 1024 * 1024);
        });
        if (path == "/api/picture/her") return companionPicture(request);
        return std::nullopt;
    }
    if (path == "/api/chat") return ui([id = numberOf(fieldOf(body, "id")), words = wideLenient(fieldOf(body, "text"))](Launcher& app) -> Json { return ok(app.phoneSay(id, words)); });
    if (path == "/api/join-friend") return ui([id = numberOf(fieldOf(body, "id"))](Launcher& app) -> Json {
        return ok(app.phoneJoinFriend(id));
    });
    if (path == "/api/her") return ui([words = wideLenient(fieldOf(body, "text"))](Launcher& app) -> Json {
        if (!app.phoneHer() || words.size() > most_message) return std::nullopt;
        return json::parse(app.remoteSend(words), 64 * 1024);
    });
    if (path == "/api/her/restart") return ui([](Launcher& app) -> Json { return app.phoneHer() ? json::parse(app.remoteRestart(), 64 * 1024) : Json{}; });
    if (path == "/api/volume") { // A step of this computer's volume, up or down.
        const auto* step = body.get("step");
        if (!step || (step->numeric != 1 && step->numeric != -1)) return refuse(400);
        const auto audio = onUi<std::function<bool(float)>>(context, stopping, [](Launcher& app) { return app.phoneAllowed() && app.settingsForPhone().phone_remote && app.profileAllows(profiles::Action::volume) ? app.phone_volume_ : std::function<bool(float)>{}; });
        return !audio || !*audio ? refuse(403) : reply(200, ok((*audio)(static_cast<float>(step->numeric) * volume_step)));
    }
    if (path == "/api/shot") return ui([](Launcher& app) -> Json {
        if (!app.settingsForPhone().phone_shots || !app.profileAllows(profiles::Action::screenshots)) return std::nullopt;
        app.captureScreenshot();
        return ok(true);
    });
    return std::nullopt;
}

// ---- On the UI thread ----------------------------------------------------------------------------
bool Launcher::phoneHer() const { return settings_.companion && profileAllows(profiles::Action::companion); }

std::optional<Launcher::PhoneGlance> Launcher::phoneGlance(int section) const {
    if (!settings_.glance || !phoneAllowed()) return std::nullopt;
    PhoneGlance out;
    if (section == static_cast<int>(glance::Section::owned)) out.games = glanceGames();
    out.get = glance_get_; out.english = i18n::english(); out.language = i18n::language();
    return out;
}

std::optional<screenshots::ScanOptions> Launcher::phoneShotOptions() const {
    if (!phoneAllowed() || !settings_.phone_shots || !profileAllows(profiles::Action::screenshots)) return std::nullopt;
    return screenshotScanOptions();
}

std::vector<std::string> Launcher::phoneSeen(const std::vector<std::string>& keys) const {
    std::vector<std::string> out;
    for (const auto& key : keys) if (key.empty() ? currentProfile().kind != profiles::Kind::child : phoneGame(key).has_value()) out.push_back(key);
    return out;
}

SteamAchievements Launcher::phoneKnownAchievements(const Game& game, uint32_t& app_id, uint64_t& account) const {
    if (steamArtwork(game)) { app_id = game.app_id; account = account_; return {}; }
    if (const auto* local = localAchievements(game)) return local->list;
    if (const auto* known = pluginAchievements(game)) return known->list;
    return {};
}

std::optional<json::Value> Launcher::phoneFriends() {
    if (!settings_.phone_friends || !profileAllows(profiles::Action::friends)) return std::nullopt;
    const auto time = static_cast<int64_t>(unix_time::now());
    phone_.friends_until = time + 30; // Answers are for the phone too (friendsWanted).
    if (!friends_open_ && !device_popup_ && time >= phone_.friends_at) { phone_.friends_at = time + friends_kept; loadFriends(); }
    auto out = json::object();
    auto list = json::array();
    const bool chats = aurelia_active_ && aurelia_authenticated_ && profileAllows(profiles::Action::chat);
    for (const auto& person : friends_.friends) {
        auto one = json::object();
        one.properties["id"] = json::string(std::to_string(person.id)); one.properties["name"] = text(person.name);
        one.properties["game"] = text(person.game); one.properties["status"] = text(friend_networks::statusText(person));
        one.properties["on"] = flag(person.status > 0 || !person.game.empty());
        one.properties["chat"] = flag(chats && person.network == FriendNetwork::steam);
        one.properties["join"] = flag(friendJoinable(person));
        list.elements.push_back(std::move(one));
    }
    out.properties["friends"] = std::move(list); out.properties["why"] = text(friends_.error);
    return out;
}

std::optional<FriendInfo> Launcher::phoneFriend(uint64_t id) const {
    if (!id || !settings_.phone_friends || !profileAllows(profiles::Action::friends)) return std::nullopt;
    for (const auto& person : friends_.friends) if (person.id == id) return person;
    return std::nullopt;
}

bool Launcher::phoneJoinFriend(uint64_t id) {
    const auto person = phoneFriend(id);
    if (!person || !friendJoinable(*person)) return false;
    joinFriend(*person);
    return true;
}

// A conversation of the phone's own, beside whatever the drawer on the screen has open.
std::optional<json::Value> Launcher::phoneChat(uint64_t id) {
    const auto person = phoneFriend(id);
    if (!person || person->network != FriendNetwork::steam || !profileAllows(profiles::Action::chat) || !aurelia_active_ || !aurelia_authenticated_) return std::nullopt;
    auto& chat = phone_.chat;
    if (chat.id != id) chat = {id, {}, {}, 0, false};
    const auto time = static_cast<int64_t>(unix_time::now());
    if (!chat.busy && time - chat.read >= chat_kept) {
        chat.busy = true;
        aurelia::Request request{aurelia::Command::chat_history}; request.id = id;
        aureliaRequest(request, [id](Launcher& app, aurelia::Reply answer) {
            auto& chat = app.phone_.chat;
            if (chat.id != id) return;
            chat.busy = false; chat.read = static_cast<int64_t>(unix_time::now());
            if (auto history = answer.ok ? aurelia::chatHistory(answer.data) : std::nullopt) { chat.messages = std::move(*history); chat.why.clear(); }
            else chat.why = answer.error.empty() ? tr(L"Nieprawidłowa odpowiedź Aurelii") : answer.error;
        });
    }
    auto out = json::object();
    auto list = json::array();
    const size_t from = chat.messages.size() > 200 ? chat.messages.size() - 200 : 0;
    for (size_t i = from; i < chat.messages.size(); ++i) {
        auto one = json::object();
        one.properties["mine"] = flag(chat.messages[i].self); one.properties["text"] = text(chat.messages[i].text);
        one.properties["at"] = json::number(static_cast<double>(chat.messages[i].timestamp));
        list.elements.push_back(std::move(one));
    }
    out.properties["name"] = text(person->name); out.properties["status"] = text(friend_networks::statusText(*person));
    out.properties["messages"] = std::move(list); out.properties["why"] = text(chat.why);
    out.properties["loading"] = flag(chat.busy && !chat.read);
    return out;
}

bool Launcher::phoneSay(uint64_t id, const std::wstring& words) {
    if (words.empty() || words.size() > friend_chat::input_limit || words.find_first_not_of(L" \t\r\n") == words.npos || !phoneChat(id)) return false;
    aurelia::Request request{aurelia::Command::chat_send}; request.id = id; request.text = words;
    aureliaRequest(request, [id](Launcher& app, aurelia::Reply answer) {
        auto& chat = app.phone_.chat;
        if (chat.id != id) return;
        chat.read = 0; // Read again at once.
        if (!answer.ok || !aurelia::flag(answer.data, "sent")) chat.why = answer.error.empty() ? tr(L"Nie wysłano.") : answer.error;
    });
    return true;
}

// The system's default output, on the server's thread.
bool Launcher::stepSystemVolume(float by) {
#ifdef _WIN32
    const auto com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    struct Leave { bool on; ~Leave() { if (on) CoUninitialize(); } } leave{SUCCEEDED(com)};
#endif
    SystemAudio audio;
    VolumeLevel level;
    if (!audio.read(level)) return false;
    if (level.muted && by > 0) audio.setMuted(false);
    return audio.setVolume(std::clamp(level.level + by, 0.0f, 1.0f)).empty();
}
