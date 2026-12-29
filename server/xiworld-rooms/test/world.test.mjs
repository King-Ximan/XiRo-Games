// Tests for the shared main world (node --test test/).
import { test } from "node:test";
import assert from "node:assert/strict";
import { World, MemoryWorldStore, rudeName, sha256, SHARD_SIZE } from "../src/world.js";
import { Room, MemoryStore, PROTOCOL } from "../src/room.js";

function fakeConn() {
  const c = { sent: [], closed: null, att: null };
  c.send = (t) => c.sent.push(JSON.parse(t));
  c.close = (code) => { c.closed = { code }; };
  c.setAttachment = (a) => { c.att = a; };
  c.last = (type) => [...c.sent].reverse().find((m) => m.t === type);
  return c;
}

function setup() {
  let t = 5_000_000;
  const clock = { now: () => t, add: (ms) => { t += ms; } };
  const world = new World({ store: new MemoryWorldStore(), now: clock.now, adminKeyHash: "adminhash" });
  return { world, clock };
}

test("rude names are refused; ordinary ones pass", () => {
  assert.ok(rudeName("Sh1tLord"));
  assert.ok(rudeName("f.u.c.k"));
  assert.ok(!rudeName("Destiny"));
  assert.ok(!rudeName("Xi"));
  const { world } = setup();
  assert.equal(world.claim({ name: "B1tch", keyHash: "k1" }).code, "rude-name");
});

test("a Muse name belongs to the first device; a code moves it", () => {
  const { world, clock } = setup();
  assert.ok(world.claim({ name: "Destiny", keyHash: "phone" }).ok);
  assert.ok(world.claim({ name: "destiny", keyHash: "phone" }).ok);           // same device, any case
  const other = world.claim({ name: "Destiny", keyHash: "stranger" });
  assert.equal(other.ok, false);
  assert.equal(other.code, "name-taken");
  assert.equal(world.nameCode("Destiny", "stranger"), null);                  // only the owner gets a code
  const code = world.nameCode("Destiny", "phone");
  assert.equal(code.length, 8);
  assert.ok(world.claim({ name: "Destiny", keyHash: "laptop", transfer: code }).ok);
  assert.equal(world.claim({ name: "Destiny", keyHash: "phone" }).code, "name-taken");   // moved
  // Codes run out.
  const code2 = world.nameCode("Destiny", "laptop");
  clock.add(25 * 3600 * 1000);
  assert.equal(world.claim({ name: "Destiny", keyHash: "tablet", transfer: code2 }).code, "name-taken");
});

test("guests have no name; the owner key makes Xi the admin", () => {
  const { world } = setup();
  const guest = world.claim({ name: "", keyHash: "g" });
  assert.ok(guest.ok);
  assert.equal(guest.name, "");
  const xi = world.claim({ name: "Xi", keyHash: "xi-pc", adminKeyHash: "adminhash" });
  assert.ok(xi.admin);
  assert.ok(!world.claim({ name: "Kai", keyHash: "k", adminKeyHash: "wrong" }).admin);
});

test("pictures wait for Xi's approval, then show", () => {
  const { world } = setup();
  const nia = world.claim({ name: "Nia", keyHash: "n", picHash: "h1", pic: "UElD" });
  assert.equal(nia.picOk, false);
  assert.equal(world.admin({ name: "Kai" }, { op: "pics" }).ok, false);            // not for everyone
  const list = world.admin({ name: "Xi", admin: true }, { op: "pics" });
  assert.deepEqual(list.reply.pics, [{ name: "Nia", pic: "UElD" }]);
  const ok = world.admin({ name: "Xi", admin: true }, { op: "approve", name: "Nia", ok: true });
  assert.deepEqual(ok.push, [{ t: "pic-ok", name: "Nia" }]);
  assert.equal(world.claim({ name: "Nia", keyHash: "n", picHash: "h1", pic: "UElD" }).picOk, true);
  // A new picture waits again.
  assert.equal(world.claim({ name: "Nia", keyHash: "n", picHash: "h2", pic: "TkVX" }).picOk, false);
  world.admin({ name: "Xi", admin: true }, { op: "approve", name: "Nia", ok: false });
  assert.equal(world.admin({ name: "Xi", admin: true }, { op: "pics" }).reply.pics.length, 0);
});

