// Ustawienia → Profile: who uses this Launchme, how they sign in, and what a child may do
// (src/platform/profiles.hpp).
#include "launcher.hpp"
#include "launcher_internal.hpp"
#include "../library/organization.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>

using settings_ui::Control;
using settings_ui::Id;
using settings_ui::Page;
using settings_ui::Row;

namespace {
using Kind = profiles::Kind;

// The built-in pictures (res/avatars), in the order they are offered. File names: never translated.
constexpr std::array<const char*, 68> avatar_names{
    "robot", "wizard", "ninja", "astronaut", "superhero", "vampire", "genie", "zombie", "royal", "elf",
    "dragon", "unicorn", "ghost", "alien", "invader", "skull", "pumpkin", "ogre", "snowman", "rocket",
    "controller", "t-rex", "sauropod", "octopus", "cat", "dog", "fox", "wolf", "bear", "polar-bear",
    "panda", "koala", "lion", "tiger", "raccoon", "rabbit", "hamster", "mouse", "hedgehog", "frog",
    "monkey", "gorilla", "cow", "pig", "horse", "moose", "goat", "buffalo", "penguin", "owl",
    "chick", "duck", "chicken", "parrot", "flamingo", "turtle", "crocodile", "snake", "elephant", "giraffe",
    "zebra", "rhino", "hippo", "sloth", "shark", "whale", "dolphin", "seal"};

struct Rule { const char* key; bool profiles::ChildRules::* flag; const wchar_t* title; const wchar_t* help; };
constexpr std::array rules{
    Rule{"friends", &profiles::ChildRules::friends, trKey(L"Znajomi"), trKey(L"Lista znajomych i w co grają.")},
    Rule{"chat", &profiles::ChildRules::chat, trKey(L"Czat"), trKey(L"Rozmowy ze znajomymi.")},
    Rule{"screenshots", &profiles::ChildRules::screenshots, trKey(L"Zrzuty ekranu"), trKey(L"Robienie i oglądanie zrzutów.")},
    Rule{"phone", &profiles::ChildRules::phone, trKey(L"Dostęp z telefonu"), trKey(L"Sterowanie Launchme z telefonu.")},
    Rule{"install", &profiles::ChildRules::install, trKey(L"Instalowanie gier"), trKey(L"Tylko z wybranych kolekcji.")},
    Rule{"pin_to_leave", &profiles::ChildRules::pin_to_leave, trKey(L"PIN przy wyjściu z profilu"),
         trKey(L"Zmiana profilu i zamknięcie Launchme wymagają PIN-u administratora.")}};

constexpr std::array<int, 9> day_minutes{0, 30, 60, 90, 120, 180, 240, 300, 360};

std::wstring minutesLabel(int minutes) {
    if (!minutes) return tr(L"Bez limitu");
    std::wstring text;
    if (minutes >= 60) text = std::to_wstring(minutes / 60) + L" h";
    if (minutes % 60) text += (text.empty() ? L"" : L" ") + std::to_wstring(minutes % 60) + L" min";
    return text;
}
std::wstring hourLabel(int minutes) {
    wchar_t text[8]{};
    swprintf(text, std::size(text), L"%02d:%02d", minutes / 60, minutes % 60);
    return text;
}
template <size_t N> int nearestIndex(const std::array<int, N>& values, int value) {
    int best = 0;
    for (size_t i = 0; i < N; ++i)
        if (std::abs(values[i] - value) < std::abs(values[static_cast<size_t>(best)] - value)) best = static_cast<int>(i);
    return best;
}
}

std::wstring Launcher::profileName(const profiles::Profile& person) const {
    if (!person.name.empty()) return person.name;
    return person.kind == Kind::owner ? profileName() : std::wstring(tr(L"Gracz"));
}

const profiles::Profile& Launcher::currentProfile() const {
    const auto* person = profiles_.store.find(profiles_.current);
    return person ? *person : profiles_.store.owner();
}

// The one gate: asked where a thing is done.
bool Launcher::profileAllows(profiles::Action action) const {
    if (profiles_.sign_in.start || profiles_.sign_in.leaving) return false; // Nobody has come in yet.
    return profiles::allows(currentProfile(), action) == profiles::Answer::yes;
}

