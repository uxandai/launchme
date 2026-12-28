// Glassy home layout (geometry in src/ui/glassy_layout.hpp, drawing in src/ui/glassy_renderer.cpp):
// - Far-left vertical Netflix-style glass icon rail (Left from the game list), split into 3 sections:
//   Library (Search, All games, Add game, Downloads), View & Settings (Notifications, Customize look,
//   Settings), and System (Power).
// - Left column: LB/RB category switcher + clean uniform game list (optional platform/year toggle).
// - Center column: fixed-size poster/cover showcase + consistent 2x2 metrics.
// - Right column: pure logo / trailer card above a Details-inspired metadata + description + actions card.
// - Bottom-left pill (aligned with bottom-right input hints): clock + miniature live audio visualizer.
#include "launcher.hpp"
#include "launcher_internal.hpp"
#include "../ui/drawer_clock.hpp"
#include "../ui/glassy_layout.hpp"

#include <algorithm>
#include <cmath>

std::wstring desktopPlayedWhen(uint64_t seconds); // desktop.cpp

bool Launcher::glassyActive() const {
    return settings_.home_layout == AppSettings::HomeLayout::glassy && screen_ == ScreenMode::shelves && !desktop_mode_;
}

void Launcher::glassyFocusTop(int item) {
    const bool has_clock_pill = settings_.glassy_clock || settings_.glassy_visualizer;
    const int limit = has_clock_pill ? glassy_layout::top_count : glassy_layout::top_clock;
    const int next = item >= 0 && glassyActive() ? std::clamp(item, 0, limit - 1) : -1;
    if (next >= 0) glassy_action_ = -1;
    if (next == glassy_top_) return;
    glassy_top_ = next;
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::glassyFocusAction(int action) {
    const bool game = selected_ < cards_.size() && isGame(cards_[selected_].game) && !appEntry(cards_[selected_].game);
    const int count = game ? glassy_layout::action_count : 1;
    const int next = action >= 0 && glassyActive() && !cards_.empty() ? std::clamp(action, 0, count - 1) : -1;
    if (next >= 0) glassy_top_ = -1;
    if (next == glassy_action_) return;
    glassy_action_ = next;
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::glassyCategoryChanged() {
    glassy_top_ = -1;
    glassy_action_ = -1;
    glassy_desc_scroll_ = 0;
    glassy_details_key_.clear();
    glassy_row_glide_.valid = false;
    glassyEnsureVisible(true);
    requestVisibleArt();
}

void Launcher::glassyEnsureVisible(bool snap) {
    if (!glassyActive() || cards_.empty()) {
        glassy_scroll_ = glassy_scroll_target_ = 0;
        return;
    }
    const bool large = settings_.glassy_large_tiles;
    const float rh = glassy_layout::rowHeight(large);
    const float rs = glassy_layout::rowStep(large);
    const auto view = renderer_.viewport();
    const auto list = glassy_layout::listRect(view.width, view.height);
    const float viewport_h = std::max(rh, list.bottom - list.top);
    const float max_scroll = glassy_layout::maxListScroll(cards_.size(), view.width, view.height, large);
    const float row_top = static_cast<float>(selected_) * rs;
    const float row_bottom = row_top + rh;
    const float margin = std::min(rs * 0.6f, viewport_h * 0.25f);
    if (row_top - margin < glassy_scroll_target_) glassy_scroll_target_ = row_top - margin;
    else if (row_bottom + margin > glassy_scroll_target_ + viewport_h) glassy_scroll_target_ = row_bottom + margin - viewport_h;
    glassy_scroll_target_ = std::clamp(glassy_scroll_target_, 0.0f, max_scroll);
    if (snap) glassy_scroll_ = glassy_scroll_target_;
}

void Launcher::glassyTarget(size_t index, float& x, float& y, float& size, float& aspect, float& delay) const {
    const bool large = settings_.glassy_large_tiles;
    const auto view = renderer_.viewport();
    const auto r = glassy_layout::rowRect(index, glassy_scroll_, view.width, view.height, large);
    const float ts = glassy_layout::thumbSize(large);
    x = r.left + 10.0f;
    y = r.top + (glassy_layout::rowHeight(large) - ts) * 0.5f;
    size = ts;
    aspect = 1.0f;
    const int dist = std::abs(static_cast<int>(index) - static_cast<int>(selected_));
    delay = static_cast<float>(std::min(dist, 8)) * 0.025f;
}

void Launcher::glassyVertical(int amount) {
    if (!glassyActive() || !amount) return;
    dismissMenu();
    // Vertical Netflix-style left icon rail (+ bottom-left Clock/Visualizer pill below Power).
    if (glassyTopFocused()) {
        const bool has_clock_pill = settings_.glassy_clock || settings_.glassy_visualizer;
        const int limit = has_clock_pill ? glassy_layout::top_count : glassy_layout::top_clock;
        const int next = std::clamp(glassy_top_ + amount, 0, limit - 1);
        if (next == glassy_top_) { navigationBoundary(); return; }
        glassyFocusTop(next);
        audio_.navigate();
        return;
    }
    if (glassyActionsFocused()) {
        navigationBoundary();
        return;
    }
    if (cards_.empty()) {
        navigationBoundary();
        return;
    }
    const int next = std::clamp(static_cast<int>(selected_) + amount, 0, static_cast<int>(cards_.size()) - 1);
    if (next == static_cast<int>(selected_)) { navigationBoundary(); return; }
    glassy_desc_scroll_ = 0;
    focusCard(static_cast<size_t>(next));
    glassyEnsureVisible(false);
    audio_.navigate();
}

void Launcher::glassyHorizontal(int amount) {
    if (!glassyActive() || !amount) return;
    dismissMenu();
    // Left rail -> Right returns focus to the game list.
    if (glassyTopFocused()) {
        if (amount > 0 && (!cards_.empty() || emptyHomeActive())) {
            glassyFocusTop(-1);
            audio_.navigate();
        } else navigationBoundary();
        return;
    }
    // Bottom-right action buttons: Left from Play returns to the game list.
    if (glassyActionsFocused()) {
        if (amount < 0 && glassy_action_ == 0) {
            glassyFocusAction(-1);
            audio_.navigate();
            return;
        }
        const bool game = selected_ < cards_.size() && isGame(cards_[selected_].game) && !appEntry(cards_[selected_].game);
        const int count = game ? glassy_layout::action_count : 1;
        const int next = std::clamp(glassy_action_ + amount, 0, count - 1);
        if (next == glassy_action_) { navigationBoundary(); return; }
        glassyFocusAction(next);
        audio_.navigate();
        return;
    }
    // From the game list: Left enters the Netflix-style icon rail, Right jumps to action buttons.
    if (amount < 0) {
        glassyFocusTop(0);
        audio_.navigate();
        return;
    }
    if (amount > 0 && !cards_.empty()) {
        glassyFocusAction(0);
        audio_.navigate();
        return;
    }
    navigationBoundary();
}

bool Launcher::glassyAccept() {
    if (!glassyActive() || pending_launch_ || friends_open_ || category_menu_open_ || quick_open_ ||
        menu_open_ || launchAnimationActive() || identifyOpen() || gogInstallOpen() || installCardOpen() || customEditorOpen() ||
        fileBrowserOpen() || libraryDialogOpen() || achievementsOpen()) return false;
    if (glassyTopFocused()) {
        const int item = glassy_top_;
        glassy_top_ = -1;
        switch (item) {
        case glassy_layout::top_search: openSearch(); break;
        case glassy_layout::top_library: openLibrary(); break;
        case glassy_layout::top_add: openCustomEditor({}); break;
        case glassy_layout::top_downloads: openDownloads(); break;
        case glassy_layout::top_notifications: toggleNotificationCenter(); break;
        case glassy_layout::top_customize: themeStudio(true); break;
        case glassy_layout::top_settings: openSettings(); break;
        case glassy_layout::top_power: openPowerMenu(); break;
        case glassy_layout::top_clock: {
            std::optional<Game> active;
            if (selected_ < cards_.size() && isGame(cards_[selected_].game)) active = cards_[selected_].game;
            startScreensaver(AppSettings::ScreensaverStyle::visualizer, std::move(active));
            break;
        }
        default: break;
        }
        return true;
    }
    if (cards_.empty() || selected_ >= cards_.size()) return false;
    const auto& game = cards_[selected_].game;
    const bool real_game = isGame(game) && !appEntry(game);
    if (glassyActionsFocused()) {
        if (real_game && glassy_action_ == glassy_layout::action_more) {
            openContextMenu();
            library_menu_from_action_ = menu_open_;
            return true;
        }
        if (real_game && glassy_action_ == glassy_layout::action_details) {
            openDetails(game);
            return true;
        }
        if (real_game && !actionEnabled(game)) { navigationBoundary(); return true; }
        launch();
        return true;
    }
    if (!real_game) { launch(); return true; }
    if (settings_.accept_action == AppSettings::AcceptAction::details && game.kind != GameKind::catalog) {
        openDetails(game);
        return true;
    }
    if (!actionEnabled(game)) { navigationBoundary(); return true; }
    launch();
    return true;
}

bool Launcher::glassyBack() {
    if (!glassyActive()) return false;
    if (glassyActionsFocused()) { glassyFocusAction(-1); audio_.navigate(); return true; }
    if (glassyTopFocused()) { glassyFocusTop(-1); audio_.navigate(); return true; }
    if (category_ != 0) { showCategory(0); glassyCategoryChanged(); audio_.navigate(); return true; }
    return false;
}

void Launcher::glassyHover(float x, float y) {
    if (!glassyActive() || menu_open_ || friends_open_ || category_menu_open_ || quick_open_ ||
        pending_launch_ || topModal() != Modal::none) {
        if (glassy_top_hover_ >= 0 || glassy_action_hover_ >= 0 || glassy_row_hover_ >= 0 || glassy_chip_hover_ >= 0) {
            glassy_top_hover_ = glassy_action_hover_ = glassy_row_hover_ = glassy_chip_hover_ = -1;
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return;
    }
    const auto view = renderer_.viewport();
    const bool large = settings_.glassy_large_tiles;
    const bool has_clock_pill = settings_.glassy_clock || settings_.glassy_visualizer;
    const bool real_game = selected_ < cards_.size() && isGame(cards_[selected_].game) && !appEntry(cards_[selected_].game);
    const int top = glassy_layout::hitTop(x, y, view.width, view.height, has_clock_pill);
    const int action = cards_.empty() ? -1 : glassy_layout::hitAction(x, y, view.width, view.height, real_game);
    const int row = glassy_layout::hitRow(x, y, cards_.size(), glassy_scroll_, view.width, view.height, large);
    int chip = -1;
    const bool glance_chip = !cards_.empty() && !settings_.handheld_mode && settings_.glance && settings_.home_tiles == AppSettings::HomeTiles::layout;
    const bool comp_chip = !cards_.empty() && settings_.companion && settings_.home_tiles == AppSettings::HomeTiles::layout;
    if (glassy_layout::widgetChip(glassy_layout::chip_glance, view.width, view.height, glance_chip, comp_chip).contains(x, y))
        chip = glassy_layout::chip_glance;
    else if (glassy_layout::widgetChip(glassy_layout::chip_companion, view.width, view.height, glance_chip, comp_chip).contains(x, y))
        chip = glassy_layout::chip_companion;

    if (top != glassy_top_hover_ || action != glassy_action_hover_ || row != glassy_row_hover_ || chip != glassy_chip_hover_) {
        glassy_top_hover_ = top;
        glassy_action_hover_ = action;
        glassy_row_hover_ = row;
        glassy_chip_hover_ = chip;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

bool Launcher::glassyClick(float x, float y, bool double_click) {
    if (!glassyActive() || menu_open_ || friends_open_ || category_menu_open_ || quick_open_ || pending_launch_) return false;
    const auto view = renderer_.viewport();

    // Far-left vertical rail buttons + bottom-left Clock/Visualizer pill (act immediately on single click).
    const bool has_clock_pill = settings_.glassy_clock || settings_.glassy_visualizer;
    if (const int top = glassy_layout::hitTop(x, y, view.width, view.height, has_clock_pill); top >= 0) {
        if (!double_click) {
            glassy_top_ = top;
            glassyAccept();
        }
        return true;
    }

    // Category LB / RB header controls.
    if (categories_.size() > 1) {
        if (glassy_layout::categoryPrev(view.width, view.height).contains(x, y)) {
            if (!double_click) homePage(-1);
            return true;
        }
        if (glassy_layout::categoryNext(view.width, view.height).contains(x, y)) {
            if (!double_click) homePage(1);
            return true;
        }
    }

    // Right-top Glance / Companion chips.
    const bool glance_chip = !cards_.empty() && !settings_.handheld_mode && settings_.glance && settings_.home_tiles == AppSettings::HomeTiles::layout;
    const bool comp_chip = !cards_.empty() && settings_.companion && settings_.home_tiles == AppSettings::HomeTiles::layout;
    if (glassy_layout::widgetChip(glassy_layout::chip_glance, view.width, view.height, glance_chip, comp_chip).contains(x, y)) {
        if (!double_click) openGlance();
        return true;
    }
    if (glassy_layout::widgetChip(glassy_layout::chip_companion, view.width, view.height, glance_chip, comp_chip).contains(x, y)) {
        if (!double_click) openCompanion();
        return true;
    }

    // Left list rows.
    if (const int row = glassy_layout::hitRow(x, y, cards_.size(), glassy_scroll_, view.width, view.height, settings_.glassy_large_tiles); row >= 0) {
        glassy_top_ = -1;
        glassy_action_ = -1;
        if (static_cast<size_t>(row) != selected_) {
            glassy_desc_scroll_ = 0;
            focusCard(static_cast<size_t>(row));
            glassyEnsureVisible(false);
            audio_.navigate();
            if (double_click) glassyAccept();
        } else if (double_click || !isGame(cards_[selected_].game)) {
            glassyAccept();
        }
        return true;
    }

    // Right-bottom action buttons.
    if (!cards_.empty() && selected_ < cards_.size()) {
        const bool real_game = isGame(cards_[selected_].game) && !appEntry(cards_[selected_].game);
        if (const int action = glassy_layout::hitAction(x, y, view.width, view.height, real_game); action >= 0) {
            if (!double_click) {
                glassyFocusAction(action);
                glassyAccept();
            }
            return true;
        }
    }
    return false;
}

bool Launcher::glassyWheel(float x, float y, int delta) {
    if (!glassyActive() || menu_open_ || friends_open_ || category_menu_open_ || quick_open_ ||
        pending_launch_ || topModal() != Modal::none) return false;
    const auto view = renderer_.viewport();
    const int steps = delta > 0 ? -1 : 1;
    if (glassy_layout::rightBottomPanel(view.width, view.height).contains(x, y)) {
        const float next = std::clamp(glassy_desc_scroll_ + static_cast<float>(steps) * 56.0f, 0.0f, 1200.0f);
        if (std::abs(next - glassy_desc_scroll_) >= 0.5f) {
            glassy_desc_scroll_ = next;
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return true;
    }
    if (!cards_.empty()) {
        const bool large = settings_.glassy_large_tiles;
        const float max_scroll = glassy_layout::maxListScroll(cards_.size(), view.width, view.height, large);
        glassy_scroll_target_ = std::clamp(glassy_scroll_target_ + static_cast<float>(steps) * glassy_layout::rowStep(large) * 2.0f, 0.0f, max_scroll);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
    return true;
}

void Launcher::fillGlassyContext(ViewContext& context) {
    context.glassy = true;
    ViewContext::Glassy g;
    const auto view = renderer_.viewport();
    g.category_title = category_ < categories_.size() ? categories_[category_].title : tr(L"Biblioteka");
    if (category_ < categories_.size()) {
        const auto& cid = categories_[category_].id;
        if (cid.starts_with("glassy-pc-") || cid.starts_with("glassy-emu-"))
            g.category_logo = categories_[category_].title;
        else if (!settings_.tile_logos.empty() && settings_.tile_logos.contains(tileScope("collection:" + cid)))
            g.category_logo = text_encoding::wide("collection:" + cid);
    }
    g.category_count = cards_.size();
    g.has_prev_category = category_ > 0;
    g.has_next_category = category_ + 1 < categories_.size();
    g.top_focus = glassyTopFocused() ? glassy_top_ : -1;
    g.top_hover = glassy_top_hover_;
    g.action_focus = glassyActionsFocused() ? glassy_action_ : -1;
    g.action_hover = glassy_action_hover_;
    g.row_hover = glassy_row_hover_;
    g.chip_hover = glassy_chip_hover_;
    g.scroll = glassy_scroll_;
    g.desc_scroll = glassy_desc_scroll_;
    g.dim = settings_.glassy_dim;
    g.tint = static_cast<int>(settings_.glassy_tint);
    g.large_tiles = settings_.glassy_large_tiles;
    g.show_title = settings_.glassy_title;
    g.show_list_meta = settings_.glassy_list_meta;
    g.visualizer_enabled = settings_.glassy_visualizer;
    g.video_in_card = settings_.glassy_video;
    g.clock_shown = settings_.glassy_clock;
    if (g.clock_shown) g.clock = drawer_clock::time(local_time_(), i18n::localeName());
    g.glance_chip = !settings_.handheld_mode && settings_.glance && settings_.home_tiles == AppSettings::HomeTiles::layout;
    g.companion_chip = settings_.companion && settings_.home_tiles == AppSettings::HomeTiles::layout;
    if (g.companion_chip) g.companion_name = companion::name(companionLook());
    g.spectrum = glassy_spectrum_;
    g.visualizer_alpha = settings_.glassy_visualizer ? glassy_visualizer_alpha_ : 0.0f;

    if (glassy_row_glide_.valid && !glassyTopFocused() && !glassyActionsFocused())
        g.row_glide = glassy_row_glide_.value.value;
    if (glassy_top_glide_.valid && glassyTopFocused() && glassy_top_ < glassy_layout::top_clock)
        g.top_glide = glassy_top_glide_.value.value;
    if (glassy_tip_alpha_ > 0.004f && glassy_tip_item_ >= 0) {
        g.tip_item = glassy_tip_item_;
        g.tip_alpha = glassy_tip_alpha_;
        const auto tr_item = glassy_layout::topItem(glassy_tip_item_, view.width, view.height);
        g.tip_y = glassy_tip_y_.valid ? glassy_tip_y_.value.value : (tr_item.top + tr_item.bottom) * 0.5f;
    }
    if (glassy_action_glide_.valid && glassyActionsFocused()) {
        g.action_glide_valid = true;
        g.action_glide_left = glassy_action_glide_.box.left.value;
        g.action_glide_top = glassy_action_glide_.box.top.value;
        g.action_glide_right = glassy_action_glide_.box.right.value;
        g.action_glide_bottom = glassy_action_glide_.box.bottom.value;
    }

    // Populate metadata only for visible rows (+1 buffer above/below).
    const float rs = glassy_layout::rowStep(settings_.glassy_large_tiles);
    const auto list = glassy_layout::listRect(view.width, view.height);
    const size_t first_row = glassy_scroll_ > rs ? static_cast<size_t>((glassy_scroll_ - rs) / rs) : 0;
    const size_t visible_rows = static_cast<size_t>((list.bottom - list.top) / rs) + 4;
    const size_t last_row = std::min(cards_.size(), first_row + visible_rows);
    for (size_t i = first_row; i < last_row; ++i) {
        const auto& item = cards_[i].game;
        ViewContext::Glassy::RowMeta meta;
        if (isGame(item)) {
            meta.installed = item.installed;
            const auto sess = sessionState(item);
            meta.running = sess == SessionState::running;
            meta.frozen = sess == SessionState::frozen;
            meta.installing = item.installation.active();
            meta.progress = static_cast<float>(item.installation.percent().value_or(0)) / 100.0f;
            if (meta.installing) {
                meta.sub = installationText(item.installation);
            } else if (settings_.glassy_list_meta) {
                const std::wstring plat = activePlatformName(item);
                const auto* cached_info = preview_.find(item);
                if (!cached_info) cached_info = localDetails(item);
                const std::wstring year = cached_info ? gameReleaseYear(cached_info->release_date) : std::wstring{};
                if (meta.running) meta.sub = plat + L" · " + tr(L"W grze");
                else if (meta.frozen) meta.sub = plat + L" · " + tr(L"Wstrzymana");
                else if (!year.empty()) meta.sub = plat + L" · " + year;
                else if (!item.installed) meta.sub = plat + L" · " + tr(L"Do instalacji");
                else meta.sub = plat;
            }
        } else if (item.kind == GameKind::platform) {
            if (const auto* games = consoleGames(item.platform)) meta.sub = gamesLabel(games->size());
        } else if (item.kind == GameKind::pc_platform) {
            const size_t n = static_cast<size_t>(std::count_if(grouped_library_.begin(), grouped_library_.end(),
                [&](const Game& x) { return isGame(x) && x.source == item.source; }));
            meta.sub = gamesLabel(n);
        }
        g.rows.emplace(i, std::move(meta));
    }

    if (selected_ < cards_.size()) {
        const auto& game = cards_[selected_].game;
        g.title = game.name;
        if (isGame(game)) {
            const auto key = gameKey(game);
            if (key != glassy_details_key_) {
                glassy_details_key_ = key;
                preview_.request(game, account_);
                requestPluginAchievements(game, false, true);
                requestArt(game, CoverMessage::Kind::poster);
            }
            bool loading = false;
            const auto& info = desktopDetails(game, loading);
            g.platform = activePlatformName(game);
            const auto sess = sessionState(game);
            if (sess == SessionState::running) g.status = tr(L"W grze");
            else if (sess == SessionState::frozen) g.status = tr(L"Wstrzymana");
            else if (game.installation.active()) g.status = installationText(game.installation);
            else if (!game.installed) g.status = tr(L"Do instalacji");

            const std::wstring year = gameReleaseYear(info.release_date);
            const std::wstring studio = !info.developer.empty() ? info.developer : info.publisher;
            if (!studio.empty() && !year.empty()) g.subtitle = studio + L" · " + year;
            else if (!studio.empty()) g.subtitle = studio;
            else if (!year.empty()) g.subtitle = year;

            // Consistent 2x2 metrics (always all four, "-" when unavailable):
            std::optional<uint64_t> played_seconds = pluginPlaytimeSeconds(game);
            std::optional<uint32_t> minutes = gamePlaytime(game, info.playtime_minutes);
            if (!minutes && played_seconds && *played_seconds >= 60)
                minutes = static_cast<uint32_t>(*played_seconds / 60);
            g.stat_playtime = (minutes && *minutes > 0) ? plugins::playtimeLabel(static_cast<uint64_t>(*minutes) * 60) : std::wstring(L"-");

            g.stat_last_played = game.last_played ? desktopPlayedWhen(game.last_played) : std::wstring(L"-");

            std::wstring rating_str;
            const ratings::Rating* rating = nullptr;
            if (const auto found = rawg_metadata_.find(key); found != rawg_metadata_.end()) rating = &found->second.rating;
            else if (const auto cached = ratings_.find(key); cached != ratings_.end()) rating = &cached->second;
            if (rating && rating->available()) rating_str = ratings::compactLabel(*rating);
            else if (!info.score.empty()) rating_str = info.score;
            g.stat_rating = rating_str.empty() ? std::wstring(L"-") : rating_str;

            uint32_t ach_u = info.achievements_unlocked, ach_t = info.achievements_total;
            if (!ach_t) if (const auto* local = localAchievements(game); local && local->list.total) { ach_u = local->list.unlocked; ach_t = local->list.total; }
            if (!ach_t) if (const auto* known = pluginAchievements(game); known && known->list.total) { ach_u = known->list.unlocked; ach_t = known->list.total; }
            g.stat_achievements = ach_t > 0 ? std::to_wstring(ach_u) + L" / " + std::to_wstring(ach_t) : std::wstring(L"-");

            // Hide HLTB & achievements progress bar per design.
            g.progress_shown = false;

            g.description = info.description;
            g.description_loading = loading && info.description.empty();
            const auto addFact = [&](const wchar_t* label, const std::wstring& value) {
                if (!value.empty()) g.facts.push_back({tr(label), value});
            };
            addFact(L"Developer", info.developer);
            addFact(L"Wydawca", info.publisher);
            if (!info.release_date.empty()) addFact(L"Premiera", game_index::releaseLabel(info.release_date, i18n::english()));
            if (game.last_played) addFact(L"Ostatnio grane", desktopPlayedWhen(game.last_played));
        } else {
            glassy_details_key_.clear();
            g.subtitle = g.rows.contains(selected_) ? g.rows[selected_].sub : std::wstring{};
            g.description = g.subtitle;
        }
    }

    context.glassy_view = std::move(g);
}
