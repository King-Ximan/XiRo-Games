// Tests for the room rules (node --test test/).
import { test } from "node:test";
import assert from "node:assert/strict";
import { Room, MemoryStore, PROTOCOL, MAX_PLAYERS, MAX_PIECES, HOLD_MS, theatrePosition, makeCode, isCode, cleanName, validSource } from "../src/room.js";

function fakeConn() {
  const c = { sent: [], closed: null, att: null };
  c.send = (t) => c.sent.push(JSON.parse(t));
  c.close = (code, reason) => { c.closed = { code, reason }; };
  c.setAttachment = (a) => { c.att = a; };
  c.last = (type) => [...c.sent].reverse().find((m) => m.t === type);
  c.all = (type) => c.sent.filter((m) => m.t === type);
  return c;
}

function setup(opts = {}) {
  let t = 1_000_000;
  const clock = { now: () => t, add: (ms) => { t += ms; } };
  const store = new MemoryStore();
  const room = new Room({ store, now: clock.now, code: "XI7Q2K", ...opts });
  room.create("hostkey123");
  const join = (name, avatar = "xiro", extra = {}) => {
    const conn = fakeConn();
    const p = room.hello(conn, { t: "hello", v: PROTOCOL, name, avatar, ...extra });
    return { conn, p, id: p?.id };
  };
  return { room, store, clock, join };
}

test("codes", () => {
  const c = makeCode();
  assert.ok(isCode(c));
  assert.ok(!isCode("ABC"));
  assert.ok(!isCode("ABCDE0"));   // 0 is left out
});

test("names are cleaned and XiRo is the stand-in", () => {
  assert.equal(cleanName("  Destiny  "), "Destiny");
  assert.equal(cleanName("a\u0000b\u202ec"), "abc");
  assert.equal(cleanName("x".repeat(40)).length, 24);
  const { join } = setup();
  const a = join("");
  assert.equal(a.p.name, "XiRo");
  const b = join("");
  assert.equal(b.p.name, "XiRo 2");
});

test("no room, wrong version, full, duplicate name", () => {
  const store = new MemoryStore();
  const empty = new Room({ store, code: "AAAAAA" });
  const c = fakeConn();
  assert.equal(empty.hello(c, { t: "hello", v: PROTOCOL, name: "X" }), null);
  assert.equal(c.closed.code, 4004);

  const { room, join } = setup();
  const old = fakeConn();
  assert.equal(room.hello(old, { t: "hello", v: 999, name: "Old" }), null);
  assert.equal(old.last("error").code, "version");

  const d = join("Destiny", "jaguar");
  assert.ok(d.p);
  const d2 = join("destiny");
  assert.equal(d2.p, null);
  assert.equal(d2.conn.last("error").code, "name-taken");

  for (let i = 1; i < MAX_PLAYERS; i++) assert.ok(join(`P${i}`).p);
  const late = join("Late");
  assert.equal(late.p, null);
  assert.equal(late.conn.last("error").code, "full");
});

test("welcome lists the others and the street; join and leave reach everyone", () => {
  const { room, join } = setup({ building: true });
  const a = join("Destiny", "jaguar");
  a.conn.sent.length = 0;
  room.message(a.id, { t: "place", item: "Bench", p: [1, 0, 2], r: 0.5 });
  const b = join("Xi", "xiro", { hostKey: "hostkey123" });
  const w = b.conn.last("welcome");
  assert.equal(w.host, true);
  assert.equal(w.players.length, 1);
  assert.equal(w.players[0].name, "Destiny");
  assert.equal(w.players[0].avatar, "jaguar");
  assert.equal(w.pieces.length, 1);
  assert.equal(a.conn.last("join").player.name, "Xi");
  room.leave(b.id);
  assert.equal(a.conn.last("leave").id, b.id);
});

test("picture avatars are passed on while the player is here, then dropped", () => {
  const { room, store, join } = setup();
  const pic = Buffer.from("fake png bytes").toString("base64");
  const a = join("Nia", "custom:nia.png", { pic });
  assert.equal(a.p.avatar, "custom");
  const b = join("Kai");
  assert.equal(b.conn.last("welcome").players[0].pic, pic);
  room.leave(a.id);
  assert.equal(store.getPic(a.id), undefined);
});

