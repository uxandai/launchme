#pragma once
// State for Moonlight streaming dialog, host connection testing, and test injection.
#include "../model/game.hpp"
#include "../platform/moonlight.hpp"
#include "../ui/stream_dialog_view.hpp"

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

struct MoonlightState {
    stream_dialog_ui::State dialog;
    std::vector<stream_dialog_ui::RowInfo> rows;
    Game target_game;
    bool host_testing = false;
    bool pairing_busy = false;
    std::wstring host_test_status;
    // Injectable launcher for UI tests (returns true if launch succeeded without spawning Moonlight).
    std::function<bool(const std::filesystem::path&, const std::vector<std::wstring>&)> launch_override;
    // Injectable client probe for UI tests.
    std::function<moonlight::ClientInfo(const std::wstring&)> detect_override;
};
