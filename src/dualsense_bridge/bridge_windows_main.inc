// launchme_dualsense_bridge for Windows: the front end around vds's bridge core (included at the end of
// bridge_windows.cpp, inside its translation unit). GPL-3.0-or-later, part of launchme.
//
// HidHide's control device and usbip-win2's attach need an administrator, and launchme runs as the user.
// So the bridge runs as an on-demand Windows service (LaunchmeDualSense, LocalSystem) registered once by the
// setup's elevated step (--install-service), which also copies the program to a folder only administrators
// can write (launchme itself may live in a per-user folder: a service must never run a user-writable file).
// launchme starts the service and talks NDJSON over \\.\pipe\launchme-dualsense-bridge, one client at a time.
// When launchme closes the pipe (it quit or crashed) the service unhides every pad, detaches the virtual ones
// and stops: fail-open. A crashed service is restarted by the SCM, reveals what its last run hid (the list in
// %ProgramData%\Launchme DualSense Bridge\hidden.txt), waits briefly for launchme and stops. That folder (the
// log too) is made by --install-service with a protected ACL and used only while SYSTEM or Administrators own
// it: a folder a user made first could point SYSTEM's writes and deletes anywhere.
//
// --stdio runs the same session on stdin/stdout from an elevated console, for debugging.

#include <aclapi.h>
#include <sddl.h>
#include <shellapi.h>
#include <shlobj.h>

#include <filesystem>
#include <fstream>
#include <map>
#include <set>

#include "bridge_protocol.hpp"

namespace {

constexpr const wchar_t *kServiceNameW = L"LaunchmeDualSense";
constexpr const wchar_t *kServiceDisplayName = L"Launchme DualSense Bluetooth";
constexpr const wchar_t *kServiceDescription =
    L"Shows a Bluetooth DualSense to games as a USB pad (haptics, adaptive triggers, speaker) while launchme "
    L"asks for it. Started by launchme, stops when launchme closes.";
constexpr const wchar_t *kPipeName = LR"(\\.\pipe\launchme-dualsense-bridge)";
// SYSTEM and administrators: everything; the interactive user (launchme): read and write.
constexpr const wchar_t *kPipeSddl = L"D:P(A;;GA;;;SY)(A;;GA;;;BA)(A;;GRGW;;;IU)";
// The interactive user may query, start and stop the service (launchme does), nothing else.
constexpr const wchar_t *kServiceSddl =
    L"D:(A;;CCLCSWRPWPDTLOCRRC;;;SY)(A;;CCDCLCSWRPWPDTLOCRSDRCWDWO;;;BA)(A;;CCLCSWRPWPLORC;;;IU)";
constexpr auto kClientWait = std::chrono::seconds(30);
constexpr auto kRescanInterval = std::chrono::seconds(2);
constexpr auto kFailedPadRetry = std::chrono::seconds(4);
constexpr std::uintmax_t kLogLimit = 4u << 20;
// The service's state folder: SYSTEM and administrators write, users read; nothing inherited from ProgramData.
constexpr const wchar_t *kStateFolderSddl = L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FRFX;;;BU)";

namespace protocol = dualsense_bridge_protocol;

std::filesystem::path state_folder_path() {
  PWSTR path = nullptr;
  std::filesystem::path folder;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_ProgramData, 0, nullptr, &path))) {
    folder = std::filesystem::path(path) / L"Launchme DualSense Bridge";
  }
  CoTaskMemFree(path);
  return folder;
}

// A real directory (no junction or link) owned by SYSTEM or Administrators.
bool state_folder_trusted(const std::filesystem::path &folder) {
  const DWORD attributes = GetFileAttributesW(folder.c_str());
  if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY) ||
      (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
    return false;
  }
  PSID owner = nullptr;
  PSECURITY_DESCRIPTOR descriptor = nullptr;
  if (GetNamedSecurityInfoW(folder.c_str(), SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION, &owner, nullptr, nullptr,
                            nullptr, &descriptor) != ERROR_SUCCESS) {
    return false;
  }
  const bool trusted = owner && (IsWellKnownSid(owner, WinLocalSystemSid) || IsWellKnownSid(owner, WinBuiltinAdministratorsSid));
  LocalFree(descriptor);
  return trusted;
}

