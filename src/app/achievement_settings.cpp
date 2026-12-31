// Ustawienia → System → Osiągnięcia: the card over a game (achievement_toasts.cpp), whose achievements get it
// (achievement_sources.cpp) and Launchme's lasting copy of the earned ones (earned_achievements.cpp).
#include "launcher.hpp"

using settings_ui::Control;
using settings_ui::Id;
using settings_ui::Row;

namespace {
struct SourceRow { Id id; bool AppSettings::* on; const wchar_t* title; const wchar_t* description; };
constexpr SourceRow sources[] = {
    {Id::achievement_local, &AppSettings::achievement_local, trKey(L"Gry DRM-free"), trKey(L"Z zapisów osiągnięć w folderze gry.")},
    {Id::achievement_recomp, &AppSettings::achievement_recomp, trKey(L"Recompy"), trKey(L"Porty konsolowe (Recomp Achievements i Xbox 360).")},
    {Id::steam_achievement_toasts, &AppSettings::steam_achievement_toasts, L"Steam", trKey(L"Steam pokazuje własną kartę. Wyłączysz ją w jego ustawieniach powiadomień.")},
    {Id::achievement_aurelia, &AppSettings::achievement_aurelia, trKey(L"Steam przez Aurelię"), trKey(L"Gry uruchomione bez klienta Steam. Karta do 20 sekund po zdobyciu.")},
    {Id::achievement_gog, &AppSettings::achievement_gog, L"GOG", trKey(L"Gry uruchomione bez GOG Galaxy.")},
    {Id::achievement_epic, &AppSettings::achievement_epic, L"Epic Games", trKey(L"Do minuty po zdobyciu. Nakładka Epic może pokazać też własną.")},
    {Id::achievement_xbox, &AppSettings::achievement_xbox, L"Xbox", trKey(L"Do minuty po zdobyciu. Xbox Game Bar pokazuje też własną.")},
    {Id::achievement_retro, &AppSettings::achievement_retro, L"RetroAchievements", trKey(L"Do minuty po zdobyciu. Większość emulatorów pokazuje własną.")},
    {Id::achievement_trophies, &AppSettings::achievement_trophies, trKey(L"Trofea PS3 i PS4"), trKey(L"RPCS3 i shadPS4 pokazują też własne.")},
};
}

// Only what this computer can have: a store without an account, or no emulation, has no row.
bool Launcher::achievementSourceHere(Id id) const {
    switch (id) {
    case Id::steam_achievement_toasts: return account_ != 0;
    case Id::achievement_aurelia: return settings_.aurelia && aurelia_authenticated_;
    case Id::achievement_gog: return settings_.gog_comet && !gog_state_.account.empty();
    case Id::achievement_epic: return !epic_state_.account.empty();
    case Id::achievement_xbox: return xboxConnected();
    case Id::achievement_retro: case Id::achievement_trophies: return settings_.show_emulation;
    default: return true;
    }
}

void Launcher::achievementSettingsRows() {
    std::wstring heading;
    const auto section = [&](const wchar_t* title) { heading = title; };
    const auto add = [&](Row row) { row.section = std::move(heading); heading.clear(); settings_rows_.push_back(std::move(row)); };
    section(tr(L"Karta nad grą"));
    add({Id::achievement_cards, Control::toggle, tr(L"Pokazuj zdobyte osiągnięcia"), tr(L"Karta z obrazkiem i nazwą, na 5 sekund nad grą."), {}, settings_.achievement_cards});
    if (settings_.achievement_cards) {
#if defined(_WIN32) || defined(__APPLE__) // Linux: the desktop places its notifications.
        Row place{Id::achievement_place, Control::choice, tr(L"Miejsce na ekranie"), {}};
        for (const auto* name : settings_ui::achievement_place_names) place.choices.push_back({tr(name)});
        place.choice = static_cast<int>(settings_.achievement_place);
        place.value = place.choices[static_cast<size_t>(place.choice)].label;
        add(std::move(place));
#endif
        Row sound{Id::achievement_sound, Control::choice, tr(L"Dźwięk osiągnięcia"), tr(L"Motyw bez własnego dźwięku zagra dzwonki, rzadkie mają dłuższe.")};
        for (const auto* name : settings_ui::achievement_sound_names) sound.choices.push_back({tr(name)});
        sound.choice = static_cast<int>(settings_.achievement_sound);
        sound.value = sound.choices[static_cast<size_t>(sound.choice)].label;
        add(std::move(sound));
        add({Id::achievement_try, Control::action, tr(L"Próbna karta"), tr(L"Raz zwykłe osiągnięcie, raz rzadkie."), tr(L"Pokaż")});
        section(tr(L"Skąd"));
        for (const auto& source : sources)
            if (achievementSourceHere(source.id)) add({source.id, Control::toggle, tr(source.title), tr(source.description), {}, settings_.*source.on});
    }
    section(tr(L"Kopia"));
    add({Id::keep_achievements, Control::toggle, tr(L"Pamiętaj zdobyte osiągnięcia"),
        tr(L"Zostają zdobyte, nawet gdy sklep je zapomni, na przykład po ponownej instalacji gry. Do sklepu nic nie jest wysyłane."), {}, settings_.keep_achievements});
}

bool Launcher::achievementSettingsToggle(const Row& row) {
    auto* on = row.id == Id::achievement_cards ? &settings_.achievement_cards : nullptr;
    for (const auto& source : sources) if (row.id == source.id) on = &(settings_.*source.on);
    if (!on) return false;
    *on = !*on;
    settingsChanged();
    audio_.context();
    return true;
}