bool Launcher::profileMay(profiles::Action action) {
    if (profileAllows(action)) return true;
    navigationBoundary();
    if (!profiles_.sign_in.open)
        showNotification(NotificationKind::launch, tr(L"Niedostępne w tym profilu"), tr(L"Może to zmienić administrator: Ustawienia → Profile."), 0, {NoticeTarget::Action::temporary});
    return false;
}

bool Launcher::profileSees(const Game& game) const {
    const auto& person = currentProfile();
    if (person.kind != Kind::child) return true;
    if (profiles_.owners_unreadable) return false;
    std::vector<std::string> in;
    for (const auto& [id, collection] : profiles_.allowed)
        if (collectionContains(library_state_.collections, account_, collection, game, &smart_members_)) in.push_back(id);
    profiles::GameFacts facts;
    facts.hidden = locallyHidden(game) || excludedGame(game) || game.visibility == GameVisibility::hidden;
    facts.private_game = privateInSteam(game) || game.visibility == GameVisibility::private_game;
    facts.collections = &in;
    return profiles::sees(person, facts);
}

profiles::TimeLeft Launcher::profileTimeLeft() const {
    const auto now = local_time_();
    return profiles::timeLeft(currentProfile(), profiles_.today, {now.wDayOfWeek, now.wHour * 60 + now.wMinute});
}

bool Launcher::profileMayPlay(const Game& game) {
    if (!profileMay(profiles::Action::play)) return false;
    if (!profileSees(game)) { navigationBoundary(); return false; } // A link or a shortcut to a game that is not theirs.
    if (!profileTimeLeft().over()) return true;
    navigationBoundary();
    // A grown-up beside them gives half an hour more.
    askAdministrator([this] {
        profiles_.today.extra_minutes += 30;
        profiles_.warned = -1;
        savePlayTime();
        showNotification(NotificationKind::launch, tr(L"Dodano 30 minut"), tr(L"Można grać dalej."));
    });
    profiles_.sign_in.message = tr(L"Czas na dziś minął. PIN administratora doda 30 minut");
    return false;
}

namespace {
std::string dayOf(const SYSTEMTIME& now) {
    char text[16]{};
    std::snprintf(text, sizeof(text), "%04d-%02d-%02d", now.wYear, now.wMonth, now.wDay);
    return text;
}
}
void Launcher::loadPlayTime() {
    profiles_.today = {};
    std::ifstream in(profileDirectory() / L"play-today.txt");
    profiles::Today saved;
    if (in >> saved.day >> saved.played_seconds >> saved.extra_minutes && saved.day == dayOf(local_time_())) profiles_.today = saved;
    else profiles_.today.day = dayOf(local_time_());
}
void Launcher::savePlayTime() {
    profiles_.unsaved_seconds = 0;
    const auto& today = profiles_.today;
    atomic_file::write(profileDirectory() / L"play-today.txt",
                       today.day + ' ' + std::to_string(today.played_seconds) + ' ' + std::to_string(today.extra_minutes) + '\n');
}
void Launcher::tickPlayTime(float) {
    if (currentProfile().kind != Kind::child || profiles_.sign_in.start) return;
    // By the clock, not by frames: behind a game the launcher hardly ticks.
    const auto tick = GetTickCount64();
    if (tick < play_time_tick_ + 1000) return;
    const double passed = play_time_tick_ ? std::min(120.0, static_cast<double>(tick - play_time_tick_) / 1000.0) : 0.0; // Not a night's sleep.
    play_time_tick_ = tick;
    if (const auto day = dayOf(local_time_()); day != profiles_.today.day) { profiles_.today = {}; profiles_.today.day = day; profiles_.warned = -1; savePlayTime(); }
    if (!anyActiveSession()) { if (profiles_.unsaved_seconds > 0) savePlayTime(); return; }
    const double before = profiles_.unsaved_seconds;
    profiles_.unsaved_seconds += passed;
    profiles_.today.played_seconds += static_cast<int64_t>(profiles_.unsaved_seconds) - static_cast<int64_t>(before);
    if (profiles_.unsaved_seconds >= 30) savePlayTime();
    const auto left = profileTimeLeft();
    const int mark = !left.limited || left.minutes > 10 ? -1 : left.minutes > 2 ? 10 : left.minutes > 0 ? 2 : 0;
    if (mark < 0) { profiles_.warned = -1; return; }
    if (mark == profiles_.warned) return;
    profiles_.warned = mark;
    if (mark) showNotification(NotificationKind::launch, std::wstring(tr(L"Koniec grania za ")) + std::to_wstring(left.minutes) + L" min", tr(L"Zapisz grę."));
    else showNotification(NotificationKind::launch, tr(L"Czas na dziś minął"), tr(L"Zapisz grę i skończ. Nowej nie da się uruchomić."));
}

