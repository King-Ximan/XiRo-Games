// © 2026 King Ximan. All rights reserved.
// XiWorld 1.42 multiplayer - one room's rules, shared by the Cloudflare Durable Object (src/worker.js) and the
// local test server (test/local-server.mjs), so both behave exactly the same.
//
// A room is private: players join by its 6-letter code. Each player is only their Muse name and avatar (XiRo when
// no Muse name is set). The room keeps the shared Xi World street (pieces placed from the city menu) and the
// plaza theatre's state; positions, emotes and phrases are passed on and not kept.
//
// Messages are small JSON objects with a "t" (type). See docs/MULTIPLAYER.md for the full list.

export const PROTOCOL = 1;
export const MAX_PLAYERS = 12;
export const MAX_PIECES = 300;
export const HOLD_MS = 8000;              // a selected piece stays held this long unless renewed
export const HI5_MS = 2500;               // both players press within this time
export const HI5_RANGE = 3.0;             // metres
export const MAX_POSES_PER_SEC = 20;
export const MAX_PIC_CHARS = 65536;       // base64 of a 128 x 128 picture
export const MAX_THEATRE_LIST = 20;
export const MAX_BANNED = 50;
export const MAX_RECENT = 20;
// Player voice (Xi, Dec 29: private rooms and the main world). Short IMA ADPCM chunks (16 kHz speech), passed live
// to nearby players who also have voice on, and never kept.
export const VOICE_RANGE = 15.0;          // metres: further away, you don't hear them
export const MAX_VOICE_PER_SEC = 25;      // chunks a second from one player (the game sends 60 ms chunks)
export const MAX_VOICE_CHARS = 4000;      // base64 of one chunk

// Fixed quick phrases: players pick one by number, so there is no typed chat.
export const PHRASES = [
  "Hi!", "Follow me", "Nice one!", "Come watch", "Over here",
  "Thank you", "Good game", "Be right back", "Let's go!", "Bye!",
];
export const EMOTES = ["wave", "cheer", "dance", "point", "bow"];
export const REPORT_REASONS = ["name", "picture", "griefing", "bothering", "other"];
export const ANIMS = ["idle", "walk", "run", "jump", "crouch", "sit", "ride", "fly", "swim"];

const CODE_LETTERS = "ABCDEFGHJKMNPQRSTUVWXYZ23456789";   // no 0/O, 1/I/L

export function makeCode(random = Math.random) {
  let s = "";
  for (let i = 0; i < 6; i++) s += CODE_LETTERS[Math.floor(random() * CODE_LETTERS.length)];
  return s;
}

export function isCode(code) {
  return typeof code === "string" && code.length === 6 && [...code].every((c) => CODE_LETTERS.includes(c));
}

export function makeKey(random = Math.random) {
  let s = "";
  for (let i = 0; i < 32; i++) s += "abcdefghijkmnpqrstuvwxyz23456789"[Math.floor(random() * 32)];
  return s;
}

function finite(n, lo, hi) {
  return typeof n === "number" && Number.isFinite(n) && n >= lo && n <= hi;
}

function vec3(p, lim = 2000) {
  return Array.isArray(p) && p.length === 3 && p.every((v) => finite(v, -lim, lim)) ? p.map((v) => Math.round(v * 1000) / 1000) : null;
}

// Muse names as typed in the game: printable, no control characters, 1-24 characters.
export function cleanName(name) {
  if (typeof name !== "string") return "";
  const s = name.replace(/[\u0000-\u001f\u007f-\u009f\u200b-\u200f\u2028-\u202e\u2066-\u2069]/g, "").trim();
  return [...s].slice(0, 24).join("");
}

export function cleanAvatar(avatar) {
  if (avatar === "xiro" || avatar === "jaguar") return avatar;
  if (typeof avatar === "string" && avatar.startsWith("custom:")) return "custom";
  return "xiro";
}

