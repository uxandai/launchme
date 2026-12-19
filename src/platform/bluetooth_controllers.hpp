#pragma once
#include "../model/devices.hpp"
#include <functional>

#ifdef _WIN32
// Resolve the transport on the enumeration worker, also for the live census.
void resolveControllerConnections(std::vector<devices::Controller>& pads);
#endif

// Connected controllers plus remembered Classic Bluetooth gamepads. These rows
// belong only to the devices panel, never to the couch counter or input reader.
std::vector<devices::Controller> controllerPanelControllers();
std::wstring setBluetoothControllerConnection(const std::wstring& id, bool connect,
                                             const std::function<bool()>& cancelled);