test("poses go to the others, not back, and are rate limited", () => {
  const { room, clock, join } = setup();
  const a = join("A"), b = join("B");
  b.conn.sent.length = 0; a.conn.sent.length = 0;
  room.message(a.id, { t: "pose", p: [1, 0, 2], y: 0.3, a: "walk" });
  assert.deepEqual(b.conn.last("pose"), { t: "pose", id: a.id, p: [1, 0, 2], y: 0.3, a: "walk" });
  assert.equal(a.conn.all("pose").length, 0);
  room.message(a.id, { t: "pose", p: [NaN, 0, 0], y: 0 });
  assert.equal(b.conn.all("pose").length, 1);
  for (let i = 0; i < 40; i++) room.message(a.id, { t: "pose", p: [i, 0, 0], y: 0, a: "run" });
  assert.ok(b.conn.all("pose").length <= 20);
  clock.add(1100);
  room.message(a.id, { t: "pose", p: [9, 0, 9], y: 0 });
  assert.deepEqual(b.conn.last("pose").p, [9, 0, 9]);
});

test("phrases come only from the fixed list; emotes too", () => {
  const { room, join } = setup();
  const a = join("A"), b = join("B");
  room.message(a.id, { t: "say", k: 2 });
  assert.equal(b.conn.last("say").k, 2);
  b.conn.sent.length = 0;
  room.message(a.id, { t: "say", k: 99 });
  room.message(a.id, { t: "say", text: "anything" });
  room.message(a.id, { t: "emote", e: "rude" });
  assert.equal(b.conn.sent.length, 0);
  room.message(a.id, { t: "emote", e: "wave" });
  assert.equal(b.conn.last("emote").e, "wave");
});

test("high five needs both players, close together, in time", () => {
  const { room, clock, join } = setup();
  const a = join("A"), b = join("B");
  room.message(a.id, { t: "pose", p: [0, 0, 0], y: 0 });
  room.message(b.id, { t: "pose", p: [1, 0, 0], y: 0 });
  room.message(a.id, { t: "hi5", to: b.id });
  assert.equal(b.conn.last("hi5-ask").from, a.id);
  room.message(b.id, { t: "hi5", to: a.id });
  assert.deepEqual(a.conn.last("hi5"), { t: "hi5", a: a.id, b: b.id });
  // Too late.
  a.conn.sent.length = 0;
  room.message(a.id, { t: "hi5", to: b.id });
  clock.add(5000);
  room.message(b.id, { t: "hi5", to: a.id });
  assert.equal(a.conn.all("hi5").length, 0);
  // Too far.
  room.message(b.id, { t: "pose", p: [10, 0, 0], y: 0 });
  b.conn.sent.length = 0;
  room.message(a.id, { t: "hi5", to: b.id });
  assert.equal(b.conn.all("hi5-ask").length, 0);
});

test("building is off unless the room turns it on (none on the main map in 1.42)", () => {
  const { room, join } = setup();
  const a = join("A");
  room.message(a.id, { t: "place", item: "House", p: [3, 0, 4], r: 0 });
  assert.equal(room.pieces.size, 0);
  assert.equal(a.conn.last("error").code, "no-building");
});

