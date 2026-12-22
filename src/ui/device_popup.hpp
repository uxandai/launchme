#pragma once
// Kontrolery and Dźwięk on the bar as a compact menu (AppSettings::DeviceMenu::compact): a small panel over the
// bar's button, the home or the game staying on screen, as the game's menu on a held tile. Dźwięk: the output's
// volume, mute and the outputs to pick; Kontrolery: the pads with their pictures (Połącz / Rozłącz for Bluetooth
// ones) and Sparuj kontroler. Its last row opens the full-screen panel. Rows run top to bottom; Down past the last
// one (the row nearest the bar) goes back to the bar. Pure geometry and state: the launcher (device_popup.cpp),
// the renderer (device_popup_renderer.cpp) and the tests share it.
#include "quick_menu.hpp"
#include "../i18n/i18n.hpp"
#include "../friends/steam_friends.hpp"
#include "../model/devices.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace device_popup {
enum class Kind { volume, mute, output, pad, pair, person, more };
struct Row {
    Kind kind = Kind::more;
    std::wstring id, title, subtitle;
    bool checked = false; // output: the default one; mute: muted.
    devices::Picture picture = devices::Picture::none;
    std::wstring target; // pad: its Bluetooth address, for Połącz / Rozłącz (none: nothing to do).
    bool connected = false;
    // person: Znajomi's popup (src/app/friends_popup.cpp); connected: their game can be joined.
    uint64_t person = 0;
    FriendNetwork network = FriendNetwork::steam;
    bool playing = false;
};
inline constexpr float width = 460, padding = 10, gap = 4;
inline constexpr int max_outputs = 5, max_pads = 4, max_people = 5;
inline float rowHeight(Kind kind) { return kind == Kind::pad ? 84 : kind == Kind::person ? 72 : kind == Kind::volume ? 60 : 52; }

struct State {
    devices::Panel panel = devices::Panel::audio;
    devices::Snapshot data;
    std::vector<Row> rows;
    int selected = 0;
    bool friends = false; // Znajomi instead of a device panel: `panel` and `data` mean nothing then.
    bool overlay = false; // Over a game (the Guide overlay's bar), else the home's bar.
    uint64_t pending = 0; // The last volume or mute sent: the panel keeps its own value until it is acknowledged.
    bool editing = false; // The volume row's slider has the focus (A on it): Left / Right change the volume.
    bool fresh = true; // Not moved yet: the first list of pads takes the focus from Sparuj kontroler to the first pad.
    void rebuildFriends(std::vector<Row> people, bool loading) {
        const auto old_id = selected >= 0 && selected < static_cast<int>(rows.size()) ? rows[static_cast<size_t>(selected)].id : std::wstring{};
        const bool none = people.empty();
        rows = std::move(people);
        rows.push_back({Kind::more, L"more", none ? (loading ? tr(L"Wczytywanie znajomych…") : tr(L"Nikt nie jest dostępny · Wszyscy znajomi")) : tr(L"Wszyscy znajomi")});
        const auto found = std::find_if(rows.begin(), rows.end(), [&](const Row& row) { return row.id == old_id; });
        selected = fresh || found == rows.end() ? 0 : static_cast<int>(found - rows.begin());
        editing = false;
    }
    // `pads`: the pads the launcher already knows, shown until the device service's first list arrives.
    void rebuild(const std::vector<devices::Controller>& pads) {
        const auto old_id = selected >= 0 && selected < static_cast<int>(rows.size()) ? rows[static_cast<size_t>(selected)].id : std::wstring{};
        rows.clear();
        if (panel == devices::Panel::audio) {
            const auto& output = data.audio[0];
            std::wstring name;
            for (const auto& endpoint : data.endpoints) if (!endpoint.input && endpoint.active) name = endpoint.name;
            rows.push_back({Kind::volume, L"volume", tr(L"Głośność"), name});
            rows.push_back({Kind::mute, L"mute", tr(L"Wycisz"), {}, output.muted});
            // The outputs, the one in use first.
            int shown = 0;
            for (bool active : {true, false})
                for (const auto& endpoint : data.endpoints) {
                    if (endpoint.input || endpoint.active != active || shown >= max_outputs) continue;
                    rows.push_back({Kind::output, endpoint.id, endpoint.name, {}, endpoint.active});
                    ++shown;
                }
        } else {
            const auto& list = data.controllers.empty() ? pads : data.controllers;
            int shown = 0;
            for (const auto& pad : list) {
                if (shown++ >= max_pads) break;
                Row row{Kind::pad, pad.bluetooth_id.empty() ? pad.id : L"controller:" + pad.bluetooth_id, pad.name,
                        pad.connection + L" · " + (pad.connected ? devices::batteryLabel(pad) :
                        std::wstring(pad.radio_off ? tr(L"wyłączony") : tr(L"Rozłączono")))};
                row.picture = pad.picture; row.target = pad.bluetooth_id; row.connected = pad.connected;
                rows.push_back(std::move(row));
            }
            rows.push_back({Kind::pair, L"pair", tr(L"Sparuj kontroler")});
        }
        rows.push_back({Kind::more, L"more", panel == devices::Panel::audio ? tr(L"Więcej ustawień dźwięku") : tr(L"Więcej ustawień")});
        const auto found = std::find_if(rows.begin(), rows.end(), [&](const Row& row) { return row.id == old_id; });
        if (fresh && rows.front().kind == Kind::pad) selected = 0;
        else if (!old_id.empty() && found != rows.end()) selected = static_cast<int>(found - rows.begin());
        selected = std::clamp(selected, 0, static_cast<int>(rows.size()) - 1);
        if (rows[static_cast<size_t>(selected)].kind != Kind::volume) editing = false;
    }
};

