// Moonlight client & Sunshine / Apollo streaming integration:
// - Settings page (Integracje i AI → Moonlight): client config, defaults, WoL, host test & PIN pairing.
// - Combined Play/Stream button action: opens the confirmation + expandable streaming settings modal.
// - Launches Moonlight CLI (`moonlight stream ...`) with per-game or default settings and optional Sunshine sync.
#include "launcher.hpp"
#include "../platform/moonlight.hpp"
#ifndef _WIN32
#include "../platform/process_spawn.hpp"
#endif
#include "../platform/text_encoding.hpp"

#include <algorithm>

using namespace settings_ui;
using stream_dialog_ui::Item;
using stream_dialog_ui::RowInfo;

namespace {
std::wstring resolutionLabel(int w, int h) {
    if (w <= 0 || h <= 0) return tr(L"Auto (ekran)");
    if (h == 2160) return L"4K (3840×2160)";
    return std::to_wstring(w) + L"×" + std::to_wstring(h);
}
std::wstring codecLabel(moonlight::Codec c) {
    switch (c) {
    case moonlight::Codec::h264: return L"H.264";
    case moonlight::Codec::hevc: return L"HEVC (H.265)";
    case moonlight::Codec::av1: return L"AV1";
    default: return tr(L"Auto");
    }
}
std::wstring audioLabel(moonlight::Audio a) {
    switch (a) {
    case moonlight::Audio::surround51: return L"5.1 Surround";
    case moonlight::Audio::surround71: return L"7.1 Surround";
    default: return tr(L"Stereo");
    }
}
std::wstring displayLabel(moonlight::DisplayMode d) {
    switch (d) {
    case moonlight::DisplayMode::borderless: return tr(L"Bez ramki");
    case moonlight::DisplayMode::window: return tr(L"Okno");
    default: return tr(L"Pełny ekran");
    }
}
int resolutionIndex(int w, int h) {
    for (size_t i = 0; i < moonlight::resolution_presets.size(); ++i)
        if (moonlight::resolution_presets[i].first == w && moonlight::resolution_presets[i].second == h)
            return static_cast<int>(i);
    return 0;
}
int fpsIndex(int fps) {
    for (size_t i = 0; i < moonlight::fps_presets.size(); ++i)
        if (moonlight::fps_presets[i] == fps) return static_cast<int>(i);
    return 1; // 60
}
int bitrateIndex(int kbps) {
    int best = 2, best_diff = 1000000;
    for (size_t i = 0; i < moonlight::bitrate_presets.size(); ++i) {
        const int diff = std::abs(moonlight::bitrate_presets[i] - kbps);
        if (diff < best_diff) { best_diff = diff; best = static_cast<int>(i); }
    }
    return best;
}
} // namespace

moonlight::StreamSettings Launcher::moonlightDefaults() const {
    moonlight::StreamSettings s;
    s.width = settings_.moonlight_width;
    s.height = settings_.moonlight_height;
    s.fps = settings_.moonlight_fps;
    s.bitrate_kbps = settings_.moonlight_bitrate;
    s.codec = static_cast<moonlight::Codec>(std::clamp(settings_.moonlight_codec, 0, 3));
    s.audio = static_cast<moonlight::Audio>(std::clamp(settings_.moonlight_audio, 0, 2));
    s.display = static_cast<moonlight::DisplayMode>(std::clamp(settings_.moonlight_display, 0, 2));
    s.hdr = settings_.moonlight_hdr;
    s.audio_on_host = settings_.moonlight_audio_on_host;
    s.virtual_display = settings_.moonlight_virtual_display;
    return s;
}

moonlight::StreamSettings Launcher::moonlightForGame(const Game& game) const {
    const auto key = gameKey(game);
    if (!key.empty()) {
        if (const auto it = settings_.moonlight_game_overrides.find(key); it != settings_.moonlight_game_overrides.end()) {
            if (const auto parsed = moonlight::parseOverride(it->second)) return *parsed;
        }
    }
    return moonlightDefaults();
}

std::wstring Launcher::moonlightEffectiveHost() const {
    if (!settings_.moonlight_host.empty()) return moonlight::normalizeHost(settings_.moonlight_host);
    if (!settings_.sunshine_url.empty()) return moonlight::normalizeHost(settings_.sunshine_url);
    return {};
}

