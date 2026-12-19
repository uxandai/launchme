// SPDX-License-Identifier: MIT
// Copyright (C) 2026 Jihong Min <hurryman2212@gmail.com>
#pragma once

#include <memory>
#include <string>

namespace vds {
class Logger;
}

namespace vds::win::hidhide {

bool provider_available();
std::string provider_path();
void register_daemon();
// Added for launchme: whether HidHide hides an instance now, and revealing one that a crashed bridge left
// hidden (launchme_dualsense_bridge keeps its own list of the instances it hid).
bool device_hidden(const std::string &instance_path);
void unhide_device(const std::string &instance_path);

class DeviceGuard {
public:
  DeviceGuard(std::string instance_path, Logger &logger);
  ~DeviceGuard();

  DeviceGuard(const DeviceGuard &) = delete;
  DeviceGuard &operator=(const DeviceGuard &) = delete;

private:
  std::string instance_path_;
  Logger &logger_;
  bool hide_added_ = false;
};

std::unique_ptr<DeviceGuard> hide_device(std::string instance_path,
                                         Logger &logger);

} // namespace vds::win::hidhide
