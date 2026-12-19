#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace dualsense_bridge {
// Owned by the pipe reader in the logged-in user's session. Each Windows
// playback role keeps its own destination. Never redirect capture devices.
class PlaybackDefaults {
public:
    void observe(bool attached = false);
    unsigned interval() const;
private:
    std::array<std::wstring, 3> previous_;
    std::array<std::wstring, 3> handled_;
    std::vector<std::wstring> present_;
    uint64_t deadline_ = 0;
    bool initialized_ = false;
};
}
