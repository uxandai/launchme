// SPDX-License-Identifier: MIT
// Copyright (C) 2026 Jihong Min <hurryman2212@gmail.com>
//
// launchme_dualsense_bridge's core, shared by Windows (bridge_windows.cpp) and Linux (bridge_linux.cpp): vds's
// vdsd.cc bridge (BridgeState, the virtual/Bluetooth/audio handlers and loops) with launchme's changes listed
// at the top of bridge_windows.cpp. Included inside each platform file's anonymous namespace after it defines:
// Clock, Frame, BluetoothTransport, BluetoothTransportError, rumble_gain_percent, VirtualDevice with
// virtual_read_frame / virtual_write_frame / virtual_cancel, HighResolutionSleeper, AudioThreadPriorityGuard
// and g_stop_requested.

constexpr std::size_t kMaxPendingAudioChunks = 12;
constexpr std::size_t kAudioLowWatermarkChunks = 0;
constexpr std::size_t kAudioHighWatermarkChunks = 8;
constexpr std::size_t kBridgePcmWindowFrames = vds::kPcmWindowFrames;
constexpr auto kAudioOutputBaseInterval = std::chrono::microseconds(
    (static_cast<std::int64_t>(kBridgePcmWindowFrames) * 1000000 +
     VDS_AUDIO_SAMPLE_RATE / 2) /
    VDS_AUDIO_SAMPLE_RATE);
constexpr auto kAudioUnderflowKeepaliveDelay = std::chrono::milliseconds(25);
constexpr auto kAudioCatchupLimit = std::chrono::milliseconds(50);
constexpr auto kAudioLowWatermarkPaceDelay = std::chrono::microseconds(0);
constexpr auto kAudioHighWatermarkCatchupDelay = std::chrono::microseconds(0);
constexpr auto kBridgeOpenRetryDelay = std::chrono::milliseconds(1000);
constexpr auto kBridgeWorkerFailureRetryDelay = std::chrono::milliseconds(1000);
constexpr auto kAudioFlushIdleSleep = std::chrono::milliseconds(2);
constexpr auto kAudioFlushMinimumSleep = std::chrono::microseconds(100);
constexpr auto kAudioWriteSlowWarn = std::chrono::milliseconds(5);
constexpr auto kAudioSendGapWarn = std::chrono::milliseconds(15);
constexpr auto kAudioSummaryInterval = std::chrono::seconds(1);
constexpr std::uint8_t kTestCommandReportId = 0x80;
constexpr std::uint8_t kTestCommandResultReportId = 0x81;
constexpr std::uint8_t kTestCommandCompleteStatus = 0x02;
constexpr std::uint8_t kTestCommandAudioDevice = 0x06;
constexpr std::uint8_t kTestCommandWaveoutPrepare = 0x04;
constexpr std::uint8_t kTestCommandWaveoutControl = 0x02;
constexpr std::uint8_t kTestCommandSpeakerParam = 0x08;
constexpr std::size_t kUsbInputMuteButtonOffset = 10;
constexpr std::size_t kUsbInputHeadsetOffset = 54;
constexpr std::uint8_t kUsbInputHeadphonesPluggedMask = 0x01;
constexpr std::uint8_t kUsbInputMicPluggedMask = 0x02;
constexpr std::uint8_t kUsbInputMuteButtonMask = 0x04;
constexpr std::uint32_t kSpeakerWaveoutFrequencyHz = 1000;
constexpr std::uint32_t kSpeakerWaveoutPeriodFrames =
    VDS_AUDIO_SAMPLE_RATE / kSpeakerWaveoutFrequencyHz;
constexpr double kSpeakerWaveoutTwoPi = 6.28318530717958647692;
constexpr std::int16_t kSpeakerWaveoutAmplitude = 12000;

// launchme's live settings ({"cmd":"configure",...}): off, the speaker channels (0-1) of the game's 4-channel
// stream are zeroed and the microphone sends silence; the haptics channels are scaled by gain / 100 and the
// speaker channels by speaker_volume / 255.
std::atomic_bool g_speaker_enabled = false;
std::atomic_bool g_mic_enabled = false;
std::atomic_int g_haptics_gain = 100;
std::atomic_int g_speaker_volume = 180;

using vds::active_trace_name;
using vds::kTraceAll;
using vds::kTraceInputAudio;
using vds::kTraceInputControl;
using vds::kTraceOutput;
using vds::trace_enabled;
using vds::trace_scope_name;
using vds::trim_command;

using vds::bt_feature_to_usb_feature_reply;
using vds::bt_input_to_usb_input;
using vds::hidp_output_packet;
using vds::win::AdaptivePlayout;

vds::AudioChunk make_silent_audio_chunk() {
  std::array<std::uint8_t, kBridgePcmWindowFrames * VDS_AUDIO_CHANNELS *
                               sizeof(std::int16_t)>
      pcm{};
  vds::PcmAudioExtractor extractor(kBridgePcmWindowFrames);
  std::vector<vds::AudioChunk> chunks = extractor.push_usb_audio(pcm);
  if (chunks.size() != 1) {
    throw std::runtime_error("failed to build silent audio keepalive chunk");
  }
  chunks.front().has_signal = false;
  chunks.front().has_haptics_signal = false;
  return chunks.front();
}

Clock::duration
audio_output_interval_for_pending(std::size_t pending_chunks,
                                  bool &low_watermark_pace,
                                  bool &high_watermark_catchup) {
  low_watermark_pace = false;
  high_watermark_catchup = false;
  if (pending_chunks <= kAudioLowWatermarkChunks) {
    low_watermark_pace = true;
    return kAudioOutputBaseInterval + kAudioLowWatermarkPaceDelay;
  }
  if (pending_chunks >= kAudioHighWatermarkChunks) {
    high_watermark_catchup = true;
    return kAudioOutputBaseInterval - kAudioHighWatermarkCatchupDelay;
  }
  return kAudioOutputBaseInterval;
}

struct BridgeState {
  explicit BridgeState(pad_test::Control &control) : test(control) {}
  pad_test::Control &test;
  int effect = pad_test::stop;
  bool release_triggers = false;
  dualsense_effects::PadOverlay overlay;
  uint64_t overlay_version = 0;
  bool game_owns_led = false;
  bool game_owns_player_leds = false;
  bool release_dsx_triggers = false;
  std::mutex mutex;
  AdaptivePlayout playout;
  int sent_rumble_gain = 100;
  // launchme: the pad's audio buffer follows the link (bridge_protocol.hpp),
  // and haptics go without the speaker block once the speaker is quiet.
  dualsense_bridge_protocol::BufferTuner buffer_tuner;
  std::uint32_t silent_speaker_packets = 0;
  Clock::time_point last_mic_close_resend{};
  vds::DsOutputState output_state;
  vds::PcmAudioExtractor extractor{kBridgePcmWindowFrames};
  vds::PcmAudioExtractor waveout_extractor{kBridgePcmWindowFrames};
  vds::MicAudioDecoder mic_decoder;
  vds::HapticsPacketBuilder haptics_builder;
  vds::AudioChunk silent_audio_chunk = make_silent_audio_chunk();
  std::deque<vds::AudioChunk> pending_audio_chunks;
  std::optional<vds::AudioChunk> last_audio_chunk;
  std::array<std::vector<std::uint8_t>, 256> feature_cache;
  std::array<bool, 256> feature_cached{};
  Clock::time_point next_haptics_send_time{};
  Clock::time_point last_audio_send_time{};
  Clock::time_point last_audio_usb_frame_time{};
  Clock::time_point audio_jitter_buffer_start{};
  Clock::time_point audio_queue_empty_since{};
  Clock::time_point audio_queue_drained_time{};
  Clock::time_point audio_last_flush_time{};
  Clock::time_point audio_last_summary_time{};
  vds::DsState last_sent_state{};
  vds::UsbInputReport last_logged_input_report{};
  std::uint64_t usb_input_forward_count = 0;
  std::uint64_t usb_input_change_log_count = 0;
  std::uint64_t mic_input_forward_count = 0;
  std::uint64_t mic_input_decode_fail_count = 0;
  std::uint64_t audio_usb_frame_count = 0;
  std::uint64_t audio_queued_count = 0;
  std::uint64_t audio_sent_count = 0;
  std::uint64_t audio_concealed_count = 0;
  std::uint64_t audio_keepalive_sent_count = 0;
  std::uint64_t audio_dropped_count = 0;
  std::uint64_t audio_stale_dropped_count = 0;
  std::uint64_t audio_blocked_count = 0;
  std::uint64_t audio_keepalive_blocked_count = 0;
  std::uint64_t audio_usb_gap_warn_count = 0;
  std::uint64_t audio_send_gap_warn_count = 0;
  std::uint64_t audio_underflow_count = 0;
  std::uint64_t audio_underflow_refill_count = 0;
  std::uint64_t audio_flush_gap_warn_count = 0;
  std::uint64_t audio_low_watermark_pace_count = 0;
  std::uint64_t audio_last_summary_usb_frame_count = 0;
  std::uint64_t audio_last_summary_sent_count = 0;
  std::uint64_t audio_last_summary_concealed_count = 0;
  std::uint64_t audio_last_summary_keepalive_sent_count = 0;
  std::uint64_t audio_last_summary_dropped_count = 0;
  std::uint64_t audio_last_summary_blocked_count = 0;
  std::uint64_t audio_last_summary_underflow_count = 0;
  std::uint64_t audio_last_summary_usb_gap_warn_count = 0;
  std::uint64_t audio_last_summary_send_gap_warn_count = 0;
  std::uint64_t audio_last_summary_flush_gap_warn_count = 0;
  std::uint64_t audio_last_summary_low_watermark_pace_count = 0;
  Clock::duration audio_usb_max_gap{};
  Clock::duration audio_send_max_gap{};
  Clock::duration audio_underflow_max_gap{};
  Clock::duration audio_flush_max_gap{};
  bool have_last_sent_state = false;
  bool have_last_logged_input_report = false;
  bool have_last_audio_send_time = false;
  bool audio_jitter_buffering = true;
  bool audio_haptics_nonzero_seen = false;
  bool audio_haptics_sent_seen = false;
  bool audio_out_stream_active = false;
  bool usb_capture_requested = false;
  bool audio_in_stream_active = false;
  bool mic_muted = false;
  bool mute_button_down = false;
  bool audio_pcm_stream_active = false;
  Clock::time_point last_pcm_signal{};
  bool audio_stream_had_pcm = false;
  bool headset_plugged = false;
  bool headset_mic_plugged = false;
  bool waveout_speaker_selected = true;
  bool waveout_active = false;
  std::uint32_t waveout_phase = 0;
  bool audio_queue_empty_reported = false;
  bool audio_underflow_reported = false;
};

