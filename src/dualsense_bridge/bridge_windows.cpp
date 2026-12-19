// SPDX-License-Identifier: MIT
// Copyright (C) 2026 Jihong Min <hurryman2212@gmail.com>
//
// launchme_dualsense_bridge for Windows. The bridge core (BridgeState, the virtual/Bluetooth/audio loops and
// run_bridge_session) is vds's vdsd.cc (https://github.com/hurryman2212/vds, commit ec53159, MIT, see
// third_party/vds/LICENSE). Changes for launchme: the vds service, control pipe and controller database are
// replaced by bridge_windows_main.inc (every connected Bluetooth DualSense is bridged, launchme talks NDJSON
// over a named pipe); live settings from launchme (speaker, microphone, haptics gain) gate the audio paths;
// run_bridge_session reports when the virtual pad is up. From vds pull request #20 (FriedSnowman, 97d73ac):
// the adaptive playout queue (0-60 ms instead of a fixed ~256 ms prefill), late audio dropped, the chunk being
// sent claimed before the lock is released, a state counted as sent only once its write went out, and
// Bluetooth transport failures restarting the session instead of being ignored. launchme's own, after ideas from
// Virmin8's vds fork: the pad's audio buffer sized to the link (BufferTuner), haptics-only 0x33 reports while the
// speaker is quiet, and the mic close re-sent when the pad streams its mic unasked.

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <ratio>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <windows.h>

#include <mmsystem.h>

#include "bridge_protocol.hpp"
#include "feature_test.hpp"
#include "jsonl.hh"
#include "uapi/vds.h"
#include "unique_handle.hh"
#include "vds/ds5_protocol.h"
#include "vds_bt.hh"
#include "vds_common.hh"
#include "vds_config.hh"
#include "vds_hidhide.hh"
#include "vds_io.hh"
#include "vds_playout.hh"
#include "vds_log.hh"
#include "vds_profile.hh"
#include "vds_protocol.hh"
#include "vds_usbip.hh"
#include "vds_win32.hh"
#include "vdsd_common.hh"

namespace {

using Clock = std::chrono::steady_clock;
using vds::duration_us;
using vds::hex_bytes;
using vds::hex_u8;

constexpr const char *kVirtualPortProviderUnavailableReason =
    "virtual port provider unavailable";
constexpr const char *kWindowsVirtualPortProviderUnavailable =
    "usbip-win2 is not installed or usbip.exe is unavailable";
constexpr const char *kWindowsHidHideProviderUnavailable =
    "HidHide is not installed or HidHideCLI.exe is unavailable";
constexpr DWORD kDeviceShareMode =
    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
constexpr UINT kWindowsTimerResolutionMs = 1;
constexpr const char *kServiceName = "LaunchmeDualSense";
std::atomic_bool g_stop_requested = false;
HANDLE g_stop_event = nullptr;
SERVICE_STATUS_HANDLE g_service_status_handle = nullptr;
SERVICE_STATUS g_service_status{};
DWORD g_service_exit_code = ERROR_SUCCESS;

using vds::win::BluetoothTransport;
using vds::win::describe_bluetooth_lookup;
using vds::win::Frame;
using vds::win::HidBluetoothDevice;
using vds::win::list_bluetooth_controller_devices;
using vds::win::list_hid_bluetooth_devices;
using vds::win::make_hid_bluetooth_transport;
using vds::win::UniqueHandle;
using vds::win::win32_error_message;
using vds::win::BluetoothTransportError;
using vds::win::rumble_gain_percent;

class TimerResolutionGuard {
public:
  explicit TimerResolutionGuard(UINT period_ms) : period_ms_(period_ms) {
    active_ = timeBeginPeriod(period_ms_) == TIMERR_NOERROR;
  }

  ~TimerResolutionGuard() {
    if (active_) {
      timeEndPeriod(period_ms_);
    }
  }

  TimerResolutionGuard(const TimerResolutionGuard &) = delete;
  TimerResolutionGuard &operator=(const TimerResolutionGuard &) = delete;

