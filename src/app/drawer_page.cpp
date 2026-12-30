// The drawer's own pages, Zasilanie and Sieć (src/ui/drawer_page.hpp), and the widgets that open them: the battery
// with the system's power mode and a handheld's TDP (src/platform/power_plan.hpp), Wi-Fi and Bluetooth
// (src/platform/radios.hpp). They work over a game as on the home. What is chosen over a game can be kept for it:
// it is set when the game starts, and what was before comes back after it.
#include "launcher.hpp"
#include "launcher_internal.hpp"
#include "../i18n/size_text.hpp"
#include "../platform/wifi.hpp"

#include <algorithm>
#include <cmath>

namespace {
using drawer_page::Id;
using drawer_page::Kind;
using drawer_page::Page;
using drawer_page::Row;
using power_plan::Mode;
constexpr uint64_t limit_settles_ms = 350; // The slider stands still: one write, not one a watt.
constexpr uint64_t limit_watch_ms = 30000;

const wchar_t* modeName(Mode mode) {
    switch (mode) {
    case Mode::saver: return tr(L"Oszczędny");
    case Mode::balanced: return tr(L"Zrównoważony");
    case Mode::performance: return tr(L"Wydajny");
    default: return tr(L"Własny");
    }
}
std::wstring wattsText(int watts) { return std::to_wstring(watts) + L" W"; }
std::wstring drawText(double watts) {
    wchar_t text[32]{};
    swprintf_s(text, L"%.1f W", watts);
    return size_text::decimal(text);
}
const wchar_t* signalText(int percent) {
    const int bars = wifi::bars(percent);
    return bars >= 3 ? tr(L"mocny sygnał") : bars == 2 ? tr(L"średni sygnał") : tr(L"słaby sygnał");
}
std::wstring joined(std::initializer_list<std::wstring> parts) {
    std::wstring text;
    for (const auto& part : parts) if (!part.empty()) text += (text.empty() ? L"" : L" · ") + part;
    return text;
}
}

bool Launcher::powerWidgetOffered() const {
    return (power_status_ && (power_status_->battery || !power_status_->modes.empty() || power_status_->limit)) ||
           (coolingOffered() && profileAllows(profiles::Action::settings));
}
bool Launcher::networkWidgetOffered() const { return radio_status_ && (radio_status_->wifi.present || radio_status_->bluetooth.present); }

// What their tiles say: one line of the state, one of the details.
void Launcher::energyTile(DrawerDashboard& board) const {
    if (power_status_) {
        const auto& power = *power_status_;
        board.battery = power.battery;
        const auto mode = power.mode ? std::wstring(modeName(*power.mode)) : std::wstring{};
        const auto limit = power.limit && power.limit->watts ? wattsText(*power.limit->watts) : std::wstring{};
        if (power.battery) {
            board.power_value = std::to_wstring(power.battery->percent) + L"%";
            const auto time = power_plan::duration(power.minutes);
            board.power_caption = joined({power.battery->charging ? std::wstring(tr(L"Ładowanie")) : time, limit}); // The mode is a line too long.
            if (board.power_caption.empty()) board.power_caption = mode;
        } else {
            board.power_value = mode.empty() ? (limit.empty() ? std::wstring(L"—") : limit) : mode;
            if (!mode.empty()) board.power_caption = limit;
        }
    }
    if (coolingOffered() && profileAllows(profiles::Action::settings) && (board.power_value.empty() || board.power_value == L"—"))
        board.power_value = cooling_.catalog.names.empty() ? L"MSI Afterburner" : cooling_.catalog.provider == "hhd" ? L"HHD" : L"Fan Control";
    if (radio_status_) {
        const auto& radio = *radio_status_;
        board.wifi_on = radio.wifi.present && radio.wifi.on;
        board.bluetooth_on = radio.bluetooth.present && radio.bluetooth.on;
        board.wifi_signal = radio.signal;
        board.network_value = !radio.wifi.present ? std::wstring(L"Bluetooth") : !radio.wifi.on ? std::wstring(tr(L"Wi-Fi wyłączone")) : L"Wi-Fi";
        const auto wireless = !board.wifi_on ? std::wstring{} : radio.signal ? std::wstring(signalText(*radio.signal)) : std::wstring(tr(L"bez połączenia"));
        const auto blue = !radio.bluetooth.present || !radio.bluetooth.known || (!radio.wifi.present && radio.bluetooth.on) ? std::wstring{}
            : radio.bluetooth.on ? std::wstring(L"Bluetooth") : std::wstring(tr(L"Bluetooth wyłączony"));
        board.network_caption = joined({wireless, blue});
    }
}