std::array<int, VDS_AUDIO_CHANNELS>
pcm_channel_peaks(std::span<const std::uint8_t> payload) {
  std::array<int, VDS_AUDIO_CHANNELS> peaks{};
  constexpr std::size_t frame_size = VDS_AUDIO_CHANNELS * sizeof(std::int16_t);
  const std::size_t frames = payload.size() / frame_size;
  for (std::size_t frame = 0; frame < frames; ++frame) {
    const std::uint8_t *base = payload.data() + frame * frame_size;
    for (std::size_t channel = 0; channel < VDS_AUDIO_CHANNELS; ++channel) {
      const auto low =
          static_cast<std::uint16_t>(base[channel * sizeof(std::int16_t)]);
      const auto high =
          static_cast<std::uint16_t>(base[channel * sizeof(std::int16_t) + 1])
          << 8;
      const auto sample = static_cast<std::int16_t>(low | high);
      const int value =
          sample < 0 ? -static_cast<int>(sample) : static_cast<int>(sample);
      peaks[channel] = std::max(peaks[channel], value);
    }
  }
  return peaks;
}

bool input_controls_changed(const vds::UsbInputReport &left,
                            const vds::UsbInputReport &right) {
  for (std::size_t index = 1; index <= 10; ++index) {
    if (left[index] != right[index]) {
      return true;
    }
  }
  return false;
}

std::string input_report_summary(const vds::UsbInputReport &report) {
  return "lx=" + std::to_string(report[1]) +
         " ly=" + std::to_string(report[2]) +
         " rx=" + std::to_string(report[3]) +
         " ry=" + std::to_string(report[4]) +
         " l2=" + std::to_string(report[5]) +
         " r2=" + std::to_string(report[6]) +
         " seq=" + std::to_string(report[7]) + " b0=" + hex_u8(report[8]) +
         " b1=" + hex_u8(report[9]) + " b2=" + hex_u8(report[10]);
}

void cache_feature_report(BridgeState &state,
                          std::span<const std::uint8_t> report) {
  if (report.empty()) {
    return;
  }

  std::lock_guard guard(state.mutex);
  state.feature_cache[report[0]].assign(report.begin(), report.end());
  state.feature_cached[report[0]] = true;
}

std::optional<std::vector<std::uint8_t>>
cached_feature_report(BridgeState &state, std::uint8_t report_id) {
  std::lock_guard guard(state.mutex);
  if (!state.feature_cached[report_id]) {
    return std::nullopt;
  }
  return state.feature_cache[report_id];
}

// The microphone needs at least vds's 64-sample buffer; otherwise the tuned one.
std::uint8_t mic_buffer_length(const BridgeState &state) {
  return std::max(state.buffer_tuner.length(), vds::kBtDefaultAudioBufferLength);
}

// After this many speaker-silent packets (~107 ms) audio goes as 0x33.
constexpr std::uint32_t kHapticsOnlyAfterSilentPackets = 10;

// Builds one audio report into `packet` and returns its size: 0x33 (haptics
// and state, no speaker block, about half the airtime) while the speaker has
// been quiet for a while and the microphone is closed, else 0x36. The pad's
// buffer length comes from the tuner. Called with state.mutex held.
std::size_t build_audio_packet(BridgeState &state, vds::BtReport &packet,
                               const vds::AudioChunk &chunk,
                               const vds::DsState &packet_state,
                               bool route_headset, bool count_silence) {
  if (count_silence) {
    state.silent_speaker_packets =
        chunk.has_speaker_signal
            ? 0
            : std::min(state.silent_speaker_packets + 1,
                       kHapticsOnlyAfterSilentPackets);
  }
  const bool mic_open = state.audio_in_stream_active;
  state.haptics_builder.set_buffer_length(
      mic_open ? mic_buffer_length(state) : state.buffer_tuner.length());
  const bool haptics_only =
      !mic_open && !state.waveout_active && !chunk.has_speaker_signal &&
      state.silent_speaker_packets >= kHapticsOnlyAfterSilentPackets;
  if (!haptics_only) {
    packet = state.haptics_builder.build_packet(
        chunk.haptics, chunk.speaker, packet_state, true, route_headset);
    return packet.size();
  }
  const auto light = state.haptics_builder.build_haptics_only_packet(
      chunk.haptics, packet_state, true);
  packet.fill(0);
  std::copy(light.begin(), light.end(), packet.begin());
  return light.size();
}

bool try_send_bt_output_report(BluetoothTransport &bluetooth,
                               std::span<const std::uint8_t> report,
                               vds::Logger &logger, std::mutex &bluetooth_mutex,
                               std::string_view label) {
  const auto start = Clock::now();
  bool sent = false;
  try {
    std::lock_guard guard(bluetooth_mutex);
    const std::vector<std::uint8_t> packet = hidp_output_packet(report);
    if (label == "audio") {
      sent = bluetooth.try_write_interrupt_packet(packet);
    } else {
      bluetooth.write_interrupt_packet(packet);
      sent = true;
    }
  } catch (const BluetoothTransportError &) {
    throw; // The link failed: the session restarts (run_bridge_session).
  } catch (const std::exception &error) {
    logger.log(vds::LogScope::Usb, vds::LogLevel::Warn,
               std::string(label) + " output report ignored: " + error.what());
    return false;
  }

  const auto duration = Clock::now() - start;
  if (duration >= kAudioWriteSlowWarn) {
    logger.log(vds::LogScope::Output, vds::LogLevel::Warn,
               std::string(label) + " output write slow us=" +
                   std::to_string(duration_us(duration)));
  }
  return sent;
}

// Overlay diagnostics on a copy. USB writes still update the game's state
// during a test, so leaving it restores even changes made mid-effect.
vds::DsState output_snapshot(const BridgeState &state) {
  auto route = state.output_state;
  if (pad_test::audio(state.effect)) route.set_audio_out_stream_active(true, false);
  auto data = route.state();
  dualsense_effects::applyOverlayToDsState(
      std::span<uint8_t, 47>(data.data(), 47), state.overlay,
      state.game_owns_led, state.game_owns_player_leds,
      state.release_dsx_triggers);
  if (pad_test::audio(state.effect)) {
    data[0] &= 0xfc; // PCM haptics, no compatibility rumble.
    data[2] = data[3] = 0;
    data[5] = 0x60;
    data[38] &= 0xfb;
    data[9] &= 0x1f; // Clear speaker, headphone and haptics mute bits.
  }
  if (state.effect >= pad_test::resistance || state.release_triggers) {
    for (int offset : {10, 21}) {
      const int flag = offset == 10 ? 4 : 8;
      if (state.effect < pad_test::resistance && (data[0] & flag) && data[offset]) continue;
      const auto bytes = pad_test::trigger(state.effect);
      data[0] |= flag;
      std::copy(bytes.begin(), bytes.end(), data.begin() + offset);
    }
  }
  return data;
}

void send_bt_state_if_changed(BluetoothTransport &bluetooth, BridgeState &state,
                              vds::Logger &logger,
                              std::mutex &bluetooth_mutex) {
  // The snapshot and its write are one step under the Bluetooth lock, and only
  // the state that went out is remembered: a failed write is retried, and a
  // newer state is never taken as sent. A gain change resends the motors.
  std::lock_guard output_guard(bluetooth_mutex);
  vds::DsState snapshot{};
  vds::BtStateReport report{};
  const int gain = rumble_gain_percent.load();
  {
    std::lock_guard guard(state.mutex);
    snapshot = output_snapshot(state);
    if (state.have_last_sent_state && state.last_sent_state == snapshot &&
        state.sent_rumble_gain == gain) {
      return;
    }
    report = state.output_state.build_bt_state_report();
    std::copy_n(snapshot.begin(), VDS_SET_STATE_SIZE, report.begin() + 3);
    vds::fill_output_report_checksum(report);
  }
  try {
    bluetooth.write_interrupt_packet(hidp_output_packet(report));
  } catch (const BluetoothTransportError &) {
    throw;
  } catch (const std::exception &error) {
    logger.log(vds::LogScope::Output, vds::LogLevel::Warn,
               std::string("state write failed, kept for retry: ") +
                   error.what());
    return;
  }
  std::lock_guard guard(state.mutex);
  if (state.effect < pad_test::resistance && output_snapshot(state) == snapshot) {
    state.release_triggers = false;
    state.release_dsx_triggers = false;
  }
  state.last_sent_state = snapshot;
  state.sent_rumble_gain = gain;
  state.have_last_sent_state = true;
}

void request_bridge_restart(VirtualDevice virtual_device,
                            BluetoothTransport *bluetooth,
                            std::atomic_bool &bridge_restart_requested) {
  if (bridge_restart_requested.exchange(true)) {
    return;
  }
  virtual_cancel(virtual_device);
  if (bluetooth != nullptr) {
    bluetooth->cancel();
  }
}

