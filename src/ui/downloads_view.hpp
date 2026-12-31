#pragma once
#include "settings_view.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cwchar>
#include <iterator>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// Pobierania (the quick bar's tab after the plugins' pages, and the desktop sidebar's Downloads
// page): every game downloading, updating, waiting or paused in Steam, GOG, Epic, Amazon, Xbox,
// Battle.net and plugins, together with live transfer-rate telemetry (chart, peak, average) and
// target-drive storage breakdown (src/app/downloads.cpp, src/ui/downloads_renderer.cpp,
// src/ui/desktop_pages_renderer.cpp).
namespace downloads_ui {
// What a row's button does (Launcher::downloadAct).
enum class Act { open, stop, unqueue, first, play, details, updates, mark, apply, all, steam_open, steam_restart, leave_updates };
struct Button { Act act = Act::open; std::wstring label; bool primary = false, danger = false; };
struct Row {
    bool update_card = false, update_choice = false, checked = false;
    int pending = 0;
    bool updateItem() const { return update_card || update_choice; }
    std::wstring store;   // "Steam", "GOG"…
    std::wstring status;  // "Pobieranie", "W kolejce", "Aktualizacja · Pobieranie"…
    std::wstring amount;  // "1,2 / 3,4 GB"; empty when the store gives no sizes.
    std::optional<float> fraction; // 0..1; none: no reliable share yet.
    bool moving = false;  // Transferring now (not queued or paused).
    std::wstring destination;
    std::string plugin, command;
    uint64_t done_bytes = 0, total_bytes = 0;
    double speed_bps = 0; // Live rate in bytes/sec (0 when unknown or paused).
    // The client already claimed the whole size on the drive (Steam allocates a started download's files
    // up front, even at 1%): the drive's free space excludes it, so the queued share must not count it again.
    bool preallocated = false;
    std::optional<uint64_t> eta_seconds;
    int step = -1;              // Of install_card::steps; -1: the source does not say.
    uint32_t tone = 0x3A5BA0;   // The light behind its disc.
    bool done = false;          // Installed in this session: Graj.
    std::vector<Button> buttons;
    bool finishing = false;     // Download just finished: brief 100% hold, then smooth fade/collapse.
    float exit_progress = 0.0f; // < 0: holding at 100%; 0..1: fading and collapsing out.
    float exitAlpha() const {
        if (!finishing || exit_progress <= 0.0f) return 1.0f;
        const float t = std::clamp(exit_progress, 0.0f, 1.0f);
        return 1.0f - t * t * (3.0f - 2.0f * t);
    }
};

struct Telemetry {
    static constexpr size_t sample_count = 36;
    std::vector<float> samples; // Transfer rate history in MB/s, oldest -> newest (max sample_count).
    double current_bps = 0;     // Current aggregate speed (bytes/sec).
    double peak_bps = 0;        // Session peak (bytes/sec).
    double avg_bps = 0;         // Session average over active samples (bytes/sec).
    uint64_t updated_ms = 0;    // Steady timestamp of the last recorded bucket.

