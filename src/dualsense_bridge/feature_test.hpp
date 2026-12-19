#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <span>
#include <string>
#include "bridge_protocol.hpp"
#include "dualsense_effects.hpp"
#include "test_effect.hpp"

namespace pad_test {
using Clock = std::chrono::steady_clock;
// The command thread publishes one request per pad. The audio thread enforces
// its own deadline even when a client stops reading status messages.
struct Control {
    std::atomic_uint64_t request{};
    std::atomic_int peak{}, left{}, right{};
    int serial = 0;
    Clock::time_point started{}, next{};
    std::mutex overlay_mutex;
    dualsense_effects::PadOverlay overlay;
    std::atomic_uint64_t overlay_version{0};
    std::atomic_bool reset_game_leds{false};

    void applyOverlay(const dualsense_bridge_protocol::Command& cmd) {
        std::lock_guard lock(overlay_mutex);
        if (cmd.kind == dualsense_bridge_protocol::CommandKind::led) {
            if (cmd.r && cmd.g && cmd.b) {
                overlay.has_user_led = true;
                overlay.user_r = uint8_t(*cmd.r);
                overlay.user_g = uint8_t(*cmd.g);
                overlay.user_b = uint8_t(*cmd.b);
            }
            if (cmd.player_leds) {
                overlay.has_user_player_leds = true;
                overlay.user_player_leds = uint8_t(*cmd.player_leds);
            }
            if (cmd.reset_game) reset_game_leds.store(true);
            overlay_version.fetch_add(1);
        } else if (cmd.kind == dualsense_bridge_protocol::CommandKind::dsx) {
            if (cmd.clear) {
                overlay.clearDsx();
            } else {
                if (cmd.r && cmd.g && cmd.b) {
                    overlay.dsx_led = true;
                    overlay.dsx_r = uint8_t(*cmd.r);
                    overlay.dsx_g = uint8_t(*cmd.g);
                    overlay.dsx_b = uint8_t(*cmd.b);
                }
                if (cmd.player_leds) {
                    overlay.dsx_player_leds = true;
                    overlay.dsx_player_mask = uint8_t(*cmd.player_leds);
                }
                if (cmd.mic_led) {
                    overlay.dsx_mic_led = true;
                    overlay.dsx_mic_mode = uint8_t(*cmd.mic_led);
                }
                if (cmd.left_trigger) {
                    overlay.dsx_left_trigger = true;
                    overlay.dsx_left_block = *cmd.left_trigger;
                }
                if (cmd.right_trigger) {
                    overlay.dsx_right_trigger = true;
                    overlay.dsx_right_block = *cmd.right_trigger;
                }
            }
            overlay_version.fetch_add(1);
        }
    }

    void start(const dualsense_bridge_protocol::Command& cmd) {
        serial = cmd.serial;
        started = Clock::now();
        next = {};
        peak = 0;
        request = cmd.effect ? (uint64_t(serial) << 8) | unsigned(cmd.effect) : 0;
    }
    template<class Send>
    bool poll(const std::string& mac, const Send& send) {
        if (!serial) return false;
        const auto now = Clock::now();
        if (now < next) return true;
        next = now + std::chrono::milliseconds(75);
        int effect = int(request.load() & 255);
        const int remaining = std::max(0, duration(effect) -
            int(std::chrono::duration_cast<std::chrono::milliseconds>(now - started).count()));
        if (!remaining) { request = 0; effect = stop; }
        const int level = int(100 * std::sqrt(peak.exchange(0) / 32768.0));
        send("{\"event\":\"test_status\",\"mac\":" + dualsense_bridge_protocol::jsonString(mac) +
             ",\"serial\":" + std::to_string(serial) + ",\"effect\":" + std::to_string(effect) +
             ",\"remaining\":" + std::to_string(remaining) + ",\"level\":" + std::to_string(level) +
             ",\"left\":" + std::to_string(left.load()) + ",\"right\":" + std::to_string(right.load()) + "}");
        if (!effect) serial = 0;
        return effect != stop;
    }
};

inline std::array<uint8_t, 11> trigger(int effect) {
    std::array<uint8_t, 11> block{};
    if (effect == breakaway) {
        // Weapon: a resistance wall between travel zones 2 and 6.
        block[0] = 0x25; block[1] = 0x44; block[3] = 4;
    } else if (effect == resistance || effect == vibration) {
        block[0] = effect == resistance ? 0x21 : 0x26;
        block[1] = 0xfc; block[2] = 3;
        uint32_t forces = 0;
        for (int i = 2; i < 10; ++i)
            forces |= uint32_t(effect == resistance ? i / 2 : 2) << (3 * i);
        for (int i = 0; i < 4; ++i) block[3 + i] = uint8_t(forces >> (8 * i));
        if (effect == vibration) block[9] = 25;
    } else block[0] = 0x05;
    return block;
}

// Four-channel USB PCM. Only one stereo pair ever carries a signal.
inline void render(std::span<uint8_t> pcm, int effect, unsigned first) {
    constexpr double tau = 6.283185307179586;
    constexpr double notes[] = {523.25, 659.25, 784, 1046.5, 987.77, 784, 659.25, 523.25};
    std::fill(pcm.begin(), pcm.end(), 0);
    for (size_t i = 0; i + 7 < pcm.size() && first < 192000; i += 8, ++first) {
        const double t = first / 48000.0;
        const auto sample = [&](int channel, double value) {
            const auto v = uint16_t(int16_t(value));
            pcm[i + 2 * channel] = uint8_t(v);
            pcm[i + 2 * channel + 1] = uint8_t(v >> 8);
        };
        if (effect == speaker) {
            const double n = (first % 24000) / 48000.0;
            const double phase = tau * notes[first / 24000] * n;
            const double gain = std::min({1., n * 40, (.5 - n) * 8});
            const double tone = 4500 * gain * (std::sin(phase) + .15 * std::sin(2 * phase));
            sample(0, tone); sample(1, tone);
        } else if (effect == sweep) {
            const double pulse = .72 - .28 * std::cos(tau * 3 * t);
            const double wave = 12500 * pulse * std::min({1., t * 10, (4 - t) * 10}) *
                                std::sin(tau * (70 * t + 10 * t * t));
            sample(2, wave * std::cos(tau * t / 16));
            sample(3, wave * std::sin(tau * t / 16));
        }
    }
}
}
