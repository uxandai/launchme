#!/bin/bash
# Starts a finished AppImage as the AppImage catalogue does: on the oldest Ubuntu LTS in standard support,
# without network and without a GPU, and fails unless its window appears and stays.
#
# Usage: smoke-appimage.sh <AppImage> <capture dir>     (needs Docker)
#        LM_UBUNTU=22.04 picks the release.
set -euo pipefail
if [ "${1:-}" != --inside ]; then
  image="$(realpath "$1")"; shots="$(realpath -m "$2")"; here="$(dirname "$(realpath "$0")")"
  mkdir -p "$shots"
  docker build -q -t launchme-smoke - <<EOF
FROM ubuntu:${LM_UBUNTU:-22.04}
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends xvfb xdotool x11-utils \
    imagemagick libgl1 libegl1 libgles2 libgl1-mesa-dri libfontconfig1 libfreetype6 libharfbuzz0b libfribidi0 fonts-dejavu-core \
    libasound2 libx11-6 libx11-xcb1 libxcb1 libxext6 libxcursor1 libxi6 libxrandr2 libxss1 libxfixes3 libxkbcommon0 libgbm1 libdrm2 \
    libexpat1 libusb-1.0-0 zlib1g
EOF
  exec docker run --rm --network none -v "$image:/launchme.AppImage:ro" -v "$here:/tools:ro" -v "$shots:/shots" \
    launchme-smoke bash /tools/smoke-appimage.sh --inside
fi

cd /tmp
cp /launchme.AppImage app && chmod +x app
./app --appimage-extract > /dev/null
export HOME=/tmp/home XDG_RUNTIME_DIR=/tmp/run DISPLAY=:7 LIBGL_ALWAYS_SOFTWARE=1 SDL_AUDIODRIVER=dummy
mkdir -p "$HOME" "$XDG_RUNTIME_DIR"; chmod 700 "$XDG_RUNTIME_DIR"
Xvfb :7 -screen 0 1280x800x24 > /dev/null 2>&1 &
sleep 2
# Everything an older system's libraries lack, at once (the start below stops at the first).
compat=squashfs-root/usr/lib/compat
missing="$(for file in squashfs-root/usr/bin/launchme squashfs-root/usr/lib/*.so*; do
  LD_WARN=1 LD_BIND_NOW=1 LD_TRACE_LOADED_OBJECTS=1 "$compat/ld-linux-x86-64.so.2" --library-path "$compat" "$file" 2>&1 |
    grep -E 'not found|undefined symbol' || true
done | sort -u)"
[ -z "$missing" ] || { echo "missing here:"; echo "$missing"; exit 1; }
squashfs-root/AppRun > /tmp/log 2>&1 &
pid=$!
window=""
for ((i = 0; i < 60; ++i)); do
  kill -0 "$pid" 2>/dev/null || break
  # By its class: without the X11 data of the program's locale a window gets no title. Else any as large as the screen.
  window="$(xdotool search --onlyvisible --class launchme 2>/dev/null | head -n 1 || true)"
  [ -n "$window" ] || window="$(xwininfo -root -tree 2>/dev/null | awk '$1 ~ /^0x/ && / 1280x800\+/ { print $1; exit }' || true)"
  [ -n "$window" ] && break
  sleep 1
done
sleep 10
import -window root /shots/appimage.png || true
xwininfo -root -tree | sed -n '/child/,$p' || true
cat /tmp/log
[ -n "$window" ] || { echo "no window"; exit 1; }
kill -0 "$pid" 2>/dev/null || { echo "the program ended"; exit 1; }
echo "The window is up on $(. /etc/os-release; echo "$PRETTY_NAME"), glibc $(getconf GNU_LIBC_VERSION | cut -d' ' -f2)"
