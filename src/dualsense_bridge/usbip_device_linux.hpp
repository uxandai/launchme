// SPDX-License-Identifier: MIT
// launchme_dualsense_bridge on Linux: the virtual USB DualSense, served over USB/IP to the kernel's vhci_hcd.
// Derived from vds's Windows USB/IP server (third_party/vds/src/platform/win32/vds_usbip.cc, MIT, Copyright (C)
// 2026 Jihong Min and Antonio); see usbip_device_linux.cpp for what differs.
#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
#include <span>

#include "linux_transport.hpp"

namespace vds {
class Logger;
}

namespace launchme_bridge {

// One end of a stream of vds frames (header + payload), shared by threads: writes are whole frames.
class FrameChannel {
public:
  explicit FrameChannel(int fd) : fd_(fd) {}
  ~FrameChannel();
  FrameChannel(const FrameChannel &) = delete;
  FrameChannel &operator=(const FrameChannel &) = delete;

  Frame read();
  void write(std::uint16_t type, std::span<const std::uint8_t> payload);
  // Wakes a blocked read (it then throws); the descriptor stays open until destruction.
  void shutdown();
  int fd() const { return fd_; }

private:
  int fd_;
  std::mutex write_mutex_;
};

class UsbipDevice {
public:
  // A DualSense (VDS_PROFILE_DS5) or a DualSense Edge (VDS_PROFILE_DSE).
  UsbipDevice(std::uint32_t profile, vds::Logger &logger);
  ~UsbipDevice();
  UsbipDevice(const UsbipDevice &) = delete;
  UsbipDevice &operator=(const UsbipDevice &) = delete;

  // The socket vhci_hcd takes (launchme-dualsense-helper attaches it); close it here once attached.
  int kernel_socket() const;
  void close_kernel_socket();
  // The bridge core's end: USB frames to and from the virtual pad.
  FrameChannel &bridge_channel();
  void start();
  void stop();
  // The kernel has sent a first request (enumeration began).
  bool attached() const;

  struct Impl;

private:
  std::shared_ptr<Impl> impl_;
};

} // namespace launchme_bridge