void handle_virtual_frame(VirtualDevice virtual_device, BluetoothTransport &bluetooth,
                          BridgeState &state, const Frame &frame,
                          vds::Logger &logger, std::mutex &bluetooth_mutex,
                          std::atomic_bool &bridge_restart_requested) {
  if (frame.header.type == VDS_FRAME_USB_INTERFACE) {
    if (frame.payload.size() != sizeof(vds_usb_interface_event)) {
      logger.log(vds::LogScope::Usb, vds::LogLevel::Warn,
                 "malformed USB interface frame length=" +
                     std::to_string(frame.payload.size()));
      return;
    }

    vds_usb_interface_event event{};
    std::memcpy(&event, frame.payload.data(), sizeof(event));
    if (event.interface_type == VDS_USB_INTERFACE_AUDIO_OUT) {
      {
        std::lock_guard guard(state.mutex);
        const bool active = event.altsetting != 0;
        if (active) {
          state.waveout_active = false;
        }
        state.output_state.set_audio_out_stream_active(
            active || state.waveout_active, state.headset_plugged);
        state.audio_out_stream_active = active;
        state.audio_pcm_stream_active = false;
        state.audio_stream_had_pcm = false;
        state.audio_jitter_buffering = active;
        state.audio_jitter_buffer_start = {};
        state.audio_queue_empty_since = {};
        state.audio_queue_drained_time = {};
        state.have_last_audio_send_time = false;
        state.last_audio_usb_frame_time = {};
        state.audio_last_flush_time = {};
        state.audio_last_summary_time = {};
        state.last_audio_chunk.reset();
        state.audio_usb_max_gap = {};
        state.audio_send_max_gap = {};
        state.audio_underflow_max_gap = {};
        state.audio_flush_max_gap = {};
        state.audio_usb_gap_warn_count = 0;
        state.audio_send_gap_warn_count = 0;
        state.audio_flush_gap_warn_count = 0;
        state.audio_low_watermark_pace_count = 0;
        state.audio_last_summary_usb_frame_count = 0;
        state.audio_last_summary_sent_count = 0;
        state.audio_last_summary_concealed_count = 0;
        state.audio_last_summary_keepalive_sent_count = 0;
        state.audio_last_summary_dropped_count = 0;
        state.audio_last_summary_blocked_count = 0;
        state.audio_last_summary_underflow_count = 0;
        state.audio_last_summary_usb_gap_warn_count = 0;
        state.audio_last_summary_send_gap_warn_count = 0;
        state.audio_last_summary_flush_gap_warn_count = 0;
        state.audio_last_summary_low_watermark_pace_count = 0;
        state.audio_haptics_sent_seen = false;
        state.audio_queue_empty_reported = false;
        state.audio_underflow_reported = false;
        state.pending_audio_chunks.clear();
        state.next_haptics_send_time = {};
        if (active) {
          state.extractor = vds::PcmAudioExtractor{kBridgePcmWindowFrames};
        }
        if (!active) {
          state.audio_queue_empty_since = {};
          state.audio_queue_drained_time = {};
        }
      }
      logger.log(vds::LogScope::Output, vds::LogLevel::Info,
                 "audio out interface altsetting=" +
                     std::to_string(event.altsetting));
      if (event.altsetting != 0) {
        (void)bluetooth.take_output_diagnostics(true);
      }
      send_bt_state_if_changed(bluetooth, state, logger, bluetooth_mutex);
    } else if (event.interface_type == VDS_USB_INTERFACE_AUDIO_IN) {
      std::lock_guard guard(state.mutex);
      state.usb_capture_requested = event.altsetting != 0;
    }
    return;
  }

  if (frame.header.type == VDS_FRAME_USB_HID_OUT) {
    bool applied = false;
    {
      std::lock_guard guard(state.mutex);
      applied = state.output_state.apply_usb_output_report(frame.payload);
      if (applied && frame.payload.size() >= 3 && frame.payload[0] == VDS_USB_OUTPUT_REPORT_ID) {
        if (frame.payload[2] & 0x04) state.game_owns_led = true;
        if (frame.payload[2] & 0x10) state.game_owns_player_leds = true;
      }
      if (applied && (state.audio_out_stream_active || state.waveout_active)) {
        state.output_state.set_audio_out_stream_active(
            true, state.waveout_active ? !state.waveout_speaker_selected
                                       : state.headset_plugged);
      }
    }
    std::string message =
        "hid out length=" + std::to_string(frame.payload.size()) +
        " applied=" + (applied ? "yes" : "no");
    if (!frame.payload.empty()) {
      message += " report_id=" + std::to_string(frame.payload[0]);
    }
    logger.log(vds::LogScope::Usb, vds::LogLevel::Info, message);
    if (applied) {
      send_bt_state_if_changed(bluetooth, state, logger, bluetooth_mutex);
    }
    return;
  }

  if (frame.header.type == VDS_FRAME_USB_FEATURE_GET) {
    if (frame.payload.empty()) {
      return;
    }
    const std::uint8_t report_id = frame.payload[0];
    if (const auto cached = cached_feature_report(state, report_id)) {
      virtual_write_frame(virtual_device, VDS_FRAME_USB_FEATURE_REPLY, *cached);
      logger.log(vds::LogScope::Usb, vds::LogLevel::Info,
                 "feature get report_id=" + std::to_string(report_id) +
                     " cache=hit bluetooth_forward=no");
      return;
    }

    try {
      std::optional<std::vector<std::uint8_t>> report;
      {
        std::lock_guard guard(bluetooth_mutex);
        report = bluetooth.read_feature_report(report_id);
      }
      if (report) {
        cache_feature_report(state, *report);
        virtual_write_frame(virtual_device, VDS_FRAME_USB_FEATURE_REPLY, *report);
      }
      logger.log(
          vds::LogScope::Usb, vds::LogLevel::Info,
          "feature get report_id=" + std::to_string(report_id) +
              " cache=miss bluetooth_forward=" + (report ? "yes" : "no"));
    } catch (const std::exception &error) {
      logger.log(vds::LogScope::Usb, vds::LogLevel::Warn,
                 "feature get report_id=" + std::to_string(report_id) +
                     " failed: " + error.what());
    }
    return;
  }

  if (frame.header.type == VDS_FRAME_USB_FEATURE_SET) {
    std::string message =
        "feature set length=" + std::to_string(frame.payload.size());
    if (!frame.payload.empty()) {
      message += " report_id=" + std::to_string(frame.payload[0]);
    }
    logger.log(vds::LogScope::Usb, vds::LogLevel::Info, message);
    if (frame.payload.empty() || frame.payload[0] == 0) {
      logger.log(vds::LogScope::Usb, vds::LogLevel::Warn,
                 "ignoring malformed feature set report");
      return;
    }
    const std::uint8_t report_id = frame.payload[0];
    bool synthetic_test_command = false;

    if (frame.payload.size() >= 3 && report_id == kTestCommandReportId) {
      std::size_t command_offset = 1;
      if (frame.payload.size() > command_offset &&
          frame.payload[command_offset] == kTestCommandReportId) {
        ++command_offset;
      }
      if (frame.payload.size() > command_offset + 1) {
        const std::uint8_t command_device = frame.payload[command_offset];
        const std::uint8_t command_action = frame.payload[command_offset + 1];
        const std::size_t command_data_offset = command_offset + 2;
        synthetic_test_command = true;

        std::array<std::uint8_t, VDS_USB_INPUT_REPORT_SIZE> test_result{};
        test_result[0] = kTestCommandResultReportId;
        test_result[1] = command_device;
        test_result[2] = command_action;
        test_result[3] = kTestCommandCompleteStatus;
        cache_feature_report(state, test_result);
        logger.log(
            vds::LogScope::Usb, vds::LogLevel::Info,
            "WebHID test command device=" + std::to_string(command_device) +
                " action=" + std::to_string(command_action));

        bool update_bt_state = false;
        std::string waveout_message;
        {
          std::lock_guard guard(state.mutex);
          if (command_device == kTestCommandAudioDevice &&
              command_action == kTestCommandWaveoutPrepare) {
            state.waveout_speaker_selected =
                frame.payload.size() > command_data_offset + 2 &&
                frame.payload[command_data_offset + 2] ==
                    kTestCommandSpeakerParam;
            waveout_message =
                std::string("WebHID waveout target=") +
                (state.waveout_speaker_selected ? "speaker" : "headphone");
          } else if (command_device == kTestCommandAudioDevice &&
                     command_action == kTestCommandWaveoutControl &&
                     frame.payload.size() > command_data_offset) {
            const bool enable = frame.payload[command_data_offset] != 0;
            state.waveout_active = enable;
            state.waveout_phase = 0;
            state.waveout_extractor =
                vds::PcmAudioExtractor{kBridgePcmWindowFrames};
            state.output_state.set_audio_out_stream_active(
                enable, !state.waveout_speaker_selected);
            state.audio_out_stream_active = enable;
            state.audio_pcm_stream_active = enable;
            state.audio_jitter_buffering = enable;
            state.audio_queue_empty_since = {};
            state.audio_queue_drained_time = {};
            state.have_last_audio_send_time = false;
            state.last_audio_chunk.reset();
            if (!enable) {
              state.pending_audio_chunks.clear();
            }
            update_bt_state = true;
            waveout_message =
                std::string("WebHID waveout ") + (enable ? "on" : "off") +
                " target=" +
                (state.waveout_speaker_selected ? "speaker" : "headphone") +
                " synthesized=" + (enable ? "yes" : "no");
          }
        }
        if (!waveout_message.empty()) {
          logger.log(vds::LogScope::Output, vds::LogLevel::Info,
                     waveout_message);
        }
        if (update_bt_state) {
          send_bt_state_if_changed(bluetooth, state, logger, bluetooth_mutex);
        }
      }
    }

    if (synthetic_test_command) {
      logger.log(vds::LogScope::Usb, vds::LogLevel::Info,
                 "feature set report_id=" + std::to_string(report_id) +
                     " bluetooth_forward=no reason=synthetic_webhid_test");
      return;
    }

    try {
      std::lock_guard guard(bluetooth_mutex);
      bluetooth.write_feature_report(frame.payload);
      logger.log(vds::LogScope::Usb, vds::LogLevel::Info,
                 "feature set report_id=" + std::to_string(report_id) +
                     " bluetooth_forward=yes");
    } catch (const std::exception &error) {
      logger.log(vds::LogScope::Usb, vds::LogLevel::Warn,
                 "feature set report_id=" + std::to_string(report_id) +
                     " failed: " + error.what());
    }
    return;
  }

  if (frame.header.type != VDS_FRAME_USB_AUDIO_OUT) {
    return;
  }

  const auto audio_start = Clock::now();
  const auto peaks = pcm_channel_peaks(frame.payload);
  // Windows may select the virtual USB endpoint for ordinary desktop audio.
  // With the speaker off, +/-1 dither on the actuator channels must not start
  // a continuous BT stream. Let a short silent tail finish a real effect.
  {
    std::lock_guard guard(state.mutex);
    if (pad_test::audio(state.effect)) return;
    if (peaks[2] > 1 || peaks[3] > 1 ||
        (g_speaker_enabled.load() && g_speaker_volume.load() > 0 &&
         (peaks[0] > 1 || peaks[1] > 1))) {
      state.last_pcm_signal = audio_start;
    } else if (!state.audio_in_stream_active &&
               audio_start - state.last_pcm_signal > std::chrono::milliseconds(60)) {
      return;
    }
  }
  std::size_t queued_chunks = 0;
  std::size_t dropped_chunks = 0;
  std::size_t pending_chunks = 0;
  std::uint64_t audio_frame_count = 0;
  std::uint64_t dropped_total = 0;
  std::uint64_t underflow_refill_count = 0;
  Clock::duration underflow_refill_gap{};
  Clock::duration underflow_refill_max_gap{};
  bool haptics_nonzero_first_seen = false;
  bool audio_route_activated = false;
  bool underflow_refilled = false;
  bool log_dropped_summary = false;
  bool audio_pcm_stream_started = false;
  const auto extract_start = Clock::now();
  std::vector<vds::AudioChunk> chunks;
  {
    std::lock_guard guard(state.mutex);
    const bool reset_audio_route =
        !state.audio_out_stream_active || state.waveout_active;
    if (reset_audio_route) {
      state.waveout_active = false;
      state.output_state.set_audio_out_stream_active(true,
                                                     state.headset_plugged);
      state.audio_out_stream_active = true;
      state.audio_pcm_stream_active = false;
      state.audio_stream_had_pcm = false;
      state.audio_jitter_buffering = true;
      state.audio_jitter_buffer_start = {};
      state.audio_queue_empty_since = {};
      state.audio_queue_drained_time = {};
      state.have_last_audio_send_time = false;
      state.last_audio_usb_frame_time = {};
      state.audio_last_flush_time = {};
      state.audio_last_summary_time = {};
      state.last_audio_chunk.reset();
      state.audio_usb_max_gap = {};
      state.audio_send_max_gap = {};
      state.audio_underflow_max_gap = {};
      state.audio_flush_max_gap = {};
      state.audio_usb_gap_warn_count = 0;
      state.audio_send_gap_warn_count = 0;
      state.audio_flush_gap_warn_count = 0;
      state.audio_low_watermark_pace_count = 0;
      state.audio_last_summary_usb_frame_count = 0;
      state.audio_last_summary_sent_count = 0;
      state.audio_last_summary_concealed_count = 0;
      state.audio_last_summary_keepalive_sent_count = 0;
      state.audio_last_summary_dropped_count = 0;
      state.audio_last_summary_blocked_count = 0;
      state.audio_last_summary_underflow_count = 0;
      state.audio_last_summary_usb_gap_warn_count = 0;
      state.audio_last_summary_send_gap_warn_count = 0;
      state.audio_last_summary_flush_gap_warn_count = 0;
      state.audio_last_summary_low_watermark_pace_count = 0;
      state.audio_haptics_sent_seen = false;
      state.audio_underflow_reported = false;
      state.pending_audio_chunks.clear();
      state.next_haptics_send_time = {};
      state.extractor = vds::PcmAudioExtractor{kBridgePcmWindowFrames};
      audio_route_activated = true;
    }
    // The arrival rhythm sets how much the send queue buffers (vds PR #20).
    state.playout.observe(audio_start);
    {
      // launchme's speaker setting: off, L/R (channels 0-1 of each 8-byte frame) are silenced and only the
      // haptics channels (2-3) reach the pad; on, L/R are scaled by speaker_volume / 255.
      state.extractor.set_haptics_gain(g_haptics_gain.load());
      const bool speaker = g_speaker_enabled.load();
      const int volume = g_speaker_volume.load();
      if (speaker && volume >= 255) {
        chunks = state.extractor.push_usb_audio(frame.payload);
      } else {
        std::vector<std::uint8_t> pcm_frames(frame.payload.begin(),
                                             frame.payload.end());
        dualsense_bridge_protocol::gateSpeaker(pcm_frames.data(),
                                               pcm_frames.size(), speaker,
                                               volume);
        chunks = state.extractor.push_usb_audio(pcm_frames);
      }
    }
    const auto extract_duration = Clock::now() - extract_start;
    if (!chunks.empty() && !state.audio_pcm_stream_active) {
      state.audio_pcm_stream_active = true;
      state.audio_stream_had_pcm = true;
      state.audio_jitter_buffering = true;
      state.audio_jitter_buffer_start = {};
      state.audio_queue_empty_since = {};
      state.audio_queue_drained_time = {};
      state.have_last_audio_send_time = false;
      state.last_audio_usb_frame_time = {};
      state.audio_last_flush_time = {};
      state.audio_last_summary_time = {};
      state.last_audio_chunk.reset();
      state.audio_usb_max_gap = {};
      state.audio_send_max_gap = {};
      state.audio_underflow_max_gap = {};
      state.audio_flush_max_gap = {};
      state.audio_usb_gap_warn_count = 0;
      state.audio_send_gap_warn_count = 0;
      state.audio_flush_gap_warn_count = 0;
      state.audio_low_watermark_pace_count = 0;
      state.audio_last_summary_usb_frame_count = state.audio_usb_frame_count;
      state.audio_last_summary_sent_count = state.audio_sent_count;
      state.audio_last_summary_concealed_count = state.audio_concealed_count;
      state.audio_last_summary_keepalive_sent_count =
          state.audio_keepalive_sent_count;
      state.audio_last_summary_dropped_count = state.audio_dropped_count;
      state.audio_last_summary_blocked_count = state.audio_blocked_count;
      state.audio_last_summary_underflow_count = state.audio_underflow_count;
      state.audio_last_summary_usb_gap_warn_count = 0;
      state.audio_last_summary_send_gap_warn_count = 0;
      state.audio_last_summary_flush_gap_warn_count = 0;
      state.audio_last_summary_low_watermark_pace_count = 0;
      state.audio_haptics_sent_seen = false;
      state.audio_underflow_reported = false;
      state.pending_audio_chunks.clear();
      state.next_haptics_send_time = {};
      audio_pcm_stream_started = true;
    }
    if (!chunks.empty()) {
      state.audio_stream_had_pcm = true;
    }
    ++state.audio_usb_frame_count;
    audio_frame_count = state.audio_usb_frame_count;
    if (state.last_audio_usb_frame_time != Clock::time_point{}) {
      const auto frame_gap = audio_start - state.last_audio_usb_frame_time;
      state.audio_usb_max_gap = std::max(state.audio_usb_max_gap, frame_gap);
      if (frame_gap >= kAudioSendGapWarn) {
        ++state.audio_usb_gap_warn_count;
      }
    }
    state.last_audio_usb_frame_time = audio_start;
    const bool haptics_nonzero = peaks[2] != 0 || peaks[3] != 0;
    haptics_nonzero_first_seen =
        haptics_nonzero && !state.audio_haptics_nonzero_seen;
    state.audio_haptics_nonzero_seen |= haptics_nonzero;
    if (!chunks.empty() && state.audio_underflow_reported) {
      underflow_refilled = true;
      ++state.audio_underflow_refill_count;
      underflow_refill_count = state.audio_underflow_refill_count;
      if (state.audio_queue_empty_since != Clock::time_point{}) {
        underflow_refill_gap = audio_start - state.audio_queue_empty_since;
        state.audio_underflow_max_gap =
            std::max(state.audio_underflow_max_gap, underflow_refill_gap);
        underflow_refill_max_gap = state.audio_underflow_max_gap;
      }
      state.audio_underflow_reported = false;
    }

    for (auto chunk : chunks) {
      chunk.queued_at = audio_start;
      if (state.pending_audio_chunks.size() >= kMaxPendingAudioChunks) {
        state.pending_audio_chunks.pop_front();
        ++dropped_chunks;
        ++state.audio_dropped_count;
      }
      state.pending_audio_chunks.push_back(chunk);
      state.audio_queue_empty_reported = false;
      state.audio_queue_empty_since = {};
      state.audio_queue_drained_time = {};
      ++queued_chunks;
      ++state.audio_queued_count;
    }
    pending_chunks = state.pending_audio_chunks.size();
    dropped_total = state.audio_dropped_count;
    log_dropped_summary =
        dropped_chunks > 0 &&
        (dropped_total == dropped_chunks || dropped_total % 1000 == 0);

    if (queued_chunks > 0 &&
        (audio_frame_count == 1 || audio_pcm_stream_started ||
         haptics_nonzero_first_seen || log_dropped_summary)) {
      logger.log(vds::LogScope::Output, vds::LogLevel::Info,
                 "audio out frame=" + std::to_string(audio_frame_count) +
                     " bytes=" + std::to_string(frame.payload.size()) +
                     " chunks=" + std::to_string(queued_chunks) +
                     " pending=" + std::to_string(pending_chunks) +
                     " dropped_total=" + std::to_string(dropped_total) +
                     " peak_ch0=" + std::to_string(peaks[0]) +
                     " peak_ch1=" + std::to_string(peaks[1]) +
                     " peak_ch2=" + std::to_string(peaks[2]) +
                     " peak_ch3=" + std::to_string(peaks[3]) + " extract_us=" +
                     std::to_string(duration_us(extract_duration)) +
                     " total_us=" +
                     std::to_string(duration_us(Clock::now() - audio_start)) +
                     " pcm_stream_started=" +
                     (audio_pcm_stream_started ? "yes" : "no"));
    }
  }

  if (log_dropped_summary) {
    logger.log(vds::LogScope::Output, vds::LogLevel::Warn,
               "dropped BT 0x36 audio packets dropped=" +
                   std::to_string(dropped_chunks) +
                   " total=" + std::to_string(dropped_total) +
                   " pending=" + std::to_string(pending_chunks));
  }
  if (underflow_refilled) {
    logger.log(vds::LogScope::Output, vds::LogLevel::Warn,
               "audio packet queue refilled after underflow refill_count=" +
                   std::to_string(underflow_refill_count) + " gap_us=" +
                   std::to_string(duration_us(underflow_refill_gap)) +
                   " max_gap_us=" +
                   std::to_string(duration_us(underflow_refill_max_gap)));
  }
  if (audio_route_activated) {
    (void)bluetooth.take_output_diagnostics(true);
    logger.log(vds::LogScope::Output, vds::LogLevel::Info,
               "audio out stream auto-activated by PCM frame");
    send_bt_state_if_changed(bluetooth, state, logger, bluetooth_mutex);
  }
}

