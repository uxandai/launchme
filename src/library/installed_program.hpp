#pragma once
#include "../platform/file_io.hpp"
#include <algorithm>

namespace installed_program {
// Resolve a store-provided relative path only inside the installation, including after links.
inline std::filesystem::path resolve(const std::filesystem::path& root, const std::filesystem::path& file) {
    namespace fs = std::filesystem;
    if (!root.is_absolute() || file.empty() || file.has_root_path() ||
        file.wstring().find_first_of(L":\r\n\0", 0, 4) != std::wstring::npos ||
        std::find(file.begin(), file.end(), fs::path("..")) != file.end()) return {};
    const auto path = (root / file).lexically_normal();
    if (!file_io::isFile(path)) return {};
    std::error_code ec;
    const auto relative = fs::relative(path, root, ec);
    if (ec || relative.empty() || relative.has_root_path() || *relative.begin() == "..") return {};
    return path;
}
}
