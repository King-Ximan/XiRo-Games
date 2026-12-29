// End-to-end check of the main world against a running server started with --admin-key ownerkey:
//   node test/world-e2e.mjs http://127.0.0.1:8787
const base = process.argv[2] || "http://127.0.0.1:8787";
const wsBase = base.replace(/^http/, "ws");
const fail = (m) => { console.error("FAIL", m); process.exit(1); };
function client(query, hello) {
  return new Promise((resolve, reject) => {
    const ws = new WebSocket(`${wsBase}/world/ws${query}`);
    const c = { ws, got: [], wait: null };
    c.send = (m) => ws.send(JSON.stringify(m));
    c.next = (t, ms = 3000) => new Promise((res, rej) => {
      const i = c.got.findIndex((m) => m.t === t);
      if (i >= 0) { res(c.got.splice(i, 1)[0]); return; }
      const timer = setTimeout(() => rej(new Error(`no ${t} for ${hello.name}`)), ms);
      c.wait = { t, res: (m) => { clearTimeout(timer); res(m); } };
    });
    ws.onmessage = (e) => { const m = JSON.parse(e.data); if (c.wait && c.wait.t === m.t) { const w = c.wait; c.wait = null; w.res(m); } else c.got.push(m); };
    ws.onopen = () => { c.send({ t: "hello", v: 1, ...hello }); resolve(c); };
    ws.onerror = () => reject(new Error("socket error"));
  });
}
const xi = await client("", { name: "Xi", avatar: "xiro", key: "xi-device-key-0001", adminKey: "ownerkey" });
const xw = await xi.next("welcome");
if (!xw.world || !xw.admin) fail("owner welcome");
const nia = await client("?near=Xi", { name: "Nia", avatar: "custom:n.png", key: "nia-device-key-001", pic: "UElDVFVSRQ==" });
const nw = await nia.next("welcome");
if (nw.room !== xw.room) fail("near didn't put Nia in Xi's group");
const j = await xi.next("join");
if (j.player.pic) fail("picture shown before approval");
// Same name, another device: refused.
const fake = await client("", { name: "nia", avatar: "xiro", key: "someone-elses-key" });
const err = await fake.next("error");
if (err.code !== "name-taken") fail("name protection");
// No building.
nia.send({ t: "place", item: "House", p: [1, 0, 1], r: 0 });
if ((await nia.next("error")).code !== "no-building") fail("building should be off");
// Xi reviews and approves the picture; it reaches Xi's group.
xi.send({ t: "admin", op: "pics" });
const pics = await xi.next("admin-pics");
if (!pics.pics.some((p) => p.name === "Nia")) fail("pending picture");
xi.send({ t: "admin", op: "approve", name: "Nia", ok: true });
const pic = await xi.next("pic");
if (pic.pic !== "UElDVFVSRQ==") fail("approved picture");
// A name code moves Nia to another device.
nia.send({ t: "name-code", key: "nia-device-key-001" });
const code = (await nia.next("name-code")).code;
if (!code || code.length !== 8) fail("name code");
nia.ws.close();
await xi.next("leave");
const nia2 = await client("", { name: "Nia", avatar: "xiro", key: "nia-new-laptop-key", transfer: code });
if (!(await nia2.next("welcome")).world) fail("transfer");
// Owner blocks Nia: out of the world, and can't come back.
const nj = await xi.next("join");
xi.send({ t: "admin", op: "block", id: nj.player.id });
if ((await nia2.next("error")).code !== "blocked") fail("block");
const again = await client("", { name: "Nia", avatar: "xiro", key: "nia-new-laptop-key" });
if ((await again.next("error")).code !== "blocked") fail("blocked name came back");
xi.ws.close();
console.log("PASS");
process.exit(0);