// ---- What the system says ------------------------------------------------------------------------------
// A reading begun before a change here knows nothing of it: `epoch` tells them apart.
void Launcher::energyRead(std::optional<power_plan::Status> power, std::optional<radios::Status> radio, uint32_t epoch) {
    if (epoch != energy_epoch_->load()) return;
    bool changed = false;
    if (power) {
        if (power_limit_at_ && power->limit && power_status_ && power_status_->limit) power->limit->watts = power_status_->limit->watts; // Still being chosen.
        changed = !power_status_ || *power_status_ != *power;
        // The firmware of an ASUS handheld takes its own limits back when the charger comes or goes.
        const bool charger = power_status_ && power_status_->plugged != power->plugged;
        power_status_ = std::move(power);
        if (charger && power_limit_own_) powerLimit(power_limit_own_);
    }
    if (radio && (!radio_status_ || *radio_status_ != *radio)) { radio_status_ = std::move(radio); changed = true; }
    if (!changed) return;
    drawerPageBuild();
    if (friends_open_ && !friends_list_) { invalidateGameOverlay(); InvalidateRect(hwnd_, nullptr, FALSE); }
}

void Launcher::tickEnergy() {
    const auto now = GetTickCount64();
    if (power_limit_at_ && now >= power_limit_at_) {
        power_limit_at_ = 0;
        if (power_status_ && power_status_->limit) powerLimit(power_status_->limit->watts);
    }
    if (!runtime_started_ || energy_busy_ || !power_read_ || !radio_read_) return;
    // Once after the start, so that the widgets are in the drawer when it first opens; then only for a limit set here.
    if (!energy_first_at_) energy_first_at_ = now + 4000;
    if (now >= energy_first_at_) coolingFind();
    const bool first = !power_status_ && now >= energy_first_at_;
    if (!first && (!power_limit_own_ || now < energy_watch_at_)) return;
    energy_busy_ = true;
    energy_watch_at_ = now + limit_watch_ms;
    struct Reading { power_plan::Status power; std::optional<radios::Status> radio; };
    runOnWorker([power = power_read_, radio = radio_read_, first] {
        return Reading{power(), first ? std::optional<radios::Status>(radio()) : std::nullopt};
    }, [epoch = energy_epoch_->load()](Launcher& app, std::optional<Reading> read) {
        app.energy_busy_ = false;
        if (read) app.energyRead(std::move(read->power), std::move(read->radio), epoch);
    });
}

// ---- Changing it ---------------------------------------------------------------------------------------
// `change` on a worker, then a fresh reading; the shown state is already what was asked for.
template <class Change> void Launcher::energyChange(Change change, const wchar_t* failed) {
    const auto epoch = energy_epoch_->fetch_add(1) + 1;
    struct Outcome { bool done = false; std::optional<power_plan::Status> power; std::optional<radios::Status> radio; };
    runOnWorker([change = std::move(change), power = power_read_, radio = radio_read_] {
        Outcome out;
        out.done = change();
        if (power) out.power = power();
        if (radio) out.radio = radio();
        return out;
    }, [epoch, failed](Launcher& app, std::optional<Outcome> out) {
        if (!out || !out->done) app.showNotification(NotificationKind::error, failed, tr(L"System na to nie pozwolił."));
        if (out) app.energyRead(std::move(out->power), std::move(out->radio), epoch);
    });
}

void Launcher::powerMode(Mode mode) {
    if (!power_status_ || power_status_->mode == mode) return;
    powerTouched();
    power_status_->mode = mode;
    energyChange([mode, set = power_mode_set_] { return set && set(mode); }, tr(L"Nie zmieniono trybu zasilania"));
    gamePowerKeep();
}

void Launcher::powerLimit(std::optional<int> watts) {
    power_limit_own_ = watts;
    energyChange([watts, set = power_limit_set_] { return set && set(watts); }, tr(L"Nie zmieniono limitu mocy"));
    gamePowerKeep();
}