// The state folder when it can be trusted; empty otherwise (then nothing is written: the log goes nowhere and
// the hidden list lives in memory only).
std::filesystem::path state_folder() {
  const auto folder = state_folder_path();
  return !folder.empty() && state_folder_trusted(folder) ? folder : std::filesystem::path{};
}

// --install-service (as administrator): create the state folder with a protected ACL.
bool prepare_state_folder() {
  const auto folder = state_folder_path();
  if (folder.empty()) return false;
  // Never delete or follow an existing directory we do not own.
  if (GetFileAttributesW(folder.c_str()) != INVALID_FILE_ATTRIBUTES) return state_folder_trusted(folder);
  PSECURITY_DESCRIPTOR descriptor = nullptr;
  if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(kStateFolderSddl, SDDL_REVISION_1, &descriptor, nullptr)) {
    return false;
  }
  SECURITY_ATTRIBUTES security{sizeof security, descriptor, FALSE};
  const bool made = CreateDirectoryW(folder.c_str(), &security) != FALSE;
  LocalFree(descriptor);
  return made && state_folder_trusted(folder);
}

std::filesystem::path module_path() {
  std::wstring buffer(MAX_PATH, L'\0');
  for (;;) {
    const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (length == 0) return {};
    if (length < buffer.size()) { buffer.resize(length); return buffer; }
    buffer.resize(buffer.size() * 2);
  }
}

// The protected copy the service runs: %ProgramFiles%\Launchme DualSense Bridge\launchme_dualsense_bridge.exe.
std::filesystem::path service_program_path() {
  PWSTR path = nullptr;
  std::filesystem::path program;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_ProgramFiles, 0, nullptr, &path))) {
    program = std::filesystem::path(path) / L"Launchme DualSense Bridge" / L"launchme_dualsense_bridge.exe";
  }
  CoTaskMemFree(path);
  return program;
}

std::string open_log_path() {
  const auto folder = state_folder();
  if (folder.empty()) return "NUL";
  std::error_code error;
  const auto log = folder / L"bridge.log";
  if (std::filesystem::file_size(log, error) > kLogLimit && !error) {
    std::filesystem::rename(log, folder / L"bridge.old.log", error);
  }
  return log.string();
}

// The Bluetooth HID instances this bridge hid, so a crashed run's leftovers are revealed and nothing the
// player hid in HidHide themselves is ever touched.
class HiddenList {
public:
  HiddenList() {
    if (const auto folder = state_folder(); !folder.empty()) path_ = folder / L"hidden.txt";
  }

  void add(const std::string &instance) {
    std::lock_guard lock(mutex_);
    auto items = read();
    items.insert(instance);
    if (!write(items)) throw std::runtime_error("could not save the HidHide recovery list");
  }
  // DeviceGuard can only log a failed unhide in its destructor. Retry before forgetting the instance.
  void release(const std::string &instance, vds::Logger &logger) {
    try {
      vds::win::hidhide::unhide_device(instance);
    } catch (const std::exception &error) {
      logger.log(vds::LogScope::Bluetooth, vds::LogLevel::Warn,
                 "keeping instance for the next cleanup: " + instance + ": " + error.what());
      return;
    }
    std::lock_guard lock(mutex_);
    auto items = read();
    items.erase(instance);
    write(items);
  }
  // Reveals every instance a previous run left hidden.
  void reveal_all(vds::Logger &logger) {
    std::lock_guard lock(mutex_);
    auto items = read();
    for (auto it = items.begin(); it != items.end();) {
      try {
        vds::win::hidhide::unhide_device(*it);
        logger.log(vds::LogScope::Bluetooth, vds::LogLevel::Info, "revealed leftover instance=" + *it);
        it = items.erase(it);
      } catch (const std::exception &error) {
        logger.log(vds::LogScope::Bluetooth, vds::LogLevel::Warn,
                   "failed to reveal leftover instance=" + *it + ": " + error.what());
        ++it;
      }
    }
    write(items);
  }

private:
  std::set<std::string> read() const {
    if (path_.empty()) return memory_;
    std::set<std::string> items;
    std::ifstream file(path_);
    for (std::string line; std::getline(file, line);) {
      while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
      if (!line.empty()) items.insert(line);
    }
    return items;
  }
  bool write(const std::set<std::string> &items) {
    if (path_.empty()) {
      memory_ = items;
      return true;
    }
    std::error_code error;
    if (items.empty()) {
      std::filesystem::remove(path_, error);
      return !error;
    }
    const auto temp = path_.wstring() + L".tmp";
    std::ofstream file(std::filesystem::path(temp), std::ios::trunc);
    for (const auto &item : items) file << item << '\n';
    file.close();
    return file && MoveFileExW(temp.c_str(), path_.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
  }

  std::filesystem::path path_;
  std::set<std::string> memory_;
  std::mutex mutex_;
};

// One client's line channel: commands in (queued, signalled through an event), events out.
class Channel {
public:
  Channel() : command_event_(CreateEventA(nullptr, TRUE, FALSE, nullptr)) {
    if (!command_event_) throw std::runtime_error("failed to create command event");
  }
  virtual ~Channel() = default;
  HANDLE command_event() const { return command_event_.get(); }
  virtual void send(std::string_view line) = 0;
  virtual void close() = 0;

