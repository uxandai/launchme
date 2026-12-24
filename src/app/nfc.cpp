// Physical NFC game cartridges (Opcje uruchamiania → NFC): watches a PC/SC USB reader
// (src/platform/nfc_reader.hpp) in the background, binds tag UIDs to games in
// LibraryState::nfc_tags, launches or resumes a game when its card is tapped, and optionally
// suspends it through Quick Resume when the card is lifted (launch_flag::nfc_suspend).
#include "launcher.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>

namespace {
constexpr uint64_t tap_debounce_ms = 1500;
} // namespace

void Launcher::initializeNfc() {
#ifdef LAUNCHME_UI_TEST
    return;
#endif
    if (!runtime_started_ || !hwnd_) return;
    const auto alive = alive_;
    const auto window = hwnd_;
    nfc_reader_.start([alive, window](nfc::Event event) {
        if (!alive->load()) return;
        auto message = std::make_unique<RemoteMessage>();
        message->run = [event = std::move(event)](Launcher& app) mutable { app.onNfcEvent(std::move(event)); };
        if (PostMessageW(window, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    });
}

void Launcher::shutdownNfc() {
    nfc_reader_.stop();
}

const Game* Launcher::nfcFindGame(const std::string& key) const {
    if (key.empty()) return nullptr;
    for (const auto* games : {&public_library_, &private_category_.games})
        for (const auto& game : *games)
            if (gameKey(game) == key) return &game;
    return nullptr;
}

std::string Launcher::nfcTagForGame(const std::string& key) const {
    if (key.empty()) return {};
    for (const auto& [uid, mapped] : library_state_.nfc_tags)
        if (mapped == key) return uid;
    return {};
}

std::wstring Launcher::nfcBind(const std::string& key, std::string_view raw_uid) {
    const auto uid = nfc::normalizeUid(raw_uid);
    if (key.empty() || uid.empty()) return {};
    std::wstring moved_from;
    if (const auto existing = library_state_.nfc_tags.find(uid);
        existing != library_state_.nfc_tags.end() && existing->second != key) {
        if (const auto* prev = nfcFindGame(existing->second)) moved_from = prev->name;
        else moved_from = text_encoding::wideLenient(existing->second);
    }
    for (auto it = library_state_.nfc_tags.begin(); it != library_state_.nfc_tags.end();) {
        if (it->second == key) it = library_state_.nfc_tags.erase(it);
        else ++it;
    }
    library_state_.nfc_tags[uid] = key;
    library_state_dirty_ = true;
    saveLibraryPreferences();
    return moved_from;
}

void Launcher::nfcUnbindGame(const std::string& key) {
    if (key.empty()) return;
    bool changed = false;
    for (auto it = library_state_.nfc_tags.begin(); it != library_state_.nfc_tags.end();) {
        if (it->second == key) { it = library_state_.nfc_tags.erase(it); changed = true; }
        else ++it;
    }
    if (!changed) return;
    library_state_dirty_ = true;
    saveLibraryPreferences();
}

void Launcher::nfcPanelOpen(const Game& game) {
    auto& ui = custom_editor_;
    nfc_.key.clear();
    nfc_.pairing = false;
    ui.nfc_offered = false;
    if (!ui.open || !ui.flags) return;
    const auto key = gameKey(game);
    if (key.empty()) return;
    nfc_.key = key;
    ui.nfc_offered = true;
    nfcPanelRefresh();
}

void Launcher::nfcPanelRefresh() {
    auto& ui = custom_editor_;
    if (!ui.open || !ui.nfc_offered || nfc_.key.empty()) return;
    ui.nfc_reader = nfc_.reader;
    ui.nfc_uid = text_encoding::wideLenient(nfcTagForGame(nfc_.key));
    ui.nfc_pairing = nfc_.pairing;
    const auto found = library_state_.launch_flags.find(nfc_.key);
    ui.nfc_suspend = found != library_state_.launch_flags.end() && (found->second & launch_flag::nfc_suspend) != 0;
    ui.nfc_quick_resume = settings_.quick_resume;
    if (ui.focus == custom_game_ui::Item::nfc_unbind && (ui.nfc_uid.empty() || ui.nfc_pairing))
        ui.focus = custom_game_ui::Item::nfc_bind;
    if (ui.focus == custom_game_ui::Item::nfc_suspend && ui.nfc_uid.empty()) ui.focus = custom_game_ui::Item::nfc_bind;
    if (custom_game_ui::nfcItem(ui.focus) && !ui.nfc()) ui.focus = custom_game_ui::Item::tab_extras; // The reader was unplugged.
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::nfcPanelTogglePair() {
    auto& ui = custom_editor_;
    if (!ui.open || !ui.nfc() || nfc_.key.empty()) return;
    nfc_.pairing = !nfc_.pairing;
    ui.error.clear();
    if (nfc_.pairing) {
        ui.note = nfc_.reader.empty()
            ? tr(L"Podłącz czytnik NFC (PC/SC) i przyłóż kartę…")
            : tr(L"Przyłóż kartę NFC do czytnika…");
        ui.note_failed = false;
    } else {
        ui.note.clear();
        ui.note_failed = false;
    }
    audio_.context();
    nfcPanelRefresh();
}

void Launcher::nfcPanelUnbind() {
    auto& ui = custom_editor_;
    if (!ui.open || !ui.nfc() || nfc_.key.empty()) return;
    if (nfcTagForGame(nfc_.key).empty()) return;
    nfc_.pairing = false;
    nfcUnbindGame(nfc_.key);
    ui.error.clear();
    ui.note = tr(L"Odpięto kartę NFC.");
    ui.note_failed = false;
    audio_.context();
    nfcPanelRefresh();
}

void Launcher::nfcPanelToggleSuspend() {
    auto& ui = custom_editor_;
    if (!ui.open || !ui.nfc() || nfc_.key.empty()) return;
    const auto found = library_state_.launch_flags.find(nfc_.key);
    unsigned bits = found == library_state_.launch_flags.end() ? 0u : found->second;
    if (bits & launch_flag::nfc_suspend) bits &= ~launch_flag::nfc_suspend;
    else bits |= launch_flag::nfc_suspend;
    setLaunchFlags(nfc_.key, bits);
    audio_.context();
    nfcPanelRefresh();
}

void Launcher::onNfcEvent(nfc::Event event) {
    if (event.kind == nfc::Event::Kind::reader_changed) {
        nfc_.reader = std::move(event.reader);
        if (custom_editor_.open && custom_editor_.nfc_offered) nfcPanelRefresh();
        return;
    }
    const auto uid = nfc::normalizeUid(event.uid);
    if (uid.empty()) return;
    if (!event.reader.empty()) nfc_.reader = event.reader;

    if (event.kind == nfc::Event::Kind::card_present) {
        const auto now = GetTickCount64();
        // Pairing mode in Opcje uruchamiania → NFC captures the tap instead of launching.
        if (customEditorOpen() && custom_editor_.nfc_offered && nfc_.pairing && !nfc_.key.empty()) {
            const auto moved_from = nfcBind(nfc_.key, uid);
            nfc_.pairing = false;
            nfc_.last_uid = uid;
            nfc_.last_tap_ms = now;
            const auto wide_uid = text_encoding::wideLenient(uid);
            custom_editor_.error.clear();
            custom_editor_.note = moved_from.empty()
                ? std::wstring(tr(L"Powiązano kartę NFC: ")) + wide_uid
                : std::wstring(tr(L"Powiązano kartę NFC: ")) + wide_uid + tr(L" (przeniesiono z: ") + moved_from + L")";
            custom_editor_.note_failed = false;
            audio_.context();
            showNotification(NotificationKind::launch, tr(L"Kartridż NFC"), custom_editor_.note);
            nfcPanelRefresh();
            return;
        }
        if (nfc_.last_uid == uid && now - nfc_.last_tap_ms < tap_debounce_ms) return;
        nfc_.last_uid = uid;
        nfc_.last_tap_ms = now;

        const auto found = library_state_.nfc_tags.find(uid);
        if (found == library_state_.nfc_tags.end()) {
            if (customEditorOpen() && custom_editor_.nfc()) {
                custom_editor_.error.clear();
                custom_editor_.note = std::wstring(tr(L"Niepowiązana karta: ")) + text_encoding::wideLenient(uid);
                custom_editor_.note_failed = false;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return;
        }
        const auto* game = nfcFindGame(found->second);
        if (!game) {
            showNotification(NotificationKind::error, tr(L"Kartridż NFC"), tr(L"Nie znaleziono powiązanej gry."));
            return;
        }
        if (screensaverActive()) stopScreensaver(true);
        if (pending_launch_ || launchAnimationActive()) return;
        const Game target = *game;
        if (switchToGame(target)) {
            showNotification(NotificationKind::launch, tr(L"Kartridż NFC"), target.name);
            return;
        }
        if (customEditorOpen()) closeCustomEditor();
        dismissMenu();
        showNotification(NotificationKind::launch, tr(L"Kartridż NFC"), target.name);
        launchGame(target);
        return;
    }

    if (event.kind == nfc::Event::Kind::card_removed) {
        if (nfc_.pairing) return;
        const auto found = library_state_.nfc_tags.find(uid);
        if (found == library_state_.nfc_tags.end()) return;
        const auto key = found->second;
        const auto flags = library_state_.launch_flags.find(key);
        if (flags == library_state_.launch_flags.end() || !(flags->second & launch_flag::nfc_suspend)) return;
        if (!settings_.quick_resume) return;
        const auto* game = nfcFindGame(key);
        if (!game || sessionState(*game) != SessionState::running) return;
        freezeGame(key, true);
    }
}
