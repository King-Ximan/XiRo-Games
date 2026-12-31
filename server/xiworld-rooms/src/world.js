// © 2026 King Ximan. All rights reserved.
// XiWorld 1.42 - the shared main world: everyone in Xi World together, in groups of up to 24 ("shards") that see
// each other live. Nobody builds on the main map (Xi, Dec 29). This file keeps what is the same for every group:
// whose Muse name is whose, the rude-word check, Xi's owner tools (moderators, blocks, picture approval) and which
// group a player goes to. Each group is a Room (room.js) in "world" mode.

export const SHARD_SIZE = 24;
export const NAME_CODE_MS = 24 * 3600 * 1000;
export const MAX_PENDING_PICS = 200;

// Muse names on the main world must not contain these (lower case, letters only). Short on purpose: it stops the
// obvious, and reports and Xi's block catch the rest.
const RUDE = [
  "fuck", "shit", "bitch", "cunt", "dick", "pussy", "cock", "whore", "slut", "nigg", "fag", "rape", "porn",
  "nazi", "hitler", "retard", "kys", "killyourself", "sex", "penis", "vagina", "asshole", "bastard",
];

export function rudeName(name) {
  const letters = String(name || "").toLowerCase()
    .replace(/[0@]/g, "o").replace(/[1!|]/g, "i").replace(/3/g, "e").replace(/[4]/g, "a").replace(/[5$]/g, "s").replace(/7/g, "t")
    .replace(/[^a-z]/g, "");
  return RUDE.some((w) => letters.includes(w));
}

export async function sha256(text) {
  const bytes = new TextEncoder().encode(String(text));
  const hash = await crypto.subtle.digest("SHA-256", bytes);
  return [...new Uint8Array(hash)].map((b) => b.toString(16).padStart(2, "0")).join("");
}

function makeNameCode(random = Math.random) {
  const letters = "ABCDEFGHJKMNPQRSTUVWXYZ23456789";
  let s = "";
  for (let i = 0; i < 8; i++) s += letters[Math.floor(random() * letters.length)];
  return s;
}

// store: getMeta()/setMeta(obj), getName(lower)/setName(lower, rec), pending(): [], setPending(lower, rec), delPending(lower)
export class World {
  constructor({ store, now = () => Date.now(), adminKeyHash = "", random = Math.random }) {
    this.store = store;
    this.now = now;
    this.adminKeyHash = adminKeyHash;
    this.random = random;
    this.meta = store.getMeta() || { mods: [], blockedNames: [], blockedKeys: [], approved: [], codes: {} };
    this.shards = new Map();   // shard id -> { count, names: [], seen }
  }

  save() { this.store.setMeta(this.meta); }

  // A player arriving in a group. keyHash: SHA-256 of the device's private key. Returns who they are on the main world.
  // { ok, name, admin, mod, picOk } or { ok:false, code, text }
  claim({ name, keyHash, adminKeyHash = "", transfer = "", picHash = "", pic = "" }) {
    const admin = !!this.adminKeyHash && adminKeyHash === this.adminKeyHash;
    if (!admin && keyHash && this.meta.blockedKeys.includes(keyHash))
      return { ok: false, code: "blocked", text: "This device can't join the main world." };
    const clean = String(name || "").trim();
    if (!clean) return { ok: true, name: "", admin, mod: false, picOk: false };   // a guest: shows as XiRo
    const lower = clean.toLowerCase();
    if (!admin && this.meta.blockedNames.includes(lower)) return { ok: false, code: "blocked", text: "That Muse name can't join the main world." };
    if (!admin && rudeName(clean)) return { ok: false, code: "rude-name", text: "Please pick another Muse name (F2) for the main world." };
    if (!keyHash) return { ok: false, code: "no-key", text: "Update XiWorld to join the main world." };
    const rec = this.store.getName(lower);
    if (rec && rec.keyHash !== keyHash) {
      // Moved to a new device with a one-time code from the old one.
      const code = this.meta.codes[transfer];
      if (transfer && code && code.name === lower && code.until > this.now()) {
        delete this.meta.codes[transfer];
        this.save();
      } else {
        return { ok: false, code: "name-taken", text: `${clean} is already used on another device. Use a name code from that device, or pick another Muse name (F2).` };
      }
    }
    this.store.setName(lower, { name: clean, keyHash, since: rec?.since || this.now() });
    const mod = this.meta.mods.includes(lower);
    let picOk = false;
    if (picHash) {
      picOk = admin || this.meta.approved.includes(picHash);
      if (!picOk && pic) {
        const pending = this.store.pending();
        if (pending.length < MAX_PENDING_PICS || pending.some((p) => p.lower === lower))
          this.store.setPending(lower, { lower, name: clean, pic, picHash, at: this.now() });
      }
    }
    return { ok: true, name: clean, admin, mod, picOk };
  }

