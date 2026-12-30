// "Kto gra?": choosing a person at the start or later, their PIN, and an administrator's PIN for what a child may
// not do alone. Another person's data is read by a new process, never by this one: whatever this
// one has loaded cannot leak to them.
#include "launcher.hpp"
#include "launcher_internal.hpp"
#include "../artwork/background_focus.hpp"
#include "../artwork/cover_cache.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/unix_time.hpp"
#include "../ui/profiles_view.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace {
constexpr const char* first_avatar = "robot";
constexpr const wchar_t* sign_in_art_file = L"sign-in-art.txt"; // The picture's path, in the person's folder; under it the part they chose of it.
constexpr size_t longest_path = 32768;
}

void Launcher::openSignIn(bool start) {
    auto& s = profiles_.sign_in;
    if (s.open) return;
    if (!start) {
        const auto answer = profiles::allows(currentProfile(), profiles::Action::leave);
        if (answer == profiles::Answer::no) { navigationBoundary(); return; }
        const bool guarded = std::none_of(profiles_.store.people.begin(), profiles_.store.people.end(),
            [&](const auto& person) { return person.id != profiles_.current && person.kind != profiles::Kind::child && !person.pin.set(); });
        if (answer == profiles::Answer::ask_pin && !guarded) { askAdministrator([this] { showSignIn(false); }); return; }
    }
    showSignIn(start);
}

// The background of the game this person played last, for everybody to see on the sign-in screen: never one of a
// hidden or a private game, and gone from there as soon as it becomes one.
void Launcher::rememberSignInArt() {
    profiles_.art_due = false;
    profiles_.art_next = GetTickCount64() + 5000;
    std::vector<const Game*> played;
    bool any = false;
    for (const auto& game : public_library_) {
        if (!isGame(game) || appEntry(game) || launcherTile(game) || game.giveaway_ends) continue;
        any = true;
        if (game.last_played && game.visibility == GameVisibility::public_game && !locallyHidden(game) && !privateInSteam(game) && !excludedGame(game)) played.push_back(&game);
    }
    if (!any) return; // The library is not read yet.
    constexpr size_t looked = 12; // The last ones; without a picture the one before is as good.
    const auto end = played.begin() + static_cast<std::ptrdiff_t>(std::min(looked, played.size()));
    std::partial_sort(played.begin(), end, played.end(), [](const Game* a, const Game* b) { return a->last_played > b->last_played; });
    const auto root = userConfigDirectory();
    std::string line;
    for (auto game = played.begin(); game != end && line.empty(); ++game) {
        const auto picture = cachedArtworkFile(**game, ArtworkKind::hero, coverCacheDirectory());
        line = text_encoding::utf8Lenient(picture.wstring());
        if (line.empty()) continue;
        if (const auto focus = backgroundFocus(**game, picture, coverCacheDirectory())) // In thousandths.
            line += "\n" + std::to_string(std::lround(focus->x * 1000)) + " " + std::to_string(std::lround(focus->y * 1000));
    }
    const auto file = profiles::folder(root, profiles_.current) / sign_in_art_file;
    if (file_io::readText(file, longest_path) != line) atomic_file::write(file, line);
}

