// Search in Settings: one field over every setting of every category and of the pages behind their tiles.
// The index is read from the rows themselves (buildSettingsRows) when the search opens, so it never drifts
// from what the lists show; the page lists the settings that have every typed word, a click or A jumps to one.
#include "launcher.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <numbers>

#include "../library/game_index.hpp"

using namespace settings_ui;

namespace {
// Rows that are content, not settings: games, folders, collections and the like would drown the real ones.
bool content(Id id) {
    switch (id) {
    case Id::home_section: case Id::library_tab: case Id::home_row: case Id::home_row_games: case Id::home_row_rename:
    case Id::home_row_move: case Id::home_row_default_order: case Id::home_row_steam: case Id::home_row_delete: case Id::home_row_reset: case Id::custom_game: case Id::drm_game: case Id::drm_root: case Id::app_found: case Id::app_added: case Id::excluded_game:
    case Id::studio_hidden_entry: case Id::prefix_entry: case Id::launch_env: case Id::launch_dll: case Id::launch_option:
    case Id::launch_fold: case Id::artwork_source: case Id::settings_search: case Id::settings_hit:
    case Id::save_game_entry: case Id::save_restore_entry: case Id::save_open_folder: case Id::save_emulator_entry: case Id::save_info:
    case Id::save_search: case Id::save_sort: case Id::save_show_all: case Id::save_filter:
    case Id::save_ludusavi_title: case Id::save_title_query: case Id::save_title_pick: case Id::save_title_auto:
    case Id::save_emulator_folder: case Id::save_emulator_auto:
    case Id::save_confirm: case Id::save_folder_add: case Id::save_folder_remove: case Id::save_auto_game: case Id::save_store_cloud_now: case Id::save_store_cloud_game:
        return true;
    default: return false;
    }
}
} // namespace