// A child's Settings: what follows them to another chair and harms nothing. Another adult's: all but the computer's.
// The categories of Settings with nothing in them for the person playing.
uint32_t Launcher::profileClosedCategories() const {
    using settings_ui::Category;
    const auto& person = currentProfile();
    if (person.administrator() || profiles_.settings_open) return 0;
    const auto bit = [](Category category) { return 1u << static_cast<int>(category); };
    if (person.kind != Kind::child) return bit(Category::system) | bit(Category::plugins) | bit(Category::emulation);
    return ~(bit(Category::appearance) | bit(Category::audio) | bit(Category::profiles));
}

void Launcher::profileFilterSettings(std::vector<Row>& rows) const {
    const auto& person = currentProfile();
    if (person.administrator() || profiles_.settings_open) return;
    const auto category = static_cast<settings_ui::Category>(settings_state_.category);
    if (person.kind == Kind::child) {
        std::erase_if(rows, [](const Row& row) {
            switch (row.id) {
            case Id::profile_person: case Id::profile_avatar: case Id::profile_switch:
            case Id::system_volume: case Id::ui_volume: case Id::music_player_volume: case Id::game_music_volume: case Id::trailer_volume: case Id::tv_scheme: case Id::desktop_scheme:
                return false;
            default: return true;
            }
        });
        std::erase_if(rows, [&](const Row& row) { return row.id == Id::profile_person && row.key != person.id; });
        if (category == settings_ui::Category::appearance && settings_state_.pages.empty() && rows.empty()) {
            // The short Interface page moves colours to Customize look, which children cannot open: keep theme choice here.
            Row scheme{desktop_mode_ ? Id::desktop_scheme : Id::tv_scheme, Control::choice,
                       desktop_mode_ ? tr(L"Kolory okna") : tr(L"Kolory trybu TV"),
                       tr(L"Ciemne, jasne albo takie jak w systemie.")};
            for (const auto* name : settings_ui::schemes) scheme.choices.push_back({tr(name)});
            scheme.choice = std::clamp(static_cast<int>(desktop_mode_ ? settings_.desktop_scheme : settings_.tv_scheme), 0, static_cast<int>(scheme.choices.size()) - 1);
            scheme.value = scheme.choices[static_cast<size_t>(scheme.choice)].label;
            rows.push_back(std::move(scheme));
        }
        if (category == settings_ui::Category::audio && settings_state_.pages.empty()) { // Their pages hold nothing else for a child.
            const auto volume = [&](Id id, const wchar_t* title, float level) {
                rows.push_back({id, Control::slider, tr(title), L"", std::to_wstring(std::lround(level * 100)) + L"%", false, level});
            };
            volume(Id::ui_volume, trKey(L"Głośność interfejsu"), static_cast<float>(std::clamp(settings_.ui_volume, 0, 100)) / 100.0f);
            volume(Id::music_player_volume, trKey(L"Głośność odtwarzacza soundtracków"), settings_.music_player_volume);
        }
    }
    if (category == settings_ui::Category::gaming) // The computer's own, closed with System before they moved here.
        std::erase_if(rows, [](const Row& row) {
            return row.id == Id::autostart || row.id == Id::hide_while_playing || row.id == Id::background_yield || row.id == Id::page_file;
        });
    if (category != settings_ui::Category::profiles || !settings_state_.pages.empty()) return;
    Row row{Id::profile_unlock, Control::action, tr(L"Pozostałe ustawienia"), tr(L"Otworzy je PIN administratora."), tr(L"Odblokuj")};
    rows.push_back(std::move(row));
}

bool Launcher::saveProfiles() {
    if (!profiles_.damaged && profiles::save(profiles_.store, userConfigDirectory())) return true;
    showNotification(NotificationKind::error, tr(L"Nie zapisano profili"), tr(L"Sprawdź, czy folder ustawień Launchme pozwala na zapis."));
    return false;
}

// Changes a copy and keeps it only when it reached the disk: what is shown is what the next start reads.
bool Launcher::editProfiles(const std::function<bool(profiles::Store&)>& change, bool own) {
    if (!own && !profileAllows(profiles::Action::manage_profiles)) { navigationBoundary(); return false; }
    auto before = profiles_.store;
    if (!change(profiles_.store) || !saveProfiles()) { profiles_.store = std::move(before); return false; }
    return true;
}