  // The owner of a name asks for a one-time code to move it to another device.
  nameCode(name, keyHash) {
    const lower = String(name || "").trim().toLowerCase();
    const rec = this.store.getName(lower);
    if (!rec || rec.keyHash !== keyHash) return null;
    for (const [c, v] of Object.entries(this.meta.codes)) if (v.until <= this.now() || v.name === lower) delete this.meta.codes[c];
    const code = makeNameCode(this.random);
    this.meta.codes[code] = { name: lower, until: this.now() + NAME_CODE_MS };
    this.save();
    return code;
  }

  // Which group a player goes to: the friend's, if they asked and it has room; else the fullest one with room.
  pick(near = "") {
    const now = this.now();
    for (const [id, s] of this.shards) if (now - s.seen > 120000 && s.count === 0) this.shards.delete(id);
    const want = String(near || "").trim().toLowerCase();
    if (want) for (const [id, s] of this.shards) if (s.count < SHARD_SIZE && s.names.some((n) => n.toLowerCase() === want)) return id;
    let best = null;
    for (const [id, s] of this.shards) if (s.count < SHARD_SIZE && (!best || s.count > this.shards.get(best).count)) best = id;
    if (best) return best;
    let n = 1;
    while (this.shards.has(`g${n}`)) n++;
    const id = `g${n}`;
    this.shards.set(id, { count: 0, names: [], seen: now });
    return id;
  }

  report(shardId, names) {
    this.shards.set(shardId, { count: names.length, names, seen: this.now() });
  }

  // Xi's tools (and a few for moderators). Returns { ok, reply?, push?: [msg for every group] }.
  admin(by, msg) {
    const isAdmin = !!by.admin, isMod = isAdmin || !!by.mod;
    switch (msg.op) {
      case "pics":
        if (!isAdmin) return { ok: false };
        return { ok: true, reply: { t: "admin-pics", pics: this.store.pending().slice(0, 30).map((p) => ({ name: p.name, pic: p.pic })) } };
      case "approve": {
        if (!isAdmin) return { ok: false };
        const lower = String(msg.name || "").toLowerCase();
        const p = this.store.pending().find((x) => x.lower === lower);
        if (!p) return { ok: false };
        this.store.delPending(lower);
        if (msg.ok) {
          if (!this.meta.approved.includes(p.picHash)) this.meta.approved.push(p.picHash);
          if (this.meta.approved.length > 5000) this.meta.approved.shift();
          this.save();
          return { ok: true, push: [{ t: "pic-ok", name: p.name }] };
        }
        return { ok: true };
      }
      case "block": {
        if (!isMod) return { ok: false };
        const lower = String(msg.name || "").toLowerCase();
        if (!lower || this.meta.mods.includes(lower) && !isAdmin) return { ok: false };
        if (!this.meta.blockedNames.includes(lower)) this.meta.blockedNames.push(lower);
        const rec = this.store.getName(lower);
        if (msg.device && rec && !this.meta.blockedKeys.includes(rec.keyHash)) this.meta.blockedKeys.push(rec.keyHash);
        this.save();
        return { ok: true, push: [{ t: "kick-name", name: lower }] };
      }
      case "unblock": {
        if (!isAdmin) return { ok: false };
        const lower = String(msg.name || "").toLowerCase();
        this.meta.blockedNames = this.meta.blockedNames.filter((n) => n !== lower);
        const rec = this.store.getName(lower);
        if (rec) this.meta.blockedKeys = this.meta.blockedKeys.filter((k) => k !== rec.keyHash);
        this.save();
        return { ok: true };
      }
      case "mod": {
        if (!isAdmin) return { ok: false };
        const lower = String(msg.name || "").toLowerCase();
        if (!lower) return { ok: false };
        this.meta.mods = this.meta.mods.filter((n) => n !== lower);
        if (msg.on) this.meta.mods.push(lower);
        this.save();
        return { ok: true, push: [{ t: "mod", name: lower, on: !!msg.on }] };
      }
      default:
        return { ok: false };
    }
  }
}

export class MemoryWorldStore {
  constructor() { this.meta = null; this.names = new Map(); this.pend = new Map(); }
  getMeta() { return this.meta ? JSON.parse(JSON.stringify(this.meta)) : null; }
  setMeta(m) { this.meta = JSON.parse(JSON.stringify(m)); }
  getName(l) { return this.names.get(l) || null; }
  setName(l, r) { this.names.set(l, { ...r }); }
  pending() { return [...this.pend.values()]; }
  setPending(l, r) { this.pend.set(l, { ...r }); }
  delPending(l) { this.pend.delete(l); }
}
