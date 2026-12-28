// The head of a settings page (src/ui/settings_hero.hpp): what it says, from what the launcher already knows. Built with
// the page's rows and put on the first of them; a page without anything worth large words has none.
#include "../model/counts.hpp"
#include "launcher.hpp"
#include "save_center_internal.hpp"
#include "../platform/text_encoding.hpp"
#include "../ui/desktop_view.hpp"

#include <algorithm>
#include <cmath>

using namespace settings_ui;
namespace glyph = desktop_ui::glyph;

namespace {
std::wstring hundredths(float level) { return std::to_wstring(static_cast<int>(std::lround(std::clamp(level, 0.0f, 1.0f) * 100))); }
}

void Launcher::attachSettingsHero() {
    if (settings_rows_.empty()) return;
    Hero hero;
    const auto category = static_cast<settings_ui::Category>(settings_state_.category);
    const bool top = !settings_state_.subpage();
    if (settings_state_.at(Page::phone)) phoneHero(hero);
    else if (category == settings_ui::Category::audio && top) soundHero(hero);
    else if (settings_state_.at(Page::dualsense)) padHero(hero);
    else if (settings_state_.at(Page::hud)) hero.hud = true;
    else if (category == settings_ui::Category::saves && (top || settings_state_.at(Page::save_game))) savesHero(hero);
    else if (category == settings_ui::Category::emulation && (top || settings_state_.at(Page::emulation_system))) emulationHero(hero);
    else if (settings_state_.at(Page::screenshots) && settings_.clips && clips_.support == clip_recorder::Support::ready) {
        hero.icon = glyph::record; hero.caption = tr(L"Nagrywanie"); hero.big = L"30"; hero.unit = L"s";
        hero.line = tr(L"Tyle ostatnich sekund gry czeka na zapisanie jednym przyciskiem.");
    }
    if (!hero.big.empty() || hero.hud) settings_rows_.front().hero = std::make_shared<const Hero>(std::move(hero));
}

void Launcher::soundHero(Hero& hero) const {
    const auto& out = settings_devices_.audio[0];
    if (settings_devices_ready_ && !out.available) return;
    hero.icon = out.muted ? glyph::mute : glyph::volume;
    hero.caption = settings_devices_ready_ ? tr(L"Dźwięk") : tr(L"Wczytywanie…");
    for (const auto& endpoint : settings_devices_.endpoints) if (!endpoint.input && endpoint.active) hero.caption = endpoint.name;
    hero.big = settings_devices_ready_ ? hundredths(out.volume) : std::wstring(L"-"); // The page does not jump once Windows answers.
    hero.unit = out.muted ? L"% · " + std::wstring(tr(L"Wyciszone")) : L"%";
    hero.level = out.muted || !settings_devices_ready_ ? 0.0f : std::clamp(out.volume, 0.0f, 1.0f);
    hero.facts = {{glyph::music, tr(L"Muzyka w tle"), hundredths(settings_.music_volume / 0.4f)},
                  {glyph::appearance, tr(L"Dźwięki interfejsu"), settings_.ui_muted ? std::wstring(L"0") : std::to_wstring(std::clamp(settings_.ui_volume, 0, 100))},
                  {glyph::headphones, tr(L"Soundtracki"), hundredths(settings_.music_player_volume)}};
}

void Launcher::padHero(Hero& hero) const {
    const auto& list = settings_devices_ready_ && settings_device_panel_ == devices::Panel::controllers ? settings_devices_.controllers : connected_pads_;
    const devices::Controller* first = nullptr;
    for (const auto& pad : list) {
        if (!pad.connected || !devices::dualSenseFamily(pad.picture)) continue;
        if (!first) first = &pad;
        else if (hero.dim.size() < 2) hero.dim.push_back(devices::shortName(pad.name));
    }
    if (!first) return;
    hero.icon = glyph::game; hero.caption = tr(L"Kontroler");
    hero.big = devices::shortName(first->name);
    hero.strong = devices::connectionBadge(*first);
    hero.pad = first->picture == devices::Picture::none ? devices::Picture::generic : first->picture;
    hero.battery = first->battery.value_or(-1); hero.charging = first->charging;
}

void Launcher::savesHero(Hero& hero) const {
    if (!saves_.loaded) return;
    hero.icon = glyph::cloud; hero.caption = tr(L"Zapisy");
    if (const auto* frame = settings_state_.top(); frame && settings_state_.at(Page::save_game)) {
        const auto* game = saveGame(frame->key);
        if (!game) return;
        const auto status = saveStatus(*game);
        if (!status.last) return;
        hero.big = save_center::whenLabel(status.last);
        hero.strong = tr(L"Ostatnia kopia"); hero.line = saveStatusText(status);
        return;
    }
    size_t safe = 0, all = 0;
    uint64_t last = 0;
    for (const auto* game : saveListGames()) {
        const auto status = saveStatus(*game);
        ++all;
        if (status.ludusavi || status.own || status.steam_cloud || status.aurelia) ++safe;
        last = std::max(last, status.last);
    }
    if (!all) return;
    hero.big = std::to_wstring(safe); hero.unit = L"/ " + std::to_wstring(all);
    hero.strong = tr(L"Gry z kopią albo w chmurze");
    if (last) hero.line = std::wstring(tr(L"Ostatnia kopia")) + L": " + save_center::whenLabel(last);
}

void Launcher::emulationHero(Hero& hero) const {
    if (!emulation_setup_ || !romLibraryActive()) return;
    std::vector<std::pair<std::wstring, size_t>> systems(rom_system_counts_.begin(), rom_system_counts_.end());
    std::erase_if(systems, [](const auto& one) { return !one.second; });
    std::stable_sort(systems.begin(), systems.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    if (const auto* frame = settings_state_.top(); frame && settings_state_.at(Page::emulation_system)) {
        const auto* rule = emulationRule(frame->key);
        if (!rule) return;
        std::erase_if(systems, [&](const auto& one) { return one.first != rule->system; });
        if (systems.empty()) return;
    }
    if (systems.empty()) return;
    hero.icon = glyph::game; hero.caption = tr(L"Emulacja");
    hero.big = emulationSystemTitle(systems.front().first);
    for (size_t i = 1; i < std::min<size_t>(4, systems.size()); ++i) hero.dim.push_back(emulationSystemTitle(systems[i].first));
    hero.strong = counts::games(systems.front().second);
    if (const auto* rule = emulationRule(text_encoding::utf8(systems.front().first)))
        if (const auto* found = emulation_setup_->emulatorFor(*rule)) hero.line = save_center::emulatorName(found->id, {});
}