void handle_bluetooth_frame(VirtualDevice virtual_device,
                            BluetoothTransport &bluetooth, BridgeState &state,
                            const Frame &frame, vds::Logger &logger,
                            std::uint32_t trace_flags,
                            std::mutex &bluetooth_mutex) {
  if (frame.header.type == VDS_FRAME_BT_INTERRUPT_PACKET) {
    if (vds::bt_input_payload_type(frame.payload) ==
        vds::BtInputPayloadType::Audio) {
      const bool input_audio_trace =
          trace_enabled(trace_flags, kTraceInputAudio);
      {
        // launchme (an idea from Virmin8's vds fork): mic packets while no
        // game records only take airtime from the haptics, so the pad is told
        // again to close its mic, at most once a second.
        std::optional<vds::BtInitReport> close_again;
        {
          std::lock_guard guard(state.mutex);
          const auto now = Clock::now();
          if (!state.audio_in_stream_active &&
              now - state.last_mic_close_resend >= std::chrono::seconds(1)) {
            state.last_mic_close_resend = now;
            close_again = state.output_state.build_bt_mic_report(
                false, mic_buffer_length(state));
          }
        }
        if (close_again) {
          (void)try_send_bt_output_report(bluetooth, *close_again, logger,
                                          bluetooth_mutex, "mic close");
        }
      }
      std::optional<std::vector<std::uint8_t>> pcm;
      bool decode_failed = false;
      {
        std::lock_guard guard(state.mutex);
        if (!state.audio_in_stream_active || (!g_mic_enabled.load() && state.effect != pad_test::microphone)) return;
        if (const auto opus_payload = vds::bt_mic_opus_payload(frame.payload)) {
          try {
            pcm = state.mic_decoder.decode(*opus_payload);
          } catch (const std::exception &) {
            ++state.mic_input_decode_fail_count;
            decode_failed = true;
          }
        } else {
          ++state.mic_input_decode_fail_count;
          decode_failed = true;
        }
      }

      if (decode_failed) {
        if (input_audio_trace) {
          logger.log(vds::LogScope::InputAudio, vds::LogLevel::Warn,
                     "mic packet decode failed");
        }
        return;
      }
      if (pcm) {
        for (std::size_t offset = 0; offset + 3 < pcm->size();
             offset += 2 * sizeof(std::int16_t)) {
          (*pcm)[offset + 0] = (*pcm)[offset + 2];
          (*pcm)[offset + 1] = (*pcm)[offset + 3];
        }

        std::array<int, 2> pcm_peaks{};
        for (std::size_t offset = 0; offset + 3 < pcm->size();
             offset += 2 * sizeof(std::int16_t)) {
          for (std::size_t channel = 0; channel < pcm_peaks.size(); ++channel) {
            const std::size_t sample_offset =
                offset + channel * sizeof(std::int16_t);
            const auto raw =
                static_cast<std::uint16_t>((*pcm)[sample_offset + 0]) |
                (static_cast<std::uint16_t>((*pcm)[sample_offset + 1]) << 8);
            const auto sample = static_cast<std::int16_t>(raw);
            const int value = static_cast<int>(sample);
            const int magnitude = value < 0 ? -value : value;
            pcm_peaks[channel] = std::max(pcm_peaks[channel], magnitude);
          }
        }

        {
          std::lock_guard guard(state.mutex);
          if (state.effect == pad_test::microphone && !state.mic_muted) {
            int peak = state.test.peak.load();
            while (peak < pcm_peaks[1] && !state.test.peak.compare_exchange_weak(peak, pcm_peaks[1])) {}
          }
          // The local meter alone never opens the PC's capture path.
          if (!state.usb_capture_requested || !g_mic_enabled.load()) return;
        }
        virtual_write_frame(virtual_device, VDS_FRAME_USB_AUDIO_IN, *pcm);
        std::uint64_t forwarded = 0;
        {
          std::lock_guard guard(state.mutex);
          forwarded = ++state.mic_input_forward_count;
        }
        if (input_audio_trace && (forwarded == 1 || forwarded % 1000 == 0)) {
          logger.log(vds::LogScope::InputAudio, vds::LogLevel::Debug,
                     "mic forwarded count=" + std::to_string(forwarded) +
                         " len=" + std::to_string(pcm->size()) +
                         " peak_ch0=" + std::to_string(pcm_peaks[0]) +
                         " peak_ch1=" + std::to_string(pcm_peaks[1]));
        }
      }
      return;
    }

    const auto report = bt_input_to_usb_input(frame.payload);
    if (report) {
      state.test.left = report->at(5);
      state.test.right = report->at(6);
      virtual_write_frame(virtual_device, VDS_FRAME_USB_HID_IN, *report);
      const std::uint8_t headset_status = report->at(kUsbInputHeadsetOffset);
      const bool headset_plugged =
          (headset_status & kUsbInputHeadphonesPluggedMask) != 0;
      const bool headset_mic_plugged =
          (headset_status & kUsbInputMicPluggedMask) != 0;
      const bool mute_button_down = (report->at(kUsbInputMuteButtonOffset) &
                                     kUsbInputMuteButtonMask) != 0;
      bool headset_changed = false;
      bool headset_mic_changed = false;
      bool mic_mute_changed = false;
      bool mic_muted = false;
      bool send_mic_state = false;
      bool output_state_changed = false;
      vds::BtStateReport mic_state_report{};
      vds::BtInitReport mic_close_report{};
      vds::BtInitReport mic_report{};
      std::uint64_t forward_count = 0;
      bool input_changed = false;
      bool send_mic_close = false;
      bool send_mic_open = false;
      {
        std::lock_guard guard(state.mutex);
        forward_count = ++state.usb_input_forward_count;
        input_changed =
            !state.have_last_logged_input_report ||
            input_controls_changed(state.last_logged_input_report, *report);
        if (headset_plugged != state.headset_plugged) {
          state.headset_plugged = headset_plugged;
          headset_changed = true;
          if (state.audio_out_stream_active || state.waveout_active) {
            state.output_state.set_audio_out_stream_active(
                true, state.waveout_active ? !state.waveout_speaker_selected
                                           : state.headset_plugged);
            output_state_changed = true;
          }
        }
        if (headset_mic_plugged != state.headset_mic_plugged) {
          state.headset_mic_plugged = headset_mic_plugged;
          state.output_state.set_headset_mic_plugged(headset_mic_plugged);
          headset_mic_changed = true;
        }
        if (mute_button_down && !state.mute_button_down) {
          state.mic_muted = !state.mic_muted;
          mic_mute_changed = true;
        }
        state.mute_button_down = mute_button_down;
        mic_muted = state.mic_muted;
        send_mic_state = mic_mute_changed ||
                         (headset_mic_changed && state.audio_in_stream_active);
        if (send_mic_state) {
          mic_state_report = state.output_state.build_bt_mic_state_report(
              state.audio_in_stream_active, state.mic_muted);
        }
        if (headset_mic_changed && state.audio_in_stream_active) {
          mic_close_report = state.output_state.build_bt_mic_report(
              false, mic_buffer_length(state));
          mic_report = state.output_state.build_bt_mic_report(
              true, mic_buffer_length(state));
          send_mic_close = true;
          send_mic_open = true;
        }
      }
      if (mic_mute_changed) {
        logger.log(vds::LogScope::InputControl, vds::LogLevel::Info,
                   "mic " + std::string(mic_muted ? "muted" : "unmuted"));
      }
      if (send_mic_state) {
        if (send_mic_close) {
          try_send_bt_output_report(bluetooth, mic_close_report, logger,
                                    bluetooth_mutex, "mic");
        }
        try_send_bt_output_report(bluetooth, mic_state_report, logger,
                                  bluetooth_mutex, "mic state");
      }
      if (send_mic_open) {
        try_send_bt_output_report(bluetooth, mic_report, logger,
                                  bluetooth_mutex, "mic");
      }
      if (headset_changed) {
        logger.log(vds::LogScope::InputControl, vds::LogLevel::Info,
                   "headset " +
                       std::string(headset_plugged ? "plugged" : "unplugged"));
      }
      if (headset_mic_changed) {
        logger.log(vds::LogScope::InputControl, vds::LogLevel::Info,
                   "headset mic " + std::string(headset_mic_plugged
                                                    ? "plugged"
                                                    : "unplugged"));
      }
      if (headset_changed || output_state_changed) {
        send_bt_state_if_changed(bluetooth, state, logger, bluetooth_mutex);
      }
      if (input_changed) {
        std::uint64_t change_count = 0;
        {
          std::lock_guard guard(state.mutex);
          state.last_logged_input_report = *report;
          state.have_last_logged_input_report = true;
          change_count = ++state.usb_input_change_log_count;
        }
        if (change_count == 1 ||
            trace_enabled(trace_flags, kTraceInputControl)) {
          logger.log(vds::LogScope::InputControl, vds::LogLevel::Info,
                     "hid in changed count=" + std::to_string(change_count) +
                         " forwarded=" + std::to_string(forward_count) + " " +
                         input_report_summary(*report));
        }
      }
      if (forward_count == 1 || forward_count % 1024 == 0) {
        logger.log(vds::LogScope::InputControl, vds::LogLevel::Info,
                   std::string("hid in forwarded count=") +
                       std::to_string(forward_count));
      }
    }
    return;
  }

  if (frame.header.type != VDS_FRAME_BT_CONTROL_PACKET) {
    return;
  }

  logger.log(vds::LogScope::Bluetooth, vds::LogLevel::Info,
             "control rx length=" + std::to_string(frame.payload.size()) +
                 " prefix=" + hex_bytes(frame.payload, 8, ':', false));
  const auto report = bt_feature_to_usb_feature_reply(frame.payload);
  if (report) {
    virtual_write_frame(virtual_device, VDS_FRAME_USB_FEATURE_REPLY, *report);
    if (!report->empty()) {
      logger.log(vds::LogScope::Usb, vds::LogLevel::Info,
                 "feature reply report_id=" + std::to_string((*report)[0]) +
                     " length=" + std::to_string(report->size()));
    }
  }
}