// The slider and its switch: shown at once, set when the choice has settled.
void Launcher::powerLimitChoose(std::optional<int> watts) {
    if (!power_status_ || !power_status_->limit) return;
    auto& limit = *power_status_->limit;
    if (watts) watts = std::clamp(*watts, limit.minimum, limit.maximum);
    if (limit.watts == watts) { navigationBoundary(); return; }
    powerTouched();
    limit.watts = watts;
    power_limit_at_ = GetTickCount64() + limit_settles_ms;
    audio_.navigate();
}

void Launcher::radioSwitch(radios::Kind kind, bool on) {
    if (!radio_status_) return;
    auto& radio = kind == radios::Kind::wifi ? radio_status_->wifi : radio_status_->bluetooth;
    radio.on = on;
    if (kind == radios::Kind::wifi) radio_status_->signal.reset();
    energyChange([kind, on, set = radio_set_] { return set && set(kind, on); },
                 kind == radios::Kind::wifi ? tr(L"Nie przełączono Wi-Fi") : tr(L"Nie przełączono Bluetooth"));
}

// ---- For the time of a game ----------------------------------------------------------------------------
// The game the page is over, else the only one that runs.
std::string Launcher::gamePowerKey() const {
    if (overlay_target_) return game_sessions_.contains(overlay_target_->key) ? overlay_target_->key : std::string{};
    return game_sessions_.size() == 1 ? game_sessions_.begin()->first : std::string{};
}

LibraryState::GamePower Launcher::gamePowerNow() const {
    LibraryState::GamePower now;
    if (power_status_ && power_status_->mode) now.mode = power_plan::key(*power_status_->mode);
    if (power_status_ && power_status_->limit) now.watts = power_status_->limit->watts.value_or(0);
    return now;
}

// Before the first change made over a game: what comes back after it.
void Launcher::powerTouched() {
    const auto key = gamePowerKey();
    if (!key.empty()) game_power_sessions_.try_emplace(key, gamePowerNow());
}

// The game's own keeps up with what is chosen over it.
void Launcher::gamePowerKeep() {
    const auto key = gamePowerKey();
    if (key.empty() || !library_state_.game_power.contains(key)) return;
    auto now = gamePowerNow();
    now.fan = library_state_.game_power.at(key).fan;
    if (now.empty() || library_state_.game_power[key] == now) return;
    library_state_.game_power[key] = now;
    library_state_dirty_ = true;
    saveLibraryPreferences();
}

void Launcher::gamePowerRemember(bool on) {
    const auto key = gamePowerKey();
    if (key.empty() || !profileAllows(profiles::Action::settings)) return;
    const bool profiles_here = coolingOffered() && cooling_.initialized && cooling_.key == key;
    if (profiles_here && !cooling_.applied.gpu.during.empty()) {
        if (on) library_state_.gpu_profiles[key] = cooling_.applied.gpu;
        else library_state_.gpu_profiles.erase(key);
        library_state_dirty_ = true;
    }
    if (on) {
        auto now = gamePowerNow();
        if (profiles_here) now.fan = cooling_.applied.fan;
        if (!now.empty()) {
            library_state_.game_power[key] = now;
            game_power_sessions_.try_emplace(key, now);
        }
    } else library_state_.game_power.erase(key);
    library_state_dirty_ = true;
    saveLibraryPreferences();
}

void Launcher::gamePowerApply(const LibraryState::GamePower& wanted) {
    const auto mode = power_plan::modeOfKey(wanted.mode);
    if (!mode && wanted.watts < 0) return;
    const auto watts = wanted.watts > 0 ? std::optional<int>(wanted.watts) : std::nullopt;
    if (wanted.watts >= 0) power_limit_own_ = watts;
    energyChange([mode, watts, limit = wanted.watts >= 0, set_mode = power_mode_set_, set_limit = power_limit_set_] {
        bool done = true;
        if (mode) done = set_mode && set_mode(*mode); // First: a mode brings its own limits with it.
        if (limit) done = set_limit && set_limit(watts) && done;
        return done;
    }, tr(L"Nie zmieniono zasilania na czas gry"));
}

