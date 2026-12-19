// SPDX-License-Identifier: MIT
// Copyright (C) 2026 Jihong Min <hurryman2212@gmail.com>
//
// launchme: a Bluetooth DualSense over Linux's hidraw, for the bridge core. A port of vds's Windows HID transport
// (third_party/vds/src/platform/win32/vds_bt.cc, HidBluetoothTransport, MIT): the same output queue (audio
// reports coalesced to two and dropped when older than 30 ms, the motors scaled by the haptics gain, a failed
// write ends the session), with POSIX reads and writes. hidraw sends a report at exactly the size given, so
// feature reports are sized from the pad's own report descriptor (Windows pads them to the largest).
#include "linux_transport.hpp"

#include <fcntl.h>
#include <linux/hidraw.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>

#include "bridge_protocol.hpp"
#include "vds_protocol.hh"

namespace launchme_bridge {

namespace {

using Clock = std::chrono::steady_clock;

constexpr std::uint8_t kBtHidpInputPrefix = 0xa1;
constexpr std::uint8_t kBtHidpOutputPrefix = VDS_BT_OUTPUT_PREFIX;
constexpr std::size_t kMaxPendingOutputWrites = 64;
constexpr std::size_t kMaxQueuedAudioOutputWrites = 2;
constexpr auto kMaxAudioQueueAge = std::chrono::milliseconds(30);
constexpr int kInputReadStallTimeoutMs = 2000;
constexpr std::size_t kMaxReportBytes = 1024;

bool is_audio_report_id(std::uint8_t id) {
  return id == VDS_BT_HAPTICS_REPORT_ID || id == vds::kBtHapticsOnlyReportId;
}

std::string errno_text(int error) { return std::strerror(error); }

class HidrawTransport final : public BluetoothTransport {
public:
  HidrawTransport(int fd, std::string label)
      : fd_(fd), label_(std::move(label)),
        wake_(eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK)) {
    if (fd_ < 0) {
      throw std::runtime_error("no hidraw node for " + label_);
    }
    if (wake_ < 0) {
      const int error = errno;
      close(fd_);
      throw std::runtime_error("eventfd failed: " + errno_text(error));
    }
    load_report_sizes();
    writer_ = std::thread([this] { output_writer_loop(); });
  }

  ~HidrawTransport() override {
    stop_output_writer();
    close(wake_);
    close(fd_);
  }

  Frame read_frame() override {
    std::array<std::uint8_t, kMaxReportBytes + 1> buffer{};
    for (;;) {
      std::array<pollfd, 2> polls{{{fd_, POLLIN, 0}, {wake_, POLLIN, 0}}};
      const int ready = poll(polls.data(), polls.size(), kInputReadStallTimeoutMs);
      if (ready < 0) {
        if (errno == EINTR) {
          continue;
        }
        throw std::runtime_error("hidraw poll failed: " + errno_text(errno));
      }
      if (cancelled_.load() || (polls[1].revents & POLLIN)) {
        throw std::runtime_error("HID read stopped");
      }
      if (ready == 0) {
        throw std::runtime_error("HID read timed out after " +
                                 std::to_string(kInputReadStallTimeoutMs) +
                                 "ms");
      }
      if (polls[0].revents & (POLLERR | POLLHUP | POLLNVAL)) {
        throw std::runtime_error("hidraw closed (the pad disconnected)");
      }
      const ssize_t got = read(fd_, buffer.data() + 1, kMaxReportBytes);
      if (got < 0) {
        if (errno == EINTR || errno == EAGAIN) {
          continue;
        }
        throw std::runtime_error("hidraw read failed: " + errno_text(errno));
      }
      if (got == 0) {
        throw std::runtime_error("HID read returned zero bytes");
      }
      // The core reads Bluetooth input as HIDP packets: the DATA|INPUT header, then the report.
      buffer[0] = kBtHidpInputPrefix;
      Frame frame;
      frame.header.type = VDS_FRAME_BT_INTERRUPT_PACKET;
      frame.header.length = static_cast<std::uint32_t>(got + 1);
      frame.header.sequence = ++sequence_;
      frame.payload.assign(buffer.begin(), buffer.begin() + got + 1);
      return frame;
    }
  }

  std::optional<std::vector<std::uint8_t>>
  read_feature_report(std::uint8_t report_id) override {
    const std::size_t size =
        feature_sizes_[report_id] != 0 ? feature_sizes_[report_id] : 64;
    std::vector<std::uint8_t> buffer(size);
    buffer[0] = report_id;
    const int got = ioctl(fd_, HIDIOCGFEATURE(buffer.size()), buffer.data());
    if (got < 0) {
      throw std::runtime_error("HIDIOCGFEATURE report=" +
                               std::to_string(report_id) +
                               " failed: " + errno_text(errno));
    }
    // Same shape as Windows: the report at its declared size.
    if (static_cast<std::size_t>(got) < buffer.size()) {
      std::fill(buffer.begin() + got, buffer.end(), 0);
    }
    return buffer;
  }

