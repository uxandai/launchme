// Gablota (src/ui/showcase_layout.hpp): the home of one game at a time. Its rows are the default home's; Up and Down walk the
// games of a category, LB/RB (and the main tabs' triggers) the categories, Left and Right the two buttons, Y turns the box.
#include "launcher.hpp"
#include "../library/steam_stats.hpp"
#include "../platform/unicode_text.hpp"
#include "../ui/showcase_layout.hpp"

#include <algorithm>

bool Launcher::showcaseActive() const {
    return settings_.home_layout == AppSettings::HomeLayout::showcase && screen_ == ScreenMode::shelves && !desktop_mode_;
}

void Launcher::showcaseTarget(size_t index, float& x, float& y, float& size, float& aspect, float& delay) const {
    const auto view = renderer_.viewport();
    const showcase_layout::Layout layout{view.width, view.height};
    x = layout.titleLeft();
    y = layout.slot(static_cast<float>(index) - static_cast<float>(selected_));
    size = 100 * layout.unit();
    aspect = layout.titleWidth() / std::max(1.0f, size);
    delay = 0;
}

// "…" keeps the focus for its own game only.
int Launcher::showcaseAction() const {
    return showcaseActive() && selected_ < cards_.size() && isGame(cards_[selected_].game) && showcase_more_ == gameKey(cards_[selected_].game) ? 1 : 0;
}

void Launcher::showcaseVertical(int amount) {
    if (cards_.empty()) return;
    if (amount < 0 && selected_ == 0) { openQuick(); return; }
    navigate(amount, false);
}

// The next category, where LB and RB belong to the main tabs.
void Launcher::showcaseCategory(int amount) {
    if (pending_launch_ || friends_open_ || quick_open_ || categories_.empty()) return;
    const int next = std::clamp(static_cast<int>(category_) + amount, 0, static_cast<int>(categories_.size()) - 1);
    if (next == static_cast<int>(category_)) { navigationBoundary(); return; }
    dismissMenu();
    audio_.navigate();
    showCategory(static_cast<size_t>(next));
}

void Launcher::showcaseHorizontal(int amount) {
    if (cards_.empty() || !isGame(cards_[selected_].game)) { navigationBoundary(); return; }
    const int now = showcaseAction(), next = std::clamp(now + amount, 0, 1);
    if (next == now) { navigationBoundary(); return; }
    showcase_more_ = next ? gameKey(cards_[selected_].game) : std::string{};
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// A or Enter on "…": the game's menu beside it.
bool Launcher::showcaseAccept() {
    if (showcaseAction() != 1 || menu_open_) return false;
    openContextMenu();
    library_menu_from_action_ = menu_open_;
    return true;
}

bool Launcher::showcaseClick(float x, float y, bool double_click) {
    if (!showcaseActive() || menu_open_ || friends_open_ || category_menu_open_ || quick_open_ || pending_launch_ || cards_.empty()) return false;
    if (const int action = renderer_.showcaseActionAt(x, y); action >= 0) {
        if (double_click) return true;
        if (action == 1) { showcase_more_ = gameKey(cards_[selected_].game); showcaseAccept(); }
        else { showcase_more_.clear(); launch(); }
        return true;
    }
    if (bigBoxOver(x, y)) { if (!double_click) bigBoxPress(x, y); return true; }
    return false;
}

void Launcher::showcaseContext(ViewContext& context) const {
    if (!showcaseActive() || cards_.empty() || selected_ >= cards_.size()) return;
    context.showcase = true;
    context.showcase_ground = settings_.showcase_ground;
    context.showcase_thin = settings_.showcase_letters == AppSettings::ShowcaseLetters::thin;
    context.showcase_glide = showcase_glide_.valid ? showcase_glide_.value.value : static_cast<float>(selected_);
    context.showcase_focus = showcaseAction();
    const auto& game = cards_[selected_].game;
    context.showcase_action = isGame(game) ? actionLabel(game) : tr(L"Otwórz");
    auto& facts = context.showcase_facts;
    const auto add = [&](const std::wstring& value) { if (!value.empty()) facts += (facts.empty() ? L"" : L"  ·  ") + value; };
    if (isGame(game)) {
        const auto* info = preview_.find(game);
        if (!info) info = localDetails(game);
        const auto platform = activePlatformName(game);
        add(platform.empty() ? L"PC" : platform);
        if (info) add(gameReleaseYear(info->release_date));
        if (const auto minutes = gamePlaytime(game, info ? info->playtime_minutes : std::nullopt); minutes && *minutes) add(formatPlaytime(*minutes));
        if (game.installation.active()) add(installationText(game.installation));
        else add(playNextReason(game));
    }
    if (context.showcase_thin) {
        context.showcase_action = unicode_text::lower(context.showcase_action);
        facts = unicode_text::lower(facts);
        for (auto& tab : context.home_tabs) tab.title = unicode_text::lower(tab.title);
    }
}
