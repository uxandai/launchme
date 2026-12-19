# vds in launchme

The core of `launchme_dualsense_bridge` (DualSense / DualSense Edge over Bluetooth shown to games as a USB pad).

- Upstream: https://github.com/hurryman2212/vds, commit `ec531599dfdd02e14ce68efd8c0d2dcb439894a5`.
- License: MIT (`LICENSE` here, shipped as `plugin-packages/licenses/vds.txt`). Copyright (C) 2026 Jihong Min and
  the contributors named in each file.

## What is here

The bridge uses `include/` (the DualSense USB descriptors and report layouts), the shared
protocol code in `src/` (output state, the 0x31 / 0x36 Bluetooth reports, the 48 kHz audio to haptics + Opus
speaker split, the microphone decoder, CRCs) and the Windows platform code in `src/platform/win32/` (the
Bluetooth HID transport, the HidHide client, the USB/IP server that usbip-win2 attaches to).

The shared loops from `vdsd.cc` live in `src/dualsense_bridge/bridge_core.inc`. The Windows adapter
is `bridge_windows.cpp` with launchme's `bridge_windows_main.inc`. The Linux adapter uses a new hidraw
transport and a socketpair port of the USB/IP session code. See [the bridge notes](../../docs/dualsense.md).
The vds service, control pipe, controller database, `vdsctl`, the Linux backend (its `vds_hcd` kernel module and
raw L2CAP) and the build scripts are not used and not copied.

## Changes to the files here

- `src/platform/win32/vds_hidhide.hh/.cc`: `device_hidden()` and `unhide_device()` added, so the bridge can reveal
  the instances a crashed run left hidden (it keeps its own list and never touches what the player hid).

- From vds pull request #20 (https://github.com/hurryman2212/vds/pull/20, FriedSnowman, commit `97d73ac`, not
  merged upstream; reported to fix the Windows haptics latency of issue #21), taken in part:
  - `src/platform/win32/vds_playout.hh` (new): the adaptive playout target (0-60 ms instead of a fixed ~256 ms
    prefill), used by `bridge_windows.cpp`.
  - `src/platform/win32/vds_bt.hh/.cc`: `BluetoothTransportError`; output writes time out after 2 s; a short write
    is a failure; haptics older than 30 ms in the HID queue are dropped, at most 2 queued; launchme's
    `rumble_gain_percent` scales the classic motors before each write (checksum redone).
  - `src/vds_protocol.hh/.cc`: haptics rounded instead of truncated, the gain applied before the 8-bit step
    (`PcmAudioExtractor::set_haptics_gain`), `amplify_rumble_report`, `AudioChunk::queued_at`; the game's motor
    power level and haptic low-pass filter are forwarded, and improved rumble emulation carries the motor bytes.
  - Not taken: its shared sequence counter across report types, its swapped power-reduction bitfields in
    `ds5_protocol.h` (unverified), the per-second diagnostics, the persistent gain file and `vdsctl` commands.

- launchme's own additions (ideas from Virmin8's fork https://github.com/Virmin8/vds, written anew, no code taken):
  `src/vds_protocol.hh/.cc` gained the haptics-only 0x33 report (`build_haptics_only_packet`, the 0x36 blocks
  without the speaker block), a settable controller buffer length (`HapticsPacketBuilder::set_buffer_length`, also
  in `build_bt_mic_report`) and `AudioChunk::has_speaker_signal`; the HID writer treats 0x33 as audio.
- `src/platform/win32/vds_usbip.cc` uses an exclusive loopback bind, a bounded import handshake, a local
  first-instance pipe and splits large PCM transfers at the vds frame limit.
- `src/vds_log.cc` skips file permission changes when logging to `/dev/null`.
- Credit: the Bluetooth haptics report layout was first worked out by SAxense (https://github.com/egormanga/SAxense,
  https://apps.sdore.me/SAxense), whose research vds and these changes build on.

Everything else is byte-for-byte upstream. Update by replacing the files from a newer commit and re-applying the
change above and the ones listed at the top of `bridge_windows.cpp`.
