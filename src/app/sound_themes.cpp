// Dźwięki interfejsu → Motywy AudioLoadera: the sound themes players made for the Steam Deck (src/net/audioloader.hpp),
// the most downloaded first. Enter downloads one and plays with it; on one already here it is chosen, and on the
// one in use Enter shows who made it, with its removal.
#include "launcher.hpp"
#include "launcher_internal.hpp"
#include "../platform/sound_cues.hpp"
#include "../platform/sound_packs.hpp"

namespace {
using settings_ui::Control;
using settings_ui::Id;
using settings_ui::Page;
using settings_ui::Row;

std::wstring grouped(int64_t value) { // 123 262
    auto text = std::to_wstring(value);
    for (int at = static_cast<int>(text.size()) - 3; at > 0; at -= 3) text.insert(static_cast<size_t>(at), 1, L'\u00A0');
    return text;
}
const wchar_t* explain(audioloader::Error error) {
    switch (error) {
    case audioloader::Error::network: return tr(L"Nie udało się pobrać motywu. Sprawdź połączenie.");
    case audioloader::Error::no_sounds: return tr(L"Ten motyw nie ma dźwięku nawigacji, więc nie zadziała w Launchme.");
    case audioloader::Error::disk: return tr(L"Nie udało się zapisać motywu na dysku.");
    default: return tr(L"Pobrany plik nie jest motywem AudioLoadera.");
    }
}
}

void Launcher::soundThemeRows() {
    auto& themes = sound_themes_;
    const auto add = [&](Id id, std::wstring title, std::wstring description, std::wstring value, std::string key = {}, bool locked = false) {
        Row row{id, Control::action, std::move(title), std::move(description), std::move(value)};
        row.key = std::move(key); row.locked = locked;
        settings_rows_.push_back(std::move(row));
    };
    if (themes.list.empty() && !themes.loading && !themes.failed) loadSoundThemes();
    const auto sounds = sound_packs::root(userConfigDirectory());
    for (const auto& theme : themes.list) {
        const auto folder = audioloader::folderName(theme);
        const bool here = sound_packs::find(sounds, folder).has_value();
        const bool used = here && settings_.ui_sound != ui_sound_none && settings_.ui_sound_pack == folder;
        const bool busy = themes.installing == theme.id;
        std::wstring line = theme.author;
        if (theme.downloads > 0) line += (line.empty() ? L"" : L" · ") + std::wstring(tr(L"Pobrania: ")) + grouped(theme.downloads);
        add(Id::sound_theme, theme.name, std::move(line), busy ? tr(L"Pobieranie…") : used ? tr(L"W użyciu") : here ? tr(L"Wybierz") : tr(L"Pobierz"),
            theme.id, !themes.installing.empty());
    }
    if (themes.loading) add(Id::sound_themes, tr(L"Wczytywanie listy…"), L"deckthemes.com", {}, {}, true);
    else if (themes.failed) add(Id::sound_themes_retry, tr(L"Lista jest niedostępna"), tr(L"Serwis deckthemes.com nie odpowiedział. Sprawdź połączenie."), tr(L"Ponów"));
    else if (themes.next) add(Id::sound_themes_more, tr(L"Więcej motywów"), tr(L"Kolejne, od najczęściej pobieranych."), tr(L"Pokaż"));
}

void Launcher::loadSoundThemes() {
    auto& themes = sound_themes_;
    if (themes.loading || !themes.next) return;
    themes.loading = true; themes.failed = false;
    const auto post = uiPost();
    if (!work_.start([post, page = themes.next, get = sound_themes_get_] {
        auto found = audioloader::load(page, get);
        post([found = std::move(found)](Launcher& app) mutable {
            auto& themes = app.sound_themes_;
            themes.loading = false; themes.failed = !found.available;
            if (found.available) {
                for (auto& theme : found.themes) // The order may have moved between two pages.
                    if (std::none_of(themes.list.begin(), themes.list.end(), [&](const auto& held) { return held.id == theme.id; })) themes.list.push_back(std::move(theme));
                themes.next = found.next;
            }
            if (app.settingsOpen() && app.settings_state_.at(Page::sound_themes)) app.buildSettingsRows();
        });
    })) { themes.loading = false; themes.failed = true; }
}

void Launcher::useSoundPack(const std::wstring& name) {
    settings_.ui_sound_pack = name;
    settings_.ui_sound = 0; // Under it: the built-in set, if its folder goes away.
    applyUiSounds();
    requestSound(SoundCue::navigation, settings_.ui_sound, true);
    requestSound(SoundCue::toast, settings_.toast_sound, false);
    settingsChanged();
}

bool Launcher::soundThemeActivate(const Row& row) {
    if (row.id == Id::sound_themes_more || row.id == Id::sound_themes_retry) {
        loadSoundThemes(); buildSettingsRows(); return true;
    }
    if (row.id != Id::sound_theme) return false;
    auto& themes = sound_themes_;
    const auto found = std::find_if(themes.list.begin(), themes.list.end(), [&](const auto& theme) { return theme.id == row.key; });
    if (found == themes.list.end() || !themes.installing.empty()) return true;
    const auto theme = *found;
    const auto folder = audioloader::folderName(theme);
    const auto sounds = sound_packs::root(userConfigDirectory());
    if (sound_packs::find(sounds, folder)) {
        if (settings_.ui_sound_pack != folder || settings_.ui_sound == ui_sound_none) { useSoundPack(folder); buildSettingsRows(); return true; }
        openInfoSheet(theme.name, theme.author, std::wstring(tr(L"Motyw dźwięków z deckthemes.com, w użyciu. Po usunięciu wróci wbudowany zestaw.")) + L"\n\n" + (sounds / folder).wstring(),
                      tr(L"Usuń motyw"), [this, target = sounds / folder] {
                          std::error_code error;
                          std::filesystem::remove_all(target, error);
                          useSoundPack({});
                          buildSettingsRows();
                      });
        return true;
    }
    themes.installing = theme.id;
    const auto post = uiPost();
    if (!work_.start([post, theme, folder, sounds, get = sound_themes_get_] {
        const auto error = audioloader::install(theme, sounds, get);
        post([error, theme, folder](Launcher& app) {
            app.sound_themes_.installing.clear();
            if (error == audioloader::Error::none) app.useSoundPack(folder);
            else app.showNotification(NotificationKind::error, theme.name, explain(error));
            if (app.settingsOpen() && app.settings_state_.at(Page::sound_themes)) app.buildSettingsRows();
        });
    })) themes.installing.clear();
    buildSettingsRows();
    return true;
}
