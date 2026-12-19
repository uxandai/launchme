/* SPDX-License-Identifier: GPL-3.0-or-later */
/* launchme-dualsense-helper's pure parts; see helper_logic.h. */
#include "helper_logic.h"

#include <ctype.h>
#include <errno.h>
#ifdef _WIN32
#define strncasecmp _strnicmp
#else
#include <strings.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int hex_digit(char c) { return isxdigit((unsigned char)c) != 0; }

int helper_valid_hid_name(const char *name) {
    if (name == NULL || strlen(name) != 19) return 0;
    if (strncmp(name, "0005:", 5) != 0) return 0;
    if (strncasecmp(name + 5, "054C:", 5) != 0) return 0;
    if (strncasecmp(name + 10, "0CE6.", 5) != 0 && strncasecmp(name + 10, "0DF2.", 5) != 0) return 0;
    for (int i = 15; i < 19; ++i)
        if (!hex_digit(name[i])) return 0;
    return 1;
}

/* Walks the status rows: calls back with (port, state, high_speed) for each; stops when it returns nonzero. */
typedef int (*row_visitor)(int port, int state, int high_speed, void *context);

static int visit_rows(const char *text, row_visitor visit, void *context) {
    if (text == NULL) return 0;
    const char *line = text;
    while (*line != '\0') {
        const char *end = strchr(line, '\n');
        size_t length = end ? (size_t)(end - line) : strlen(line);
        char row[128];
        if (length >= sizeof(row)) length = sizeof(row) - 1;
        memcpy(row, line, length);
        row[length] = '\0';
        char hub[8] = {0};
        int port = -1, state = -1;
        if (sscanf(row, "%7s %d %d", hub, &port, &state) == 3 && (strcmp(hub, "hs") == 0 || strcmp(hub, "ss") == 0)) {
            if (visit(port, state, strcmp(hub, "hs") == 0, context)) return 1;
        } else if (sscanf(row, "%d %d", &port, &state) == 2 && isdigit((unsigned char)row[0])) {
            /* The old layout has no hub column: every port takes a high-speed device. */
            if (visit(port, state, 1, context)) return 1;
        }
        if (!end) break;
        line = end + 1;
    }
    return 0;
}

struct free_search { int port; };

static int find_free(int port, int state, int high_speed, void *context) {
    struct free_search *search = context;
    if (high_speed && state == 4 && port >= 0) {
        search->port = port;
        return 1;
    }
    return 0;
}

int helper_free_vhci_port(const char *status_text) {
    struct free_search search = {-1};
    visit_rows(status_text, find_free, &search);
    return search.port;
}

struct used_search { int port; int used; };

static int find_used(int port, int state, int high_speed, void *context) {
    (void)high_speed;
    struct used_search *search = context;
    if (port == search->port) {
        search->used = state != 4;
        return 1;
    }
    return 0;
}

int helper_vhci_port_used(const char *status_text, int port) {
    struct used_search search = {port, 0};
    visit_rows(status_text, find_used, &search);
    return search.used;
}

int helper_hide_rules(const char *const *names, size_t count, char *out, size_t size) {
    static const char header[] =
        "# launchme DualSense Bluetooth bridge: these pads are shown to games as a USB pad, so their own nodes\n"
        "# stay root-only while the bridge runs. Written by launchme-dualsense-helper; gone at reboot.\n";
    size_t used = 0;
    int written = snprintf(out, size, "%s", header);
    if (written < 0 || (size_t)written >= size) return -1;
    used = (size_t)written;
    for (size_t i = 0; i < count; ++i) {
        if (!helper_valid_hid_name(names[i])) continue;
        written = snprintf(out + used, size - used,
                           "SUBSYSTEM==\"hidraw|input\", KERNELS==\"%s\", MODE:=\"0600\", OWNER:=\"root\", "
                           "GROUP:=\"root\", TAG-=\"uaccess\"\n",
                           names[i]);
        if (written < 0 || (size_t)written >= size - used) return -1;
        used += (size_t)written;
    }
    return (int)used;
}

long helper_config_uid(const char *config_text) {
    if (config_text == NULL) return -1;
    const char *line = config_text;
    while (*line != '\0') {
        while (*line == ' ' || *line == '\t') ++line;
        if (strncmp(line, "uid=", 4) == 0) {
            const char *digits = line + 4;
            if (!isdigit((unsigned char)*digits)) return -1;
            char *end = NULL;
            errno = 0;
            const long uid = strtol(digits, &end, 10);
            if (errno == ERANGE || end == digits || (*end != '\0' && *end != '\n' && *end != '\r') || uid <= 0 || uid > 0x7fffffffL) return -1;
            return uid;
        }
        const char *next = strchr(line, '\n');
        if (!next) break;
        line = next + 1;
    }
    return -1;
}

char *helper_split_request(char *line, char **argument) {
    size_t length = strlen(line);
    while (length > 0 && (line[length - 1] == '\n' || line[length - 1] == '\r')) line[--length] = '\0';
    char *space = strchr(line, ' ');
    if (space) {
        *space = '\0';
        *argument = space + 1;
    } else {
        *argument = line + length;
    }
    return line;
}