test("building: owner or host edits, holds stop clashes, the street is saved", () => {
  const { room, store, clock, join } = setup({ building: true });
  const host = join("Xi", "xiro", { hostKey: "hostkey123" });
  const a = join("A"), b = join("B");
  room.message(a.id, { t: "place", item: "House", p: [3, 0, 4], r: 0, c: 7 });
  const placed = b.conn.last("piece");
  assert.equal(placed.piece.owner, "A");
  assert.equal(a.conn.last("piece").c, 7);
  const id = placed.piece.id;
  assert.equal(store.allPieces().length, 1);

  // B can't change A's piece.
  room.message(b.id, { t: "move", id, p: [9, 0, 9], r: 0 });
  assert.equal(b.conn.last("error").code, "not-yours");
  room.message(b.id, { t: "del", id });
  assert.equal(room.pieces.has(id), true);

  // A holds it; the host can't move it until the hold runs out.
  room.message(a.id, { t: "hold", id });
  room.message(host.id, { t: "move", id, p: [5, 0, 5], r: 1 });
  assert.equal(host.conn.last("error").code, "held");
  room.message(a.id, { t: "move", id, p: [4, 0, 4], r: 1 });
  assert.deepEqual(store.allPieces()[0].p, [4, 0, 4]);
  clock.add(HOLD_MS + 1);
  room.message(host.id, { t: "move", id, p: [5, 0, 5], r: 1 });
  assert.deepEqual(store.allPieces()[0].p, [5, 0, 5]);

  // A reopened room has its street.
  const again = new Room({ store, code: "XI7Q2K", building: true });
  assert.equal(again.pieces.size, 1);

  // Only the host resets.
  room.message(a.id, { t: "reset" });
  assert.equal(room.pieces.size, 1);
  room.message(host.id, { t: "reset" });
  assert.equal(room.pieces.size, 0);
  assert.equal(store.allPieces().length, 0);
  assert.ok(b.conn.last("reset"));
});

test("the street has a size limit", () => {
  const { room, join } = setup({ building: true });
  const a = join("A");
  for (let i = 0; i < MAX_PIECES + 5; i++) room.message(a.id, { t: "place", item: "Tree", p: [i % 100, 0, 1], r: 0 });
  assert.equal(room.pieces.size, MAX_PIECES);
  assert.equal(a.conn.last("error").code, "pieces-full");
});

test("theatre: controller, shared clock, late joiners", () => {
  const { room, clock, join } = setup();
  const host = join("Xi", "xiro", { hostKey: "hostkey123" });
  const a = join("A");
  // Only the controller (the host here) can load.
  room.message(a.id, { t: "theatre", op: "load", mode: "url", src: "https://example.com/v.mp4" });
  assert.equal(room.meta.theatre.src, "");
  room.message(host.id, { t: "theatre", op: "load", mode: "url", src: "https://example.com/v.mp4", title: "Demo" });
  const st = a.conn.last("theatre").state;
  assert.equal(st.src, "https://example.com/v.mp4");
  assert.equal(st.playing, true);
  assert.equal(theatrePosition(st, clock.now()), 0);            // starts together 1.5 s later
  clock.add(1500 + 10000);
  assert.equal(theatrePosition(st, clock.now()), 10);
  // Pause keeps the position; play resumes from it.
  room.message(host.id, { t: "theatre", op: "pause" });
  const paused = room.theatreState();
  assert.equal(paused.playing, false);
  assert.equal(paused.pos, 10);
  clock.add(60000);
  assert.equal(theatrePosition(paused, clock.now()), 10);
  room.message(host.id, { t: "theatre", op: "seek", pos: 42 });
  room.message(host.id, { t: "theatre", op: "play" });
  clock.add(300 + 2000);
  // A late joiner gets the same state and works out the same moment.
  const late = join("Late");
  const w = late.conn.last("welcome");
  assert.equal(theatrePosition(w.theatre, clock.now()), 44);
  // Non-https links and paths are refused.
  room.message(host.id, { t: "theatre", op: "load", mode: "url", src: "http://example.com/v.mp4" });
  room.message(host.id, { t: "theatre", op: "load", mode: "file", src: "..\\secret.mp4" });
  assert.equal(room.meta.theatre.src, "https://example.com/v.mp4");
  // The host hands the controls to A.
  room.message(host.id, { t: "theatre", op: "give", id: a.id });
  assert.equal(room.theatreState().controller, a.id);
  room.message(a.id, { t: "theatre", op: "pause" });
  assert.equal(room.meta.theatre.playing, false);
});

test("theatre without a host: whoever has been here longest runs it", () => {
  const { room, clock, join } = setup();
  const a = join("A");
  clock.add(10);
  const b = join("B");
  assert.equal(room.theatreState().controller, a.id);
  room.leave(a.id);
  assert.equal(room.theatreState().controller, b.id);
});