void send_initial_bluetooth_reports(BluetoothTransport &bluetooth,
                                    BridgeState &state, vds::Logger &logger,
                                    std::mutex &bluetooth_mutex) {
  logger.log(vds::LogScope::Bluetooth, vds::LogLevel::Info,
             "sending startup Bluetooth output init report");
  try_send_bt_output_report(bluetooth,
                            state.output_state.build_bt_init_report(), logger,
                            bluetooth_mutex, "init");
  {
    std::lock_guard guard(state.mutex);
    state.audio_in_stream_active = false;
    state.mic_decoder = vds::MicAudioDecoder{};
    state.output_state.set_headset_mic_plugged(state.headset_mic_plugged);
    state.have_last_sent_state = false;
  }
  send_bt_state_if_changed(bluetooth, state, logger, bluetooth_mutex);
  logger.log(vds::LogScope::InputAudio, vds::LogLevel::Info,
             "startup mic stream inactive until USB capture opens");
}

void enqueue_waveout_chunk(BridgeState &state) {
  std::lock_guard guard(state.mutex);
  if (!state.waveout_active || !state.pending_audio_chunks.empty()) {
    return;
  }

  std::array<std::uint8_t, kBridgePcmWindowFrames * VDS_AUDIO_CHANNELS *
                               sizeof(std::int16_t)>
      pcm{};
  for (std::size_t frame = 0; frame < kBridgePcmWindowFrames; ++frame) {
    const double angle = kSpeakerWaveoutTwoPi *
                         static_cast<double>(state.waveout_phase) /
                         static_cast<double>(kSpeakerWaveoutPeriodFrames);
    const auto sample = static_cast<std::int16_t>(
        std::sin(angle) * static_cast<double>(kSpeakerWaveoutAmplitude));
    state.waveout_phase =
        (state.waveout_phase + 1) % kSpeakerWaveoutPeriodFrames;

    for (std::size_t channel = 0; channel < vds::kSpeakerChannels; ++channel) {
      const std::size_t offset =
          (frame * VDS_AUDIO_CHANNELS + channel) * sizeof(std::int16_t);
      const auto value = static_cast<std::uint16_t>(sample);
      pcm[offset + 0] = static_cast<std::uint8_t>(value & 0xff);
      pcm[offset + 1] = static_cast<std::uint8_t>((value >> 8) & 0xff);
    }
  }

  const auto chunks = state.waveout_extractor.push_usb_audio(pcm);
  for (auto chunk : chunks) {
    if (state.pending_audio_chunks.size() >= kMaxPendingAudioChunks) {
      break;
    }
    chunk.queued_at = Clock::now();
    state.pending_audio_chunks.push_back(chunk);
  }
}

