#include "page_file.hpp"

#ifdef _WIN32
#include <Windows.h>
#include <psapi.h>
#include <vector>
#endif

namespace page_file {
std::optional<Info> query() {
#ifndef _WIN32
    return {};
#else
    constexpr auto key = L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Memory Management";
    DWORD size = 0;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key, L"ExistingPageFiles", RRF_RT_REG_MULTI_SZ, nullptr, nullptr, &size) != ERROR_SUCCESS || size < 4) return {};
    std::vector<wchar_t> names(size / sizeof(wchar_t) + 2);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key, L"ExistingPageFiles", RRF_RT_REG_MULTI_SZ, nullptr, names.data(), &size) != ERROR_SUCCESS) return {};
    Info info;
    for (const wchar_t* name = names.data(); *name; name += wcslen(name) + 1) {
        std::wstring file = name;
        if (file.starts_with(L"\\??\\")) file.erase(0, 4);
        info.files += (info.files.empty() ? L"" : L", ") + file;
    }
    if (info.files.empty()) return {};
    SYSTEM_INFO system{};
    GetSystemInfo(&system);
    struct Sum { uint64_t pages = 0; } sum;
    EnumPageFilesW([](LPVOID context, PENUM_PAGE_FILE_INFORMATION file, LPCWSTR) -> BOOL {
        static_cast<Sum*>(context)->pages += file->TotalSize;
        return TRUE;
    }, &sum);
    info.bytes = sum.pages * system.dwPageSize;
    return info;
#endif
}
}