  // Takes the queued lines; `closed` turns true once the client is gone.
  std::vector<std::string> take(bool &closed) {
    std::lock_guard lock(mutex_);
    std::vector<std::string> lines;
    lines.swap(lines_);
    closed = closed_;
    ResetEvent(command_event_.get());
    return lines;
  }

protected:
  void received(std::string line) {
    std::lock_guard lock(mutex_);
    lines_.push_back(std::move(line));
    SetEvent(command_event_.get());
  }
  void ended() {
    std::lock_guard lock(mutex_);
    closed_ = true;
    SetEvent(command_event_.get());
  }
  // Splits a byte stream into lines; an over-long line drops the client (the protocol's lines are short).
  bool feed(std::string &pending, const char *bytes, std::size_t size) {
    pending.append(bytes, size);
    for (std::size_t end; (end = pending.find('\n')) != std::string::npos;) {
      std::string line = pending.substr(0, end);
      pending.erase(0, end + 1);
      while (!line.empty() && line.back() == '\r') line.pop_back();
      if (!line.empty()) received(std::move(line));
    }
    return pending.size() <= 64 * 1024;
  }

private:
  UniqueHandle command_event_;
  std::mutex mutex_;
  std::vector<std::string> lines_;
  bool closed_ = false;
};

class PipeChannel final : public Channel {
public:
  explicit PipeChannel(UniqueHandle pipe) : pipe_(std::move(pipe)), stop_(CreateEventA(nullptr, TRUE, FALSE, nullptr)) {
    reader_ = std::thread([this] { read_loop(); });
  }
  ~PipeChannel() override {
    close();
    if (reader_.joinable()) reader_.join();
  }
  void send(std::string_view line) override {
    std::lock_guard lock(write_mutex_);
    std::string data(line);
    data.push_back('\n');
    UniqueHandle event(CreateEventA(nullptr, TRUE, FALSE, nullptr));
    OVERLAPPED overlapped{};
    overlapped.hEvent = event.get();
    DWORD written = 0;
    if (!WriteFile(pipe_.get(), data.data(), static_cast<DWORD>(data.size()), &written, &overlapped)) {
      if (GetLastError() != ERROR_IO_PENDING) return;
      HANDLE handles[] = {event.get(), stop_.get()};
      if (WaitForMultipleObjects(2, handles, FALSE, 5000) != WAIT_OBJECT_0) {
        CancelIoEx(pipe_.get(), &overlapped);
        GetOverlappedResult(pipe_.get(), &overlapped, &written, TRUE);
        return;
      }
      GetOverlappedResult(pipe_.get(), &overlapped, &written, FALSE);
    }
  }
  void close() override { SetEvent(stop_.get()); }

private:
  void read_loop() {
    std::string pending;
    char buffer[4096];
    UniqueHandle event(CreateEventA(nullptr, TRUE, FALSE, nullptr));
    for (;;) {
      OVERLAPPED overlapped{};
      overlapped.hEvent = event.get();
      ResetEvent(event.get());
      DWORD read = 0;
      if (!ReadFile(pipe_.get(), buffer, sizeof buffer, &read, &overlapped)) {
        const DWORD error = GetLastError();
        if (error == ERROR_MORE_DATA) {
          // Byte mode: does not happen; treat like data.
        } else if (error != ERROR_IO_PENDING) {
          break;
        } else {
          HANDLE handles[] = {event.get(), stop_.get()};
          if (WaitForMultipleObjects(2, handles, FALSE, INFINITE) != WAIT_OBJECT_0) {
            CancelIoEx(pipe_.get(), &overlapped);
            GetOverlappedResult(pipe_.get(), &overlapped, &read, TRUE);
            break;
          }
          if (!GetOverlappedResult(pipe_.get(), &overlapped, &read, FALSE) && GetLastError() != ERROR_MORE_DATA) break;
        }
      }
      if (read == 0) continue;
      if (!feed(pending, buffer, read)) break;
    }
    ended();
  }

