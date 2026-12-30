// Linux OCR fallback: returns clear status when tesseract is absent; keeps builds portable.
#include "screen_ocr.hpp"

namespace screen_ocr {

std::vector<std::string> availableLanguages() {
    return {};
}

Result recognize(const image_codec::Image& image, std::string_view) {
    Result out;
    if (image.width == 0 || image.height == 0 || image.pixels.size() < static_cast<size_t>(image.width) * image.height * 4) {
        out.error = L"Invalid capture image";
        return out;
    }
    out.error = L"Built-in OCR is currently available on Windows; use Gemini Vision or external OCR on Linux.";
    return out;
}

} // namespace screen_ocr
