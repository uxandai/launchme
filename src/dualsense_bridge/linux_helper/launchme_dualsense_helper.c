/* SPDX-License-Identifier: GPL-3.0-or-later */
/* launchme-dualsense-helper: the privileged half of launchme's DualSense Bluetooth bridge on Linux.
 *
 * launchme_dualsense_bridge runs as the user and shows a Bluetooth DualSense to games as a USB pad through the
 * kernel's own vhci_hcd (USB/IP, mainline: no DKMS, no vds_hcd). Two things need root, and only those live here:
 *   - attaching the bridge's USB/IP socket to a vhci_hcd port (the sysfs attach file is root-only);
 *   - hiding the physical pad from everyone but the bridge, and handing the bridge its hidraw node.
 * The pad stays connected over Bluetooth to the kernel (no "bluetoothd --noplugin=input"); hiding is done on its
 * device nodes: a udev rule in /run keeps them root-only without the uaccess ACL, the nodes are made root-only
 * now, and descriptors other processes already hold are revoked (HIDIOCREVOKE on Linux 6.12+, EVIOCREVOKE). When
 * a descriptor cannot be revoked (an older kernel, a joystick node) the pad is unbound from its driver and bound
 * again, which ends every open descriptor. Everything is fail-open: a connection's pads are revealed and its ports
 * detached when it closes (the bridge quit or crashed), the service's stop runs --cleanup, and the rule lives in
 * /run, so a reboot forgets it.
 *
 * Started by systemd on /run/launchme-dualsense/helper.sock (launchme-dualsense-helper.socket, owned by the user
 * who installed it); it also checks each peer's uid against /etc/launchme-dualsense/helper.conf. Protocol:
 * helper_protocol.h. Ideas from DualSenseClient's LinuxHelper (GPL-3.0, extras/LinuxHelper); the code is
 * launchme's own. Part of launchme, GPL-3.0-or-later. */
#define _GNU_SOURCE
#include "helper_logic.h"
#include "helper_protocol.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/hidraw.h>
#include <linux/input.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <sys/xattr.h>
#include <time.h>
#include <unistd.h>

#ifndef HIDIOCREVOKE
#define HIDIOCREVOKE _IOW('H', 0x0D, int)
#endif
#ifndef SYS_pidfd_open
#define SYS_pidfd_open 434
#endif
#ifndef SYS_pidfd_getfd
#define SYS_pidfd_getfd 438
#endif

#define RULES_PATH "/run/udev/rules.d/71-launchme-dualsense-hidden.rules"
#define VHCI_DIR "/sys/devices/platform/vhci_hcd.0"
#define MAX_CLIENTS 8
#define MAX_HIDDEN 8
#define MAX_NODES 16
#define IDLE_EXIT_SECONDS 30

/* A device node of a hidden pad, with what it had before (restored on reveal when udev does not). */
struct node {
    char path[64];
    dev_t rdev;
    ino_t ino;
    int hidraw; /* 1: hidraw, 0: evdev, -1: another input node (js, mouse: no revoke ioctl) */
    mode_t mode;
    uid_t uid;
    gid_t gid;
    char acl[512];
    ssize_t acl_size; /* -1: none */
};

struct hidden {
    char name[20];
    int owner; /* The client slot that hid it. */
    struct node nodes[MAX_NODES];
    int node_count;
};

struct client {
    int fd;
    int usb_socket; /* Retained for shutdown of this connection only, never a reused port number. */
    pid_t pid;
    int greeted;
};

static struct hidden hidden_pads[MAX_HIDDEN];
static int hidden_count;
static struct client clients[MAX_CLIENTS];
static long allowed_uid = -1;
static volatile sig_atomic_t stop_requested;

static void log_line(const char *format, ...) {
    va_list args;
    va_start(args, format);
    vfprintf(stderr, format, args); /* systemd's journal. */
    va_end(args);
    fputc('\n', stderr);
}

static const char *first_executable(const char *const *candidates) {
    for (; *candidates; ++candidates)
        if (access(*candidates, X_OK) == 0) return *candidates;
    return NULL;
}