moonlight::ClientInfo Launcher::moonlightDetectClient() const {
    if (moonlight_.detect_override) return moonlight_.detect_override(settings_.moonlight_path);
    return moonlight::detectClient(settings_.moonlight_path);
}

bool Launcher::moonlightButtonOffered(const Game& game) const {
    return settings_.moonlight_button && isGame(game) && game.kind != GameKind::catalog;
}

void Launcher::moonlightSettingsRows(std::vector<Row>& out) {
    const auto client = moonlightDetectClient();
    const auto host = moonlightEffectiveHost();

    {
        Row r{Id::moonlight_button, Control::toggle, tr(L"Przycisk Moonlight przy Graj / Instaluj"),
              tr(L"Dodaje zespolony przycisk streamingu Moonlight obok Graj i Instaluj. Kliknięcie pyta o start i pozwala rozwinąć ustawienia streamingu."),
              {}, settings_.moonlight_button};
        r.section = tr(L"Klient Moonlight (granie z innego PC)");
        out.push_back(std::move(r));
    }
    out.push_back({Id::moonlight_path, Control::text, tr(L"Klient Moonlight"),
        client.found() ? (std::wstring(tr(L"Wykryto: ")) + client.executable.wstring())
                       : std::wstring(tr(L"Nie wykryto automatycznie — wpisz ścieżkę do Moonlight.exe lub zostaw puste.")),
        !settings_.moonlight_path.empty() ? settings_.moonlight_path
        : client.found() ? client.executable.filename().wstring() : std::wstring(tr(L"Nie wykryto"))});
    out.push_back({Id::moonlight_host, Control::text, tr(L"Host streamingu (IP lub nazwa)"),
        tr(L"Adres komputera z Sunshine lub Apollo. Puste = używa adresu Sunshine / Apollo poniżej."),
        !host.empty() ? host : std::wstring(tr(L"Brak"))});
    out.push_back({Id::moonlight_host_mac, Control::text, tr(L"Adres MAC hosta (Wake-on-LAN)"),
        tr(L"Opcjonalny adres MAC (np. AA:BB:CC:DD:EE:FF) do zdalnego wybudzania komputera przed streamingiem."),
        settings_.moonlight_host_mac.empty() ? std::wstring(tr(L"Brak")) : settings_.moonlight_host_mac});
    if (!settings_.moonlight_host_mac.empty()) {
        out.push_back({Id::moonlight_wol, Control::action, tr(L"Wybudź hosta (Wake-on-LAN)"),
            tr(L"Wysyła pakiet Magic Packet do sieci lokalnej."), tr(L"Wybudź")});
    }

    // Streaming defaults
    {
        Row r{Id::moonlight_resolution, Control::choice, tr(L"Domyślna rozdzielczość"),
              tr(L"Rozdzielczość strumienia (możesz ją zmienić dla konkretnej gry w dialogu streamingu)."),
              resolutionLabel(settings_.moonlight_width, settings_.moonlight_height)};
        r.section = tr(L"Domyślne ustawienia streamingu");
        for (const auto& [w, h] : moonlight::resolution_presets) r.choices.push_back({resolutionLabel(w, h)});
        r.choice = resolutionIndex(settings_.moonlight_width, settings_.moonlight_height);
        out.push_back(std::move(r));
    }
    {
        Row r{Id::moonlight_fps, Control::choice, tr(L"Domyślne FPS"),
              tr(L"Docelowa liczba klatek na sekundę."),
              std::to_wstring(settings_.moonlight_fps) + L" FPS"};
        for (int f : moonlight::fps_presets) r.choices.push_back({std::to_wstring(f) + L" FPS"});
        r.choice = fpsIndex(settings_.moonlight_fps);
        out.push_back(std::move(r));
    }
    {
        Row r{Id::moonlight_bitrate, Control::choice, tr(L"Domyślny bitrate"),
              tr(L"Przepływność wideo. Wyższa = ostrzejszy obraz, wymaga szybszej sieci."),
              std::to_wstring(std::max(1, settings_.moonlight_bitrate / 1000)) + L" Mbps"};
        for (int b : moonlight::bitrate_presets) r.choices.push_back({std::to_wstring(b / 1000) + L" Mbps"});
        r.choice = bitrateIndex(settings_.moonlight_bitrate);
        out.push_back(std::move(r));
    }
    {
        Row r{Id::moonlight_codec, Control::choice, tr(L"Kodek wideo"),
              tr(L"HEVC i AV1 zapewniają lepszą jakość przy niższym bitrate."),
              codecLabel(static_cast<moonlight::Codec>(std::clamp(settings_.moonlight_codec, 0, 3)))};
        for (int i = 0; i < 4; ++i) r.choices.push_back({codecLabel(static_cast<moonlight::Codec>(i))});
        r.choice = std::clamp(settings_.moonlight_codec, 0, 3);
        out.push_back(std::move(r));
    }
    {
        Row r{Id::moonlight_audio, Control::choice, tr(L"Dźwięk"),
              tr(L"Układ kanałów dźwięku w strumieniu."),
              audioLabel(static_cast<moonlight::Audio>(std::clamp(settings_.moonlight_audio, 0, 2)))};
        for (int i = 0; i < 3; ++i) r.choices.push_back({audioLabel(static_cast<moonlight::Audio>(i))});
        r.choice = std::clamp(settings_.moonlight_audio, 0, 2);
        out.push_back(std::move(r));
    }
    {
        Row r{Id::moonlight_display, Control::choice, tr(L"Tryb wyświetlania"),
              tr(L"Sposób otwarcia okna klienta Moonlight."),
              displayLabel(static_cast<moonlight::DisplayMode>(std::clamp(settings_.moonlight_display, 0, 2)))};
        for (int i = 0; i < 3; ++i) r.choices.push_back({displayLabel(static_cast<moonlight::DisplayMode>(i))});
        r.choice = std::clamp(settings_.moonlight_display, 0, 2);
        out.push_back(std::move(r));
    }
    out.push_back({Id::moonlight_hdr, Control::toggle, tr(L"HDR w streamingu"),
        tr(L"Wymaga obsługi HDR na hoście (Sunshine / Apollo) oraz ekranie klienta."), {}, settings_.moonlight_hdr});
    out.push_back({Id::moonlight_audio_on_host, Control::toggle, tr(L"Odtwarzaj dźwięk też na hoście"),
        tr(L"Nie wycisza głośników na komputerze hostującym grę."), {}, settings_.moonlight_audio_on_host});
    out.push_back({Id::moonlight_virtual_display, Control::toggle, tr(L"Wirtualny ekran (Apollo)"),
        tr(L"Przy synchronizacji z Apollo oznacza aplikacje flagą virtual-display, aby automatycznie dopasować ekran klienta."), {}, settings_.moonlight_virtual_display});

    // Host section (Sunshine / Apollo / Vibepollo)
    {
        Row r{Id::sunshine_enabled, Control::toggle, tr(L"Integracja Sunshine / Apollo"),
              sunshine_syncing_ ? std::wstring(tr(L"Synchronizacja z hostem…"))
              : (!sunshine_status_.empty() ? sunshine_status_
                                           : std::wstring(tr(L"Dodaje Launchme do Sunshine, Apollo, Vibepollo lub innego forka. Gry dodasz we Właściwościach gry."))),
              {}, settings_.sunshine_enabled};
        r.section = tr(L"Host Sunshine / Apollo / Vibepollo");
        out.push_back(std::move(r));
    }
    out.push_back({Id::sunshine_url, Control::text, tr(L"Adres Sunshine / Apollo"),
        tr(L"Np. https://127.0.0.1:47990 lub https://192.168.1.50:47990."),
        settings_.sunshine_url.empty() ? std::wstring(L"https://127.0.0.1:47990") : settings_.sunshine_url});
    out.push_back({Id::sunshine_user, Control::text, tr(L"Użytkownik Sunshine / Apollo"),
        tr(L"Nazwa konta w panelu webowym Sunshine lub Apollo."),
        settings_.sunshine_user.empty() ? std::wstring(tr(L"Brak")) : settings_.sunshine_user});
    out.push_back({Id::sunshine_password, Control::secret, tr(L"Hasło Sunshine / Apollo"),
        tr(L"Zapisywane w postaci zaszyfrowanej."),
        userSecret(L"SUNSHINE_PASSWORD", L"sunshine_password.txt").empty() ? std::wstring(tr(L"Brak")) : std::wstring(tr(L"Zapisane"))});
    out.push_back({Id::sunshine_test, Control::action, tr(L"Testuj połączenie z hostem"),
        moonlight_.host_testing ? std::wstring(tr(L"Łączenie z hostem…"))
        : (!moonlight_.host_test_status.empty() ? moonlight_.host_test_status
                                                : std::wstring(tr(L"Wykrywa Sunshine lub Apollo oraz liczbę skonfigurowanych aplikacji i klientów."))),
        tr(L"Testuj")});
    out.push_back({Id::sunshine_pair_pin, Control::action, tr(L"Paruj klienta Moonlight / Artemis (PIN)"),
        tr(L"Wpisz 4-cyfrowy kod PIN wyświetlony na telefonie (Artemis) lub innym urządzeniu (Moonlight), aby sparować go z hostem."),
        tr(L"Wpisz PIN")});
}

