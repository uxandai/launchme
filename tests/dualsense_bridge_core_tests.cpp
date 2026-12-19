// launchme_dualsense_bridge's core (third_party/vds, MIT) with launchme's live settings in front of it: the
// Bluetooth haptics+audio report it builds, its checksum, the game's 4-channel audio split into haptics and
// Opus speaker frames (and silenced speaker channels staying silent), and Bluetooth input turned into USB input.
// No device, driver or network: pure data in, data out.
#include "bridge_protocol.hpp"
#include "vds_playout.hh"
#include "vds_protocol.hh"
#include "vds/ds5_usb.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <span>
#include <vector>

namespace {
// The DualSense's Bluetooth output checksum: CRC-32 (zlib's) over the 0xa2 HIDP prefix and the report.
uint32_t outputCrc(const uint8_t* data, size_t size) {
    uint32_t crc = 0xffffffffu;
    const auto step = [&](uint8_t byte) {
        crc ^= byte;
        for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    };
    step(0xa2);
    for (size_t i = 0; i < size; ++i) step(data[i]);
    return ~crc;
}
bool checksumOk(const uint8_t* report, size_t size) {
    const uint32_t stored = uint32_t(report[size - 4]) | uint32_t(report[size - 3]) << 8 | uint32_t(report[size - 2]) << 16 |
                            uint32_t(report[size - 1]) << 24;
    return stored == outputCrc(report, size - 4);
}

// `frames` of 4-channel 48 kHz audio: a speaker tone on 0-1, haptics on 2-3 when asked.
std::vector<uint8_t> gameAudio(size_t frames, bool haptics, int16_t amplitude = 12000) {
    std::vector<uint8_t> pcm(frames * 8, 0);
    for (size_t frame = 0; frame < frames; ++frame) {
        const auto speaker = static_cast<int16_t>((frame % 48) < 24 ? 9000 : -9000);
        const auto actuator = static_cast<int16_t>(haptics ? ((frame % 256) < 128 ? amplitude : -amplitude) : 0);
        const int16_t samples[4] = {speaker, speaker, actuator, actuator};
        for (size_t channel = 0; channel < 4; ++channel) {
            pcm[frame * 8 + channel * 2] = static_cast<uint8_t>(samples[channel] & 0xff);
            pcm[frame * 8 + channel * 2 + 1] = static_cast<uint8_t>((static_cast<uint16_t>(samples[channel]) >> 8) & 0xff);
        }
    }
    return pcm;
}

// The largest haptics sample the extractor makes of `amplitude` at `gain` percent.
int hapticPeak(int16_t amplitude, int gain) {
    vds::PcmAudioExtractor extractor;
    extractor.set_haptics_gain(gain);
    int peak = 0;
    for (const auto& chunk : extractor.push_usb_audio(gameAudio(vds::kPcmWindowFrames * 8, true, amplitude)))
        for (const auto sample : chunk.haptics) peak = std::max(peak, std::abs(static_cast<int>(sample)));
    return peak;
}

// A game's USB output report (0x02 + the 47-byte set-state block).
std::vector<uint8_t> usbOutput() { std::vector<uint8_t> report(48, 0); report[0] = 0x02; return report; }
}

