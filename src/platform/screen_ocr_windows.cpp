// Windows WinRT OCR engine (Windows.Media.Ocr.OcrEngine) over BGRA8 frames from screen_capture.
#include "screen_ocr.hpp"
#include "text_encoding.hpp"

#include <Windows.h>
#include <objbase.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Globalization.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Media.Ocr.h>
#include <winrt/Windows.Storage.Streams.h>

#include <algorithm>
#include <chrono>
#include <cstring>

namespace screen_ocr {
namespace {

using winrt::Windows::Foundation::AsyncStatus;
using winrt::Windows::Globalization::Language;
using winrt::Windows::Graphics::Imaging::BitmapPixelFormat;
using winrt::Windows::Graphics::Imaging::SoftwareBitmap;
using winrt::Windows::Media::Ocr::OcrEngine;
using winrt::Windows::Storage::Streams::DataWriter;

struct ComScope {
    bool init = false;
    ComScope() { init = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)); }
    ~ComScope() { if (init) CoUninitialize(); }
};

OcrEngine createEngine(std::string_view tag) {
    if (!tag.empty() && tag != "auto") {
        try {
            const auto wtag = text_encoding::wideLenient(tag);
            Language lang(wtag);
            if (OcrEngine::IsLanguageSupported(lang)) {
                if (auto eng = OcrEngine::TryCreateFromLanguage(lang)) return eng;
            }
            // Try prefix match among installed recognizer languages (e.g. "en" -> "en-US").
            const auto avail = OcrEngine::AvailableRecognizerLanguages();
            for (const auto& candidate : avail) {
                const std::wstring ctag(candidate.LanguageTag().c_str());
                if (ctag.size() >= wtag.size() && _wcsnicmp(ctag.c_str(), wtag.c_str(), wtag.size()) == 0) {
                    if (auto eng = OcrEngine::TryCreateFromLanguage(candidate)) return eng;
                }
            }
        } catch (...) {}
    }
    if (auto eng = OcrEngine::TryCreateFromUserProfileLanguages()) return eng;
    const auto avail = OcrEngine::AvailableRecognizerLanguages();
    for (const auto& candidate : avail) {
        if (auto eng = OcrEngine::TryCreateFromLanguage(candidate)) return eng;
    }
    return nullptr;
}

} // namespace

std::vector<std::string> availableLanguages() {
    ComScope com;
    std::vector<std::string> out;
    try {
        for (const auto& lang : OcrEngine::AvailableRecognizerLanguages()) {
            out.push_back(text_encoding::utf8Lenient(lang.LanguageTag().c_str()));
        }
    } catch (...) {}
    return out;
}

Result recognize(const image_codec::Image& image, std::string_view language_tag) {
    Result out;
    if (image.width == 0 || image.height == 0 || image.pixels.size() < static_cast<size_t>(image.width) * image.height * 4) {
        out.error = L"Invalid capture image";
        return out;
    }
    ComScope com;
    try {
        auto engine = createEngine(language_tag);
        if (!engine) {
            out.error = L"No Windows OCR language pack installed";
            return out;
        }
        const uint32_t max_dim = OcrEngine::MaxImageDimension();
        if (image.width > max_dim || image.height > max_dim) {
            out.error = L"Captured image exceeds OCR maximum dimension";
            return out;
        }
        DataWriter writer;
        writer.WriteBytes(winrt::array_view<const uint8_t>(
            image.pixels.data(),
            image.pixels.data() + static_cast<size_t>(image.width) * image.height * 4));
        const auto buf = writer.DetachBuffer();
        const auto bitmap = SoftwareBitmap::CreateCopyFromBuffer(
            buf, BitmapPixelFormat::Bgra8, static_cast<int32_t>(image.width), static_cast<int32_t>(image.height));
        const auto op = engine.RecognizeAsync(bitmap);
        if (op.wait_for(std::chrono::milliseconds(5000)) != AsyncStatus::Completed) {
            out.error = L"OCR timed out";
            return out;
        }
        const auto ocr = op.GetResults();
        const float inv_w = 1.0f / static_cast<float>(image.width);
        const float inv_h = 1.0f / static_cast<float>(image.height);
        for (const auto& line : ocr.Lines()) {
            const std::wstring wtext(line.Text().c_str());
            if (wtext.empty()) continue;
            float left = 1e9f, top = 1e9f, right = 0.0f, bottom = 0.0f;
            bool any_word = false;
            for (const auto& word : line.Words()) {
                const auto r = word.BoundingRect();
                left = std::min(left, r.X);
                top = std::min(top, r.Y);
                right = std::max(right, r.X + r.Width);
                bottom = std::max(bottom, r.Y + r.Height);
                any_word = true;
            }
            if (!any_word || right <= left || bottom <= top) continue;
            Line entry;
            entry.text = text_encoding::utf8Lenient(wtext);
            entry.x = std::clamp(left * inv_w, 0.0f, 1.0f);
            entry.y = std::clamp(top * inv_h, 0.0f, 1.0f);
            entry.w = std::clamp((right - left) * inv_w, 0.0f, 1.0f - entry.x);
            entry.h = std::clamp((bottom - top) * inv_h, 0.0f, 1.0f - entry.y);
            out.lines.push_back(std::move(entry));
        }
        out.ok = true;
    } catch (...) {
        out.error = L"Windows OCR failed";
    }
    return out;
}

} // namespace screen_ocr