Clock::duration flush_pending_audio_chunk(BluetoothTransport &bluetooth,
                                          BridgeState &state,
                                          vds::Logger &logger,
                                          std::mutex &bluetooth_mutex) {
  vds::BtReport packet{};
  std::size_t packet_size = packet.size();
  std::size_t pending_after_pop = 0;
  std::uint64_t sent_count = 0;
  std::uint64_t concealed_count = 0;
  std::uint64_t keepalive_sent_count = 0;
  std::uint64_t dropped_count = 0;
  std::uint64_t stale_dropped_count = 0;
  std::uint64_t blocked_count = 0;
  std::size_t stale_dropped_now = 0;
  bool has_signal = false;
  bool has_haptics_signal = false;
  bool have_gap = false;
  bool sending_keepalive = false;
  bool sending_concealment = false;
  bool haptics_sent_first_seen = false;
  bool low_watermark_paced = false;
  bool high_watermark_catchup = false;
  bool have_schedule_late = false;
  bool schedule_reset = false;
  Clock::duration send_interval = kAudioOutputBaseInterval;
  Clock::duration send_gap{};
  Clock::duration schedule_late{};
  Clock::duration next_sleep{};
  Clock::time_point scheduled_send_time{};
  Clock::time_point send_time{};
  vds::AudioChunk sent_audio_chunk{};
  vds::DsState packet_state{};
  bool have_sent_audio_chunk = false;
  bool audio_route_deactivated = false;

  {
    std::lock_guard guard(state.mutex);
    const auto now = Clock::now();
    if (state.pending_audio_chunks.empty()) {
      if (!state.audio_out_stream_active || !state.audio_pcm_stream_active) {
        return kAudioFlushIdleSleep;
      }

      if (state.audio_queue_empty_since == Clock::time_point{}) {
        state.audio_queue_empty_since = now;
      }
      const auto empty_duration = now - state.audio_queue_empty_since;
      if (state.next_haptics_send_time != Clock::time_point{} &&
          now < state.next_haptics_send_time) {
        const auto remaining = state.next_haptics_send_time - now;
        return std::max<Clock::duration>(
            kAudioFlushMinimumSleep,
            std::min<Clock::duration>(kAudioFlushIdleSleep, remaining));
      }
      if (empty_duration < kAudioUnderflowKeepaliveDelay &&
          state.last_audio_chunk) {
        // Refill to the playout target once chunks come back (vds PR #20).
        state.audio_jitter_buffering = true;
        state.audio_jitter_buffer_start = {};
        vds::AudioChunk chunk = *state.last_audio_chunk;
        chunk.haptics.fill(0);
        chunk.has_haptics_signal = false;
        has_signal = chunk.has_signal;
        packet_state = output_snapshot(state);
        packet_size = build_audio_packet(
            state, packet, chunk, packet_state,
            state.waveout_active ? !state.waveout_speaker_selected
                                 : state.headset_plugged,
            false);
        sending_concealment = true;
        scheduled_send_time =
            state.next_haptics_send_time == Clock::time_point{}
                ? now
                : state.next_haptics_send_time;
        send_time = now;
      } else {
        if (empty_duration < kAudioUnderflowKeepaliveDelay) {
          const auto remaining = kAudioUnderflowKeepaliveDelay - empty_duration;
          return std::max<Clock::duration>(
              kAudioFlushMinimumSleep,
              std::min<Clock::duration>(kAudioFlushIdleSleep, remaining));
        }
        if (!state.audio_underflow_reported && state.audio_sent_count != 0) {
          ++state.audio_underflow_count;
          state.audio_underflow_reported = true;
          state.audio_queue_empty_reported = true;
          state.audio_queue_drained_time = state.audio_queue_empty_since;
          logger.log(
              vds::LogScope::Output, vds::LogLevel::Warn,
              "audio packet queue underflow during active stream count=" +
                  std::to_string(state.audio_underflow_count) +
                  " queued=" + std::to_string(state.audio_queued_count) +
                  " sent=" + std::to_string(state.audio_sent_count) +
                  " keepalive_sent=" +
                  std::to_string(state.audio_keepalive_sent_count) +
                  " dropped=" + std::to_string(state.audio_dropped_count) +
                  " stale_dropped=" +
                  std::to_string(state.audio_stale_dropped_count) +
                  " blocked=" + std::to_string(state.audio_blocked_count) +
                  " keepalive_blocked=" +
                  std::to_string(state.audio_keepalive_blocked_count) +
                  " usb_max_gap_us=" +
                  std::to_string(duration_us(state.audio_usb_max_gap)) +
                  " usb_gap_warn=" +
                  std::to_string(state.audio_usb_gap_warn_count) +
                  " send_max_gap_us=" +
                  std::to_string(duration_us(state.audio_send_max_gap)) +
                  " send_gap_warn=" +
                  std::to_string(state.audio_send_gap_warn_count));
          if (auto diagnostics = bluetooth.take_output_diagnostics(true)) {
            logger.log(vds::LogScope::Output, vds::LogLevel::Warn,
                       *diagnostics);
          }
        }
        state.audio_pcm_stream_active = false;
        if (!state.waveout_active) {
          state.output_state.set_audio_out_stream_active(false,
                                                         state.headset_plugged);
          state.audio_out_stream_active = false;
          state.audio_jitter_buffering = false;
          state.audio_queue_empty_since = {};
          state.audio_queue_drained_time = {};
          state.next_haptics_send_time = {};
          state.last_audio_chunk.reset();
          audio_route_deactivated = true;
        }
        state.next_haptics_send_time = {};
        next_sleep = kAudioFlushIdleSleep;
      }
    } else {
      if (state.audio_jitter_buffering) {
        if (state.audio_jitter_buffer_start == Clock::time_point{}) {
          state.audio_jitter_buffer_start = now;
        }
        // Buffer only as much as the measured arrival jitter needs (0-60 ms).
        const auto buffer_age = now - state.audio_jitter_buffer_start;
        const auto buffered =
            state.pending_audio_chunks.size() * kAudioOutputBaseInterval;
        if (buffered < state.playout.target() &&
            buffer_age < state.playout.target()) {
          return std::chrono::milliseconds(1);
        }
        state.audio_jitter_buffering = false;
        state.next_haptics_send_time = now;
      }

      if (state.next_haptics_send_time != Clock::time_point{} &&
          now < state.next_haptics_send_time) {
        const auto remaining = state.next_haptics_send_time - now;
        return std::max<Clock::duration>(
            kAudioFlushMinimumSleep,
            std::min<Clock::duration>(kAudioFlushIdleSleep, remaining));
      }

      // Late chunks are dropped, not played behind the game: more than the
      // playout target allows, or older than it (vds PR #20).
      const auto fresh_limit = state.playout.queue_limit();
      const auto max_age = state.playout.max_age();
      while (state.pending_audio_chunks.size() > fresh_limit ||
             (!state.pending_audio_chunks.empty() &&
              now - state.pending_audio_chunks.front().queued_at > max_age)) {
        state.pending_audio_chunks.pop_front();
        ++state.audio_dropped_count;
        ++state.audio_stale_dropped_count;
        ++stale_dropped_now;
      }
      if (state.pending_audio_chunks.empty()) {
        return kAudioFlushIdleSleep;
      }
      // Claimed here: once the lock is released the producer may drop the
      // queue's front, which must not be taken out a second time after send.
      const vds::AudioChunk chunk = state.pending_audio_chunks.front();
      state.pending_audio_chunks.pop_front();
      has_signal = chunk.has_signal;
      has_haptics_signal = chunk.has_haptics_signal;
      const bool route_headset = state.waveout_active
                                     ? !state.waveout_speaker_selected
                                     : state.headset_plugged;
      packet_state = output_snapshot(state);
      packet_size = build_audio_packet(state, packet, chunk, packet_state,
                                       route_headset, true);
      sent_audio_chunk = chunk;
      have_sent_audio_chunk = true;
      scheduled_send_time = state.next_haptics_send_time == Clock::time_point{}
                                ? now
                                : state.next_haptics_send_time;
      send_time = now;
      stale_dropped_count = state.audio_stale_dropped_count;
    }
  }

  if (audio_route_deactivated) {
    send_bt_state_if_changed(bluetooth, state, logger, bluetooth_mutex);
    logger.log(vds::LogScope::Output, vds::LogLevel::Info,
               "audio out stream auto-deactivated after PCM drain");
    return next_sleep;
  }

  const auto write_start = Clock::now();
  const bool sent = try_send_bt_output_report(
      bluetooth, std::span<const std::uint8_t>(packet).first(packet_size),
      logger, bluetooth_mutex, "audio");
  const auto write_duration = Clock::now() - write_start;
  if (!sent) {
    std::size_t pending_count = 0;
    {
      std::lock_guard guard(state.mutex);
      if (sending_keepalive) {
        ++state.audio_keepalive_blocked_count;
      } else {
        ++state.audio_blocked_count;
        if (!sending_concealment) {
          ++state.audio_dropped_count;
        }
      }
      blocked_count = state.audio_blocked_count;
      dropped_count = state.audio_dropped_count;
      pending_count = state.pending_audio_chunks.size();
      if (!sending_keepalive) {
        send_interval = audio_output_interval_for_pending(
            pending_count, low_watermark_paced, high_watermark_catchup);
        if (low_watermark_paced) {
          ++state.audio_low_watermark_pace_count;
        }
      }
      // launchme: the next send stays on the timeline, so a send that ran a little late is made up by the
      // next ones instead of slowing the stream below the game's rate for good (the queue would then grow
      // until stale audio is dropped: crackle). Only a stall past kAudioCatchupLimit starts a new timeline.
      // (The idea comes from lordvicky's vds changes; written anew.)
      state.next_haptics_send_time = scheduled_send_time + send_interval;
      if (state.next_haptics_send_time + kAudioCatchupLimit <= send_time) {
        state.next_haptics_send_time = send_time + send_interval;
      }
      stale_dropped_count = state.audio_stale_dropped_count;
    }
    if (blocked_count == 1 || (blocked_count % 1000) == 0) {
      logger.log(vds::LogScope::Output, vds::LogLevel::Warn,
                 "dropped BT 0x36 audio packet after HID queue blocked count=" +
                     std::to_string(blocked_count) +
                     " pending=" + std::to_string(pending_count) +
                     " dropped=" + std::to_string(dropped_count) +
                     " stale_dropped=" + std::to_string(stale_dropped_count));
    }
    return Clock::duration::zero();
  }

  {
    std::lock_guard guard(state.mutex);
    pending_after_pop = state.pending_audio_chunks.size();
    if (pending_after_pop == 0) {
      state.audio_jitter_buffer_start = {};
    }
    // The 0x36 packet carried this state; a newer one is still to be sent.
    state.last_sent_state = packet_state;
    state.sent_rumble_gain = rumble_gain_percent.load();
    state.have_last_sent_state = true;
    if (sending_keepalive) {
      ++state.audio_keepalive_sent_count;
      keepalive_sent_count = state.audio_keepalive_sent_count;
    } else if (sending_concealment) {
      ++state.audio_concealed_count;
      concealed_count = state.audio_concealed_count;
    } else {
      ++state.audio_sent_count;
      if (have_sent_audio_chunk) {
        state.last_audio_chunk = sent_audio_chunk;
      }
      if (has_haptics_signal && !state.audio_haptics_sent_seen) {
        state.audio_haptics_sent_seen = true;
        haptics_sent_first_seen = true;
      }
    }
    sent_count = state.audio_sent_count;
    dropped_count = state.audio_dropped_count;
    stale_dropped_count = state.audio_stale_dropped_count;
    blocked_count = state.audio_blocked_count;
    if (state.have_last_audio_send_time) {
      have_gap = true;
      send_gap = send_time - state.last_audio_send_time;
      state.buffer_tuner.observe(duration_us(send_gap));
      state.audio_send_max_gap = std::max(state.audio_send_max_gap, send_gap);
      if (send_gap >= kAudioSendGapWarn) {
        ++state.audio_send_gap_warn_count;
      }
    }
    state.last_audio_send_time = send_time;
    state.have_last_audio_send_time = true;
    if (scheduled_send_time != Clock::time_point{} &&
        send_time > scheduled_send_time) {
      have_schedule_late = true;
      schedule_late = send_time - scheduled_send_time;
    }
    if (!sending_keepalive && !sending_concealment) {
      send_interval = audio_output_interval_for_pending(
          pending_after_pop, low_watermark_paced, high_watermark_catchup);
      if (low_watermark_paced) {
        ++state.audio_low_watermark_pace_count;
      }
    }
    state.next_haptics_send_time = scheduled_send_time + send_interval;
    if (state.next_haptics_send_time <= send_time) {
      state.next_haptics_send_time = send_time + send_interval;
      schedule_reset = true;
    }
    if (state.next_haptics_send_time > send_time) {
      next_sleep = state.next_haptics_send_time - send_time;
    }
  }

  if (stale_dropped_now > 0 || (have_gap && send_gap >= kAudioSendGapWarn) ||
      write_duration >= kAudioWriteSlowWarn ||
      schedule_late >= kAudioWriteSlowWarn || sent_count == 1 ||
      haptics_sent_first_seen) {
    const bool delayed_send = stale_dropped_now > 0 ||
                              (have_gap && send_gap >= kAudioSendGapWarn) ||
                              write_duration >= kAudioWriteSlowWarn ||
                              schedule_late >= kAudioWriteSlowWarn;
    std::string message =
        std::string(sending_keepalive
                        ? "audio keepalive sent count="
                        : (sending_concealment ? "audio concealment sent count="
                                               : "audio sent count=")) +
        std::to_string(
            sending_keepalive
                ? keepalive_sent_count
                : (sending_concealment ? concealed_count : sent_count)) +
        " pending=" + std::to_string(pending_after_pop) +
        " dropped=" + std::to_string(dropped_count) +
        " stale_dropped_now=" + std::to_string(stale_dropped_now) +
        " stale_dropped=" + std::to_string(stale_dropped_count) +
        " blocked=" + std::to_string(blocked_count) +
        " write_us=" + std::to_string(duration_us(write_duration)) +
        " interval_us=" + std::to_string(duration_us(send_interval)) +
        " next_us=" + std::to_string(duration_us(next_sleep)) +
        " has_signal=" + (has_signal ? "yes" : "no") +
        " has_haptics=" + (has_haptics_signal ? "yes" : "no");
    if (have_schedule_late) {
      message += " due_late_us=" + std::to_string(duration_us(schedule_late));
    }
    if (schedule_reset) {
      message += " schedule_reset=yes";
    }
    if (low_watermark_paced) {
      message += " low_watermark_pace=yes";
    }
    if (high_watermark_catchup) {
      message += " high_watermark_catchup=yes";
    }
    if (have_gap) {
      message += " gap_us=" + std::to_string(duration_us(send_gap));
    }
    logger.log(vds::LogScope::Output,
               delayed_send ? vds::LogLevel::Warn : vds::LogLevel::Info,
               message);
  }
  return Clock::duration::zero();
}

