// Notification Center (Centrum powiadomień) & Do Not Disturb mode during gameplay.
#include "launcher.hpp"
#include "../platform/unix_time.hpp"

#include <algorithm>
#include <cstdio>
#include <ctime>

namespace {

constexpr size_t max_notification_history = 100;

std::wstring formatTimeStamp(uint64_t unix_sec) {
    if (!unix_sec) return {};
    const auto t = static_cast<std::time_t>(unix_sec);
    std::tm tm_local{};
#ifdef _WIN32
    if (localtime_s(&tm_local, &t) != 0) return {};
#else
    if (!localtime_r(&t, &tm_local)) return {};
#endif
    const auto now_t = static_cast<std::time_t>(unix_time::now());
    std::tm tm_now{};
#ifdef _WIN32
    localtime_s(&tm_now, &now_t);
#else
    localtime_r(&now_t, &tm_now);
#endif
    wchar_t buf[32]{};
    if (tm_local.tm_year == tm_now.tm_year && tm_local.tm_yday == tm_now.tm_yday)
        swprintf(buf, std::size(buf), L"%02d:%02d", tm_local.tm_hour, tm_local.tm_min);
    else
        swprintf(buf, std::size(buf), L"%02d.%02d %02d:%02d", tm_local.tm_mday, tm_local.tm_mon + 1, tm_local.tm_hour, tm_local.tm_min);
    return buf;
}

} // namespace

void Launcher::recordNotification(NotificationKind kind, const std::wstring& title, const std::wstring& subtitle, bool muted_by_dnd, NoticeTarget target) {
    if (kind == NotificationKind::volume || title.empty()) return;
    const uint64_t now = unix_time::now();
    // Avoid spamming duplicate consecutive entries within 10 seconds.
    if (!notification_center_.items.empty()) {
        const auto& top = notification_center_.items.front();
        if (!top.achievement && top.target == target && top.kind == kind && top.title == title && top.subtitle == subtitle &&
            now >= top.timestamp && now - top.timestamp <= 10)
            return;
    }
    notifications_ui::Entry entry;
    entry.kind = kind;
    entry.target = std::move(target);
    entry.muted_by_dnd = muted_by_dnd;
    entry.unread = !notification_center_.open;
    entry.timestamp = now;
    entry.title = title;
    entry.subtitle = subtitle;
    entry.time_text = formatTimeStamp(now);
    notification_center_.items.push_front(std::move(entry));
    while (notification_center_.items.size() > max_notification_history)
        notification_center_.items.pop_back();
}

void Launcher::recordAchievementNotification(const std::wstring& title, const std::wstring& subtitle, bool rare, bool muted_by_dnd) {
    if (title.empty()) return;
    const uint64_t now = unix_time::now();
    notifications_ui::Entry entry;
    entry.kind = NotificationKind::launch;
    entry.achievement = true;
    entry.rare = rare;
    entry.muted_by_dnd = muted_by_dnd;
    entry.unread = !notification_center_.open;
    entry.timestamp = now;
    entry.title = title;
    entry.subtitle = subtitle;
    entry.time_text = formatTimeStamp(now);
    notification_center_.items.push_front(std::move(entry));
    while (notification_center_.items.size() > max_notification_history)
        notification_center_.items.pop_back();
}