  UniqueHandle pipe_;
  UniqueHandle stop_;
  std::mutex write_mutex_;
  std::thread reader_;
};

class StdioChannel final : public Channel {
public:
  StdioChannel() {
    reader_ = std::thread([this] {
      std::string pending;
      char buffer[4096];
      HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
      DWORD read = 0;
      while (ReadFile(input, buffer, sizeof buffer, &read, nullptr) && read > 0) {
        if (!feed(pending, buffer, read)) break;
      }
      ended();
    });
    reader_.detach(); // A blocking console read cannot be cancelled portably; the process ends with it.
  }
  void send(std::string_view line) override {
    std::lock_guard lock(write_mutex_);
    std::string data(line);
    data.push_back('\n');
    DWORD written = 0;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), data.data(), static_cast<DWORD>(data.size()), &written, nullptr);
  }
  void close() override {}

private:
  std::mutex write_mutex_;
  std::thread reader_;
};

struct PadWorker {
  pad_test::Control test;
  std::string address;
  std::string instance;
  unsigned port = 0;
  bool edge = false;
  bool hid_by_us = false;
  std::string last_error;
  UniqueHandle done_event;
  std::thread thread;
  std::atomic_bool stop_requested = false;
  std::atomic_bool done = false;
  std::atomic_bool started = false;
};

void apply_settings(const protocol::LiveSettings &settings) {
  g_speaker_enabled = settings.speaker;
  g_mic_enabled = settings.mic;
  g_haptics_gain = settings.haptics_gain;
  vds::win::rumble_gain_percent = settings.haptics_gain;
  g_speaker_volume = settings.speaker_volume;
}

