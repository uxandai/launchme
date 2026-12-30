// Mouse clicks and hover hit testing across every screen and overlay.
#include "launcher.hpp"
#include "../ui/install_card.hpp"
#include "../ui/category_menu.hpp"
#include "../ui/category_rail.hpp"
#include "../ui/context_menu.hpp"
#include "../ui/exit_prompt.hpp"
#include "../ui/friends_layout.hpp"
#include "../ui/game_details_layout.hpp"
#include "../ui/grid_layout.hpp"
#include "../ui/psfive_layout.hpp"
#include "../ui/glassy_layout.hpp"
#include "../ui/snitch_layout.hpp"
#include "../ui/quick_menu.hpp"
#include "../ui/tour_view.hpp"

#include <cmath>

// The grid's Back circle; the stores' catalog keeps it where a plugin page has it.
bool Launcher::gridBackHit(float x, float y) const {
    if (screen_ == ScreenMode::store) return plugin_ui::Layout::backBox(renderer_.viewport().width).contains(x, y);
    return grid_layout::hitBack(x, y);
}

void Launcher::click(float mouse_x, float mouse_y, bool double_click) {
    if (launchAnimationActive() || emulationIntroActive()) return;
    if (trailer_fullscreen_) { if (!double_click) closeTrailerFullscreen(); return; }
    // A TV screen inside the desktop window: its window buttons stay above every layer.
    if (!double_click && windowStripClick(mouse_x, mouse_y)) return;
    if (desktopEmbedded()) {
        // The sheet around Urządzenia, kadrowanie or a plugin page: its ✕ is Back; the screen beneath
        // works in its own canvas.
        const float scale = desktopScale();
        const auto view = renderer_.desktopViewport();
        if (topModal() == Modal::none && !friends_open_ && desktop_ui::embedSheet(view.width, view.height).close().contains(mouse_x / scale, mouse_y / scale)) {
            if (!double_click) back();
            return;
        }
        desktopEmbedMap(mouse_x, mouse_y);
    }
    const auto modal = topModal();
    const auto dialogs = dialogViewport(), view = modal != Modal::none || keyboard_.open ? dialogs : renderer_.viewport();
    const float x = mouse_x / view.scale, y = mouse_y / view.scale; // Logical coordinates.
    if (const int button = renderer_.noticeHit(mouse_x / dialogs.scale, mouse_y / dialogs.scale); button >= 0 && !notifications_.empty() && (modal == Modal::none || notifications_.front().discord == Notification::Discord::call)) { if (!double_click) noticePress(button); return; }
    // On-screen keyboard keys; a click elsewhere goes to the layer beneath (and may close its field).
    if (keyboard_.open && modal != Modal::exit_prompt && modal != Modal::power_menu && keyboardClick(x, y)) return;
    // Desktop bottom Now Playing bar sits above the sidebar, library grid and docked pages.
    if (musicDesktopBarShown() && modal == Modal::none && !friends_open_ && !menu_open_ && !pending_launch_ &&
        musicDesktopBarClick(mouse_x, mouse_y)) return;
    // Ustawienia or Profil in the library's place: the sidebar and top bar around them still work.
    if (desktopChromeClick(mouse_x, mouse_y, double_click)) return;
    // Desktop mode draws some of them as desktop dialogs: their own controls (desktop_dialogs.cpp).
    if (modal != Modal::none && desktopModalClick(mouse_x, mouse_y, double_click)) return;
    // The topmost layer takes the click. The second click of a double-click never confirms a dialog
    // on its own (e.g. "Usuń" in the game editor).
    switch (modal) {
    case Modal::none: break;
    case Modal::companion_picker: if (!double_click) companionPickerClick(x, y); return;
    case Modal::theme_studio: if (!double_click) { themeStudioClick(x, y); if (theme_.dragging) SetCapture(hwnd_); } return;
    case Modal::notifications: if (!double_click) notificationsClick(x, y); return;
    case Modal::stream_dialog: if (!double_click) streamDialogClick(x, y); return;
    case Modal::profile: if (recap_.open) { if (!double_click) recapClick(x, y); return; } if (!double_click) { const auto [px, py] = profilePoint(mouse_x, mouse_y); profileClick(px, py); } return;
    case Modal::game_manual: if (!double_click) manualClick(x, y); return;
    case Modal::aurelia: if (!double_click) aureliaClick(x, y); return;
    case Modal::whats_new: if (!double_click) whatsNewClick(x, y); return;
    case Modal::exit_prompt: if (!double_click) exitPromptClick(x, y); return;
    case Modal::power_menu: if (!double_click) powerMenuClick(x, y); return;
    case Modal::sign_in: signInClick(x, y); return; // Each press of a fast double one is a digit.
    case Modal::tour: if (!double_click) tourClick(x, y); return;
    case Modal::file_browser: fileBrowserClick(x, y, double_click); return;
    case Modal::library_dialog: if (!double_click) collectionDialogClick(x, y); return;
    case Modal::custom_editor: if (!double_click) customEditorClick(x, y); return;
    case Modal::metadata: if (!double_click) metadataClick(x, y); return;
    case Modal::bulk_covers: {
        const int hit = bulk_covers_ui::Layout{view.width, view.height, bulk_ui_.buttons()}.hit(x, y);
        if (hit >= 0 && !double_click) { bulk_ui_.focus = hit; bulkCoversKey(VK_RETURN, false); }
        return;
    }
    case Modal::dualsense_setup: {
        const auto& ui = dualsense_.setup;
        const int hit = (ui.testing() ? dualsense_setup_ui::TestLayout{view.width, view.height, false, ui.pad_mode}.hit(x, y) :
            dualsense_setup_ui::Layout{view.width, view.height, static_cast<int>(ui.progress.steps.size()), ui.buttons()}.hit(x, y));
        if (hit >= 0 && !double_click) { dualsense_.setup.focus = hit; dualSenseSetupAccept(); }
        return;
    }
    case Modal::identify: if (!double_click) identifyClick(x, y); return;
    case Modal::recomp: if (!double_click) recompClick(x, y); return;
    case Modal::emulator_setup: if (!double_click) emuSetupClick(x, y); return;
    case Modal::gog_install: {
        const int row = install_card::hit(gog_install_ui_, view.width, view.height, x, y);
        if (!double_click && row >= 0) { gog_install_ui_.row = row; gogInstallAccept(); }
        return;
    }
    }
    if (pending_launch_) return;
    if (desktopActive() && !friends_open_ && !quick_open_ && !menu_open_) { desktopClick(mouse_x, mouse_y, double_click); return; }
    if (desktopSheet() && !friends_open_ && !menu_open_) { desktopSettingsClick(mouse_x, mouse_y, double_click); return; } // Desktop dialogs.
    if (!double_click && mainTabsClick(x, y)) return;
    if (glanceOpen() && !friends_open_) {
        if (!double_click) glanceClick(x, y);
        return;
    }
    if (screenshotsOpen() && !friends_open_) {
        if (!double_click) screenshotsClick(x, y);
        return;
    }
    if (musicPlayerOpen() && !friends_open_) {
        musicClick(mouse_x, mouse_y, double_click);
        return;
    }
    // Its free-standing tile or Flix pill (Metro and XMB: a tile of the layout, below).
    if (glanceAvailable() && home_widgets::glanceArea(homeWidgetSpots(), glance_hover_motion_.value).contains(x, y)) {
        if (!double_click) openGlance();
        return;
    }
    if (companionOpen() && !friends_open_) {
        if (!double_click) companionClick(x, y);
        return;
    }
    // Her tile, her head above it (or her Flix pill) and her speech bubble open the chat.
    if (companionAvailable() && (home_widgets::companionArea(homeWidgetSpots()).contains(x, y) || renderer_.companionBubble().contains(x, y))) {
        if (!double_click && !companionLinkClick(x, y)) openCompanion();
        return;
    }
    if (screen_ == ScreenMode::plugin_page && !friends_open_) {
        if (!double_click) pluginPageClick(x, y);
        return;
    }
    if (downloadsOpen() && !friends_open_ && !gogInstallOpen()) {
        if (!double_click) downloadsClick(x, y);
        return;
    }
    if (double_click && GetTickCount64() < mouse_transition_until_) return;
    // A double-click that closes an editor/menu must not also launch the tile
    // exposed beneath it. Keep this gesture boundary shared by all game views.
    struct GestureBoundary {
        ScreenMode& screen; bool& menu; library_ui::Panel& panel; ULONGLONG& until;
        ScreenMode previous_screen; bool previous_menu; library_ui::Panel previous_panel;
        ~GestureBoundary() {
            if (screen != previous_screen || (previous_menu && !menu) ||
                (previous_panel != library_ui::Panel::none && panel != previous_panel)) until = GetTickCount64() + GetDoubleClickTime();
        }
    } boundary{screen_, menu_open_, library_controls_.panel, mouse_transition_until_, screen_, menu_open_, library_controls_.panel};
    if (cropOpen()) {
        if (!double_click) cropClick(x, y);
        return;
    }
    if (devicesOpen()) {
        if (!double_click) deviceClick(x, y);
        return;
    }
    if (artworkOpen()) {
        artworkClick(x, y, double_click);
        return;
    }
    if (screen_ == ScreenMode::settings) {
        if (friends_open_) { closeFriends(); return; }
        settingsClick(x, y);
        return;
    }
    if (snitchClick(x, y, double_click)) return;
    // Flix → Pasek boczny: an icon acts at once (no menu, drawer or prompt over the page).
    if (!quick_open_ && !friends_open_ && !menu_open_ && !category_menu_open_ && !exit_prompt_)
        if (const int rail = flixRailAt(x, y); rail >= 0) { flixRailAccept(rail); return; }
    if (emptyHomeClick(x, y, double_click)) return;
    if (quick_open_) {
        if (music_.popup_open) { musicPopupClick(mouse_x, mouse_y); return; }
        if (device_popup_ && !device_popup_->overlay) { devicePopupClick(x, y); return; }
        if (snitchActive()) { closeQuick(); return; }
        if (mainTabs()) { mainMoreClick(x, y); return; }
        const int item = quick_menu::hit(view.width, view.height, x, y, quick_menu::store_slots, false, quick_progress_, settings_.screenshots_bar,
                                         quickBarMask(), overlayGlass());
        if (item >= 0) { quick_selected_ = item; quickAccept(); return; }
        closeQuick();
        return;
    }
    if (category_menu_open_) {
        if (psfiveDropdown()) {
            if (double_click) return;
            // Hover has already opened More; clicking its label must keep the list open.
            if (renderer_.psfiveTabAt(x, y) == static_cast<int>(psfiveVisibleTabs())) return;
            const auto layout = renderer_.psfiveMoreMenu(categories_.size(), psfiveVisibleTabs());
            const int row = layout.hit(x, y, psfiveMenuScroll(), category_menu_progress_);
            if (row >= 0) { category_cursor_ = row; categoryMenuAccept(); }
            else closeCategoryMenu();
            return;
        }
        if (!overCategoryMenu(mouse_x)) { closeCategoryMenu(); return; }
        const int row = category_menu::hit(y, view.height, categories_.size(), category_menu_scroll_);
        if (row >= 0) {
            category_cursor_ = row;
            categoryMenuAccept();
        }
        return;
    }
    if (friends_open_) {
        if (!overFriends(mouse_x)) { closeFriends(); return; }
        // The first click already acted; its double-click must not open what appeared beneath.
        if (double_click) return;
        if (panelClick(x, y)) return;
        const auto frame = friendsFrame();
        const float drawer_left = frame.list_left;
        if (plugin_drawer_active_) { pluginPageClick(x - drawer_left, y); return; }
        if (drawerPageOpen()) { drawerPageClick(x - drawer_left, y); if (drawer_page_drag_) SetCapture(hwnd_); return; }
        if (!friends_list_) {
            dashboardPointerDown(x, y);
            return;
        }
        // The Znajomi page: its own corner; the list stays beside the conversation.
        const auto [px, py] = friendsPoint(mouse_x, mouse_y);
        const bool in_chat = frame.docked ? px >= frame.chat.left : true;
        if (friend_chat_.open && in_chat) { friendChatClick(px - frame.chat.left, py); return; } // The conversation's Back, field and Send.
        if (frame.docked && in_chat) return;
        friendsListClick(drawer_left, px, py, !frame.docked); // The page has no Back.
        return;
    }
    if (finderClick(x, y, double_click)) return;
    if (finderShown() ? finderLayout().back().contains(x, y) : gridScreen(screen_) && gridBackHit(x, y)) { back(); return; }
    if (recentSearchesShown()) {
        const grid_layout::RecentSearchLayout history{view.width, view.height, static_cast<int>(recent_searches_.size())};
        const int hit = history.hit(x, y);
        if (hit >= 0) {
            if (double_click) return;
            grid_back_focus_ = false;
            recent_search_focus_ = hit;
            if (hit < history.count && x >= history.row(hit).right - 54) askForgetSearch();
            else useRecentSearch();
            return;
        }
    }
    if (screen_ == ScreenMode::store && !catalog_plugin_.empty()) {
        const auto view = renderer_.viewport();
        if (plugin_ui::Layout::storeSettingsBox(view.width).contains(x, y)) { audio_.context(); openPluginSettings(catalog_plugin_); return; }
        const plugin_ui::Layout frame{view.width, view.height, false, false, 1.0f};
        if (!search_query_.empty() && frame.fieldClear().contains(x, y)) {
            search_query_.clear(); search_after_ = 0; searchStore();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
    }
    if (!menu_open_ && libraryClick(x, y, double_click)) return;
    if (achievementsOpen()) { if (!double_click) achievementsClick(x, y); return; }
    if (psfiveClick(x, y, double_click)) return; // PSfive "Graj" / "…".
    if (glassyClick(x, y, double_click)) return;
    if (showcaseClick(x, y, double_click)) return;
    if (!menu_open_ && !library_controls_.open() && screen_ != ScreenMode::details && library_view::metadata(libraryPresentation()) &&
        !ratingUrl().empty() && renderer_.ratingLink().contains(x, y)) { if (!double_click) openRatingSource(); return; }
    if (screen_ == ScreenMode::details && !menu_open_) {
        if (psfive_shot_view_) {
            const float close_dx = x - (view.width - 54.0f), close_dy = y - 54.0f;
            if (close_dx * close_dx + close_dy * close_dy > 26.0f * 26.0f && psfive_shot_full_urls_.size() > 1 && std::abs(y - view.height * 0.5f) < 120.0f) {
                if (x < 108.0f && psfive_shot_ > 0) { detailsShotStep(-1); return; }
                if (x > view.width - 108.0f && psfive_shot_ + 1 < psfive_shot_full_urls_.size()) { detailsShotStep(1); return; }
            }
            detailsCloseShot();
            return;
        }
        if (details_text_view_ || details_card_modal_) {
            details_text_view_ = false; details_card_modal_ = 0; psfive_modal_scroll_ = 0;
            audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE); return;
        }
        if (double_click || cards_.empty()) return; // A double-click on a Store tile cannot also press the detail action.
        const auto [px, py] = detailsPoint(x, y);
        if (detailsWindow()) { // Beside the card: closed.
            const auto canvas = detailsView();
            if (px < 0 || py < 0 || px >= canvas.width || py >= canvas.height) { back(); return; }
        }
        // Every target from the shared geometry; the click focuses it and acts as Enter would.
        const int action = detailsLayout().hit(detailsActions(), px, py);
        if (action < -1) return;
        detail_action_ = action;
        launch();
        return;
    }
    if (menu_open_ && !cards_.empty() && menuDialog()) {
        if (moving_tile_) {
            const int direction = context_menu::TileStrip{view.width, view.height}.hit(x, y);
            if (direction == 2) dismissMenu(); else if (direction) moveTile(direction); else commitTileMove();
            return;
        }
        // Duże menu gry: a row runs its action, a click outside the dialog closes it.
        const auto rows = menuRows();
        const context_menu::Dialog dialog{view.width, view.height, context_menu::rows(rows), rows, 0, settings_.menu_side};
        if (const int row = dialog.hit(x, y, dialog.first(menu_selected_)); row >= 0) { menu_selected_ = row; menuAccept(); return; }
        if (!dialog.panel.contains(x, y)) dismissMenu();
        return;
    }
    if (menu_open_ && !cards_.empty()) {
        const auto& active = cards_[selected_];
        const auto rows = menuRows();
        const bool beside = menuBeside();
        const auto menu = context_menu::bounds(active, rows, beside, view.width, view.height, libraryMenuAnchor());
        const float menu_y = menu.top;
        if (menu.contains(x, y)) {
            if (y >= menu_y + 8) {
                const int row = context_menu::rowAt(y - menu_y, rows);
                if (row >= 0 && row < context_menu::rows(rows)) {
                    menu_selected_ = row;
                    menuAccept();
                }
            }
            return;
        }
        dismissMenu();
        if (screen_ == ScreenMode::details) return;
    }
    if (categoryRailActive()) {
        const auto row = category_rail::Layout{view.width, view.height, categories_.size(), category_}.hit(x, y);
        if (row >= 0) {
            if (static_cast<size_t>(row) != category_) { showCategory(static_cast<size_t>(row)); audio_.navigate(); }
            focusCategoryRail(true);
            return;
        }
    }
    if (storeTabClick(x, y)) return; // The Stores' tabs on the catalog screen.
    if (homeTabsClick(x, y)) return; // Metro / Flix "Pasek kategorii".
    if (hubClick(x, y)) return;      // Blades: a blade, a place's tile.
    if (metroActive()) { // A Metro tab: its page, focus on the page's tile.
        if (const int tab = renderer_.metroTabAt(x, y); tab >= 0 && static_cast<size_t>(tab) < metro_pages_.size()) {
            metroFocusTabs(false);
            if (static_cast<size_t>(tab) != metro_page_) homePage(tab - static_cast<int>(metro_page_));
            return;
        }
    }
    for (auto [i, end] = cardSpan(); i < end; ++i) {
        const auto& card = cards_[i];
        if (cardHit(i, x, y)) {
            if (categoryRailActive()) focusCategoryRail(false);
            if (xmbActive()) { xmbClick(i, double_click); return; }
            if (flixActive()) { flixClick(i, double_click); return; }
            if (metroActive()) { metroClick(i, double_click); return; }
            if (psfiveActive()) { psfiveClickCard(i, double_click); return; }
            if (screen_ == ScreenMode::store) { selected_ = i; openDetails(card.game); return; }
            if (card.game.kind == GameKind::all) { openLibrary(); return; }
            if (specialTile(card.game)) { focusCard(i, false); launch(); return; } // Glance, Towarzyszka, Dodaj grę: one click.
            if (card.game.kind == GameKind::category && shelfAllTile()) { // The default layout's "Wszystkie".
                categories_[category_].selected = i;
                openCategoryLibrary(card.game.source_id);
                return;
            }
            if (card.game.kind == GameKind::platform) {
                if (screen_ == ScreenMode::shelves) categories_[category_].selected = i;
                openPlatform(card.game.platform);
                return;
            }
            if (card.game.kind == GameKind::pc_platform) {
                if (screen_ == ScreenMode::shelves) categories_[category_].selected = i;
                openPcLibrary(card.game.source);
                return;
            }
            if (card.game.kind == GameKind::back) { back(); return; }
            if (i == selected_ && double_click) accept();
            else if (i != selected_) {
                catalog_.focus = -1;
                focusCard(i, libraryWall()); // Ściana: the card unfolds, all of it in view.
                audio_.navigate();
            }
            return;
        }
    }
}

