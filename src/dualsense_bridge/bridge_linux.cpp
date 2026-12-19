// launchme_dualsense_bridge for Linux. GPL-3.0-or-later, part of launchme; the bridge core it includes
// (bridge_core.inc) is vds's (MIT).
//
// A Bluetooth DualSense stays connected to the kernel (hidp + hid-playstation) and is shown to games as a USB
// pad through the kernel's own vhci_hcd: this program serves the virtual pad over USB/IP on a socketpair
// (usbip_device_linux.cpp) and talks to the real one through its hidraw node (hidraw_transport_linux.cpp).
// Two steps need root and go through launchme-dualsense-helper (linux_helper/, a systemd socket service
// installed once through pkexec): hiding the physical pad from everyone else while handing this program its
// hidraw node, and attaching the USB/IP socket to a vhci_hcd port. Each pad's worker has its own connection to
// the helper; when it closes (the pad went away, the bridge stopped or crashed) the helper reveals that pad and
// detaches its port: fail-open.
//
// launchme starts this program as a child (--stdio) and talks NDJSON on its stdin/stdout, the same protocol as
// the Windows service's pipe (bridge_protocol.hpp). It ends with launchme (EOF on the private socketpair).
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cerrno>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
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

#include "bridge_protocol.hpp"
#include "feature_test.hpp"
#include "jsonl.hh"
#include "linux_helper/helper_logic.h"
#include "linux_helper/helper_protocol.h"
#include "linux_transport.hpp"
#include "uapi/vds.h"
#include "usbip_device_linux.hpp"
#include "vds/ds5_protocol.h"
#include "vds_common.hh"
#include "vds_config.hh"
#include "vds_log.hh"
#include "vds_playout.hh"
#include "vds_profile.hh"
#include "vds_protocol.hh"
#include "vdsd_common.hh"

namespace {

using Clock = std::chrono::steady_clock;
using vds::duration_us;
using vds::hex_bytes;
using vds::hex_u8;
using launchme_bridge::BluetoothTransport;
using launchme_bridge::BluetoothTransportError;
using launchme_bridge::Frame;
using launchme_bridge::rumble_gain_percent;

std::atomic_bool g_stop_requested = false;
int g_wake_pipe[2] = {-1, -1};

void wake_main_loop() {
  if (g_wake_pipe[1] >= 0) {
    const char byte = 1;
    (void)!write(g_wake_pipe[1], &byte, 1);
  }
}

// ---- the platform layer the core expects ----

// The virtual pad: a stream of vds frames to usbip_device_linux.cpp.
using VirtualDevice = launchme_bridge::FrameChannel *;

Frame virtual_read_frame(VirtualDevice device) { return device->read(); }

void virtual_write_frame(VirtualDevice device, std::uint16_t type,
                         std::span<const std::uint8_t> payload) {
  device->write(type, payload);
}

void virtual_cancel(VirtualDevice device) {
  if (device != nullptr) {
    device->shutdown();
  }
}

// Linux's timers are precise without asking: a plain monotonic sleep.
class HighResolutionSleeper {
public:
  bool active() const { return true; }
  void sleep_for(Clock::duration duration) {
    if (duration <= Clock::duration::zero()) {
      return;
    }
    const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(duration).count();
    timespec delay{static_cast<time_t>(ns / 1000000000), static_cast<long>(ns % 1000000000)};
    while (clock_nanosleep(CLOCK_MONOTONIC, 0, &delay, &delay) == EINTR && !g_stop_requested.load()) {
    }
  }
};

// The audio thread asks for real-time scheduling (granted where the user may, e.g. PipeWire's rtprio limit),
// else a higher priority, else runs as it is.
class AudioThreadPriorityGuard {
public:
  AudioThreadPriorityGuard() {
    sched_param parameters{};
    parameters.sched_priority = 10;
    if (pthread_setschedparam(pthread_self(), SCHED_FIFO, &parameters) == 0) {
      summary_ = "audio thread priority SCHED_FIFO 10";
      boosted_ = true;
      return;
    }
    const auto thread = static_cast<id_t>(syscall(SYS_gettid));
    if (setpriority(PRIO_PROCESS, thread, -10) == 0) {
      summary_ = "audio thread priority nice -10";
      boosted_ = true;
      return;
    }
    summary_ = "audio thread priority unchanged (no real-time or nice limit for this user)";
  }
  bool boosted() const { return boosted_; }
  std::string summary() const { return summary_; }

private:
  bool boosted_ = false;
  std::string summary_;
};

#include "bridge_core.inc"

// ---- launchme-dualsense-helper ----

class HelperConnection {
public:
  HelperConnection() {
    fd_ = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    std::snprintf(address.sun_path, sizeof(address.sun_path), "%s", LAUNCHME_HELPER_SOCKET);
    if (fd_ < 0 || connect(fd_, reinterpret_cast<sockaddr *>(&address), sizeof(address)) != 0) {
      const int error = errno;
      if (fd_ >= 0) {
        close(fd_);
      }
      fd_ = -1;
      throw std::runtime_error(std::string("launchme-dualsense-helper is not reachable: ") +
                               std::strerror(error));
    }
    try {
      const auto reply = request("hello " + std::to_string(LAUNCHME_HELPER_PROTOCOL_VERSION), -1, nullptr);
      if (reply != "ok " + std::to_string(LAUNCHME_HELPER_PROTOCOL_VERSION))
        throw std::runtime_error("launchme-dualsense-helper speaks another version: " + reply);
    } catch (...) {
      close(fd_);
      throw;
    }
  }
  ~HelperConnection() {
    if (fd_ >= 0) {
      close(fd_); // The helper reveals what this connection hid and detaches its ports.
    }
  }
  HelperConnection(const HelperConnection &) = delete;
  HelperConnection &operator=(const HelperConnection &) = delete;