  bool active() const { return active_; }

private:
  UINT period_ms_ = 0;
  bool active_ = false;
};

class HighResolutionSleeper {
public:
  HighResolutionSleeper() {
    timer_.reset(CreateWaitableTimerExA(nullptr, nullptr,
                                        CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                        TIMER_MODIFY_STATE | SYNCHRONIZE));
    if (!timer_) {
      timer_.reset(CreateWaitableTimerExA(nullptr, nullptr, 0,
                                          TIMER_MODIFY_STATE | SYNCHRONIZE));
    }
  }

  HighResolutionSleeper(const HighResolutionSleeper &) = delete;
  HighResolutionSleeper &operator=(const HighResolutionSleeper &) = delete;

  bool active() const { return static_cast<bool>(timer_); }

  void sleep_for(Clock::duration duration) {
    if (duration <= Clock::duration::zero()) {
      return;
    }
    if (!timer_) {
      std::this_thread::sleep_for(duration);
      return;
    }

    using HundredNanoseconds =
        std::chrono::duration<long long, std::ratio<1, 10000000>>;
    const auto ticks = std::max<long long>(
        1, std::chrono::duration_cast<HundredNanoseconds>(duration).count());
    LARGE_INTEGER due_time{};
    due_time.QuadPart = -ticks;
    if (!SetWaitableTimerEx(timer_.get(), &due_time, 0, nullptr, nullptr,
                            nullptr, 0)) {
      std::this_thread::sleep_for(duration);
      return;
    }

    HANDLE wait_handles[2] = {timer_.get(), g_stop_event};
    const DWORD wait_count = g_stop_event == nullptr ? 1 : 2;
    const DWORD wait_result =
        WaitForMultipleObjects(wait_count, wait_handles, FALSE, INFINITE);
    if (wait_result == WAIT_OBJECT_0 + 1) {
      CancelWaitableTimer(timer_.get());
    }
  }

private:
  UniqueHandle timer_;
};

class AudioThreadPriorityGuard {
public:
  AudioThreadPriorityGuard() {
    previous_priority_ = GetThreadPriority(GetCurrentThread());
    priority_set_ =
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);

    avrt_ = LoadLibraryA("avrt.dll");
    if (!avrt_) {
      return;
    }

    av_revert_ = reinterpret_cast<AvRevertMmThreadCharacteristicsProc>(
        GetProcAddress(avrt_, "AvRevertMmThreadCharacteristics"));
    const auto av_set = reinterpret_cast<AvSetMmThreadCharacteristicsAProc>(
        GetProcAddress(avrt_, "AvSetMmThreadCharacteristicsA"));
    if (av_set == nullptr || av_revert_ == nullptr) {
      return;
    }

    DWORD task_index = 0;
    mmcss_handle_ = av_set("Pro Audio", &task_index);
    if (mmcss_handle_ != nullptr) {
      mmcss_active_ = true;
    }
  }

  ~AudioThreadPriorityGuard() {
    if (mmcss_active_ && av_revert_ != nullptr) {
      av_revert_(mmcss_handle_);
    }
    if (priority_set_ && previous_priority_ != THREAD_PRIORITY_ERROR_RETURN) {
      SetThreadPriority(GetCurrentThread(), previous_priority_);
    }
    if (avrt_ != nullptr) {
      FreeLibrary(avrt_);
    }
  }

  AudioThreadPriorityGuard(const AudioThreadPriorityGuard &) = delete;
  AudioThreadPriorityGuard &
  operator=(const AudioThreadPriorityGuard &) = delete;

  bool boosted() const { return priority_set_ || mmcss_active_; }

  std::string summary() const {
    return "audio flush thread priority priority_set=" +
           std::string(priority_set_ ? "yes" : "no") +
           " mmcss=" + (mmcss_active_ ? "yes" : "no");
  }

private:
  using AvSetMmThreadCharacteristicsAProc = HANDLE(WINAPI *)(LPCSTR, LPDWORD);
  using AvRevertMmThreadCharacteristicsProc = BOOL(WINAPI *)(HANDLE);

