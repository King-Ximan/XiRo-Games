# XiWorld 1.43: multiplayer and the shared theatre

Players share Xi World live: they see each other walk around, wave and use quick phrases, high five, and watch the
XiWorld Theatre in sync. Everyone is always themselves: their own Muse name and avatar from their profile (F2). A
player with no Muse name shows as XiRo. There is no building in multiplayer.

## Playing

- **Open:** Gamebar > Multiplayer, or F4 on a keyboard.
- **Join the main world:** everyone in Xi World together. The server puts players in groups of up to 24, filling
  one before starting the next. "Join a friend's group" types their Muse name and puts you in their group if it
  has room.
- **Private rooms:** make one and you get a 6-letter code (like `XI7Q2K`) and you're its host; friends join with
  the code (D-pad up/down changes a letter, left/right moves; a keyboard just types it). Up to 12 players.
- PC (XiWorld.exe) and Xbox players play together.
- **Emotes:** wave, cheer, dance, point, bow. **Quick phrases:** a fixed list ("Hi!", "Follow me", "Nice one!", "Come watch",
  ...). There is no typed chat.
- **Voice (off until you turn it on):** Multiplayer > Voice. Hold B to talk, or switch to open mic. You hear
  players near you (full volume within 3 m, silent past 15 m) who also have voice on, from where their avatar
  stands. Hiding a player also stops hearing them; a room's host, Xi and moderators can turn a player's voice off.
  Voice works in private rooms and the main world. Say "go to <name>" (with voice commands on, F3) to walk to a
  player.
- **Players:** high five (stand close, both press), go to a player, hide a player's phrases and emotes, report.
  A room's host can remove a player and give someone the theatre controls, and can lock the room.
- **No building in multiplayer:** the city menu stays closed while you're in a room or the main world, and the
  server refuses building messages (`no-building`). Leaving puts your own street back as it was.

## Your Muse name in the main world

- The first time you join, your Muse name is tied to this copy of XiWorld (a random device key in
  `multiplayer.txt`; the server keeps only its SHA-256). Nobody else can use that name in the main world.
- **Name code:** to use your name on another PC or Xbox, ask for a name code (8 letters, good for 24 hours) and
  enter it on the other device. The name moves there.
- Names with rude words are refused. A blocked name or device can't join.
- **Picture avatars** are held until the owner approves them. Until then other players see you as a hologram
  figure with your name.

## Owner tools (Xi)

The owner key (`world_admin_key=` in the owner's `multiplayer.txt`, the same as the Worker's `WORLD_ADMIN_KEY`
secret) unlocks Multiplayer > Owner tools in the main world: review waiting pictures (approve or turn down), block
a name (and its device) or unblock it, and make or remove moderators, who can block names too.

## The XiWorld Theatre

The theatre stands on the plaza on the east side of Xi World (Multiplayer > Go to the XiWorld Theatre). The host,
or the player the host gives the controls to, picks a video and plays, pauses or skips for everyone; others can
ask for a video from the room's list. Sound gets louder as you walk closer to the screen.

- **What can play:** videos at web links in the host's `theatre.txt` (one `Title | https://...` per line, in the
  game's folder), or "same file" videos that every player has in their own Videos folder with the same name.
  YouTube and streaming services don't work here. Only show videos you own or have the rights to show to a group.
- **How it stays in sync:** the server keeps the show's state (which video, playing or paused, the position and the
  server time it was set). Each game measures its clock against the server's (ping and pong; the pair with the
  shortest round trip wins) and works out where the video should be right now. More than a second off, it jumps;
  a little off, it plays up to 5% faster or slower until it's back in step. A new show starts 1.5 seconds after it's
  picked, so everyone can load it, and a late joiner starts at the same moment as everyone else.

## The room server

`server/xiworld-rooms` is a Cloudflare Worker with SQLite-backed Durable Objects (WebSocket hibernation, so a
quiet room costs nothing): one per private room, one per main-world group, one for the main world's names and
groups, and one for reports. `src/room.js` and `src/world.js` hold the rules; the local test server uses the same
files. The game reads the server's address from `multiplayer.txt` in its folder (`server=...`).