  // Hides the pad from everyone else; returns its hidraw node (owned by the caller).
  int hide(const std::string &hid_name) {
    int fd = -1;
    std::string reply;
    try {
      reply = request("hide " + hid_name, -1, &fd);
    } catch (...) {
      if (fd >= 0) close(fd);
      throw;
    }
    if (reply != "ok" || fd < 0) {
      if (fd >= 0) {
        close(fd);
      }
      throw std::runtime_error("the helper could not hide " + hid_name + ": " + reply);
    }
    return fd;
  }

  // Attaches the USB/IP socket to a vhci_hcd port; returns the port.
  int attach(int socket_fd) {
    const auto reply = request("attach", socket_fd, nullptr);
    if (reply.rfind("ok ", 0) != 0) {
      throw std::runtime_error("vhci_hcd attach failed: " + reply);
    }
    return std::atoi(reply.c_str() + 3);
  }

private:
  std::string request(const std::string &line, int pass_fd, int *received_fd) {
    std::string text = line + "\n";
    iovec vector{text.data(), text.size()};
    msghdr message{};
    message.msg_iov = &vector;
    message.msg_iovlen = 1;
    alignas(cmsghdr) char control[CMSG_SPACE(sizeof(int))]{};
    if (pass_fd >= 0) {
      message.msg_control = control;
      message.msg_controllen = sizeof(control);
      cmsghdr *header = CMSG_FIRSTHDR(&message);
      header->cmsg_level = SOL_SOCKET;
      header->cmsg_type = SCM_RIGHTS;
      header->cmsg_len = CMSG_LEN(sizeof(int));
      std::memcpy(CMSG_DATA(header), &pass_fd, sizeof(int));
    }
    ssize_t sent;
    while ((sent = sendmsg(fd_, &message, MSG_NOSIGNAL)) < 0 && errno == EINTR) {
    }
    if (sent != static_cast<ssize_t>(text.size())) {
      throw std::runtime_error("launchme-dualsense-helper went away");
    }
    // The reply: one line, possibly with a descriptor (helpers answer within seconds; hiding may rebind).
    std::string reply;
    char buffer[LAUNCHME_HELPER_MAX_LINE];
    for (;;) {
      pollfd poll_fd{fd_, POLLIN, 0};
      if (poll(&poll_fd, 1, 20000) <= 0) {
        throw std::runtime_error("launchme-dualsense-helper did not answer");
      }
      iovec in{buffer, sizeof(buffer)};
      msghdr incoming{};
      incoming.msg_iov = &in;
      incoming.msg_iovlen = 1;
      alignas(cmsghdr) char in_control[CMSG_SPACE(sizeof(int) * 4)]{};
      incoming.msg_control = in_control;
      incoming.msg_controllen = sizeof(in_control);
      ssize_t got;
      while ((got = recvmsg(fd_, &incoming, MSG_CMSG_CLOEXEC)) < 0 && errno == EINTR) {
      }
      if (got <= 0) throw std::runtime_error("launchme-dualsense-helper went away");
      for (cmsghdr *header = CMSG_FIRSTHDR(&incoming); header != nullptr;
           header = CMSG_NXTHDR(&incoming, header)) {
        if (header->cmsg_level != SOL_SOCKET || header->cmsg_type != SCM_RIGHTS) {
          continue;
        }
        const std::size_t count = (header->cmsg_len - CMSG_LEN(0)) / sizeof(int);
        for (std::size_t i = 0; i < count; ++i) {
          int fd;
          std::memcpy(&fd, CMSG_DATA(header) + i * sizeof(int), sizeof(int));
          if (received_fd != nullptr && *received_fd < 0) {
            *received_fd = fd;
          } else {
            close(fd);
          }
        }
      }
      reply.append(buffer, static_cast<std::size_t>(got));
      if (const auto end = reply.find('\n'); end != std::string::npos) {
        reply.resize(end);
        return reply;
      }
      if (reply.size() > LAUNCHME_HELPER_MAX_LINE) {
        throw std::runtime_error("launchme-dualsense-helper sent a malformed reply");
      }
    }
  }

