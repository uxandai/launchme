#pragma once
// Launcher's screenshot gallery & capture state (src/app/screenshots.cpp).
#include "../ui/screenshots_view.hpp"
#include "../platform/screen_capture.hpp"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_set>

struct ScreenshotsState {
    screenshots_ui::State ui;
    uint64_t scan_generation = 0;
    uint64_t revision = 0;      // One more with every change of ui.all.
    uint64_t thumb_generation = 0;
    uint64_t group_cover_generation = 0;
    uint64_t full_generation = 0;
    bool scan_busy = false;
    bool scanned_once = false;
    std::string full_loaded_id;
    std::unordered_set<std::string> thumbs_requested; // Entry ids: loaded, on their way, or not readable.
    int thumbs_reading = 0; // Files being read now, of any generation.
    // Hotkey & gamepad chord runtime tracking.
    bool hotkey_active = false;
    uint64_t next_hotkey_retry = 0;
    uint64_t last_capture_at = 0;
    bool pad_chord_latched = false;
    // Interactive custom shortcut recording inside Settings.
    enum class RecordMode { none, keyboard, pad };
    RecordMode record_mode = RecordMode::none;
    uint64_t pad_record_started = 0;
    bool pad_record_ready = false; // Everything let go since it began: the A that began it is not the shortcut.
    uint16_t pad_record_buttons = 0;
    bool pad_record_lt = false;
    // Injectable backends for unit/UI tests (empty = real OS backends).
    std::function<screen_capture::Result(const screen_capture::Request&)> capture_fn;
    std::function<bool(const screenshots::Entry&, const std::filesystem::path&)> remove_fn;
    std::function<std::filesystem::path()> minecraft_fn = screenshots::minecraftFolder;
};