std::vector<Row> Launcher::profileSettingsRows() {
    std::vector<Row> rows;
    std::wstring section;
    const auto add = [&](Row row) {
        if (!section.empty()) { row.section = std::move(section); section.clear(); }
        rows.push_back(std::move(row));
    };
    const auto& store = profiles_.store;
    const auto* frame = settings_state_.top();
    const bool manages = profileAllows(profiles::Action::manage_profiles);
    const auto* person = frame ? store.find(frame->key) : nullptr;

    if (settings_state_.at(Page::profile_collections) && person) {
        for (const auto& collection : settings_collections_) {
            if (pluginCollection(collection)) continue;
            const auto id = collectionKey(account_, collection);
            Row row{Id::profile_collection, Control::toggle, collection.name, {}, {},
                    std::find(person->rules.collections.begin(), person->rules.collections.end(), id) != person->rules.collections.end()};
            row.key = id;
            row.locked = !manages;
            add(std::move(row));
        }
        if (rows.empty()) {
            Row row{Id::profile_status, Control::action, tr(L"Nie masz jeszcze kolekcji"),
                    tr(L"Utwórz kolekcję w bibliotece i dodaj do niej gry dla dziecka."), {}};
            row.locked = true;
            add(std::move(row));
        }
        return rows;
    }
    if (settings_state_.at(Page::profile_time) && person) {
        const auto& time = person->rules.time;
        const auto limit = [&](const char* key, const wchar_t* title, int minutes) {
            Row row{Id::profile_minutes, Control::choice, tr(title), {}, minutesLabel(minutes)};
            for (const int choice : day_minutes) row.choices.push_back({minutesLabel(choice)});
            row.choice = nearestIndex(day_minutes, minutes);
            row.key = key;
            row.locked = !manages;
            add(std::move(row));
        };
        section = tr(L"Limit na dzień");
        limit("weekday", trKey(L"Od poniedziałku do piątku"), time.weekday_minutes);
        limit("weekend", trKey(L"Sobota i niedziela"), time.weekend_minutes);
        const auto hour = [&](const char* key, const wchar_t* title, int minutes) {
            Row row{Id::profile_hours, Control::choice, tr(title), {}, hourLabel(minutes)};
            for (int step = 0; step < 48; ++step) row.choices.push_back({hourLabel(step * 30)});
            row.choice = std::clamp(minutes / 30, 0, 47);
            row.key = key;
            row.locked = !manages;
            add(std::move(row));
        };
        section = tr(L"Dozwolone godziny");
        hour("from", trKey(L"Od"), time.from);
        hour("to", trKey(L"Do"), time.to);
        rows.back().description = time.from == time.to ? tr(L"Ta sama godzina w obu polach: można grać o każdej porze.")
                                                       : tr(L"Po czasie gra nie jest zamykana, ale nowej nie da się uruchomić.");
        return rows;
    }
    if (settings_state_.at(Page::profile) && person) {
        const bool own = person->id == profiles_.current, child = person->kind == Kind::child;
        const bool may_edit = manages || (own && !child);
        const auto put = [&](Row row, bool allowed) { row.key = person->id; row.locked = !allowed; add(std::move(row)); };
        put({Id::profile_name, Control::text, tr(L"Nazwa"), {}, profileName(*person)}, may_edit);
        Row picture{Id::profile_avatar, Control::choice, tr(L"Awatar"), {}, {}};
        for (size_t i = 0; i < avatar_names.size(); ++i) {
            picture.choices.push_back({std::to_wstring(i + 1)});
            picture.choices.back().key = text_encoding::wideLenient(avatar_names[i]);
            if (person->avatar == avatar_names[i]) picture.choice = static_cast<int>(i);
        }
        picture.value = L"\u2039 " + std::to_wstring(picture.choice + 1) + L" / " + std::to_wstring(avatar_names.size()) + L" \u203A";
        picture.avatar = person->avatar.empty() ? avatar_names.front() : person->avatar;
        put(std::move(picture), manages || own);
        put({Id::profile_pin, Control::secret, L"PIN", child ? tr(L"Od 4 do 8 cyfr. Pusty: dziecko wchodzi bez PIN-u.")
                                                              : tr(L"Od 4 do 8 cyfr. Pusty usuwa PIN."),
             person->pin.set() ? tr(L"Ustawiony") : tr(L"Brak")}, may_edit);
        if (person->kind != Kind::owner) {
            Row kind{Id::profile_kind, Control::choice, tr(L"Rodzaj profilu"),
                     child ? tr(L"Dziecko widzi tylko wybrane kolekcje. To płotek, nie sejf: kto otworzy pliki albo Steam, ten go ominie.")
                           : tr(L"Dorosły ma własny wygląd, kolekcje i historię."),
                     child ? tr(L"Dziecko") : tr(L"Dorosły")};
            kind.choices = {{tr(L"Dorosły")}, {tr(L"Dziecko")}};
            kind.choice = child ? 1 : 0;
            put(std::move(kind), manages && !own);
            if (!child)
                put({Id::profile_admin, Control::toggle, tr(L"Administrator"), tr(L"Zarządza profilami, zasadami dzieci i ustawieniami komputera."),
                     {}, person->admin}, manages && !own);
        }
        if (steam_accounts_) {
            Row steam{Id::profile_steam, Control::choice, tr(L"Konto Steam"), tr(L"Na nim uruchamiają się gry tego profilu. Pozostałe sklepy są wspólne."),
                      tr(L"Jak dla wszystkich")};
            steam.choices.push_back({tr(L"Jak dla wszystkich")});
            for (const auto& account : steam_accounts_()) {
                steam.choices.push_back({account.persona.empty() ? text_encoding::wideLenient(account.account_name) : account.persona});
                steam.choices.back().key = std::to_wstring(account.steam_id);
                if (account.steam_id == person->steam_account) {
                    steam.choice = static_cast<int>(steam.choices.size()) - 1;
                    steam.value = steam.choices.back().label;
                }
            }
            if (steam.choices.size() > 1) put(std::move(steam), manages);
        }
        if (child) {
            section = tr(L"Co widzi dziecko");
            const auto count = person->rules.collections.size();
            Row games{Id::profile_collection_page, Control::page, tr(L"Kolekcje dziecka"),
                      count ? tr(L"Tylko gry z tych kolekcji. Ukryte i prywatne nie pokażą się nigdy.") : tr(L"Nic nie wybrano: biblioteka dziecka jest pusta."),
                      std::to_wstring(count)};
            games.page = Page::profile_collections;
            put(std::move(games), true);
            const auto& time = person->rules.time;
            Row clock{Id::profile_time_page, Control::page, tr(L"Czas gry"), tr(L"Limit na dzień i dozwolone godziny."),
                      time.weekday_minutes == time.weekend_minutes ? minutesLabel(time.weekday_minutes)
                                                                   : minutesLabel(time.weekday_minutes) + L" / " + minutesLabel(time.weekend_minutes)};
            clock.page = Page::profile_time;
            put(std::move(clock), true);
            section = tr(L"Na co pozwalasz");
            for (const auto& rule : rules) {
                Row row{Id::profile_rule, Control::toggle, tr(rule.title), tr(rule.help), {}, person->rules.*rule.flag};
                row.key = rule.key;
                row.locked = !manages;
                add(std::move(row));
            }
        }
        if (person->kind != Kind::owner && !own) {
            const bool confirming = settings_confirm_id_ == Id::profile_delete;
            section = tr(L"Usuwanie");
            put({Id::profile_delete, Control::action, tr(L"Usuń profil"), tr(L"Znikną jego ustawienia, kolekcje i historia. Gry i zapisy zostają."),
                 confirming ? tr(L"Potwierdź") : tr(L"Usuń")}, manages);
        }
        return rows;
    }

    section = tr(L"Kto korzysta z Launchme");
    for (const auto& each : store.people) {
        std::wstring about = each.kind == Kind::owner ? tr(L"Właściciel") : each.kind == Kind::child ? tr(L"Dziecko")
                                                      : each.admin ? tr(L"Administrator") : tr(L"Dorosły");
        if (each.pin.set()) about += L" · PIN";
        Row row{Id::profile_person, Control::page, profileName(each), std::move(about), each.id == profiles_.current ? tr(L"Teraz") : std::wstring{}};
        row.page = Page::profile;
        row.key = each.id;
        row.avatar = each.avatar.empty() ? avatar_names.front() : each.avatar;
        add(std::move(row));
    }
    if (manages) {
        add({Id::profile_add, Control::action, tr(L"Dodaj profil"), tr(L"Osobny wygląd, kolekcje i historia. Gry są wspólne."), tr(L"Dodaj")});
        for (const auto& id : profiles::pinsMissing(store)) {
            const auto* admin = store.find(id);
            if (!admin) continue;
            Row row{Id::profile_pin_missing, Control::page, tr(L"Ustaw PIN administratora"),
                    profileName(*admin) + L": " + std::wstring(tr(L"bez PIN-u dziecko samo zmieni swoje zasady.")), {}};
            row.page = Page::profile;
            row.key = id;
            add(std::move(row));
        }
    }
    if (store.people.size() > 1) {
        add({Id::profile_switch, Control::action, tr(L"Przełącz profil"), tr(L"Launchme otworzy się ponownie. Uruchomiona gra działa dalej."), tr(L"Przełącz")});
        section = tr(L"Przy starcie");
        Row sign{Id::profile_sign_in, Control::choice, tr(L"Kto się loguje"), tr(L"Profil z PIN-em i tak o niego zapyta."), {}};
        sign.choices = {{tr(L"Pytaj, kto gra")}, {tr(L"Ostatni profil")}};
        for (const auto& each : store.people) {
            sign.choices.push_back({profileName(each)});
            sign.choices.back().key = text_encoding::wideLenient(each.id);
            if (store.sign_in == profiles::SignIn::chosen && store.chosen == each.id) sign.choice = static_cast<int>(sign.choices.size()) - 1;
        }
        if (store.sign_in == profiles::SignIn::last) sign.choice = 1;
        sign.value = sign.choices[static_cast<size_t>(sign.choice)].label;
        sign.locked = !manages;
        add(std::move(sign));
    }
    return rows;
}