bool Launcher::hoverButton(float mouse_x, float mouse_y) const {
    if (windowStripHit(mouse_x, mouse_y) >= 0) return true;
    desktopEmbedMap(mouse_x, mouse_y); // Urządzenia, kadrowanie, plugin pages in a desktop sheet.
    const auto modal = topModal();
    const auto view = modal != Modal::none || keyboard_.open ? dialogViewport() : renderer_.viewport();
    const float x = mouse_x / view.scale, y = mouse_y / view.scale;
    if (keyboard_.open && modal != Modal::exit_prompt && modal != Modal::power_menu) {
        const osk::Layout layout{view.width, view.height};
        if (layout.panel().contains(x, y)) return layout.hit(keyboard_, x, y)[0] >= 0;
    }
    // The topmost layer: a hand where its click acts (as click() routes it), nothing beneath it.
    switch (modal) {
    case Modal::none: break;
    case Modal::exit_prompt: return exit_prompt::Layout{view.width, view.height, promptHasBody()}.hit(x, y) >= 0;
    case Modal::power_menu: return powerMenuGeometryFor(view.width, view.height).hit(x, y) >= 0;
    case Modal::sign_in: return signInHit(x, y) >= 0;
    case Modal::tour: {
        const tour::Layout layout{view.width, view.height, tourCardAtBottom(), tour::Layout::firstFor(static_cast<int>(settings_.home_layout)), tourPanel()};
        return layout.hitButton(x, y, tour_.step > 0) >= 0 ||
               (tour_.step == static_cast<int>(tour::Step::layout) && layout.hitTile(x, y) >= 0) ||
               (tour_.step == static_cast<int>(tour::Step::setup) && layout.hitStep(x, y, desktopStartCount() - 1) >= 0); // Without the step to Tryb TV.
    }
    case Modal::file_browser: {
        const auto& ui = file_browser_;
        const file_browser::Layout layout{view.width, view.height, ui.request.images};
        return layout.back().contains(x, y) || layout.hitButton(x, y, static_cast<int>(ui.buttons().size())) >= 0 ||
               layout.hitPlace(x, y, static_cast<int>(ui.places.size())) >= 0 || layout.hitRow(x, y, static_cast<int>(ui.entries.size()), ui.scroll) >= 0;
    }
    case Modal::library_dialog:
        return library_manager_ui::Layout::of(view.width, view.height, library_dialog_).hit(library_dialog_, x, y) != -3;
    case Modal::custom_editor: {
        if (custom_editor_.limit_open) return custom_game_ui::Layout::of(custom_editor_, view.width, view.height).limitBox().contains(x, y);
        if (custom_editor_.dropdown.open) return custom_game_ui::Layout::of(custom_editor_, view.width, view.height).dropdownAt(x, y) >= 0;
        const auto hit = custom_game_ui::Layout::of(custom_editor_, view.width, view.height).hit(x, y);
        return hit && custom_game_ui::field(*hit) < 0;
    }
    case Modal::metadata:
        if (desktop_meta_.find.open) return meta_find::Layout{view.width, view.height, true}.hit(x, y, desktop_meta_.find) >= 0;
        return desktop_ui::MetaLayout{view.width, view.height, true}.hit(x, y) >= desktop_ui::meta_fields;
    case Modal::bulk_covers: return bulk_covers_ui::Layout{view.width, view.height, bulk_ui_.buttons()}.hit(x, y) >= 0;
    case Modal::dualsense_setup: {
        const auto& ui = dualsense_.setup;
        return (ui.testing() ? dualsense_setup_ui::TestLayout{view.width, view.height, false, ui.pad_mode}.hit(x, y) :
            dualsense_setup_ui::Layout{view.width, view.height, static_cast<int>(ui.progress.steps.size()), ui.buttons()}.hit(x, y)) >= 0;
    }
    case Modal::identify: {
        const identify_ui::Layout layout{view.width, view.height};
        if (!identify_state_.manual) return layout.back().contains(x, y) || (!identify_state_.applying && layout.manualButton().contains(x, y));
        if (identify_state_.menu) return layout.menuHit(x, y, static_cast<int>(identify_ui::providers(identify_state_.emulated).size())) >= 0;
        return layout.back().contains(x, y) || layout.source().contains(x, y) || layout.search().contains(x, y) || layout.hit(x, y, identify_state_) >= 0;
    }
    case Modal::recomp: return recompLayout().hit(recomps_.ui, x, y) != -2;
    case Modal::emulator_setup: return emuSetupLayout().hit(emu_setup_.ui, x, y) != -2;
    case Modal::gog_install: return install_card::hit(gog_install_ui_, view.width, view.height, x, y) >= 0;
    case Modal::companion_picker: return companion_ui::PickerLayout{view.width, view.height}.hit(companion_.picker, x, y) != companion_ui::no_hit;
    case Modal::theme_studio: return themeStudioHot(x, y);
    case Modal::notifications: {
        const auto layout = notificationsLayout();
        return layout.hitButton(x, y) >= 0 || layout.hitRow(x, y, notification_center_.items.size(), notification_center_.scroll) >= 0;
    }
    case Modal::stream_dialog: {
        const auto vp = renderer_.viewport();
        const int rows = moonlight_.dialog.expanded ? static_cast<int>(moonlight_.rows.size()) : 0;
        const stream_dialog_ui::Layout layout{vp.width, vp.height, moonlight_.dialog.expanded, rows, moonlight_.dialog.scroll};
        return layout.hit(x, y) >= 0;
    }
    case Modal::profile: if (recap_.open) return true; else { const auto [px, py] = profilePoint(mouse_x, mouse_y); return profilePointerOver(px, py); }
    case Modal::game_manual: return true;
    case Modal::aurelia: return aurelia_ui::layoutFor(aurelia_ui_, view.width, view.height).hit(aurelia_ui_, x, y) != -9;
    case Modal::whats_new: {
        const update_ui::WhatsNewLayout layout{view.width, view.height};
        return layout.ok().contains(x, y) || (!whats_new_.second.empty() && layout.second().contains(x, y));
    }
    }
    if (launchAnimationActive() || emulationIntroActive()) return false;
    if (mainTabsAt(x, y) != main_tabs::no_focus) return true;
    if (glanceAvailable() && home_widgets::glanceArea(homeWidgetSpots(), glance_hover_motion_.value).contains(x, y)) return true;
    if (glanceOpen() && !friends_open_) return glance_ui::Layout{view.width, view.height}.hit(x, y, glance_) != -100;
    if (screenshotsOpen() && !friends_open_) return true;
    if (companionAvailable() && (home_widgets::companionArea(homeWidgetSpots()).contains(x, y) || renderer_.companionBubble().contains(x, y))) return true;
    if (companionOpen() && !friends_open_ && !keyboard_.open) {
        if (companion_.chat.feed) return companion_ui::FeedLayout{view.width, view.height}.hit(x, y, companion_.feed.view) != companion_ui::FeedLayout::no_hit;
        if (companion_.chat.mind)
            return companion_.chat.mind_hover != companion_ui::no_hit ||
                   companion_ui::Layout{view.width, view.height}.mindClose().contains(x, y);
        const companion_ui::Layout layout{view.width, view.height, desktop_mode_ ? windowDpi() / view.scale : 0};
        return companion_.chat.viewer || layout.hit(x, y, companion_.chat) != companion_ui::no_hit ||
               (!companion_.chat.menu && !companion_.chat.confirm && (renderer_.companionPhoto().contains(x, y) || !renderer_.companionLinkAt(x, y).empty() || !renderer_.companionVideoAt(x, y).empty()));
    }
    if (metroActive() && !friends_open_ && !menu_open_ && !quick_open_ && renderer_.metroTabAt(x, y) >= 0) return true;
    if (homeTabsShown() && !friends_open_ && !menu_open_ && !quick_open_ && !category_menu_open_) {
        if (const auto offset = library_tabs::home::hit(x, y, view.width, homeTabIndex(), 0, homeTabsTaken()); offset && *offset &&
            homeTabIndex() + *offset >= 0 && homeTabIndex() + *offset < static_cast<int>(homeTabs().size())) return true;
    }
    if (screen_ == ScreenMode::plugin_page && !friends_open_) {
        const plugin_ui::Layout layout{view.width, view.height, false, plugin_page_.dialogShape(), plugin_page_.showSearchBar()};
        if (plugin_page_.menu_open) {
            int mg = 0, mr = 0;
            return layout.filterMenuHit(plugin_page_, x, y, mg, mr) || layout.hitTopBar(plugin_page_, x, y) != -2;
        }
        return layout.hitTopBar(plugin_page_, x, y) != -2 || layout.hit(plugin_page_, x, y) >= 0;
    }
    if (downloadsOpen() && !friends_open_) return downloadsHover(x, y);
    if (cropOpen()) {
        const auto layout = cropLayout();
        if (layout.back().contains(x, y)) return true;
        return !crop_state_.loading && crop_state_.error.empty() &&
            ((crop_state_.adjustable() && layout.preview().contains(x, y)) || layout.button(0).contains(x, y) || layout.button(1).contains(x, y));
    }
    if (devicesOpen()) {
        const device_ui::Layout layout{view.width, view.height, device_state_.panel};
        if (device_state_.gallery()) return layout.back().contains(x, y) || layout.hitGallery(device_state_, x, y) >= 0;
        return layout.back().contains(x, y) || (device_state_.panel == devices::Panel::audio ? device_ui::AudioLayout{view.width, view.height}.hit(device_state_, x, y) : layout.hit(x, y, device_state_.rows.size(), device_state_.scroll)) >= 0;
    }
    if (artworkOpen()) {
        const auto layout = artwork_state_.layout(view.width, view.height);
        if (artwork_state_.local_open) return layout.hitLocal(x, y) >= 0;
        if (artwork_state_.provider_open) return layout.hitProvider(x, y) >= 0;
        if (layout.backButton().contains(x, y)) return true;
        if (artwork_state_.applying) return false;
        if (layout.localButton().contains(x, y) || (!artwork_state_.query.empty() && layout.clearButton().contains(x, y))) return true;
        if (artwork_state_.croppable() && layout.cropButton().contains(x, y)) return true;
        if (artwork_state_.providerChoice() && layout.providerButton().contains(x, y)) return true;
        for (int i = 0; i < artwork_state_.railCount(); ++i) if (layout.base().rail(i).contains(x, y)) return true;
        return layout.hit(x, y, artwork_state_.assets.size(), artwork_state_.scroll) >= 0;
    }
    if (settingsOpen() && !friends_open_) {
        const auto layout = settings_ui::Layout::of(view.width, view.height, settings_state_, settings_rows_);
        if (editingSecret()) return layout.secretSave().contains(x, y) || layout.secretCancel().contains(x, y) ||
                                    (layout.import_help && layout.secretBrowse().contains(x, y));
        if (settingsPicking() && settings_rows_[settings_state_.row()].pictures())
            return settings_ui::PictureGrid{view.width, view.height, static_cast<int>(settings_rows_[settings_state_.row()].choices.size())}.hit(x, y) >= 0;
        if (settings_state_.editing && !settings_rows_.empty() && settings_rows_[settings_state_.row()].picker())
            return layout.hitChoice(x, y, static_cast<int>(settings_rows_[settings_state_.row()].pickList(settings_state_.tile).size()), settings_state_.choice) >= 0;
        return layout.hitRail(x, y, settings_motion_.valid ? std::optional{settings_motion_.top_scroll.value} : std::nullopt) >= 0 || layout.backButton().contains(x, y) || (settings_state_.subpage() && layout.pageBack().contains(x, y)) ||
               (settings_save_failed_ && layout.saveStatus().contains(x, y)) ||
               layout.hitRow(x, y, static_cast<int>(settings_rows_.size()), settings_state_.offset()) >= 0;
    }
    if (snitchActive() && !friends_open_ && !menu_open_ && !pending_launch_ &&
        (snitch_layout::hitDock(view.width, view.height, x, y, quick_menu::store_slots, settings_.screenshots_bar, quickBarMask()) >= 0 ||
         snitch_layout::profile().contains(x, y))) return true;
    if (flixRailAt(x, y) >= 0) return true;
    if (emptyHomeActive() && emptyHomeLayout().hit(x, y) >= 0) return true;
    if (quick_open_) {
        if (device_popup_ && !device_popup_->overlay) return devicePopupHover(x, y);
        if (snitchActive()) return false;
        if (mainTabs()) return mainMoreAt(x, y) >= 0;
        return quick_menu::hit(view.width, view.height, x, y, quick_menu::store_slots, false, quick_progress_, settings_.screenshots_bar,
                               quickBarMask(), overlayGlass()) >= 0;
    }
    if (friends_open_ && overFriends(mouse_x)) {
        if (panelHover(x, y)) return true;
        const float drawer_left = panelContents();
        if (panelCombined() && (x < drawer_left || x >= drawer_left + friends_layout::drawer_width)) return false;
        if (plugin_drawer_active_) {
            const plugin_ui::Layout layout{friends_layout::drawer_width, view.height, true};
            return layout.back(x - drawer_left, y) || layout.hit(plugin_page_, x - drawer_left, y) >= 0;
        }
        if (drawerPageOpen()) return drawer_page::Layout{drawer_page_, 0, view.height}.hit(x - drawer_left, y) >= -1;
        if (!friends_list_) // Every widget, the toolbar and the quick switches act on a click.
            return dashboardHit(drawer_left, x, y) != friends_layout::dashboard::no_hit;
        const auto frame = friendsFrame();
        const auto [px, py] = friendsPoint(mouse_x, mouse_y);
        if (friend_chat_.open && (!frame.docked || px >= frame.chat.left)) return frame.chat.hit(px, py) != 0;
        return friendsListHit(frame.list_left, px, py, !frame.docked);
    }
    if (category_menu_open_ && psfiveDropdown()) {
        return renderer_.psfiveMoreMenu(categories_.size(), psfiveVisibleTabs()).hit(x, y, psfiveMenuScroll(), category_menu_progress_) >= 0;
    }
    if (category_menu_open_ && overCategoryMenu(mouse_x)) {
        return category_menu::hit(y, view.height, categories_.size(), category_menu_scroll_) >= 0;
    }
    if (recentSearchesShown() && grid_layout::RecentSearchLayout{view.width, view.height, static_cast<int>(recent_searches_.size())}.hit(x, y) >= 0) return true;
    if (finderShown() && !menu_open_ && finderHit(x, y)) return true;
    if (finderShown() ? finderLayout().back().contains(x, y) : gridScreen(screen_) && gridBackHit(x, y) && !(libraryControls() && library_controls_.open())) return true;
    if (screen_ == ScreenMode::store && !catalog_plugin_.empty() && plugin_ui::Layout::storeSettingsBox(view.width).contains(x, y)) return true;
    if (libraryControls()) {
        const library_ui::Layout layout{view.width};
        if (library_controls_.panel == library_ui::Panel::filters) return layout.hitChoice(x, y) >= 0;
        if (library_controls_.panel == library_ui::Panel::views) {
            const float panel_x = x - library_ui::views::offset(library_views_progress_);
            return library_ui::views::hitOption(panel_x, y, library_controls_, view.height, library_dropdown_progress_) >= 0 ||
                (library_controls_.view_dropdown && library_ui::views::hit(panel_x, y, view.height, library_dropdown_progress_) >= 0);
        }
        if (library_controls_.search && layout.field().contains(x, y)) return true;
        if (grid_scroll_ < 80 || screen_ == ScreenMode::platform_games || library_controls_.search || library_view::pinnedHeader(libraryView()))
            for (const int i : {library_ui::filters_button, library_ui::search_button, library_ui::views_button, library_ui::installed_button})
                if ((i == library_ui::filters_button || screen_ == ScreenMode::library) && layout.button(i).contains(x, y)) return true;
        if (libraryBandHit(x, y) >= 0 || catalogHit(x, y) >= 0) return true; // Siatka's collection tiles, Katalog's list.
        if (!menu_open_ && libraryActions() && !cards_.empty()) {
            const int action = library_presentation::Layout{view.width, view.height, libraryView()}.hitAction(x, y);
            if (action >= 0) return action != library_buttons::play || actionEnabled(cards_[selected_].game);
        }
        if (bigBoxOver(x, y)) return true;
        if (!menu_open_ && libraryOverview() && !cards_.empty()) {
            const int button = overview_layout::Panel{view.width, view.height}.hitButton(x, y);
            if (button >= 0) return button == 0 || actionEnabled(cards_[selected_].game);
        }
    }
    if (achievementsOpen()) {
        const achievements_ui::Layout layout{view.width, view.height};
        if (achievements_.card) return layout.cardBack().contains(x, y);
        return layout.back().contains(x, y) || layout.hitFilter(x, y) >= 0 || layout.hit(x, y, achievements_.items.size(), achievements_.scroll) >= 0; // A row opens its card.
    }
    if (screen_ == ScreenMode::details && !menu_open_) {
        if (psfive_shot_view_ || details_text_view_ || details_card_modal_) return true;
        const auto [px, py] = detailsPoint(x, y);
        const int action = detailsLayout().hit(detailsActions(), px, py);
        return action >= -1 && (action != 0 || (!cards_.empty() && actionEnabled(cards_[0].game)));
    }
    if (menu_open_ && !cards_.empty() && menuDialog()) {
        const auto rows = menuRows();
        const context_menu::Dialog dialog{view.width, view.height, context_menu::rows(rows), rows, 0, settings_.menu_side};
        if (moving_tile_) return context_menu::TileStrip{view.width, view.height}.hit(x, y) != 2;
        return dialog.hit(x, y, dialog.first(menu_selected_)) >= 0;
    }
    if (menu_open_ && !cards_.empty()) {
        const auto& active = cards_[selected_];
        const auto rows = menuRows();
        const bool beside = menuBeside();
        if (context_menu::bounds(active, rows, beside, view.width, view.height, libraryMenuAnchor()).contains(x, y))
            return true;
    }
    if (categoryRailActive() && category_rail::Layout{view.width, view.height, categories_.size(), category_}.hit(x, y) >= 0) return true;
    if (psfiveActive() && !menu_open_ && (psfive_details_hover_section_ >= 0 || (psfiveDetailsShown() && (psfive_shot_view_ || psfive_text_view_ || psfive_card_modal_)) ||
        (psfiveButtons() && psfive_layout::hitAction(x, y, view.height, psfiveScale(), psfiveRaise(), psfive_pill_.width) >= 0) ||
        (psfive_corner_ < 0.5f && psfive_layout::hitTop(x, y, view.width, settings_.psfive_clock) >= 0) || renderer_.psfiveTabAt(x, y) >= 0)) return true;
    if (showcaseActive() && !menu_open_ && renderer_.showcaseActionAt(x, y) >= 0) return true;
    if (glassyActive() && !menu_open_) {
        const bool real_game = selected_ < cards_.size() && isGame(cards_[selected_].game) && !appEntry(cards_[selected_].game);
        const bool glance_chip = !cards_.empty() && !settings_.handheld_mode && settings_.glance && settings_.home_tiles == AppSettings::HomeTiles::layout;
        const bool comp_chip = !cards_.empty() && settings_.companion && settings_.home_tiles == AppSettings::HomeTiles::layout;
        const bool has_clock_pill = settings_.glassy_clock || settings_.glassy_visualizer;
        if (glassy_layout::hitTop(x, y, view.width, view.height, has_clock_pill) >= 0 ||
            glassy_layout::hitRow(x, y, cards_.size(), glassy_scroll_, view.width, view.height, settings_.glassy_large_tiles) >= 0 ||
            (!cards_.empty() && glassy_layout::hitAction(x, y, view.width, view.height, real_game) >= 0) ||
            (categories_.size() > 1 && (glassy_layout::categoryPrev(view.width, view.height).contains(x, y) ||
                                        glassy_layout::categoryNext(view.width, view.height).contains(x, y))) ||
            glassy_layout::widgetChip(glassy_layout::chip_glance, view.width, view.height, glance_chip, comp_chip).contains(x, y) ||
            glassy_layout::widgetChip(glassy_layout::chip_companion, view.width, view.height, glance_chip, comp_chip).contains(x, y))
            return true;
    }
    if (bladesActive() && (bladeLayout().hit(x, y) >= 0 || (category_ == 0 && places::hit(hubLayout().grid().cells(places_.size()), x, y) >= 0))) return true;
    for (auto [i, end] = cardSpan(); i < end; ++i) if (cardHit(i, x, y)) return true;
    if (library_view::metadata(libraryPresentation()) && !ratingUrl().empty() && renderer_.ratingLink().contains(x, y)) return true;
    return false;
}

