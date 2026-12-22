// A PDF's pages as pictures on Linux, by Poppler's own programs (pdfinfo, pdftoppm: poppler-utils), which most
// desktops have. Without them the manual opens in the desktop's viewer.
#include "pdf_pages.hpp"
#include "helper_process.hpp"
#include "../library/xdg_paths.hpp"

#include <algorithm>
#include <charconv>
#include <string_view>

namespace pdf_pages {
namespace {
struct Tools { std::filesystem::path info, draw; };
const Tools& tools() {
    static const Tools value{xdg_paths::findProgram({L"pdfinfo"}), xdg_paths::findProgram({L"pdftoppm"})};
    return value;
}
int pageCount(const std::filesystem::path& file) {
    const auto answer = helper_process::run(tools().info, file.parent_path(), {file.wstring()}, {{L"LC_ALL", L"C"}}, [] { return false; });
    constexpr std::string_view label = "Pages:";
    const auto at = answer.ok ? answer.output.find(label) : std::string::npos;
    if (at == std::string::npos) return 0;
    const auto digits = answer.output.find_first_of("0123456789", at + label.size());
    int count = 0;
    if (digits != std::string::npos) std::from_chars(answer.output.data() + digits, answer.output.data() + answer.output.size(), count);
    return std::max(0, count);
}
Page draw(const std::filesystem::path& file, int index, int count, uint32_t width) {
    Page result;
    result.count = count;
    if (count <= 0) { result.error = L"The document cannot be read"; return result; }
    if (index < 0 || index >= count || !width || width > 8192) { result.error = L"No such page"; return result; }
    const auto page = std::to_wstring(index + 1);
    // To its standard output; JPEG, as scanned pages are too large as PNG.
    auto answer = helper_process::run(tools().draw, file.parent_path(),
        {L"-f", page, L"-l", page, L"-singlefile", L"-cropbox", L"-scale-to-x", std::to_wstring(width), L"-scale-to-y", L"-1",
         L"-jpeg", L"-jpegopt", L"quality=92", file.wstring()}, {}, [] { return false; });
    if (answer.ok) result.png.assign(answer.output.begin(), answer.output.end());
    if (result.png.empty()) result.error = L"pdftoppm drew nothing";
    return result;
}
}

bool available() { return !tools().info.empty() && !tools().draw.empty(); }
Page render(const std::filesystem::path& file, int index, uint32_t width) { return draw(file, index, pageCount(file), width); }
void render(const std::filesystem::path& file, const std::vector<int>& indices, uint32_t width, const std::function<bool(int, Page)>& deliver) {
    const int count = pageCount(file);
    for (const int index : indices) if (!deliver(index, draw(file, index, count, width))) return;
}
}