bool Launcher::profileSettingsActivate(const Row& row) {
    const auto refresh = [&] { buildSettingsRows(); audio_.context(); InvalidateRect(hwnd_, nullptr, FALSE); };
    const auto edit = [&](const std::function<bool(profiles::Profile&)>& change) {
        const auto* frame = settings_state_.top();
        const std::string id = frame ? frame->key : std::string{};
        return editProfiles([&](profiles::Store& store) {
            for (auto& person : store.people) if (person.id == id) return change(person);
            return false;
        }, id == profiles_.current && (row.id == Id::profile_name || row.id == Id::profile_pin));
    };
    switch (row.id) {
    case Id::profile_status: navigationBoundary(); return true;
    case Id::profile_unlock:
        askAdministrator([this] { profiles_.settings_open = true; buildSettingsRows(); });
        return true;
    case Id::profile_switch: openSignIn(); return true;
    case Id::profile_add: {
        const auto id = profiles::newId();
        const auto folder = profiles::folder(userConfigDirectory(), id);
        std::error_code ec;
        std::filesystem::create_directories(folder, ec);
        // They start with this language and look; from then on it is theirs.
        if (ec || !savePersonSettings(settings_, userConfigDirectory() / L"settings.ini", folder / L"settings.ini")) {
            std::filesystem::remove_all(folder, ec);
            showNotification(NotificationKind::error, tr(L"Nie utworzono profilu"), tr(L"Sprawdź, czy folder ustawień Launchme pozwala na zapis."));
            return true;
        }
        const bool added = editProfiles([&](profiles::Store& store) {
            profiles::Profile person;
            person.id = id;
            person.name = std::wstring(tr(L"Gracz")) + L" " + std::to_wstring(store.people.size() + 1);
            for (const auto* name : avatar_names) // The first picture nobody has.
                if (std::none_of(store.people.begin(), store.people.end(), [&](const auto& other) { return other.avatar == name; })) { person.avatar = name; break; }
            store.people.push_back(std::move(person));
            return true;
        });
        if (!added) { std::filesystem::remove_all(folder, ec); return true; }
        openSettingsPage(Page::profile, id);
        return true;
    }
    case Id::profile_name:
        if (row.locked) { navigationBoundary(); return true; }
        settingsTextRow(row.value, [&](const std::wstring& value) {
            return !value.empty() && value.size() <= 32 && edit([&](profiles::Profile& person) { person.name = value; return true; });
        });
        if (!settings_state_.editing) buildSettingsRows();
        return true;
    case Id::profile_pin:
        if (row.locked) { navigationBoundary(); return true; }
        settingsTextRow({}, [&](const std::wstring& value) {
            const auto digits = text_encoding::utf8Lenient(value);
            if (!digits.empty() && !profiles::validPin(digits)) {
                showNotification(NotificationKind::error, tr(L"PIN ma od 4 do 8 cyfr"), {});
                return false;
            }
            return edit([&](profiles::Profile& person) {
                if (digits.empty()) { person.pin = {}; return true; }
                const auto pin = profiles::makePin(digits);
                if (pin) person.pin = *pin;
                return pin.has_value();
            });
        });
        if (!settings_state_.editing) buildSettingsRows();
        return true;
    case Id::profile_admin:
        if (row.locked || !edit([](profiles::Profile& person) { person.admin = !person.admin; return true; })) { navigationBoundary(); return true; }
        refresh();
        return true;
    case Id::profile_rule:
        if (row.locked || !edit([&](profiles::Profile& person) {
                for (const auto& rule : rules) if (row.key == rule.key) { person.rules.*rule.flag = !(person.rules.*rule.flag); return true; }
                return false;
            })) { navigationBoundary(); return true; }
        refresh();
        return true;
    case Id::profile_collection:
        if (row.locked || !edit([&](profiles::Profile& person) {
                auto& list = person.rules.collections;
                if (!std::erase(list, row.key)) list.push_back(row.key);
                return true;
            })) { navigationBoundary(); return true; }
        refresh();
        return true;
    case Id::profile_delete: {
        const std::string id = row.key;
        if (row.locked || id == profiles_.current || !profiles::validId(id) || id == "owner") { navigationBoundary(); return true; }
        if (!editProfiles([&](profiles::Store& store) {
                if (store.chosen == id) { store.chosen.clear(); store.sign_in = profiles::SignIn::ask; }
                if (store.last == id) store.last.clear();
                return std::erase_if(store.people, [&](const auto& person) { return person.id == id; }) == 1;
            })) return true;
        // Only <settings>/profiles/<16 hex digits>: validId() above.
        std::error_code ec;
        std::filesystem::remove_all(profiles::folder(userConfigDirectory(), id), ec);
        closeSettingsPage();
        return true;
    }
    default: return false;
    }
}

