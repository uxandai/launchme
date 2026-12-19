#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# The launcher runs this with pkexec, passing the helper executable on stdin. For removal:
# sudo sh dualsense-setup.sh uninstall
set -eu
PATH=/usr/sbin:/usr/bin:/sbin:/bin
export PATH
umask 022
[ "$(id -u)" = 0 ] || exit 1
name=launchme-dualsense-helper
dir=/usr/local/libexec/launchme
units=/etc/systemd/system
config=/etc/launchme-dualsense
udev=/etc/udev/rules.d/70-launchme-dualsense.rules
audio=/etc/wireplumber/wireplumber.conf.d/99-launchme-dualsense.conf

stop_helper() {
    systemctl disable --now "$name.socket" 2>/dev/null || :
    systemctl stop "$name.service" 2>/dev/null || :
}

if [ "$1" = uninstall ]; then
    stop_helper
    rm -f "$units/$name.socket" "$units/$name.service" "$udev" "$audio" "$dir/$name" "$config/helper.conf"
    rmdir "$dir" "$config" 2>/dev/null || :
    systemctl daemon-reload
    udevadm control --reload
    exit 0
fi
[ "$1" = install ] && [ "$2" = 1 ] || exit 2
case "$PKEXEC_UID" in ''|0|*[!0-9]*) exit 2 ;; esac
modprobe vhci-hcd
test -w /sys/devices/platform/vhci_hcd.0/attach
install -d -m 0755 "$dir" "$config"
mkdir -p "$units" "$(dirname "$udev")" "$(dirname "$audio")"
stage=$(mktemp "$dir/.helper.XXXXXXXX")
trap 'rm -f "$stage"' EXIT
cat > "$stage"
test -s "$stage"
chmod 0755 "$stage"
stop_helper
mv -f "$stage" "$dir/$name"
printf 'uid=%s\nversion=%s\n' "$PKEXEC_UID" "$2" > "$config/helper.conf"
cat > "$units/$name.socket" <<EOF
[Unit]
Description=Launchme DualSense bridge socket
[Socket]
ListenSequentialPacket=/run/launchme-dualsense/helper.sock
SocketUser=$PKEXEC_UID
SocketMode=0600
DirectoryMode=0755
RemoveOnStop=yes
[Install]
WantedBy=sockets.target
EOF
cat > "$units/$name.service" <<EOF
[Unit]
Description=Launchme DualSense Bluetooth helper
Requires=$name.socket
After=$name.socket
[Service]
ExecStart=$dir/$name
ExecStopPost=$dir/$name --cleanup
NoNewPrivileges=yes
ProtectHome=yes
ProtectSystem=full
PrivateTmp=yes
RestrictAddressFamilies=AF_UNIX AF_NETLINK
EOF
# Give the active seat access only to the virtual DualSense, including its touchpad.
cat > "$udev" <<'EOF'
DEVPATH!="*/vhci_hcd.*/*", GOTO="launchme_ds_end"
ATTRS{idVendor}=="054c", ATTRS{idProduct}=="0ce6|0df2", SUBSYSTEM=="hidraw|input", TAG+="uaccess"
ATTRS{idVendor}=="054c", ATTRS{idProduct}=="0ce6|0df2", SUBSYSTEM=="input", ENV{ID_INPUT_TOUCHPAD}=="1", ENV{ID_INPUT_TOUCHPAD_INTEGRATION}="external"
LABEL="launchme_ds_end"
EOF
# WirePlumber 0.5+. Match the virtual bus so a wired controller keeps the user's profile.
cat > "$audio" <<'EOF'
monitor.alsa.rules = [
  {
    matches = [
      { device.name = "~alsa_card.usb-.*DualSense.*" device.bus-path = "~.*vhci_hcd.*" }
    ]
    actions = { update-props = { device.profile = "pro-audio" api.acp.auto-profile = false } }
  }
  {
    matches = [
      { node.name = "~alsa_(output|input).usb-.*DualSense.*" device.bus-path = "~.*vhci_hcd.*" }
    ]
    actions = { update-props = { priority.session = 1 priority.driver = 1 } }
  }
]
EOF
udevadm control --reload
systemctl daemon-reload
systemctl enable --now "$name.socket"
