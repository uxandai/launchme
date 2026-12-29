#pragma once
// Launcher's screenshot gallery & capture state (src/app/screenshots.cpp).
#include "../ui/screenshots_view.hpp"
#include "../platform/clip_recorder.hpp"
#include "../platform/screen_capture.hpp"
#include "../platform/steam_screenshot_add.hpp"
#include "../platform/video_player.hpp"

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
    // The clip in the viewer (Launcher::tickScreenshotClip).
    VideoPlayer player;
    std::string playing_id;          // Which one is in the player, or could not be opened.
    std::vector<uint8_t> clip_frame;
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
    std::function<steam_screenshot::Result(const steam_screenshot::Request&)> steam_fn;
    std::unordered_set<std::string> steam_added; // Entry ids given to Steam since the start.
    std::string steam_adding;                    // The one on its way.
    std::function<std::filesystem::path()> minecraft_fn = screenshots::minecraftFolder;
};

// The recorder of the game in play (src/app/clips.cpp).
struct ClipsState {
    std::shared_ptr<clip_recorder::Recorder> recorder;
    clip_recorder::Target target;
    std::string key;                 // The game it records.
    clip_recorder::State state = clip_recorder::State::starting; // Last seen.
#ifdef __APPLE__
    clip_recorder::Support support = clip_recorder::Support::not_offered;
    bool asked = true;
#else
    clip_recorder::Support support = clip_recorder::Support::unknown;
    bool asked = false;              // For `support`.
#endif
    bool saving = false;
    bool told = false;               // That this game cannot be recorded.
    uint64_t next = 0, seen = 0;     // The next look; when the game was last found.
    uint64_t held = 0;               // Since when the screenshot's shortcut is held.
    uint32_t held_key = 0;           // Its key; 0 for the pad's.
    // Injectable for tests.
    std::function<clip_recorder::Support()> support_fn = clip_recorder::support;
    std::function<std::shared_ptr<clip_recorder::Recorder>(const clip_recorder::Target&)> start_fn = clip_recorder::start;
};