  void write_feature_report(std::span<const std::uint8_t> report) override {
    if (report.empty()) {
      throw std::runtime_error("empty HID feature report");
    }
    const std::size_t declared = feature_sizes_[report[0]];
    const std::size_t size = declared != 0 ? declared : report.size();
    if (report.size() > size) {
      throw std::runtime_error("HID feature report too large: " +
                               std::to_string(report.size()) + " > " +
                               std::to_string(size));
    }
    std::vector<std::uint8_t> buffer(size);
    std::copy(report.begin(), report.end(), buffer.begin());
    if (buffer.size() >= sizeof(std::uint32_t)) {
      vds::fill_feature_report_checksum(buffer);
    }
    if (ioctl(fd_, HIDIOCSFEATURE(buffer.size()), buffer.data()) < 0) {
      throw std::runtime_error("HIDIOCSFEATURE report=" +
                               std::to_string(buffer[0]) +
                               " failed: " + errno_text(errno));
    }
  }

  void write_interrupt_packet(std::span<const std::uint8_t> packet) override {
    if (!try_write_interrupt_packet(packet)) {
      throw std::runtime_error("HID output queue full");
    }
    wait_for_output_idle();
  }

  bool
  try_write_interrupt_packet(std::span<const std::uint8_t> packet) override {
    if (packet.empty() || packet[0] != kBtHidpOutputPrefix) {
      throw std::runtime_error("unsupported HIDP interrupt packet");
    }
    return enqueue_output_report(packet.subspan(1));
  }

  std::optional<std::string> take_output_diagnostics(bool force) override {
    std::lock_guard guard(output_mutex_);
    if (!output_error_.empty()) {
      throw BluetoothTransportError(output_error_);
    }
    if (!force && !diagnostic_pending_) {
      return std::nullopt;
    }
    if (queued_delta_ == 0 && completed_delta_ == 0 && rejected_delta_ == 0 &&
        coalesced_delta_ == 0) {
      return std::nullopt;
    }
    std::string message =
        "hidraw output writer queued=" + std::to_string(queued_) +
        " completed=" + std::to_string(completed_) +
        " rejected=" + std::to_string(rejected_) +
        " audio_coalesced=" + std::to_string(coalesced_) +
        " queued_delta=" + std::to_string(queued_delta_) +
        " completed_delta=" + std::to_string(completed_delta_) +
        " rejected_delta=" + std::to_string(rejected_delta_) +
        " audio_coalesced_delta=" + std::to_string(coalesced_delta_) +
        " pending=" + std::to_string(output_queue_.size());
    diagnostic_pending_ = false;
    queued_delta_ = completed_delta_ = rejected_delta_ = coalesced_delta_ = 0;
    return message;
  }

  void cancel() override {
    cancelled_ = true;
    const std::uint64_t one = 1;
    (void)!write(wake_, &one, sizeof(one));
    stop_output_writer();
  }

  std::string description() const override { return "hidraw:" + label_; }

private:
  struct QueuedOutputWrite {
    std::vector<std::uint8_t> report;
    Clock::time_point queued_at{};
  };

  void load_report_sizes() {
    int descriptor_size = 0;
    if (ioctl(fd_, HIDIOCGRDESCSIZE, &descriptor_size) < 0 ||
        descriptor_size <= 0) {
      return; // Feature reports then go at the size the core gives.
    }
    hidraw_report_descriptor descriptor{};
    descriptor.size = static_cast<__u32>(
        std::min<int>(descriptor_size, HID_MAX_DESCRIPTOR_SIZE));
    if (ioctl(fd_, HIDIOCGRDESC, &descriptor) < 0) {
      return;
    }
    feature_sizes_ = dualsense_bridge_protocol::hidReportSizes(
        std::span<const std::uint8_t>(descriptor.value, descriptor.size),
        dualsense_bridge_protocol::HidReportKind::feature);
  }

