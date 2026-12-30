#!/bin/bash
# Packs an existing Linux build into launchme-<version>-x86_64.AppImage (the asset the Linux updater
# looks for in a release). Highly experimental, like the Linux build itself.
#
# Usage: make-appimage.sh [build dir] [output dir]
#   build dir   default ~/lm/build (tools/linux/wsl-build.sh), with launchme, assets/, companion-model/
#   output dir  default ~/lm/release; beside the AppImage its .zsync, which update tools read
# Environment: LM_SRC (the checkout, default ~/lm/src), LM_APPIMAGE_TOOLS (linuxdeploy-x86_64.AppImage and
# linuxdeploy-plugin-appimage-x86_64.AppImage, default ~/lm/appimage-tools).
#
# The launcher's libraries are bundled by linuxdeploy (the GPU drivers, Vulkan's loader, Fontconfig and
# FreeType stay the system's; so do the C and C++ libraries, except on systems with older ones: AppRun). launchme-browser (GTK 4 + WebKitGTK) goes in afterwards with no libraries of its
# own: it uses the system's WebKitGTK, and without one pages open in the user's browser.
set -euo pipefail
BUILD="${1:-$HOME/lm/build}"
OUT="${2:-$HOME/lm/release}"
SRC="${LM_SRC:-$HOME/lm/src}"
TOOLS="${LM_APPIMAGE_TOOLS:-$HOME/lm/appimage-tools}"
VERSION=$(bash "$SRC/tools/version.sh" "$SRC")
[ -n "$VERSION" ] || { echo "no version in $SRC/CMakeLists.txt"; exit 1; }
for tool in linuxdeploy-x86_64.AppImage linuxdeploy-plugin-appimage-x86_64.AppImage; do
  [ -x "$TOOLS/$tool" ] || { echo "missing $TOOLS/$tool"; exit 1; }
done

APPDIR="$OUT/AppDir"
NAME="launchme-$VERSION-x86_64.AppImage"
rm -rf "$APPDIR" "$OUT/$NAME"
mkdir -p "$APPDIR/usr/bin" "$OUT"

# The program and what it reads beside itself: music themes, studio logos, the icon font, the companion's model.
cp "$BUILD/launchme" "$APPDIR/usr/bin/launchme"
strip --strip-debug "$APPDIR/usr/bin/launchme"
cp -r "$BUILD/assets" "$APPDIR/usr/bin/assets"
[ -d "$BUILD/companion-model" ] && cp -r "$BUILD/companion-model" "$APPDIR/usr/bin/companion-model"
cp "$SRC/LICENSE" "$APPDIR/usr/bin/LICENSE.txt"
mkdir -p "$APPDIR/usr/bin/plugin-packages/licenses"
cp "$BUILD/plugin-packages/licenses/"{vds,opus}.txt "$APPDIR/usr/bin/plugin-packages/licenses/"
cp "$BUILD/dualsense-setup.sh" "$APPDIR/usr/bin/"
for plugin in howlongtobeat achievements translator; do
  cp "$BUILD/plugin-packages/launchme.$plugin.zip" "$APPDIR/usr/bin/plugin-packages/"
done
if [ -d "$BUILD/licenses" ]; then cp -r "$BUILD/licenses" "$APPDIR/usr/bin/licenses"; fi

# What software centres and the AppImage catalogue say of it. A beta is a development release; AppStream sorts "~beta" before the stable one.
TYPE=stable; case "$VERSION" in *-*) TYPE=development ;; esac
mkdir -p "$APPDIR/usr/share/metainfo"
METAINFO="$APPDIR/usr/share/metainfo/io.github.uxandai.launchme.appdata.xml"
sed -e "s/@APPSTREAM_VERSION@/${VERSION/-/\~}/; s/@VERSION@/$VERSION/; s/@TYPE@/$TYPE/; s/@DATE@/$(date -u +%F)/" \
  "$SRC/tools/linux/io.github.uxandai.launchme.appdata.xml.in" > "$METAINFO"
if command -v appstreamcli > /dev/null; then appstreamcli validate --no-net --explain "$METAINFO"; fi