/* Runs a system tool (absolute path, no shell) and waits for it; its exit status, or -1. */
static int run_tool(const char *const *candidates, const char *arg1, const char *arg2, const char *arg3) {
    const char *program = first_executable(candidates);
    if (!program) return -1;
    const pid_t child = fork();
    if (child < 0) return -1;
    if (child == 0) {
        const int null = open("/dev/null", O_RDWR | O_CLOEXEC);
        if (null >= 0) { dup2(null, 0); dup2(null, 1); }
        char *argv[] = {(char *)program, (char *)arg1, (char *)arg2, (char *)arg3, NULL};
        char *envp[] = {"PATH=/usr/sbin:/usr/bin:/sbin:/bin", NULL};
        execve(program, argv, envp);
        _exit(127);
    }
    int status = 0;
    while (waitpid(child, &status, 0) < 0 && errno == EINTR) {}
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

static const char *const udevadm_paths[] = {"/usr/bin/udevadm", "/bin/udevadm", "/usr/sbin/udevadm", "/sbin/udevadm", NULL};
static const char *const modprobe_paths[] = {"/usr/sbin/modprobe", "/sbin/modprobe", "/usr/bin/modprobe", "/bin/modprobe", NULL};

static int read_text(const char *path, char *buffer, size_t size) {
    const int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    size_t used = 0;
    while (used + 1 < size) {
        const ssize_t got = read(fd, buffer + used, size - 1 - used);
        if (got < 0 && errno == EINTR) continue;
        if (got <= 0) break;
        used += (size_t)got;
    }
    close(fd);
    buffer[used] = '\0';
    return (int)used;
}

static int write_text(const char *path, const char *text) {
    const int fd = open(path, O_WRONLY | O_CLOEXEC);
    if (fd < 0) return -errno;
    const ssize_t written = write(fd, text, strlen(text));
    const int error = written < 0 ? -errno : 0;
    close(fd);
    return error;
}

static void sleep_ms(long ms) {
    struct timespec delay = {ms / 1000, (ms % 1000) * 1000000L};
    while (nanosleep(&delay, &delay) < 0 && errno == EINTR) {}
}

/* ---- the pad's nodes ---- */

static void add_node(struct hidden *pad, const char *devname, int hidraw) {
    if (pad->node_count >= MAX_NODES) return;
    struct node *node = &pad->nodes[pad->node_count];
    memset(node, 0, sizeof(*node));
    if (snprintf(node->path, sizeof(node->path), "/dev/%s", devname) >= (int)sizeof(node->path)) return;
    struct stat info;
    if (stat(node->path, &info) != 0 || !S_ISCHR(info.st_mode)) return;
    node->rdev = info.st_rdev;
    node->ino = info.st_ino;
    node->hidraw = hidraw;
    node->mode = info.st_mode & 07777;
    node->uid = info.st_uid;
    node->gid = info.st_gid;
    node->acl_size = getxattr(node->path, "system.posix_acl_access", node->acl, sizeof(node->acl));
    ++pad->node_count;
}

/* The pad's hidraw node and every node of its input devices (gamepad, motion sensors, touchpad). */
static void collect_nodes(struct hidden *pad) {
    pad->node_count = 0;
    char path[256];
    snprintf(path, sizeof(path), "/sys/bus/hid/devices/%s/hidraw", pad->name);
    DIR *dir = opendir(path);
    if (dir) {
        for (struct dirent *entry; (entry = readdir(dir));)
            if (strncmp(entry->d_name, "hidraw", 6) == 0) add_node(pad, entry->d_name, 1);
        closedir(dir);
    }
    snprintf(path, sizeof(path), "/sys/bus/hid/devices/%s/input", pad->name);
    dir = opendir(path);
    if (!dir) return;
    for (struct dirent *entry; (entry = readdir(dir));) {
        if (strncmp(entry->d_name, "input", 5) != 0) continue;
        char inner[320];
        snprintf(inner, sizeof(inner), "%s/%s", path, entry->d_name);
        DIR *input = opendir(inner);
        if (!input) continue;
        for (struct dirent *child; (child = readdir(input));) {
            char devname[64];
            if (strncmp(child->d_name, "event", 5) == 0) {
                snprintf(devname, sizeof(devname), "input/%s", child->d_name);
                add_node(pad, devname, 0);
            } else if (strncmp(child->d_name, "js", 2) == 0 || strncmp(child->d_name, "mouse", 5) == 0) {
                snprintf(devname, sizeof(devname), "input/%s", child->d_name);
                add_node(pad, devname, -1);
            }
        }
        closedir(input);
    }
    closedir(dir);
}

static void lock_nodes(struct hidden *pad) {
    for (int i = 0; i < pad->node_count; ++i) {
        const struct node *node = &pad->nodes[i];
        struct stat info;
        if (stat(node->path, &info) != 0 || info.st_rdev != node->rdev || info.st_ino != node->ino) continue;
        if (chown(node->path, 0, 0) != 0) log_line("chown %s: %s", node->path, strerror(errno));
        if (chmod(node->path, 0600) != 0) log_line("chmod %s: %s", node->path, strerror(errno));
        removexattr(node->path, "system.posix_acl_access");
    }
}

static void restore_nodes(const struct hidden *pad) {
    for (int i = 0; i < pad->node_count; ++i) {
        const struct node *node = &pad->nodes[i];
        struct stat info;
        if (stat(node->path, &info) != 0 || info.st_rdev != node->rdev || info.st_ino != node->ino) continue; /* Gone or a new node. */
        if (chown(node->path, node->uid, node->gid) != 0 || chmod(node->path, node->mode) != 0)
            log_line("restore %s: %s", node->path, strerror(errno));
        if (node->acl_size > 0) setxattr(node->path, "system.posix_acl_access", node->acl, (size_t)node->acl_size, 0);
    }
}

/* Asks udev to apply its rules to the pad's nodes again (after the rule file changed). */
static void retrigger(const char *name) {
    char path[256];
    snprintf(path, sizeof(path), "/sys/bus/hid/devices/%s/hidraw", name);
    DIR *dir = opendir(path);
    if (dir) {
        for (struct dirent *entry; (entry = readdir(dir));) {
            if (strncmp(entry->d_name, "hidraw", 6) != 0) continue;
            char uevent[384];
            snprintf(uevent, sizeof(uevent), "%s/%s/uevent", path, entry->d_name);
            write_text(uevent, "change");
        }
        closedir(dir);
    }
    snprintf(path, sizeof(path), "/sys/bus/hid/devices/%s/input", name);
    dir = opendir(path);
    if (!dir) return;
    for (struct dirent *entry; (entry = readdir(dir));) {
        if (strncmp(entry->d_name, "input", 5) != 0) continue;
        char inner[320];
        snprintf(inner, sizeof(inner), "%s/%s", path, entry->d_name);
        DIR *input = opendir(inner);
        if (!input) continue;
        for (struct dirent *child; (child = readdir(input));) {
            if (strncmp(child->d_name, "event", 5) != 0 && strncmp(child->d_name, "js", 2) != 0 &&
                strncmp(child->d_name, "mouse", 5) != 0)
                continue;
            char uevent[448];
            snprintf(uevent, sizeof(uevent), "%s/%s/uevent", inner, child->d_name);
            write_text(uevent, "change");
        }
        closedir(input);
    }
    closedir(dir);
}

static void settle(void) { run_tool(udevadm_paths, "settle", "--timeout=5", NULL); }

/* Rewrites the rule file from the pads hidden now (removed when none) and has udev read it. */
static void write_rules(void) {
    const char *names[MAX_HIDDEN];
    for (int i = 0; i < hidden_count; ++i) names[i] = hidden_pads[i].name;
    if (hidden_count == 0) {
        unlink(RULES_PATH);
    } else {
        char text[4096];
        const int length = helper_hide_rules(names, (size_t)hidden_count, text, sizeof(text));
        mkdir("/run/udev", 0755);
        mkdir("/run/udev/rules.d", 0755);
        const char *temporary = RULES_PATH ".tmp";
        const int fd = open(temporary, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0644);
        if (fd >= 0 && length > 0) {
            const ssize_t written = write(fd, text, (size_t)length);
            close(fd);
            if (written == length) rename(temporary, RULES_PATH);
            else unlink(temporary);
        } else if (fd >= 0) {
            close(fd);
            unlink(temporary);
        }
    }
    run_tool(udevadm_paths, "control", "--reload", NULL);
}

/* ---- revoking what others hold ---- */

/* Revokes every descriptor another process holds on the pad's nodes. Returns 0 when all were revoked, 1 when
 * one could not be (the caller then rebinds the driver). */
static int revoke_others(const struct hidden *pad) {
    int unrevoked = 0;
    DIR *proc = opendir("/proc");
    if (!proc) return 1;
    const pid_t self = getpid();
    for (struct dirent *entry; (entry = readdir(proc));) {
        char *end = NULL;
        const long pid = strtol(entry->d_name, &end, 10);
        if (!end || *end != '\0' || pid <= 0 || pid == self) continue;
        char fd_dir[64];
        snprintf(fd_dir, sizeof(fd_dir), "/proc/%ld/fd", pid);
        DIR *fds = opendir(fd_dir);
        if (!fds) continue;
        int pidfd = -1;
        for (struct dirent *fd_entry; (fd_entry = readdir(fds));) {
            const long target = strtol(fd_entry->d_name, &end, 10);
            if (!end || *end != '\0' || target < 0) continue;
            char link[96];
            snprintf(link, sizeof(link), "%s/%ld", fd_dir, target);
            struct stat info;
            if (stat(link, &info) != 0 || !S_ISCHR(info.st_mode)) continue;
            const struct node *match = NULL;
            for (int i = 0; i < pad->node_count; ++i)
                if (pad->nodes[i].rdev == info.st_rdev) match = &pad->nodes[i];
            if (!match) continue;
            if (match->hidraw < 0) { unrevoked = 1; continue; }
            if (pidfd < 0) pidfd = (int)syscall(SYS_pidfd_open, (pid_t)pid, 0);
            const int copy = pidfd < 0 ? -1 : (int)syscall(SYS_pidfd_getfd, pidfd, (int)target, 0);
            if (copy < 0) { unrevoked = 1; continue; }
            if (fstat(copy, &info) != 0 || !S_ISCHR(info.st_mode) ||
                info.st_rdev != match->rdev || info.st_ino != match->ino) {
                close(copy);
                continue;
            }
            int result;
            if (match->hidraw) {
                result = ioctl(copy, HIDIOCREVOKE, NULL);
            } else {
                result = ioctl(copy, EVIOCREVOKE, NULL);
            }
            if (result != 0) unrevoked = 1;
            else log_line("revoked %s from pid %ld", match->path, pid);
            close(copy);
        }
        if (pidfd >= 0) close(pidfd);
        closedir(fds);
    }
    closedir(proc);
    return unrevoked;
}

/* Unbinds the pad from its driver and binds it again: every open descriptor ends, new nodes come up under the
 * hiding rule. */
static int rebind(struct hidden *pad) {
    char link[256], target[256];
    snprintf(link, sizeof(link), "/sys/bus/hid/devices/%s/driver", pad->name);
    const ssize_t length = readlink(link, target, sizeof(target) - 1);
    if (length <= 0) return -1;
    target[length] = '\0';
    const char *driver = strrchr(target, '/');
    driver = driver ? driver + 1 : target;
    char path[256];
    snprintf(path, sizeof(path), "/sys/bus/hid/drivers/%s/unbind", driver);
    if (write_text(path, pad->name) != 0) return -1;
    snprintf(path, sizeof(path), "/sys/bus/hid/drivers/%s/bind", driver);
    const int bound = write_text(path, pad->name);
    log_line("rebound %s to %s: %s", pad->name, driver, bound == 0 ? "ok" : strerror(-bound));
    /* The new nodes are born under the hiding rule: what to restore on reveal stays what the old ones had
     * (by kind; the numbers may change). */
    struct node before[MAX_NODES];
    const int before_count = pad->node_count;
    memcpy(before, pad->nodes, sizeof(before));
    /* The nodes come back asynchronously. */
    for (int tries = 0; tries < 30; ++tries) {
        settle();
        collect_nodes(pad);
        int has_hidraw = 0;
        for (int i = 0; i < pad->node_count; ++i) has_hidraw |= pad->nodes[i].hidraw == 1;
        if (!has_hidraw) {
            sleep_ms(100);
            continue;
        }
        for (int i = 0; i < pad->node_count; ++i) {
            struct node *node = &pad->nodes[i];
            const struct node *old = NULL;
            for (int j = 0; j < before_count && !old; ++j)
                if (before[j].hidraw == node->hidraw) old = &before[j];
            if (!old) continue;
            node->mode = old->mode;
            node->uid = old->uid;
            node->gid = old->gid;
            node->acl_size = old->acl_size;
            if (old->acl_size > 0) memcpy(node->acl, old->acl, (size_t)old->acl_size);
        }
        lock_nodes(pad);
        return bound;
    }
    return -1;
}

static int open_hidraw(const struct hidden *pad) {
    for (int i = 0; i < pad->node_count; ++i) {
        if (pad->nodes[i].hidraw != 1) continue;
        const int fd = open(pad->nodes[i].path, O_RDWR | O_CLOEXEC | O_NOCTTY | O_NOFOLLOW);
        if (fd < 0) continue;
        struct stat info;
        struct hidraw_devinfo hid;
        if (fstat(fd, &info) == 0 && info.st_rdev == pad->nodes[i].rdev && info.st_ino == pad->nodes[i].ino &&
            ioctl(fd, HIDIOCGRAWINFO, &hid) == 0 && hid.bustype == BUS_BLUETOOTH &&
            hid.vendor == 0x054c && (hid.product == 0x0ce6 || hid.product == 0x0df2)) return fd;
        close(fd);
    }
    return -1;
}

/* ---- requests ---- */

static struct hidden *find_hidden(const char *name) {
    for (int i = 0; i < hidden_count; ++i)
        if (strcmp(hidden_pads[i].name, name) == 0) return &hidden_pads[i];
    return NULL;
}

static void reveal(struct hidden *pad) {
    char name[20];
    memcpy(name, pad->name, sizeof(name));
    const struct hidden copy = *pad;
    *pad = hidden_pads[--hidden_count];
    write_rules();
    restore_nodes(&copy);
    retrigger(name);
    settle();
    log_line("revealed %s", name);
}

static int hide(int slot, const char *name, const char **error) {
    char path[128];
    snprintf(path, sizeof(path), "/sys/bus/hid/devices/%s", name);
    if (access(path, F_OK) != 0) { *error = "no such pad"; return -1; }
    struct hidden *pad = find_hidden(name);
    if (pad && pad->owner != slot) { *error = "pad in use"; return -1; }
    if (!pad) {
        if (hidden_count >= MAX_HIDDEN) { *error = "too many pads"; return -1; }
        pad = &hidden_pads[hidden_count++];
        memset(pad, 0, sizeof(*pad));
        memcpy(pad->name, name, sizeof(pad->name) - 1);
        pad->owner = slot;
        collect_nodes(pad); /* Before the rule: what to restore. */
        write_rules();
        retrigger(name);
        settle();
        lock_nodes(pad);
        if (revoke_others(pad) != 0 && rebind(pad) != 0) {
            reveal(pad);
            *error = "could not hide the pad";
            return -1;
        }
        log_line("hid %s for uid %ld", name, allowed_uid);
    }
    const int fd = open_hidraw(pad);
    if (fd < 0) {
        reveal(pad);
        *error = "cannot open the pad";
        return -1;
    }
    return fd;
}

static int vhci_ready(void) {
    if (access(VHCI_DIR "/attach", W_OK) == 0) return 1;
    run_tool(modprobe_paths, "vhci-hcd", NULL, NULL);
    for (int tries = 0; tries < 20; ++tries) {
        if (access(VHCI_DIR "/attach", W_OK) == 0) return 1;
        sleep_ms(100);
    }
    return 0;
}

/* Every vhci_hcd status file's text, joined (status, status.1, ...). */
static void vhci_status(char *text, size_t size) {
    size_t used = 0;
    text[0] = '\0';
    for (int index = 0; index < 16 && used + 1 < size; ++index) {
        char path[96];
        if (index == 0) snprintf(path, sizeof(path), VHCI_DIR "/status");
        else snprintf(path, sizeof(path), VHCI_DIR "/status.%d", index);
        const int got = read_text(path, text + used, size - used);
        if (got < 0) break;
        used += (size_t)got;
        if (used + 1 < size && used > 0 && text[used - 1] != '\n') { text[used++] = '\n'; text[used] = '\0'; }
    }
}

static int attach(int slot, int socket_fd, const char **error) {
    struct client *client = &clients[slot];
    int owns_pad = 0;
    for (int i = 0; i < hidden_count; ++i) owns_pad |= hidden_pads[i].owner == slot;
    if (!owns_pad || client->usb_socket >= 0) { *error = "one port per pad session"; return -1; }
    struct ucred peer;
    socklen_t size = sizeof(peer);
    struct sockaddr_un address;
    socklen_t address_size = sizeof(address);
    if (getpeername(socket_fd, (struct sockaddr *)&address, &address_size) != 0 || address.sun_family != AF_UNIX ||
        getsockopt(socket_fd, SOL_SOCKET, SO_PEERCRED, &peer, &size) != 0 ||
        peer.pid != client->pid || (long)peer.uid != allowed_uid) {
        *error = "expected a local socket pair from the bridge";
        return -1;
    }
    int type = 0;
    socklen_t type_size = sizeof(type);
    if (getsockopt(socket_fd, SOL_SOCKET, SO_TYPE, &type, &type_size) != 0 || type != SOCK_STREAM) {
        *error = "not a stream socket";
        return -1;
    }
    if (!vhci_ready()) { *error = "vhci_hcd is unavailable"; return -1; }
    for (int tries = 0; tries < 4; ++tries) {
        char status[16384];
        vhci_status(status, sizeof(status));
        const int port = helper_free_vhci_port(status);
        if (port < 0) { *error = "no free vhci_hcd port"; return -1; }
        char request[64];
        /* port, the socket (a descriptor of this process), devid, USB_SPEED_HIGH. */
        snprintf(request, sizeof(request), "%d %d %u %d", port, socket_fd, (1u << 16) | (unsigned)(port + 1), 3);
        const int result = write_text(VHCI_DIR "/attach", request);
        if (result == 0) {
            client->usb_socket = socket_fd;
            log_line("attached a virtual pad on vhci port %d", port);
            return port;
        }
        if (result != -EBUSY) { *error = strerror(-result); return -1; }
    }
    *error = "vhci_hcd ports busy";
    return -1;
}

static void send_reply(int fd, const char *line, int pass_fd) {
    char text[LAUNCHME_HELPER_MAX_LINE + 2];
    const int length = snprintf(text, sizeof(text), "%s\n", line);
    struct iovec vector = {text, (size_t)length};
    union { struct cmsghdr header; char space[CMSG_SPACE(sizeof(int))]; } control;
    struct msghdr message = {0};
    message.msg_iov = &vector;
    message.msg_iovlen = 1;
    if (pass_fd >= 0) {
        memset(&control, 0, sizeof(control));
        message.msg_control = control.space;
        message.msg_controllen = sizeof(control.space);
        struct cmsghdr *header = CMSG_FIRSTHDR(&message);
        header->cmsg_level = SOL_SOCKET;
        header->cmsg_type = SCM_RIGHTS;
        header->cmsg_len = CMSG_LEN(sizeof(int));
        memcpy(CMSG_DATA(header), &pass_fd, sizeof(int));
    }
    while (sendmsg(fd, &message, MSG_NOSIGNAL) < 0 && errno == EINTR) {}
}

static void close_client(int slot) {
    struct client *client = &clients[slot];
    if (client->fd < 0) return;
    for (int i = hidden_count - 1; i >= 0; --i)
        if (hidden_pads[i].owner == slot) reveal(&hidden_pads[i]);
    if (client->usb_socket >= 0) {
        shutdown(client->usb_socket, SHUT_RDWR);
        close(client->usb_socket);
        client->usb_socket = -1;
    }
    close(client->fd);
    client->fd = -1;
    client->greeted = 0;
}

/* Reads one request (and the descriptor it may carry); returns 0 when the client is gone. */
static int handle_request(int slot) {
    struct client *client = &clients[slot];
    char line[LAUNCHME_HELPER_MAX_LINE + 1];
    struct iovec vector = {line, LAUNCHME_HELPER_MAX_LINE};
    union { struct cmsghdr header; char space[CMSG_SPACE(sizeof(int) * 4)]; } control;
    struct msghdr message = {0};
    message.msg_iov = &vector;
    message.msg_iovlen = 1;
    message.msg_control = control.space;
    message.msg_controllen = sizeof(control.space);
    ssize_t got;
    while ((got = recvmsg(client->fd, &message, MSG_CMSG_CLOEXEC)) < 0 && errno == EINTR) {}
    if (got < 0) return 0;
    int passed = -1;
    for (struct cmsghdr *header = CMSG_FIRSTHDR(&message); header; header = CMSG_NXTHDR(&message, header)) {
        if (header->cmsg_level != SOL_SOCKET || header->cmsg_type != SCM_RIGHTS) continue;
        const size_t count = (header->cmsg_len - CMSG_LEN(0)) / sizeof(int);
        for (size_t i = 0; i < count; ++i) {
            int fd;
            memcpy(&fd, CMSG_DATA(header) + i * sizeof(int), sizeof(int));
            if (passed < 0) passed = fd;
            else close(fd);
        }
    }
    if (!got || (message.msg_flags & (MSG_TRUNC | MSG_CTRUNC))) {
        if (passed >= 0) close(passed);
        return 0;
    }
    line[got] = '\0';
    if (line[got - 1] != '\n' || memchr(line, '\n', (size_t)got - 1) || memchr(line, '\0', (size_t)got)) {
        if (passed >= 0) close(passed);
        return 0;
    }
    char *argument = NULL;
    const char *verb = helper_split_request(line, &argument);
    const char *error = NULL;
    char reply[LAUNCHME_HELPER_MAX_LINE];
    if (strcmp(verb, "hello") == 0) {
        if (atoi(argument) != LAUNCHME_HELPER_PROTOCOL_VERSION) {
            snprintf(reply, sizeof(reply), "err version %d", LAUNCHME_HELPER_PROTOCOL_VERSION);
            send_reply(client->fd, reply, -1);
            if (passed >= 0) close(passed);
            return 0;
        }
        client->greeted = 1;
        snprintf(reply, sizeof(reply), "ok %d", LAUNCHME_HELPER_PROTOCOL_VERSION);
        send_reply(client->fd, reply, -1);
    } else if (!client->greeted) {
        if (passed >= 0) close(passed);
        return 0;
    } else if (strcmp(verb, "hide") == 0 && helper_valid_hid_name(argument)) {
        const int fd = hide(slot, argument, &error);
        if (fd >= 0) {
            send_reply(client->fd, "ok", fd);
            close(fd);
        }
    } else if (strcmp(verb, "reveal") == 0 && helper_valid_hid_name(argument)) {
        struct hidden *pad = find_hidden(argument);
        if (pad && pad->owner == slot) reveal(pad);
        send_reply(client->fd, "ok", -1);
    } else if (strcmp(verb, "attach") == 0 && passed >= 0) {
        const int port = attach(slot, passed, &error);
        if (port >= 0) {
            passed = -1; // Now owned by the client slot.
            snprintf(reply, sizeof(reply), "ok %d", port);
            send_reply(client->fd, reply, -1);
        }
    } else {
        error = "unknown request";
    }
    if (passed >= 0) close(passed);
    if (error) {
        snprintf(reply, sizeof(reply), "err %s", error);
        send_reply(client->fd, reply, -1);
    }
    return 1;
}

/* ---- cleanup (service stop, or a run that ended without its own) ---- */

static void cleanup_all(void) {
    for (int slot = 0; slot < MAX_CLIENTS; ++slot) close_client(slot);
    const int had_rules = access(RULES_PATH, F_OK) == 0;
    unlink(RULES_PATH);
    if (!had_rules) return;
    run_tool(udevadm_paths, "control", "--reload", NULL);
    /* Nothing is known about what a crashed run changed: every Bluetooth DualSense gets udev's own rules again. */
    DIR *dir = opendir("/sys/bus/hid/devices");
    if (dir) {
        for (struct dirent *entry; (entry = readdir(dir));)
            if (helper_valid_hid_name(entry->d_name)) retrigger(entry->d_name);
        closedir(dir);
    }
    settle();
}

static void on_signal(int signal_number) {
    (void)signal_number;
    stop_requested = 1;
}

static long read_allowed_uid(void) {
    struct stat info;
    if (stat(LAUNCHME_HELPER_CONFIG, &info) != 0 || info.st_uid != 0 || (info.st_mode & 022) != 0) return -1;
    char text[256];
    if (read_text(LAUNCHME_HELPER_CONFIG, text, sizeof(text)) < 0) return -1;
    return helper_config_uid(text);
}

/* systemd's socket (LISTEN_FDS); --socket PATH makes one by itself (manual runs). */
static int listening_socket(int argc, char **argv) {
    const char *pid = getenv("LISTEN_PID");
    const char *count = getenv("LISTEN_FDS");
    if (pid && count && atol(pid) == (long)getpid() && atoi(count) >= 1) {
        fcntl(3, F_SETFD, FD_CLOEXEC);
        return 3;
    }
    if (argc >= 3 && strcmp(argv[1], "--socket") == 0 && strlen(argv[2]) < sizeof(((struct sockaddr_un *)0)->sun_path)) {
        const int fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
        struct sockaddr_un address = {0};
        address.sun_family = AF_UNIX;
        snprintf(address.sun_path, sizeof(address.sun_path), "%s", argv[2]);
        if (fd < 0 || bind(fd, (struct sockaddr *)&address, sizeof(address)) != 0 || listen(fd, 4) != 0) return -1;
        chmod(address.sun_path, 0600);
        return fd;
    }
    return -1;
}

int main(int argc, char **argv) {
    for (int slot = 0; slot < MAX_CLIENTS; ++slot) clients[slot].fd = -1;
    if (argc >= 2 && strcmp(argv[1], "--cleanup") == 0) {
        cleanup_all();
        return 0;
    }
    if (geteuid() != 0) {
        log_line("launchme-dualsense-helper must run as root (systemd starts it on its socket)");
        return 1;
    }
    allowed_uid = read_allowed_uid();
    if (allowed_uid < 0) {
        log_line("no user in %s (owned by root, not writable by others)", LAUNCHME_HELPER_CONFIG);
        return 1;
    }
    const int listener = listening_socket(argc, argv);
    if (listener < 0) {
        log_line("no listening socket (start it through launchme-dualsense-helper.socket)");
        return 1;
    }
    struct sigaction action = {0};
    action.sa_handler = on_signal;
    sigaction(SIGTERM, &action, NULL);
    sigaction(SIGINT, &action, NULL);
    signal(SIGPIPE, SIG_IGN);

    time_t idle_since = time(NULL);
    while (!stop_requested) {
        struct pollfd polls[MAX_CLIENTS + 1];
        int slots[MAX_CLIENTS + 1];
        int count = 0;
        polls[count].fd = listener;
        polls[count].events = POLLIN;
        slots[count++] = -1;
        int active = 0;
        for (int slot = 0; slot < MAX_CLIENTS; ++slot) {
            if (clients[slot].fd < 0) continue;
            ++active;
            polls[count].fd = clients[slot].fd;
            polls[count].events = POLLIN;
            slots[count++] = slot;
        }
        if (active) idle_since = time(NULL);
        else if (time(NULL) - idle_since >= IDLE_EXIT_SECONDS) break; /* systemd starts it again on demand. */
        if (poll(polls, (nfds_t)count, 1000) < 0) {
            if (errno == EINTR) continue;
            break;
        }
        for (int i = 1; i < count; ++i) {
            if (!(polls[i].revents & (POLLIN | POLLHUP | POLLERR))) continue;
            if (!handle_request(slots[i])) close_client(slots[i]);
        }
        if (polls[0].revents & POLLIN) {
            const int fd = accept4(listener, NULL, NULL, SOCK_CLOEXEC | SOCK_NONBLOCK);
            if (fd < 0) continue;
            struct ucred peer;
            socklen_t size = sizeof(peer);
            int slot = -1;
            for (int candidate = 0; candidate < MAX_CLIENTS && slot < 0; ++candidate)
                if (clients[candidate].fd < 0) slot = candidate;
            if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &peer, &size) != 0 ||
                (peer.uid != 0 && (long)peer.uid != allowed_uid) || slot < 0) {
                close(fd);
                continue;
            }
            memset(&clients[slot], 0, sizeof(clients[slot]));
            clients[slot].fd = fd;
            clients[slot].usb_socket = -1;
            clients[slot].pid = peer.pid;
        }
    }
    cleanup_all();
    return 0;
}