// Bridges every connected Bluetooth DualSense until the client asks to stop or goes away.
void run_session(Channel &channel, vds::Logger &logger, HiddenList &hidden) {
  if (!vds::win::usbip::client_available()) {
    channel.send(protocol::errorEvent("driver_missing", kWindowsVirtualPortProviderUnavailable));
    return;
  }
  if (!vds::win::hidhide::provider_available()) {
    channel.send(protocol::errorEvent("hidhide_missing", kWindowsHidHideProviderUnavailable));
    return;
  }
  try {
    vds::win::hidhide::register_daemon(); // Whitelists this program, and only it, in HidHide.
  } catch (const std::exception &error) {
    channel.send(protocol::errorEvent("hidhide_missing", error.what()));
    return;
  }
  hidden.reveal_all(logger);

  protocol::LiveSettings settings;
  apply_settings(settings);
  std::atomic_uint32_t trace_flags = 0;
  std::vector<std::unique_ptr<PadWorker>> workers;
  std::map<std::string, Clock::time_point> retry_after;
  std::map<std::string, std::string> reported_errors;
  std::mutex send_mutex;
  const auto send = [&](const std::string &line) {
    std::lock_guard lock(send_mutex);
    channel.send(line);
  };
  send(protocol::readyEvent("usbip-win2"));
  logger.log(vds::LogScope::Daemon, vds::LogLevel::Info, "launchme session started");

  bool stop = false;
  bool scan = true;
  auto next_scan = Clock::now();
  while (!stop && !g_stop_requested) {
    // Retire finished workers.
    for (auto it = workers.begin(); it != workers.end();) {
      PadWorker &worker = **it;
      if (!worker.done.load()) { ++it; continue; }
      if (worker.thread.joinable()) worker.thread.join();
      if (worker.hid_by_us) hidden.release(worker.instance, logger);
      if (worker.started.load()) send(protocol::padDetachedEvent(worker.address));
      if (!worker.last_error.empty()) {
        retry_after[worker.address] = Clock::now() + kFailedPadRetry;
        // A pad that never came up is worth one error line per distinct reason; a running pad that drops
        // (turned off, out of range) is just a detach.
        if (!worker.started.load() && reported_errors[worker.address] != worker.last_error) {
          reported_errors[worker.address] = worker.last_error;
          send(protocol::errorEvent("bt_io", worker.last_error));
        }
      } else {
        reported_errors.erase(worker.address);
      }
      it = workers.erase(it);
      scan = true;
    }

    if (scan || Clock::now() >= next_scan) {
      scan = false;
      next_scan = Clock::now() + kRescanInterval;
      try {
        const auto hid_devices = list_hid_bluetooth_devices();
        for (const auto &device : list_bluetooth_controller_devices()) {
          if (!device.profile_valid || device.address.empty() || !device.bluetooth_connected) continue;
          const std::string address = vds::normalize_bluetooth_address(device.address);
          if (std::any_of(workers.begin(), workers.end(), [&](const auto &w) { return w->address == address; })) continue;
          if (const auto wait = retry_after.find(address); wait != retry_after.end() && Clock::now() < wait->second) continue;
          const auto connected = find_connected_bluetooth_device(address, hid_devices);
          if (!connected) continue;
          unsigned port = vds::kMaxPortCount;
          for (unsigned candidate = 0; candidate < vds::kMaxPortCount; ++candidate) {
            if (std::none_of(workers.begin(), workers.end(), [&](const auto &w) { return w->port == candidate; })) {
              port = candidate;
              break;
            }
          }
          if (port == vds::kMaxPortCount) break;

          auto worker = std::make_unique<PadWorker>();
          worker->address = address;
          worker->instance = connected->instance_path;
          worker->port = port;
          worker->edge = device.profile == VDS_PROFILE_DSE;
          worker->done_event.reset(CreateEventA(nullptr, TRUE, FALSE, nullptr));
          if (!worker->instance.empty() && !vds::win::hidhide::device_hidden(worker->instance)) {
            hidden.add(worker->instance); // Before the session hides it: a crash in between still reveals it.
            worker->hid_by_us = true;
          }
          vds::ControllerConfig config;
          config.address = address;
          config.profile = worker->edge ? vds::ControllerProfile::Dse : vds::ControllerProfile::Ds5;
          config.ports = {port};
          PadWorker *raw = worker.get();
          raw->thread = std::thread([raw, config, &logger, &trace_flags, &send] {
            run_configured_bridge_worker(raw->test, config, raw->address, logger, raw->stop_requested, raw->done,
                                         raw->last_error, trace_flags, [&] {
                                           raw->started = true;
                                           send(protocol::padAttachedEvent(raw->address, raw->edge,
                                                                           static_cast<int>(raw->port)));
                                         });
            SetEvent(raw->done_event.get());
          });
          logger.log(vds::LogScope::Daemon, vds::LogLevel::Info,
                     "pad worker launched address=" + address + " port=" + std::to_string(port));
          workers.push_back(std::move(worker));
        }
      } catch (const std::exception &error) {
        logger.log(vds::LogScope::Daemon, vds::LogLevel::Error, std::string("scan failed: ") + error.what());
      }
    }

    std::vector<HANDLE> handles{channel.command_event()};
    if (g_stop_event) handles.push_back(g_stop_event);
    for (const auto &worker : workers) handles.push_back(worker->done_event.get());
    bool testing = false;
    for (const auto &worker : workers)
      testing |= worker->test.poll(worker->address, send);
    const auto wait = std::chrono::duration_cast<std::chrono::milliseconds>(next_scan - Clock::now()).count();
    WaitForMultipleObjects(static_cast<DWORD>(std::min<std::size_t>(handles.size(), MAXIMUM_WAIT_OBJECTS)),
                           handles.data(), FALSE, static_cast<DWORD>(std::clamp<long long>(wait, 0, testing ? 75 : 2000)));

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
            if (worker->started && worker->address == command.mac) worker->test.start(command);
          break;
        case protocol::CommandKind::led:
        case protocol::CommandKind::dsx:
          for (const auto &worker : workers) {
            if (worker->address == command.mac ||
                dualsense_effects::normalizeMacKey(worker->address) == dualsense_effects::normalizeMacKey(command.mac))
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
    if (closed) stop = true;
  }

  // Fail-open: every session ends, its DeviceGuard reveals the pad and its port detaches.
  logger.log(vds::LogScope::Daemon, vds::LogLevel::Info, "launchme session ending");
  for (auto &worker : workers) worker->stop_requested = true;
  for (auto &worker : workers) {
    if (worker->thread.joinable()) worker->thread.join();
    if (worker->hid_by_us) hidden.release(worker->instance, logger);
    if (worker->started.load()) send(protocol::padDetachedEvent(worker->address));
  }
  workers.clear();
  hidden.reveal_all(logger);
}

UniqueHandle create_pipe() {
  PSECURITY_DESCRIPTOR descriptor = nullptr;
  if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(kPipeSddl, SDDL_REVISION_1, &descriptor, nullptr)) {
    throw std::runtime_error("failed to build the pipe's security: " + win32_error_message(GetLastError()));
  }
  SECURITY_ATTRIBUTES attributes{sizeof attributes, descriptor, FALSE};
  // FIRST_PIPE_INSTANCE: if another process already owns the name, fail instead of sharing it.
  UniqueHandle pipe(CreateNamedPipeW(kPipeName, PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
                                     PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1,
                                     16 * 1024, 16 * 1024, 0, &attributes));
  const DWORD error = GetLastError();
  LocalFree(descriptor);
  if (!pipe) throw std::runtime_error("failed to create " + std::string("the launchme pipe: ") + win32_error_message(error));
  return pipe;
}

