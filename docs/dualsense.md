# DualSense over Bluetooth

The optional bridge presents up to four Bluetooth DualSense and DualSense Edge pads as USB controllers.
In **Settings → Gaming mode → Controller settings → DualSense**, enable **DualSense over Bluetooth**.
The first Bluetooth connection can also offer setup. A wired controller does not trigger the offer.
Speaker and microphone are separate, both off by default. Microphone capture requires both permission
in Launchme and an open capture stream on the virtual device. Haptics strength also affects rumble.

To suspend the bridge for one game, disable **Full DualSense support over Bluetooth** in that game's
launch options. This affects all controllers until the last opted-out game ends. It does not uninstall
drivers or guarantee compatibility with an anti-cheat system.

## Windows

Setup checks the pinned downloads against SHA-256, asks for elevation for each missing component and
registers the on-demand `LaunchmeDualSense` service. A requested restart remains pending if a subsequent
step fails. Choose **Later** to restart manually. After updating Launchme, **Repair** refreshes the
service executable in Program Files.

The bridge waits for a stream of valid control reports before hiding a Bluetooth controller. Both
the launcher and bridge check the type and checksum of full Bluetooth reports. Microphone packets
never drive controls. After a 180 ms gap the launcher releases held input and the virtual USB endpoint
returns a neutral controller state. With the speaker off, desktop audio with only one-bit noise on
the haptics channels does not start a Bluetooth audio stream.

Windows can select the virtual USB speakers as the system output. During the first four seconds
after a bridge attachment, Launchme attempts to restore each previous playback destination if it
is still available and the new default belongs to a newly added USB/IP DualSense. It leaves the
microphone and previously connected outputs alone. Games can still use the USB audio interface
for haptics. A separate XInput controller can drive the UI alongside the DualSense while Steam runs.

Controller tiles show **BT** for Bluetooth, **BT+** for a DualSense on the active USB/IP bridge, and **USB+** for a
wired USB DualSense with Launchme's LED, test and DSX mod support. Each connected DualSense gets a player slot
(P1–P4) with its own lightbar colour and player indicator LEDs; clicking the controller tile opens its options
(per-pad lightbar colour saved by hardware address across USB+ and BT+, plus trigger/haptics/audio tests).
The optional loopback **DSX mod receiver** (`127.0.0.1:6969`, enabled in **Settings → Gaming mode → Controller settings → DualSense**)
translates DSX UDP instructions (`TriggerUpdate`, `RGBUpdate`, `PlayerLED`, `MicLED`, `ResetToUserSettings`,
`GetDSXStatus`) for USB+, BT+ and Bluetooth DualSense pads without running external DSX software.
The controller list counts a bridged pad once. Its **Disconnect** button targets the physical
Bluetooth address. Multiple USB/IP pads are matched by the address in their pairing reports.
The timing value is the average interval between received reports over about a second. The four
bars show consistency, based on the longest gap in that window (up to 16, 33, 80 ms, or longer).
Scheduling delays can affect both measurements. Neither measures radio power or button-to-screen
latency. Timing stays hidden when the reader has no recent measurements.

The service runs as LocalSystem. It uses HidHide for physical pads and usbip-win2 to import the virtual
devices from `127.0.0.1:3240`. Other local processes can reach that listener. The launcher checks the
named pipe server PID against the service. Closing the pipe ends the session. The service records its
own hidden devices in `%ProgramData%\Launchme DualSense Bridge\hidden.txt` before hiding them and retries
cleanup on the next start. Logs are beside that file. If a pad stays hidden after an interruption,
restart Launchme and check the HidHide configuration. Leave unrelated devices alone.
The Windows uninstaller removes the service and leaves the shared drivers installed.

## Linux (experimental, pending build and hardware verification)

The bridge runs as the desktop user. The launcher owns a private socket connected to its stdin/stdout.
Closing that socket releases the session. The bridge exchanges reports over hidraw, with the kernel
Bluetooth stack still running. A separate local socketpair per controller carries USB/IP requests from
`vhci_hcd`. The virtual copy of pairing report `0x09` has a distinct address because
[hid-playstation rejects duplicate addresses](https://github.com/torvalds/linux/blob/master/drivers/hid/hid-playstation.c#L549-L565).

Setup needs systemd, pkexec, writable system directories and the kernel's vhci_hcd module.
It installs `launchme-dualsense-helper` in `/usr/local/libexec/launchme`, a systemd socket and service,
a UID configuration, a udev rule and a WirePlumber 0.5 configuration. A new desktop session may be
needed for WirePlumber to load the audio rules. The helper is privileged. Its socket authorizes
the installing account, so only enable it for a trusted account. It checks the peer and device,
hides the physical pad for the connection and attaches a local USB/IP socket. Disconnecting releases
that socket and restores the device permissions. No custom kernel module or BlueZ override is used.
The helper is original code informed by [DualSenseClient's LinuxHelper](https://github.com/DualSenseClient/DualSenseClient/tree/main/extras/LinuxHelper).
To remove the integration, turn off the bridge and run `sudo sh dualsense-setup.sh uninstall` from
the extracted package's `usr/bin` directory.

## Verification

Run `ctest -R dualsense --output-on-failure` in the build tree (add `-C Release` for Visual Studio).
The tests use synthetic data, injected clients and, on Linux, a private socketpair. They do not install
drivers. For hardware validation, check each model with Bluetooth and USB separately. In a game with
native DualSense support, check for one controller, adaptive triggers, haptics, independent speaker and
microphone switches, and return of the original Bluetooth controller on exit. Repeat after reconnecting
and after suspending the bridge for a game. Verify the default system audio output stays unchanged.

See [vds provenance and changes](../third_party/vds/README.launchme.md) and the bundled vds and Opus
licenses in `plugin-packages/licenses`.
