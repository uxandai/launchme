#pragma once
// On-device Optical Character Recognition (OCR) over captured BGRA8 frames:
// - Windows: built-in WinRT Windows.Media.Ocr.OcrEngine (offline, zero extra downloads).
// - Linux: optional tesseract --tsv CLI fallback.
#include "../artwork/image_codec.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace screen_ocr {

struct Line {
    std::string text; // UTF-8 recognized line
    float x = 0;      // Normalized [0..1] bounding box in the captured image
    float y = 0;
    float w = 0;
    float h = 0;
};

struct Result {
    bool ok = false;
    std::vector<Line> lines;
    std::wstring error;
};

// Runs OCR synchronously (call from a worker thread).
// `language_tag`: "auto" (empty) uses the user's profile OCR language, or BCP-47 tag like "en", "ja", "zh-Hans", "ko", "de", "fr", "es".
Result recognize(const image_codec::Image& image, std::string_view language_tag = "auto");

// Lists BCP-47 tags of OCR languages installed on this machine.
std::vector<std::string> availableLanguages();

} // namespace screen_ocr