bool Launcher::moonlightSettingChoose(const Row& row) {
    if (row.id == Id::moonlight_resolution) {
        const auto& [w, h] = moonlight::resolution_presets[std::clamp<size_t>(settings_state_.choice, 0, moonlight::resolution_presets.size() - 1)];
        settings_.moonlight_width = w;
        settings_.moonlight_height = h;
    } else if (row.id == Id::moonlight_fps) {
        settings_.moonlight_fps = moonlight::fps_presets[std::clamp<size_t>(settings_state_.choice, 0, moonlight::fps_presets.size() - 1)];
    } else if (row.id == Id::moonlight_bitrate) {
        settings_.moonlight_bitrate = moonlight::bitrate_presets[std::clamp<size_t>(settings_state_.choice, 0, moonlight::bitrate_presets.size() - 1)];
    } else if (row.id == Id::moonlight_codec) {
        settings_.moonlight_codec = std::clamp(settings_state_.choice, 0, 3);
    } else if (row.id == Id::moonlight_audio) {
        settings_.moonlight_audio = std::clamp(settings_state_.choice, 0, 2);
    } else if (row.id == Id::moonlight_display) {
        settings_.moonlight_display = std::clamp(settings_state_.choice, 0, 2);
    } else return false;
    settings_state_.editing = false;
    settingsChanged();
    return true;
}