// Waits for launchme to connect, up to kClientWait or the service's stop.
bool wait_for_client(HANDLE pipe) {
  UniqueHandle event(CreateEventA(nullptr, TRUE, FALSE, nullptr));
  OVERLAPPED overlapped{};
  overlapped.hEvent = event.get();
  if (ConnectNamedPipe(pipe, &overlapped)) return true;
  const DWORD error = GetLastError();
  if (error == ERROR_PIPE_CONNECTED) return true;
  if (error != ERROR_IO_PENDING) return false;
  std::vector<HANDLE> handles{event.get()};
  if (g_stop_event) handles.push_back(g_stop_event);
  const DWORD result = WaitForMultipleObjects(static_cast<DWORD>(handles.size()), handles.data(), FALSE,
                                              static_cast<DWORD>(std::chrono::milliseconds(kClientWait).count()));
  if (result == WAIT_OBJECT_0) {
    DWORD ignored = 0;
    return GetOverlappedResult(pipe, &overlapped, &ignored, FALSE) != FALSE;
  }
  CancelIoEx(pipe, &overlapped);
  DWORD ignored = 0;
  GetOverlappedResult(pipe, &overlapped, &ignored, TRUE);
  return false;
}

int run_service_session() {
  vds::Logger logger(open_log_path());
  HiddenList hidden;
  try {
    TimerResolutionGuard timer_resolution(kWindowsTimerResolutionMs);
    if (vds::win::hidhide::provider_available()) hidden.reveal_all(logger);
    UniqueHandle pipe = create_pipe();
    update_service_status(SERVICE_RUNNING);
    logger.log(vds::LogScope::Daemon, vds::LogLevel::Info, "service waiting for launchme");
    if (!wait_for_client(pipe.get())) {
      logger.log(vds::LogScope::Daemon, vds::LogLevel::Info, "no launchme connected, stopping");
      return 0;
    }
    PipeChannel channel(std::move(pipe));
    run_session(channel, logger, hidden);
    return 0;
  } catch (const std::exception &error) {
    logger.log(vds::LogScope::Daemon, vds::LogLevel::Error, std::string("service failed: ") + error.what());
    try {
      if (vds::win::hidhide::provider_available()) hidden.reveal_all(logger);
    } catch (...) {
    }
    return 1;
  }
}

void WINAPI launchme_service_main(DWORD, LPWSTR *) {
  g_service_status_handle = RegisterServiceCtrlHandlerExA(kServiceName, service_control_handler, nullptr);
  if (g_service_status_handle == nullptr) return;
  UniqueHandle stop_event(CreateEventA(nullptr, TRUE, FALSE, nullptr));
  g_stop_event = stop_event.get();
  update_service_status(SERVICE_START_PENDING, ERROR_SUCCESS, 5000);
  g_service_exit_code = static_cast<DWORD>(run_service_session());
  g_stop_event = nullptr;
  update_service_status(SERVICE_STOPPED,
                        g_service_exit_code == 0 ? ERROR_SUCCESS : ERROR_SERVICE_SPECIFIC_ERROR);
}