    // Clean rounded Y-axis ceiling in MB/s for the transfer chart gridlines.
    float scaleCeilingMbps() const {
        double hi = std::max(peak_bps, current_bps) / (1024.0 * 1024.0);
        for (const float s : samples) hi = std::max(hi, static_cast<double>(s));
        if (hi <= 0.01) return 10.0f;
        const double padded = hi * 1.12;
        constexpr double steps[] = {1, 2, 5, 10, 20, 30, 50, 60, 80, 100, 120, 150, 200, 250, 300, 400, 500, 600, 800, 1000};
        for (const double step : steps) if (padded <= step) return static_cast<float>(step);
        return static_cast<float>(std::ceil(padded / 200.0) * 200.0);
    }
};

struct StorageSummary {
    std::wstring root;   // "C:\\" or "/"
    std::wstring label;  // Volume label if available.
    uint64_t capacity = 0;
    uint64_t free = 0;
    uint64_t queued = 0; // Remaining bytes across active/queued downloads targeting this drive.
    bool valid() const { return capacity > 0; }
    float usedShare() const {
        if (!capacity) return 0.0f;
        const uint64_t clamped_free = std::min(free, capacity);
        return std::clamp(static_cast<float>(static_cast<double>(capacity - clamped_free) / static_cast<double>(capacity)), 0.0f, 1.0f);
    }
    float queuedShare() const {
        if (!capacity || !queued) return 0.0f;
        const float used = usedShare();
        const uint64_t fit = std::min(queued, free);
        return std::clamp(static_cast<float>(static_cast<double>(fit) / static_cast<double>(capacity)), 0.0f, std::max(0.0f, 1.0f - used));
    }
    int freePercentAfter() const {
        if (!capacity) return 0;
        const uint64_t after = free > queued ? free - queued : 0;
        return std::clamp(static_cast<int>(std::lround(100.0 * static_cast<double>(after) / static_cast<double>(capacity))), 0, 100);
    }
};

struct TransferSampleInput {
    std::string key;
    uint64_t done_bytes = 0;
    uint64_t total_bytes = 0;
    double explicit_speed_bps = 0; // Non-zero when the backend reports live speed directly.
    bool moving = false;
};

// Pure time-series speed tracker: derives per-transfer rates from byte deltas when a backend
// reports only counters (Steam, GOG, Xbox, Battle.net), smooths across 1-2 s poll intervals so
// the chart builds steadily instead of flickering to zero, and buckets samples into the ring.
class TelemetryTracker {
public:
    static constexpr uint64_t sample_interval_ms = 1000;
    static constexpr uint64_t hold_window_ms = 2600;
    static constexpr uint64_t stall_window_ms = 5500;
    static constexpr uint64_t session_reset_idle_ms = 30000;

    bool update(uint64_t now_ms, const std::vector<TransferSampleInput>& items) {
        bool changed = false;
        std::unordered_map<std::string, Entry> next;
        bool any_moving = false;
        double aggregate_bps = 0.0;

        for (const auto& item : items) {
            if (item.moving) any_moving = true;
            auto it = entries_.find(item.key);
            Entry entry = it != entries_.end() ? it->second : Entry{};
            if (!item.moving) {
                entry.last_done = item.done_bytes;
                entry.last_change_ms = now_ms;
                entry.rate_bps = 0.0;
                entry.initialized = true;
            } else if (item.explicit_speed_bps > 0.0) {
                entry.rate_bps = item.explicit_speed_bps;
                entry.last_done = item.done_bytes;
                entry.last_change_ms = now_ms;
                entry.initialized = true;
            } else if (!entry.initialized || item.done_bytes < entry.last_done) {
                entry.last_done = item.done_bytes;
                entry.last_change_ms = now_ms;
                entry.rate_bps = 0.0;
                entry.initialized = true;
            } else if (item.done_bytes > entry.last_done) {
                const uint64_t elapsed_ms = now_ms > entry.last_change_ms ? std::max<uint64_t>(100, now_ms - entry.last_change_ms) : 1000;
                const double instant = static_cast<double>(item.done_bytes - entry.last_done) * 1000.0 / static_cast<double>(elapsed_ms);
                entry.rate_bps = entry.rate_bps > 0.0 ? entry.rate_bps * 0.35 + instant * 0.65 : instant;
                entry.last_done = item.done_bytes;
                entry.last_change_ms = now_ms;
            } else if (now_ms > entry.last_change_ms) {
                const uint64_t quiet_ms = now_ms - entry.last_change_ms;
                if (quiet_ms > stall_window_ms) entry.rate_bps = 0.0;
                else if (quiet_ms > hold_window_ms) {
                    const double fade = 1.0 - static_cast<double>(quiet_ms - hold_window_ms) / static_cast<double>(stall_window_ms - hold_window_ms);
                    entry.rate_bps *= std::clamp(fade, 0.0, 1.0);
                }
            }
            if (item.moving) aggregate_bps += entry.rate_bps;
            next.emplace(item.key, entry);
        }
        entries_ = std::move(next);

        if (any_moving) {
            if (idle_since_ms_ && now_ms >= idle_since_ms_ && now_ms - idle_since_ms_ >= session_reset_idle_ms) {
                resetSession();
                changed = true;
            }
            idle_since_ms_ = 0;
        } else {
            if (!idle_since_ms_) idle_since_ms_ = now_ms ? now_ms : 1;
            aggregate_bps = 0.0;
        }

        if (std::abs(state_.current_bps - aggregate_bps) > 1024.0 || (aggregate_bps == 0.0 && state_.current_bps > 0.0)) {
            state_.current_bps = aggregate_bps;
            changed = true;
        } else {
            state_.current_bps = aggregate_bps;
        }

        if (any_moving && (!last_bucket_ms_ || now_ms >= last_bucket_ms_ + sample_interval_ms)) {
            const float mbps = static_cast<float>(aggregate_bps / (1024.0 * 1024.0));
            // Do not flood the chart with leading zeros before the first byte delta arrives.
            if (!state_.samples.empty() || mbps > 0.001f) {
                if (state_.samples.size() >= Telemetry::sample_count) state_.samples.erase(state_.samples.begin());
                state_.samples.push_back(mbps);
                if (aggregate_bps > state_.peak_bps) state_.peak_bps = aggregate_bps;
                if (aggregate_bps > 0.0) {
                    active_sum_bps_ += aggregate_bps;
                    ++active_count_;
                    state_.avg_bps = active_sum_bps_ / static_cast<double>(active_count_);
                }
                state_.updated_ms = now_ms;
                last_bucket_ms_ = now_ms;
                changed = true;
            }
        }
        return changed;
    }

