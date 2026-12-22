#!/usr/bin/env bash
# Pinned upstream build. --bundle is used on the packaging host, before creating the AppImage.
# With no arguments this remains an opt-in fallback for unbundled developer builds.
set -euo pipefail
umask 077
unset LD_LIBRARY_PATH LD_PRELOAD
export PATH="$HOME/.cargo/bin:$PATH"
rev=67596dc528fe8db40d4c9d149dd2d5a21dbc2d64
digest=4ef5842118a9af817e718d8d52563df2ef01bd7e73b1665b5a11673b3811fd0d
data="${XDG_DATA_HOME:-$HOME/.local/share}"
[[ "$data" = /* ]] || data="$HOME/.local/share"
base="$data/launchme/openbnet"
if [[ $# -ne 0 ]]; then
    [[ $# = 2 && $1 = --bundle && $2 = /* && $2 != / ]] || exit 2
    base="$2/openbnet"
    export CARGO_TARGET_DIR="$2/openbnet-target"
    mkdir -p "$base"
    pkg-config --exists gtk4 webkitgtk-6.0 || { echo "Missing GTK4 or WebKitGTK 6.0"; exit 2; }
else
    mkdir -p "$base"
    exec >"$base/build.log" 2>&1
    unset CARGO_TARGET_DIR
fi
for tool in cargo rustc cc curl sha256sum tar; do
    command -v "$tool" || { echo "Missing $tool"; exit 2; }
done
work=$(mktemp -d "$base/.build-XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
cd "$work"
curl --proto '=https' --proto-redir '=https' -fLsS --retry 2 --max-time 180 \
    "https://codeload.github.com/GloriousEggroll/openbnet/tar.gz/$rev" -o source.tar.gz
printf '%s  source.tar.gz\n' "$digest" | sha256sum --check -
tar -xzf source.tar.gz --strip-components=1
packages=(-p openbnet)
if command -v pkg-config && pkg-config --exists gtk4 webkitgtk-6.0; then
    packages+=(-p openbnet-webview)
fi
export CARGO_TARGET_DIR="${CARGO_TARGET_DIR:-$work/target}"
cargo build --locked --release --jobs 4 "${packages[@]}"
mkdir -p "$base/bin"
for file in openbnet-webview openbattlenet; do
    [[ -x "$CARGO_TARGET_DIR/release/$file" ]] || continue
    install -m 755 "$CARGO_TARGET_DIR/release/$file" "$work/$file"
    mv -f "$work/$file" "$base/bin/$file"
done
cp COPYING NOTICE "$base/"
cp crates/openbnet-runner/vendor/umu/LICENSE "$base/umu-LICENSE"
if [[ $# -ne 0 ]]; then
    test -x "$base/bin/openbattlenet"
    test -x "$base/bin/openbnet-webview"
fi
printf '%s\n' "$rev" > "$base/revision"
