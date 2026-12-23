# Emulation

**Settings → Emulation → Emulation setup** takes a computer from nothing to playable console games, on
Windows, Linux and macOS. It works in TV mode with a controller and in the desktop window.

1. **Layout.** Use the folders of ES-DE or EmuDeck, or of RetroDECK on Linux: they are found by themselves or chosen by
   hand and stay as they are. Or let launchme make its own, in `~/Emulation` unless you choose another place.
2. **Emulators.** Pick the consoles. What is already on the computer is marked and left alone.
3. **BIOS files.** *Find my files* looks through Downloads, Documents, the desktop and the emulation folder.
4. **Installation.** It can go on in the background. One emulator that fails does not stop the others.
5. **Done.** Drop your games into the folders; every console has its own.

Nothing is written before step 4.

## Folders

```
Emulation/
  roms/<system>   named as ES-DE and EmuDeck name them: snes, psx, ps2...
  bios/           the BIOS files that were recognised
  emulators/<id>  the emulators launchme installed
```

ES-DE or another launcher can use the same `roms` folder.

## Where emulators come from

Each one is downloaded from its own project's release page or server and checked against the published SHA-256 when
the project gives one. The list is in `src/library/emulator_install.cpp`. RetroArch's cores come from RetroArch's own
server. Emulators of Nintendo's current consoles are not in the list; one you installed yourself can be chosen on the
system's page.

Some emulators show their own first window once, with the language and the controller.

## BIOS files

launchme does not download BIOS files and does not link to any. It recognises the ones you have by their MD5, under any
name and also inside ZIP archives, and copies them under the right name to `bios/` and to DuckStation, PCSX2 and
RetroArch. Your originals stay where they were. A file that is already in place is not replaced.

The checksums (`src/library/emulation_bios_known.cpp`) are those listed by
[libretro-database](https://github.com/libretro/libretro-database).

The system software of the PlayStation 3 and PS Vita is published by Sony. The wizard opens Sony's page; once the file is
in Downloads, the last step hands it to RPCS3 or Vita3K.

## Your RomM server

[RomM](https://github.com/rommapp/romm) keeps a ROM library on a server of your own. In RomM create a client API token that
may read games and platforms, and choose to pair it: RomM shows a code for one minute. In launchme open Settings →
Emulation → RomM server, type the server's address and the code. At home the address may be plain `http`; elsewhere it
has to be `https`.

The Stores get a RomM tab with the server's games by console. A chosen game goes to its console's folder in your ROM
folder and joins the library; a game in several files keeps its own folder with the playlist of its discs. launchme only
reads from the server. The token is kept encrypted, like the other keys. *Disconnect* forgets it and leaves the
downloaded games.

## Code

| What | Where |
| --- | --- |
| Sources, versions, installing one emulator, cores | `src/library/emulator_install.*` |
| The whole run: emulators, cores, folders, BIOS files | `src/library/emulator_setup.*` |
| Recognising and copying BIOS files | `src/library/emulation_bios.*` |
| The RomM server: client, tab and settings | `src/library/romm.*`, `src/app/romm.cpp` |
| The wizard | `src/app/emulator_setup.cpp`; drawn as the installer's card, `src/ui/recomps_renderer.cpp` |