test("theatre list and asks", () => {
  const { room, join } = setup();
  const host = join("Xi", "xiro", { hostKey: "hostkey123" });
  const a = join("A");
  room.message(a.id, { t: "theatre", op: "list-add", mode: "url", src: "https://example.com/a.mp4" });
  assert.equal(room.meta.list.length, 0);
  room.message(host.id, { t: "theatre", op: "list-add", mode: "url", src: "https://example.com/a.mp4", title: "A" });
  room.message(host.id, { t: "theatre", op: "list-add", mode: "file", src: "trailer.mp4", title: "Trailer" });
  assert.equal(room.meta.list.length, 2);
  room.message(a.id, { t: "theatre-ask", i: 1 });
  assert.deepEqual(host.conn.last("theatre-ask"), { t: "theatre-ask", from: a.id, i: 1 });
  assert.ok(validSource("file", "my movie.mp4"));
  assert.ok(!validSource("url", "https://user:pw@example.com/x"));
});

test("host lock, remove and report", () => {
  const { room, store, join } = setup();
  const host = join("Xi", "xiro", { hostKey: "hostkey123" });
  const a = join("A");
  const b = join("B");
  room.message(b.id, { t: "say", k: 0 });
  room.message(a.id, { t: "report", id: b.id, why: "bothering" });
  assert.equal(store.reports.length, 1);
  assert.equal(store.reports[0].about, "B");
  assert.ok(store.reports[0].recent.some((l) => l.includes('B said "Hi!"')));
  // Only the host removes, and the removed name can't come back.
  room.message(a.id, { t: "kick", id: b.id });
  assert.ok(room.players.has(b.id));
  room.message(host.id, { t: "kick", id: b.id });
  assert.ok(!room.players.has(b.id));
  assert.equal(b.conn.closed.code, 4003);
  assert.equal(join("B").p, null);
  // Locked: nobody new, but the host can always come back.
  room.message(host.id, { t: "lock", on: true });
  assert.equal(join("C").p, null);
  room.leave(host.id);
  assert.ok(join("Xi", "xiro", { hostKey: "hostkey123" }).p);
});

test("players come back after the room sleeps", () => {
  const { room, store, join } = setup();
  const a = join("A");
  const att = a.conn.att;
  assert.equal(att.name, "A");
  const woken = new Room({ store, code: "XI7Q2K" });
  const conn = fakeConn();
  woken.restore(conn, att);
  assert.equal(woken.players.get(a.id).name, "A");
  const b = fakeConn();
  const pb = woken.hello(b, { t: "hello", v: PROTOCOL, name: "B" });
  assert.notEqual(pb.id, a.id);
  assert.equal(b.last("welcome").players[0].name, "A");
});

test("voice: only players with voice on, only nearby, host can mute, never kept", () => {
  const { room, store, join } = setup();
  const a = join("Xi", "xiro", { hostKey: "hostkey123" });
  const b = join("Destiny", "jaguar");
  const c = join("Tester");
  const got = (x) => x.conn.all("voice");
  const pose = (x, px) => room.message(x.id, { t: "pose", p: [px, 0, 0], y: 0, a: "idle" });
  pose(a, 0); pose(b, 5); pose(c, 40);
  room.message(a.id, { t: "voice", s: 1, d: "AAAA" });
  assert.equal(got(b).length, 0, "voice off: nothing goes out");
  for (const x of [a, b, c]) room.message(x.id, { t: "voice-on", on: true });
  room.message(a.id, { t: "voice", s: 2, d: "AAAA" });
  assert.equal(got(b).length, 1, "a nearby player with voice on hears it");
  assert.equal(got(c).length, 0, "40 m away: too far");
  assert.equal(got(a).length, 0, "not sent back to the speaker");
  room.message(a.id, { t: "voice", s: 3, d: "not base64!" });
  assert.equal(got(b).length, 1, "bad chunk dropped");
  room.message(b.id, { t: "voice-mute", id: a.id, on: true });   // not the host: ignored
  room.message(a.id, { t: "voice", s: 4, d: "BBBB" });
  assert.equal(got(b).length, 2);
  room.message(a.id, { t: "voice-mute", id: b.id, on: true });   // the host mutes Destiny
  room.message(b.id, { t: "voice", s: 1, d: "CCCC" });
  assert.equal(got(a).length, 0, "a muted player isn't passed on");
  assert.ok(!JSON.stringify(store).includes("BBBB"), "voice is never stored");
});
