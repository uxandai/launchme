# Friends

**Friends** (the drawer's tile in TV mode, the sidebar entry in desktop mode) lists the friends of every account
connected for its games. With Steam alone it is one list. Once Xbox or Epic is connected and switched on in
**Settings → Library**, a row of tabs appears: **Everyone**, then one tab per network. ← / → changes the tab from
anywhere in the list.

| Network | Names | Online | Game | Pictures | Selecting a friend |
| --- | --- | --- | --- | --- | --- |
| Steam | yes | yes | yes | yes | chat in Launchme with [Aurelia](AURELIA.md), else in the Steam client |
| Xbox | yes | yes | yes | yes | their profile on xbox.com |
| Epic | yes | no | no | no | their profile on store.epicgames.com |
| Battle.net | – | – | – | – | the tab opens the Battle.net client |

Everyone is ordered by what they are doing: in a game, online, offline, no status. A network that does not
answer says so in its own tab and never hides the others. Xbox and Epic are asked when the list opens, at most
once a minute. Nothing is written to any account.

## Where it comes from

- **Xbox**: the `friends` command of `launchme-xbox` (0.3.0 or newer) with the session used for the library. It
  reads Xbox Live's people service, as [xbox-webapi](https://github.com/OpenXbox/xbox-webapi-python) does. Linux
  and macOS build the helper from this repository. Windows downloads the pinned release: until a release with
  0.3.0 is published and pinned (`tools/pin_xbox_helper.py`), its tab asks for a newer helper.
- **Epic**: the launcher's own friends and account services, through the account worker that keeps the token.
  They are undocumented; [egs-api](https://docs.rs/crate/egs-api) uses the same addresses. Presence needs Epic's
  chat protocol, which Launchme does not speak, so Epic friends are listed without a status.
- **Battle.net**: only a client signed in to Blizzard's login server gets the friends list. OpenBNet has the
  code for it and warns that Blizzard's licence does not allow other programs to connect there; a second sign-in
  also ends the first client's. Launchme therefore does not connect and offers the client instead.

## Implementation

`src/friends/friend_networks.*` parses the answers (`friend_networks_tests`), `src/app/friend_networks.cpp` asks,
puts the lists together and handles the tabs (`launcher_screens friends`). `FriendInfo::network` tells them apart;
ids of other networks have the top bit set, so they never meet a SteamID64.

No live Xbox or Epic account has been used to test this yet: the tests run on fixtures.