  HMODULE avrt_ = nullptr;
  HANDLE mmcss_handle_ = nullptr;
  AvRevertMmThreadCharacteristicsProc av_revert_ = nullptr;
  int previous_priority_ = THREAD_PRIORITY_ERROR_RETURN;
  bool priority_set_ = false;
  bool mmcss_active_ = false;
};

// The virtual pad (usbip-win2) is a named pipe of vds frames.
using VirtualDevice = HANDLE;

vds::win::HandleIoCancellation handle_io_cancellation() {
  return {
      .stop_event = g_stop_event,
      .stop_requested = &g_stop_requested,
      .operation_aborted_is_stop = false,
  };
}

Frame virtual_read_frame(VirtualDevice device) {
  return vds::win::read_handle_frame(device, "virtual", handle_io_cancellation());
}

void virtual_write_frame(VirtualDevice device, std::uint16_t type,
                         std::span<const std::uint8_t> payload) {
  vds::win::write_handle_frame(device, type, payload, "virtual",
                               handle_io_cancellation());
}

void virtual_cancel(VirtualDevice device) {
  if (device != INVALID_HANDLE_VALUE && device != nullptr) {
    CancelIoEx(device, nullptr);
  }
}

#include "bridge_core.inc"

std::optional<HidBluetoothDevice>
find_connected_bluetooth_device(const std::string &address,
                                std::span<const HidBluetoothDevice> devices,
                                std::string *failure_reason = nullptr) {
  for (const auto &device : devices) {
    if (vds::normalize_bluetooth_address(device.address) != address) {
      continue;
    }
    if (device.bluetooth_connected) {
      return device;
    }
    if (failure_reason != nullptr) {
      *failure_reason =
          "Windows Bluetooth reports address=" + address + " connected=no";
    }
    return std::nullopt;
  }

  if (failure_reason != nullptr) {
    *failure_reason = "Windows HID did not report a connected Bluetooth "
                      "device for address=" +
                      address + "; " + describe_bluetooth_lookup(address);
  }
  return std::nullopt;
}

std::optional<HidBluetoothDevice>
find_connected_bluetooth_device(const std::string &address,
                                std::string *failure_reason = nullptr) {
  try {
    return find_connected_bluetooth_device(
        address, list_hid_bluetooth_devices(), failure_reason);
  } catch (const std::exception &error) {
    if (failure_reason != nullptr) {
      *failure_reason =
          std::string("Windows HID query failed: ") + error.what();
    }
    return std::nullopt;
  }
}

std::vector<vds::ControllerTarget> list_windows_controller_targets() {
  std::vector<vds::ControllerTarget> targets;
  for (const auto &device : list_bluetooth_controller_devices()) {
    if (!device.profile_valid || device.address.empty()) {
      continue;
    }
    targets.push_back(vds::ControllerTarget{
        .address = vds::normalize_bluetooth_address(device.address),
        .name = device.name,
        .profile = device.profile == VDS_PROFILE_DSE
                       ? vds::ControllerProfile::Dse
                       : vds::ControllerProfile::Ds5,
        .online = device.bluetooth_connected,
    });
  }
  return targets;
}

bool virtual_port_is_enabled(unsigned port) {
  return port < vds::kMaxPortCount;
}

std::vector<unsigned> enabled_virtual_ports() {
  std::vector<unsigned> ports;
  ports.reserve(vds::kMaxPortCount);
  for (unsigned port = 0; port < vds::kMaxPortCount; ++port) {
    if (virtual_port_is_enabled(port)) {
      ports.push_back(port);
    }
  }
  return ports;
}

bool virtual_port_provider_available() {
  return vds::win::usbip::client_available();
}

bool virtual_port_is_available(unsigned port) {
  return virtual_port_is_enabled(port);
}

std::vector<unsigned> available_virtual_ports() {
  std::vector<unsigned> ports;
  ports.reserve(vds::kMaxPortCount);
  for (unsigned port = 0; port < vds::kMaxPortCount; ++port) {
    if (virtual_port_is_available(port)) {
      ports.push_back(port);
    }
  }
  return ports;
}