int main() {
    using namespace vds;
    namespace bridge = dualsense_bridge_protocol;

    // The haptics + speaker report (0x36): its size, framing, sections and a valid checksum.
    HapticsPacketBuilder builder;
    HapticsChunk haptics{};
    for (size_t i = 0; i < haptics.size(); ++i) haptics[i] = static_cast<int8_t>(i % 2 ? 40 : -40);
    SpeakerChunk speaker{};
    DsState state{};
    const auto first = builder.build_packet(haptics, speaker, state, true, false);
    if (first.size() != 398 || first[0] != 0x36) return 1;
    if (!checksumOk(first.data(), first.size())) return 2;
    if ((first[1] >> 4) != 0) return 3;
    const auto second = builder.build_packet(haptics, speaker, state, true, false);
    if ((second[1] >> 4) != 1 || !checksumOk(second.data(), second.size())) return 4; // The sequence moves on.
    if (std::memcmp(first.data() + 78, haptics.data(), haptics.size()) != 0) return 5; // Haptics section at 78.

    // The state report (0x31) launchme's game settings ride on, also checksummed.
    DsOutputState output;
    const auto report = output.build_bt_state_report();
    if (report.size() != 78 || report[0] != 0x31 || !checksumOk(report.data(), report.size())) return 6;

    // The game's audio: speaker off (launchme's default) leaves only haptics; a stream without haptics then
    // carries no signal at all, so nothing is played on the pad's speaker.
    const size_t frames = kPcmWindowFrames * 8;
    {
        PcmAudioExtractor extractor;
        auto pcm = gameAudio(frames, false);
        bridge::gateSpeaker(pcm.data(), pcm.size(), false, 180);
        const auto chunks = extractor.push_usb_audio(pcm);
        if (chunks.empty()) return 7;
        for (const auto& chunk : chunks) if (chunk.has_signal || chunk.has_haptics_signal) return 8;
    }
    {
        PcmAudioExtractor extractor;
        auto pcm = gameAudio(frames, true);
        bridge::gateSpeaker(pcm.data(), pcm.size(), false, 180);
        const auto chunks = extractor.push_usb_audio(pcm);
        bool haptic = false;
        for (const auto& chunk : chunks) {
            haptic = haptic || chunk.has_haptics_signal;
            bool nonzero = false;
            for (const auto sample : chunk.haptics) nonzero = nonzero || sample != 0;
            if (chunk.has_haptics_signal && !nonzero) return 9;
        }
        if (!haptic) return 10;
    }
    {
        // Speaker on: the tone reaches the encoder (signal), haptics stay silent when the game sends none.
        PcmAudioExtractor extractor;
        auto pcm = gameAudio(frames, false);
        bridge::gateSpeaker(pcm.data(), pcm.size(), true, 255);
        const auto chunks = extractor.push_usb_audio(pcm);
        bool signal = false;
        for (const auto& chunk : chunks) {
            signal = signal || chunk.has_signal;
            if (chunk.has_haptics_signal) return 11;
        }
        if (!signal) return 12;
    }

    // Bluetooth input (0xa1 0x31, control payload) becomes the USB input report (0x01) with the same payload.
    std::vector<uint8_t> input(79, 0);
    input[0] = 0xa1; input[1] = 0x31; input[2] = 0x01;
    for (size_t i = 0; i < 63; ++i) input[3 + i] = static_cast<uint8_t>(i + 1);
    input[75] = 0x4b; input[76] = 0xdb; input[77] = 0x95; input[78] = 0xe6;
    const auto usb = bt_input_to_usb_input(input);
    if (!usb || (*usb)[0] != 0x01) return 13;
    for (size_t i = 0; i < 63; ++i) if ((*usb)[1 + i] != i + 1) return 14;
    input[3] ^= 0x80;
    if (bt_input_to_usb_input(input)) return 63;
    input[3] ^= 0x80;
    if (bt_input_to_usb_input(std::span(input).first(66))) return 64;
    input[2] = 0x02; // An audio (microphone) payload is not input.
    input[75] = 0x18; input[76] = 0x39; input[77] = 0xb0; input[78] = 0x25;
    if (bt_input_to_usb_input(input) || bt_input_payload_type(input) != BtInputPayloadType::Audio) return 15;
    input[1] = 0x01;
    if (bt_input_to_usb_input(input)) return 16;

    // Haptics gain (vds PR #20): rounded, not truncated, and applied before the 8-bit step. A weak effect
    // (|sample| < 256) survives; 200 % doubles; 300 % of a strong one clips at the 8-bit limit.
    if (hapticPeak(200, 100) != 1) return 17;
    if (hapticPeak(100, 100) != 0 || hapticPeak(100, 300) != 1) return 18;
    if (hapticPeak(12000, 100) != 47 || hapticPeak(12000, 200) != 94 || hapticPeak(12000, 300) != 128) return 19; // -128 at the negative limit.
    if (hapticPeak(12000, 0) != 0) return 20;

    // The game's motor power level and haptic low-pass filter reach the pad, as over USB.
    {
        DsOutputState forwarded;
        auto request = usbOutput();
        request[1 + 36] = 0x35;
        request[1 + 39] = 0x01;
        forwarded.apply_usb_output_report(request); // Without their "allow" bits: not taken.
        if (forwarded.state()[36] != 0 || (forwarded.state()[39] & 1)) return 21;
        request[1 + 1] = 0x60; // Allow haptic low-pass filter (bit 5) and motor power level (bit 6).
        forwarded.apply_usb_output_report(request);
        if (forwarded.state()[36] != 0x35 || !(forwarded.state()[39] & 1) || (forwarded.state()[1] & 0x60) != 0x60) return 22;
        // Improved rumble emulation alone still carries the two motor bytes.
        auto improved = usbOutput();
        improved[1 + 2] = 90; improved[1 + 3] = 30; improved[1 + 38] = 0x04;
        forwarded.apply_usb_output_report(improved);
        if (forwarded.state()[2] != 90 || forwarded.state()[3] != 30 || !(forwarded.state()[38] & 0x04)) return 23;

        // The gain on the classic motors, in the state report and the haptics packet, with a fresh checksum.
        auto state_report = forwarded.build_bt_state_report();
        if (amplify_rumble_report(state_report, 100)) return 24; // 100 %: untouched.
        if (!amplify_rumble_report(state_report, 200) || state_report[3 + 2] != 180 || state_report[3 + 3] != 60) return 25;
        if (checksumOk(state_report.data(), state_report.size())) return 26; // Stale until refilled...
        fill_output_report_checksum(state_report);
        if (!checksumOk(state_report.data(), state_report.size())) return 27; // ...as the writer does.
        HapticsPacketBuilder rumble_builder;
        auto packet = rumble_builder.build_packet(haptics, speaker, forwarded.state(), true, false);
        if (!amplify_rumble_report(packet, 300) || packet[13 + 2] != 255 || packet[13 + 3] != 90) return 28;
        DsOutputState haptics_only; // Voice-coil haptics only: the motors are left to the audio path.
        auto quiet = haptics_only.build_bt_state_report();
        if (amplify_rumble_report(quiet, 300)) return 29;
    }

    // The haptics-only report (0x33): the 0x36 blocks without the speaker's, 206 bytes, checksummed, with the
    // buffer length the tuner chose; and the extractor tells speaker sound apart from haptics.
    {
        HapticsPacketBuilder light_builder;
        light_builder.set_buffer_length(40);
        DsState light_state{};
        light_state[2] = 77;
        const auto light = light_builder.build_haptics_only_packet(haptics, light_state, true);
        if (light.size() != 206 || light[0] != 0x33 || !checksumOk(light.data(), light.size())) return 35;
        if (light[5] != 40 || light[9] != 40 || light[11] != 0x90 || light[13 + 2] != 77 || light[76] != 0x92) return 36;
        if (std::memcmp(light.data() + 78, haptics.data(), haptics.size()) != 0) return 37;
        for (size_t i = 78 + haptics.size(); i < light.size() - 4; ++i) if (light[i]) return 38; // No speaker block.
        const auto full = light_builder.build_packet(haptics, speaker, light_state, true, false);
        if (full[5] != 40 || (full[1] >> 4) != 1) return 39; // Same buffer, one sequence for both kinds.
        auto louder = light;
        if (amplify_rumble_report(louder, 200)) return 40; // No rumble requested: untouched.
        louder[13] = 0x01; // Rumble emulation on.
        if (!amplify_rumble_report(louder, 200) || louder[13 + 2] != 154) return 41;
        DsOutputState mic_report_state;
        if (mic_report_state.build_bt_mic_report(true, 90)[5] != 90 || mic_report_state.build_bt_mic_report(false)[5] != 64) return 42;

        PcmAudioExtractor speaker_split;
        auto quiet_speaker = gameAudio(kPcmWindowFrames * 2, true);
        bridge::gateSpeaker(quiet_speaker.data(), quiet_speaker.size(), false, 180);
        for (const auto& chunk : speaker_split.push_usb_audio(quiet_speaker))
            if (chunk.has_speaker_signal || !chunk.has_haptics_signal) return 43;
        for (const auto& chunk : speaker_split.push_usb_audio(gameAudio(kPcmWindowFrames * 2, false)))
            if (!chunk.has_speaker_signal || chunk.has_haptics_signal) return 44;
    }

    // The pad's buffer follows the link: a steady 10.67 ms link goes down to 13 ms + 2 ms (40 samples, the
    // floor); two late packets in the window are let through, a third raises it to cover that gap; once the
    // spikes age out of the ~3 s window it comes back down; it never passes 128 samples.
    {
        bridge::BufferTuner tuner;
        if (tuner.length() != 64) return 45;
        for (int i = 0; i < 300; ++i) tuner.observe(10667);
        if (tuner.length() != 40) return 46;
        tuner.observe(25000); tuner.observe(25000);
        if (tuner.length() != 40) return 47;
        tuner.observe(25000); // (25 + 2) ms * 3 = 81 samples.
        if (tuner.length() != 81) return 48;
        for (size_t i = 0; i < bridge::BufferTuner::window; ++i) tuner.observe(10667);
        if (tuner.length() != 40) return 49;
        for (int i = 0; i < 5; ++i) tuner.observe(200000);
        if (tuner.length() != 128) return 50;
        tuner.reset();
        if (tuner.length() != 64) return 51;
    }

    // Adaptive playout (vds PR #20): no prefill while audio arrives on time, a target that grows with the
    // jitter (up to 60 ms), sheds 2 ms per 200 ms once stable for 2 s, and starts over after a long gap.
    {
        using namespace std::chrono;
        vds::win::AdaptivePlayout playout;
        auto now = steady_clock::time_point{} + seconds(10);
        const auto packet_time = vds::win::AdaptivePlayout::packet;
        for (int i = 0; i < 50; ++i) { playout.observe(now); now += packet_time; }
        if (playout.target() != microseconds::zero() || playout.queue_limit() != 2) return 30;
        now += milliseconds(20); // 20 ms late.
        playout.observe(now);
        if (playout.target() != microseconds(22000) || playout.queue_limit() != 5) return 31;
        now += packet_time + milliseconds(100); // Very late, still under the 250 ms "new timeline" gap.
        playout.observe(now);
        if (playout.target() != microseconds(60000)) return 32;
        for (int i = 0; i < 300; ++i) { now += packet_time; playout.observe(now); } // 3.2 s steady.
        if (playout.target() > microseconds(50000) || playout.target() < microseconds(40000)) return 33; // About 7 steps.
        now += milliseconds(400); // A pause: start over.
        playout.observe(now);
        if (playout.target() != microseconds::zero()) return 34;
    }

    // Report sizes from a HID report descriptor (Linux's hidraw sends feature reports at exactly that size): the
    // pad's own USB descriptor gives the sizes hid-playstation asks for.
    {
        using dualsense_bridge_protocol::HidReportKind;
        using dualsense_bridge_protocol::hidReportSizes;
        const std::span<const uint8_t> usb(vds_ds5_usb_hid_report_descriptor, sizeof(vds_ds5_usb_hid_report_descriptor));
        const auto input = hidReportSizes(usb, HidReportKind::input);
        const auto output = hidReportSizes(usb, HidReportKind::output);
        const auto feature = hidReportSizes(usb, HidReportKind::feature);
        if (input[0x01] != 64) return 52;
        if (output[0x02] != 48) return 53;
        if (feature[0x05] != 41 || feature[0x09] != 20 || feature[0x20] != 64) return 54;
        if (feature[0x01] != 0 || input[0x05] != 0) return 55;
        // No report IDs: one report, no ID byte. A Push / Pop restores Report Size and Count.
        const uint8_t plain[] = {0x05, 0x01, 0x09, 0x05, 0xa1, 0x01, 0x75, 0x08, 0x95, 0x03, 0x81, 0x02,
                                 0xa4, 0x75, 0x01, 0x95, 0x04, 0x81, 0x02, 0xb4, 0x95, 0x02, 0xb1, 0x02, 0xc0};
        const auto plain_input = hidReportSizes(plain, HidReportKind::input);
        const auto plain_feature = hidReportSizes(plain, HidReportKind::feature);
        if (plain_input[0] != 4 || plain_feature[0] != 2) return 56;
        // A truncated item ends the walk instead of reading past the descriptor.
        const uint8_t cut[] = {0x85, 0x05, 0x75, 0x08, 0x95};
        if (hidReportSizes(cut, HidReportKind::feature)[0x05] != 0) return 57;
    }

    {
        std::array<uint8_t, 20> pairing{0x09, 1, 2, 3, 4, 5, 0x10};
        auto usb = pairing;
        dualsense_bridge_protocol::virtualUsbAddress(usb);
        if (usb[6] != 0x12) return 58;
        usb[6] = 0x10;
        if (usb != pairing) return 59;
        dualsense_bridge_protocol::virtualUsbAddress(std::span(usb).first(6));
        if (usb != pairing) return 60;
        usb[0] = 0x05;
        dualsense_bridge_protocol::virtualUsbAddress(usb);
        if (usb[6] != 0x10) return 61;
        const uint8_t large[] = {0x77, 0, 0, 1, 0, 0x97, 0, 0, 1, 0, 0xb1, 0x02};
        if (dualsense_bridge_protocol::hidReportSizes(large, dualsense_bridge_protocol::HidReportKind::feature)[0] != 65535)
            return 62;
    }

    std::cout << "DualSense bridge core: haptics report, checksums, speaker gating, input translation, haptics gain, "
                 "motor forwarding, adaptive playout and HID report sizes passed\n";
    return 0;
}