void Launcher::showSignIn(bool start) {
    if (!start) rememberSignInArt();
    dismissMenu(); closeQuick(); closeCategoryMenu(); closeFriends(); cancelEnterHold();
    auto& s = profiles_.sign_in;
    s = {};
    s.open = true;
    s.start = start;
    s.alpha = start ? 1.0f : 0.0f;
    const auto& people = profiles_.store.people;
    const auto root = userConfigDirectory();
    for (const auto& person : people) {
        const bool here = person.id == profiles_.current, owner = person.id == profiles_.store.owner().id;
        const auto theirs = here ? settings_ : owner ? loadAppSettings(root / L"settings.ini")
                                             : loadPersonSettings(root / L"settings.ini", profiles::folder(root, person.id) / L"settings.ini");
        const bool has = theirs.wallpaper != AppSettings::WallpaperKind::none && file_io::isFile(theirs.wallpaper_file);
        std::filesystem::path picture = theirs.wallpaper_file;
        CropFocus focus;
        if (!has) {
            const auto kept = file_io::readText(profiles::folder(root, person.id) / sign_in_art_file, longest_path);
            const auto line_end = kept.find('\n');
            picture = text_encoding::wideLenient(kept.substr(0, line_end));
            int x = 0, y = 0;
            if (line_end != std::string::npos && std::istringstream(kept.substr(line_end + 1)) >> x >> y)
                focus = {std::clamp(static_cast<float>(x) / 1000, 0.0f, 1.0f), std::clamp(static_cast<float>(y) / 1000, 0.0f, 1.0f)};
        }
        if (!has && !file_io::isFile(picture)) picture.clear();
        s.backdrops.push_back({has && theirs.wallpaper == AppSettings::WallpaperKind::video, std::move(picture), theirs.ui_accent_rgb, focus.x, focus.y});
    }
    for (size_t i = 0; i < people.size(); ++i) if (people[i].id == profiles_.current) s.selected = static_cast<int>(i);
    // One person, or one who comes in by themselves: only their PIN is left to ask for.
    if (start && (people.size() == 1 || profiles::signsInByItself(profiles_.store) == currentProfile().id) && currentProfile().pin.set()) s.pin = true;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// What a child may do only with a grown-up beside them.
void Launcher::askAdministrator(std::function<void()> approved) {
    auto& s = profiles_.sign_in;
    if (s.open) return;
    dismissMenu(); closeQuick(); closeCategoryMenu(); cancelEnterHold();
    s = {};
    s.open = s.pin = true;
    s.message = tr(L"PIN administratora");
    s.approved = std::move(approved);
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::closeSignIn() {
    auto& s = profiles_.sign_in;
    s.open = s.start = false;
    s.typed.clear();
    s.approved = nullptr;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::signInChoose() {
    auto& s = profiles_.sign_in;
    const auto& people = profiles_.store.people;
    if (s.selected < 0 || s.selected >= static_cast<int>(people.size()) || s.leaving) return;
    const auto& person = people[static_cast<size_t>(s.selected)];
    audio_.context();
    // Coming back to the profile that is open asks for nothing, unless nobody has come in yet.
    if (person.pin.set() && (s.start || person.id != profiles_.current)) {
        s.pin = true; s.typed.clear(); s.message.clear(); s.key = 0; s.on_power = false;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    signInEnter(person.id);
}

void Launcher::signInEnter(const std::string& id) {
    auto& s = profiles_.sign_in;
    if (profiles_.store.last != id && !profiles_.damaged) {
        profiles_.store.last = id;
        saveProfiles();
    }
    if (id == profiles_.current) {
        const bool start = s.start;
        closeSignIn();
        if (start) phoneSync(); // Startup deferred phone access until the profile was unlocked.
        return;
    }
    if (!profiles::writeTicket(userConfigDirectory(), id, unix_time::now()) || !restartForImport()) {
        profiles::takeTicket(userConfigDirectory(), unix_time::now()); // Unused: gone.
        s.pin = false;
        s.message = tr(L"Nie można przełączyć profilu");
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    s.leaving = true;
    s.message = tr(L"Otwieranie profilu…");
    InvalidateRect(hwnd_, nullptr, FALSE);
}

int Launcher::signInLength() const {
    const auto& s = profiles_.sign_in;
    const auto& people = profiles_.store.people;
    if (!s.pin) return 0;
    if (!s.approved) return static_cast<size_t>(s.selected) < people.size() ? people[s.selected].pin.length : 0;
    int length = 0;
    for (const auto& person : people) if (person.administrator() && person.pin.set()) {
        if (!person.pin.length || (length && length != person.pin.length)) return 0;
        length = person.pin.length;
    }
    return length;
}

void Launcher::signInDigit(int digit) {
    auto& s = profiles_.sign_in;
    if (!s.pin || s.leaving || static_cast<int>(s.typed.size()) >= sign_in::longest_pin) return;
    s.pressed_key = digit ? digit - 1 : sign_in::key_zero;
    s.key_flash = 1.0f;
    s.typed += static_cast<char>('0' + digit);
    if (!s.approved) s.message.clear();
    audio_.navigate();
    if (static_cast<int>(s.typed.size()) == signInLength() || s.typed.size() == sign_in::longest_pin) { signInTry(); return; }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::signInTry() {
    auto& s = profiles_.sign_in;
    if (!s.pin || s.leaving) return;
    if (s.typed.size() < 4 || (signInLength() && static_cast<int>(s.typed.size()) != signInLength())) { navigationBoundary(); return; }
    if (!signInLength() && s.typed.size() < sign_in::longest_pin) {
        s.pressed_key = sign_in::key_accept;
        s.key_flash = 1.0f;
    }
    auto& store = profiles_.store;
    const auto now = static_cast<int64_t>(unix_time::now());
    const std::string id = s.approved ? std::string{} : store.people[static_cast<size_t>(s.selected)].id;
    const auto result = s.approved ? profiles::tryAdministrator(store, s.typed, now)
                                   : profiles::tryPin(store, store.people[static_cast<size_t>(s.selected)].pin, s.typed, now);
    const int digits = static_cast<int>(s.typed.size());
    if (result == profiles::Try::right && !s.approved)
        store.people[s.selected].pin.length = digits;
    s.typed.clear();
    if (!profiles_.damaged) saveProfiles(); // The count of wrong tries outlives a restart.
    if (result == profiles::Try::right) {
        if (s.approved) {
            const auto approved = std::move(s.approved);
            closeSignIn();
            approved();
        } else signInEnter(id);
        return;
    }
    navigationBoundary();
    if (result == profiles::Try::locked || store.locked_until > now) {
        const auto seconds = std::max<int64_t>(1, store.locked_until - now);
        s.message = std::wstring(tr(L"Za dużo prób. Spróbuj za ")) + (seconds >= 60 ? std::to_wstring((seconds + 59) / 60) + L" min" : std::to_wstring(seconds) + L" s");
    } else s.message = tr(L"Zły PIN");
    s.wrong = 0; s.wrong_dots = digits; s.refused = s.message;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::signInBack() {
    auto& s = profiles_.sign_in;
    if (s.leaving) return;
    if (!s.typed.empty()) {
        s.pressed_key = sign_in::key_erase;
        s.key_flash = 1.0f;
        s.typed.pop_back();
        audio_.navigate();
    }
    else if (s.approved) { closeSignIn(); audio_.back(); }
    else if (s.pin && profiles_.store.people.size() > 1) { s.pin = false; s.message.clear(); audio_.back(); }
    else if (!s.start) { closeSignIn(); audio_.back(); }
    else navigationBoundary();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// Not in the window's small panel over a running launcher (its own menu has it), nor where an administrator is asked.
bool Launcher::signInPower() const {
    const auto& s = profiles_.sign_in;
    return s.open && !s.leaving && !s.approved && (!desktop_mode_ || s.start);
}

void Launcher::signInPress() {
    const auto& s = profiles_.sign_in;
    if (s.on_power && signInPower()) openPowerMenu();
    else if (s.pin) signInPadKey(s.key);
    else signInChoose();
}

void Launcher::signInKey(WPARAM key, bool repeated) {
    auto& s = profiles_.sign_in;
    if (!s.open) return;
    if (s.on_power && (key == VK_UP || key == VK_LEFT || key == VK_RIGHT || key == VK_DOWN)) {
        if (key != VK_DOWN) { s.on_power = false; audio_.navigate(); } else if (!repeated) navigationBoundary();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (s.on_power && (key == VK_RETURN || key == VK_SPACE)) { if (!repeated) signInPress(); return; }
    const auto toPower = [&] { s.on_power = true; audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE); };
    if (key == VK_F11) { if (!repeated && !desktop_mode_) toggleFullscreen(); return; }
    if (key == VK_ESCAPE || (key == VK_BACK && !s.pin)) { if (!repeated) { s.typed.clear(); signInBack(); } return; }
    const auto view = dialogViewport();
    if (!s.pin) {
        const int count = static_cast<int>(profiles_.store.people.size());
        const int columns = sign_in::layoutOf(view.width, view.height, signInView()).columns();
        const int amount = key == VK_LEFT ? -1 : key == VK_RIGHT ? 1 : key == VK_UP ? -columns : key == VK_DOWN ? columns : 0;
        if (amount) {
            const int next = s.selected + amount;
            if (key == VK_DOWN && next >= count && signInPower()) { if (!repeated) toPower(); return; }
            if (next < 0 || next >= count) { if (!repeated) navigationBoundary(); }
            else { s.selected = next; audio_.navigate(); }
        } else if ((key == VK_RETURN || key == VK_SPACE) && !repeated) signInChoose();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (key >= '0' && key <= '9') { if (!repeated) signInDigit(static_cast<int>(key - '0')); return; }
    if (key >= VK_NUMPAD0 && key <= VK_NUMPAD9) { if (!repeated) signInDigit(static_cast<int>(key - VK_NUMPAD0)); return; }
    if (key == VK_BACK) { signInBack(); return; }
    if (key == VK_RETURN && !repeated) { if (!signInLength()) signInTry(); return; } // The keyboard's: the PIN is typed. A pad presses keys (signInPadKey).
    const int row = s.key / 3, column = s.key % 3;
    int next = s.key;
    if (key == VK_LEFT && column > 0) --next;
    else if (key == VK_RIGHT && column < 2) ++next;
    else if (key == VK_UP && row > 0) next -= 3;
    else if (key == VK_DOWN && row < 3) next += 3;
    if (next == sign_in::key_accept && signInLength()) next = row == 2 ? sign_in::key_zero : s.key;
    if (key == VK_DOWN && next == s.key && signInPower()) { if (!repeated) toPower(); return; }
    if (next != s.key) { s.key = next; audio_.navigate(); } else if (!repeated) navigationBoundary();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::signInPadKey(int key) {
    if (const int digit = sign_in::digitOf(key); digit >= 0) signInDigit(digit);
    else if (key == sign_in::key_accept) signInTry();
    else signInBack();
}

void Launcher::signInClick(float x, float y) {
    auto& s = profiles_.sign_in;
    const auto view = dialogViewport();
    const auto layout = sign_in::layoutOf(view.width, view.height, signInView());
    if (layout.offers_power && layout.power().contains(x, y)) { openPowerMenu(); return; }
    s.on_power = false;
    if (s.pin) {
        if (const int key = layout.hitKey(x, y); key >= 0) { s.key = key; signInPadKey(key); }
        else if (!s.start && !layout.panel().contains(x, y)) { s.typed.clear(); signInBack(); }
        return;
    }
    if (const int person = layout.hitPerson(x, y); person >= 0) { s.selected = person; signInChoose(); }
    else if (!s.start && !layout.panel().contains(x, y)) signInBack();
}

int Launcher::signInHit(float x, float y) const {
    const auto view = dialogViewport();
    const auto layout = sign_in::layoutOf(view.width, view.height, signInView());
    if (layout.offers_power && layout.power().contains(x, y)) return sign_in::power_hit;
    return profiles_.sign_in.pin ? layout.hitKey(x, y) : layout.hitPerson(x, y);
}

void Launcher::signInHover(float x, float y) {
    auto& s = profiles_.sign_in;
    int hit = signInHit(x, y);
    const bool power = hit == sign_in::power_hit;
    if (power) hit = -1;
    if (power != s.hover_power) { s.hover_power = power; InvalidateRect(hwnd_, nullptr, FALSE); }
    int& hover = s.pin ? s.hover_key : s.hover;
    if (hover != hit) { hover = hit; InvalidateRect(hwnd_, nullptr, FALSE); }
}

void Launcher::tickSignIn(float dt, bool& needs_paint) {
    auto& s = profiles_.sign_in;
    if (s.key_flash > 0) {
        s.key_flash = std::max(0.0f, s.key_flash - dt / 0.16f);
        if (!s.key_flash) s.pressed_key = -1;
        needs_paint = true;
    }
    const float target = s.open ? 1.0f : 0.0f;
    if (std::abs(target - s.alpha) > 0.003f) { s.alpha += (target - s.alpha) * ease(dt, 12.0f); needs_paint = true; }
    else s.alpha = target;
    if (s.wrong >= 0) { s.wrong = s.wrong + dt < 0.42f && s.pin && s.typed.empty() ? s.wrong + dt : -1.0f; needs_paint = true; }
    const int count = static_cast<int>(s.backdrops.size());
    const int people_count = static_cast<int>(profiles_.store.people.size());
    if (s.open && people_count > 0) {
        const auto view = dialogViewport();
        const auto layout = sign_in::layoutOf(view.width, view.height, signInView());
        const bool animate = settings_.screen_transitions && !settings_.less_motion;
        if (static_cast<int>(s.person_focus.size()) != people_count) {
            s.person_focus.assign(static_cast<size_t>(people_count), 0.0f);
            if (s.selected >= 0 && s.selected < people_count) s.person_focus[static_cast<size_t>(s.selected)] = 1.0f;
        }
        for (int i = 0; i < people_count; ++i) {
            const float want = i == s.selected ? 1.0f : i == s.hover ? 0.55f : 0.0f;
            float& cur = s.person_focus[static_cast<size_t>(i)];
            if (!animate || std::abs(want - cur) < 0.003f) {
                if (cur != want) { cur = want; needs_paint = true; }
            } else {
                cur += (want - cur) * ease(dt, 16.0f);
                needs_paint = true;
            }
        }
        const auto r = s.pin ? layout.key(std::clamp(s.key, 0, sign_in::key_count - 1))
                             : layout.person(std::clamp(s.selected, 0, people_count - 1));
        const float tx = (r.left + r.right) * 0.5f, ty = (r.top + r.bottom) * 0.5f;
        if (!s.ring_valid || s.ring_pin != s.pin || !animate) {
            s.ring_x = tx; s.ring_y = ty; s.ring_valid = true; s.ring_pin = s.pin;
        } else if (std::abs(tx - s.ring_x) > 0.2f || std::abs(ty - s.ring_y) > 0.2f) {
            const float k = ease(dt, 18.0f);
            s.ring_x += (tx - s.ring_x) * k;
            s.ring_y += (ty - s.ring_y) * k;
            needs_paint = true;
        } else {
            s.ring_x = tx; s.ring_y = ty;
        }
    } else if (!s.open && s.alpha <= 0.003f) {
        s.ring_valid = false;
        s.person_focus.clear();
    }
    // The pointed person's wallpaper: the last one goes dark, then theirs comes up.
    const int wanted = !s.open && s.alpha <= 0 ? -1 : (!desktop_mode_ || s.start) && !s.approved && count ? std::clamp(!s.pin && s.hover >= 0 ? s.hover : s.selected, 0, count - 1) : -1;
    if (wanted != s.backdrop) {
        s.backdrop_mix = std::max(0.0f, s.backdrop_mix - dt * 6.0f);
        const auto fileOf = [&](int index) { return index < 0 ? std::filesystem::path{} : s.backdrops[static_cast<size_t>(index)].file; };
        if (s.backdrop_mix <= 0 || fileOf(wanted) == fileOf(s.backdrop)) {
            const auto file = fileOf(wanted);
            const bool video = wanted >= 0 && s.backdrops[static_cast<size_t>(wanted)].video;
            if (file != fileOf(s.backdrop)) {
                stopWallpaperPreview();
                if (video) showWallpaperPreview(file);
                auto bytes = file.empty() || video ? std::vector<uint8_t>{} : file_io::readBytes(file, 40 * 1024 * 1024);
                renderer_.setSignInImage(bytes.empty() ? ImageBytes{} : shareImage(std::move(bytes)));
            }
            s.backdrop = wanted;
        }
        needs_paint = true;
    } else if (s.backdrop >= 0 && s.backdrop_mix < 1) {
        if (!s.backdrops[static_cast<size_t>(s.backdrop)].file.empty() && renderer_.signInImageReady()) s.backdrop_mix = std::min(1.0f, s.backdrop_mix + dt * 3.0f);
        needs_paint = true;
    }
}

sign_in::View Launcher::signInView() const {
    const auto& s = profiles_.sign_in;
    sign_in::View view;
    for (const auto& person : profiles_.store.people)
        view.people.push_back({profileName(person), person.kind == profiles::Kind::child ? std::wstring(tr(L"Dziecko")) : std::wstring{},
                               person.avatar.empty() ? first_avatar : person.avatar, person.pin.set()});
    view.title = tr(L"Kto gra?");
    view.message = s.message;
    view.selected = std::clamp(s.selected, 0, static_cast<int>(view.people.size()) - 1);
    view.hover = s.hover;
    view.pin = s.pin;
    view.length = signInLength();
    view.manual = !view.length;
    view.power = signInPower(); view.power_focused = view.power && s.on_power; view.power_hover = s.hover_power;
    view.typed = static_cast<int>(s.typed.size());
    view.pressed_key = s.pressed_key;
    view.key_flash = s.key_flash;
    view.key = s.key; view.hover_key = s.hover_key;
    view.tv = !desktop_mode_;
    view.opaque = s.start || s.leaving;
    view.alpha = s.alpha; view.time = s.time;
    view.ring_x = s.ring_x; view.ring_y = s.ring_y; view.ring_valid = s.ring_valid;
    view.person_focus = s.person_focus;
    if (s.typed.empty()) { view.wrong = s.wrong; view.wrong_dots = s.wrong_dots; }
    view.refused = !s.message.empty() && s.message == s.refused;
    view.still = !settings_.screen_transitions || settings_.less_motion;
    if (s.backdrop >= 0 && s.backdrop < static_cast<int>(s.backdrops.size())) {
        view.backdrop = s.backdrop_mix;
        view.video = s.backdrops[static_cast<size_t>(s.backdrop)].video;
        view.accent = s.backdrops[static_cast<size_t>(s.backdrop)].accent;
        view.focus_x = s.backdrops[static_cast<size_t>(s.backdrop)].focus_x; view.focus_y = s.backdrops[static_cast<size_t>(s.backdrop)].focus_y;
    }
    return view;
}
