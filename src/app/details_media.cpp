// Szczegóły → Zrzuty ekranu i podobne gry (Interfejs, on by default): the game's page goes on below
// its cards, in Tryb TV and in the desktop window: the Steam store's screenshots of the game and
// similar games from the library, as PSfive's sheet under the row shows them. Both are loaded and
// kept by src/app/psfive_details.cpp (psfive_shot_full_urls_, psfive_similar_games_ and the
// renderer's psfive slots); a screenshot opens full screen in the same viewer.
// Tryb TV: Down from the buttons or the cards scrolls the page up to the strips
// (details_layout::Layout::scroll); Back there returns to the buttons. Desktop: two more sections of
// the scrolling sheet (src/ui/details_media_renderer.cpp).
#include "launcher.hpp"
#include "../ui/details_modal.hpp"
#include "../ui/game_details_layout.hpp"
#include "../ui/ui_motion.hpp"

#include <algorithm>
#include <cmath>

bool Launcher::detailsMedia() const {
    return settings_.details_media && screen_ == ScreenMode::details && !cards_.empty() && isGame(cards_[0].game);
}

bool Launcher::detailsMediaReady() const { return detailsMedia() && gameKey(cards_[0].game) == psfive_details_key_; }

// A screenshot opened from it fills the screen, card or not.
bool Launcher::detailsWindow() const { return settings_.details_window && screen_ == ScreenMode::details && !desktop_mode_ && !psfive_shot_view_; }
Viewport Launcher::detailsView() const {
    auto view = renderer_.viewport();
    if (!detailsWindow()) return view;
    const details_modal::Layout card{view.width, view.height};
    view.width = card.canvasWidth(); view.height = card.canvasHeight(); view.scale *= card.scale();
    return view;
}
std::pair<float, float> Launcher::detailsPoint(float x, float y) const {
    if (!detailsWindow()) return {x, y};
    const auto view = renderer_.viewport();
    const details_modal::Layout card{view.width, view.height};
    return {card.canvasX(x), card.canvasY(y)};
}

details_layout::Layout Launcher::detailsLayout() const {
    const auto view = detailsView();
    return {view.width, view.height, details_scroll_};
}

void Launcher::detailsMediaActions(details_layout::Actions& actions) const {
    if (!detailsMediaReady()) return;
    actions.shots = psfive_shot_full_urls_.size();
    actions.similar = psfive_similar_games_.size();
    actions.shots_loading = psfive_shots_loading_;
    actions.shots_scroll = psfive_shots_scroll_;
    actions.similar_scroll = psfive_similar_scroll_;
}

bool Launcher::detailsMediaFocused() const { return details_layout::shotAction(detail_action_) || details_layout::similarAction(detail_action_); }

void Launcher::detailsMediaOpened() {
    details_scroll_ = 0;
    details_card_modal_ = 0;
    details_text_view_ = false;
    detail_hover_ = -3;
    psfive_shot_view_ = false;
    if (detailsMedia()) psfiveLoadDetails(cards_[0].game);
}