bool elevated() {
  HANDLE token = nullptr;
  if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
  TOKEN_ELEVATION elevation{};
  DWORD size = 0;
  const bool result = GetTokenInformation(token, TokenElevation, &elevation, sizeof elevation, &size) && elevation.TokenIsElevated;
  CloseHandle(token);
  return result;
}

void stop_service(SC_HANDLE service) {
  SERVICE_STATUS status{};
  if (!ControlService(service, SERVICE_CONTROL_STOP, &status)) return;
  for (int i = 0; i < 100 && QueryServiceStatus(service, &status) && status.dwCurrentState != SERVICE_STOPPED; ++i) Sleep(100);
}

// Exit codes of --install-service / --uninstall-service, read by launchme's setup.
enum InstallExit : int { install_ok = 0, install_failed = 1, install_not_elevated = 2, install_copy_failed = 3 };

int install_service() {
  if (!elevated()) return install_not_elevated;
  if (!prepare_state_folder()) return install_failed;
  vds::Logger logger(open_log_path());
  const auto source = module_path();
  const auto target = service_program_path();
  if (source.empty() || target.empty()) return install_failed;

  SC_HANDLE manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CREATE_SERVICE | SC_MANAGER_CONNECT);
  if (!manager) return install_failed;
  SC_HANDLE service = OpenServiceW(manager, kServiceNameW, SERVICE_ALL_ACCESS);
  if (service) stop_service(service); // The running copy cannot be replaced.

  std::error_code error;
  std::filesystem::create_directories(target.parent_path(), error);
  if (!std::filesystem::equivalent(source, target, error)) {
    // Copy beside, then replace: a half-written program never becomes the service.
    const auto staged = std::filesystem::path(target).replace_extension(L".new");
    if (!CopyFileW(source.c_str(), staged.c_str(), FALSE) ||
        !MoveFileExW(staged.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
      logger.log(vds::LogScope::Daemon, vds::LogLevel::Error,
                 "failed to copy the bridge: " + win32_error_message(GetLastError()));
      if (service) CloseServiceHandle(service);
      CloseServiceHandle(manager);
      return install_copy_failed;
    }
  }

  const std::wstring command = L"\"" + target.wstring() + L"\" --service";
  if (service) {
    if (!ChangeServiceConfigW(service, SERVICE_WIN32_OWN_PROCESS, SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL,
                              command.c_str(), nullptr, nullptr, nullptr, nullptr, nullptr, kServiceDisplayName)) {
      CloseServiceHandle(service);
      CloseServiceHandle(manager);
      return install_failed;
    }
  } else {
    service = CreateServiceW(manager, kServiceNameW, kServiceDisplayName, SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS,
                             SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL, command.c_str(), nullptr, nullptr, nullptr,
                             nullptr, nullptr);
    if (!service) {
      CloseServiceHandle(manager);
      return install_failed;
    }
  }
  SERVICE_DESCRIPTIONW description{const_cast<LPWSTR>(kServiceDescription)};
  ChangeServiceConfig2W(service, SERVICE_CONFIG_DESCRIPTION, &description);
  // A crashed bridge comes back once, reveals what it hid and stops when launchme does not reconnect.
  SC_ACTION actions[] = {{SC_ACTION_RESTART, 2000}, {SC_ACTION_NONE, 0}};
  SERVICE_FAILURE_ACTIONSW failure{86400, nullptr, nullptr, 2, actions};
  ChangeServiceConfig2W(service, SERVICE_CONFIG_FAILURE_ACTIONS, &failure);
  PSECURITY_DESCRIPTOR descriptor = nullptr;
  bool secured = false;
  if (ConvertStringSecurityDescriptorToSecurityDescriptorW(kServiceSddl, SDDL_REVISION_1, &descriptor, nullptr)) {
    secured = SetServiceObjectSecurity(service, DACL_SECURITY_INFORMATION, descriptor) != FALSE;
    LocalFree(descriptor);
  }
  CloseServiceHandle(service);
  CloseServiceHandle(manager);
  if (!secured) return install_failed;
  logger.log(vds::LogScope::Daemon, vds::LogLevel::Info, "service registered program=" + target.string());
  return install_ok;
}

