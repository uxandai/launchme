# A game's second screen on the phone (1.2.4)

A mod draws a second picture of a PC game (the hand of cards, a map, the inventory), and launchme shows it on the player's
phone and passes the touches back. No wires, nothing to install on the phone: the page belongs to [launchme on the
phone](PHONE.md). The first mod is Balatro's, in `mods/balatro-second-screen` of
[launchme-plugins](https://github.com/uxandai/launchme-plugins).

launchme puts nothing into the game. The mod connects by itself, only on this computer, while phone access is on.

## For the player

1. Settings → Integrations & AI → Phone: switch it on and join the phone.
2. Install the game's mod.
3. Start the game. When the mod connects, open **Second screen** under *Now* and turn the phone sideways.
4. Tap the button in the upper right for full screen if your browser supports it. The picture keeps its proportions.

While nobody looks at the page, the mod draws nothing and the game is as it was.

## For a mod

Connect to `127.0.0.1:47613` and send this, with no `Origin` header (a web page cannot leave it out, so pages are refused):

```
GET /second-screen HTTP/1.1
Host: 127.0.0.1
Connection: Upgrade
Upgrade: launchme-second-screen

```

The answer is `HTTP/1.1 101`. Nothing listens while phone access is off: try again every few seconds. After the empty line
both sides send messages: one letter, the length of the content in four bytes, the content. All numbers are big-endian.

| From the mod | Content |
| --- | --- |
| `H` | JSON: `{"name":"Balatro","app":"2379780","width":1240,"height":1080}`. First, within 5 seconds; again when the size changes. `app` is the Steam AppID and may be left out; launchme finds the game by it or by `name`. A side has 16 to 2560 pixels. |
| `R` | u32 number, u16 width, u16 height, then rows of RGBA from the top. launchme makes a JPEG of it. |
| `J` | u32 number, then a finished JPEG or PNG. |
| `P` | Empty. Optional keepalive while idle so a mod can detect a lost connection and reconnect. No reply. |

| From launchme | Content |
| --- | --- |
| `V` | u8 phones looking, u16 width, u16 height of the phone's page in pixels. With one or more send a fresh picture at once; with 0 send none. |
| `T` | u8 phase (0 down, 1 move, 2 up, 3 cancelled), u8 finger, u16 x, u16 y in the picture's pixels, u32 number of the picture the player was looking at. |

- Send at most 30 pictures a second, and never from the game's own thread. A slow phone gets the newest picture and misses the ones between.
- One game at a time: a new one takes the place of the last.
- `second_screen_tests --serve <port> res/phone/screen.html` stands in for launchme when a mod is being written.

The code: `src/net/second_screen.cpp` (both sides of the hub), `src/net/web_socket.cpp`, `res/phone/screen.html`.

## Not here

The second screens of DS, 3DS and Wii U games. Emulators draw them in windows of their own; that needs capturing a window.
