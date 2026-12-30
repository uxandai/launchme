#include "game_memory.hpp"
#include "process_freeze.hpp"

#ifdef _WIN32
#include <Windows.h>
#include <dxgi.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <algorithm>
#include <map>
#include <string>
#elif defined(__linux__)
#include "memory_linux.hpp"
#endif

namespace game_memory {
uint32_t counterProcess(std::wstring_view instance) {
    constexpr std::wstring_view prefix = L"pid_";
    if (!instance.starts_with(prefix)) return 0;
    uint64_t pid = 0;
    size_t at = prefix.size();
    for (; at < instance.size() && instance[at] >= L'0' && instance[at] <= L'9' && pid <= 0xffffffffull; ++at) pid = pid * 10 + static_cast<uint64_t>(instance[at] - L'0');
    return at > prefix.size() && at < instance.size() && instance[at] == L'_' && pid <= 0xffffffffull ? static_cast<uint32_t>(pid) : 0;
}

#ifdef _WIN32
namespace {
// Every instance of a counter, by name.
std::vector<std::pair<std::wstring, uint64_t>> counters(const wchar_t* path) {
    std::vector<std::pair<std::wstring, uint64_t>> result;
    struct Query { PDH_HQUERY value = nullptr; ~Query() { if (value) PdhCloseQuery(value); } } query;
    PDH_HCOUNTER counter = nullptr;
    if (PdhOpenQueryW(nullptr, 0, &query.value) != ERROR_SUCCESS) { query.value = nullptr; return result; }
    if (PdhAddEnglishCounterW(query.value, path, 0, &counter) != ERROR_SUCCESS || PdhCollectQueryData(query.value) != ERROR_SUCCESS) return result;
    DWORD bytes = 0, count = 0;
    if (PdhGetFormattedCounterArrayW(counter, PDH_FMT_LARGE, &bytes, &count, nullptr) != static_cast<PDH_STATUS>(PDH_MORE_DATA) || !bytes) return result;
    std::vector<PDH_FMT_COUNTERVALUE_ITEM_W> items(bytes / sizeof(PDH_FMT_COUNTERVALUE_ITEM_W) + 1);
    if (PdhGetFormattedCounterArrayW(counter, PDH_FMT_LARGE, &bytes, &count, items.data()) != ERROR_SUCCESS) return result;
    for (DWORD i = 0; i < count && i < items.size(); ++i) {
        const auto& value = items[i].FmtValue;
        if ((value.CStatus == PDH_CSTATUS_VALID_DATA || value.CStatus == PDH_CSTATUS_NEW_DATA) && value.largeValue > 0)
            result.emplace_back(items[i].szName, static_cast<uint64_t>(value.largeValue));
    }
    return result;
}
// The largest dedicated memory of a card.
uint64_t installed() {
    uint64_t result = 0;
    IDXGIFactory1* factory = nullptr;
    if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory)))) return result;
    IDXGIAdapter1* adapter = nullptr;
    for (UINT i = 0; factory->EnumAdapters1(i, &adapter) == S_OK; ++i) {
        DXGI_ADAPTER_DESC1 description{};
        if (SUCCEEDED(adapter->GetDesc1(&description)) && !(description.Flags & DXGI_ADAPTER_FLAG_SOFTWARE))
            result = std::max<uint64_t>(result, description.DedicatedVideoMemory);
        adapter->Release();
    }
    factory->Release();
    return result;
}
}

Card card() {
    Card result;
    result.total = installed();
    if (result.total) for (const auto& one : counters(L"\\GPU Adapter Memory(*)\\Dedicated Usage")) result.used = std::max(result.used, one.second);
    return result;
}
#elif defined(__linux__)
Card card() {
    const auto reading = linux_memory::warningCard();
    if (!reading) return {};
    return {static_cast<uint64_t>(reading->first) << 20, static_cast<uint64_t>(reading->second) << 20};
}
#else
Card card() { return {}; }
#endif

int worthClosing(const std::vector<Usage>& suspended, const Card& card) {
    if (!card.total || card.used < card.total / 100 * 85) return -1;
    int best = -1;
    for (int i = 0; i < static_cast<int>(suspended.size()); ++i)
        if (suspended[static_cast<size_t>(i)].vram >= (1ull << 30) && (best < 0 || suspended[static_cast<size_t>(i)].vram > suspended[static_cast<size_t>(best)].vram)) best = i;
    return best;
}

std::vector<Usage> of(const std::vector<std::vector<GameProcess>>& games) {
    std::vector<Usage> result(games.size());
#ifdef _WIN32
    std::map<uint32_t, uint64_t> cards; // Dedicated memory by process, over every adapter.
    if (!games.empty()) for (const auto& [name, bytes] : counters(L"\\GPU Process Memory(*)\\Dedicated Usage")) if (const auto pid = counterProcess(name)) cards[pid] += bytes;
    const uint64_t most = cards.empty() ? 0 : installed();
    for (size_t i = 0; i < games.size(); ++i) {
        result[i].ram = process_freeze::memory(games[i]);
        for (const auto& process : games[i])
            if (const auto found = cards.find(process.pid); found != cards.end()) result[i].vram += found->second;
        if (result[i].vram > most) result[i].vram = 0; // The counter goes wrong for some processes: more than the card has.
    }
#elif defined(__linux__)
    if (games.empty()) return result;
    const auto nvidia = linux_memory::nvidiaProcesses();
    for (size_t i = 0; i < games.size(); ++i) {
        auto& usage = result[i];
        usage.ram = process_freeze::memory(games[i]);
        linux_memory::Clients clients;
        std::set<uint32_t> seen;
        for (const auto& process : games[i]) {
            if (!process_freeze::alive({process}) || !seen.insert(process.pid).second) continue;
            MemoryUsage memory;
            linux_memory::addDrm(std::filesystem::path("/proc") / std::to_string(process.pid), clients, memory);
            usage.vram += memory.gpu_local;
            // Do not count a proprietary driver reporting the same allocation through both interfaces twice.
            if (!memory.gpu_local)
                if (const auto found = nvidia.find(process.pid); found != nvidia.end()) usage.vram += found->second;
        }
    }
#endif
    return result;
}
}