bool Launcher::moonlightSettingToggle(const Row& row) {
    if (row.id == Id::moonlight_button) {
        settings_.moonlight_button = !settings_.moonlight_button;
        settingsChanged(); audio_.context();
        if (settingsOpen()) buildSettingsRows();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    if (row.id == Id::moonlight_hdr) {
        settings_.moonlight_hdr = !settings_.moonlight_hdr;
        settingsChanged(); audio_.context();
        if (settingsOpen()) buildSettingsRows();
        return true;
    }
    if (row.id == Id::moonlight_audio_on_host) {
        settings_.moonlight_audio_on_host = !settings_.moonlight_audio_on_host;
        settingsChanged(); audio_.context();
        if (settingsOpen()) buildSettingsRows();
        return true;
    }
    if (row.id == Id::moonlight_virtual_display) {
        settings_.moonlight_virtual_display = !settings_.moonlight_virtual_display;
        settingsChanged(); audio_.context();
        if (settingsOpen()) buildSettingsRows();
        return true;
    }
    if (row.id == Id::moonlight_path) {
        settingsTextRow(settings_.moonlight_path, [this](const std::wstring& value) {
            if (value.size() > 512) return false;
            settings_.moonlight_path = value;
            return true;
        }, false);
        return true;
    }
    if (row.id == Id::moonlight_host) {
        settingsTextRow(settings_.moonlight_host, [this](const std::wstring& value) {
            if (value.size() > 256) return false;
            settings_.moonlight_host = moonlight::normalizeHost(value);
            return true;
        }, false);
        return true;
    }
    if (row.id == Id::moonlight_host_mac) {
        settingsTextRow(settings_.moonlight_host_mac, [this](const std::wstring& value) {
            if (value.size() > 32) return false;
            if (!value.empty() && !moonlight::parseMac(value)) return false;
            settings_.moonlight_host_mac = value;
            return true;
        }, false);
        return true;
    }
    if (row.id == Id::moonlight_wol) {
        std::string err;
        if (moonlight::sendWakeOnLan(settings_.moonlight_host_mac, &err)) {
            showNotification(NotificationKind::download, L"Moonlight · Wake-on-LAN", tr(L"Wysłano pakiet wybudzania hosta."));
        } else {
            showNotification(NotificationKind::error, L"Moonlight · Wake-on-LAN", text_encoding::wideLenient(err));
        }
        audio_.context();
        return true;
    }
    if (row.id == Id::sunshine_test) {
        sunshineTestConnection();
        audio_.context();
        return true;
    }
    if (row.id == Id::sunshine_pair_pin) {
        settingsTextRow(L"", [this](const std::wstring& value) {
            const std::string pin = text_encoding::utf8Lenient(value);
            if (pin.size() != 4 || !std::all_of(pin.begin(), pin.end(), [](unsigned char c) { return std::isdigit(c) != 0; }))
                return false;
            sunshinePairClientPin(pin);
            return true;
        }, false);
        return true;
    }
    return false;
}

void Launcher::sunshineTestConnection() {
    const std::wstring url = settings_.sunshine_url.empty() ? L"https://127.0.0.1:47990" : settings_.sunshine_url;
    const std::string user = text_encoding::utf8Lenient(settings_.sunshine_user);
    const std::string pass = text_encoding::utf8Lenient(userSecret(L"SUNSHINE_PASSWORD", L"sunshine_password.txt"));
    if (user.empty() || pass.empty()) {
        moonlight_.host_test_status = tr(L"Uzupełnij użytkownika i hasło Sunshine / Apollo.");
        showNotification(NotificationKind::error, L"Sunshine / Apollo", moonlight_.host_test_status);
        if (settingsOpen()) buildSettingsRows();
        return;
    }
    moonlight_.host_testing = true;
    moonlight_.host_test_status = tr(L"Łączenie z hostem…");
    if (settingsOpen()) buildSettingsRows();
    auto post = uiPost();
    work_.start([post, alive = alive_, url, user, pass] {
        if (!alive->load()) return;
        const auto session = sunshine::connect(url, {user, pass});
        if (!session.ok()) {
            const std::wstring msg = text_encoding::wideLenient(session.error.empty() ? "Connection failed" : session.error);
            post([msg](Launcher& self) {
                self.moonlight_.host_testing = false;
                self.moonlight_.host_test_status = msg;
                self.showNotification(NotificationKind::error, L"Sunshine / Apollo", msg);
                if (self.settingsOpen()) self.buildSettingsRows();
            });
            return;
        }
        const auto apps = sunshine::listApps(session);
        const auto clients = sunshine::listClients(session);
        const std::wstring kind = session.kind == sunshine::HostKind::apollo ? L"Apollo" : L"Sunshine";
        const size_t app_count = apps ? apps->size() : 0;
        const size_t client_count = clients ? clients->size() : 0;
        post([kind, app_count, client_count](Launcher& self) {
            self.moonlight_.host_testing = false;
            self.moonlight_.host_test_status = kind + L" · " + tr(L"Połączono") + L" (" +
                std::to_wstring(app_count) + L" " + tr(L"aplikacji") + L", " +
                std::to_wstring(client_count) + L" " + tr(L"klientów") + L")";
            self.showNotification(NotificationKind::download, kind, self.moonlight_.host_test_status);
            if (self.settingsOpen()) self.buildSettingsRows();
        });
    });
}

void Launcher::sunshinePairClientPin(const std::string& pin) {
    const std::wstring url = settings_.sunshine_url.empty() ? L"https://127.0.0.1:47990" : settings_.sunshine_url;
    const std::string user = text_encoding::utf8Lenient(settings_.sunshine_user);
    const std::string pass = text_encoding::utf8Lenient(userSecret(L"SUNSHINE_PASSWORD", L"sunshine_password.txt"));
    if (user.empty() || pass.empty()) {
        showNotification(NotificationKind::error, L"Sunshine / Apollo", tr(L"Podaj użytkownika i hasło Sunshine / Apollo przed parowaniem."));
        return;
    }
    moonlight_.pairing_busy = true;
    auto post = uiPost();
    work_.start([post, alive = alive_, url, user, pass, pin] {
        if (!alive->load()) return;
        const auto session = sunshine::connect(url, {user, pass});
        std::string err;
        const bool ok = session.ok() && sunshine::pairPin(session, pin, "Launchme", nullptr, &err);
        if (!session.ok() && err.empty()) err = session.error;
        const std::wstring kind = session.kind == sunshine::HostKind::apollo ? L"Apollo" : L"Sunshine";
        post([ok, kind, err](Launcher& self) {
            self.moonlight_.pairing_busy = false;
            if (ok) self.showNotification(NotificationKind::download, kind, tr(L"Klient sparowany pomyślnie."));
            else self.showNotification(NotificationKind::error, kind, text_encoding::wideLenient(err.empty() ? "PIN rejected" : err));
        });
    });
}

// ---- Moonlight Streaming Dialog ----------------------------------------------------------------

void Launcher::streamDialogRebuildRows() {
    auto& st = moonlight_.dialog;
    auto& rows = moonlight_.rows;
    rows.clear();
    const auto& s = st.settings;
    rows.push_back({Item::row_host, tr(L"Host streamingu"), st.host_address.empty() ? std::wstring(tr(L"Nie skonfigurowano")) : st.host_address});
    rows.push_back({Item::row_app, tr(L"Aplikacja na hoście"), st.app_name});
    rows.push_back({Item::row_resolution, tr(L"Rozdzielczość"), resolutionLabel(s.width, s.height)});
    rows.push_back({Item::row_fps, tr(L"Liczba klatek (FPS)"), std::to_wstring(s.fps) + L" FPS"});
    rows.push_back({Item::row_bitrate, tr(L"Bitrate wideo"), std::to_wstring(std::max(1, s.bitrate_kbps / 1000)) + L" Mbps"});
    rows.push_back({Item::row_codec, tr(L"Kodek wideo"), codecLabel(s.codec)});
    rows.push_back({Item::row_audio, tr(L"Dźwięk"), audioLabel(s.audio)});
    rows.push_back({Item::row_display, tr(L"Tryb wyświetlania"), displayLabel(s.display)});
    rows.push_back({Item::row_hdr, tr(L"HDR"), {}, true, s.hdr});
    rows.push_back({Item::row_audio_on_host, tr(L"Dźwięk też na hoście"), {}, true, s.audio_on_host});
    rows.push_back({Item::row_virtual_display, tr(L"Wirtualny ekran (Apollo)"), {}, true, s.virtual_display});
    rows.push_back({Item::row_remember_game, tr(L"Zapamiętaj ustawienia dla tej gry"), {}, true, st.remember_for_game});
    if (st.has_wol) {
        rows.push_back({Item::row_wol, tr(L"Wybudź hosta (Wake-on-LAN)"), tr(L"Wyślij teraz"), false, false, true});
    }
}

void Launcher::openStreamDialog(const Game& game) {
    if (!isGame(game)) return;
    moonlight_.target_game = game;
    auto& st = moonlight_.dialog;
    st = {};
    st.open = true;
    st.expanded = false;
    st.game_key = gameKey(game);
    st.game_name = game.name;
    st.host_address = moonlightEffectiveHost();
    st.has_wol = !settings_.moonlight_host_mac.empty() && moonlight::parseMac(settings_.moonlight_host_mac).has_value();
    st.client_found = moonlightDetectClient().found();
    st.game_on_host = settings_.sunshine_games.contains(st.game_key);
    st.sync_available = settings_.sunshine_enabled && !settings_.sunshine_user.empty();
    st.app_name = st.game_on_host ? game.name : (st.sync_available ? game.name : L"Launchme");
    st.settings = moonlightForGame(game);
    st.remember_for_game = true;
    st.focus = 0; // Streamuj teraz
    st.hover = -1;
    st.scroll = 0;
    if (!st.client_found) st.status_note = tr(L"Nie wykryto klienta Moonlight — ustaw ścieżkę w Ustawienia → Integracje i AI → Moonlight.");
    else if (st.host_address.empty()) st.status_note = tr(L"Brak adresu hosta — ustaw w Ustawienia → Integracje i AI → Moonlight.");
    streamDialogRebuildRows();
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::closeStreamDialog() {
    if (!moonlight_.dialog.open) return;
    moonlight_.dialog.open = false;
    moonlight_.dialog.expanded = false;
    moonlight_.dialog.hover = -1;
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::streamDialogStepSetting(int row_index, int step) {
    if (row_index < 0 || row_index >= static_cast<int>(moonlight_.rows.size())) return;
    auto& st = moonlight_.dialog;
    auto& s = st.settings;
    const auto item = moonlight_.rows[static_cast<size_t>(row_index)].item;
    auto wrap = [&](int idx, int count) { return ((idx + step) % count + count) % count; };
    switch (item) {
    case Item::row_app: {
        const std::vector<std::wstring> choices = {st.game_name, L"Launchme", L"Desktop"};
        int cur = 0;
        for (size_t i = 0; i < choices.size(); ++i) if (choices[i] == st.app_name) cur = static_cast<int>(i);
        st.app_name = choices[static_cast<size_t>(wrap(cur, static_cast<int>(choices.size())))];
        break;
    }
    case Item::row_resolution: {
        const int idx = wrap(resolutionIndex(s.width, s.height), static_cast<int>(moonlight::resolution_presets.size()));
        s.width = moonlight::resolution_presets[static_cast<size_t>(idx)].first;
        s.height = moonlight::resolution_presets[static_cast<size_t>(idx)].second;
        break;
    }
    case Item::row_fps: {
        const int idx = wrap(fpsIndex(s.fps), static_cast<int>(moonlight::fps_presets.size()));
        s.fps = moonlight::fps_presets[static_cast<size_t>(idx)];
        break;
    }
    case Item::row_bitrate: {
        const int idx = wrap(bitrateIndex(s.bitrate_kbps), static_cast<int>(moonlight::bitrate_presets.size()));
        s.bitrate_kbps = moonlight::bitrate_presets[static_cast<size_t>(idx)];
        break;
    }
    case Item::row_codec:
        s.codec = static_cast<moonlight::Codec>(wrap(static_cast<int>(s.codec), 4));
        break;
    case Item::row_audio:
        s.audio = static_cast<moonlight::Audio>(wrap(static_cast<int>(s.audio), 3));
        break;
    case Item::row_display:
        s.display = static_cast<moonlight::DisplayMode>(wrap(static_cast<int>(s.display), 3));
        break;
    case Item::row_hdr: s.hdr = !s.hdr; break;
    case Item::row_audio_on_host: s.audio_on_host = !s.audio_on_host; break;
    case Item::row_virtual_display: s.virtual_display = !s.virtual_display; break;
    case Item::row_remember_game: st.remember_for_game = !st.remember_for_game; break;
    case Item::row_wol: {
        std::string err;
        if (moonlight::sendWakeOnLan(settings_.moonlight_host_mac, &err))
            st.status_note = tr(L"Wysłano pakiet Wake-on-LAN.");
        else
            st.status_note = text_encoding::wideLenient(err);
        break;
    }
    default: return;
    }
    streamDialogRebuildRows();
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::streamDialogAccept() {
    auto& st = moonlight_.dialog;
    if (!st.open) return;
    if (st.focus == 0) {
        launchMoonlightStream();
    } else if (st.focus == 1) {
        st.expanded = !st.expanded;
        st.scroll = 0;
        streamDialogRebuildRows();
        audio_.context();
        InvalidateRect(hwnd_, nullptr, FALSE);
    } else if (st.focus == 2) {
        closeStreamDialog();
    } else if (st.expanded && st.focus >= 3) {
        streamDialogStepSetting(st.focus - 3, 1);
    }
}

void Launcher::launchMoonlightStream() {
    auto& st = moonlight_.dialog;
    if (!st.open) return;
    if (st.host_address.empty()) {
        st.status_note = tr(L"Ustaw adres hosta w Ustawieniach → Integracje i AI → Moonlight.");
        showNotification(NotificationKind::error, L"Moonlight", st.status_note);
        navigationBoundary();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    const auto client = moonlightDetectClient();
    if (!client.found() && !moonlight_.launch_override) {
        st.status_note = tr(L"Nie znaleziono klienta Moonlight. Zainstaluj Moonlight lub podaj ścieżkę w ustawieniach.");
        showNotification(NotificationKind::error, L"Moonlight", st.status_note);
        navigationBoundary();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (st.remember_for_game && !st.game_key.empty()) {
        settings_.moonlight_game_overrides[st.game_key] = moonlight::serializeOverride(st.settings);
        settingsChanged();
    }
    // If Sunshine integration is active and streaming directly by game name not yet synced, register it asynchronously.
    if (st.sync_available && !st.game_on_host && st.app_name == st.game_name && moonlight_.target_game.installed) {
        settings_.sunshine_games.insert(st.game_key);
        settingsChanged();
        sunshineSyncGameShortcut(moonlight_.target_game, true);
    }
    const auto args = moonlight::buildStreamArgs(st.host_address, st.app_name, st.settings, client.prefix_args);
    bool ok = false;
    if (moonlight_.launch_override) {
        ok = moonlight_.launch_override(client.executable, args);
    } else {
        const std::wstring cmdline = moonlight::formatCommandLine(args);
        const auto exe = client.executable.wstring();
        const auto dir = client.executable.parent_path().wstring();
        ok = execute_(hwnd_, GameAction{exe, cmdline, dir, ActionKind::open_client}) > 32;
    }
    if (ok) {
        showNotification(NotificationKind::download, L"Moonlight",
                         st.game_name + L" · " + st.host_address + L" (" + moonlight::summaryLabel(st.settings) + L")");
        st.open = false;
        st.expanded = false;
        audio_.launch();
    } else {
        st.status_note = tr(L"Nie udało się uruchomić klienta Moonlight.");
        showNotification(NotificationKind::error, L"Moonlight", st.status_note);
        navigationBoundary();
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::streamDialogKey(WPARAM key, bool repeated) {
    auto& st = moonlight_.dialog;
    if (!st.open) return;
    const int row_count = st.expanded ? static_cast<int>(moonlight_.rows.size()) : 0;
    const auto vp = renderer_.viewport();
    const stream_dialog_ui::Layout layout{vp.width, vp.height, st.expanded, row_count, st.scroll};
    if (key == VK_ESCAPE) { closeStreamDialog(); return; }
    if (key == VK_RETURN && !repeated) { streamDialogAccept(); return; }
    if (key == VK_LEFT || key == VK_RIGHT) {
        const int dir = key == VK_RIGHT ? 1 : -1;
        if (st.focus < 3) {
            st.focus = (st.focus + dir + 3) % 3;
            audio_.navigate();
            InvalidateRect(hwnd_, nullptr, FALSE);
        } else if (st.expanded) {
            streamDialogStepSetting(st.focus - 3, dir);
        }
        return;
    }
    if (key == VK_UP || key == VK_DOWN) {
        if (!st.expanded || row_count == 0) {
            st.focus = (st.focus + (key == VK_DOWN ? 1 : 2)) % 3;
        } else if (key == VK_DOWN) {
            if (st.focus < 3) st.focus = 3;
            else if (st.focus + 1 < 3 + row_count) ++st.focus;
            else st.focus = 0;
        } else {
            if (st.focus < 3) st.focus = 3 + row_count - 1;
            else if (st.focus > 3) --st.focus;
            else st.focus = 0;
        }
        if (st.focus >= 3) st.scroll = layout.revealRow(st.focus - 3, st.scroll);
        audio_.navigate();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void Launcher::streamDialogPad(int dx, int dy, bool accept, bool cancel) {
    if (!moonlight_.dialog.open) return;
    if (cancel) { closeStreamDialog(); return; }
    if (accept) { streamDialogAccept(); return; }
    if (dx) streamDialogKey(dx > 0 ? VK_RIGHT : VK_LEFT, false);
    else if (dy) streamDialogKey(dy > 0 ? VK_DOWN : VK_UP, false);
}

void Launcher::streamDialogClick(float x, float y) {
    auto& st = moonlight_.dialog;
    if (!st.open) return;
    const int row_count = st.expanded ? static_cast<int>(moonlight_.rows.size()) : 0;
    const auto vp = renderer_.viewport();
    const stream_dialog_ui::Layout layout{vp.width, vp.height, st.expanded, row_count, st.scroll};
    if (!layout.panel().contains(x, y)) { closeStreamDialog(); return; }
    const int hit = layout.hit(x, y);
    if (hit < 0) return;
    st.focus = hit;
    streamDialogAccept();
}

void Launcher::streamDialogHover(float x, float y) {
    auto& st = moonlight_.dialog;
    if (!st.open) return;
    const int row_count = st.expanded ? static_cast<int>(moonlight_.rows.size()) : 0;
    const auto vp = renderer_.viewport();
    const stream_dialog_ui::Layout layout{vp.width, vp.height, st.expanded, row_count, st.scroll};
    const int hit = layout.hit(x, y);
    if (hit != st.hover) {
        st.hover = hit;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void Launcher::streamDialogWheel(int delta) {
    auto& st = moonlight_.dialog;
    if (!st.open || !st.expanded) return;
    const int row_count = static_cast<int>(moonlight_.rows.size());
    const auto vp = renderer_.viewport();
    const stream_dialog_ui::Layout layout{vp.width, vp.height, st.expanded, row_count, st.scroll};
    const float next = std::clamp(st.scroll - static_cast<float>(delta) * 0.4f, 0.0f, layout.maxScroll());
    if (next != st.scroll) {
        st.scroll = next;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}
