#pragma once
// Host-side runtime state for SDK 6 game companion plugins (e.g. Screen Translator):
// - Captures active game window + runs OCR
// - Fulfills hostTranslate proxy requests using Launchme's saved DeepL key (without exposing the secret)
// - Renders returned overlayBoxes over the game window via TranslationOverlayWindow
// - Supports injectable capture/OCR/DeepL transports for deterministic unit & UI tests.
#include "../net/http.hpp"
#include "../platform/screen_capture.hpp"
#include "../platform/screen_ocr.hpp"
#include "../ui/translation_overlay_window.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

struct TranslatorState {
    std::unique_ptr<translator_overlay::Window> window;
    std::vector<translator_overlay::Box> boxes;
    std::wstring status;
    std::wstring last_error;
    std::string active_plugin;
    std::string active_game_key;
    bool busy = false;
    bool live_enabled = false;
    uint64_t generation = 0;
    uint64_t last_live_ms = 0;
    uint64_t pending_translate_at = 0;
    std::string pending_plugin;
    std::string pending_game_key;
    // Injectable hooks for tests (empty in production).
    std::function<screen_capture::Result()> capture_override;
    std::function<screen_ocr::Result(const image_codec::Image&, std::string_view)> ocr_override;
    std::function<HttpResponse(const std::wstring&, const std::wstring&, const std::string&)> deepl_override;
    std::function<std::wstring()> deepl_key_override;
};