    double speedFor(const std::string& key) const {
        const auto it = entries_.find(key);
        return it != entries_.end() ? it->second.rate_bps : 0.0;
    }

    const Telemetry& state() const { return state_; }
    void setForTest(Telemetry snapshot) { state_ = std::move(snapshot); }
    void resetSession() {
        state_ = {};
        active_sum_bps_ = 0.0;
        active_count_ = 0;
        last_bucket_ms_ = 0;
    }

private:
    struct Entry {
        uint64_t last_done = 0;
        uint64_t last_change_ms = 0;
        double rate_bps = 0.0;
        bool initialized = false;
    };
    std::unordered_map<std::string, Entry> entries_;
    Telemetry state_;
    double active_sum_bps_ = 0.0;
    uint64_t active_count_ = 0;
    uint64_t last_bucket_ms_ = 0;
    uint64_t idle_since_ms_ = 0;
};

inline std::wstring applyDecimalSeparator(std::wstring text, bool comma) {
    if (comma) std::replace(text.begin(), text.end(), L'.', L',');
    return text;
}

inline std::wstring formatSpeedValue(double bps, bool comma) {
    wchar_t buf[32]{};
    if (bps <= 0.0) {
        std::swprintf(buf, std::size(buf), L"0.0");
    } else if (bps < 1024.0 * 1024.0) {
        std::swprintf(buf, std::size(buf), L"%.0f", bps / 1024.0);
    } else if (bps < 100.0 * 1024.0 * 1024.0) {
        std::swprintf(buf, std::size(buf), L"%.1f", bps / (1024.0 * 1024.0));
    } else {
        std::swprintf(buf, std::size(buf), L"%.0f", bps / (1024.0 * 1024.0));
    }
    return applyDecimalSeparator(buf, comma);
}

inline std::wstring formatSpeedUnit(double bps) {
    if (bps > 0.0 && bps < 1024.0 * 1024.0) return L"KB/s";
    return L"MB/s";
}

inline std::wstring formatSpeed(double bps, bool comma) {
    return formatSpeedValue(bps, comma) + L" " + formatSpeedUnit(bps);
}

inline std::wstring formatStorageSize(uint64_t bytes, bool comma) {
    constexpr double kb = 1024.0;
    constexpr double mb = kb * 1024.0;
    constexpr double gb = mb * 1024.0;
    constexpr double tb = gb * 1024.0;
    wchar_t buf[48]{};
    if (bytes >= static_cast<uint64_t>(tb)) std::swprintf(buf, std::size(buf), L"%.2f TB", static_cast<double>(bytes) / tb);
    else if (bytes >= static_cast<uint64_t>(gb)) std::swprintf(buf, std::size(buf), L"%.1f GB", static_cast<double>(bytes) / gb);
    else if (bytes >= static_cast<uint64_t>(mb)) std::swprintf(buf, std::size(buf), L"%.0f MB", static_cast<double>(bytes) / mb);
    else std::swprintf(buf, std::size(buf), L"%.0f KB", static_cast<double>(bytes) / kb);
    return applyDecimalSeparator(buf, comma);
}

inline std::wstring formatEta(uint64_t seconds) {
    if (seconds < 60) return std::to_wstring(seconds) + L" s";
    const uint64_t minutes = seconds / 60;
    if (minutes < 60) {
        const uint64_t rem = seconds % 60;
        return std::to_wstring(minutes) + L" min" + (rem ? L" " + std::to_wstring(rem) + L" s" : L"");
    }
    const uint64_t hours = minutes / 60;
    const uint64_t rem_min = minutes % 60;
    return std::to_wstring(hours) + L" h" + (rem_min ? L" " + std::to_wstring(rem_min) + L" min" : L"");
}

// "pozostało 15 min 20 s", "15 min 20 s left".
inline std::wstring formatLeft(uint64_t seconds) {
    std::wstring text = tr(L"pozostało %1");
    if (const auto at = text.find(L"%1"); at != std::wstring::npos) text.replace(at, 2, formatEta(seconds));
    return text;
}

struct State {
    bool updates = false, steam_prompt = false;
    std::unordered_set<std::string> picked;
    size_t steam_count = 0;
    std::vector<Row> rows;
    // The bar each row draws: its fraction eased (the stores report in steps), same order as rows;
    // a negative value or a missing entry: the row's own fraction.
    std::vector<float> bars;
    float bar(size_t index, const Row& row) const {
        if (index < bars.size() && bars[index] >= 0) return bars[index];
        return row.fraction.value_or(0.0f);
    }
    Telemetry telemetry;
    StorageSummary storage;
    std::vector<StorageSummary> storage_drives; // Active transfer drive(s) + library and local fixed drives.
    int storage_index = 0; // Active index inside storage_drives.
    bool storage_focus = false; // Tryb TV: top-right drive switcher has focus.
    bool back = false;    // Back (top left) has the focus instead of a row.
    bool store = false;   // Nothing under way: "Otwórz sklepy" is offered (and has the focus unless Back does).
    int button = 0;       // The focused row's focused button.
    int hover_button = -1; // The hovered row's button under the pointer.
    float scroll = 0;
    std::string confirm; // The game whose Przerwij asks "Na pewno przerwać?".
    std::vector<std::string> stopped; // Taken out by the player: gone without "Zakończono".
    const StorageSummary& activeStorage() const {
        if (!storage_drives.empty())
            return storage_drives[static_cast<size_t>(std::clamp(storage_index, 0, static_cast<int>(storage_drives.size()) - 1))];
        return storage;
    }
    bool multipleDrives() const { return storage_drives.size() > 1; }
};

// Where a row's buttons stand: from the left under the tall row's text, else at the right end.
struct ButtonLine {
    float height, gap, padding, character, least;
    static constexpr ButtonLine of(bool tv, bool hero) { return tv ? ButtonLine{hero ? 52.0f : 44.0f, 10, 50, 10.0f, 104} : ButtonLine{hero ? 34.0f : 30.0f, 8, 40, 7.2f, 80}; }
    float widthOf(const Button& button) const { return std::clamp(padding + static_cast<float>(button.label.size()) * character, least, 340.0f); }
    float total(const Row& row) const { float w = 0; for (const auto& button : row.buttons) w += (w > 0 ? gap : 0) + widthOf(button); return w; }
};
// The tall row at the top: what installs now (or was just installed), its disc at the left.
struct Hero {
    settings_ui::Rect box;
    bool tv = true;
    float padding() const { return tv ? 28.0f : 20.0f; }
    float radius() const { return (box.bottom - box.top) * 0.5f - padding(); } // The disc's ring.
    float centre() const { return box.left + padding() + 14 + radius(); }
    float textLeft() const { return centre() + radius() + (tv ? 48.0f : 32.0f); }
    bool chart(bool samples) const { return samples && box.right - box.left > (tv ? 1080.0f : 800.0f); }
    settings_ui::Rect chartBox() const {
        const float w = tv ? 340.0f : 230.0f, r = box.right - padding() - 6;
        return {r - w, box.top + padding() + 4, r, box.bottom - padding() - 6};
    }
    float textRight(bool samples) const { return chart(samples) ? chartBox().left - (tv ? 48.0f : 32.0f) : box.right - padding() - 6; }
    float buttonsTop() const { return box.bottom - padding() - ButtonLine::of(tv, true).height; }
};
inline settings_ui::Rect buttonRect(const Row& row, int index, settings_ui::Rect box, bool hero, bool tv) {
    const auto line = ButtonLine::of(tv, hero);
    const Hero tall{box, tv};
    float x = hero ? tall.textLeft() : box.right - (tv ? 20.0f : 14.0f) - line.total(row);
    const float y = hero ? tall.buttonsTop() : (box.top + box.bottom - line.height) * 0.5f;
    for (int i = 0; i < index && i < static_cast<int>(row.buttons.size()); ++i) x += line.widthOf(row.buttons[static_cast<size_t>(i)]) + line.gap;
    return {x, y, x + (index < static_cast<int>(row.buttons.size()) ? line.widthOf(row.buttons[static_cast<size_t>(index)]) : 0), y + line.height};
}

struct Layout {
    float width, height;
    static constexpr float hero_top = 116, hero_bottom = 464, section_top = 484;
    static constexpr float top = 514, row_height = 94, step = 104, left = 64;
    settings_ui::Rect back() const { return {64, 42, 108, 86}; }
    float right() const { return width - 64; }
    float bottom() const { return height - 72; } // Clear of the button hints.
    settings_ui::Rect storage(bool multiple = true) const {
        const float w = std::min(multiple ? 420.0f : 310.0f, std::max(240.0f, width * 0.34f));
        return {right() - w, 40.0f, right(), 88.0f};
    }
    settings_ui::Rect storagePrev() const { const auto s = storage(true); return {s.left, s.top, s.left + 38.0f, s.bottom}; }
    settings_ui::Rect storageNext() const { const auto s = storage(true); return {s.right - 38.0f, s.top, s.right, s.bottom}; }
    settings_ui::Rect hero() const { return {left, hero_top, right(), hero_bottom}; }
    // Nothing under way: empty state centred vertically in the content area.
    float emptyCenterY(bool has_store = true) const {
        const float mid = (hero_top + bottom()) * 0.5f;
        return std::max(hero_top + 64.0f, mid - (has_store ? 72.0f : 38.0f));
    }
    settings_ui::Rect store() const { const float cx = (left + right()) * 0.5f, y = emptyCenterY(true) + 136.0f; return {cx - 130, y, cx + 130, y + 52}; }
    // Row 0 is the tall one and stays; the others scroll under it.
    settings_ui::Rect row(int index, float scroll) const {
        if (!index) return hero();
        const float y = top + static_cast<float>(index - 1) * step - scroll;
        return {left, y, right(), y + row_height};
    }
    float maxScroll(int count) const { return count < 2 ? 0 : std::max(0.0f, static_cast<float>(count - 1) * step - (step - row_height) - (bottom() - top)); }
    // The scroll that keeps row `index` in view.
    float reveal(int index, int count, float scroll) const {
        if (!index) return 0;
        const auto r = row(index, scroll);
        if (r.top < top) scroll -= top - r.top;
        else if (r.bottom > bottom()) scroll += r.bottom - bottom();
        return std::clamp(scroll, 0.0f, maxScroll(count));
    }
    int hit(float x, float y, int count, float scroll) const {
        if (count && hero().contains(x, y)) return 0;
        if (y < top || y >= bottom()) return -1;
        for (int i = 1; i < count; ++i) if (row(i, scroll).contains(x, y)) return i;
        return -1;
    }
    int hitButton(const Row& line, int index, float x, float y, float scroll) const {
        const auto r = row(index, scroll);
        for (int i = 0; i < static_cast<int>(line.buttons.size()); ++i) if (buttonRect(line, i, r, index == 0, true).contains(x, y)) return i;
        return -1;
    }
};
}