bool Launcher::profileSettingsChoose(const Row& row) {
    const int choice = std::max(0, settings_state_.choice);
    const auto picked = [&]() -> std::wstring { return choice < static_cast<int>(row.choices.size()) ? row.choices[static_cast<size_t>(choice)].key : std::wstring{}; };
    const auto edit = [&](const std::function<void(profiles::Profile&)>& change) {
        const auto* frame = settings_state_.top();
        const std::string id = frame ? frame->key : std::string{};
        editProfiles([&](profiles::Store& store) {
            for (auto& person : store.people) if (person.id == id) { change(person); return true; }
            return false;
        }, id == profiles_.current && row.id == Id::profile_avatar);
    };
    switch (row.id) {
    case Id::profile_avatar: edit([&](auto& person) { person.avatar = text_encoding::utf8Lenient(picked()); }); break;
    case Id::profile_kind:
        edit([&](auto& person) {
            person.kind = choice == 1 ? Kind::child : Kind::adult;
            person.admin = false; // Given again on purpose, never left over.
        });
        break;
    case Id::profile_steam: edit([&](auto& person) { person.steam_account = picked().empty() ? 0 : std::stoull(picked()); }); break;
    case Id::profile_minutes:
        edit([&](auto& person) {
            auto& time = person.rules.time;
            (row.key == "weekend" ? time.weekend_minutes : time.weekday_minutes) = day_minutes[std::min<size_t>(static_cast<size_t>(choice), day_minutes.size() - 1)];
        });
        break;
    case Id::profile_hours: edit([&](auto& person) { (row.key == "to" ? person.rules.time.to : person.rules.time.from) = std::min(choice, 47) * 30; }); break;
    case Id::profile_sign_in:
        editProfiles([&](profiles::Store& store) {
            store.sign_in = choice == 0 ? profiles::SignIn::ask : choice == 1 ? profiles::SignIn::last : profiles::SignIn::chosen;
            store.chosen = choice > 1 ? text_encoding::utf8Lenient(picked()) : std::string{};
            return true;
        });
        break;
    default: return false;
    }
    settings_state_.editing = false;
    buildSettingsRows(); audio_.context(); InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}
