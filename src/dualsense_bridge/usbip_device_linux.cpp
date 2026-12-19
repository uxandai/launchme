// SPDX-License-Identifier: MIT
// Copyright (C) 2026 Jihong Min <hurryman2212@gmail.com>
// Copyright (C) 2026 Antonio <bleader93@gmail.com>
//
// launchme: the virtual USB DualSense for Linux's vhci_hcd. vds's Windows server (vds_usbip.cc) listens on TCP
// for usbip-win2's client and runs the import handshake; here the bridge makes a socketpair, the privileged helper
// writes one end to vhci_hcd's sysfs attach file and the kernel speaks USB/IP (CMD_SUBMIT / CMD_UNLINK) straight
// away, so only the session part of vds's server remains: descriptors and control requests answered from
// include/vds/ds5_usb.h, HID and audio as vds frames to the bridge core, isochronous completions paced in real
// time. Differences from the Windows server, for Linux's vhci_hcd:
//   - An unlinked URB is answered once: vhci_hcd gives a URB back on RET_UNLINK and treats a later RET_SUBMIT
//     for it as a protocol error that drops the device. A reply still waiting (paced audio, an interrupt IN) is
//     withdrawn and the unlink reports -ECONNRESET; a reply already sent makes the unlink report 0. The reply
//     queue and the socket are locked in one order so the two can never cross.
//   - Interrupt IN requests wait for the pad's next report without holding up the session (vds blocks up to
//     50 ms and then answers empty, which stalls the audio requests queued behind).
//   - GET_STATUS, GET_CONFIGURATION, GET_INTERFACE and SET/CLEAR_FEATURE are answered instead of stalled.
#include "usbip_device_linux.hpp"
#include "bridge_protocol.hpp"

#include <arpa/inet.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "uapi/vds.h"
#include "vds/ds5_usb.h"
#include "vds_log.hh"
#include "vds_protocol.hh"