- `POST /rooms` makes a room: `{ code, hostKey }`. The host key stays in the maker's `multiplayer.txt`.
- `GET /rooms/<CODE>` tells whether it exists. `GET /rooms/<CODE>/ws` is the game's WebSocket for a room.
- `GET /world/ws?near=<Muse name>` is the main world's WebSocket (`near` joins a friend's group).
- `GET /admin/reports` lists reports (header `X-Admin-Key` = the `ADMIN_KEY` secret).

Messages (JSON, `t` is the type):

| From the game | What it does |
| --- | --- |
| `hello { v, name, avatar, pic?, hostKey?, key?, adminKey?, transfer? }` | join (pic: 128 x 128 PNG, base64; key: device key; transfer: a name code) |
| `pose { p, y, a, h? }` | position, facing, walk/run/jump/crouch/ride/fly, what's held (up to 10 a second while moving) |
| `emote { e }`, `say { k }`, `hi5 { to }` | emote, quick phrase by number, high five |
| `theatre { op: load/play/pause/seek/stop/list-add/list-remove/give }`, `theatre-ask { i }` | the theatre |
| `lock { on }`, `kick { id }`, `report { id, why }`, `ping { c }`, `hb` | host tools, reports, clock, heartbeat |
| `name-code`, `admin { op: pics/approve/block/unblock/mod }` | main world: name code, owner tools |
| `voice-on { on }`, `voice { s, d }`, `voice-mute { id, on }` | voice: on/off, a 60 ms chunk (16 kHz IMA ADPCM, base64), host turns a player's voice off |

The server answers with `welcome` (you, the others, the theatre, `world`, `admin`, `picOk`), `join`, `leave`,
`pose`, `emote`, `say`, `hi5-ask`, `hi5`, `theatre`, `theatre-ask`, `pic`, `pic-ok`, `role`, `admin-pics`,
`admin-done`, `name-code`, `voice-on`, `voice`, `voice-muted`, `locked`, `reported`, `pong` and `error` (`no-room`, `version`, `full`, `name-taken`,
`rude-name`, `blocked`, `no-key`, `locked`, `removed`, `no-building`).

## Privacy

Only the Muse name, the avatar (a picture avatar as a small picture), the room code or group and where the player
is go to the server. In the main world the server keeps each Muse name with a SHA-256 of its device key, and a
picture avatar while it waits for the owner's review and after approval; blocked names are kept until unblocked.
With voice on, what a player says goes through the server live to nearby players who also have voice on, and is
never recorded or kept. Reports keep the reporter's and the reported player's Muse
names and the room's last few events. No real names, emails, ages, locations, recordings or chat.

## Tests

- `cd server/xiworld-rooms && npm test`: the room and main-world rules (joining, names and keys, name codes,
  rude names, groups of 24, poses, no building, theatre clock, host and owner tools, picture review, reports,
  waking after hibernation).
- `node test/local-server.mjs --admin-key ownerkey` + `node test/e2e.mjs http://127.0.0.1:8787` (a room) and
  `node test/world-e2e.mjs http://127.0.0.1:8787` (the main world). Both pass against `wrangler dev` too (the real
  Worker and Durable Objects, run locally).
- The PC build (`build-xiworld-pc.yml`) runs two copies of XiWorld.exe in one room on the local server
  (`--mp-selftest host|guest`), then in the main world: they must see each other (Destiny as her jaguar, the guest
  with their own picture), see each other move, find building refused, and agree on the theatre clock within a
  tenth of a second; in the main world they must land in the same group, the host (with the owner key) approves
  the guest's picture, and only then does it show.

## Not in 1.43

Building in multiplayer, typed chat, the talking avatar assistant and
ElevenLabs voices (planned), headset hand movement, carrying or throwing shared
objects, and voice commands for multiplayer. A game sold in the Xbox console store must use Xbox network for online
play; that's a separate step if XiWorld goes there.