# The desktop entry and the icon.
cat > "$OUT/launchme.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=Launchme
GenericName=Game launcher
Comment=Console-style game launcher
Exec=launchme
Icon=launchme
Categories=Game;
Terminal=false
EOF
convert "$SRC/res/launchme.ico" -thumbnail 256x256 -background none -gravity center -extent 256x256 "$OUT/tmp-icons.png"
ICON=$(ls -S "$OUT"/tmp-icons*.png | head -1)
cp "$ICON" "$OUT/launchme.png"
rm -f "$OUT"/tmp-icons*.png

cd "$OUT"
export APPIMAGE_EXTRACT_AND_RUN=1 ARCH=x86_64
# ONNX Runtime ($ORIGIN) is found next to the program and bundled with the rest.
LD_LIBRARY_PATH="$BUILD${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" \
  "$TOOLS/linuxdeploy-x86_64.AppImage" --appdir "$APPDIR" --executable "$APPDIR/usr/bin/launchme" \
  --desktop-file "$OUT/launchme.desktop" --icon-file "$OUT/launchme.png"

# Keep the system helper independent of the AppImage's private libraries.
# OpenBNet and its optional sign-in window use the host GTK stack, like launchme-browser.
# The release build must contain both executables and the upstream notices.
mkdir -p "$APPDIR/usr/bin/openbnet/bin"
for program in openbattlenet openbnet-webview; do
  install -m 755 "$BUILD/openbnet/bin/$program" "$APPDIR/usr/bin/openbnet/bin/$program"
done
install -m 644 "$BUILD/openbnet/"{COPYING,NOTICE,umu-LICENSE,revision} "$APPDIR/usr/bin/openbnet/"
for program in launchme_dualsense_bridge launchme-dualsense-helper; do
  cp "$BUILD/$program" "$APPDIR/usr/bin/"
  strip --strip-debug "$APPDIR/usr/bin/$program"
done
if [ -x "$BUILD/launchme-browser" ]; then
  cp "$BUILD/launchme-browser" "$APPDIR/usr/bin/launchme-browser"
  strip --strip-debug "$APPDIR/usr/bin/launchme-browser"
fi

# The build system's C and C++ libraries with their loader, for systems older than it (tools/linux/AppRun).
# HarfBuzz too: linuxdeploy leaves it to the system, and the bundled Pango needs one as new as here.
COMPAT="$APPDIR/usr/lib/compat"
mkdir -p "$COMPAT"
for library in ld-linux-x86-64.so.2 libc.so.6 libm.so.6 libmvec.so.1 libdl.so.2 libpthread.so.0 librt.so.1 libresolv.so.2 \
  libutil.so.1 libanl.so.1 libstdc++.so.6 libgcc_s.so.1 libharfbuzz.so.0; do
  file=$(ldconfig -p | awk -v name="$library" '$1 == name && /x86-64/ { print $NF; exit }')
  [ -n "$file" ] || { echo "no $library on this system"; exit 1; }
  cp -L "$file" "$COMPAT/$library"
done
chmod +x "$COMPAT/ld-linux-x86-64.so.2"
getconf GNU_LIBC_VERSION | cut -d' ' -f2 > "$COMPAT/glibc-version"
rm -f "$APPDIR/AppRun"
install -m 755 "$SRC/tools/linux/AppRun" "$APPDIR/AppRun"

# Update information for AppImageUpdate, AppImageLauncher and the like: a stable build follows the stable releases, a beta
# whichever release is the newest. The channel is part of the file, like the launcher's own updater's.
CHANNEL=latest; case "$VERSION" in *-*) CHANNEL=latest-all ;; esac
export LDAI_UPDATE_INFORMATION="gh-releases-zsync|uxandai|launchme|$CHANNEL|launchme-*-x86_64.AppImage.zsync"
rm -f "$NAME.zsync"
LDAI_OUTPUT="$NAME" VERSION="$VERSION" "$TOOLS/linuxdeploy-plugin-appimage-x86_64.AppImage" --appdir "$APPDIR"
[ -s "$NAME.zsync" ] || { echo "no $NAME.zsync"; exit 1; }
readelf -W -p .upd_info "$NAME" | grep -qF "$LDAI_UPDATE_INFORMATION" || # Not by starting it: it would unpack itself and run.
  { echo "no update information in $NAME"; exit 1; }
sha256sum "$NAME"
ls -la "$OUT/$NAME"
