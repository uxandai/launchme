// Windows side of radios.hpp: Windows.Devices.Radios.
#include "radios.hpp"
#include "wifi.hpp"

#include <winrt/Windows.Devices.Radios.h>
#include <winrt/Windows.Foundation.Collections.h>

#include <chrono>
#include <thread>

namespace radios {
namespace {
using namespace winrt::Windows::Devices::Radios;

// Its own thread: the calls are waited for, which a worker in a single-threaded apartment must not do.
template <class Work> void apart(Work work) {
    std::thread([&] {
        try {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
            try { work(); } catch (const winrt::hresult_error&) {} // No radios service, or its answer took too long.
            winrt::uninit_apartment();
        } catch (const winrt::hresult_error&) {}
    }).join();
}
template <class Operation> auto wait(const Operation& operation) {
    if (operation.wait_for(std::chrono::seconds(5)) != winrt::Windows::Foundation::AsyncStatus::Completed) {
        operation.Cancel();
        throw winrt::hresult_canceled();
    }
    return operation.GetResults();
}
}

Status read() {
    Status status;
    apart([&] {
        for (const auto& radio : wait(winrt::Windows::Devices::Radios::Radio::GetRadiosAsync())) {
            const auto kind = radio.Kind();
            if (kind != RadioKind::WiFi && kind != RadioKind::Bluetooth) continue;
            auto& one = kind == RadioKind::WiFi ? status.wifi : status.bluetooth;
            const auto state = radio.State();
            one.present = true;
            one.on = one.on || state == RadioState::On;
            // Disabled: by a hardware switch or the administrator.
            one.switchable = one.switchable || state == RadioState::On || state == RadioState::Off;
        }
    });
    if (status.wifi.on) status.signal = wifiStrength();
    return status;
}

bool set(Kind kind, bool on) {
    bool done = false;
    apart([&] {
        if (wait(winrt::Windows::Devices::Radios::Radio::RequestAccessAsync()) != RadioAccessStatus::Allowed) return;
        const auto wanted = kind == Kind::wifi ? RadioKind::WiFi : RadioKind::Bluetooth;
        for (const auto& radio : wait(winrt::Windows::Devices::Radios::Radio::GetRadiosAsync()))
            if (radio.Kind() == wanted && wait(radio.SetStateAsync(on ? RadioState::On : RadioState::Off)) == RadioAccessStatus::Allowed) done = true;
    });
    return done;
}
}
