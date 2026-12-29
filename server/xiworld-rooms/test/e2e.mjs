// End-to-end check against a running room server (local copy or `wrangler dev`):
//   node test/e2e.mjs http://127.0.0.1:8787
// Makes a room, joins two players over WebSockets and checks join, poses, building and the theatre clock.
const base = process.argv[2] || "http://127.0.0.1:8787";
const wsBase = base.replace(/^http/, "ws");
const fail = (m) => { console.error("FAIL", m); process.exit(1); };
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

function client(code, hello) {
  return new Promise((resolve, reject) => {
    const ws = new WebSocket(`${wsBase}/rooms/${code}/ws`);
    const c = { ws, got: [], wait: null };
    c.send = (m) => ws.send(JSON.stringify(m));
    c.next = (t, ms = 3000) => new Promise((res, rej) => {
      const found = c.got.findIndex((m) => m.t === t);
      if (found >= 0) { res(c.got.splice(found, 1)[0]); return; }
      const timer = setTimeout(() => rej(new Error(`no ${t} for ${hello.name}`)), ms);
      c.wait = { t, res: (m) => { clearTimeout(timer); res(m); } };
    });
    ws.onmessage = (e) => {
      const m = JSON.parse(e.data);
      if (c.wait && c.wait.t === m.t) { const w = c.wait; c.wait = null; w.res(m); } else c.got.push(m);
    };
    ws.onopen = () => { c.send({ t: "hello", v: 1, ...hello }); resolve(c); };
    ws.onerror = (e) => reject(new Error(`socket error ${e.message || ""}`));
  });
}

const made = await (await fetch(`${base}/rooms`, { method: "POST" })).json();
if (!made.code || !made.hostKey) fail("no room made");
console.log("room", made.code);
const info = await (await fetch(`${base}/rooms/${made.code}`)).json();
if (info.code !== made.code) fail("room info");

const host = await client(made.code, { name: "Xi", avatar: "xiro", hostKey: made.hostKey });
const hw = await host.next("welcome");
if (!hw.host) fail("host not host");
const guest = await client(made.code, { name: "Destiny", avatar: "jaguar" });
const gw = await guest.next("welcome");
if (gw.players.length !== 1 || gw.players[0].name !== "Xi") fail("guest welcome");
const j = await host.next("join");
if (j.player.name !== "Destiny") fail("join");

// Clock: ping/pong.
const t0 = Date.now();
guest.send({ t: "ping", c: t0 });
const pong = await guest.next("pong");
if (pong.c !== t0 || typeof pong.s !== "number") fail("pong");

// Pose.
host.send({ t: "pose", p: [1.5, 0, 2.5], y: 0.7, a: "walk" });
const pose = await guest.next("pose");
if (pose.p[0] !== 1.5 || pose.a !== "walk") fail("pose");

// No building in rooms either (Xi, Dec 29: building happens in the Builder).
guest.send({ t: "place", item: "Bench", p: [3, 0, 3], r: 0, c: 1 });
if ((await guest.next("error")).code !== "no-building") fail("building should be off");

// Theatre.
host.send({ t: "theatre", op: "load", mode: "url", src: "https://example.com/movie.mp4", title: "Test" });
const th = await guest.next("theatre");
if (th.state.src !== "https://example.com/movie.mp4" || !th.state.playing) fail("theatre");

// Name taken.
const dup = await client(made.code, { name: "destiny" });
const err = await dup.next("error");
if (err.code !== "name-taken") fail("duplicate name");

// Leave.
guest.ws.close();
const left = await host.next("leave", 5000);
if (left.id !== gw.you) fail("leave");
host.ws.close();
await sleep(100);
console.log("PASS");
process.exit(0);
