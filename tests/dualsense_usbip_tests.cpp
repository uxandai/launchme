// Linux only. Speak USB/IP to a virtual pad in memory, without attaching anything to the kernel.
#include "usbip_device_linux.hpp"
#include "vds_log.hh"
#include "vds/ds5_usb.h"

#include <arpa/inet.h>
#include <sys/socket.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>

namespace {
using Header = std::array<uint32_t, 12>;

bool submit(int fd, uint32_t seq, uint32_t endpoint, uint32_t length) {
    Header header{htonl(1), htonl(seq), htonl(0x10001), htonl(1), htonl(endpoint), 0, htonl(length)};
    if (!endpoint) {
        const uint8_t get_device[] = {0x80, 6, 0, 1, 0, 0, 18, 0};
        std::memcpy(&header[10], get_device, sizeof get_device);
    }
    return send(fd, &header, sizeof header, MSG_NOSIGNAL) == sizeof header;
}

bool receive(int fd, uint32_t seq, std::span<uint8_t> data) {
    Header reply{};
    return recv(fd, &reply, sizeof reply, MSG_WAITALL) == sizeof reply &&
           ntohl(reply[0]) == 3 && ntohl(reply[1]) == seq && reply[5] == 0 &&
           ntohl(reply[6]) == data.size() &&
           recv(fd, data.data(), data.size(), MSG_WAITALL) == static_cast<ssize_t>(data.size());
}

int check(uint32_t profile, uint16_t product, vds::Logger& logger) {
    launchme_bridge::UsbipDevice pad(profile, logger);
    pad.start();
    const int fd = pad.kernel_socket();
    std::array<uint8_t, 18> descriptor{};
    if (!submit(fd, 1, 0, descriptor.size()) || !receive(fd, 1, descriptor) || !pad.attached()) return 1;
    if (descriptor[8] != 0x4c || descriptor[9] != 5 || (descriptor[10] | descriptor[11] << 8) != product) return 2;

    // A pending HID read must not stall endpoint zero.
    std::array<uint8_t, 64> input{}, result{};
    input[0] = 1;
    input[1] = 127;
    if (!submit(fd, 2, VDS_USB_HID_IN_ENDPOINT & 15, input.size()) ||
        !submit(fd, 3, 0, descriptor.size()) || !receive(fd, 3, descriptor)) return 3;
    pad.bridge_channel().write(VDS_FRAME_USB_HID_IN, input);
    if (!receive(fd, 2, result) || result != input) return 4;
    pad.close_kernel_socket();
    try {
        pad.bridge_channel().read();
        return 5;
    } catch (const std::runtime_error&) {
        // The helper connection must be released even if Bluetooth is still connected.
    }
    return 0;
}
}

int main() {
    vds::Logger logger("/dev/null");
    if (const int result = check(VDS_PROFILE_DS5, 0x0ce6, logger)) return result;
    if (const int result = check(VDS_PROFILE_DSE, 0x0df2, logger)) return 10 + result;
    return 0;
}
