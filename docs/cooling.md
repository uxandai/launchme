# Cooling and GPU presets

Open **Battery and power** in the combined panel or the **Power** widget in the standalone drawer.
The same page is available over a game. On a PC without a TDP control, the profiles follow the
power mode. Only detected integrations appear.

Use Left and Right to browse, or press A to cycle through profiles. Choose **Apply** to send the
changes. Power mode and TDP retain their existing immediate controls. **Only for this game**
keeps the selection for the next launch. A child can play with the owner's saved presets but
cannot edit them in the panel.

## Windows

- Create and test configurations in [Fan Control](https://getfancontrol.com/docs/). Launchme
  looks for a running copy or a standard installation and lists JSON files in its
  `Configurations` directory. For a portable installation, start Fan Control first or set
  `LAUNCHME_FANCONTROL` to the absolute directory containing `FanControl.exe`.
- MSI Afterburner exposes profiles 1 through 5. The panel and game properties use the same
  saved GPU profile. A profile can change clocks and power limits too. Keep each fan under
  the control of a single program.
- Select an **after the game** preset for each Windows tool if you want Launchme to switch
  back. **Unchanged** leaves the tool alone. Windows may ask for permission. Launchme can
  confirm dispatch of the command, not the resulting fan speed. The external programs keep
  running independently if Launchme exits.

## Linux

Launchme looks for [Handheld Daemon](https://github.com/hhd-dev/hhd) on its local Unix socket.
The supported device layout is `tdp.asus.fan`. A named profile must contain automatic fan
control or a complete manual curve. Only the fan settings are sent to HHD. Controller, TDP
and other profile settings remain untouched. Launchme keeps the previous fan state in memory
for restoration at the end of the session. Unsupported devices and incomplete presets are
omitted. Fan curves are edited in HHD.
