// The controller services of the Linux build that have no macOS counterpart. Pads themselves are read by SDL
// (game_controllers_linux.cpp), which has its own Steam Controller and DualSense drivers; Bluetooth pairing is
// System Settings' job, so BlueZ's session reports that it is not there.
#include "../i18n/i18n.hpp"
#include "../platform/bluez.hpp"
#include "../platform/dualsense_bridge.hpp"
#include "../platform/steam_controller.hpp"

namespace bluez {
bool gamepad(const Device& device) { return device.icon == "input-gaming"; }
bool audio(const Device&) { return false; }
std::optional<std::pair<uint16_t, uint16_t>> modalias(std::string_view) { return {}; }
std::string shortError(std::string_view name) { return std::string(name); }
Session::Session() = default;
Session::~Session() = default;
Objects Session::objects() { return {}; }
std::string Session::call(const std::string&, const char*, const char*, const std::function<bool()>&, uint64_t) { return "Unavailable"; }
bool Session::startDiscovery(const std::string&) { return false; }
void Session::stopDiscovery(const std::string&) {}
}

namespace steam_controller {
struct Reader::Worker {};
Reader::Reader(void*) {}
Reader::~Reader() = default;
std::vector<Pad> pads() { return {}; }
bool active() { return false; }
bool known(const std::wstring&) { return false; }
void click(const std::wstring&) {}
}

namespace dualsense_bridge {
Backend systemBackend() {
    const auto status = [] {
        Status result;
        result.supported = false;
        result.detail = trKey(L"Na macOS gry widzą pada tak, jak pokazuje go system.");
        return result;
    };
    return {status,
            [](const Report&, const std::atomic_bool&) { Progress result; result.outcome = Outcome::failed; return result; },
            [] { return std::filesystem::path{}; },
            [](LineHandler, ExitHandler, std::wstring& error) {
                error = trKey(L"Na macOS gry widzą pada tak, jak pokazuje go system.");
                return std::unique_ptr<Client>{};
            },
            {}};
}
}
