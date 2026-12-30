# launchme on the phone (1.0.0)

A web app served by launchme itself: opened in the phone's browser, kept on its home screen. No store app and no server
of ours in between. It replaces the assistant's page (`res/remote`), whose chat becomes one of its screens.

## What it does

| Screen | What is there | Needs |
| --- | --- | --- |
| **Now** | the game being played with its time, pause and close, a screenshot; otherwise a suggested game with its description when available, and what was played last | |
| **Library** | search, collections, a game's page: start it, install it, see its progress | |
| **Remote** | touchpad, arrows and buttons as on a pad, a keyboard that types into the field open on the screen, volume | TV mode or the desktop window in front |
| **Companion for a game** | walkthroughs on YouTube, the soundtrack, achievements: beside the game on the phone | a running game |
| **Glance** | news of your games, premieres | Glance on |
| **Friends** | who is playing what, chat where launchme has it | a signed-in account |
| **Assistant** | the chat, larger and with her pictures | the assistant on |
| **Screenshots** | the gallery, saved to the phone or shared from it | |

What is switched off in launchme, or not allowed to the current profile, is not in the app at all.

Settings → Integrations & AI → Phone → *What the phone may do* switches off the remote, the keyboard, starting games, friends and
chat, and screenshots, each on its own (since 1.2.6). The part leaves the phone's page, and the computer refuses its
requests too. The library stays visible.

## Beside a game

What the *Companion* shows depends on the game, in this order of worth:

1. **A second screen of the game itself**: an emulated console that had two (DS, 3DS, Wii U), or a PC game whose mod draws one.
2. **Live data from a mod**: a map with the player on it, the inventory, a quest list. The mod runs in the game and gives the
   data on this computer; launchme passes it to the phone and never injects anything by itself.
3. **Guides**: walkthroughs on YouTube, written guides, achievements with how to get them.
4. **Cheats**: codes for emulators and single-player games, switched on from the phone where the emulator allows it. Never for
   a game played online with others.
5. **Soundtrack**.

### A mod's own page

Some mods already draw their map or inventory as a web page on the computer (a server on `localhost`). launchme knows a
few of them (`src/net/phone_live.cpp`) and looks whether one answers; Settings → Integrations & AI → Phone takes the port of any
other. The phone then shows a tile that opens the page:

- It is served on a port of its own (the phone's port + 1), so a mod's scripts never run beside launchme's own page and
  cannot read its key.
- The tile gets a ticket that works once; it turns into an `HttpOnly` session for that game's page only.
- The phone names a page from launchme's list, never a port of its own choice, so it cannot reach other services here.
- Requests go to `127.0.0.1` only. A mod's page that needs a WebSocket of its own does not work.

### A mod's second screen

A mod that draws a second picture of the game sends it to launchme, and the phone shows it and sends the touches back
([SECOND_SCREEN.md](SECOND_SCREEN.md), since 1.2.4). It is served like a mod's own page: on the other port, with a session.

## Joining

Settings → Integrations & AI → Phone. The screen shows a QR code with the address and a six-digit PIN that works once, for two
minutes, for five tries. The phone gets a key of its own, stored in launchme only as its hash; the list of phones shows
each with its name and last visit and removes it with one press. The old key in the address (`?k=`) goes away.

A phone belongs to the profile it was joined in and works only while that profile is on. A child's profile has it only when
an administrator allows it. The phone never sees private or hidden games, settings, keys or files.

## http and https

Browsers give the share sheet with files, the service worker and full installation only to secure pages. A page from
`http://192.168.…` is not one. So everything works without them, and they are added where there is https:

- **Home network, http** (the default): use the browser's *Add to Home Screen* → *Create shortcut* where available.
  A shortcut can open a browser tab. Installing as a web app requires HTTPS on a LAN address.
- **Tailscale, https**: `tailscale serve` puts a real certificate in front of launchme's port. launchme recognises it
  and shows that address first. Sharing and installation work fully, also away from home.
- No self-signed certificate: phones warn about it on every visit, and installing one is a risk not worth taking.

## Rules for the server

- Every request except joining needs the phone's key in a header, not in the address. Pictures use a short-lived ticket.
- State changes are `POST` only, with an `Origin` that is this server's own; `Host` must be an address of this computer
  (against DNS rebinding).
- Joining is limited in tries for all phones together. A wrong PIN says nothing more than that.
- One stream of events for the page's state instead of asking every two seconds.
- The keyboard and touchpad act on launchme only, unless the player allows the whole computer in the settings.

## Order of work

1. Joining, the list of phones, the new page with *Now* and *Library*; start and install.
2. Remote: touchpad, buttons, keyboard.
3. Assistant, Glance, friends, screenshots.
4. Beside a game: walkthroughs, soundtrack, achievements. Second-screen tools for emulators and PC games.
   Done: walkthroughs, guides, cheat codes, soundtrack, achievements, a mod's own page, a mod's second screen. Open: the second screen of DS, 3DS
   and Wii U games, which the emulators draw only in a window of their own.
5. Streaming: open; Sunshine/Moonlight is what launchme already works with.
