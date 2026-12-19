/* SPDX-License-Identifier: GPL-3.0-or-later */
/* launchme: the line protocol between launchme_dualsense_bridge (the user's process) and
 * launchme-dualsense-helper (root, started by systemd on its socket). Shared by the C helper and the C++ bridge.
 *
 * One request per SOCK_SEQPACKET datagram, one reply line each; a file descriptor travels with a line as SCM_RIGHTS:
 *   hello <version>          -> ok <version>                  (the first line; a different version is refused)
 *   hide <hid device>        -> ok, with the pad's hidraw     (the pad is hidden from everyone else first)
 *   attach                   -> ok <vhci port>                (the line carries the bridge's USB/IP socket)
 *   reveal <hid device>      -> ok
 * Errors come back as "err <text>". Everything a connection hid is revealed when it closes (fail-open), and the
 * ports it attached are detached. <hid device> is the HID bus name of a Bluetooth DualSense, 0005:054C:0CE6.000N
 * (0DF2 for the Edge). */
#ifndef LAUNCHME_DUALSENSE_HELPER_PROTOCOL_H
#define LAUNCHME_DUALSENSE_HELPER_PROTOCOL_H

#define LAUNCHME_HELPER_PROTOCOL_VERSION 1
#define LAUNCHME_HELPER_SOCKET "/run/launchme-dualsense/helper.sock"
#define LAUNCHME_HELPER_CONFIG "/etc/launchme-dualsense/helper.conf"
#define LAUNCHME_HELPER_MAX_LINE 256

#endif