struct Box {
    float left = 0, top = 0, right = 0, bottom = 0;
    bool contains(float x, float y) const { return x >= left && x < right && y >= top && y < bottom; }
};
// Where the panel stands: over the button at `anchor_x`, its bottom `bottom` (just above the bar).
struct Layout {
    float screen_width = 0, anchor_x = 0, bottom = 0;
    Box panel(const State& state) const {
        float height = padding * 2;
        for (size_t i = 0; i < state.rows.size(); ++i) height += rowHeight(state.rows[i].kind) + (i ? gap : 0);
        const float left = std::clamp(anchor_x - width * 0.5f, 24.0f, std::max(24.0f, screen_width - width - 24));
        return {left, bottom - height, left + width, bottom};
    }
    Box row(const State& state, int index) const {
        const auto p = panel(state);
        float top = p.top + padding;
        for (int i = 0; i < index && i < static_cast<int>(state.rows.size()); ++i) top += rowHeight(state.rows[static_cast<size_t>(i)].kind) + gap;
        const float height = index >= 0 && index < static_cast<int>(state.rows.size()) ? rowHeight(state.rows[static_cast<size_t>(index)].kind) : 0;
        return {p.left + padding, top, p.right - padding, top + height};
    }
    // The volume row's slider track (the speaker before it, the level after it): a click on it sets the volume there.
    Box track(const State& state, int index) const {
        const auto r = row(state, index);
        const float mid = (r.top + r.bottom) * 0.5f;
        return {r.left + 62, mid - 12, r.right - 78, mid + 12};
    }
    // The button at the end of a row: Połącz; Dołącz (a click there joins, elsewhere on the row opens the chat).
    Box chip(const State& state, int index) const {
        const auto r = row(state, index);
        const float mid = (r.top + r.bottom) * 0.5f;
        return {r.right - 112, mid - 18, r.right - 12, mid + 18};
    }
    // The highlight between rows of different heights at a fractional row (the spring's position).
    Box highlight(const State& state, float at) const {
        const int count = static_cast<int>(state.rows.size());
        at = std::clamp(at, 0.0f, static_cast<float>(std::max(0, count - 1)));
        const int a = static_cast<int>(at), b = std::min(a + 1, count - 1);
        const float t = at - a;
        const auto from = row(state, a), to = row(state, b);
        return {from.left, from.top + (to.top - from.top) * t, from.right, from.bottom + (to.bottom - from.bottom) * t};
    }
    int hit(const State& state, float x, float y) const {
        for (int i = 0; i < static_cast<int>(state.rows.size()); ++i) if (row(state, i).contains(x, y)) return i;
        return -1;
    }
};
// The bar's top edge with a little air: where the panel's bottom stands.
inline float bottom(float height, float progress, bool guide, bool glass_bar) {
    return glass_bar ? quick_menu::glass::centerY(height, progress) - quick_menu::glass::bar_h * 0.5f - 16
                     : quick_menu::centerY(height, progress, guide) - 64;
}
}
