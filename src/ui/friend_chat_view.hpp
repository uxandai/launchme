#pragma once
// A Steam friend's conversation inside the drawer (Widżety → Znajomi Steam → a friend), through
// Aurelia's chat commands (src/app/friend_chat.cpp). The drawer keeps its width; Back returns to the
// friends list with its cursor and scroll. Geometry is drawer-relative (left = the drawer's left).
#include "../store/aurelia.hpp"
#include "friends_layout.hpp"

#include <string>
#include <vector>

namespace friend_chat {
struct State {
    bool open = false;
    uint64_t id = 0;
    std::wstring name, presence; // presence: the friend's game or availability, as the list showed it.
    std::vector<aurelia::ChatMessage> messages;
    std::wstring input, status;
    bool busy = false, sending = false, live = false, failed = false;
    bool back_focus = false; // The pad/keys on Back instead of the field.
    float scroll = 0, content = 0; // Measured while drawing.
    bool follow = true;            // Pinned to the newest message.
    int hover = 0;                 // 0 none, 1 Back, 2 the field, 3 Send, 4 Dołącz.
    bool joinable = false;         // Their game can be joined (Launcher::friendJoinable); kept by composeFriends.
};
constexpr size_t input_limit = 4000;

struct Layout {
    // width: the drawer's, or the rest of the desktop window's Znajomi page beside the list.
    float left = 0, height = 900, width = friends_layout::drawer_width;
    bool page = false; // The desktop window's Znajomi page: no Back (the list stays beside it), the field on the bottom edge.
    bool joinable = false; // Dołącz stands at the right of the name.
    // hints: the input hints' corner below the field (Enter / Esc) stays clear.
    static constexpr float margin = 24, field_height = 52, hints = 64;
    friends_layout::Rect back() const { return friends_layout::listBack(left, page); }
    friends_layout::Rect join() const { const auto b = back(); const float mid = (b.top + b.bottom) * 0.5f; return {left + width - margin - 100, mid - 17, left + width - margin, mid + 17}; }
    float below() const { return page ? 0.0f : hints; }
    friends_layout::Rect field() const { return {left + margin, height - below() - margin - field_height, left + width - margin - field_height - 10, height - below() - margin}; }
    friends_layout::Rect send() const { const auto f = field(); return {f.right + 10, f.top, f.right + 10 + field_height, f.bottom}; }
    friends_layout::Rect log() const { return {left + margin, 112, left + width - margin, field().top - 14}; }
    // 1 Back, 2 the field, 3 Send, 4 Dołącz, 0 nothing.
    int hit(float x, float y) const {
        if (!page && back().contains(x, y)) return 1;
        if (field().contains(x, y)) return 2;
        if (send().contains(x, y)) return 3;
        if (joinable && join().contains(x, y)) return 4;
        return 0;
    }
};
}