// Enter (or a click) on a card or strip item; Enter in an open modal or shot viewer closes it.
bool Launcher::detailsMediaAccept() {
    if (screen_ != ScreenMode::details) return false;
    if (psfive_shot_view_) { detailsCloseShot(); audio_.context(); return true; }
    if (details_text_view_ || details_card_modal_) {
        details_text_view_ = false; details_card_modal_ = 0; psfive_modal_scroll_ = 0;
        audio_.context(); InvalidateRect(hwnd_, nullptr, FALSE); return true;
    }
    if (detail_action_ == details_layout::description_action) { // Opis: unified frosted-glass modal.
        details_text_view_ = true; details_card_modal_ = 1; psfive_modal_scroll_ = 0;
        audio_.context(); InvalidateRect(hwnd_, nullptr, FALSE); return true;
    }
    if (detail_action_ == details_layout::playtime_action || (!desktop_mode_ && detail_action_ >= 0 && detail_action_ == pluginDetailAction())) {
        // Czas gry: unified frosted-glass modal with playtime + HLTB breakdown (matching PSfive).
        details_card_modal_ = 2; psfive_modal_scroll_ = 0;
        audio_.context(); InvalidateRect(hwnd_, nullptr, FALSE); return true;
    }
    if (detail_action_ == details_layout::facts_action) { // Informacje: unified frosted-glass modal.
        details_card_modal_ = 3; psfive_modal_scroll_ = 0;
        audio_.context(); InvalidateRect(hwnd_, nullptr, FALSE); return true;
    }
    if (!detailsMediaReady()) return false;
    if (details_layout::shotAction(detail_action_)) {
        const auto index = static_cast<size_t>(detail_action_ - details_layout::shot_action);
        if (index >= psfive_shot_full_urls_.size()) return true;
        psfive_shot_ = index;
        psfiveViewShot();
        return true;
    }
    if (details_layout::similarAction(detail_action_)) {
        const auto index = static_cast<size_t>(detail_action_ - details_layout::similar_action);
        if (index < psfive_similar_games_.size()) { const auto game = psfive_similar_games_[index]; openDetails(game); }
        return true;
    }
    return false;
}