void Launcher::buildSettingsSearchIndex() {
    const auto saved = settings_state_;
    const auto saved_query = std::exchange(settings_search_query_, {});
    const bool platforms_all = platforms_all_;
    platforms_all_ = true; // The stores folded away are found too.
    settings_rows_page_.clear();
    buildSettingsRows();
    settings_hits_.clear();
    const std::function<void(int, int, std::vector<Page>, std::wstring)> walk = [&](int category, int depth, std::vector<Page> path, std::wstring where) {
        const auto rows = settings_rows_; // The list is rebuilt when a page opens.
        std::wstring section;
        for (size_t i = 0; i < rows.size(); ++i) {
            const Row& row = rows[i];
            if (!row.section.empty()) section = row.section;
            // The home screen's own rows (Wydawcy, Emulacja…) are found by name; the collections are content.
            const bool fixed_row = row.id == Id::home_row && !homeRowCollection(row.key);
            if (row.title.empty() || (content(row.id) && !fixed_row)) continue;
            const bool tile = row.control == Control::page && row.id == Id::page && row.key == std::to_string(static_cast<int>(row.page));
            const size_t tile_at = settings_hits_.size();
            if (row.control != Control::fold) {
                SettingsHit hit;
                hit.category = category; hit.path = path; hit.id = row.id; hit.key = row.key; hit.plugin_setting = row.plugin_setting;
                hit.title = row.title; hit.description = row.description;
                if (tile && row.page == Page::sound_themes) hit.description += L" DeckThemes AudioLoader";
                hit.where = section.empty() ? where : where + L" › " + section;
                hit.value = row.control == Control::toggle ? row.checked ? std::wstring(tr(L"Włączone")) : std::wstring(tr(L"Wyłączone")) : row.value;
                settings_hits_.push_back(std::move(hit));
            }
            if (row.id == Id::pc_platform) {
                const auto overview = settings_state_;
                const bool folded = std::exchange(openbnet_more_, true);
                settings_state_.open(Page::platform, {}, static_cast<int>(row.source), RowRef::of(row));
                settings_rows_.clear();
                pcSettingsRows();
                profileFilterSettings(settings_rows_);
                for (const auto& option : settings_rows_) {
                    // Index controls only. Account names, local paths and sign-in payloads stay out of search.
                    if (content(option.id) || option.title.empty() || option.control == Control::fold ||
                        option.id == Id::epic_logout || option.id == Id::gacha_unpin ||
                        (option.id == Id::pc_refresh && option.locked) ||
                        (option.id == Id::pc_connect && row.source == GameSource::battlenet) ||
                        (option.control == Control::secret && option.id != Id::itch_key)) continue;
                    SettingsHit hit;
                    hit.category = category;
                    hit.id = option.id;
                    hit.key = option.key;
                    hit.platform = row.source;
                    hit.title = option.title;
                    hit.where = where + L" › " + row.title;
                    if (option.control == Control::toggle)
                        hit.value = option.checked ? tr(L"Włączone") : tr(L"Wyłączone");
                    settings_hits_.push_back(std::move(hit));
                }
                openbnet_more_ = folded;
                settings_state_ = overview;
                settings_rows_ = rows;
            }
            if (tile && row.page != Page::sound_themes && depth < 3) {
                settings_state_.selected[category] = static_cast<int>(i);
                settings_state_.open(row.page, {}, 0, RowRef::of(row));
                buildSettingsRows();
                auto next = path;
                next.push_back(row.page);
                walk(category, depth + 1, std::move(next), where + L" › " + row.title);
                // A page named after its own switch (Wygaszacz ekranu): the switch alone, which opens the page.
                if (std::any_of(settings_hits_.begin() + static_cast<std::ptrdiff_t>(tile_at) + 1, settings_hits_.end(), [&](const SettingsHit& hit) {
                        return hit.title == row.title && hit.category == category && hit.path.size() == path.size() + 1 && hit.path.back() == row.page; }))
                    settings_hits_.erase(settings_hits_.begin() + static_cast<std::ptrdiff_t>(tile_at));
                settings_state_.close();
                buildSettingsRows();
            }
        }
    };
    for (int category = 0; category < static_cast<int>(categories.size()); ++category) {
        if (!categoryOpen(category)) continue;
        settings_state_.pages.clear();
        settings_state_.category = category;
        settings_state_.options = settings_state_.editing = false;
        buildSettingsRows();
        walk(category, 0, {}, tr(categories[static_cast<size_t>(category)].title));
    }
    // Build the TV controls without opening the studio or changing the running layout.
    const auto base = settings_hits_;
    for (const auto& parent : base) {
        if (parent.id == Id::plugin_enabled) {
            if (!plugins_.find(parent.key)) continue;
            settings_state_.selectCategory(parent.category);
            settings_state_.open(Page::plugin, parent.key, 0, {});
            buildSettingsRows();
            for (const auto& row : settings_rows_) if (row.id == Id::plugin_setting) {
                SettingsHit hit;
                hit.category = parent.category;
                hit.id = row.id;
                hit.key = parent.key;
                hit.plugin_setting = row.plugin_setting;
                hit.title = row.title;
                hit.where = parent.where + L" › " + parent.title;
                settings_hits_.push_back(std::move(hit));
            }
        }
        if (parent.id != Id::theme_studio) continue;
        for (int tab = 1; tab < theme_ui::tab_count; ++tab) {
            for (const auto& option : themeOptions(static_cast<theme_ui::Tab>(tab), true, false)) {
                if (option.kind == theme_ui::Kind::fold || option.id == Id::less_motion || option.id == Id::tv_text) continue;
                SettingsHit hit = parent;
                hit.studio_tab = tab;
                hit.studio_row = option.id;
                hit.title = option.title;
                hit.description = option.note;
                for (const auto& card : option.cards) hit.description += L" " + card.label;
                hit.where = parent.where + L" › " + parent.title + L" › " + tr(theme_ui::tab_names[tab]);
                settings_hits_.push_back(std::move(hit));
            }
        }
    }
    settings_state_ = saved;
    settings_search_query_ = saved_query;
    platforms_all_ = platforms_all;
    settings_rows_page_.clear();
    buildSettingsRows(); // The list the search was opened from, for the page's opener.
}

