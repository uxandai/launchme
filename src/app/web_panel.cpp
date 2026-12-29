// The full-screen browser and Discord (experimental) inside Launchme: Ustawienia → Integracje i AI. Both are pages of the
// web in windows of their own (src/ui/web_window.hpp), on the home and over a game. Discord is its official web client: it
// goes on hidden once it is left, so a call lasts behind a game, and the side panel shows what its page shows and presses
// its own buttons (src/net/discord_page.hpp). Windows only.
#include "launcher.hpp"
#include "launcher_internal.hpp"
#include "../net/http.hpp"
#include "../platform/unix_time.hpp"

#include <algorithm>
#include <cmath>

using drawer_page::Id;
using drawer_page::Kind;
using drawer_page::Page;
using drawer_page::Row;
using SettingId = settings_ui::Id;
using settings_ui::Control;

namespace {
constexpr uint64_t rests_after_ms = 10 * 60 * 1000; // Hidden, without a call and not kept: its memory is given back.
constexpr uint64_t starts_after_ms = 8000;
constexpr size_t chats_shown = 10, pages_kept = 24;

}

bool Launcher::webOffered() const {
#ifdef _WIN32
    return profileAllows(profiles::Action::browse_web);
#else
    return false;
#endif
}
bool Launcher::discordInside() const { return settings_.discord_web && webOffered(); }

bool Launcher::webOwns([[maybe_unused]] HWND window) const {
#ifdef _WIN32
    for (const auto* one : {web_.discord.get(), web_.browser.get()}) if (one && one->shown() && one->owns(window)) return true;
#endif
    return false;
}

bool Launcher::discordDocked() const { return web_.docked && discordInside() && profileDocked() && !profile_.open && !friends_open_; }

void Launcher::followWindow() {
#ifdef _WIN32
    dockDiscord();
#endif
}