  int fd_ = -1;
};

// ---- Bluetooth pads in sysfs ----

struct BluetoothPad {
  std::string hid_name; // 0005:054C:0CE6.000N
  std::string address;  // aa:bb:cc:dd:ee:ff
  bool edge = false;
};

std::vector<BluetoothPad> list_bluetooth_pads(const std::filesystem::path &root = "/sys/bus/hid/devices") {
  std::vector<BluetoothPad> pads;
  std::error_code error;
  for (std::filesystem::directory_iterator it(root, error), end; !error && it != end; it.increment(error)) {
    const auto &entry = *it;
    const std::string name = entry.path().filename().string();
    if (!helper_valid_hid_name(name.c_str())) {
      continue;
    }
    std::ifstream uevent(entry.path() / "uevent");
    std::string address;
    for (std::string line; std::getline(uevent, line);) {
      if (line.rfind("HID_UNIQ=", 0) == 0) {
        try { address = vds::normalize_bluetooth_address(line.substr(9)); }
        catch (const std::runtime_error &) { address.clear(); }
      }
    }
    if (address.empty()) {
      continue;
    }
    BluetoothPad pad;
    pad.hid_name = name;
    pad.address = address;
    std::string product = name.substr(10, 4);
    std::transform(product.begin(), product.end(), product.begin(), [](unsigned char c) {
      return static_cast<char>(std::toupper(c));
    });
    pad.edge = product == "0DF2";
    pads.push_back(std::move(pad));
  }
  std::sort(pads.begin(), pads.end(), [](const auto &a, const auto &b) { return a.hid_name < b.hid_name; });
  return pads;
}

// ---- one pad ----

struct PadWorker {
  pad_test::Control test;
  BluetoothPad pad;
  int port = -1;
  std::string last_error;
  std::thread thread;
  std::atomic_bool stop_requested = false;
  std::atomic_bool done = false;
  std::atomic_bool started = false;
};

void run_pad(PadWorker &worker, vds::Logger &logger, const std::atomic_uint32_t &trace_flags,
             const std::function<void()> &on_started) {
  try {
    HelperConnection helper;
    std::unique_ptr<BluetoothTransport> bluetooth =
        launchme_bridge::make_hidraw_transport(helper.hide(worker.pad.hid_name), worker.pad.address);
    launchme_bridge::UsbipDevice device(worker.pad.edge ? VDS_PROFILE_DSE : VDS_PROFILE_DS5, logger);
    device.start();
    worker.port = helper.attach(device.kernel_socket());
    device.close_kernel_socket();
    logger.log(vds::LogScope::Daemon, vds::LogLevel::Info,
               "pad " + worker.pad.address + " on vhci_hcd port " + std::to_string(worker.port));
    run_bridge_loops(&device.bridge_channel(), *bluetooth, "vhci port " + std::to_string(worker.port), logger,
                     worker.test, &worker.stop_requested, &trace_flags, on_started);
    if (!g_stop_requested && !worker.stop_requested.load()) {
      worker.last_error = "bridge session ended";
    }
  } catch (const std::exception &error) {
    if (!g_stop_requested && !worker.stop_requested.load()) {
      worker.last_error = error.what();
      logger.log(vds::LogScope::Daemon, vds::LogLevel::Error,
                 "pad " + worker.pad.address + " failed: " + error.what());
    }
  }
  worker.done = true;
  wake_main_loop();
}

// ---- the session with launchme ----

class StdioChannel {
public:
  void send(std::string_view line) {
    std::lock_guard lock(write_mutex_);
    std::string data(line);
    data.push_back('\n');
    const char *at = data.data();
    std::size_t left = data.size();
    while (left > 0) {
      const ssize_t written = write(STDOUT_FILENO, at, left);
      if (written < 0 && errno == EINTR) {
        continue;
      }
      if (written <= 0) {
        return;
      }
      at += written;
      left -= static_cast<std::size_t>(written);
    }
  }
  std::vector<std::string> take(bool &closed) {
    char buffer[4096];
    const auto got = read(STDIN_FILENO, buffer, sizeof(buffer));
    if (got <= 0) {
      closed = got == 0 || errno != EINTR;
      return {};
    }
    pending_.append(buffer, static_cast<std::size_t>(got));
    std::vector<std::string> lines;
    for (std::size_t end; (end = pending_.find('\n')) != std::string::npos;) {
      if (end) lines.push_back(pending_.substr(0, end));
      pending_.erase(0, end + 1);
    }
    closed = pending_.size() > 65536;
    return lines;
  }
private:
  std::string pending_;
  std::mutex write_mutex_;
};

namespace protocol = dualsense_bridge_protocol;

constexpr auto kRescanInterval = std::chrono::seconds(2);
constexpr auto kFailedPadRetry = std::chrono::seconds(4);

void apply_settings(const protocol::LiveSettings &settings) {
  g_speaker_enabled = settings.speaker;
  g_mic_enabled = settings.mic;
  g_haptics_gain = settings.haptics_gain;
  rumble_gain_percent = settings.haptics_gain;
  g_speaker_volume = settings.speaker_volume;
}

void run_session(StdioChannel &channel, vds::Logger &logger) {
  // The helper first: without it nothing can be hidden or attached (setup missing or outdated).
  try {
    HelperConnection probe;
  } catch (const std::exception &error) {
    channel.send(protocol::errorEvent("driver_missing", error.what()));
    return;
  }
  protocol::LiveSettings settings;
  apply_settings(settings);
  std::atomic_uint32_t trace_flags = 0;
  std::vector<std::unique_ptr<PadWorker>> workers;
  std::map<std::string, Clock::time_point> retry_after;
  std::map<std::string, std::string> reported_errors;
  const auto send = [&](const std::string &line) { channel.send(line); };
  send(protocol::readyEvent("vhci"));
  logger.log(vds::LogScope::Daemon, vds::LogLevel::Info, "launchme session started");

  bool stop = false;
  bool scan = true;
  auto next_scan = Clock::now();
  while (!stop && !g_stop_requested) {
    for (auto it = workers.begin(); it != workers.end();) {
      PadWorker &worker = **it;
      if (!worker.done.load()) {
        ++it;
        continue;
      }
      if (worker.thread.joinable()) {
        worker.thread.join();
      }
      if (worker.started.load()) {
        send(protocol::padDetachedEvent(worker.pad.address));
      }
      if (!worker.last_error.empty()) {
        retry_after[worker.pad.hid_name] = Clock::now() + kFailedPadRetry;
        if (!worker.started.load() && reported_errors[worker.pad.address] != worker.last_error) {
          reported_errors[worker.pad.address] = worker.last_error;
          send(protocol::errorEvent("bt_io", worker.last_error));
        }
      } else {
        reported_errors.erase(worker.pad.address);
      }
      it = workers.erase(it);
      scan = true;
    }

    if (scan || Clock::now() >= next_scan) {
      scan = false;
      next_scan = Clock::now() + kRescanInterval;
      for (const auto &pad : list_bluetooth_pads()) {
        if (workers.size() >= vds::kMaxPortCount) {
          break;
        }
        if (std::any_of(workers.begin(), workers.end(),
                        [&](const auto &w) { return w->pad.hid_name == pad.hid_name; })) {
          continue;
        }
        if (const auto wait = retry_after.find(pad.hid_name);
            wait != retry_after.end() && Clock::now() < wait->second) {
          continue;
        }
        auto worker = std::make_unique<PadWorker>();
        worker->pad = pad;
        PadWorker *raw = worker.get();
        raw->thread = std::thread([raw, &logger, &trace_flags, &send] {
          run_pad(*raw, logger, trace_flags, [raw, &send] {
            raw->started = true;
            send(protocol::padAttachedEvent(raw->pad.address, raw->pad.edge, raw->port));
          });
        });
        logger.log(vds::LogScope::Daemon, vds::LogLevel::Info,
                   "pad worker launched address=" + pad.address + " hid=" + pad.hid_name);
        workers.push_back(std::move(worker));
      }
    }

    bool testing = false;
    for (const auto &worker : workers)
      testing |= worker->test.poll(worker->pad.address, send);
    const auto wait_ms =
        std::max<long long>(0, std::chrono::duration_cast<std::chrono::milliseconds>(next_scan - Clock::now()).count());
    pollfd fds[] = {{g_wake_pipe[0], POLLIN, 0}, {STDIN_FILENO, POLLIN, 0}};
    if (poll(fds, 2, static_cast<int>(std::min<long long>(wait_ms, testing ? 75 : 2000))) <= 0) continue;
    if (fds[0].revents) {
      char drain[64];
      while (read(g_wake_pipe[0], drain, sizeof(drain)) > 0) {
      }
    }

    if (!fds[1].revents) continue;
    bool closed = false;
    for (const auto &line : channel.take(closed)) {
      const auto command = protocol::parseCommand(line);
      switch (command.kind) {
      case protocol::CommandKind::configure:
        protocol::apply(settings, command);
        apply_settings(settings);
        logger.log(vds::LogScope::Control, vds::LogLevel::Info,
                   std::string("configure speaker=") + (settings.speaker ? "on" : "off") +
                       " mic=" + (settings.mic ? "on" : "off") +
                       " haptics_gain=" + std::to_string(settings.haptics_gain) +
                       " speaker_volume=" + std::to_string(settings.speaker_volume));
        break;
      case protocol::CommandKind::test:
        for (const auto &worker : workers)
          if (worker->started && worker->pad.address == command.mac) worker->test.start(command);
        break;
      case protocol::CommandKind::led:
      case protocol::CommandKind::dsx:
        for (const auto &worker : workers) {
          if (worker->pad.address == command.mac ||
              dualsense_effects::normalizeMacKey(worker->pad.address) == dualsense_effects::normalizeMacKey(command.mac))
            worker->test.applyOverlay(command);
        }
        break;
      case protocol::CommandKind::scan: scan = true; break;
      case protocol::CommandKind::shutdown: stop = true; break;
      case protocol::CommandKind::unknown:
        logger.log(vds::LogScope::Control, vds::LogLevel::Warn, "ignored line: " + line.substr(0, 200));
        break;
      }
    }
    if (closed) {
      stop = true;
    }
  }

  // Fail-open: each worker's helper connection closes, the helper reveals its pad and detaches its port.
  logger.log(vds::LogScope::Daemon, vds::LogLevel::Info, "launchme session ending");
  for (auto &worker : workers) {
    worker->stop_requested = true;
  }
  for (auto &worker : workers) {
    if (worker->thread.joinable()) {
      worker->thread.join();
    }
    if (worker->started.load()) {
      send(protocol::padDetachedEvent(worker->pad.address));
    }
  }
}

std::string log_path() {
  std::filesystem::path folder;
  if (const char *state = std::getenv("XDG_STATE_HOME"); state != nullptr && *state == '/') {
    folder = std::filesystem::path(state) / "launchme";
  } else if (const char *home = std::getenv("HOME"); home != nullptr && *home == '/') {
    folder = std::filesystem::path(home) / ".local/state/launchme";
  } else {
    return "/dev/null";
  }
  std::error_code error;
  std::filesystem::create_directories(folder, error);
  const auto path = folder / "dualsense_bridge.log";
  if (std::filesystem::file_size(path, error) > (4u << 20) && !error) {
    std::filesystem::remove(path, error);
  }
  return path.string();
}

void on_signal(int) {
  g_stop_requested = true;
  wake_main_loop();
}

int run_stdio() {
  // The launching worker thread may exit immediately. Monitor the process-owned socket instead of PR_SET_PDEATHSIG.
  if (pipe2(g_wake_pipe, O_CLOEXEC | O_NONBLOCK) != 0) {
    std::cerr << "error: pipe failed\n";
    return 1;
  }
  struct sigaction action{};
  action.sa_handler = on_signal;
  sigaction(SIGTERM, &action, nullptr);
  sigaction(SIGINT, &action, nullptr);
  sigaction(SIGHUP, &action, nullptr);
  signal(SIGPIPE, SIG_IGN);
  vds::Logger logger(log_path());
  StdioChannel channel;
  run_session(channel, logger);
  return 0;
}

} // namespace

int main(int argc, char **argv) {
  const std::string_view mode = argc > 1 ? std::string_view(argv[1]) : std::string_view{};
  try {
    if (mode == "--stdio") {
      return run_stdio();
    }
    if (mode == "--list") { // Diagnostics: the Bluetooth DualSense pads this system has now.
      for (const auto &pad : list_bluetooth_pads()) {
        std::cout << pad.hid_name << ' ' << pad.address << (pad.edge ? " edge" : "") << '\n';
      }
      return 0;
    }
  } catch (const std::exception &error) {
    std::cerr << "error: " << error.what() << "\n";
    return 1;
  }
  std::cerr << "launchme_dualsense_bridge: started by launchme (Settings, Controllers, DualSense over Bluetooth).\n"
               "  --stdio   run one session on stdin/stdout (needs launchme-dualsense-helper)\n"
               "  --list    list the Bluetooth DualSense pads connected now\n";
  return 2;
}