// Docked Ustawienia has no field of its own: the top bar's one searches the settings.
bool Launcher::desktopSearchesSettings() const { return screen_ == ScreenMode::settings && desktopPageDocked(); }

bool Launcher::desktopSettingsSearchActive() const {
    return desktop_mode_ && screen_ == ScreenMode::settings && !settings_search_query_.empty();
}

bool Launcher::desktopSettingsSearchFocused() const {
    return desktop_mode_ && screen_ == ScreenMode::settings && desktop_settings_search_focus_;
}

void Launcher::desktopSettingsSearchFocus(bool on) {
    if (!on) {
        if (desktop_settings_search_focus_) {
            desktop_settings_search_focus_ = false;
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return;
    }
    if (!settingsOpen() || color_editor_.open || editingSecret() || settingsPicking()) return;
    if (settings_hits_.empty() || (!desktop_settings_search_focus_ && settings_search_query_.empty()))
        buildSettingsSearchIndex();
    desktop_settings_search_focus_ = true;
    desktop_settings_search_caret_ = settings_search_query_.size();
    desktop_sheet_keyboard_ = false;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::desktopSettingsSearchClear(bool unfocus) {
    const bool had_query = !settings_search_query_.empty();
    settings_search_query_.clear();
    desktop_settings_search_caret_ = 0;
    if (unfocus) desktop_settings_search_focus_ = false;
    if (had_query) {
        buildSettingsRows();
        desktop_sheet_scroll_ = desktop_sheet_scroll_target_ = 0;
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::desktopSettingsSearchChanged() {
    desktop_settings_search_caret_ = std::min(desktop_settings_search_caret_, settings_search_query_.size());
    if (settings_hits_.empty() && !settings_search_query_.empty()) buildSettingsSearchIndex();
    buildSettingsRows();
    desktop_sheet_scroll_ = desktop_sheet_scroll_target_ = 0;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::openSettingsSearch() {
    if (!settingsOpen() || color_editor_.open || editingSecret() || settingsPicking()) return;
    if (desktop_mode_) {
        desktopSettingsSearchFocus(true);
        return;
    }
    if (settings_state_.at(Page::settings_search)) return;
    settings_search_query_.clear();
    buildSettingsSearchIndex();
    openSettingsPage(Page::settings_search);
    settingsActivate(); // Straight into the field: type.
}

// Every typed word in the hit's title, description or place; 0 = no, 2 = all of them in the title, 1 = elsewhere.
int Launcher::settingsHitMatch(const SettingsHit& hit, const std::vector<std::wstring>& words) {
    if (words.empty()) return 0;
    const auto title = game_index::fold(hit.title);
    const auto rest = title + L' ' + game_index::fold(hit.description) + L' ' + game_index::fold(hit.where);
    const auto all = [&](const std::wstring& text) {
        return std::all_of(words.begin(), words.end(), [&](const std::wstring& word) { return text.find(word) != std::wstring::npos; });
    };
    return !all(rest) ? 0 : all(title) ? 2 : 1;
}

std::vector<std::wstring> Launcher::settingsSearchWords(const std::wstring& query) {
    std::vector<std::wstring> words;
    // Without accents, as every other search here: "glosnosc" finds "Głośność". A pad's keyboard has none.
    for (size_t start = 0; start < query.size();) {
        const auto end = std::min(query.find_first_of(L" \t", start), query.size());
        if (auto word = game_index::fold(std::wstring_view(query).substr(start, end - start)); !word.empty()) words.push_back(std::move(word));
        start = end + 1;
    }
    return words;
}

// The field (in Tryb TV's search page) and the settings that have every typed word (titles first).
void Launcher::settingsSearchRows(const std::function<void(Row)>& add, bool include_field) {
    if (include_field) add({Id::settings_search, Control::text, tr(L"Szukaj w ustawieniach"), {}, settings_search_query_});
    const auto words = settingsSearchWords(settings_search_query_);
    if (words.empty()) return;
    struct Scored { size_t index; int rank; };
    std::vector<Scored> found;
    for (size_t i = 0; i < settings_hits_.size(); ++i)
        if (const int match = settingsHitMatch(settings_hits_[i], words)) found.push_back({i, match == 2 ? 0 : 1});
    std::stable_sort(found.begin(), found.end(), [](const Scored& a, const Scored& b) { return a.rank < b.rank; });
    if (found.empty()) {
        Row none{Id::settings_hit, Control::action, tr(L"Nic nie pasuje"), tr(L"Spróbuj innej nazwy."), {}};
        none.key = "-1"; none.locked = true;
        add(std::move(none));
        return;
    }
    found.resize(std::min<size_t>(found.size(), 80));
    bool first = true;
    for (const auto& item : found) {
        const auto& hit = settings_hits_[item.index];
        Row row{Id::settings_hit, Control::action, hit.title, hit.where, hit.value};
        row.key = std::to_string(item.index);
        if (first && include_field) { row.section = tr(L"Wyniki"); first = false; }
        add(std::move(row));
    }
}

// Every typed letter: the list follows at once (the field stays in editing).
void Launcher::settingsSearchEdited() {
    if (!editingSecret() || settings_rows_[settings_state_.row()].id != Id::settings_search) return;
    settings_search_query_ = settings_secret_input_;
    buildSettingsRows();
}

// To the setting: its category, the tiles on the way, the row focused (and scrolled into view).
void Launcher::settingsSearchJump(size_t index) {
    if (index >= settings_hits_.size()) return;
    SettingsSearchReturn origin{settings_state_, settings_search_query_, settings_hits_[index],
        desktop_sheet_scroll_, desktop_settings_search_caret_, desktop_mode_, platforms_all_, openbnet_more_, {}};
    settingsJumpTo(origin.hit);
    origin.destination = settingsPage();
    if (themeStudioOpen()) theme_.from_settings = true;
    if (settingsOpen() || themeStudioOpen()) settings_search_return_ = std::move(origin);
}

bool Launcher::restoreSettingsSearch() {
    auto saved = std::exchange(settings_search_return_, std::nullopt);
    if (!saved || !categoryOpen(saved->state.category)) return false;
    clearSecretInput();
    clearRemovals();
    settings_flash_row_ = -1;
    settings_motion_.valid = false;
    settings_state_ = std::move(saved->state);
    settings_state_.editing = false;
    settings_search_query_ = std::move(saved->query);
    desktop_settings_search_caret_ = saved->caret;
    platforms_all_ = saved->expanded;
    openbnet_more_ = saved->bnet;
    buildSettingsSearchIndex();
    // A changed setting can add or remove results. Match by identity, not the old index.
    const auto& target = saved->hit;
    for (size_t i = 0; i < settings_rows_.size(); ++i) {
        const auto& row = settings_rows_[i];
        if (row.id != Id::settings_hit || row.locked) continue;
        const auto& hit = settings_hits_[std::stoul(row.key)];
        if (hit.category == target.category && hit.id == target.id && hit.key == target.key &&
            hit.path == target.path && hit.platform == target.platform && hit.plugin_setting == target.plugin_setting &&
            hit.studio_tab == target.studio_tab && hit.studio_row == target.studio_row && hit.title == target.title) {
            settings_state_.selected[settings_state_.category] = static_cast<int>(i);
            break;
        }
    }
    ensureSettingVisible();
    if (desktop_mode_) {
        desktop_sheet_page_ = desktopSettingsPage();
        desktop_sheet_row_ = settings_state_.row();
        desktop_sheet_scroll_ = desktop_sheet_scroll_target_ = std::clamp(saved->scroll, 0.0f, desktopSettingsLayout().maxScroll());
    }
    settingsPreviewFocus();
    InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

// Also from Ctrl+K (desktop_quick.cpp), with a hit from its own copy of the index: Settings already open.
void Launcher::settingsJumpTo(SettingsHit hit) {
    settings_search_return_.reset();
    settings_search_query_.clear();
    desktop_settings_search_focus_ = false;
    desktop_settings_search_caret_ = 0;
    clearSecretInput();
    if (!categoryOpen(hit.category)) return;
    settings_state_.selectCategory(hit.category);
    if (hit.id == Id::pc_platform) platforms_all_ = true; // A store in "Więcej platform": the fold opens on it.
    settings_motion_.valid = false;
    buildSettingsRows();
    const auto select = [&](const std::function<bool(const Row&)>& wanted) {
        const auto found = std::find_if(settings_rows_.begin(), settings_rows_.end(), wanted);
        if (found == settings_rows_.end()) return false;
        settings_state_.selected[settings_state_.category] = static_cast<int>(found - settings_rows_.begin());
        settings_state_.options = true;
        return true;
    };
    if (hit.studio_tab >= 0) {
        if (!select([](const Row& row) { return row.id == Id::theme_studio && !row.locked; })) return;
        const bool desktop = desktop_mode_;
        if (desktop) setDesktopMode(false);
        themeStudio(true);
        if (!themeStudioOpen()) return;
        theme_.from_desktop = desktop;
        themeSetTab(hit.studio_tab);
        const auto focus = [&] {
            for (size_t i = 0; i < theme_.options.size(); ++i) if (theme_.options[i].id == hit.studio_row) {
                theme_.row = static_cast<int>(i);
                theme_.card = theme_.options[i].current;
                return true;
            }
            return false;
        };
        if (!focus()) {
            theme_.advanced[hit.studio_tab] = true;
            themeBuildOptions();
            focus();
        }
        themeSyncExample();
        themeEnsureVisible();
        return;
    }
    if (hit.platform) {
        openPlatformSettings(*hit.platform);
        if (*hit.platform == GameSource::battlenet && std::none_of(settings_rows_.begin(), settings_rows_.end(),
                [&](const Row& row) { return row.id == hit.id; })) {
            openbnet_more_ = true;
            buildSettingsRows();
        }
    }
    if (hit.id == Id::plugin_setting && plugins_.find(hit.key)) openSettingsPage(Page::plugin, hit.key);
    for (const auto page : hit.path) {
        if (!select([&](const Row& row) { return row.control == Control::page && row.id == Id::page && row.page == page; })) break;
        openSettingsPage(page);
    }
    if (!select([&](const Row& row) { return row.id == hit.id && row.key == hit.key && row.plugin_setting == hit.plugin_setting && row.title == hit.title; }))
        select([&](const Row& row) { return row.id == hit.id && row.key == hit.key && row.plugin_setting == hit.plugin_setting; });
    settings_state_.editing = false;
    ensureSettingVisible();
    if (settings_state_.options && settings_state_.row() >= 0 && settings_state_.row() < static_cast<int>(settings_rows_.size())) {
        settings_flash_row_ = settings_state_.row();
        settings_flash_page_ = settingsPage();
        settings_flash_until_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(1500);
    }
    if (desktop_mode_ && settings_state_.options && settings_state_.row() >= 0) {
        const auto L = desktopSettingsLayout();
        desktop_sheet_scroll_ = desktop_sheet_scroll_target_ = L.ensureVisible(settings_state_.row(), 0);
        desktop_sheet_page_ = desktopSettingsPage();
        desktop_sheet_row_ = settings_state_.row();
    }
    settingsPreviewFocus();
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// 3 smooth pulses over 1.5 s after jumping to a setting from search.
float Launcher::settingsFlashLevel(std::chrono::steady_clock::time_point now) const {
    if (!settingsOpen() || settings_flash_row_ < 0 || settingsPage() != settings_flash_page_) return 0.0f;
    const float remaining = std::chrono::duration<float>(settings_flash_until_ - now).count();
    if (remaining <= 0.0f) return 0.0f;
    constexpr float duration = 1.5f;
    const float t = std::clamp((duration - remaining) / duration, 0.0f, 1.0f);
    const float wave = std::sin(t * 3.0f * std::numbers::pi_v<float>);
    return wave * wave;
}
