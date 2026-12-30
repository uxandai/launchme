// Ustawienia → System → Kopia i przenoszenie → Przenieś dane po sieci lokalnej (Page::transfer_lan):
// on-demand 60-second receiver (LAN IP + 6-digit PIN + 3-attempt limit) and encrypted sender
// reusing profile_transfer export/import with a handshake-derived secret.
#include "launcher.hpp"
#include "../platform/diagnostics.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <filesystem>
#include <utility>

using namespace settings_ui;
using profile_transfer::Part;
using TJob = launcher_state::TransferState::Job;
using RPhase = lan_transfer::ReceiveProgress::Phase;
using SPhase = lan_transfer::SendProgress::Phase;

namespace {
const wchar_t* lanPartTitle(Part part) {
    switch (part) {
    case Part::settings: return trKey(L"Ustawienia");
    case Part::library: return trKey(L"Biblioteka");
    case Part::artwork: return trKey(L"Wybrane grafiki");
    case Part::artwork_cache: return trKey(L"Pobrane grafiki");
    case Part::keys: return trKey(L"Klucze usług");
    case Part::accounts: return trKey(L"Sesje sklepów");
    case Part::plugins: return trKey(L"Pluginy");
    case Part::companion: return trKey(L"Asystent");
    }
    return L"";
}

const wchar_t* lanPartDescription(Part part) {
    switch (part) {
    case Part::settings: return trKey(L"Wygląd, foldery bibliotek i opcje. Okno i monitor zostają z tego komputera.");
    case Part::library: return trKey(L"Czas gry, kolekcje, ulubione, ukryte i gry dodane ręcznie.");
    case Part::artwork: return trKey(L"Okładki, tła i loga wybrane lub dodane ręcznie.");
    case Part::artwork_cache: return trKey(L"Wszystkie pobrane grafiki: bez nich pobiorą się ponownie.");
    case Part::keys: return trKey(L"Steam Web API, SteamGridDB, RAWG, ScreenScraper i inne.");
    case Part::accounts: return trKey(L"Zalogowane sklepy (GOG, Epic, Amazon, Xbox). Uwaga: równoczesne używanie tej samej sesji na dwóch urządzeniach może wylogować jedno z nich.");
    case Part::plugins: return trKey(L"Zainstalowane pluginy i ich dane.");
    case Part::companion: return trKey(L"Postać asystenta, jej pamięć i rozmowy.");
    }
    return L"";
}

std::wstring formatSize(uint64_t bytes) {
    const double megabytes = bytes / (1024.0 * 1024.0);
    wchar_t text[32]{};
    if (bytes < 1024 * 1024) swprintf(text, std::size(text), L"%llu KB", static_cast<unsigned long long>((bytes + 1023) / 1024));
    else swprintf(text, std::size(text), megabytes < 10 ? L"%.1f MB" : L"%.0f MB", megabytes);
    return text;
}

std::wstring formatAmount(size_t files, uint64_t bytes) {
    return tr(L"Pliki: ") + std::to_wstring(files) + L" · " + formatSize(bytes);
}

std::string digitsOnly(std::wstring_view text) {
    std::string out;
    for (wchar_t ch : text) if (ch >= L'0' && ch <= L'9') out.push_back(static_cast<char>(ch));
    return out;
}

std::wstring formatPinDisplay(std::wstring_view raw) {
    std::wstring digits;
    for (wchar_t ch : raw) if (ch >= L'0' && ch <= L'9') digits.push_back(ch);
    if (digits.size() == 6) return digits.substr(0, 3) + L" " + digits.substr(3);
    return std::wstring(raw);
}
} // namespace

void Launcher::transferClearLanTemp() {
    if (!transfer_.lan_temp_zip.empty()) {
        std::error_code ec;
        std::filesystem::remove(transfer_.lan_temp_zip, ec);
        transfer_.lan_temp_zip.clear();
    }
    lan_transfer::crypto::wipe(transfer_.lan_secret);
    transfer_.lan_peer.clear();
}