  bool enqueue_output_report(std::span<const std::uint8_t> report) {
    if (report.empty() || report.size() > kMaxReportBytes) {
      throw std::runtime_error("HID output report size " +
                               std::to_string(report.size()));
    }
    QueuedOutputWrite write{{report.begin(), report.end()}, Clock::now()};
    const bool audio = is_audio_report_id(report[0]);
    {
      std::lock_guard guard(output_mutex_);
      if (!output_error_.empty()) {
        throw BluetoothTransportError(output_error_);
      }
      const auto is_queued_audio = [](const QueuedOutputWrite &queued) {
        return is_audio_report_id(queued.report[0]);
      };
      const auto coalesce_oldest_audio = [&] {
        const auto oldest = std::find_if(output_queue_.begin(),
                                         output_queue_.end(), is_queued_audio);
        if (oldest == output_queue_.end()) {
          return false;
        }
        output_queue_.erase(oldest);
        ++coalesced_;
        ++coalesced_delta_;
        diagnostic_pending_ = true;
        return true;
      };
      if (audio) {
        auto queued_audio = static_cast<std::size_t>(std::count_if(
            output_queue_.begin(), output_queue_.end(), is_queued_audio));
        while (queued_audio >= kMaxQueuedAudioOutputWrites &&
               coalesce_oldest_audio()) {
          --queued_audio;
        }
      }
      if (output_queue_.size() >= kMaxPendingOutputWrites &&
          !(audio && coalesce_oldest_audio())) {
        ++rejected_;
        ++rejected_delta_;
        diagnostic_pending_ = true;
        return false;
      }
      output_queue_.push_back(std::move(write));
      ++queued_;
      ++queued_delta_;
      diagnostic_pending_ = true;
    }
    output_cv_.notify_one();
    return true;
  }

  void wait_for_output_idle() {
    std::unique_lock lock(output_mutex_);
    output_cv_.wait(lock, [this] {
      return stop_requested_ || !output_error_.empty() ||
             (output_queue_.empty() && !write_active_);
    });
    if (!output_error_.empty()) {
      throw BluetoothTransportError(output_error_);
    }
  }

  void output_writer_loop() {
    for (;;) {
      QueuedOutputWrite write;
      {
        std::unique_lock lock(output_mutex_);
        output_cv_.wait(lock, [this] {
          return stop_requested_ || !output_queue_.empty();
        });
        if (stop_requested_) {
          return;
        }
        write = std::move(output_queue_.front());
        output_queue_.pop_front();
        if (is_audio_report_id(write.report[0]) &&
            Clock::now() - write.queued_at > kMaxAudioQueueAge) {
          ++coalesced_;
          ++coalesced_delta_;
          diagnostic_pending_ = true;
          output_cv_.notify_all();
          continue;
        }
        write_active_ = true;
      }

      std::string error;
      {
        const auto report = std::span(write.report);
        if (vds::amplify_rumble_report(report, rumble_gain_percent.load())) {
          vds::fill_output_report_checksum(report);
        }
        // hidraw hands the report to hidp, which queues it for the L2CAP interrupt channel: a whole report or
        // an error, never part of one.
        ssize_t written;
        do {
          written = ::write(fd_, write.report.data(), write.report.size());
        } while (written < 0 && errno == EINTR);
        if (written < 0) {
          error = "hidraw write failed: " + errno_text(errno);
        } else if (static_cast<std::size_t>(written) != write.report.size()) {
          error = "short hidraw output report write";
        }
      }

      std::lock_guard guard(output_mutex_);
      write_active_ = false;
      if (!error.empty()) {
        output_error_ = std::move(error);
        diagnostic_pending_ = true;
        output_cv_.notify_all();
        return;
      }
      ++completed_;
      ++completed_delta_;
      diagnostic_pending_ = true;
      output_cv_.notify_all();
    }
  }

  void stop_output_writer() {
    {
      std::lock_guard guard(output_mutex_);
      if (stop_requested_) {
        return;
      }
      stop_requested_ = true;
      output_queue_.clear();
    }
    output_cv_.notify_all();
    if (writer_.joinable()) {
      writer_.join();
    }
  }

  int fd_;
  std::string label_;
  int wake_;
  std::atomic_bool cancelled_{false};
  std::uint64_t sequence_ = 0;
  std::array<std::uint16_t, 256> feature_sizes_{};
  std::mutex output_mutex_;
  std::condition_variable output_cv_;
  std::deque<QueuedOutputWrite> output_queue_;
  std::thread writer_;
  std::string output_error_;
  bool stop_requested_ = false;
  bool write_active_ = false;
  bool diagnostic_pending_ = false;
  std::uint64_t queued_ = 0, completed_ = 0, rejected_ = 0, coalesced_ = 0;
  std::uint64_t queued_delta_ = 0, completed_delta_ = 0, rejected_delta_ = 0,
                coalesced_delta_ = 0;
};

} // namespace

std::unique_ptr<BluetoothTransport> make_hidraw_transport(int fd,
                                                          std::string label) {
  return std::make_unique<HidrawTransport>(fd, std::move(label));
}

} // namespace launchme_bridge