namespace launchme_bridge {

namespace {

using Clock = std::chrono::steady_clock;
using vds::LogLevel;
using vds::LogScope;

constexpr std::uint32_t kCmdSubmit = 0x00000001;
constexpr std::uint32_t kRetSubmit = 0x00000003;
constexpr std::uint32_t kCmdUnlink = 0x00000002;
constexpr std::uint32_t kRetUnlink = 0x00000004;
constexpr std::uint32_t kDirOut = 0;
constexpr std::uint32_t kDirIn = 1;
constexpr std::size_t kMaxTransferBufferBytes = 1024 * 1024;
constexpr std::int32_t kMaxIsoPackets = 1024;
constexpr std::int32_t kEconnreset = -104;
constexpr std::int32_t kEpipe = -32;
constexpr std::size_t kMaxQueuedHidInput = 4;

constexpr std::size_t kMicBytesPerMs = 192;
constexpr std::size_t kMicPrimeBytes = 40 * kMicBytesPerMs;
constexpr std::size_t kMicMaxBufferBytes = 120 * kMicBytesPerMs;

#pragma pack(push, 1)
struct UsbipHeaderBasic {
  std::uint32_t command;
  std::uint32_t seqnum;
  std::uint32_t devid;
  std::uint32_t direction;
  std::uint32_t ep;
};

struct UsbipCmdSubmit {
  UsbipHeaderBasic base;
  std::uint32_t transfer_flags;
  std::int32_t transfer_buffer_length;
  std::int32_t start_frame;
  std::int32_t number_of_packets;
  std::int32_t interval;
  std::uint8_t setup[8];
};

struct UsbipRetSubmit {
  UsbipHeaderBasic base;
  std::int32_t status;
  std::int32_t actual_length;
  std::int32_t start_frame;
  std::int32_t number_of_packets;
  std::int32_t error_count;
  std::uint8_t padding[8];
};

struct UsbipIsoPacketDescriptor {
  std::uint32_t offset;
  std::uint32_t length;
  std::int32_t actual_length;
  std::int32_t status;
};

struct UsbipRetUnlink {
  UsbipHeaderBasic base;
  std::int32_t status;
  std::uint8_t padding[24];
};
#pragma pack(pop)

static_assert(sizeof(UsbipCmdSubmit) == 48);
static_assert(sizeof(UsbipRetSubmit) == 48);
static_assert(sizeof(UsbipRetUnlink) == 48);

constexpr std::uint8_t kEpAudioOut = VDS_USB_AUDIO_OUT_ENDPOINT & 0x0f;
constexpr std::uint8_t kEpAudioIn = VDS_USB_AUDIO_IN_ENDPOINT & 0x0f;
constexpr std::uint8_t kEpHidIn = VDS_USB_HID_IN_ENDPOINT & 0x0f;
constexpr std::uint8_t kEpHidOut = VDS_USB_HID_OUT_ENDPOINT & 0x0f;

std::uint32_t be32(std::uint32_t value) { return htonl(value); }
std::int32_t be32s(std::int32_t value) {
  return static_cast<std::int32_t>(htonl(static_cast<std::uint32_t>(value)));
}

bool recv_exact(int fd, void *buffer, std::size_t size) {
  auto *data = static_cast<std::uint8_t *>(buffer);
  while (size > 0) {
    const ssize_t got = recv(fd, data, size, 0);
    if (got < 0 && errno == EINTR) {
      continue;
    }
    if (got <= 0) {
      return false;
    }
    data += got;
    size -= static_cast<std::size_t>(got);
  }
  return true;
}

bool send_exact(int fd, const void *buffer, std::size_t size) {
  const auto *data = static_cast<const std::uint8_t *>(buffer);
  while (size > 0) {
    const ssize_t sent = send(fd, data, size, MSG_NOSIGNAL);
    if (sent < 0 && errno == EINTR) {
      continue;
    }
    if (sent <= 0) {
      return false;
    }
    data += sent;
    size -= static_cast<std::size_t>(sent);
  }
  return true;
}

struct ProfileDescriptors {
  std::span<const std::uint8_t> device, config, hid, hid_report;
};

ProfileDescriptors descriptors_for_profile(std::uint32_t profile) {
  if (profile == VDS_PROFILE_DSE) {
    return {vds_dse_usb_device_descriptor, vds_dse_usb_configuration_descriptor,
            vds_dse_usb_hid_descriptor, vds_dse_usb_hid_report_descriptor};
  }
  return {vds_ds5_usb_device_descriptor, vds_ds5_usb_configuration_descriptor,
          vds_ds5_usb_hid_descriptor, vds_ds5_usb_hid_report_descriptor};
}

std::vector<std::uint8_t> string_descriptor(std::string_view text) {
  std::vector<std::uint8_t> bytes{0, 0x03};
  for (const char c : text) {
    bytes.push_back(static_cast<std::uint8_t>(c));
    bytes.push_back(0);
  }
  bytes[0] = static_cast<std::uint8_t>(bytes.size());
  return bytes;
}

} // namespace

// ---- FrameChannel ----

FrameChannel::~FrameChannel() {
  if (fd_ >= 0) {
    close(fd_);
  }
}

Frame FrameChannel::read() {
  Frame frame;
  if (!recv_exact(fd_, &frame.header, sizeof(frame.header))) {
    throw std::runtime_error("virtual frame channel closed");
  }
  if (frame.header.length > VDS_FRAME_MAX_PAYLOAD) {
    throw std::runtime_error("oversized virtual frame length=" +
                             std::to_string(frame.header.length));
  }
  frame.payload.resize(frame.header.length);
  if (!frame.payload.empty() &&
      !recv_exact(fd_, frame.payload.data(), frame.payload.size())) {
    throw std::runtime_error("virtual frame channel closed");
  }
  return frame;
}

void FrameChannel::write(std::uint16_t type,
                         std::span<const std::uint8_t> payload) {
  const std::vector<std::uint8_t> bytes = vds::frame_bytes(type, payload);
  std::lock_guard guard(write_mutex_);
  if (!send_exact(fd_, bytes.data(), bytes.size())) {
    throw std::runtime_error("virtual frame channel closed");
  }
}

void FrameChannel::shutdown() { ::shutdown(fd_, SHUT_RDWR); }

// ---- the device ----

struct UsbipDevice::Impl {
  Impl(std::uint32_t profile_in, vds::Logger &logger_in)
      : profile(profile_in), logger(logger_in),
        descriptors(descriptors_for_profile(profile_in)) {
    int usbip[2];
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, usbip) != 0) {
      throw std::runtime_error("USB/IP socketpair failed: " +
                               std::string(std::strerror(errno)));
    }
    session_socket = usbip[0];
    kernel_socket = usbip[1];
    int frames[2];
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, frames) != 0) {
      close(usbip[0]);
      close(usbip[1]);
      throw std::runtime_error("frame socketpair failed: " +
                               std::string(std::strerror(errno)));
    }
    device_channel = std::make_unique<FrameChannel>(frames[0]);
    bridge_channel = std::make_unique<FrameChannel>(frames[1]);
  }

  ~Impl() {
    stop();
    if (session_socket >= 0) {
      close(session_socket);
    }
    if (kernel_socket >= 0) {
      close(kernel_socket);
    }
  }

  std::uint32_t profile;
  vds::Logger &logger;
  ProfileDescriptors descriptors;
  int session_socket = -1;
  int kernel_socket = -1;
  std::unique_ptr<FrameChannel> device_channel; // The device's end.
  std::unique_ptr<FrameChannel> bridge_channel; // The core's end.
  std::atomic_bool stop_requested{false};
  std::atomic_bool attached{false};
  bool started = false;
  std::thread session_thread, frame_thread, pacer_thread;

  // Replies that wait (paced isochronous completions, interrupt IN requests) and the socket, always locked in
  // this order: pending_mutex, then send_mutex.
  std::mutex pending_mutex;
  std::condition_variable pacer_cv;
  struct PacedReply {
    std::uint32_t seqnum;
    std::vector<std::uint8_t> bytes;
  };
  std::multimap<Clock::time_point, PacedReply> paced;
  Clock::time_point iso_out_next_due{}, iso_in_next_due{};
  struct HidInRequest {
    std::uint32_t seqnum;
    std::size_t length;
  };
  std::deque<HidInRequest> hid_in_requests;
  std::deque<std::vector<std::uint8_t>> hid_in_reports;
  std::mutex send_mutex;

  std::mutex demux_mutex;
  std::condition_variable demux_cv;
  std::deque<Frame> feature_replies;
  std::vector<std::uint8_t> mic_ring;
  bool mic_primed = false;
  bool frames_ended = false;

  std::array<std::uint8_t, 4> alternate_settings{};
  std::atomic<int> speaker_gain_q15{1 << 15};
  std::atomic<int> volume_db256{0};
  std::atomic<bool> muted{false};

  void log(LogLevel level, const std::string &message) {
    try {
      logger.log(LogScope::Usb, level, message);
    } catch (...) {
    }
  }

  void start() {
    if (started) {
      return;
    }
    started = true;
    pacer_thread = std::thread([this] { pacer_loop(); });
    frame_thread = std::thread([this] { frame_loop(); });
    session_thread = std::thread([this] { session_loop(); });
  }

  void stop() {
    if (stop_requested.exchange(true)) {
      return;
    }
    ::shutdown(session_socket, SHUT_RDWR);
    device_channel->shutdown();
    {
      std::lock_guard lock(pending_mutex);
      pacer_cv.notify_all();
    }
    demux_cv.notify_all();
    if (session_thread.joinable()) {
      session_thread.join();
    }
    if (frame_thread.joinable()) {
      frame_thread.join();
    }
    if (pacer_thread.joinable()) {
      pacer_thread.join();
    }
  }

  // ---- sending ----

  static std::vector<std::uint8_t>
  ret_submit_bytes(std::uint32_t seqnum, std::int32_t status,
                   std::span<const std::uint8_t> data,
                   std::uint32_t actual_length, std::int32_t packets,
                   std::span<const UsbipIsoPacketDescriptor> iso) {
    UsbipRetSubmit ret{};
    ret.base.command = be32(kRetSubmit);
    ret.base.seqnum = be32(seqnum);
    ret.status = be32s(status);
    ret.actual_length = be32s(status == 0 ? static_cast<std::int32_t>(actual_length) : 0);
    ret.number_of_packets = be32s(packets);
    std::vector<std::uint8_t> bytes(sizeof(ret) + data.size() +
                                    iso.size_bytes());
    std::memcpy(bytes.data(), &ret, sizeof(ret));
    if (!data.empty()) {
      std::memcpy(bytes.data() + sizeof(ret), data.data(), data.size());
    }
    if (!iso.empty()) {
      std::memcpy(bytes.data() + sizeof(ret) + data.size(), iso.data(),
                  iso.size_bytes());
    }
    return bytes;
  }

  bool send_now(std::span<const std::uint8_t> bytes) {
    std::lock_guard guard(send_mutex);
    return send_exact(session_socket, bytes.data(), bytes.size());
  }

  void pacer_loop() {
    std::unique_lock lock(pending_mutex);
    while (!stop_requested.load()) {
      if (paced.empty()) {
        pacer_cv.wait(lock, [this] { return stop_requested.load() || !paced.empty(); });
        continue;
      }
      const auto first = paced.begin();
      if (Clock::now() < first->first) {
        const auto due = first->first; // An unlink may remove the entry during the wait.
        pacer_cv.wait_until(lock, due);
        continue;
      }
      PacedReply reply = std::move(first->second);
      paced.erase(first);
      // The socket is taken before the queue is let go: an unlink that finds the reply gone then waits until
      // the reply is on the wire, so RET_SUBMIT always precedes its RET_UNLINK.
      std::unique_lock send_lock(send_mutex);
      lock.unlock();
      send_exact(session_socket, reply.bytes.data(), reply.bytes.size());
      send_lock.unlock();
      lock.lock();
    }
  }

  // ---- frames from the bridge core ----

  void frame_loop() {
    for (;;) {
      Frame frame;
      try {
        frame = device_channel->read();
      } catch (...) {
        std::lock_guard lock(demux_mutex);
        frames_ended = true;
        demux_cv.notify_all();
        return;
      }
      switch (frame.header.type) {
      case VDS_FRAME_USB_HID_IN:
        deliver_hid_input(std::move(frame.payload));
        break;
      case VDS_FRAME_USB_FEATURE_REPLY: {
        std::lock_guard lock(demux_mutex);
        feature_replies.push_back(std::move(frame));
        demux_cv.notify_all();
        break;
      }
      case VDS_FRAME_USB_AUDIO_IN: {
        std::lock_guard lock(demux_mutex);
        mic_ring.insert(mic_ring.end(), frame.payload.begin(),
                        frame.payload.end());
        if (mic_ring.size() > kMicMaxBufferBytes) {
          mic_ring.erase(mic_ring.begin(),
                         mic_ring.begin() + static_cast<std::ptrdiff_t>(
                                                mic_ring.size() -
                                                kMicMaxBufferBytes));
        }
        break;
      }
      default:
        break;
      }
    }
  }

  // A pad report answers the oldest waiting interrupt IN request, or waits (the newest few) for the next one.
  void deliver_hid_input(std::vector<std::uint8_t> report) {
    std::unique_lock lock(pending_mutex);
    if (hid_in_requests.empty()) {
      hid_in_reports.push_back(std::move(report));
      while (hid_in_reports.size() > kMaxQueuedHidInput) {
        hid_in_reports.pop_front();
      }
      return;
    }
    const HidInRequest request = hid_in_requests.front();
    hid_in_requests.pop_front();
    if (report.size() > request.length) {
      report.resize(request.length);
    }
    const auto bytes = ret_submit_bytes(request.seqnum, 0, report,
                                        static_cast<std::uint32_t>(report.size()), 0, {});
    std::unique_lock send_lock(send_mutex);
    lock.unlock();
    send_exact(session_socket, bytes.data(), bytes.size());
  }

  std::optional<Frame> wait_for_feature_reply(std::chrono::milliseconds timeout) {
    std::unique_lock lock(demux_mutex);
    demux_cv.wait_for(lock, timeout, [this] {
      return !feature_replies.empty() || frames_ended || stop_requested.load();
    });
    if (feature_replies.empty()) {
      return std::nullopt;
    }
    Frame frame = std::move(feature_replies.front());
    feature_replies.pop_front();
    return frame;
  }

  std::vector<std::uint8_t> take_mic_bytes(std::size_t count) {
    std::lock_guard lock(demux_mutex);
    std::vector<std::uint8_t> out;
    if (!mic_primed) {
      if (mic_ring.size() < kMicPrimeBytes) {
        out.assign(count, 0);
        return out;
      }
      mic_primed = true;
    }
    if (mic_ring.size() >= count) {
      out.assign(mic_ring.begin(),
                 mic_ring.begin() + static_cast<std::ptrdiff_t>(count));
      mic_ring.erase(mic_ring.begin(),
                     mic_ring.begin() + static_cast<std::ptrdiff_t>(count));
      return out;
    }
    out.assign(mic_ring.begin(), mic_ring.end());
    out.resize(count, 0);
    mic_ring.clear();
    mic_primed = false;
    return out;
  }

  void update_speaker_gain() {
    if (muted.load()) {
      speaker_gain_q15 = 0;
      return;
    }
    const double linear = std::clamp(
        std::pow(10.0, static_cast<double>(volume_db256.load()) / 256.0 / 20.0),
        0.0, 1.0);
    speaker_gain_q15 = static_cast<int>(linear * (1 << 15) + 0.5);
  }

  // ---- the kernel's requests ----

  // An ALSA URB can contain several milliseconds of PCM, more than a single vds frame.
  void write_audio(std::span<const std::uint8_t> pcm) {
    while (!pcm.empty()) {
      const auto chunk = pcm.first(std::min<std::size_t>(pcm.size(), VDS_FRAME_MAX_PAYLOAD));
      device_channel->write(VDS_FRAME_USB_AUDIO_OUT, chunk);
      pcm = pcm.subspan(chunk.size());
    }
  }

  void session_loop() {
    log(LogLevel::Info, "USB/IP session waiting for vhci_hcd");
    while (!stop_requested.load()) {
      UsbipCmdSubmit cmd{};
      if (!recv_exact(session_socket, &cmd, sizeof(cmd))) {
        break;
      }
      attached = true;
      cmd.base.command = ntohl(cmd.base.command);
      cmd.base.seqnum = ntohl(cmd.base.seqnum);
      cmd.base.direction = ntohl(cmd.base.direction);
      cmd.base.ep = ntohl(cmd.base.ep);
      cmd.transfer_flags = ntohl(cmd.transfer_flags);
      cmd.transfer_buffer_length = static_cast<std::int32_t>(
          ntohl(static_cast<std::uint32_t>(cmd.transfer_buffer_length)));
      cmd.number_of_packets = static_cast<std::int32_t>(
          ntohl(static_cast<std::uint32_t>(cmd.number_of_packets)));

      if (cmd.base.command == kCmdUnlink) {
        // CMD_UNLINK has the URB's seqnum where CMD_SUBMIT has transfer_flags.
        handle_unlink(cmd.base.seqnum, cmd.transfer_flags);
        continue;
      }
      if (cmd.base.command != kCmdSubmit ||
          (cmd.base.direction != kDirOut && cmd.base.direction != kDirIn) ||
          cmd.transfer_buffer_length < 0 ||
          static_cast<std::size_t>(cmd.transfer_buffer_length) >
              kMaxTransferBufferBytes ||
          cmd.number_of_packets < -1 || cmd.number_of_packets > kMaxIsoPackets) {
        log(LogLevel::Warn, "USB/IP request not understood; ending session");
        break;
      }
      // CMD_SUBMIT's layout: the header, the transfer buffer (OUT only), then the isochronous descriptors.
      std::vector<std::uint8_t> out_data;
      std::vector<UsbipIsoPacketDescriptor> iso;
      if (cmd.base.direction == kDirOut && cmd.transfer_buffer_length > 0) {
        out_data.resize(static_cast<std::size_t>(cmd.transfer_buffer_length));
        if (!recv_exact(session_socket, out_data.data(), out_data.size())) {
          break;
        }
      }
      if (cmd.number_of_packets > 0) {
        iso.resize(static_cast<std::size_t>(cmd.number_of_packets));
        if (!recv_exact(session_socket, iso.data(),
                        iso.size() * sizeof(UsbipIsoPacketDescriptor))) {
          break;
        }
        std::size_t total = 0;
        bool valid = true;
        for (auto &packet : iso) {
          packet.offset = ntohl(packet.offset);
          packet.length = ntohl(packet.length);
          const auto limit = static_cast<std::size_t>(cmd.transfer_buffer_length);
          if (packet.offset > limit || packet.length > limit - packet.offset) {
            valid = false;
          }
          total += packet.length;
        }
        if (!valid || total != static_cast<std::size_t>(cmd.transfer_buffer_length)) {
          log(LogLevel::Warn, "invalid isochronous request; ending session");
          break;
        }
      }
      try {
        if (!handle_submit(cmd, out_data, iso)) {
          break;
        }
      } catch (const std::exception &error) {
        log(LogLevel::Warn, std::string("USB/IP request failed: ") + error.what());
        break;
      }
    }
    attached = false;
    device_channel->shutdown(); // Wake the core so it also closes the helper and reveals the pad.
    log(LogLevel::Info, "USB/IP session ended");
    // vhci_hcd sees the socket close and removes the virtual pad.
    ::shutdown(session_socket, SHUT_RDWR);
  }

  void handle_unlink(std::uint32_t unlink_seqnum, std::uint32_t target) {
    std::unique_lock lock(pending_mutex);
    bool withdrawn = false;
    for (auto it = paced.begin(); it != paced.end(); ++it) {
      if (it->second.seqnum == target) {
        paced.erase(it);
        withdrawn = true;
        break;
      }
    }
    if (!withdrawn) {
      const auto request = std::find_if(
          hid_in_requests.begin(), hid_in_requests.end(),
          [&](const HidInRequest &waiting) { return waiting.seqnum == target; });
      if (request != hid_in_requests.end()) {
        hid_in_requests.erase(request);
        withdrawn = true;
      }
    }
    UsbipRetUnlink reply{};
    reply.base.command = be32(kRetUnlink);
    reply.base.seqnum = be32(unlink_seqnum);
    reply.status = be32s(withdrawn ? kEconnreset : 0);
    std::unique_lock send_lock(send_mutex);
    lock.unlock();
    send_exact(session_socket, &reply, sizeof(reply));
  }

  bool handle_submit(const UsbipCmdSubmit &cmd,
                     std::span<const std::uint8_t> out_data,
                     const std::vector<UsbipIsoPacketDescriptor> &iso) {
    std::int32_t status = 0;
    std::vector<std::uint8_t> reply_data;

    if (cmd.base.ep == 0) {
      status = control_request(cmd, out_data, reply_data);
    } else if (cmd.base.ep == kEpHidIn && cmd.base.direction == kDirIn) {
      const auto length = static_cast<std::size_t>(cmd.transfer_buffer_length);
      std::unique_lock lock(pending_mutex);
      if (hid_in_reports.empty()) {
        hid_in_requests.push_back({cmd.base.seqnum, length});
        return true; // Answered by the pad's next report (deliver_hid_input).
      }
      reply_data = std::move(hid_in_reports.front());
      hid_in_reports.pop_front();
      if (reply_data.size() > length) {
        reply_data.resize(length);
      }
      const auto bytes = ret_submit_bytes(cmd.base.seqnum, 0, reply_data,
                                          static_cast<std::uint32_t>(reply_data.size()), 0, {});
      std::unique_lock send_lock(send_mutex);
      lock.unlock();
      return send_exact(session_socket, bytes.data(), bytes.size());
    } else if (cmd.base.ep == kEpHidOut && cmd.base.direction == kDirOut) {
      device_channel->write(VDS_FRAME_USB_HID_OUT, out_data);
    } else if (cmd.base.ep == kEpAudioOut && cmd.base.direction == kDirOut) {
      // The host's Feature Unit volume applies to the speaker channels (0-1) only; 2-3 are the haptics.
      const int gain = speaker_gain_q15.load();
      if (gain != (1 << 15)) {
        std::vector<std::uint8_t> scaled(out_data.begin(), out_data.end());
        for (std::size_t frame = 0; frame + 8 <= scaled.size(); frame += 8) {
          for (std::size_t channel = 0; channel < 2; ++channel) {
            const std::size_t at = frame + channel * 2;
            const auto sample = static_cast<std::int16_t>(
                static_cast<std::uint16_t>(scaled[at]) |
                (static_cast<std::uint16_t>(scaled[at + 1]) << 8));
            const auto value = static_cast<std::int16_t>(
                std::clamp((static_cast<int>(sample) * gain) >> 15, -32768, 32767));
            scaled[at] = static_cast<std::uint8_t>(value & 0xff);
            scaled[at + 1] = static_cast<std::uint8_t>((value >> 8) & 0xff);
          }
        }
        write_audio(scaled);
      } else {
        write_audio(out_data);
      }
    } else if (cmd.base.ep == kEpAudioIn && cmd.base.direction == kDirIn) {
      reply_data = take_mic_bytes(static_cast<std::size_t>(cmd.transfer_buffer_length));
    } else {
      status = kEpipe;
    }

    // The isochronous reply's descriptors; RET_SUBMIT's actual_length is the sum of theirs.
    std::vector<UsbipIsoPacketDescriptor> reply_iso;
    std::uint32_t iso_total = 0;
    if (cmd.number_of_packets > 0) {
      reply_iso.resize(iso.size());
      for (std::size_t i = 0; i < iso.size(); ++i) {
        const std::uint32_t offset = iso[i].offset, length = iso[i].length;
        std::uint32_t actual = length;
        if (cmd.base.direction == kDirIn) {
          actual = offset >= reply_data.size()
                       ? 0
                       : static_cast<std::uint32_t>(std::min<std::size_t>(
                             length, reply_data.size() - offset));
        }
        reply_iso[i] = {be32(offset), be32(length),
                        be32s(static_cast<std::int32_t>(actual)), 0};
        iso_total += actual;
      }
    }
    const std::uint32_t actual_length =
        cmd.number_of_packets > 0
            ? iso_total
            : static_cast<std::uint32_t>(cmd.base.direction == kDirOut ? out_data.size()
                                                                       : reply_data.size());
    const std::int32_t packets = cmd.number_of_packets > 0 ? cmd.number_of_packets : 0;
    const std::span<const std::uint8_t> data =
        cmd.base.direction == kDirIn && status == 0 ? std::span<const std::uint8_t>(reply_data)
                                                    : std::span<const std::uint8_t>();
    auto bytes = ret_submit_bytes(cmd.base.seqnum, status, data, actual_length,
                                  packets, reply_iso);

    // Isochronous completions are paced to real time (1 ms a packet), anchored to the previous one in that
    // direction; a pause of over 250 ms starts a new timeline.
    const bool paced_reply =
        cmd.number_of_packets > 0 &&
        ((cmd.base.ep == kEpAudioOut && cmd.base.direction == kDirOut) ||
         (cmd.base.ep == kEpAudioIn && cmd.base.direction == kDirIn));
    if (paced_reply) {
      {
        std::lock_guard lock(pending_mutex);
        auto &anchor = cmd.base.ep == kEpAudioOut ? iso_out_next_due : iso_in_next_due;
        const auto now = Clock::now();
        if (anchor == Clock::time_point{} || anchor < now - std::chrono::milliseconds(250)) {
          anchor = now;
        }
        const auto due = anchor;
        anchor += std::chrono::milliseconds(cmd.number_of_packets);
        paced.emplace(due, PacedReply{cmd.base.seqnum, std::move(bytes)});
      }
      pacer_cv.notify_all();
      return true;
    }
    return send_now(bytes);
  }

  // A control request on endpoint 0; fills `reply` for IN requests, returns the URB status.
  std::int32_t control_request(const UsbipCmdSubmit &cmd,
                               std::span<const std::uint8_t> out_data,
                               std::vector<std::uint8_t> &reply) {
    const std::uint8_t request_type = cmd.setup[0];
    const std::uint8_t request = cmd.setup[1];
    const auto value = static_cast<std::uint16_t>(cmd.setup[2] | (cmd.setup[3] << 8));
    const auto index = static_cast<std::uint16_t>(cmd.setup[4] | (cmd.setup[5] << 8));
    const auto length = static_cast<std::uint16_t>(cmd.setup[6] | (cmd.setup[7] << 8));
    const bool to_host = (request_type & 0x80) != 0;
    const std::uint8_t kind = request_type & 0x60;
    const std::uint8_t recipient = request_type & 0x1f;
    std::int32_t status = 0;

    if (kind == 0x00 && request == 0x06 && to_host) { // GET_DESCRIPTOR
      const auto type = static_cast<std::uint8_t>(value >> 8);
      const auto number = static_cast<std::uint8_t>(value & 0xff);
      std::span<const std::uint8_t> source;
      std::vector<std::uint8_t> built;
      switch (type) {
      case 0x01: source = descriptors.device; break;
      case 0x02: source = descriptors.config; break;
      case 0x21: source = descriptors.hid; break;
      case 0x22: source = descriptors.hid_report; break;
      case 0x03:
        if (number == 0) {
          built = {0x04, 0x03, 0x09, 0x04};
        } else if (number == 1) {
          built = string_descriptor(VDS_USB_MANUFACTURER_STRING);
        } else if (number == 2) {
          built = string_descriptor(profile == VDS_PROFILE_DSE ? VDS_DSE_USB_PRODUCT_STRING
                                                               : VDS_DS5_USB_PRODUCT_STRING);
        }
        source = built;
        break;
      default: break;
      }
      if (source.empty()) {
        status = kEpipe;
      } else {
        reply.assign(source.begin(), source.end());
      }
    } else if (kind == 0x00 && request == 0x00 && to_host) { // GET_STATUS: bus powered, no wakeup, no halt.
      reply = {0x00, 0x00};
    } else if (kind == 0x00 && request == 0x08 && to_host) { // GET_CONFIGURATION
      reply = {VDS_USB_CONFIGURATION_VALUE};
    } else if (kind == 0x00 && request == 0x0a && to_host && recipient == 0x01) { // GET_INTERFACE
      reply = {index < alternate_settings.size() ? alternate_settings[index] : std::uint8_t{0}};
    } else if (kind == 0x00 && (request == 0x01 || request == 0x03) && !to_host) {
      // CLEAR_FEATURE / SET_FEATURE (an endpoint's halt, remote wakeup): nothing to change here.
    } else if (kind == 0x00 && request == 0x09 && !to_host) { // SET_CONFIGURATION
      alternate_settings = {};
    } else if (request_type == 0x01 && request == 0x0b) { // SET_INTERFACE
      vds_usb_interface_event event{};
      event.interface_number = static_cast<std::uint8_t>(index);
      event.altsetting = static_cast<std::uint8_t>(value);
      if (index < alternate_settings.size()) {
        alternate_settings[index] = static_cast<std::uint8_t>(value);
      }
      if (index == VDS_USB_AUDIO_OUT_INTERFACE) {
        event.interface_type = VDS_USB_INTERFACE_AUDIO_OUT;
      } else if (index == VDS_USB_AUDIO_IN_INTERFACE) {
        event.interface_type = VDS_USB_INTERFACE_AUDIO_IN;
        std::lock_guard lock(demux_mutex); // A new recording starts from an empty cushion.
        mic_ring.clear();
        mic_primed = false;
      } else {
        event.interface_type = VDS_USB_INTERFACE_HID;
      }
      std::array<std::uint8_t, sizeof(event)> bytes{};
      std::memcpy(bytes.data(), &event, sizeof(event));
      device_channel->write(VDS_FRAME_USB_INTERFACE, bytes);
    } else if (kind == 0x20 && request == 0x01 && to_host && recipient == 0x01 &&
               index == VDS_USB_HID_INTERFACE) {
      // HID GET_REPORT (feature): the core answers from its cache or the pad.
      const std::array<std::uint8_t, 1> report_id{static_cast<std::uint8_t>(value & 0xff)};
      device_channel->write(VDS_FRAME_USB_FEATURE_GET, report_id);
      if (auto answer = wait_for_feature_reply(std::chrono::milliseconds(500))) {
        reply = std::move(answer->payload);
        dualsense_bridge_protocol::virtualUsbAddress(reply);
      } else {
        status = kEpipe;
      }
    } else if (kind == 0x20 && request == 0x09 && recipient == 0x01 &&
               index == VDS_USB_HID_INTERFACE) { // HID SET_REPORT
      device_channel->write(VDS_FRAME_USB_FEATURE_SET, out_data);
    } else if (kind == 0x20 && request == 0x0a && recipient == 0x01) {
      // HID SET_IDLE: the pad reports at its own rate.
    } else if (kind == 0x20 && recipient == 0x01 &&
               (request == 0x81 || request == 0x82 || request == 0x83 ||
                request == 0x84 || request == 0x01)) {
      // USB Audio Class 1 Feature Unit (mute, volume): the host's speaker volume, kept and applied.
      const auto selector = static_cast<std::uint8_t>(value >> 8);
      const bool is_mute = selector == 0x01, is_volume = selector == 0x02;
      if (to_host && (is_mute || is_volume)) {
        if (is_mute) {
          reply = {static_cast<std::uint8_t>(muted.load() ? 1 : 0)};
        } else if (request == 0x82) {
          reply = {0x01, 0xda}; // -100 dB in 1/256 dB.
        } else if (request == 0x83) {
          reply = {0x00, 0x00};
        } else if (request == 0x84) {
          reply = {0x01, 0x00};
        } else {
          const auto current = static_cast<std::uint16_t>(static_cast<std::int16_t>(volume_db256.load()));
          reply = {static_cast<std::uint8_t>(current & 0xff), static_cast<std::uint8_t>(current >> 8)};
        }
      } else if (!to_host && request == 0x01) {
        if (is_mute && !out_data.empty()) {
          muted = out_data[0] != 0;
          update_speaker_gain();
        } else if (is_volume && out_data.size() >= 2) {
          volume_db256 = static_cast<std::int16_t>(static_cast<std::uint16_t>(out_data[0]) |
                                                   (static_cast<std::uint16_t>(out_data[1]) << 8));
          update_speaker_gain();
        }
      } else {
        status = kEpipe;
      }
    } else {
      status = kEpipe;
    }
    // A control IN reply never exceeds what the host asked for.
    if (to_host && reply.size() > length) {
      reply.resize(length);
    }
    return status;
  }
};

UsbipDevice::UsbipDevice(std::uint32_t profile, vds::Logger &logger)
    : impl_(std::make_shared<Impl>(profile, logger)) {}

UsbipDevice::~UsbipDevice() { impl_->stop(); }

int UsbipDevice::kernel_socket() const { return impl_->kernel_socket; }

void UsbipDevice::close_kernel_socket() {
  if (impl_->kernel_socket >= 0) {
    close(impl_->kernel_socket);
    impl_->kernel_socket = -1;
  }
}

FrameChannel &UsbipDevice::bridge_channel() { return *impl_->bridge_channel; }

void UsbipDevice::start() { impl_->start(); }

void UsbipDevice::stop() { impl_->stop(); }

bool UsbipDevice::attached() const { return impl_->attached.load(); }

} // namespace launchme_bridge