void Launcher::discordUndock() {
    if (!web_.docked) return;
    web_.docked = false;
    web_.quiet_at = GetTickCount64();
#ifdef _WIN32
    if (web_.discord) web_.discord->hide();
#endif
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

std::vector<web_address::Bookmark> Launcher::webPages() const { return settings_.web_pages_own ? settings_.web_pages : web_address::suggested(); }

#ifdef _WIN32
WebWindow::Options Launcher::webOptions(WebWindow::Kind kind) {
    WebWindow::Options options;
    options.kind = kind;
    options.light = renderer_.light();
    options.placement = !desktop_mode_ || gameOverlayOpen() ? WebWindow::Placement::whole :
                        kind == WebWindow::Kind::discord ? WebWindow::Placement::docked : WebWindow::Placement::window;
    const auto accent = desktop_mode_ ? settings_.desktop_accent_rgb : settings_.ui_accent_rgb;
    options.accent = options.light && (accent & 0xffffff) == 0xeeeeee ? 0x17181b : accent;
    options.left = [this] { webLeft(); };
    options.external = [this](const std::wstring& url, bool system) {
        if (!system && !desktop_mode_ && discordShown()) { openWebBrowser(url); return; }
        if (execute_(hwnd_, GameAction{url, {}, {}, ActionKind::open_client}) <= 32)
            showNotification(NotificationKind::error, tr(L"Nie można otworzyć strony"), url);
    };
    if (kind == WebWindow::Kind::discord) {
        options.page = [this](const std::string& json) { discordRead(json); };
        options.notice = [this](const std::wstring& title, const std::wstring& body) {
            if (showNotification(NotificationKind::launch, title, body, 0, {NoticeTarget::Action::history})) notifications_.back().discord = Notification::Discord::message;
        };
        return options;
    }
    options.engine = settings_.browser_search;
    options.start = [this, accent = options.accent, light = options.light] { return web_address::startPage(webPages(), web_address::engine(settings_.browser_search), accent, light); };
    options.kept = [this](const std::wstring& url) {
        const auto pages = webPages();
        return std::any_of(pages.begin(), pages.end(), [&](const auto& page) { return page.url == url; });
    };
    options.keep = [this](const std::wstring& url, const std::wstring& title) { webKeep(url, title); };
    return options;
}

// Its links open in Launchme's browser in Tryb TV, where there is a pad and no other window.
bool Launcher::discordShown() const { return web_.discord && web_.discord->shown(); }

void Launcher::dockDiscord() {
    if (!web_.docked || IsIconic(hwnd_)) return; // Minimized, it goes and comes back with its owner.
    if (!discordDocked() || !web_.discord || !web_.discord->isOpen()) { discordUndock(); return; }
    // What opens over the library stands above the page too: the page steps aside meanwhile.
    if (!IsWindowVisible(hwnd_) || topModal() != Modal::none || desktop_menu_ || desktop_downloads_open_ || desktop_quick_.open || desktop_meta_.open || keyboard_.open || menu_open_ ||
        gameOverlayOpen() || pending_launch_) { web_.discord->hide(); return; }
    const auto dock = desktopDock();
    const float scale = desktopScale(), edge = 8;
    const float bottom = dock.bottom - (musicDesktopBarShown() ? desktop_ui::player_bar_height : 0.0f);
    POINT corner{};
    ClientToScreen(hwnd_, &corner);
    const auto px = [&](float units) { return static_cast<LONG>(std::lround(units * scale)); };
    web_.discord->dock(hwnd_, {corner.x + px(dock.left + edge), corner.y + px(dock.top), corner.x + px(dock.right - edge), corner.y + px(bottom - edge)});
}

void Launcher::webFront(WebWindow& window) {
    noteUserInput(); cancelEnterHold(); cancelTabHold();
    if (overlay_target_) {
        web_.game = overlay_target_;
        overlay_pause_.reset(); // Held in front, the game would not let the focus go.
        overlay_backend_.focus(window.handle());
        closeGameOverlay(false);
    }
    overlay_backend_.focus(window.handle());
}
#endif

void Launcher::webKeep(const std::wstring& url, const std::wstring& title) {
    auto pages = webPages();
    const auto found = std::find_if(pages.begin(), pages.end(), [&](const auto& page) { return page.url == url; });
    if (found != pages.end()) pages.erase(found);
    else {
        if (pages.size() >= pages_kept) pages.erase(pages.begin());
        auto name = title.empty() ? web_address::site(url) : title.substr(0, 80);
        std::replace_if(name.begin(), name.end(), [](wchar_t c) { return c < L' '; }, L' ');
        pages.push_back({url, std::move(name)});
    }
    settings_.web_pages = std::move(pages);
    settings_.web_pages_own = true;
    settings_dirty_ = true; settings_save_failed_ = false; settings_edited_ = std::chrono::steady_clock::now();
}

void Launcher::openWebBrowser([[maybe_unused]] const std::wstring& url) {
#ifdef _WIN32
    if (!profileMay(profiles::Action::browse_web)) return;
    if (browse_) { browse_(url); return; }
#ifdef LAUNCHME_UI_TEST
    if (web_.test_page.empty()) return;
#endif
    if (!web_.browser) web_.browser = std::make_unique<WebWindow>();
    auto& window = *web_.browser;
#ifdef LAUNCHME_UI_TEST
    window.testPage(web_.test_page);
#endif
    if (!window.open(hwnd_, url, profileDirectory() / L"web", webOptions(WebWindow::Kind::browser))) {
        showNotification(NotificationKind::error, tr(L"Nie można otworzyć przeglądarki."), L"WebView2");
        return;
    }
    webFront(window);
#endif
}

// `hidden`: its page works, no window yet.
void Launcher::openWebDiscord([[maybe_unused]] bool hidden) {
#ifdef _WIN32
    if (!discordInside()) return;
#ifdef LAUNCHME_UI_TEST
    if (web_.test_page.empty()) return;
#endif
    if (!web_.discord) web_.discord = std::make_unique<WebWindow>();
    auto& window = *web_.discord;
    web_.quiet_at = GetTickCount64();
    if (hidden && window.isOpen()) return;
#ifdef LAUNCHME_UI_TEST
    window.testPage(web_.test_page);
#endif
    if (!window.isOpen()) web_.page = {};
    const auto options = webOptions(WebWindow::Kind::discord);
    const bool docked = !hidden && options.placement == WebWindow::Placement::docked;
    if (!window.open(hwnd_, discord_page::home, profileDirectory() / L"discord-web", options, hidden || docked)) {
        if (!hidden) showNotification(NotificationKind::error, tr(L"Nie można otworzyć Discorda"), L"WebView2");
        return;
    }
    if (docked) { // As Znajomi: a page beside the sidebar, whatever page stood there.
        if (profile_.open) closeProfile();
        if (friends_open_) closeFriends();
        if (desktopSheet()) desktopLeavePage();
        desktopCloseMenu();
        web_.docked = true;
        dockDiscord();
        InvalidateRect(hwnd_, nullptr, FALSE);
        if (!window.shown()) return;
    }
    if (!hidden) webFront(window);
#endif
}

void Launcher::webLeft() {
    web_.docked = false;
    web_.left_at = GetTickCount64();
    web_.quiet_at = web_.left_at;
    noteUserInput();
#ifdef _WIN32
    if (discordShown()) { overlay_backend_.focus(web_.discord->handle()); return; } // A link of a conversation: back to it.
#endif
    const auto game = std::exchange(web_.game, std::nullopt);
    if (game && overlay_backend_.valid(*game)) { overlay_backend_.focus(game->window); return; }
    if (!closing_ && hwnd_ && !in_tray_) bringToFront();
    if (drawerPageOpen() && drawer_page_.page == Page::discord) drawerPageBuild();
    if (settingsOpen()) buildSettingsRows();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::webClose() {
#ifdef _WIN32
    web_.discord.reset();
    web_.browser.reset();
#endif
    web_.page = {};
    web_.docked = false;
    web_.game.reset();
}

// The pad belongs to the window in front; true: it took it.
bool Launcher::webPad([[maybe_unused]] const PadReading& state, [[maybe_unused]] uint64_t now) {
#ifdef _WIN32
    const HWND front = overlay_backend_.foreground();
    for (auto* one : {web_.discord.get(), web_.browser.get()}) {
        // Docked, the launcher's own window in front is as good: the library under the page takes nothing.
        if (!one || !one->shown() || (!one->owns(front) && !(front == hwnd_ && one == web_.discord.get() && discordDocked()))) continue;
        if (state.buttons || std::max({std::abs(static_cast<int>(state.x)), std::abs(static_cast<int>(state.y)), std::abs(static_cast<int>(state.rx)), std::abs(static_cast<int>(state.ry))}) > 6000)
            last_input_ = std::chrono::steady_clock::now(); // The pads are read at the full rate while the pointer moves.
        one->pad(state, now);
        return true;
    }
#endif
    return false;
}

void Launcher::tickWeb() {
#ifdef _WIN32
    dockDiscord();
    if (!runtime_started_) return;
    const auto now = GetTickCount64();
    if (!discordInside()) {
        if (web_.discord) { web_.discord.reset(); web_.page = {}; }
        return;
    }
    if (!web_.start_at) web_.start_at = now + starts_after_ms;
    if (settings_.discord_web_start && !web_.discord && now >= web_.start_at) openWebDiscord(true);
    if (!web_.discord || !web_.discord->isOpen()) return;
    const bool looked = web_.discord->shown() || (drawerPageOpen() && drawer_page_.page == Page::discord);
    const bool busy = web_.page.voice || web_.page.caller;
    if (looked || busy) web_.quiet_at = now;
    web_.discord->sampleEvery(looked || busy ? 1000 : 3000);
    if (!settings_.discord_web_start && now - web_.quiet_at > rests_after_ms) { web_.discord.reset(); web_.page = {}; }
#endif
}

// What friends on Discord may see: the game started last, while it runs. Nothing for one that is hidden, excluded or
// private, here or on Steam, also when it became so while it runs; an older game in play does not stand in for it.
std::optional<discord_presence::Activity> Launcher::presenceActivity() const {
    if (!settings_.discord_presence) return std::nullopt;
    const std::pair<const std::string, GameSession>* latest = nullptr;
    for (const auto& one : game_sessions_)
        if (one.second.running() && !one.second.frozen() && (!latest || one.second.startedAt() > latest->second.startedAt())) latest = &one;
    if (!latest) return std::nullopt;
    Game game;
    {
        std::lock_guard lock(game_activity_jobs_->mutex);
        const auto tracked = game_activity_jobs_->active.find(latest->first);
        if (tracked == game_activity_jobs_->active.end()) return std::nullopt;
        game = tracked->second.game;
    }
    if (game.name.empty() || game.visibility != GameVisibility::public_game || locallyHidden(game) || hiddenInSteam(game) || excludedGame(game) || privateInSteam(game)) return std::nullopt;
    const uint64_t now = GetTickCount64(), since = latest->second.startedAt();
    return discord_presence::Activity{text_encoding::utf8Lenient(game.name), static_cast<int64_t>(unix_time::now()) - static_cast<int64_t>((now > since ? now - since : 0) / 1000)};
}

void Launcher::tickPresence() {
    if (!runtime_started_) return;
    if (!settings_.discord_presence || web_.presence_application.empty()) { web_.presence.reset(); web_.presence_shown.reset(); return; }
    const auto now = GetTickCount64();
    if (now < web_.presence_next) return;
    web_.presence_next = now + 1000;
    auto activity = presenceActivity();
    if (!web_.presence) {
        if (!activity) return;
        web_.presence = std::make_unique<discord_presence::Presence>(web_.presence_application);
    }
    // The start is worked out again on every look: a second's rounding is no news.
    if (activity && web_.presence_shown && activity->game == web_.presence_shown->game && std::abs(activity->started - web_.presence_shown->started) <= 2) return;
    web_.presence_shown = activity;
    web_.presence->show(std::move(activity));
}

void Launcher::discordRead(const std::string& json) {
    auto next = discord_page::parse(json);
    if (!next) return;
    const bool rings = next->caller && next->caller != web_.page.caller;
    if (next->page == discord_page::Page::login && !settings_.discord_channels.empty()) { settings_.discord_channels.clear(); settingsChanged(); } // Signed out: nobody's channels.
    if (next->page == discord_page::Page::app && next->chats.empty()) { // A server's page stands in their place: the last ones stay.
        next->chats = std::move(web_.page.chats);
        if (!next->unread) for (auto& chat : next->chats) chat.unread = 0;
    }
    if (next->here) {
        auto& last = settings_.discord_channels;
        if (last.empty() || last.front() != *next->here) {
            std::erase_if(last, [&](const auto& one) { return one.id == next->here->id; });
            last.insert(last.begin(), *next->here);
            if (last.size() > AppSettings::discord_channels_kept) last.resize(AppSettings::discord_channels_kept);
            settingsChanged();
        }
    }
    web_.page = std::move(*next);
#ifdef _WIN32
    if (rings && !(web_.discord && web_.discord->shown())) discordRings(*web_.page.caller);
#endif
    if (!web_.page.caller) std::erase_if(notifications_, [](const Notification& notice) { return notice.discord == Notification::Discord::call; }); // Answered elsewhere, or given up.
    if (friends_open_) {
        if (drawerPageOpen() && drawer_page_.page == Page::discord) drawerPageBuild();
        panelRepaint();
    }
}

void Launcher::discordRings(const std::wstring& caller) {
    std::erase_if(notifications_, [](const Notification& notice) { return notice.discord == Notification::Discord::call; });
    if (!showNotification(NotificationKind::launch, caller, tr(L"Dzwoni na Discordzie"), 0, {NoticeTarget::Action::history})) return; // Nie przeszkadzać.
    auto notice = std::move(notifications_.back());
    notifications_.pop_back();
    notice.discord = Notification::Discord::call;
    notifications_.push_front(std::move(notice)); // It rings now; the others wait.
    if (windowWatched() || gameOverlayOpen()) return;
    // The launcher is behind: a card over what is in front. The pad and the clicks stay the game's; its panel opens on the call.
    AchievementToast card;
    card.heading = tr(L"Dzwoni na Discordzie");
    card.name = caller;
    card.description = anyActiveSession() ? tr(L"Otwórz panel nad grą, aby odebrać.") : tr(L"Otwórz Launchme, aby odebrać.");
    achievement_toasts_.push_front(std::move(card));
    if (!toast_visible_) showNextAchievementToast();
}

bool Launcher::noticeOffers() const { return !notifications_.empty() && notifications_.front().discord != Notification::Discord::none; }

bool Launcher::noticePress(int button) {
    if (notifications_.empty() || button < 0 || button >= notifications_.front().buttons()) return false;
    const auto kind = notifications_.front().discord;
    if (kind == Notification::Discord::none) return undoLast();
    notifications_.pop_front();
    if (kind == Notification::Discord::message) openWebDiscord();
    else {
        Row row;
        row.id = button == 0 ? Id::discord_answer : Id::discord_decline;
        discordAccept(row);
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

// One line for its widget: the call, else what waits to be read.
std::wstring Launcher::discordLine() const {
    const auto& page = web_.page;
    if (page.caller) return tr(L"Dzwoni: ") + *page.caller;
    if (page.voice) return page.voice->channel.empty() ? std::wstring(tr(L"W rozmowie")) : page.voice->channel;
    if (page.unread > 0) return tr(L"Nieprzeczytane: ") + std::to_wstring(page.unread);
    return tr(L"Otwórz");
}

// ---- The panel's section -------------------------------------------------------------------------------------

// A row's picture: what is known of it now; the others are asked for together, once each.
void Launcher::discordPictures(std::vector<Row>& rows, const std::vector<std::wstring>& addresses) {
    auto& known = web_.pictures;
    std::vector<std::wstring> asked;
    for (size_t i = 0; i < rows.size(); ++i) {
        if (rows[i].kind != Kind::person || addresses[i].empty()) continue;
        if (const auto found = known.find(addresses[i]); found == known.end()) { if (std::find(asked.begin(), asked.end(), addresses[i]) == asked.end()) asked.push_back(addresses[i]); }
        else if (found->second) rows[i].images = {found->second};
    }
#ifdef LAUNCHME_UI_TEST
    if (!fetch_discord_picture_) return;
#endif
    if (asked.empty()) return;
    if (known.size() > 96) std::erase_if(known, [&](const auto& one) { return std::find(addresses.begin(), addresses.end(), one.first) == addresses.end(); });
    for (const auto& address : asked) known[address] = nullptr;
    work_.start([alive = alive_, hwnd = hwnd_, asked = std::move(asked), fetch = fetch_discord_picture_] {
        std::map<std::wstring, std::shared_ptr<const std::vector<uint8_t>>> found;
        for (const auto& address : asked) {
            if (!alive->load()) return;
            std::vector<uint8_t> bytes;
            if (fetch) bytes = fetch(address);
            else if (auto reply = httpGet(address, {}, 1024 * 1024); reply.status == 200) bytes.assign(reply.body.begin(), reply.body.end());
            if (!bytes.empty()) found[address] = std::make_shared<const std::vector<uint8_t>>(std::move(bytes));
        }
        if (found.empty()) return;
        auto message = std::make_unique<RemoteMessage>();
        message->run = [found = std::move(found)](Launcher& app) {
            for (const auto& [address, bytes] : found) app.web_.pictures[address] = bytes;
            if (app.drawerPageOpen() && app.drawer_page_.page == Page::discord) { app.drawerPageBuild(); app.panelRepaint(); }
        };
        if (PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    });
}

void Launcher::discordRows(std::vector<Row>& rows) {
    const auto add = [&](Id id, Kind kind, std::wstring title, std::wstring line = {}) -> Row& {
        Row row; row.id = id; row.kind = kind; row.title = std::move(title); row.text = std::move(line);
        rows.push_back(std::move(row));
        return rows.back();
    };
    const auto heading = [&](const wchar_t* words) { auto& row = add(Id::note, Kind::note, {}, words); row.compact = row.apart = true; };
    const auto tools = [&](std::initializer_list<std::tuple<Id, wchar_t, const wchar_t*>> buttons) {
        auto& row = add(Id::tools, Kind::tools, {});
        for (const auto& [id, icon, words] : buttons) { row.actions.push_back(id); row.icons.push_back(icon); row.options.emplace_back(words); }
        row.chosen = std::clamp(panel_.tool, 0, static_cast<int>(row.actions.size()) - 1);
    };
    const auto opener = [&] { auto& row = add(Id::discord_open, Kind::action, tr(L"Otwórz Discorda")); row.icon = 0xE8BD; row.key = L"app:discord"; };
    const auto& page = web_.page;
#ifdef _WIN32
    const auto status = web_.discord ? web_.discord->status() : WebWindow::Status::closed;
    if (status == WebWindow::Status::missing_runtime || status == WebWindow::Status::failed) {
        add(Id::note, Kind::note, {}, tr(L"Discord się nie uruchomił. Otwórz go, aby zobaczyć, czego brakuje.")).lines = 2;
        opener();
        return;
    }
#endif
    if (page.page == discord_page::Page::login) {
        add(Id::note, Kind::note, {}, tr(L"Zaloguj się raz w oknie Discorda: kodem QR z telefonu albo hasłem. Launchme nie odczytuje hasła.")).lines = 3;
        add(Id::discord_open, Kind::action, tr(L"Zaloguj się")).icon = 0xE77B;
        return;
    }
    if (page.page == discord_page::Page::asking) {
        add(Id::note, Kind::note, {}, tr(L"Discord czeka na odpowiedź w swoim oknie.")).lines = 2;
        opener();
        return;
    }
    if (page.page == discord_page::Page::loading) {
        add(Id::note, Kind::note, {}, tr(L"Łączenie z Discordem…"));
        opener();
        return;
    }
    if (page.caller) {
        auto& row = add(Id::note, Kind::note, {}, tr(L"Dzwoni: ") + *page.caller);
        row.compact = true;
        tools({{Id::discord_answer, 0xE717, tr(L"Przyjmij")}, {Id::discord_decline, 0xE711, tr(L"Odrzuć")}});
    }
    if (page.voice) {
        auto& row = add(Id::note, Kind::note, {}, page.voice->channel.empty() ? std::wstring(tr(L"W rozmowie")) : tr(L"W rozmowie: ") + page.voice->channel);
        row.compact = true; row.apart = page.caller.has_value();
        tools({{Id::discord_microphone, page.muted ? wchar_t{0xF781} : wchar_t{0xE720}, page.muted ? tr(L"Włącz mikrofon") : tr(L"Wycisz")},
               {Id::discord_sound, page.deafened ? wchar_t{0xE74F} : wchar_t{0xE7F6}, page.deafened ? tr(L"Włącz dźwięk") : tr(L"Bez dźwięku")},
               {Id::discord_leave, 0xE711, tr(L"Rozłącz")}});
    }
    opener();
    rows.back().apart = page.caller || page.voice;
    std::vector<std::wstring> addresses(rows.size());
    const auto person = [&](Id id, const std::wstring& name, std::wstring line, std::string key, const std::wstring& picture) -> Row& {
        addresses.resize(rows.size());
        addresses.push_back(discord_page::thumbnail(picture));
        auto& row = add(id, Kind::person, name, std::move(line));
        row.key = text_encoding::wide(key);
        return row;
    };
    if (!settings_.discord_channels.empty()) {
        heading(tr(L"Ostatnie kanały"));
        for (const auto& one : settings_.discord_channels) person(Id::discord_channel, L"#" + one.name, one.place, one.server + '/' + one.id, one.icon);
    }
    if (!page.chats.empty()) {
        heading(tr(L"Rozmowy"));
        for (size_t i = 0; i < std::min(page.chats.size(), chats_shown); ++i) {
            const auto& chat = page.chats[i];
            person(Id::discord_chat, chat.name, chat.unread > 0 ? tr(L"Nieprzeczytane: ") + std::to_wstring(chat.unread) : chat.line, chat.id, chat.avatar).value = chat.unread;
        }
    }
    addresses.resize(rows.size());
    discordPictures(rows, addresses);
}

bool Launcher::discordAccept(const Row& row) {
    using discord_page::Press;
    const auto press = [&](Press what) {
#ifdef _WIN32
        if (web_.discord) web_.discord->run(discord_page::press(what), [this, alive = alive_](std::string done) {
            if (alive->load() && done != "true") navigationBoundary(); // Its page has no such button now.
        });
#else
        (void)what;
#endif
        // Shown at once; the next reading of the page confirms it.
        if (what == Press::microphone) web_.page.muted = !web_.page.muted;
        else if (what == Press::sound) web_.page.deafened = !web_.page.deafened;
        else { web_.page.caller.reset(); if (what == Press::leave) web_.page.voice.reset(); }
        audio_.context(); drawerPageRepaint();
        return true;
    };
    const auto open = [&](const std::wstring& script) {
#ifdef _WIN32
        if (web_.discord && !script.empty()) web_.discord->run(script);
#else
        (void)script;
#endif
        audio_.context();
        openWebDiscord();
        return true;
    };
    switch (row.id) {
    case Id::discord_open: return open({});
    case Id::discord_chat: return open(discord_page::openChat(text_encoding::utf8(row.key)));
    case Id::discord_channel: {
        const auto both = text_encoding::utf8(row.key);
        const auto cut = both.find('/');
        return open(cut == both.npos ? std::wstring{} : discord_page::openChannel(both.substr(0, cut), both.substr(cut + 1)));
    }
    case Id::discord_microphone: return press(Press::microphone);
    case Id::discord_sound: return press(Press::sound);
    case Id::discord_leave: return press(Press::leave);
    case Id::discord_answer: return press(Press::answer);
    case Id::discord_decline: return press(Press::decline);
    default: return false;
    }
}

// ---- Settings ------------------------------------------------------------------------------------------------

bool Launcher::browserTile() const {
    return std::any_of(settings_.widget_layout.begin(), settings_.widget_layout.end(), [](const auto& p) { return p.id == "browser" && !p.hidden; });
}

void Launcher::discordSettingsRows(const std::function<void(settings_ui::Row)>& add) {
    if (webOffered()) {
        settings_ui::Row on{SettingId::discord_web, Control::toggle, tr(L"Discord w Launchme"),
             tr(L"Oficjalny Discord w wersji przeglądarkowej: rozmowy głosowe i wiadomości z panelu, także w trakcie gry. Bez udostępniania ekranu."), {}, settings_.discord_web};
        on.badge = tr(L"Eksperymentalne"); on.lines = 3;
        add(std::move(on));
        if (settings_.discord_web) {
            add({SettingId::discord_web_open, Control::action, tr(L"Okno Discorda"),
                 web_.page.page == discord_page::Page::app ? tr(L"Po wyjściu z okna rozmowa trwa dalej.") : tr(L"Zaloguj się kodem QR z telefonu albo hasłem. Launchme nie odczytuje hasła."), tr(L"Otwórz")});
            add({SettingId::discord_web_start, Control::toggle, tr(L"Uruchamiaj razem z Launchme"),
                 tr(L"Powiadomienia i połączenia od razu. Zajmuje kilkaset MB pamięci."), {}, settings_.discord_web_start});
        }
    }
    if (!web_.presence_application.empty()) {
        settings_ui::Row status{SettingId::discord_presence, Control::toggle, tr(L"Status gry w Discordzie"),
             tr(L"Znajomi widzą, w co grasz, gdy program Discord jest włączony. Gry ukryte i prywatne nie są wysyłane, ale Discord może wykryć je sam."), {}, settings_.discord_presence};
        status.lines = 3;
        add(std::move(status));
    }
    // The Widżety's Discord tile: Discord's own client, or another one picked here (Vesktop, Legcord…).
    settings_ui::Row program{SettingId::discord_program, Control::action, tr(L"Discord w Widżetach"),
         settings_.discord_program.empty() ? std::wstring(tr(L"Domyślny Discord lub inny klient (np. Vesktop, Legcord)."))
                                           : tr(L"Kafel otwiera: ") + settings_.discord_program.wstring(),
         settings_.discord_program.empty() ? tr(L"Wybierz program") : tr(L"Zmień")};
    if (discordInside()) program.description = tr(L"Kafel otwiera teraz Discorda w Launchme. Osobny program wróci po wyłączeniu integracji.");
    if (webOffered()) program.section = tr(L"Osobny program");
    add(std::move(program));
    if (!settings_.discord_program.empty())
        add({SettingId::discord_program_reset, Control::action, tr(L"Discord w Widżetach: zwykły Discord"),
             tr(L"Kafel znów otwiera Discorda, PTB lub Canary."), tr(L"Przywróć")});
}

void Launcher::browserSettingsRows(const std::function<void(settings_ui::Row)>& add) {
    add({SettingId::web_open, Control::action, tr(L"Otwórz przeglądarkę"),
         tr(L"Na cały ekran, z padem: lewa gałka rusza wskaźnikiem, prawa przewija, X otwiera klawiaturę."), tr(L"Otwórz")});
    settings_ui::Row search{SettingId::web_search, Control::choice, tr(L"Wyszukiwarka"), tr(L"Dla słów wpisanych w pasku adresu.")};
    for (size_t i = 0; i < web_address::engines.size(); ++i) {
        search.choices.push_back({web_address::engines[i].name});
        if (settings_.browser_search == web_address::engines[i].id) search.choice = static_cast<int>(i);
    }
    search.value = search.choices[static_cast<size_t>(search.choice)].label;
    add(std::move(search));
    add({SettingId::web_tile, Control::toggle, tr(L"Kafel w Widżetach"), tr(L"Przeglądarka w prawym panelu, także nad grą."), {}, browserTile()});
    if (settings_.web_pages_own)
        add({SettingId::web_pages_reset, Control::action, tr(L"Strony na start"), tr(L"Przywraca polecane strony i usuwa Twoje zakładki."), tr(L"Przywróć")});
}

bool Launcher::webSetting(const settings_ui::Row& row) {
    switch (row.id) {
    case SettingId::discord_web:
        settings_.discord_web = !settings_.discord_web;
        if (!settings_.discord_web && drawer_page_.page == Page::discord) closeDrawerPage();
        break;
    case SettingId::discord_web_start: settings_.discord_web_start = !settings_.discord_web_start; break;
    case SettingId::discord_presence: settings_.discord_presence = !settings_.discord_presence; break;
    case SettingId::discord_web_open: openWebDiscord(); return true;
    case SettingId::web_open: openWebBrowser(); return true;
    case SettingId::web_tile: {
        auto& saved = settings_.widget_layout;
        const bool on = !browserTile();
        const auto found = std::find_if(saved.begin(), saved.end(), [](const auto& p) { return p.id == "browser"; });
        if (found != saved.end()) found->hidden = !on;
        else {
            // After the tiles that stand first by themselves: an icon before them would leave a hole.
            for (const char* id : {"steam", "discord", "perf", "battery"})
                if (std::none_of(saved.begin(), saved.end(), [&](const auto& p) { return p.id == id; })) saved.push_back({id, widgets::Size::square});
            saved.push_back({"browser", widgets::Size::icon, !on});
        }
        break;
    }
    case SettingId::web_search:
        settings_.browser_search = web_address::engines[static_cast<size_t>(std::clamp(settings_state_.choice, 0, static_cast<int>(web_address::engines.size()) - 1))].id;
        settings_state_.editing = false;
        settingsChanged();
        return true;
    case SettingId::web_pages_reset:
        settings_.web_pages.clear(); settings_.web_pages_own = false;
        settings_state_.selected[settings_state_.category] = std::max(0, settings_state_.row() - 1); // Its row is gone.
        break;
    default: return false;
    }
    settingsChanged();
    audio_.context();
    return true;
}