int uninstall_service() {
  SC_HANDLE manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
  if (!manager) return install_failed;
  SC_HANDLE probe = OpenServiceW(manager, kServiceNameW, SERVICE_QUERY_STATUS);
  CloseServiceHandle(manager);
  if (!probe) return install_ok; // Nothing registered: nothing to undo (and no UAC prompt).
  CloseServiceHandle(probe);
  if (!elevated()) {
    // Launchme's uninstaller runs as the user: ask once for the administrator the removal needs.
    const auto self = module_path();
    SHELLEXECUTEINFOW info{sizeof info};
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
    info.lpVerb = L"runas";
    info.lpFile = self.c_str();
    info.lpParameters = L"--uninstall-service";
    info.nShow = SW_HIDE;
    if (!ShellExecuteExW(&info) || !info.hProcess) return install_not_elevated;
    WaitForSingleObject(info.hProcess, 120000);
    DWORD code = install_failed;
    GetExitCodeProcess(info.hProcess, &code);
    CloseHandle(info.hProcess);
    return static_cast<int>(code);
  }
  vds::Logger logger("NUL"); // The state folder (and its log) goes below.
  manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
  if (!manager) return install_failed;
  SC_HANDLE service = OpenServiceW(manager, kServiceNameW, SERVICE_ALL_ACCESS);
  int result = install_ok;
  if (service) {
    stop_service(service);
    if (!DeleteService(service) && GetLastError() != ERROR_SERVICE_MARKED_FOR_DELETE) result = install_failed;
    CloseServiceHandle(service);
  }
  CloseServiceHandle(manager);
  try {
    HiddenList hidden;
    if (vds::win::hidhide::provider_available()) hidden.reveal_all(logger);
  } catch (...) {
  }
  // The program copy goes too; its folder only if empty.
  const auto target = service_program_path();
  std::error_code error;
  if (!target.empty()) {
    if (!std::filesystem::remove(target, error) && std::filesystem::exists(target, error)) {
      MoveFileExW(target.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
    }
    std::filesystem::remove(target.parent_path(), error);
  }
  if (const auto folder = state_folder(); !folder.empty()) {
    for (const auto *name : {L"bridge.log", L"bridge.old.log", L"hidden.txt.tmp"})
      std::filesystem::remove(folder / name, error);
    std::filesystem::remove(folder, error); // Only if empty. Preserve any outstanding recovery list.
  }
  return result;
}

int run_stdio() {
  if (!elevated()) {
    std::cerr << "error: --stdio needs an elevated console (HidHide and usbip-win2 need an administrator)\n";
    return install_not_elevated;
  }
  UniqueHandle stop_event(CreateEventA(nullptr, TRUE, FALSE, nullptr));
  g_stop_event = stop_event.get();
  SetConsoleCtrlHandler(console_handler, TRUE);
  vds::Logger logger(open_log_path());
  HiddenList hidden;
  TimerResolutionGuard timer_resolution(kWindowsTimerResolutionMs);
  StdioChannel channel;
  run_session(channel, logger, hidden);
  g_stop_event = nullptr;
  return 0;
}

} // namespace

int main(int argc, char **argv) {
  const std::string_view mode = argc > 1 ? std::string_view(argv[1]) : std::string_view{};
  try {
    if (mode == "--service") {
      SERVICE_TABLE_ENTRYW table[] = {{const_cast<LPWSTR>(kServiceNameW), launchme_service_main}, {nullptr, nullptr}};
      return StartServiceCtrlDispatcherW(table) ? static_cast<int>(g_service_exit_code) : 1;
    }
    if (mode == "--install-service") return install_service();
    if (mode == "--uninstall-service") return uninstall_service();
    if (mode == "--stdio") return run_stdio();
  } catch (const std::exception &error) {
    std::cerr << "error: " << error.what() << "\n";
    return 1;
  }
  std::cerr << "launchme_dualsense_bridge: started by launchme (Settings, Controllers, DualSense over Bluetooth).\n"
               "  --install-service    register the bridge service (administrator)\n"
               "  --uninstall-service  remove it\n"
               "  --stdio              run one session on stdin/stdout (administrator, for debugging)\n";
  return 2;
}