test("blocks, moderators", () => {
  const { world } = setup();
  world.claim({ name: "Troll", keyHash: "tk" });
  assert.equal(world.admin({ name: "Kai" }, { op: "block", name: "Troll" }).ok, false);
  const r = world.admin({ name: "Xi", admin: true }, { op: "block", name: "Troll", device: true });
  assert.deepEqual(r.push, [{ t: "kick-name", name: "troll" }]);
  assert.equal(world.claim({ name: "Troll", keyHash: "tk" }).code, "blocked");
  assert.equal(world.claim({ name: "NewName", keyHash: "tk" }).code, "blocked");   // the device too
  world.admin({ name: "Xi", admin: true }, { op: "mod", name: "Kai", on: true });
  assert.equal(world.claim({ name: "Kai", keyHash: "kk" }).mod, true);
  // A moderator can block, but not an owner tool like pictures.
  assert.ok(world.admin({ name: "Kai", mod: true }, { op: "block", name: "Other" }).ok);
  assert.equal(world.admin({ name: "Kai", mod: true }, { op: "pics" }).ok, false);
  world.admin({ name: "Xi", admin: true }, { op: "unblock", name: "Troll" });
  assert.ok(world.claim({ name: "Troll", keyHash: "tk" }).ok);
});

test("groups fill to 24, friends can join a friend's group", () => {
  const { world } = setup();
  const g1 = world.pick();
  world.report(g1, Array.from({ length: SHARD_SIZE }, (_, i) => `P${i}`));
  const g2 = world.pick();
  assert.notEqual(g2, g1);
  world.report(g2, ["Destiny"]);
  assert.equal(world.pick("destiny"), g2);
  world.report(g1, ["A", "B"]);
  assert.equal(world.pick("nobody"), g2 === world.pick() ? g2 : world.pick());
});

test("a main-world group: names from the world, pictures only once approved, no building, show runs by whoever starts it", async () => {
  let t = 1_000_000;
  const now = () => t;
  const world = new World({ store: new MemoryWorldStore(), now, adminKeyHash: await sha256("owner") });
  const sent = [];
  const room = new Room({ store: new MemoryStore(), now, code: "g1", world: true,
    onWorld: (p, msg) => sent.push({ p: p.name, msg }) });
  const join = async (name, avatar, key, extra = {}) => {
    const conn = fakeConn();
    const who = world.claim({ name, keyHash: await sha256(key), adminKeyHash: extra.adminKey ? await sha256(extra.adminKey) : "",
      picHash: extra.pic ? await sha256(extra.pic) : "", pic: extra.pic || "" });
    const p = room.hello(conn, { t: "hello", v: PROTOCOL, name, avatar, pic: extra.pic }, who);
    return { conn, p, id: p?.id };
  };
  const xi = await join("Xi", "xiro", "xi-key", { adminKey: "owner" });
  assert.equal(xi.conn.last("welcome").admin, true);
  assert.equal(xi.conn.last("welcome").world, true);
  const nia = await join("Nia", "custom:nia.png", "nia-key", { pic: "UElDVFVSRQ==" });
  assert.equal(xi.conn.last("join").player.pic, undefined);          // held for approval
  const kai = await join("Kai", "xiro", "kai-key");
  // No building on the main map.
  room.message(kai.id, { t: "place", item: "House", p: [1, 0, 1], r: 0 });
  assert.equal(kai.conn.last("error").code, "no-building");
  // Approved: everyone gets the picture.
  const r = world.admin({ name: "Xi", admin: true }, { op: "approve", name: "Nia", ok: true });
  for (const m of r.push) room.push(m);
  assert.equal(kai.conn.last("pic").pic, "UElDVFVSRQ==");
  // The theatre: Kai starts a show and runs it; Nia can't pause it; Xi (owner) can take over.
  room.message(kai.id, { t: "theatre", op: "load", mode: "url", src: "https://example.com/a.mp4" });
  assert.equal(room.meta.theatre.src, "https://example.com/a.mp4");
  room.message(nia.id, { t: "theatre", op: "pause" });
  assert.equal(room.meta.theatre.playing, true);
  room.message(xi.id, { t: "theatre", op: "pause" });
  assert.equal(room.meta.theatre.playing, false);
  // Owner tools go to the main world, with the player's name filled in.
  room.message(xi.id, { t: "admin", op: "block", id: kai.id });
  assert.deepEqual(sent.at(-1), { p: "Xi", msg: { t: "admin", op: "block", id: kai.id, name: "Kai" } });
  // A blocked name is sent out of every group.
  room.push({ t: "kick-name", name: "kai" });
  assert.equal(kai.conn.closed.code, 4003);
  assert.ok(!room.players.has(kai.id));
});
