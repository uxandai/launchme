#pragma once
#include "../platform/file_io.hpp"
#include <algorithm>
#include <cwctype>

namespace installed_program {
// A store's path inside an installation as it is on this disk. The stores write Windows paths: elsewhere their
// backslashes are separators and their letter case may differ from the files'.
inline std::filesystem::path onDisk(const std::filesystem::path& root, const std::filesystem::path& relative) {
#ifdef _WIN32
    return (root / relative).lexically_normal();
#else
    namespace fs = std::filesystem;
    auto text = relative.wstring();
    std::replace(text.begin(), text.end(), L'\\', L'/');
    const auto lower = [](std::wstring value) {
        std::transform(value.begin(), value.end(), value.begin(), [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(static_cast<wint_t>(ch))); });
        return value;
    };
    auto path = root;
    for (const auto& part : fs::path(text)) {
        if (part.empty() || part == ".") continue;
        auto next = path / part;
        std::error_code ec;
        if (part != ".." && !fs::exists(next, ec)) {
            const auto wanted = lower(part.wstring());
            for (fs::directory_iterator it(path, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
                if (lower(it->path().filename().wstring()) == wanted) { next = it->path(); break; }
        }
        path = std::move(next);
    }
    return path.lexically_normal();
#endif
}

// Resolve a store-provided relative path only inside the installation, including after links.
inline std::filesystem::path resolve(const std::filesystem::path& root, const std::filesystem::path& file) {
    namespace fs = std::filesystem;
    if (!root.is_absolute() || file.empty() || file.has_root_path() || file.wstring().front() == L'\\' ||
        file.wstring().find_first_of(L":\r\n\0", 0, 4) != std::wstring::npos) return {};
    const auto path = onDisk(root, file);
    if (!file_io::isFile(path)) return {};
    std::error_code ec;
    const auto relative = fs::relative(path, root, ec);
    if (ec || relative.empty() || relative.has_root_path() || *relative.begin() == "..") return {};
    return path;
}
}