void Launcher::openNotificationCenter() {
    if (notification_center_.open) return;
    dismissMenu();
    if (friends_open_) closeFriends();
    notification_center_.open = true;
    notification_center_.dnd = settings_.notifications_dnd;
    notification_center_.scroll = 0;
    notification_center_.selected = 0;
    notification_center_.header_focus = notification_center_.items.empty() ? 0 : -1;
    notification_center_.hover_row = -1;
    notification_center_.hover_button = -1;
    for (auto& item : notification_center_.items) {
        item.unread = false;
        item.time_text = formatTimeStamp(item.timestamp);
    }
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::closeNotificationCenter() {
    if (!notification_center_.open) return;
    notification_center_.open = false;
    notification_center_.hover_row = -1;
    notification_center_.hover_button = -1;
    audio_.back();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::toggleNotificationCenter() {
    if (notification_center_.open) closeNotificationCenter();
    else openNotificationCenter();
}

void Launcher::toggleNotificationsDnd() {
    settings_.notifications_dnd = !settings_.notifications_dnd;
    notification_center_.dnd = settings_.notifications_dnd;
    settingsChanged();
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::clearNotificationHistory() {
    notification_center_.items.clear();
    notification_center_.selected = 0;
    notification_center_.scroll = 0;
    notification_center_.header_focus = 0;
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::notificationsEnsureVisible() {
    const auto layout = notificationsLayout();
    if (notification_center_.items.empty()) { notification_center_.scroll = 0; return; }
    const auto r = layout.rowRect(notification_center_.selected, 0);
    const float top = r.top - layout.list.top;
    const float bottom = r.bottom - layout.list.top;
    const float list_h = layout.list.bottom - layout.list.top;
    if (top < notification_center_.scroll) notification_center_.scroll = top;
    else if (bottom > notification_center_.scroll + list_h)
        notification_center_.scroll = bottom - list_h;
    notification_center_.scroll = std::clamp(notification_center_.scroll, 0.0f, layout.max_scroll);
}

void Launcher::notificationsActivateRow() {
    const auto index = static_cast<size_t>(notification_center_.selected);
    if (index >= notification_center_.items.size()) return;
    const auto target = notification_center_.items[index].target;
    using Action = NoticeTarget::Action;
    if (target.action == Action::automatic || target.action == Action::history || target.action == Action::temporary) return;
    if (target.account != account_) { navigationBoundary(); return; }
    // Resolve against the current public library, even if a refresh replaced all its objects.
    if (target.action == Action::details || target.action == Action::launch_options) {
        const auto it = std::find_if(public_library_.begin(), public_library_.end(),
            [&](const Game& g) { return !target.key.empty() && gameKey(g) == target.key; });
        if (it == public_library_.end()) { navigationBoundary(); return; }
        const Game game = *it;
        closeNotificationCenter();
        if (target.action == Action::launch_options) {
#ifndef _WIN32
            if (compatGame(game) || steamGameConfigurable(game)) { openGameCompatSettings(game); return; }
#endif
            if (launchEditable(game)) { openLaunchEditor(game, custom_game_ui::Tab::launch); return; }
        }
        openDetails(game);
        return;
    }
    closeNotificationCenter();
    if (target.action == Action::screenshots) openScreenshots(target.key);
    else if (target.action == Action::saves) { const auto* game = saveGame(target.key); openSaveCenter(game); if (game) saveCheck(*game); }
    else if (target.action == Action::downloads) openDownloads();
    else {
        const auto category = target.action == Action::emulation ? settings_ui::Category::emulation :
                              target.action == Action::updates ? settings_ui::Category::system : settings_ui::Category::plugins;
        if (!settingsOpen()) openSettings();
        settings_state_.selectCategory(static_cast<int>(category));
        buildSettingsRows();
    }
}

void Launcher::notificationsActivateHeader(int button) {
    if (button == 0) toggleNotificationsDnd();
    else if (button == 1) clearNotificationHistory();
    else if (button == 2) closeNotificationCenter();
}

void Launcher::notificationsKey(WPARAM key, bool repeated) {
    if (!notification_center_.open) return;
    if (key == VK_ESCAPE || key == VK_BACK) { if (!repeated) closeNotificationCenter(); return; }
    const int count = static_cast<int>(notification_center_.items.size());
    if (key == VK_UP) {
        if (notification_center_.header_focus >= 0) return;
        if (notification_center_.selected > 0) {
            --notification_center_.selected;
            notificationsEnsureVisible();
        } else {
            notification_center_.header_focus = 0;
        }
        audio_.navigate();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (key == VK_DOWN) {
        if (notification_center_.header_focus >= 0) {
            if (count > 0) {
                notification_center_.header_focus = -1;
                notification_center_.selected = 0;
                notificationsEnsureVisible();
                audio_.navigate();
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return;
        }
        if (notification_center_.selected + 1 < count) {
            ++notification_center_.selected;
            notificationsEnsureVisible();
            audio_.navigate();
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return;
    }
    if (key == VK_LEFT) {
        if (notification_center_.header_focus > 0) {
            --notification_center_.header_focus;
            audio_.navigate();
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return;
    }
    if (key == VK_RIGHT) {
        if (notification_center_.header_focus >= 0 && notification_center_.header_focus < 2) {
            ++notification_center_.header_focus;
            audio_.navigate();
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return;
    }
    if (key == VK_RETURN || key == VK_SPACE) {
        if (!repeated && notification_center_.header_focus >= 0)
            notificationsActivateHeader(notification_center_.header_focus);
        else if (!repeated) notificationsActivateRow();
        return;
    }
    if (key == VK_DELETE && !repeated && count > 0) {
        clearNotificationHistory();
    }
}

// The drawer as drawn: in the desktop window below its top bar, on its compact canvas.
notifications_ui::Layout Launcher::notificationsLayout() const {
    const auto view = renderer_.viewport();
    const bool desktop = desktop_mode_ && (desktopActive() || desktopSheet());
    const float top = desktop ? desktop_ui::title_h * desktopScale() / view.scale : 0.0f;
    return notifications_ui::Layout::of(view.width, view.height, notification_center_.items.size(), 1.0f, top, desktop);
}

void Launcher::notificationsClick(float x, float y) {
    if (!notification_center_.open) return;
    const auto layout = notificationsLayout();
    if (!layout.panel.contains(x, y)) {
        closeNotificationCenter();
        // The window's own buttons above it still work.
        if (desktop_mode_ && y < layout.panel.top) {
            const float scale = renderer_.viewport().scale / desktopScale();
            const auto hit = desktopHit(x * scale, y * scale);
            if (hit.target == desktop_ui::Target::minimize || hit.target == desktop_ui::Target::maximize || hit.target == desktop_ui::Target::close)
                desktopActivate(hit);
        }
        return;
    }
    const int btn = layout.hitButton(x, y);
    if (btn >= 0) { notificationsActivateHeader(btn); return; }
    const int row = layout.hitRow(x, y, notification_center_.items.size(), notification_center_.scroll);
    if (row >= 0) {
        notification_center_.header_focus = -1;
        notification_center_.selected = row;
        notificationsActivateRow();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

bool Launcher::notificationsHover(float x, float y) {
    if (!notification_center_.open) return false;
    const auto layout = notificationsLayout();
    const int btn = layout.hitButton(x, y);
    const int row = btn < 0 ? layout.hitRow(x, y, notification_center_.items.size(), notification_center_.scroll) : -1;
    if (btn != notification_center_.hover_button || row != notification_center_.hover_row) {
        notification_center_.hover_button = btn;
        notification_center_.hover_row = row;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
    return btn >= 0 || row >= 0;
}

void Launcher::notificationsScroll(float delta) {
    if (!notification_center_.open) return;
    const auto layout = notificationsLayout();
    const float next = std::clamp(notification_center_.scroll + delta, 0.0f, layout.max_scroll);
    if (next != notification_center_.scroll) {
        notification_center_.scroll = next;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}