void Launcher::gamePowerStarted(const std::string& key) {
    const auto found = library_state_.game_power.find(key);
    if (found == library_state_.game_power.end() || game_power_sessions_.contains(key) || !power_read_) return;
    if (found->second.mode.empty() && found->second.watts < 0) return;
    launchFlagsNote(key, L"Power for this game: " + text_encoding::wide(found->second.mode) + (found->second.watts > 0 ? L" " + wattsText(found->second.watts) : L""));
    // What is on now is asked afresh: the last reading may be hours old. Another game's own does not become the usual.
    const auto other = std::find_if(game_power_sessions_.begin(), game_power_sessions_.end(), [&](const auto& one) { return library_state_.game_power.contains(one.first); });
    const auto before = other == game_power_sessions_.end() ? std::optional<LibraryState::GamePower>{} : other->second;
    game_power_sessions_[key] = before.value_or(gamePowerNow());
    runOnWorker([read = power_read_] { return read(); }, [key, before, wanted = found->second](Launcher& app, std::optional<power_plan::Status> read) {
        if (!app.game_power_sessions_.contains(key)) return; // Gone already.
        if (read) app.power_status_ = std::move(read);
        if (!before) app.game_power_sessions_[key] = app.gamePowerNow();
        app.gamePowerApply(wanted);
    });
}

void Launcher::gamePowerEnded(const std::string& key) {
    const auto found = game_power_sessions_.find(key);
    if (found == game_power_sessions_.end()) return;
    const auto back = found->second;
    game_power_sessions_.erase(found);
    if (!library_state_.game_power.contains(key)) return; // Changed for good, not for the game.
    const bool another = std::any_of(game_power_sessions_.begin(), game_power_sessions_.end(), [&](const auto& one) { return library_state_.game_power.contains(one.first); });
    if (!another) gamePowerApply(back);
}