std::vector<Row> Launcher::lanTransferRows() const {
    const auto& t = transfer_;
    std::vector<Row> rows;
    std::wstring section;
    const auto add = [&](Row row) {
        if (!section.empty()) { row.section = std::move(section); section.clear(); }
        rows.push_back(std::move(row));
    };

    const bool busy = t.job != TJob::none && t.job != TJob::measuring;

    // Live LAN status row (listening with IP + PIN + countdown, receiving, or sending).
    if (t.job == TJob::lan_receiving) {
        if (t.lan_receive_phase == RPhase::listening) {
            const std::wstring pin_text = t.lan_receive_pin.empty() ? std::wstring(L"…") : formatPinDisplay(t.lan_receive_pin);
            std::wstring title = tr(L"PIN: ") + pin_text + L"   ·   " + std::to_wstring(std::max(0, t.lan_receive_seconds)) + L" s";
            std::wstring desc = tr(L"Adres IP: ") + (t.lan_receive_ip.empty() ? std::wstring(L"…") : t.lan_receive_ip);
            if (t.lan_receive_port != 0 && t.lan_receive_port != lan_transfer::default_port)
                desc += L":" + std::to_wstring(t.lan_receive_port);
            if (!t.lan_receive_extra_ips.empty()) {
                desc += tr(L" (inne: ");
                for (size_t i = 0; i < t.lan_receive_extra_ips.size() && i < 2; ++i)
                    desc += (i ? L", " : L"") + t.lan_receive_extra_ips[i];
                desc += L")";
            }
            desc += tr(L" · Pozostałe próby: ") + std::to_wstring(t.lan_receive_attempts) +
                    tr(L". Wpisz ten adres i PIN na drugim urządzeniu.");
            Row row{Id::transfer_status, Control::action, std::move(title), std::move(desc), tr(L"Anuluj")};
            row.progress = std::clamp(static_cast<float>(t.lan_receive_seconds) / static_cast<float>(lan_transfer::default_timeout_seconds), 0.0f, 1.0f);
            row.lines = 3;
            add(std::move(row));
        } else {
            const std::wstring title = t.lan_receive_phase == RPhase::preparing
                ? tr(L"Nadawca przygotowuje dane: ") + t.lan_peer
                : tr(L"Odbieranie danych od: ") + t.lan_peer;
            Row row{Id::transfer_status, Control::action, title,
                    t.total ? formatSize(t.done) + L" / " + formatSize(t.total) : std::wstring(tr(L"Szyfrowane połączenie nawiązane…")),
                    tr(L"Anuluj")};
            row.progress = t.total ? static_cast<float>(static_cast<double>(t.done) / static_cast<double>(t.total)) : 0.0f;
            add(std::move(row));
        }
    } else if (t.job == TJob::lan_sending) {
        std::wstring title;
        if (t.lan_send_phase == SPhase::connecting) title = tr(L"Łączenie z drugim urządzeniem…");
        else if (t.lan_send_phase == SPhase::exporting) title = tr(L"Przygotowywanie danych dla: ") + t.lan_peer;
        else title = tr(L"Wysyłanie danych do: ") + t.lan_peer;
        Row row{Id::transfer_status, Control::action, std::move(title),
                t.total ? formatSize(t.done) + L" / " + formatSize(t.total) : std::wstring{}, tr(L"Anuluj")};
        row.progress = t.total ? static_cast<float>(static_cast<double>(t.done) / static_cast<double>(t.total)) : 0.0f;
        add(std::move(row));
    } else if (t.restart_ready) {
        add({Id::transfer_status, Control::action, tr(L"Import gotowy"),
             tr(L"Wczyta się przy następnym starcie Launchme. Pliki, które zmieni, trafią do folderu backups."), tr(L"Uruchom ponownie")});
    } else if (!t.status.empty()) {
        Row row{Id::transfer_status, Control::action, t.status_error ? tr(L"Nie udało się") : tr(L"Gotowe"), t.status, {}};
        row.locked = true;
        row.lines = 3;
        add(std::move(row));
    }

    // Receive section.
    section = tr(L"Odbierz na tym urządzeniu");
    const auto own_ips = lan_transfer::localLanAddresses();
    std::wstring recv_desc = tr(L"Otwiera tymczasowy, szyfrowany odbiór w sieci lokalnej na 60 sekund i wyświetla 6-cyfrowy PIN. Zamyka się sam po odebraniu lub 3 błędnych próbach.");
    if (!own_ips.empty()) recv_desc += std::wstring(L" · ") + tr(L"Twój adres IP: ") + own_ips.front();
    Row recv{Id::lan_receive, Control::action, tr(L"Odbierz z innego urządzenia"), std::move(recv_desc), tr(L"Odbierz (60 s)")};
    recv.locked = busy;
    recv.lines = 3;
    add(std::move(recv));

    // Send section.
    section = tr(L"Wyślij na inne urządzenie");
    add({Id::lan_target, Control::text, tr(L"Adres IP odbiorcy"),
         tr(L"Tylko prywatny adres w sieci lokalnej (np. 192.168.1.42)."),
         t.lan_target.empty() ? std::wstring(tr(L"Wpisz adres IP")) : t.lan_target});

    const std::string clean_pin = digitsOnly(t.lan_pin);
    add({Id::lan_pin, Control::text, tr(L"Kod PIN (6 cyfr)"),
         tr(L"Jednorazowy kod wyświetlony na urządzeniu docelowym (ważny 60 s)."),
         t.lan_pin.empty() ? std::wstring(tr(L"Wpisz PIN")) : formatPinDisplay(t.lan_pin)});

    const auto parsed_ip = lan_transfer::parseLanEndpoint(text_encoding::utf8Lenient(t.lan_target));
    uint64_t selected_bytes = 0;
    size_t selected_files = 0;
    bool have_sizes = false;
    for (const auto part : t.lan_parts) {
        if (const auto it = t.sizes.find(part); it != t.sizes.end()) {
            selected_bytes += it->second.bytes;
            selected_files += it->second.files;
            have_sizes = true;
        }
    }
    std::wstring send_desc;
    if (t.lan_parts.empty()) send_desc = tr(L"Wybierz poniżej przynajmniej jedną kategorię do wysłania.");
    else if (!parsed_ip) send_desc = tr(L"Wpisz poprawny prywatny adres IP sieci lokalnej (192.168.x.x, 10.x.x.x lub 172.16-31.x.x).");
    else if (clean_pin.size() != 6) send_desc = tr(L"Wpisz 6-cyfrowy kod PIN wyświetlony na odbiorniku.");
    else {
        send_desc = tr(L"Połączenie szyfrowane (ECDH + AES-256-GCM). Zaznaczone kategorie: ") + std::to_wstring(t.lan_parts.size());
        if (have_sizes) send_desc += L" · " + formatAmount(selected_files, selected_bytes);
    }
    Row send_row{Id::lan_send, Control::action, tr(L"Wyślij po sieci"), std::move(send_desc), tr(L"Wyślij")};
    send_row.locked = busy || t.lan_parts.empty() || !parsed_ip || clean_pin.size() != 6;
    add(std::move(send_row));

    // Selectable parts to send.
    section = tr(L"Co wysłać");
    for (const auto part : profile_transfer::parts) {
        std::wstring desc = tr(lanPartDescription(part));
        if (const auto it = t.sizes.find(part); it != t.sizes.end()) desc += L" · " + formatAmount(it->second.files, it->second.bytes);
        Row row{Id::lan_part, Control::toggle, tr(lanPartTitle(part)), std::move(desc), {}, t.lan_parts.contains(part)};
        row.key = profile_transfer::slug(part);
        if (part == Part::accounts) row.lines = 3;
        add(std::move(row));
    }
    return rows;
}

