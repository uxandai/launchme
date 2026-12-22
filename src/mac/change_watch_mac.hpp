#pragma once
// change_watch.hpp's folder watches on macOS (FSEvents, src/mac/change_watch_mac.cpp). Wakes are pipes: a
// WakeSignal's `event` is the end a wait polls. Included by change_watch.hpp only.
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>

struct WakeSignal {
    std::atomic_bool requested{false};
    int event = -1;
    WakeSignal();
    WakeSignal(const WakeSignal&) = delete;
    WakeSignal& operator=(const WakeSignal&) = delete;
    ~WakeSignal();
    void request() { requested.store(true); wake(); }
    void wake() const;
    bool load() const { return requested.load(); }
    bool take() { return requested.exchange(false); }
private:
    int signal_ = -1;
};

class ChangeWatch {
public:
    static constexpr uint32_t file_changes = 1; // Names, contents and the folder itself: FSEvents reports them together.
    ChangeWatch();
    ChangeWatch(const ChangeWatch&) = delete;
    ChangeWatch& operator=(const ChangeWatch&) = delete;
    ~ChangeWatch();

    // A folder that does not exist (yet) is not watched; callers rebuild the set when the things they read move.
    bool directory(const std::filesystem::path& folder, bool subtree = false, uint32_t filter = file_changes);
    void wake(int event) { wake_ = event; } // A WakeSignal's event; it is not owned here.
    void clear();
    bool empty() const { return size() == 0; }
    size_t size() const;

    enum class Result { timeout, changed, woken };
    Result wait(uint32_t timeout_ms);
    // After a change: wait until the sources stay quiet for `quiet_ms`, at most `limit_ms`. False when woken meanwhile.
    bool settle(uint32_t quiet_ms, uint32_t limit_ms);

private:
    struct State;
    std::unique_ptr<State> state_;
    int wake_ = -1;
};