void maybe_log_audio_summary(BluetoothTransport &bluetooth, BridgeState &state,
                             vds::Logger &logger) {
  std::string message;
  bool warn = false;
  {
    std::lock_guard guard(state.mutex);
    const bool have_audio_activity = state.audio_out_stream_active ||
                                     state.audio_pcm_stream_active ||
                                     !state.pending_audio_chunks.empty();
    if (!have_audio_activity) {
      return;
    }

    const auto now = Clock::now();
    if (state.audio_last_summary_time != Clock::time_point{} &&
        now - state.audio_last_summary_time < kAudioSummaryInterval) {
      return;
    }

    const auto interval = state.audio_last_summary_time == Clock::time_point{}
                              ? Clock::duration{}
                              : now - state.audio_last_summary_time;
    const std::uint64_t usb_delta =
        state.audio_usb_frame_count - state.audio_last_summary_usb_frame_count;
    const std::uint64_t sent_delta =
        state.audio_sent_count - state.audio_last_summary_sent_count;
    const std::uint64_t concealed_delta =
        state.audio_concealed_count - state.audio_last_summary_concealed_count;
    const std::uint64_t keepalive_delta =
        state.audio_keepalive_sent_count -
        state.audio_last_summary_keepalive_sent_count;
    const std::uint64_t dropped_delta =
        state.audio_dropped_count - state.audio_last_summary_dropped_count;
    const std::uint64_t blocked_delta =
        state.audio_blocked_count - state.audio_last_summary_blocked_count;
    const std::uint64_t underflow_delta =
        state.audio_underflow_count - state.audio_last_summary_underflow_count;
    const std::uint64_t usb_gap_warn_delta =
        state.audio_usb_gap_warn_count -
        state.audio_last_summary_usb_gap_warn_count;
    const std::uint64_t send_gap_warn_delta =
        state.audio_send_gap_warn_count -
        state.audio_last_summary_send_gap_warn_count;
    const std::uint64_t flush_gap_warn_delta =
        state.audio_flush_gap_warn_count -
        state.audio_last_summary_flush_gap_warn_count;
    const std::uint64_t low_watermark_pace_delta =
        state.audio_low_watermark_pace_count -
        state.audio_last_summary_low_watermark_pace_count;

    warn = dropped_delta != 0 || blocked_delta != 0 || underflow_delta != 0 ||
           usb_gap_warn_delta != 0 || send_gap_warn_delta != 0 ||
           flush_gap_warn_delta != 0;
    message =
        "audio summary interval_us=" + std::to_string(duration_us(interval)) +
        " active=" + (state.audio_out_stream_active ? "yes" : "no") +
        " pcm_active=" + (state.audio_pcm_stream_active ? "yes" : "no") +
        " pending=" + std::to_string(state.pending_audio_chunks.size()) +
        " usb_frames=" + std::to_string(state.audio_usb_frame_count) +
        " usb_delta=" + std::to_string(usb_delta) +
        " sent=" + std::to_string(state.audio_sent_count) +
        " sent_delta=" + std::to_string(sent_delta) +
        " concealed=" + std::to_string(state.audio_concealed_count) +
        " concealed_delta=" + std::to_string(concealed_delta) +
        " keepalive=" + std::to_string(state.audio_keepalive_sent_count) +
        " keepalive_delta=" + std::to_string(keepalive_delta) +
        " dropped=" + std::to_string(state.audio_dropped_count) +
        " dropped_delta=" + std::to_string(dropped_delta) +
        " stale_dropped=" + std::to_string(state.audio_stale_dropped_count) +
        " blocked=" + std::to_string(state.audio_blocked_count) +
        " blocked_delta=" + std::to_string(blocked_delta) +
        " underflow=" + std::to_string(state.audio_underflow_count) +
        " underflow_delta=" + std::to_string(underflow_delta) +
        " usb_max_gap_us=" +
        std::to_string(duration_us(state.audio_usb_max_gap)) +
        " send_max_gap_us=" +
        std::to_string(duration_us(state.audio_send_max_gap)) +
        " flush_max_gap_us=" +
        std::to_string(duration_us(state.audio_flush_max_gap)) +
        " gap_warn_delta_usb=" + std::to_string(usb_gap_warn_delta) +
        " gap_warn_delta_send=" + std::to_string(send_gap_warn_delta) +
        " gap_warn_delta_flush=" + std::to_string(flush_gap_warn_delta) +
        " low_watermark_pace=" +
        std::to_string(state.audio_low_watermark_pace_count) +
        " low_watermark_pace_delta=" + std::to_string(low_watermark_pace_delta);

    state.audio_last_summary_time = now;
    state.audio_last_summary_usb_frame_count = state.audio_usb_frame_count;
    state.audio_last_summary_sent_count = state.audio_sent_count;
    state.audio_last_summary_concealed_count = state.audio_concealed_count;
    state.audio_last_summary_keepalive_sent_count =
        state.audio_keepalive_sent_count;
    state.audio_last_summary_dropped_count = state.audio_dropped_count;
    state.audio_last_summary_blocked_count = state.audio_blocked_count;
    state.audio_last_summary_underflow_count = state.audio_underflow_count;
    state.audio_last_summary_usb_gap_warn_count =
        state.audio_usb_gap_warn_count;
    state.audio_last_summary_send_gap_warn_count =
        state.audio_send_gap_warn_count;
    state.audio_last_summary_flush_gap_warn_count =
        state.audio_flush_gap_warn_count;
    state.audio_last_summary_low_watermark_pace_count =
        state.audio_low_watermark_pace_count;
  }

  logger.log(vds::LogScope::Output,
             warn ? vds::LogLevel::Warn : vds::LogLevel::Info, message);
  if (auto diagnostics = bluetooth.take_output_diagnostics(true)) {
    logger.log(vds::LogScope::Output,
               warn ? vds::LogLevel::Warn : vds::LogLevel::Info, *diagnostics);
  }
}