// ---- The page ------------------------------------------------------------------------------------------
void Launcher::openDrawerPage(Page page, bool silent) {
    if (!friends_open_ || friends_list_ || plugin_drawer_active_) return;
    if (dashboard_editing_) dashboardEdit(false);
    drawer_page_ = {page, {}, -1, 0};
    drawer_page_asked_ = Id::note;
    if (page == Page::discord) { panel_.tool = 0; openWebDiscord(true); }
    drawerPageBuild();
    drawer_page_.reset();
    drawer_glide_.valid = false;
    if (!silent) audio_.context();
    invalidateGameOverlay(); InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::closeDrawerPage() {
    if (!drawer_page_) return;
    panelDevices(side_panel::Section::widgets); // Its list is not read any more.
    drawer_page_ = {};
    drawer_page_drag_ = false;
    drawer_glide_.valid = false;
    invalidateGameOverlay(); InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::drawerPageBuild() {
    if (!drawer_page_) return;
    std::vector<Row> rows;
    const bool may = profileAllows(profiles::Action::settings); // A child sees, and changes nothing.
    if (drawer_page_.page == Page::power && (power_status_ || coolingOffered())) {
        const power_plan::Status empty;
        const auto& power = power_status_ ? *power_status_ : empty;
        if (power.battery) {
            Row row{Id::battery, Kind::battery, std::to_wstring(power.battery->percent) + L"%"};
            row.value = power.battery->percent;
            row.on = power.battery->charging;
            const auto time = power_plan::duration(power.minutes);
            const auto state = power.battery->charging ? (time.empty() ? std::wstring(tr(L"Ładowanie")) : tr(L"Do pełna: ") + time)
                : power.plugged ? std::wstring(tr(L"Podłączony do prądu")) : time.empty() ? std::wstring(tr(L"Na baterii")) : tr(L"Zostało: ") + time;
            row.text = joined({state, power.watts > 0 ? drawText(power.watts) : std::wstring{}});
            rows.push_back(std::move(row));
        }
        if (!power.modes.empty()) {
            Row row{Id::mode, Kind::choice, tr(L"Tryb zasilania")};
            for (size_t i = 0; i < power.modes.size(); ++i) {
                row.options.emplace_back(modeName(power.modes[i]));
                if (power.mode == power.modes[i]) row.chosen = static_cast<int>(i);
            }
            row.enabled = may;
            rows.push_back(std::move(row));
        }
        if (power.limit) {
            const auto& limit = *power.limit;
            Row own{Id::limit, Kind::toggle, tr(L"Własny limit mocy (TDP)"), limit.watts ? tr(L"Mniej: ciszej i dłużej na baterii") : tr(L"Teraz ustala go producent.")};
            own.on = limit.watts.has_value(); own.enabled = may;
            rows.push_back(std::move(own));
            if (limit.watts) {
                Row slider{Id::watts, Kind::slider, wattsText(*limit.watts)};
                slider.value = *limit.watts; slider.minimum = limit.minimum; slider.maximum = limit.maximum; slider.enabled = may;
                rows.push_back(std::move(slider));
            }
        }
        coolingRows(rows);
        if (const auto key = gamePowerKey(); may && !key.empty() && (!gamePowerNow().empty() || coolingOffered())) {
            Row row{Id::remember, Kind::toggle, tr(L"Tylko dla tej gry")};
            for (const auto* games : {&public_library_, &private_category_.games})
                if (const auto game = std::find_if(games->begin(), games->end(), [&](const Game& one) { return gameKey(one) == key; }); row.text.empty() && game != games->end())
                    row.text = game->name;
            row.on = library_state_.game_power.contains(key) || (coolingOffered() && cooling_.remember);
            row.enabled = !cooling_.busy;
            rows.push_back(std::move(row));
        }
        if (may) rows.push_back({Id::system, Kind::action, tr(L"Ustawienia zasilania systemu")});
        if (power.low_power) rows.push_back({Id::note, Kind::note, {}, *power.low_power ? tr(L"Tryb niskiego zużycia energii jest włączony.") : tr(L"Tryb niskiego zużycia energii jest wyłączony.")});
#if !defined(_WIN32) && !defined(__APPLE__)
        else if (power.modes.empty()) rows.push_back({Id::note, Kind::note, {}, tr(L"Tryby zasilania wymagają power-profiles-daemon, TLP albo tuned.")});
#endif
    } else if (drawer_page_.page == Page::network && radio_status_) {
        const auto& radio = *radio_status_;
        if (radio.wifi.present) {
            Row row{Id::wifi, Kind::toggle, L"Wi-Fi"};
            row.on = radio.wifi.on;
            row.enabled = may && radio.wifi.switchable;
            row.lines = drawer_page_asked_ == Id::wifi ? 2 : 1;
            row.level = radio.wifi.on ? radio.signal.value_or(0) : -1;
            row.text = drawer_page_asked_ == Id::wifi ? std::wstring(tr(L"Trwa pobieranie. Naciśnij jeszcze raz, aby wyłączyć."))
                : !radio.wifi.switchable ? std::wstring(tr(L"Wyłączone przełącznikiem komputera"))
                : !radio.wifi.on ? std::wstring(tr(L"Wyłączone")) : radio.signal ? joined({tr(L"Połączono"), signalText(*radio.signal)}) : std::wstring(tr(L"Włączone, bez połączenia"));
            rows.push_back(std::move(row));
        }
        if (radio.bluetooth.present && radio.bluetooth.known) {
            Row row{Id::bluetooth, Kind::toggle, L"Bluetooth"};
            const auto pads = std::count_if(connected_pads_.begin(), connected_pads_.end(), [](const auto& pad) { return pad.bluetooth && pad.connected; });
            row.on = radio.bluetooth.on;
            row.lines = drawer_page_asked_ == Id::bluetooth ? 2 : 1;
            row.enabled = may && radio.bluetooth.switchable;
            row.text = drawer_page_asked_ == Id::bluetooth ? std::wstring(tr(L"Twój pad się rozłączy. Naciśnij jeszcze raz, aby wyłączyć."))
                : !radio.bluetooth.switchable ? std::wstring(tr(L"Wyłączony przełącznikiem komputera"))
                : !radio.bluetooth.on ? std::wstring(tr(L"Wyłączony")) : pads ? joined({tr(L"Włączony"), tr(L"pady: ") + std::to_wstring(pads)}) : std::wstring(tr(L"Włączony"));
            rows.push_back(std::move(row));
        }
        if (radio.bluetooth.present && (radio.bluetooth.on || !radio.bluetooth.known)) rows.push_back({Id::pair, Kind::action, tr(L"Sparuj urządzenie")});
        if (may) rows.push_back({Id::system, Kind::action, tr(L"Sieci w ustawieniach systemu")});
    }
    else panelRows(rows);
    drawer_page_.rebuild(std::move(rows));
    drawer_page_.scroll = drawer_page::Layout{drawer_page_, 0, drawerViewport().height}.ensureVisible();
}

void Launcher::drawerPageRepaint() {
    drawerPageBuild();
    invalidateGameOverlay(); InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::drawerPageMove(int horizontal, int vertical) {
    if (vertical) {
        if (panelCombined() && vertical < 0 && drawer_page_.focus <= 0) { navigationBoundary(); return; }
        if (!drawer_page_.move(vertical > 0 ? 1 : -1)) { navigationBoundary(); return; }
        drawer_page_asked_ = Id::note;
        audio_.navigate();
        if (drawer_page_.page == Page::music) {
            drawer_page_.scroll = drawer_page::Layout{drawer_page_, 0, drawerViewport().height}.ensureVisible();
            panelRepaint();
        } else drawerPageRepaint();
        return;
    }
    const auto* row = drawer_page_.focused();
    if (!row || !horizontal) { navigationBoundary(); return; }
    if (row->id == Id::mode) drawerPageChoose(row->chosen < 0 ? (horizontal > 0 ? 0 : static_cast<int>(row->options.size()) - 1) : row->chosen + horizontal);
    else if (row->id == Id::watts) { powerLimitChoose(row->value + horizontal); drawerPageRepaint(); }
    else if (!panelAdjust(Row(*row), horizontal)) navigationBoundary();
}

void Launcher::drawerPageChoose(int option) {
    if (!power_status_ || option < 0 || option >= static_cast<int>(power_status_->modes.size()) || power_status_->mode == power_status_->modes[static_cast<size_t>(option)]) {
        navigationBoundary();
        return;
    }
    powerMode(power_status_->modes[static_cast<size_t>(option)]);
    audio_.navigate();
    drawerPageRepaint();
}

void Launcher::drawerPageAccept() {
    const auto* row = drawer_page_.focused();
    if (!row) { friendsBack(); return; }
    if (panelPageAccept(Row(*row))) return;
    const auto id = row->id;
    const bool on = row->on;
    // Switching off what is in use is asked once more, in the row itself.
    const auto asked = [&](bool needed) {
        if (!on || !needed || drawer_page_asked_ == id) { drawer_page_asked_ = Id::note; return false; }
        drawer_page_asked_ = id;
        audio_.context();
        drawerPageRepaint();
        return true;
    };
    switch (id) {
    case Id::mode: drawerPageChoose((row->chosen + 1) % std::max(1, static_cast<int>(row->options.size()))); return;
    case Id::limit: {
        if (!power_status_ || !power_status_->limit) return;
        // Switched on at what the firmware usually has: the middle of its range.
        const auto& limit = *power_status_->limit;
        powerLimitChoose(on ? std::nullopt : std::optional<int>((limit.minimum + limit.maximum) / 2));
        break;
    }
    case Id::remember:
        if (!profileAllows(profiles::Action::settings) || cooling_.busy) return;
        cooling_.remember = !on;
        gamePowerRemember(!on);
        audio_.context();
        break;
    case Id::wifi: if (asked(downloadsMoving() > 0)) return; radioSwitch(radios::Kind::wifi, !on); audio_.context(); break;
    case Id::bluetooth: {
        const bool pad = std::any_of(connected_pads_.begin(), connected_pads_.end(), [](const auto& one) { return one.bluetooth && one.connected; });
        if (asked(pad && pad_input_)) return;
        radioSwitch(radios::Kind::bluetooth, !on);
        audio_.context();
        break;
    }
    case Id::pair: drawerPageDevices(devices::Panel::bluetooth); return;
    case Id::system: {
        const bool power = drawer_page_.page == Page::power;
        if (gameOverlayOpen()) overlayDashboard(); else closeFriends();
        if (execute_(hwnd_, GameAction{power ? L"ms-settings:powersleep" : L"ms-settings:network-wifi"}) <= 32)
            showNotification(NotificationKind::error, tr(L"Nie otwarto ustawień systemu"), {});
        return;
    }
    default: navigationBoundary(); return;
    }
    drawerPageRepaint();
}

// Kontrolery / Bluetooth, the full-screen panel; from over a game, which comes back after it.
void Launcher::drawerPageDevices(devices::Panel panel) {
    if (!gameOverlayOpen()) { closeFriends(); openDevices(panel); return; }
    const auto target = overlay_target_;
    overlayDashboard();
    openDevices(panel);
    overlay_return_ = target;
}

// `x` from the drawer's left edge.
void Launcher::drawerPageClick(float x, float y) {
    const drawer_page::Layout layout{drawer_page_, 0, drawerViewport().height};
    const int hit = layout.hit(x, y);
    if (hit == -2) return;
    if (hit == -1) { friendsBack(); return; }
    if (drawer_page_.focus != hit) drawer_page_asked_ = Id::note;
    drawer_page_.focus = hit;
    const auto& row = drawer_page_.rows[static_cast<size_t>(hit)];
    if (row.kind == Kind::player) {
        const auto card = layout.row(hit);
        const auto seek = drawer_page::Layout::playerSeekBar(card);
        if (music_.active && seek.contains(x, y)) {
            music_ui::NowPlaying np;
            musicFillNow(np);
            if (np.duration > 0.1) {
                const float frac = std::clamp((x - seek.left) / std::max(1.0f, seek.right - seek.left), 0.0f, 1.0f);
                musicSeek(frac * np.duration);
                panelRepaint();
                return;
            }
        }
        const int count = std::max(1, row.maximum);
        for (int i = 0; i < count; ++i)
            if ((row.compact && !i) || drawer_page::Layout::playerButton(card, i, count).contains(x, y) ||
                (i == drawer_page::Layout::playerPlay(count) && drawer_page::Layout::playerCover(card).contains(x, y))) { // The cover plays and pauses.
                drawer_page_.rows[static_cast<size_t>(hit)].chosen = i;
                drawerPageAccept();
                return;
            }
        panelRepaint();
        return;
    }
    if (row.kind == Kind::pad) { // Its buttons, and the rest of a connected one's card: its options.
        const int count = static_cast<int>(row.actions.size());
        for (int i = 0; i < count; ++i)
            if (drawer_page::Layout::padAction(layout.row(hit), i, count, row.compact).contains(x, y)) {
                if (panel_.pad_action != i) drawer_page_asked_ = Id::note;
                panel_.pad_action = i; drawerPageBuild(); drawerPageAccept();
                return;
            }
        if (count && row.on && row.actions.front() == Id::pad_options) {
            drawer_page_asked_ = Id::note; panel_.pad_action = 0; drawerPageBuild(); drawerPageAccept();
            return;
        }
        drawerPageRepaint();
        return;
    }
    if (row.kind == Kind::tools) {
        const int count = static_cast<int>(row.actions.size());
        for (int i = 0; i < count; ++i)
            if (drawer_page::Layout::tool(layout.row(hit), i, count).contains(x, y)) { if (panel_.tool != i) drawer_page_asked_ = Id::note; panel_.tool = i; drawerPageBuild(); drawerPageAccept(); return; }
        return;
    }
    if (row.kind == Kind::choice) {
        for (int i = 0; i < static_cast<int>(row.options.size()); ++i) if (layout.option(hit, i).contains(x, y)) {
            if (row.id == Id::fps_limit) panelLimit(i);
            else if (row.id == Id::fps) panelHudLevel(i);
            else if (losslessPanelSet(row.id, i)) audio_.navigate();
            else if (translatorPanelSet(row.id, i)) audio_.navigate();
            else drawerPageChoose(i);
            return;
        }
        drawerPageRepaint();
        return;
    }
    if (row.kind == Kind::slider) {
        drawer_page_drag_ = true;
        drawerPageDrag(x);
        return;
    }
    drawerPageAccept();
}

void Launcher::drawerPageHover(float x, float y) {
    if (!drawerPageOpen() || drawer_page_drag_ || x < 0 || x > friends_layout::drawer_width) return;
    const int hit = drawer_page::Layout{drawer_page_, 0, drawerViewport().height}.hit(x, y);
    if (hit < 0 || !drawer_page::focusable(drawer_page_.rows[static_cast<size_t>(hit)]) || (hit == drawer_page_.focus && panel_.rail < 0 && panel_.recent < 0)) return;
    drawer_page_asked_ = Id::note;
    drawer_page_.focus = hit; // Without scrolling to it: the row would run from under the pointer.
    panel_.rail = panel_.recent = -1;
    panelRepaint();
}

void Launcher::drawerPageDrag(float x) {
    if (!drawer_page_drag_ || !drawer_page_) return;
    const auto* row = drawer_page_.focused();
    if (!row || row->kind != Kind::slider) { drawer_page_drag_ = false; return; }
    const int value = drawer_page::Layout{drawer_page_, 0, drawerViewport().height}.valueAt(drawer_page_.focus, x);
    if (value != row->value) {
        if (row->id == Id::music_volume) musicSetVolume(static_cast<float>(value) / 100.0f);
        else if (row->id == Id::volume && panel_.devices) deviceVolume(*panel_.devices, static_cast<float>(value) / 100.0f);
        else if (row->id == Id::fps_own) panelLimitSet(value);
        else if (!losslessPanelSet(row->id, value)) powerLimitChoose(value);
    }
    drawerPageRepaint();
}