bool controller_has_enabled_virtual_port(
    const vds::ControllerConfig &config,
    std::span<const unsigned> enabled_ports) {
  return vds::controller_config_has_candidate_port(config, enabled_ports);
}

BOOL WINAPI console_handler(DWORD type) {
  if (type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT ||
      type == CTRL_CLOSE_EVENT || type == CTRL_SHUTDOWN_EVENT) {
    g_stop_requested = true;
    if (g_stop_event != nullptr) {
      SetEvent(g_stop_event);
    }
    return TRUE;
  }
  return FALSE;
}

void update_service_status(DWORD state, DWORD win32_exit_code = ERROR_SUCCESS,
                           DWORD wait_hint = 0) {
  if (g_service_status_handle == nullptr) {
    return;
  }

  g_service_status.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
  g_service_status.dwCurrentState = state;
  g_service_status.dwControlsAccepted =
      state == SERVICE_RUNNING ? SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN
                               : 0;
  g_service_status.dwWin32ExitCode = win32_exit_code;
  g_service_status.dwServiceSpecificExitCode =
      win32_exit_code == ERROR_SERVICE_SPECIFIC_ERROR ? g_service_exit_code : 0;
  g_service_status.dwCheckPoint =
      state == SERVICE_START_PENDING || state == SERVICE_STOP_PENDING ? 1 : 0;
  g_service_status.dwWaitHint = wait_hint;
  SetServiceStatus(g_service_status_handle, &g_service_status);
}

DWORD WINAPI service_control_handler(DWORD control, DWORD, LPVOID, LPVOID) {
  if (control == SERVICE_CONTROL_STOP || control == SERVICE_CONTROL_SHUTDOWN) {
    g_stop_requested = true;
    if (g_stop_event != nullptr) {
      SetEvent(g_stop_event);
    }
    update_service_status(SERVICE_STOP_PENDING, ERROR_SUCCESS, 5000);
    return ERROR_SUCCESS;
  }
  if (control == SERVICE_CONTROL_INTERROGATE) {
    SetServiceStatus(g_service_status_handle, &g_service_status);
    return ERROR_SUCCESS;
  }
  return ERROR_CALL_NOT_IMPLEMENTED;
}

UniqueHandle open_device(const std::string &path) {
  UniqueHandle handle(CreateFileA(
      path.c_str(), GENERIC_READ | GENERIC_WRITE, kDeviceShareMode, nullptr,
      OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED, nullptr));
  if (!handle) {
    throw std::runtime_error("failed to open " + path + ": " +
                             win32_error_message(GetLastError()));
  }
  return handle;
}


std::uint32_t resolve_virtual_port_profile(const vds::ControllerConfig &config,
                                           vds::Logger &logger) {
  if (config.profile != vds::ControllerProfile::Unspecified) {
    return vds::usb_profile_from_controller_profile(config.profile);
  }

  std::string discovery_error;
  const auto device =
      find_connected_bluetooth_device(config.address, &discovery_error);
  if (!device) {
    if (discovery_error.empty()) {
      discovery_error = "no matching HID device";
    }
    throw std::runtime_error("failed to detect Bluetooth controller profile: " +
                             discovery_error);
  }
  if (!device->profile_valid) {
    throw std::runtime_error("failed to detect Bluetooth controller profile: "
                             "Bluetooth transport did not report DS5/DSE "
                             "profile");
  }
  logger.log(vds::LogScope::Daemon, vds::LogLevel::Info,
             "detected Bluetooth profile=" +
                 vds::usb_profile_name(device->profile));
  return device->profile;
}

