/* SPDX-License-Identifier: GPL-3.0-or-later */
/* launchme-dualsense-helper's pure parts (text in, text out), kept apart so they are tested without root. */
#ifndef LAUNCHME_DUALSENSE_HELPER_LOGIC_H
#define LAUNCHME_DUALSENSE_HELPER_LOGIC_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A Bluetooth DualSense's HID bus name: 0005:054C:0CE6.XXXX or 0005:054C:0DF2.XXXX (hex, either case). */
int helper_valid_hid_name(const char *name);

/* The first free high-speed port in one of vhci_hcd's status files (status, status.1, ...), or -1. Reads both
 * the current layout ("hub port sta spd ...", rows "hs  0000 004 ...") and the old one ("prt sta spd ...").
 * A port is free while its state is 4 (VDEV_ST_NULL). */
int helper_free_vhci_port(const char *status_text);

/* Whether `port` is listed in `status_text` as in use (any state but free). */
int helper_vhci_port_used(const char *status_text, int port);

/* The udev rules that keep the listed pads' hidraw and input nodes root-only (no uaccess ACL): one rule per
 * name, `count` names. Written to /run (gone at reboot: fail-open). Returns the length written, or -1 when
 * `size` is too small. */
int helper_hide_rules(const char *const *names, size_t count, char *out, size_t size);

/* "uid=<n>" from the helper's config text; -1 when absent or malformed. */
long helper_config_uid(const char *config_text);

/* Splits a request line into its verb and argument (in place): returns the verb, sets *argument ("" when none).
 * Trailing CR/LF are dropped. */
char *helper_split_request(char *line, char **argument);

#ifdef __cplusplus
}
#endif

#endif
