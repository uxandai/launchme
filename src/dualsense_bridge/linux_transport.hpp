// SPDX-License-Identifier: MIT
// launchme_dualsense_bridge on Linux: the Bluetooth side of the bridge core (bridge_core.inc), the same contract
// as vds's Windows transport (third_party/vds/src/platform/win32/vds_bt.hh, MIT, Copyright (C) 2026 Jihong Min).
// The pad stays connected to the kernel's Bluetooth HID (hidp + hid-playstation); the bridge reads and writes
// its reports through the pad's hidraw node, which launchme-dualsense-helper opens and hands over.
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "uapi/vds.h"

namespace launchme_bridge {

struct Frame {
  vds_frame_header header{};
  std::vector<std::uint8_t> payload;
};

// The Bluetooth link itself failed: the session restarts with fresh queues.
class BluetoothTransportError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

// Haptics gain in percent, also applied to the classic motors of every 0x31 / 0x36 / 0x33 report.
inline std::atomic<int> rumble_gain_percent{100};

class BluetoothTransport {
public:
  virtual ~BluetoothTransport() = default;
  virtual Frame read_frame() = 0;
  virtual std::optional<std::vector<std::uint8_t>>
  read_feature_report(std::uint8_t report_id) = 0;
  virtual void write_feature_report(std::span<const std::uint8_t> report) = 0;
  virtual void write_interrupt_packet(std::span<const std::uint8_t> packet) = 0;
  virtual bool
  try_write_interrupt_packet(std::span<const std::uint8_t> packet) = 0;
  virtual std::optional<std::string> take_output_diagnostics(bool force) = 0;
  virtual void cancel() = 0;
  virtual std::string description() const = 0;
};

// Takes ownership of `fd` (the pad's hidraw node, read-write).
std::unique_ptr<BluetoothTransport> make_hidraw_transport(int fd,
                                                          std::string label);

} // namespace launchme_bridge