export function validSource(mode, src) {
  if (mode === "url") {
    if (typeof src !== "string" || src.length > 500) return false;
    try {
      const u = new URL(src);
      return u.protocol === "https:" && !u.username && !u.password;
    } catch { return false; }
  }
  if (mode === "file") return typeof src === "string" && src.length > 0 && src.length <= 120 && !/[\\/:*?"<>|]|\.\./.test(src);
  return false;
}

// store: getMeta() -> object|null, setMeta(obj), allPieces() -> [], putPiece(p), delPiece(id), clearPieces(),
//        setPic(pid, data), getPic(pid), delPic(pid), addReport(report)
// now(): milliseconds (server clock)
export class Room {
  // world: a group of the shared main world (world.js) rather than a private room. building: shared pieces on the
  // street; off in 1.42 (Xi, Dec 29: no building on the main map), kept for a shared Builder lab later.
  // onWorld(player, msg): world mode, for owner tools and name codes (answered by the main world).
  constructor({ store, now = () => Date.now(), code = "", world = false, building = false, onWorld = null }) {
    this.store = store;
    this.now = now;
    this.code = code;
    this.world = world;
    this.building = building;
    this.onWorld = onWorld;
    this.players = new Map();     // id -> { id, name, avatar, host, joined, conn, pose, poseTimes, hi5 }
    this.holds = new Map();       // piece id -> { by, until }
    this.recent = [];             // short log for reports
    this.nextPlayer = 1;
    const meta = store.getMeta();
    this.meta = meta;             // null until the room is made
    this.pieces = new Map();
    for (const p of store.allPieces()) this.pieces.set(p.id, p);
  }

  get exists() { return !!this.meta; }

  // Makes the room (POST /rooms). Returns the host key, which only the maker's game keeps.
  create(hostKey) {
    if (this.meta) return false;
    this.meta = {
      code: this.code, hostKey, made: this.now(), locked: false, banned: [], nextPiece: 1,
      theatre: { mode: "", src: "", title: "", playing: false, pos: 0, at: this.now(), rev: 0 },
      list: [], controller: "",   // controller: the Muse name the host gave the theatre controls to
    };
    this.store.setMeta(this.meta);
    return true;
  }

  saveMeta() { this.store.setMeta(this.meta); }

  // A main-world group makes itself the first time someone arrives.
  ensureWorld() {
    if (this.meta) return;
    this.meta = {
      code: this.code, hostKey: "", made: this.now(), locked: false, banned: [], nextPiece: 1,
      theatre: { mode: "", src: "", title: "", playing: false, pos: 0, at: this.now(), rev: 0 },
      list: [], controller: "",
    };
    this.store.setMeta(this.meta);
  }

  log(text) {
    this.recent.push(`${new Date(this.now()).toISOString()} ${text}`);
    if (this.recent.length > MAX_RECENT) this.recent.shift();
  }

  send(player, msg) {
    try { player.conn.send(JSON.stringify(msg)); } catch { /* gone */ }
  }

  broadcast(msg, exceptId = null) {
    const text = JSON.stringify(msg);
    for (const p of this.players.values()) {
      if (p.id === exceptId) continue;
      try { p.conn.send(text); } catch { /* gone */ }
    }
  }

  publicPlayer(p, withPic = true) {
    const o = { id: p.id, name: p.name, avatar: p.avatar, host: p.host };
    if (p.pose) o.pose = p.pose;
    if (p.voiceOn) o.voice = true;
    if (p.voiceMuted) o.voiceMuted = true;
    if (withPic && p.avatar === "custom" && p.picOk !== false) { const pic = this.store.getPic(p.id); if (pic) o.pic = pic; }
    return o;
  }

  hostPresent() {
    for (const p of this.players.values()) if (p.host) return p;
    return null;
  }

  // Who runs the theatre: the player the host gave it to, else the host, else whoever has been here longest.
  controller() {
    if (this.meta?.controller) for (const p of this.players.values()) if (p.name === this.meta.controller) return p;
    const host = this.hostPresent();
    if (host) return host;
    let first = null;
    for (const p of this.players.values()) if (!first || p.joined < first.joined) first = p;
    return first;
  }

  theatreState() {
    const c = this.controller();
    return { ...this.meta.theatre, controller: c ? c.id : "", list: this.meta.list };
  }

  // A player's record as kept on the socket (the Durable Object keeps it across hibernation).
  attachment(p) {
    return { id: p.id, name: p.name, avatar: p.avatar, host: p.host, joined: p.joined, picOk: p.picOk, admin: !!p.admin, voiceOn: !!p.voiceOn, voiceMuted: !!p.voiceMuted };
  }

  // After the Durable Object wakes, its sockets come back with their attachments.
  restore(conn, att) {
    if (!att || !att.id) return;
    const p = { ...att, conn, pose: null, poseTimes: [], hi5: null, voiceTimes: [] };
    this.players.set(p.id, p);
    const n = parseInt(String(att.id).slice(1), 10);
    if (Number.isFinite(n) && n >= this.nextPlayer) this.nextPlayer = n + 1;
  }

  error(conn, code, text) {
    try { conn.send(JSON.stringify({ t: "error", code, text })); } catch { /* gone */ }
  }

  // hello: { t:"hello", v, name, avatar, pic?, hostKey? }  Returns the player, or null (and closes the socket).
  // who: in a main-world group, what the main world said about this player ({ name, admin, mod, picOk }).
  hello(conn, msg, who = null) {
    if (this.world) this.ensureWorld();
    if (!this.meta) { this.error(conn, "no-room", "There is no room with that code."); conn.close(4004, "no room"); return null; }
    if (msg.v !== PROTOCOL) { this.error(conn, "version", "Update XiWorld to join this room."); conn.close(4005, "version"); return null; }
    const isHost = this.world ? !!(who && (who.admin || who.mod))
      : typeof msg.hostKey === "string" && msg.hostKey.length > 0 && msg.hostKey === this.meta.hostKey;
    let name = (this.world ? cleanName(who?.name) : cleanName(msg.name)) || "XiRo";
    if (!isHost && this.meta.locked) { this.error(conn, "locked", "The host has locked this room."); conn.close(4003, "locked"); return null; }
    if (!isHost && this.meta.banned.includes(name.toLowerCase())) { this.error(conn, "removed", "The host removed you from this room."); conn.close(4003, "removed"); return null; }
    if (this.players.size >= MAX_PLAYERS) { this.error(conn, "full", "This room is full (12 players)."); conn.close(4009, "full"); return null; }
    const taken = (n) => [...this.players.values()].some((p) => p.name.toLowerCase() === n.toLowerCase());
    if (name === "XiRo") {
      // Players with no Muse name all show as XiRo; number them so they can be told apart.
      let k = 2;
      while (taken(name)) name = `XiRo ${k++}`;
    } else if (taken(name)) {
      this.error(conn, "name-taken", `Someone named ${name} is already in this room.`);
      conn.close(4001, "name taken");
      return null;
    }
    const avatar = cleanAvatar(msg.avatar);
    const p = { id: `p${this.nextPlayer++}`, name, avatar, host: isHost, joined: this.now(), conn, pose: null, poseTimes: [], hi5: null, voiceTimes: [],
      picOk: this.world ? !!who?.picOk : true, admin: !!who?.admin };
    if (avatar === "custom" && typeof msg.pic === "string" && msg.pic.length <= MAX_PIC_CHARS && /^[A-Za-z0-9+/=]+$/.test(msg.pic))
      this.store.setPic(p.id, msg.pic);
    this.players.set(p.id, p);
    if (conn.setAttachment) conn.setAttachment(this.attachment(p));
    this.log(`${name} joined`);
    this.send(p, {
      t: "welcome", v: PROTOCOL, you: p.id, name, room: this.code, host: isHost, locked: this.meta.locked,
      world: this.world, admin: !!p.admin, building: this.building, picOk: p.picOk,
      now: this.now(), phrases: PHRASES, emotes: EMOTES,
      players: [...this.players.values()].filter((o) => o.id !== p.id).map((o) => this.publicPlayer(o)),
      pieces: [...this.pieces.values()],
      theatre: this.theatreState(),
    });
    this.broadcast({ t: "join", player: this.publicPlayer(p) }, p.id);
    this.broadcast({ t: "theatre", state: this.theatreState() }, p.id);   // the controller may have changed
    return p;
  }

  leave(id) {
    const p = this.players.get(id);
    if (!p) return;
    this.players.delete(id);
    this.store.delPic(id);
    for (const [pid, h] of this.holds) if (h.by === id) this.holds.delete(pid);
    this.log(`${p.name} left`);
    this.broadcast({ t: "leave", id });
    if (this.players.size) this.broadcast({ t: "theatre", state: this.theatreState() });
  }

  message(id, msg) {
    const p = this.players.get(id);
    if (!p || !msg || typeof msg.t !== "string") return;
    const now = this.now();
    switch (msg.t) {
      case "ping":
        this.send(p, { t: "pong", c: msg.c, s: now });
        break;

      case "pose": {
        p.poseTimes = p.poseTimes.filter((t) => now - t < 1000);
        if (p.poseTimes.length >= MAX_POSES_PER_SEC) return;
        p.poseTimes.push(now);
        const pos = vec3(msg.p);
        if (!pos || !finite(msg.y, -10, 10)) return;
        const pose = { p: pos, y: Math.round(msg.y * 1000) / 1000, a: ANIMS.includes(msg.a) ? msg.a : "idle" };
        if (typeof msg.h === "string" && msg.h.length <= 32) pose.h = msg.h;
        p.pose = pose;
        this.broadcast({ t: "pose", id, ...pose }, id);
        break;
      }

      case "emote":
        if (!EMOTES.includes(msg.e)) return;
        this.broadcast({ t: "emote", id, e: msg.e });
        break;

      case "say":
        if (!Number.isInteger(msg.k) || msg.k < 0 || msg.k >= PHRASES.length) return;
        this.log(`${p.name} said "${PHRASES[msg.k]}"`);
        this.broadcast({ t: "say", id, k: msg.k });
        break;

      case "hi5": {
        const other = this.players.get(msg.to);
        if (!other || other.id === id) return;
        if (p.pose && other.pose) {
          const d = Math.hypot(p.pose.p[0] - other.pose.p[0], p.pose.p[2] - other.pose.p[2]);
          if (d > HI5_RANGE) return;
        }
        if (other.hi5 && other.hi5.to === id && now - other.hi5.at <= HI5_MS) {
          other.hi5 = null; p.hi5 = null;
          this.broadcast({ t: "hi5", a: other.id, b: id });
        } else {
          p.hi5 = { to: other.id, at: now };
          this.send(other, { t: "hi5-ask", from: id });
        }
        break;
      }

      case "place":
      case "hold":
      case "release":
      case "move":
      case "del":
      case "reset":
        if (!this.building) { this.error(p.conn, "no-building", "Building happens in the Builder, not on the main map."); return; }
        this.buildOp(p, msg, now);
        break;

      case "admin":
      case "name-code":
        if (!this.world || !this.onWorld) return;
        if (msg.id) { const other = this.players.get(msg.id); if (!other) return; msg.name = other.name; }
        this.onWorld(p, msg);
        break;

      default:
        this.otherOp(p, msg, now);
        break;
    }
  }

  buildOp(p, msg, now) {
    const id = p.id;
    switch (msg.t) {
      case "place": {
        if (this.pieces.size >= MAX_PIECES) { this.error(p.conn, "pieces-full", `This room's street is full (${MAX_PIECES} pieces).`); return; }
        const pos = vec3(msg.p, 500);
        if (typeof msg.item !== "string" || !msg.item || msg.item.length > 40 || !pos || !finite(msg.r, -10, 10)) return;
        const piece = { id: this.meta.nextPiece++, item: msg.item, p: pos, r: Math.round(msg.r * 1000) / 1000, owner: p.name };
        this.pieces.set(piece.id, piece);
        this.store.putPiece(piece);
        this.saveMeta();
        this.broadcast({ t: "piece", piece, by: id, c: typeof msg.c === "number" ? msg.c : undefined });
        break;
      }

      case "hold": {
        const piece = this.pieces.get(msg.id);
        if (!piece || !this.canEdit(p, piece)) { this.error(p.conn, "not-yours", "Only the player who placed that, or the host, can change it."); return; }
        const h = this.holds.get(piece.id);
        if (h && h.by !== id && h.until > now) { this.error(p.conn, "held", "Someone else is moving that right now."); return; }
        this.holds.set(piece.id, { by: id, until: now + HOLD_MS });
        this.broadcast({ t: "held", id: piece.id, by: id });
        break;
      }

      case "release": {
        const h = this.holds.get(msg.id);
        if (h && h.by === id) { this.holds.delete(msg.id); this.broadcast({ t: "held", id: msg.id, by: "" }); }
        break;
      }

      case "move": {
        const piece = this.pieces.get(msg.id);
        const pos = vec3(msg.p, 500);
        if (!piece || !pos || !finite(msg.r, -10, 10)) return;
        if (!this.canEdit(p, piece)) { this.error(p.conn, "not-yours", "Only the player who placed that, or the host, can change it."); return; }
        const h = this.holds.get(piece.id);
        if (h && h.by !== id && h.until > now) { this.error(p.conn, "held", "Someone else is moving that right now."); return; }
        this.holds.set(piece.id, { by: id, until: now + HOLD_MS });
        piece.p = pos;
        piece.r = Math.round(msg.r * 1000) / 1000;
        this.store.putPiece(piece);
        this.broadcast({ t: "piece", piece, by: id });
        break;
      }

      case "del": {
        const piece = this.pieces.get(msg.id);
        if (!piece) return;
        if (!this.canEdit(p, piece)) { this.error(p.conn, "not-yours", "Only the player who placed that, or the host, can change it."); return; }
        const h = this.holds.get(piece.id);
        if (h && h.by !== id && h.until > now) { this.error(p.conn, "held", "Someone else is moving that right now."); return; }
        this.pieces.delete(piece.id);
        this.holds.delete(piece.id);
        this.store.delPiece(piece.id);
        this.log(`${p.name} deleted ${piece.item}`);
        this.broadcast({ t: "gone", id: piece.id, by: id });
        break;
      }

      case "reset":
        if (!p.host) return;
        this.pieces.clear();
        this.holds.clear();
        this.store.clearPieces();
        this.log(`${p.name} reset the street`);
        this.broadcast({ t: "reset", by: id });
        break;

      default:
        break;
    }
  }

  otherOp(p, msg, now) {
    const id = p.id;
    switch (msg.t) {
      case "theatre":
        this.theatreOp(p, msg);
        break;

      case "theatre-ask": {
        // Anyone can ask the controller to play something from the room's list.
        const c = this.controller();
        if (!c || !Number.isInteger(msg.i) || msg.i < 0 || msg.i >= this.meta.list.length) return;
        this.send(c, { t: "theatre-ask", from: id, i: msg.i });
        break;
      }

      case "voice-on": {
        // The player turned their voice on or off (both talking and hearing).
        p.voiceOn = !!msg.on;
        if (p.conn.setAttachment) p.conn.setAttachment(this.attachment(p));
        this.broadcast({ t: "voice-on", id, on: p.voiceOn });
        break;
      }

      case "voice": {
        if (!p.voiceOn || p.voiceMuted) return;
        if (typeof msg.d !== "string" || msg.d.length === 0 || msg.d.length > MAX_VOICE_CHARS || !/^[A-Za-z0-9+/=]+$/.test(msg.d)) return;
        p.voiceTimes = (p.voiceTimes || []).filter((t) => now - t < 1000);
        if (p.voiceTimes.length >= MAX_VOICE_PER_SEC) return;
        p.voiceTimes.push(now);
        const out = JSON.stringify({ t: "voice", id, s: Number.isInteger(msg.s) ? msg.s : 0, d: msg.d });
        for (const other of this.players.values()) {
          if (other.id === id || !other.voiceOn) continue;
          if (p.pose && other.pose && Math.hypot(p.pose.p[0] - other.pose.p[0], p.pose.p[2] - other.pose.p[2]) > VOICE_RANGE) continue;
          try { other.conn.send(out); } catch { /* gone */ }
        }
        break;
      }

      case "voice-mute": {
        // The host (in the main world: Xi or a moderator) turns a player's voice off in this room or group (or back on).
        if (!p.host && !p.admin) return;
        const other = this.players.get(msg.id);
        if (!other || other.id === id) return;
        other.voiceMuted = !!msg.on;
        if (other.conn.setAttachment) other.conn.setAttachment(this.attachment(other));
        this.log(`${p.name} ${other.voiceMuted ? "muted" : "unmuted"} ${other.name}`);
        this.broadcast({ t: "voice-muted", id: other.id, on: other.voiceMuted });
        break;
      }

      case "lock":
        if (!p.host) return;
        this.meta.locked = !!msg.on;
        this.saveMeta();
        this.broadcast({ t: "locked", on: this.meta.locked });
        break;

      case "kick": {
        if (!p.host) return;
        const other = this.players.get(msg.id);
        if (!other || other.host) return;
        if (!this.meta.banned.includes(other.name.toLowerCase())) {
          this.meta.banned.push(other.name.toLowerCase());
          if (this.meta.banned.length > MAX_BANNED) this.meta.banned.shift();
          this.saveMeta();
        }
        this.log(`${p.name} removed ${other.name}`);
        this.error(other.conn, "removed", "The host removed you from this room.");
        try { other.conn.close(4003, "removed"); } catch { /* gone */ }
        this.leave(other.id);
        break;
      }

      case "unban":
        if (!p.host) return;
        this.meta.banned = [];
        this.saveMeta();
        break;

      case "report": {
        const other = this.players.get(msg.id);
        const reason = REPORT_REASONS.includes(msg.why) ? msg.why : "other";
        if (!other) return;
        this.store.addReport({
          room: this.code, at: new Date(now).toISOString(), from: p.name, about: other.name,
          avatar: other.avatar, why: reason, recent: [...this.recent],
        });
        this.send(p, { t: "reported", id: other.id });
        break;
      }

      default:
        break;
    }
  }

  canEdit(p, piece) { return p.host || piece.owner === p.name; }

  // Word from the main world for every group: a picture approved, a name blocked, a moderator named.
  push(msg) {
    if (msg.t === "pic-ok") {
      for (const p of this.players.values())
        if (p.name.toLowerCase() === String(msg.name).toLowerCase() && !p.picOk) {
          p.picOk = true;
          if (p.conn.setAttachment) p.conn.setAttachment(this.attachment(p));
          const pic = this.store.getPic(p.id);
          if (pic) this.broadcast({ t: "pic", id: p.id, pic }, p.id);
          this.send(p, { t: "pic-ok" });
        }
    } else if (msg.t === "kick-name") {
      for (const p of [...this.players.values()])
        if (p.name.toLowerCase() === msg.name) {
          this.error(p.conn, "blocked", "You can't join the main world under that name.");
          try { p.conn.close(4003, "blocked"); } catch { /* gone */ }
          this.leave(p.id);
        }
    } else if (msg.t === "mod") {
      for (const p of this.players.values())
        if (p.name.toLowerCase() === msg.name && !p.admin) {
          p.host = !!msg.on;
          if (p.conn.setAttachment) p.conn.setAttachment(this.attachment(p));
          this.broadcast({ t: "role", id: p.id, host: p.host });
        }
    }
  }

  // theatre: { op:"load", mode, src, title } | { op:"play" } | { op:"pause" } | { op:"seek", pos } |
  //          { op:"list-add", mode, src, title } | { op:"list-remove", i } | { op:"give", id } (host)
  theatreOp(p, msg) {
    const th = this.meta.theatre;
    const now = this.now();
    let isController = this.controller()?.id === p.id;
    if (this.world && !isController) {
      // On the main world whoever starts a show runs it; if they've left, anyone can pick it up.
      const runner = this.meta.controller && [...this.players.values()].find((o) => o.name === this.meta.controller);
      if (!runner || p.host) { isController = true; if (msg.op === "load" || !runner) this.meta.controller = p.name; }
    }
    const position = () => (th.playing ? th.pos + (now - th.at) / 1000 : th.pos);
    switch (msg.op) {
      case "load":
        if (!isController || !validSource(msg.mode, msg.src)) return;
        th.mode = msg.mode; th.src = msg.src;
        th.title = typeof msg.title === "string" ? msg.title.slice(0, 80) : "";
        th.pos = 0; th.playing = true; th.at = now + 1500;   // start together in 1.5 s, so everyone can load it
        break;
      case "play":
        if (!isController || th.playing || !th.src) return;
        th.at = now + 300; th.playing = true;
        break;
      case "pause":
        if (!isController || !th.playing) return;
        th.pos = Math.max(0, position()); th.playing = false; th.at = now;
        break;
      case "seek":
        if (!isController || !finite(msg.pos, 0, 86400) || !th.src) return;
        th.pos = msg.pos; th.at = now + (th.playing ? 300 : 0);
        break;
      case "stop":
        if (!isController) return;
        th.mode = ""; th.src = ""; th.title = ""; th.playing = false; th.pos = 0; th.at = now;
        break;
      case "list-add":
        if (!p.host || this.meta.list.length >= MAX_THEATRE_LIST || !validSource(msg.mode, msg.src)) return;
        this.meta.list.push({ mode: msg.mode, src: msg.src, title: typeof msg.title === "string" ? msg.title.slice(0, 80) : "" });
        break;
      case "list-remove":
        if (!p.host || !Number.isInteger(msg.i) || msg.i < 0 || msg.i >= this.meta.list.length) return;
        this.meta.list.splice(msg.i, 1);
        break;
      case "give": {
        if (!p.host) return;
        const other = this.players.get(msg.id);
        this.meta.controller = other ? other.name : "";
        break;
      }
      default:
        return;
    }
    th.rev = (th.rev || 0) + 1;
    this.saveMeta();
    this.broadcast({ t: "theatre", state: this.theatreState(), now });
  }

  // The room can be cleared once nobody has used it for this long.
  static IDLE_MS = 30 * 24 * 3600 * 1000;
}

// Where the theatre should be, in seconds, at server time `serverNow` (the clients use the same sum).
export function theatrePosition(state, serverNow) {
  if (!state.playing) return state.pos;
  return Math.max(0, state.pos + (serverNow - state.at) / 1000);
}

// Memory store, for the local test server and the tests.
export class MemoryStore {
  constructor() { this.meta = null; this.pieces = new Map(); this.pics = new Map(); this.reports = []; }
  getMeta() { return this.meta ? JSON.parse(JSON.stringify(this.meta)) : null; }
  setMeta(m) { this.meta = JSON.parse(JSON.stringify(m)); }
  allPieces() { return [...this.pieces.values()].map((p) => ({ ...p })); }
  putPiece(p) { this.pieces.set(p.id, JSON.parse(JSON.stringify(p))); }
  delPiece(id) { this.pieces.delete(id); }
  clearPieces() { this.pieces.clear(); }
  setPic(pid, d) { this.pics.set(pid, d); }
  getPic(pid) { return this.pics.get(pid); }
  delPic(pid) { this.pics.delete(pid); }
  addReport(r) { this.reports.push(r); }
}