// Keep one writer for stream transitions. USB capture and the player's permission can change independently.
void sync_microphone(BluetoothTransport &bluetooth, BridgeState &state,
                     vds::Logger &logger, std::mutex &bluetooth_mutex) {
  vds::BtInitReport report{};
  vds::BtStateReport state_report{};
  bool active;
  {
    std::lock_guard guard(state.mutex);
    active = (state.usb_capture_requested && g_mic_enabled.load()) ||
             state.effect == pad_test::microphone;
    if (active == state.audio_in_stream_active) return;
    state.audio_in_stream_active = active;
    state.mic_decoder = vds::MicAudioDecoder{};
    state.output_state.set_headset_mic_plugged(state.headset_mic_plugged);
    report = state.output_state.build_bt_mic_report(active, mic_buffer_length(state));
    state_report = state.output_state.build_bt_mic_state_report(active, state.mic_muted);
  }
  try_send_bt_output_report(bluetooth, state_report, logger, bluetooth_mutex, "mic state");
  try_send_bt_output_report(bluetooth, report, logger, bluetooth_mutex, "mic");
}

#include "bridge_feature_test.inc"

void audio_flush_loop(BluetoothTransport &bluetooth, BridgeState &state,
                      vds::Logger &logger, std::mutex &bluetooth_mutex,
                      std::atomic_bool &bridge_restart_requested) {
  AudioThreadPriorityGuard priority_guard;
  logger.log(vds::LogScope::Output,
             priority_guard.boosted() ? vds::LogLevel::Info
                                      : vds::LogLevel::Warn,
             priority_guard.summary());
  FeaturePlayback playback;
  HighResolutionSleeper sleeper;
  logger.log(vds::LogScope::Output,
             sleeper.active() ? vds::LogLevel::Info : vds::LogLevel::Warn,
             std::string("high resolution audio flush timer ") +
                 (sleeper.active() ? "enabled" : "unavailable"));
  while (!g_stop_requested.load() && !bridge_restart_requested.load()) {
    {
      std::lock_guard guard(state.mutex);
      const auto now = Clock::now();
      if (state.audio_last_flush_time != Clock::time_point{}) {
        const auto flush_gap = now - state.audio_last_flush_time;
        state.audio_flush_max_gap =
            std::max(state.audio_flush_max_gap, flush_gap);
        if (flush_gap >= kAudioSendGapWarn) {
          ++state.audio_flush_gap_warn_count;
        }
      }
      state.audio_last_flush_time = now;
    }
    if (playback.update(bluetooth, state, logger, bluetooth_mutex)) {
      sleeper.sleep_for(std::chrono::milliseconds(1));
      continue;
    }
    enqueue_waveout_chunk(state);
    const auto sleep_duration =
        flush_pending_audio_chunk(bluetooth, state, logger, bluetooth_mutex);
    maybe_log_audio_summary(bluetooth, state, logger);
    sleeper.sleep_for(sleep_duration);
  }
}

void virtual_to_bluetooth_loop(VirtualDevice virtual_device,
                               BluetoothTransport &bluetooth,
                               BridgeState &state, vds::Logger &logger,
                               std::mutex &bluetooth_mutex,
                               std::atomic_bool &bridge_restart_requested) {
  while (!g_stop_requested.load() && !bridge_restart_requested.load()) {
    handle_virtual_frame(virtual_device, bluetooth, state,
                         virtual_read_frame(virtual_device),
                         logger, bluetooth_mutex, bridge_restart_requested);
  }
}

void bluetooth_to_virtual_loop(BluetoothTransport &bluetooth,
                               VirtualDevice virtual_device, BridgeState &state,
                               vds::Logger &logger,
                               std::atomic_bool &bridge_restart_requested,
                               const std::atomic_uint32_t *trace_flags,
                               std::mutex &bluetooth_mutex) {
  while (!g_stop_requested.load() && !bridge_restart_requested.load()) {
    handle_bluetooth_frame(
        virtual_device, bluetooth, state, bluetooth.read_frame(), logger,
        trace_flags == nullptr ? 0 : trace_flags->load(), bluetooth_mutex);
  }
}

// One session once both ends are open: the startup reports, then the virtual-to-Bluetooth, Bluetooth-to-virtual
// and audio loops until one of them ends (or a stop is asked); `on_started` once the virtual pad is up.
void run_bridge_loops(VirtualDevice virtual_device, BluetoothTransport &bluetooth,
                      const std::string &label, vds::Logger &logger,
                      pad_test::Control &test, std::atomic_bool *session_stop_requested,
                      const std::atomic_uint32_t *trace_flags,
                      const std::function<void()> &on_started) {
  BridgeState state(test);
  std::mutex bluetooth_mutex;
  std::atomic_bool bridge_restart_requested = false;
  std::thread stop_monitor;

  if (session_stop_requested != nullptr) {
    stop_monitor = std::thread([&] {
      while (!g_stop_requested.load() && !bridge_restart_requested.load() &&
             !session_stop_requested->load()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
      }
      if (g_stop_requested.load() || session_stop_requested->load()) {
        try {
          test.request = 0;
          set_test_effect(state, pad_test::stop);
          sync_microphone(bluetooth, state, logger, bluetooth_mutex);
          send_bt_state_if_changed(bluetooth, state, logger, bluetooth_mutex);
        } catch (const std::exception &) {} // Pad already gone.
        request_bridge_restart(virtual_device, &bluetooth,
                               bridge_restart_requested);
      }
    });
  }
  auto stop_startup_monitors = [&] {
    bridge_restart_requested = true;
    if (stop_monitor.joinable()) {
      stop_monitor.join();
    }
  };

  try {
    send_initial_bluetooth_reports(bluetooth, state, logger, bluetooth_mutex);
  } catch (...) {
    stop_startup_monitors();
    throw;
  }
  if (bridge_restart_requested.load()) {
    stop_startup_monitors();
    throw std::runtime_error("Bluetooth transport disconnected during startup");
  }

  logger.log(vds::LogScope::Daemon, vds::LogLevel::Info,
             "bridge started virtual=" + label +
                 " bluetooth=" + bluetooth.description());
  if (on_started) {
    on_started();
  }

  std::thread to_bluetooth([&] {
    try {
      virtual_to_bluetooth_loop(virtual_device, bluetooth, state,
                                logger, bluetooth_mutex,
                                bridge_restart_requested);
    } catch (const std::exception &error) {
      if (!g_stop_requested) {
        logger.log(vds::LogScope::Daemon, vds::LogLevel::Error,
                   std::string("virtual-to-bluetooth stopped: ") +
                       error.what());
        request_bridge_restart(virtual_device, &bluetooth,
                               bridge_restart_requested);
      }
    }
  });

  std::thread to_virtual([&] {
    try {
      bluetooth_to_virtual_loop(bluetooth, virtual_device, state,
                                logger, bridge_restart_requested, trace_flags,
                                bluetooth_mutex);
    } catch (const std::exception &error) {
      if (!g_stop_requested) {
        logger.log(vds::LogScope::Daemon, vds::LogLevel::Error,
                   std::string("bluetooth-to-virtual stopped: ") +
                       error.what());
        request_bridge_restart(virtual_device, &bluetooth,
                               bridge_restart_requested);
      }
    }
  });

  std::thread audio_flush([&] {
    try {
      audio_flush_loop(bluetooth, state, logger, bluetooth_mutex,
                       bridge_restart_requested);
    } catch (const std::exception &error) {
      if (!g_stop_requested) {
        logger.log(vds::LogScope::Daemon, vds::LogLevel::Error,
                   std::string("audio flush stopped: ") + error.what());
        request_bridge_restart(virtual_device, &bluetooth,
                               bridge_restart_requested);
      }
    }
  });

  to_bluetooth.join();
  to_virtual.join();
  audio_flush.join();
  bridge_restart_requested = true;
  if (stop_monitor.joinable()) {
    stop_monitor.join();
  }
}