// A paired controller can still have a stalled input stream. Require live
// controls before hiding it or attaching USB (including the audio endpoints).
void await_controls(BluetoothTransport &bluetooth, std::atomic_bool *stop) {
  const auto deadline = Clock::now() + std::chrono::seconds(2);
  auto first = Clock::time_point{};
  unsigned count = 0;
  bool requested_full = false;
  while (Clock::now() < deadline && !g_stop_requested && !(stop && stop->load())) {
    const auto frame = bluetooth.read_frame();
    if (frame.header.type != VDS_FRAME_BT_INTERRUPT_PACKET) continue;
    if (!requested_full && frame.payload.size() >= 11 && frame.payload[1] == 1) {
      // Reading calibration switches a newly connected pad to full reports.
      requested_full = true;
      (void)bluetooth.read_feature_report(0x05);
    }
    if (!bt_input_to_usb_input(frame.payload)) continue;
    const auto now = Clock::now();
    if (!count || now - first > std::chrono::milliseconds(150)) {
      first = now;
      count = 0;
    }
    if (++count >= 4 && now - first >= std::chrono::milliseconds(10)) return;
  }
  throw BluetoothTransportError("No stable DualSense control reports over Bluetooth");
}

void run_bridge_session(pad_test::Control &test, const std::string &device_address,
                        const std::string &virtual_device,
                        const vds::ControllerConfig *selected_config,
                        vds::Logger &logger,
                        std::atomic_bool *session_stop_requested = nullptr,
                        const std::atomic_uint32_t *trace_flags = nullptr,
                        const std::function<void()> &on_started = {}) {
  if (selected_config == nullptr) {
    throw std::runtime_error("Windows bridge session requires config");
  }
  const std::uint32_t profile =
      resolve_virtual_port_profile(*selected_config, logger);

  logger.log(vds::LogScope::Daemon, vds::LogLevel::Info,
             "Windows bridge opening virtual=" + virtual_device +
                 " device_address=" + device_address);
  std::string discovery_error;
  const auto device =
      find_connected_bluetooth_device(device_address, &discovery_error);
  if (!device) {
    throw std::runtime_error("failed to open Bluetooth controller: " +
                             discovery_error);
  }
  std::unique_ptr<BluetoothTransport> bluetooth =
      make_hid_bluetooth_transport(device_address);
  await_controls(*bluetooth, session_stop_requested);
  std::unique_ptr<vds::win::hidhide::DeviceGuard> hidden_device =
      vds::win::hidhide::hide_device(device->instance_path, logger);
  std::unique_ptr<vds::win::usbip::VirtualPort> virtual_port =
      vds::win::usbip::open_virtual_port(profile, selected_config->ports[0],
                                         logger);
  UniqueHandle virtual_device_handle = open_device(virtual_port->pipe_path());
  run_bridge_loops(virtual_device_handle.get(), *bluetooth, "Windows " + virtual_device,
                   logger, test, session_stop_requested, trace_flags, on_started);
}

void run_configured_bridge_worker(pad_test::Control &test, vds::ControllerConfig config,
                                  std::string device_address,
                                  vds::Logger &logger,
                                  std::atomic_bool &stop_requested,
                                  std::atomic_bool &done,
                                  std::string &last_error,
                                  const std::atomic_uint32_t &trace_flags,
                                  const std::function<void()> &on_started) {
  try {
    if (config.ports.size() != 1) {
      throw std::runtime_error("bridge worker requires one reserved port");
    }
    const std::string virtual_device =
        vds::win::usbip::endpoint_for_port(config.ports[0]);
    run_bridge_session(test, device_address, virtual_device, &config, logger,
                       &stop_requested, &trace_flags, on_started);
    if (!g_stop_requested && !stop_requested.load()) {
      last_error = "bridge session ended";
      logger.log(vds::LogScope::Daemon, vds::LogLevel::Warn,
                 "Windows bridge worker ended address=" + config.address +
                     ": " + last_error);
    }
  } catch (const std::exception &error) {
    if (!g_stop_requested && !stop_requested.load()) {
      last_error = error.what();
      logger.log(vds::LogScope::Daemon, vds::LogLevel::Error,
                 "Windows bridge worker failed address=" + config.address +
                     ": " + error.what());
    }
  }
  done = true;
}


} // namespace

#include "bridge_windows_main.inc"