void Launcher::detailsCloseShot() {
    if (!psfive_shot_view_) return;
    psfive_shot_view_ = false;
    // The focus on the picture last shown (the viewer walks the strip with Left and Right).
    if (!desktop_mode_ && psfive_shot_ < psfive_shot_full_urls_.size()) detail_action_ = details_layout::shot_action + static_cast<int>(psfive_shot_);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// The viewer's Left and Right: the strip's previous or next picture.
void Launcher::detailsShotStep(int amount) {
    if (!psfive_shot_view_ || !amount) return;
    const int count = static_cast<int>(psfive_shot_full_urls_.size());
    const int next = std::clamp(static_cast<int>(psfive_shot_) + (amount < 0 ? -1 : 1), 0, std::max(0, count - 1));
    if (next == static_cast<int>(psfive_shot_)) { navigationBoundary(); return; }
    psfive_shot_ = static_cast<size_t>(next);
    if (!desktop_mode_) detail_action_ = details_layout::shot_action + next;
    psfiveViewShot();
    audio_.navigate();
}

// Back from a strip or open card modal: closes the modal or returns up to the buttons.
bool Launcher::detailsMediaBack() {
    if (screen_ != ScreenMode::details) return false;
    if (psfive_shot_view_) { detailsCloseShot(); audio_.navigate(); return true; }
    if (details_text_view_ || details_card_modal_) {
        details_text_view_ = false; details_card_modal_ = 0; psfive_modal_scroll_ = 0;
        audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE); return true;
    }
    const bool on_card = [&] {
        const auto all = detailsLayout().items(detailsActions());
        const auto* item = detailsLayout().find(all, detail_action_);
        return item && item->card();
    }();
    if (!detailsMediaFocused() && !(on_card && details_scroll_ > 1.0f)) return false;
    const auto row = detailsLayout().buttons(detailsActions());
    detail_action_ = std::any_of(row.begin(), row.end(), [&](const details_layout::Item& item) { return item.action == detail_column_; }) ? detail_column_ : 0;
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

// The wheel on a page with an open card modal or strips: scrolls the modal or steps between sections.
bool Launcher::detailsMediaWheel(int amount) {
    if (!amount) return psfive_shot_view_ || details_text_view_ || details_card_modal_ > 0;
    if (psfive_shot_view_) return true;
    if (details_text_view_ || details_card_modal_) {
        const float next = std::clamp(psfive_modal_scroll_ + static_cast<float>(amount) * 72.0f, 0.0f, 2400.0f);
        if (std::abs(next - psfive_modal_scroll_) >= 0.5f) { psfive_modal_scroll_ = next; InvalidateRect(hwnd_, nullptr, FALSE); }
        return true;
    }
    if (!detailsMediaReady()) {
        detailsMove(0, amount < 0 ? -1 : 1);
        return true;
    }
    details_layout::Actions actions;
    detailsMediaActions(actions);
    if (!actions.shots && !actions.similar) return false;
    detailsMove(0, amount < 0 ? -1 : 1);
    return true;
}

// The similar games' covers from the artwork cache, asked for once when missing (PSfive's sheet and Szczegóły).
void Launcher::bindSimilarCovers(bool& needs_paint) {
    for (size_t i = 0; i < psfive_similar_games_.size() && i < psfive_similar_bound_.size(); ++i) {
        const auto& game = psfive_similar_games_[i];
        const auto* art = art_.find(gameKey(game));
        if (psfive_similar_bound_[i] && renderer_.hasPsfiveSimilar(i)) {
            if (art && art->cover) renderer_.setPsfiveSimilar(i, art->cover, art->focus); // A crop chosen or found later.
            continue;
        }
        if (art && art->cover) { renderer_.setPsfiveSimilar(i, art->cover, art->focus); psfive_similar_bound_[i] = true; needs_paint = true; }
        else if (!psfive_similar_bound_[i]) { requestArt(game, CoverMessage::Kind::cover); psfive_similar_bound_[i] = true; }
    }
}

void Launcher::tickDetailsMedia(float dt, bool& needs_paint) {
    if (screen_ != ScreenMode::details || cards_.empty()) {
        details_scroll_ = 0;
        details_text_view_ = false;
        details_card_modal_ = 0;
        detail_hover_ = -3;
        if (psfive_shot_view_ && !psfiveDetailsShown()) psfive_shot_view_ = false;
        return;
    }
    const bool has_media = detailsMedia();
    if (has_media && gameKey(cards_[0].game) != psfive_details_key_) psfiveLoadDetails(cards_[0].game);
    const auto view = detailsView();
    const details_layout::Layout layout{view.width, view.height};
    const auto actions = detailsActions();
    const auto all = layout.items(actions);
    const auto* focused_item = layout.find(all, detail_action_);
    // A focus gone with the strips (another game's, fewer pictures): the primary button.
    if (detailsMediaFocused() && !focused_item) { detail_action_ = 0; focused_item = layout.find(all, 0); }
    const auto ease = [&](float& value, float wanted, float rate) {
        const float before = value;
        if (std::abs(wanted - value) > 0.3f) { value += (wanted - value) * ui_motion::share(dt, rate); needs_paint = true; }
        else value = wanted;
        return value - before;
    };
    const float wanted_scroll = detailsMediaFocused() ? layout.mediaScroll(actions, details_layout::similarAction(detail_action_))
                              : (focused_item && focused_item->card()) ? layout.cardsScroll()
                              : 0.0f;
    const float scroll_moved = ease(details_scroll_, wanted_scroll, 9.0f);
    if (details_glide_.valid && std::abs(scroll_moved) > 0.001f) {
        details_glide_.box.top.value -= scroll_moved;
        details_glide_.box.bottom.value -= scroll_moved;
    }
    if (!has_media) return;
    if (!desktop_mode_) {
        const float shot_step = details_layout::Layout::shot_width + details_layout::Layout::strip_gap;
        const float similar_step = details_layout::Layout::similar_size + details_layout::Layout::strip_gap;
        const auto shot = details_layout::shotAction(detail_action_) ? static_cast<size_t>(detail_action_ - details_layout::shot_action) : 0;
        const auto similar = details_layout::similarAction(detail_action_) ? static_cast<size_t>(detail_action_ - details_layout::similar_action) : 0;
        const float shots_moved = ease(psfive_shots_scroll_, layout.stripScroll(shot, actions.shots, shot_step), 14.0f);
        const float similar_moved = ease(psfive_similar_scroll_, layout.stripScroll(similar, actions.similar, similar_step), 14.0f);
        if (details_glide_.valid) {
            const float dx = details_layout::shotAction(detail_action_) ? shots_moved : details_layout::similarAction(detail_action_) ? similar_moved : 0.0f;
            if (std::abs(dx) > 0.001f) {
                details_glide_.box.left.value -= dx;
                details_glide_.box.right.value -= dx;
            }
        }
    }
    bindSimilarCovers(needs_paint);
}
