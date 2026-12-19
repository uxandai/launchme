// Included by bridge_core.inc for both transports.
void set_test_effect(BridgeState &state, int effect) {
  std::lock_guard guard(state.mutex);
  if (state.effect == effect) return;
  if (state.effect >= pad_test::resistance) state.release_triggers = true;
  if (pad_test::audio(effect) || pad_test::audio(state.effect)) {
    state.pending_audio_chunks.clear();
    state.last_audio_chunk.reset();
    state.have_last_audio_send_time = false;
    state.next_haptics_send_time = {};
    state.audio_jitter_buffering = true;
    state.audio_jitter_buffer_start = {};
  }
  state.effect = effect;
  state.have_last_sent_state = false;
}

struct FeaturePlayback {
  uint64_t current = 0;
  Clock::time_point deadline{}, next{};
  unsigned frame = 0;
  vds::PcmAudioExtractor extractor{kBridgePcmWindowFrames};

  bool update(BluetoothTransport &bluetooth, BridgeState &state,
              vds::Logger &logger, std::mutex &bluetooth_mutex) {
    const auto now = Clock::now();
    auto request = state.test.request.load();
    if (current && request == current && now >= deadline &&
        state.test.request.compare_exchange_strong(request, 0)) request = 0;
    const int effect = int(request & 255);
    const bool changed = request != current;
    if (changed) {
      current = request;
      set_test_effect(state, effect);
      deadline = now + std::chrono::milliseconds(pad_test::duration(effect));
      next = now;
      frame = 0;
      if (pad_test::audio(effect)) extractor = vds::PcmAudioExtractor{kBridgePcmWindowFrames};
    }
    sync_microphone(bluetooth, state, logger, bluetooth_mutex);
    bool overlay_changed = false;
    if (const uint64_t ver = state.test.overlay_version.load(); ver != state.overlay_version) {
      dualsense_effects::PadOverlay incoming;
      {
        std::lock_guard lock(state.test.overlay_mutex);
        incoming = state.test.overlay;
      }
      const bool reset_game = state.test.reset_game_leds.exchange(false);
      std::lock_guard guard(state.mutex);
      const bool had_triggers = state.overlay.dsx_left_trigger || state.overlay.dsx_right_trigger;
      const bool has_triggers = incoming.dsx_left_trigger || incoming.dsx_right_trigger;
      if (had_triggers && !has_triggers) state.release_dsx_triggers = true;
      if (reset_game) {
        state.game_owns_led = false;
        state.game_owns_player_leds = false;
      }
      state.overlay = incoming;
      state.overlay_version = ver;
      state.have_last_sent_state = false;
      overlay_changed = true;
    }
    if (changed || overlay_changed) send_bt_state_if_changed(bluetooth, state, logger, bluetooth_mutex);
    if (!pad_test::audio(effect)) return false;
    if (now < next || frame >= 192000) return true;
    next = std::max(next, now - kAudioOutputBaseInterval / 2) + kAudioOutputBaseInterval;
    std::array<uint8_t, kBridgePcmWindowFrames * 8> pcm{};
    pad_test::render(pcm, effect, frame);
    frame += kBridgePcmWindowFrames;
    for (const auto &chunk : extractor.push_usb_audio(pcm)) {
      vds::BtReport packet{};
      size_t size;
      {
        std::lock_guard guard(state.mutex);
        if (state.effect != effect) return true;
        size = build_audio_packet(state, packet, chunk, output_snapshot(state), false, true);
      }
      try_send_bt_output_report(bluetooth, std::span<const uint8_t>(packet).first(size),
                                logger, bluetooth_mutex, "audio");
    }
    return true;
  }
};