void Launcher::transferLanReceiveProgress(uint32_t generation, const lan_transfer::ReceiveProgress& progress) {
    if (transfer_.generation != generation || transfer_.job != TJob::lan_receiving) return;
    transfer_.lan_receive_phase = progress.phase;
    if (!progress.ip.empty()) transfer_.lan_receive_ip = progress.ip;
    if (!progress.extra_ips.empty()) transfer_.lan_receive_extra_ips = progress.extra_ips;
    if (progress.port) transfer_.lan_receive_port = progress.port;
    if (!progress.pin.empty()) transfer_.lan_receive_pin = progress.pin;
    transfer_.lan_receive_seconds = progress.seconds_left;
    transfer_.lan_receive_attempts = progress.attempts_left;
    if (!progress.peer_name.empty()) transfer_.lan_peer = progress.peer_name;
    transfer_.done = progress.done;
    transfer_.total = progress.total;
    if (settingsOpen() && settings_state_.at(Page::transfer_lan)) {
        buildSettingsRows();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void Launcher::transferLanReceiveFinished(uint32_t generation, lan_transfer::ReceiveResult result) {
    if (transfer_.generation != generation) {
        if (!result.zip.empty()) { std::error_code ec; std::filesystem::remove(result.zip, ec); }
        lan_transfer::crypto::wipe(result.zip_secret);
        return;
    }
    transfer_.job = TJob::none;
    transfer_.cancel.reset();
    transfer_.lan_receive_pin.clear();
    transfer_.lan_receive_seconds = 0;

    if (result.ok && result.manifest) {
        transferClearLanTemp();
        transfer_.lan_temp_zip = result.zip;
        transfer_.lan_secret = std::move(result.zip_secret);
        transfer_.lan_peer = result.peer_name;
        transfer_.zip = result.zip;
        transfer_.import_parts.clear();
        for (const auto& [part, info] : result.manifest->parts) transfer_.import_parts.insert(part);
        transfer_.manifest = std::move(result.manifest);
        transfer_.mode = profile_transfer::Mode::merge;
        transfer_.status.clear();
        transfer_.status_error = false;
        showNotification(NotificationKind::launch, tr(L"Odebrano dane z sieci"),
                         result.peer_name + L" · " + formatSize(result.bytes), 0, {NoticeTarget::Action::temporary});
        if (settingsOpen()) openSettingsPage(Page::transfer_import);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    if (!result.zip.empty()) { std::error_code ec; std::filesystem::remove(result.zip, ec); }
    lan_transfer::crypto::wipe(result.zip_secret);
    transfer_.status_error = !result.cancelled;
    if (result.cancelled) transfer_.status = result.error.empty() ? std::wstring(tr(L"Przerwano.")) : result.error;
    else transfer_.status = result.error;
    if (transfer_.status_error && !result.error.empty())
        showNotification(NotificationKind::error, tr(L"Przenieś dane po sieci"), result.error);
    if (settingsOpen()) buildSettingsRows();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::transferLanStartReceive() {
    if (transfer_.job != TJob::none && transfer_.job != TJob::measuring) { navigationBoundary(); return; }
    transferClearLanTemp();
    lan_transfer::ReceiveRequest req;
    req.output_zip = userConfigDirectory() / L"lan-transfer-incoming.zip";
    req.port = lan_transfer::default_port;
    req.timeout_seconds = lan_transfer::default_timeout_seconds;
    transfer_.job = TJob::lan_receiving;
    transfer_.done = transfer_.total = 0;
    transfer_.status.clear();
    transfer_.status_error = false;
    transfer_.lan_receive_phase = RPhase::listening;
    transfer_.lan_receive_pin.clear();
    transfer_.lan_receive_ip.clear();
    transfer_.lan_receive_extra_ips.clear();
    transfer_.lan_receive_port = 0;
    transfer_.lan_receive_seconds = lan_transfer::default_timeout_seconds;
    transfer_.lan_receive_attempts = lan_transfer::max_pin_attempts;
    transfer_.cancel = std::make_shared<std::atomic_bool>(false);
    const auto generation = ++transfer_.generation;
    auto fn = transfer_.lan_receive_fn;
    req.cancel = [cancel = transfer_.cancel, alive = alive_] { return cancel->load() || !alive->load(); };
    req.on_progress = [hwnd = hwnd_, alive = alive_, generation](const lan_transfer::ReceiveProgress& p) {
        UiPost{hwnd, alive}([generation, p](Launcher& app) { app.transferLanReceiveProgress(generation, p); });
    };
    work_.start([req = std::move(req), fn = std::move(fn), hwnd = hwnd_, alive = alive_, generation]() mutable {
        auto result = fn ? fn(req) : lan_transfer::receive(req);
        UiPost{hwnd, alive}([generation, result = std::move(result)](Launcher& app) mutable {
            app.transferLanReceiveFinished(generation, std::move(result));
        });
    });
    if (settingsOpen()) buildSettingsRows();
    audio_.context();
}

void Launcher::transferLanSendProgress(uint32_t generation, const lan_transfer::SendProgress& progress) {
    if (transfer_.generation != generation || transfer_.job != TJob::lan_sending) return;
    transfer_.lan_send_phase = progress.phase;
    if (!progress.peer_name.empty()) transfer_.lan_peer = progress.peer_name;
    transfer_.done = progress.done;
    transfer_.total = progress.total;
    if (settingsOpen() && settings_state_.at(Page::transfer_lan)) {
        buildSettingsRows();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void Launcher::transferLanSendFinished(uint32_t generation, lan_transfer::SendResult result) {
    if (transfer_.generation != generation) return;
    transfer_.job = TJob::none;
    transfer_.cancel.reset();
    transfer_.status_error = !result.ok && !result.cancelled;
    if (result.cancelled) transfer_.status = tr(L"Przerwano.");
    else if (!result.ok) transfer_.status = result.error;
    else {
        transfer_.lan_pin.clear(); // One-shot PIN used; clear for next transfer.
        transfer_.status = tr(L"Wysłano do: ") + result.peer_name + L" (" + formatSize(result.bytes) + L"). " +
                           tr(L"Zatwierdź import na urządzeniu docelowym.");
        showNotification(NotificationKind::launch, tr(L"Wysłano dane po sieci"),
                         result.peer_name + L" · " + formatSize(result.bytes), 0, {NoticeTarget::Action::temporary});
    }
    if (!result.ok && !result.cancelled)
        showNotification(NotificationKind::error, tr(L"Przenieś dane po sieci"), result.error);
    if (settingsOpen()) buildSettingsRows();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::transferLanStartSend() {
    if (transfer_.job != TJob::none && transfer_.job != TJob::measuring) { navigationBoundary(); return; }
    lan_transfer::SendRequest req;
    req.target = text_encoding::utf8Lenient(transfer_.lan_target);
    req.pin = digitsOnly(transfer_.lan_pin);
    req.config = userConfigDirectory();
    req.parts = transfer_.lan_parts;
    req.settings = settings_;
    req.library = library_state_;
    req.app_version = text_encoding::utf8Lenient(diagnostics::version());
    transfer_.job = TJob::lan_sending;
    transfer_.done = transfer_.total = 0;
    transfer_.status.clear();
    transfer_.status_error = false;
    transfer_.lan_send_phase = SPhase::connecting;
    transfer_.lan_peer.clear();
    transfer_.cancel = std::make_shared<std::atomic_bool>(false);
    const auto generation = ++transfer_.generation;
    auto fn = transfer_.lan_send_fn;
    req.cancel = [cancel = transfer_.cancel, alive = alive_] { return cancel->load() || !alive->load(); };
    req.on_progress = [hwnd = hwnd_, alive = alive_, generation](const lan_transfer::SendProgress& p) {
        UiPost{hwnd, alive}([generation, p](Launcher& app) { app.transferLanSendProgress(generation, p); });
    };
    work_.start([req = std::move(req), fn = std::move(fn), hwnd = hwnd_, alive = alive_, generation]() mutable {
        auto result = fn ? fn(req) : lan_transfer::send(req);
        lan_transfer::crypto::wipe(req.pin);
        UiPost{hwnd, alive}([generation, result = std::move(result)](Launcher& app) mutable {
            app.transferLanSendFinished(generation, std::move(result));
        });
    });
    if (settingsOpen()) buildSettingsRows();
    audio_.context();
}