// Hover across screens, leaving the window, and the end of a mouse drag.
// Tryb TV hides the pointer 3 s after the mouse stopped (a pad in hand); the desktop window never does.
bool Launcher::pointerIdle() const {
    return !desktop_mode_ && GetTickCount64() - pointer_moved_at_ >= 3000;
}

void Launcher::mouseMove(float mouse_x, float mouse_y) {
    if (plugin_rating_drag_) {
        const bool sheet = desktop_mode_ && !desktopEmbedded(); // As the press was read.
        desktopEmbedMap(mouse_x, mouse_y);
        pluginRatingDrag(mouse_x / std::max(0.01f, sheet ? desktopScale() : renderer_.viewport().scale));
        return;
    }
    if (big_box_.dragging) {
        const float scale = std::max(0.01f, renderer_.viewport().scale);
        pointer_last_x_ = mouse_x; pointer_last_y_ = mouse_y;
        bigBoxDrag(mouse_x / scale, mouse_y / scale);
        return;
    }
    // Windows repeats WM_MOUSEMOVE without a move (a window shown or resized): only a real move shows the pointer.
    if (mouse_x != pointer_last_x_ || mouse_y != pointer_last_y_) {
        const auto over = [&](float x, float y) { const float scale = std::max(0.01f, renderer_.viewport().scale); return x >= 0 && (bigBoxOver(x / scale, y / scale) || renderer_.medalNear(x / scale, y / scale)); };
        if (over(mouse_x, mouse_y) || over(pointer_last_x_, pointer_last_y_)) InvalidateRect(hwnd_, nullptr, FALSE); // The disc, the box leans to it.
        pointer_last_x_ = mouse_x; pointer_last_y_ = mouse_y;
        pointer_moved_at_ = GetTickCount64();
        if (!desktop_mode_) {
            art_pointer_card_ = SIZE_MAX;
            if ((screen_ == ScreenMode::shelves || screen_ == ScreenMode::platform_games || gridScreen(screen_)) && !menu_open_ && topModal() == Modal::none) {
                const auto scale = renderer_.viewport().scale;
                for (auto [i, end] = cardSpan(); i < end; ++i) {
                    if (cards_[i].opacity < 0.05f || !cardHit(i, mouse_x / scale, mouse_y / scale)) continue;
                    art_pointer_card_ = i;
                    break;
                }
            }
        }
        if (pointer_hidden_) {
            pointer_hidden_ = false;
            POINT cursor{};
            if (GetCursorPos(&cursor) && WindowFromPoint(cursor) == hwnd_) SetCursor(LoadCursorW(nullptr, IDC_ARROW));
        }
    }
    if (topModal() == Modal::aurelia) {
        if (desktop_mode_ && desktopModalMove(mouse_x, mouse_y)) return; // Drawn as a desktop dialog.
        const auto view = dialogViewport();
        const int hit = aurelia_ui::layoutFor(aurelia_ui_, view.width, view.height).hit(aurelia_ui_, mouse_x / view.scale, mouse_y / view.scale);
        if (aurelia_ui_.hover != hit) { aurelia_ui_.hover = hit; InvalidateRect(hwnd_, nullptr, FALSE); }
        return;
    }
    if (topModal() == Modal::theme_studio) {
        const auto view = dialogViewport();
        if (theme_.dragging) themeStudioDrag(mouse_x / view.scale, mouse_y / view.scale);
        else themeStudioHover(mouse_x / view.scale, mouse_y / view.scale);
        return;
    }
    if (topModal() == Modal::emulator_setup) {
        const auto view = dialogViewport();
        emuSetupPointer(mouse_x / view.scale, mouse_y / view.scale);
        return;
    }
    if (topModal() == Modal::recomp) {
        const auto view = dialogViewport();
        recompPointer(mouse_x / view.scale, mouse_y / view.scale);
        return;
    }
    if (topModal() == Modal::gog_install) {
        const auto view = dialogViewport();
        const int row = install_card::hit(gog_install_ui_, view.width, view.height, mouse_x / view.scale, mouse_y / view.scale);
        if (gog_install_ui_.hover != row) { gog_install_ui_.hover = row; InvalidateRect(hwnd_, nullptr, FALSE); }
        return;
    }
    companionPointer(mouse_x, mouse_y);
    if (topModal() == Modal::companion_picker) {
        const auto view = dialogViewport();
        const int hit = companion_ui::PickerLayout{view.width, view.height}.hit(companion_.picker, mouse_x / view.scale, mouse_y / view.scale);
        if (companion_.picker.hover != hit) { companion_.picker.hover = hit; InvalidateRect(hwnd_, nullptr, FALSE); }
        return;
    }
    if (topModal() == Modal::game_manual) return;
    if (topModal() == Modal::notifications) {
        const auto view = dialogViewport();
        notificationsHover(mouse_x / view.scale, mouse_y / view.scale);
        return;
    }
    if (topModal() == Modal::stream_dialog) {
        const auto view = dialogViewport();
        streamDialogHover(mouse_x / view.scale, mouse_y / view.scale);
        return;
    }
    if (topModal() == Modal::profile) {
        if (desktopChromeMove(mouse_x, mouse_y)) { profilePointer(-1e6f, -1e6f); return; } // The sidebar's hover; the page's goes.
        const auto [px, py] = profilePoint(mouse_x, mouse_y);
        profilePointer(px, py);
        return;
    }
    if (topModal() == Modal::metadata) {
        const auto view = dialogViewport();
        metadataPointer(mouse_x / view.scale, mouse_y / view.scale);
        return;
    }
    if (desktopTextDrag(mouse_x)) return; // Selecting in a desktop field.
    using namespace settings_ui;
    if (desktop_mode_) {
        if (desktopModalMove(mouse_x, mouse_y)) return; // A desktop dialog over everything else.
        const int strip = windowStripHit(mouse_x, mouse_y);
        if (strip != desktop_strip_hover_) { desktop_strip_hover_ = strip; InvalidateRect(hwnd_, nullptr, FALSE); }
        if (musicDesktopBarShown() && topModal() == Modal::none && !friends_open_ && !power_menu_ && !exit_prompt_ &&
            musicDesktopBarMove(mouse_x, mouse_y)) {
            if (!(desktop_hover_ == desktop_ui::Hit{})) { desktop_hover_ = {}; InvalidateRect(hwnd_, nullptr, FALSE); }
            if (!(desktop_sheet_hover_ == desktop_ui::SheetHit{})) { desktop_sheet_hover_ = {}; InvalidateRect(hwnd_, nullptr, FALSE); }
            return;
        }
        // The library: its hover, drags and menus (open dialogs and the drawer keep theirs).
        if (desktopActive() && ((topModal() == Modal::none && !friends_open_ && !quick_open_) || desktop_drag_.kind != DesktopDrag::Kind::none)) {
            desktopMouseMove(mouse_x, mouse_y);
            return;
        }
        if (friendsDocked() && desktopChromeMove(mouse_x, mouse_y)) return; // Znajomi: the sidebar's hover beside the page.
        if (desktopActive() && !(desktop_hover_ == desktop_ui::Hit{})) { desktop_hover_ = {}; InvalidateRect(hwnd_, nullptr, FALSE); }
        if (desktopSheet() && topModal() == Modal::none && !friends_open_ && desktop_menu_) { desktopMouseMove(mouse_x, mouse_y); return; } // Szczegóły' "…" menu.
        if (desktopSheet() && topModal() == Modal::none && !friends_open_) { desktopChromeMove(mouse_x, mouse_y); desktopSettingsMove(mouse_x, mouse_y); return; }
        if (desktopEmbedded()) {
            // The sheet's ✕, then the screen beneath in its own canvas.
            const float scale = desktopScale();
            const auto view = renderer_.desktopViewport();
            const bool close = desktop_ui::embedSheet(view.width, view.height).close().contains(mouse_x / scale, mouse_y / scale);
            const desktop_ui::SheetHit hit = close ? desktop_ui::SheetHit{desktop_ui::SheetHit::Kind::close} : desktop_ui::SheetHit{};
            if (!(hit == desktop_sheet_hover_)) { desktop_sheet_hover_ = hit; InvalidateRect(hwnd_, nullptr, FALSE); }
            desktopEmbedMap(mouse_x, mouse_y);
        }
    }
    const auto glance_view = renderer_.viewport();
    const auto widget_spots = homeWidgetSpots();
    const bool glance_hover = glanceAvailable() && home_widgets::glanceArea(widget_spots, glance_hover_motion_.value).contains(mouse_x / glance_view.scale, mouse_y / glance_view.scale);
    if (hubHover(mouse_x / glance_view.scale, mouse_y / glance_view.scale)) {}
    if (glance_hover_ != glance_hover) { glance_hover_ = glance_hover; InvalidateRect(hwnd_, nullptr, FALSE); }
    {
        // Pasek boczny: the icon under the pointer lights up and names itself.
        const int rail = flixRailAt(mouse_x / glance_view.scale, mouse_y / glance_view.scale);
        if (flix_rail_hover_ != rail) { flix_rail_hover_ = rail; InvalidateRect(hwnd_, nullptr, FALSE); }
        // The empty home's buttons: the one under the pointer lights up.
        const int empty = emptyHomeActive() ? emptyHomeLayout().hit(mouse_x / glance_view.scale, mouse_y / glance_view.scale) : -1;
        if (empty_hover_ != empty) { empty_hover_ = empty; InvalidateRect(hwnd_, nullptr, FALSE); }
        if (recentSearchesShown() && topModal() == Modal::none && !quick_open_ && !friends_open_) {
            const grid_layout::RecentSearchLayout history{glance_view.width, glance_view.height, static_cast<int>(recent_searches_.size())};
            const int hit = history.hit(mouse_x / glance_view.scale, mouse_y / glance_view.scale);
            if (hit >= 0 && hit != recent_search_focus_) {
                grid_back_focus_ = false; finder_.installed_focus = false; recent_search_focus_ = hit; clear_history_confirm_ = false;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
        }
        // Siatka's collection tiles: the one under the pointer lights up.
        const int band = libraryBandHit(mouse_x / glance_view.scale, mouse_y / glance_view.scale);
        if (band_hover_ != band) { band_hover_ = band; InvalidateRect(hwnd_, nullptr, FALSE); }
        const int entry = catalogHit(mouse_x / glance_view.scale, mouse_y / glance_view.scale); // Katalog's list.
        if (catalog_.hover != entry) { catalog_.hover = entry; InvalidateRect(hwnd_, nullptr, FALSE); }
    }
    if (glanceOpen() && !friends_open_ && !power_menu_ && !exit_prompt_) {
        const int hover = glance_ui::Layout{glance_view.width,glance_view.height}.hit(mouse_x/glance_view.scale,mouse_y/glance_view.scale,glance_);
        if (glance_.hover != hover) { glance_.hover = hover; InvalidateRect(hwnd_,nullptr,FALSE); }
    }
    if (screenshotsOpen() && !friends_open_ && !power_menu_ && !exit_prompt_) {
        screenshotsHover(mouse_x / glance_view.scale, mouse_y / glance_view.scale);
    }
    if (musicPlayerOpen() && !desktop_mode_ && !friends_open_ && !power_menu_ && !exit_prompt_) {
        musicMove(mouse_x, mouse_y);
        return;
    }
    {
        const auto tile = home_widgets::companionArea(widget_spots);
        const float x = mouse_x / glance_view.scale, y = mouse_y / glance_view.scale;
        const bool hover = companionAvailable() && (tile.contains(x, y) || renderer_.companionBubble().contains(x, y));
        if (companion_.hover != hover) { companion_.hover = hover; InvalidateRect(hwnd_, nullptr, FALSE); }
        if (companionOpen() && !friends_open_ && !power_menu_ && !exit_prompt_) {
            const auto& chat = companion_.chat;
            const companion_ui::Layout layout{glance_view.width, glance_view.height, desktop_mode_ ? windowDpi() / glance_view.scale : 0};
            int hit = (chat.viewer || chat.mind || chat.feed) ? companion_ui::no_hit : layout.hit(x, y, chat);
            // Her photo in the log: a click enlarges it.
            if (hit == companion_ui::no_hit && !chat.viewer && !chat.mind && !chat.feed && !chat.menu && !chat.confirm && renderer_.companionPhoto().contains(x, y)) hit = companion_ui::photo_hit;
            if (chat.hover != hit) {
                companion_.chat.hover = hit;
                if (chat.menu && companion_ui::Layout::wardrobe(chat)) {
                    if (const int row = companion_ui::menuRowOf(hit); row >= 0) companion_.chat.menu_focus = row;
                }
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
        }
    }
    if (library_view_drag_) {
        if (library_controls_.panel != library_ui::Panel::views || library_controls_.view_dropdown || !libraryOverview()) { pointerUp(); return; }
        const int columns = library_ui::views::columnsAt(mouse_x / renderer_.viewport().scale - library_ui::views::offset(library_views_progress_));
        if (columns != library_controls_.options.overview_columns) { library_controls_.options.overview_columns = columns; applyLibraryOptions(); }
        return;
    }
    psfiveHover(mouse_x / renderer_.viewport().scale, mouse_y / renderer_.viewport().scale);
    glassyHover(mouse_x / renderer_.viewport().scale, mouse_y / renderer_.viewport().scale);
    {
        const auto view = renderer_.viewport();
        const float vx = mouse_x / view.scale, vy = mouse_y / view.scale;
        const int next_detail_hover =
            (screen_ == ScreenMode::details && !menu_open_ && !desktop_mode_ && !achievementsOpen() && !psfive_shot_view_ && !details_text_view_ && !details_card_modal_ &&
             !friends_open_ && topModal() == Modal::none && !cards_.empty())
                ? detailsLayout().hit(detailsActions(), detailsPoint(vx, vy).first, detailsPoint(vx, vy).second)
                : -3;
        if (detail_hover_ != next_detail_hover) { detail_hover_ = next_detail_hover; InvalidateRect(hwnd_, nullptr, FALSE); }

        const auto next_editor_hover =
            (topModal() == Modal::custom_editor && !desktop_mode_ && !custom_editor_.dropdown.open && !custom_editor_.limit_open)
                ? custom_game_ui::Layout::of(custom_editor_, view.width, view.height).hit(vx, vy)
                : std::nullopt;
        if (custom_editor_hover_ != next_editor_hover) { custom_editor_hover_ = next_editor_hover; InvalidateRect(hwnd_, nullptr, FALSE); }

        const int next_artwork_hover =
            (artworkOpen() && !desktop_mode_ && !artwork_state_.local_open && !artwork_state_.provider_open && !artwork_state_.results_mode && topModal() == Modal::none)
                ? artwork_state_.layout(view.width, view.height).hit(vx, vy, artwork_state_.assets.size(), artwork_state_.scroll)
                : -1;
        if (artwork_hover_cell_ != next_artwork_hover) { artwork_hover_cell_ = next_artwork_hover; InvalidateRect(hwnd_, nullptr, FALSE); }

        int next_crop_hover = -2;
        if (cropOpen() && topModal() == Modal::none) {
            const auto cl = cropLayout();
            if (cl.back().contains(vx, vy)) next_crop_hover = -1;
            else if (!crop_state_.loading && crop_state_.error.empty()) {
                if (cl.button(0).contains(vx, vy)) next_crop_hover = 0;
                else if (cl.button(1).contains(vx, vy)) next_crop_hover = 1;
            }
        }
        if (crop_hover_ != next_crop_hover) { crop_hover_ = next_crop_hover; InvalidateRect(hwnd_, nullptr, FALSE); }

        int next_dl_hover = -2;
        if (downloadsOpen() && !desktop_mode_ && !friends_open_ && topModal() == Modal::none) {
            const downloads_ui::Layout dl{view.width, view.height};
            if (dl.back().contains(vx, vy)) next_dl_hover = -1;
            else if (downloads_state_.multipleDrives() && dl.storage(true).contains(vx, vy)) {
                next_dl_hover = dl.storagePrev().contains(vx, vy) ? -5 : dl.storageNext().contains(vx, vy) ? -6 : -4;
            }
            else next_dl_hover = dl.hit(vx, vy, static_cast<int>(downloads_state_.rows.size()), downloads_state_.scroll);
            if (next_dl_hover < -1 && next_dl_hover > -4) next_dl_hover = -2;
            if (downloads_state_.store && dl.store().contains(vx, vy)) next_dl_hover = -3;
            const int button = next_dl_hover >= 0 ? dl.hitButton(downloads_state_.rows[static_cast<size_t>(next_dl_hover)], next_dl_hover, vx, vy, downloads_state_.scroll) : -1;
            if (downloads_state_.hover_button != button) { downloads_state_.hover_button = button; InvalidateRect(hwnd_, nullptr, FALSE); }
        }
        if (downloads_hover_ != next_dl_hover) { downloads_hover_ = next_dl_hover; InvalidateRect(hwnd_, nullptr, FALSE); }

        if (achievementsOpen() && !desktop_mode_ && topModal() == Modal::none) {
            const achievements_ui::Layout al{view.width, view.height};
            const bool hb = !achievements_.card && al.back().contains(vx, vy);
            const int hf = !achievements_.card ? al.hitFilter(vx, vy) : -1;
            const int hr = !achievements_.card ? al.hit(vx, vy, achievements_.items.size(), achievements_.scroll) : -1;
            if (achievements_.hover_back != hb || achievements_.hover_filter != hf || achievements_.hover_row != hr) {
                achievements_.hover_back = hb; achievements_.hover_filter = hf; achievements_.hover_row = hr;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
        } else if (achievements_.hover_back || achievements_.hover_filter >= 0 || achievements_.hover_row >= 0) {
            achievements_.hover_back = false; achievements_.hover_filter = -1; achievements_.hover_row = -1;
        }
    }
    if (profiles_.sign_in.open && !exit_prompt_ && !power_menu_) { const auto view = dialogViewport(); signInHover(mouse_x / view.scale, mouse_y / view.scale); return; }
    if (tour_.open && !exit_prompt_) { const auto view = dialogViewport(); tourHover(mouse_x / view.scale, mouse_y / view.scale); return; }
    if (fileBrowserOpen()) { const auto view = dialogViewport(); fileBrowserHover(mouse_x / view.scale, mouse_y / view.scale); return; }
    if (color_editor_.open) { if (color_editor_.dragging) colorEditorDrag(mouse_x / renderer_.viewport().scale); return; }
    if (friendChatOpen()) { // The conversation's Back, field and Send under the pointer.
        const auto frame = friendsFrame();
        const auto [px, py] = friendsPoint(mouse_x, mouse_y);
        const int hover = frame.chat.hit(px, py);
        if (friend_chat_.hover != hover) { friend_chat_.hover = hover; InvalidateRect(hwnd_, nullptr, FALSE); }
    }
    if (drawer_page_drag_) { const auto view = drawerViewport(); drawerPageDrag(mouse_x / view.scale - panelContents()); return; }
    if (friends_open_ && drawerPageOpen() && topModal() == Modal::none) { const auto view = drawerViewport(); drawerPageHover(mouse_x / view.scale - panelContents(), mouse_y / view.scale); }
    if (dashboard_press_source_ == 3 || (dashboardShown() && topModal() == Modal::none)) { const auto view = drawerViewport(); dashboardPointerMove(mouse_x / view.scale, mouse_y / view.scale); return; }
    if (devicesOpen()) { const auto view = renderer_.viewport(); deviceDrag(mouse_x / view.scale, mouse_y / view.scale); return; }
    if (cropOpen()) { const auto view = renderer_.viewport(); cropDrag(mouse_x / view.scale, mouse_y / view.scale); return; }
    if (!settingsOpen()) return;
    const auto view = renderer_.viewport();
    if (!settings_dragging_) {
        const auto layout = Layout::of(view.width, view.height, settings_state_, settings_rows_);
        const float x = mouse_x / view.scale, y = mouse_y / view.scale;
        const bool modal_edit = settings_state_.editing &&
            (settings_rows_.empty() || !Layout::hasDangerBadge(settings_rows_[settings_state_.row()]));
        const int row = modal_edit || customEditorOpen() || friends_open_ ? -1 : layout.hitRow(x, y, static_cast<int>(settings_rows_.size()), settings_state_.offset());
        int option = -1;
        if (row >= 0 && settings_rows_[row].control == Control::layout && layout.layoutBand(row, settings_state_.offset()).contains(x, y)) {
            const float first = layout.layoutFirstOf(row, settings_rows_[row].choice);
            for (int i = 0; i < home_layout_count; ++i) if (layout.layoutOption(row, settings_state_.offset(), i, first).contains(x, y)) option = i;
        }
        const int badge = row >= 0 && !settings_rows_[row].reset.empty() && !settings_rows_[row].badge.empty() &&
                          layout.badge(row, settings_state_.offset(), settings_rows_[row]).contains(x, y) ? row : -1;
        if (settings_hover_row_ != row || settings_preview_.option != option || settings_hover_badge_ != badge) {
            settings_hover_row_ = row; settings_hover_badge_ = badge; settings_preview_.focus(option, GetTickCount64());
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return;
    }
    const auto track = Layout::of(view.width, view.height, settings_state_, settings_rows_).track(settings_state_.row(), settings_state_.offset());
    settingsSetLevel((mouse_x / view.scale - track.left) / (track.right - track.left));
}

void Launcher::mouseLeave() {
    if (pointer_last_x_ >= 0) { pointer_last_x_ = pointer_last_y_ = -1; InvalidateRect(hwnd_, nullptr, FALSE); }
    if (art_pointer_card_) art_pointer_card_ = SIZE_MAX;
    if (desktop_sheet_hover_.kind == desktop_ui::SheetHit::Kind::tile) {
        desktop_sheet_hover_ = {};
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
    if (companion_.link_pointer || companion_.picker.hover != companion_ui::no_hit) {
        companion_.link_pointer.reset(); companion_.picker.hover = companion_ui::no_hit;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
    if (desktop_mode_ && (desktop_strip_hover_ >= 0 || !(desktop_hover_ == desktop_ui::Hit{}))) {
        desktop_strip_hover_ = -1;
        if (desktop_drag_.kind == DesktopDrag::Kind::none) desktop_hover_ = {}; // A drag keeps its capture.
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
    if (glance_.hover != -100) { glance_.hover = -100; InvalidateRect(hwnd_,nullptr,FALSE); }
    if (glance_hover_) { glance_hover_ = false; InvalidateRect(hwnd_, nullptr, FALSE); }
    if (companion_.hover || companion_.chat.hover != companion_ui::no_hit) { companion_.hover = false; companion_.chat.hover = companion_ui::no_hit; InvalidateRect(hwnd_, nullptr, FALSE); }
    psfive_more_hover_ = false;
    if (psfive_top_hover_ || psfive_details_hover_section_ >= 0 || psfive_action_hover_ >= 0 || detail_hover_ != -3 ||
        glassy_top_hover_ >= 0 || glassy_action_hover_ >= 0 || glassy_row_hover_ >= 0 || glassy_chip_hover_ >= 0 ||
        artwork_hover_cell_ >= 0 || crop_hover_ != -2 || downloads_hover_ != -2 || custom_editor_hover_.has_value() ||
        achievements_.hover_back || achievements_.hover_filter >= 0 || achievements_.hover_row >= 0) {
        psfive_top_hover_ = false;
        psfive_details_hover_section_ = psfive_details_hover_index_ = -1;
        psfive_action_hover_ = -1;
        glassy_top_hover_ = glassy_action_hover_ = glassy_row_hover_ = glassy_chip_hover_ = -1;
        detail_hover_ = -3;
        artwork_hover_cell_ = -1;
        crop_hover_ = -2;
        downloads_hover_ = -2;
        custom_editor_hover_.reset();
        achievements_.hover_back = false; achievements_.hover_filter = -1; achievements_.hover_row = -1;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
    if (profiles_.sign_in.open) signInHover(-1e6f, -1e6f);
    if (tour_.open) tourHover(-1e6f, -1e6f);
    if (settings_hover_row_ < 0 && settings_preview_.option < 0) return;
    settings_hover_row_ = settings_hover_badge_ = -1; settings_preview_.focus(-1, GetTickCount64());
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::pointerUp(bool cancelled) {
    pluginRatingRelease(cancelled);
    desktopTextRelease();
    companion_.chat.mind_dragging = false;
    if (desktop_mode_ && cancelled && (desktop_drag_.kind != DesktopDrag::Kind::none || desktop_pressed_.target != desktop_ui::Target::none)) {
        // Capture lost (Alt+Tab, a dialog): the drag or press ends without acting.
        desktop_drag_ = {}; desktop_pressed_ = {};
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
    if (library_view_drag_) { library_view_drag_ = false; if (GetCapture() == hwnd_) ReleaseCapture(); saveLibraryPreferences(); }
    if (std::exchange(drawer_page_drag_, false) && GetCapture() == hwnd_) ReleaseCapture();
    if (cancelled) panelCancelPress(3);
    if (cancelled && dashboard_press_source_ == 3) dashboardCancelPress();
    else dashboardPress(3, false, GetTickCount64());
    if (audio_drag_column_ >= 0) {
        audio_drag_column_ = -1; device_state_.audio_edit_column = -1;
        if (GetCapture() == hwnd_) ReleaseCapture();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
    if (crop_state_.dragging) { crop_state_.dragging = false; if (GetCapture() == hwnd_) ReleaseCapture(); }
    if (color_editor_.dragging) { color_editor_.dragging = false; if (GetCapture() == hwnd_) ReleaseCapture(); }
    if (theme_.dragging) { themeStudioRelease(); if (GetCapture() == hwnd_) ReleaseCapture(); }
    bigBoxRelease(cancelled);
    if (!settings_dragging_) return;
    settings_dragging_ = false;
    if (GetCapture() == hwnd_) ReleaseCapture();
    saveSettings();
}
