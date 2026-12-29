// A local copy of the room server for testing XiWorld on one machine (no Cloudflare). Same rules (room.js),
// same addresses as the real Worker:
//   node test/local-server.mjs [--port 8787] [--room TESTXY --host-key testkey]
// --room makes a room with a fixed code (and host key) at start, for the game's multiplayer self-test.
import http from "node:http";
import { WebSocketServer } from "ws";
import { Room, MemoryStore, PROTOCOL, makeCode, makeKey, isCode } from "../src/room.js";
import { World, MemoryWorldStore, sha256 } from "../src/world.js";

const args = process.argv.slice(2);
const arg = (name, fallback) => { const i = args.indexOf(name); return i >= 0 && args[i + 1] ? args[i + 1] : fallback; };
const port = parseInt(arg("--port", "8787"), 10);
const rooms = new Map();

function getRoom(code) {
  if (!rooms.has(code)) rooms.set(code, new Room({ store: new MemoryStore(), code }));
  return rooms.get(code);
}

// The shared main world (--admin-key: the owner key, as the Worker's WORLD_ADMIN_KEY secret).
const adminKey = arg("--admin-key", "");
const world = new World({ store: new MemoryWorldStore(), adminKeyHash: adminKey ? await sha256(adminKey) : "" });
const shards = new Map();
function getShard(id) {
  if (!shards.has(id)) {
    const room = new Room({ store: new MemoryStore(), code: id, world: true, onWorld: (p, msg) => {
      if (msg.t === "name-code") {
        sha256(String(msg.key || "")).then((keyHash) => room.send(p, { t: "name-code", code: world.nameCode(p.name, keyHash) || "" }));
        return;
      }
      const r = world.admin({ name: p.name, admin: !!p.admin, mod: !!p.host && !p.admin }, msg);
      for (const m of r.push || []) for (const sh of shards.values()) sh.push(m);
      room.send(p, r.reply || { t: "admin-done", op: msg.op, ok: !!r.ok });
      for (const [sid, sh] of shards) world.report(sid, [...sh.players.values()].map((o) => o.name));
    } });
    shards.set(id, room);
  }
  return shards.get(id);
}

const fixed = arg("--room", "");
if (fixed) getRoom(fixed).create(arg("--host-key", "testkey"));

const send = (res, status, obj) => { res.writeHead(status, { "content-type": "application/json" }); res.end(JSON.stringify(obj)); };

const server = http.createServer((req, res) => {
  const parts = new URL(req.url, "http://x").pathname.split("/").filter(Boolean);
  if (parts[0] === "health") return send(res, 200, { ok: true, protocol: PROTOCOL, local: true });
  if (parts[0] === "rooms" && parts.length === 1 && req.method === "POST") {
    let code;
    do { code = makeCode(); } while (rooms.has(code));
    const hostKey = makeKey();
    getRoom(code).create(hostKey);
    console.log(`room ${code} made`);
    return send(res, 200, { code, hostKey });
  }
  if (parts[0] === "rooms" && parts.length === 2) {
    const r = rooms.get((parts[1] || "").toUpperCase());
    if (!r || !r.exists) return send(res, 404, { error: "There is no room with that code." });
    return send(res, 200, { code: r.code, players: r.players.size, locked: r.meta.locked });
  }
  send(res, 404, { error: "not found" });
});

const wss = new WebSocketServer({ noServer: true, maxPayload: 100000 });
server.on("clientError", (err, socket) => { console.log(`client error: ${err.code || ""} ${err.message}`); socket.destroy(); });
server.on("upgrade", (req, socket, head) => {
  const u = new URL(req.url, "http://x");
  if (u.pathname === "/world/ws") { worldUpgrade(req, socket, head, u.searchParams.get("near") || ""); return; }
  if (process.env.XIWORLD_LOG_HEADERS) {
    console.log(`upgrade ${req.method} ${req.url} HTTP/${req.httpVersion} ${JSON.stringify(req.headers)}`);
    const write = socket.write.bind(socket);
    let logged = false;
    socket.write = (data, ...rest) => { if (!logged) { logged = true; console.log(`reply: ${JSON.stringify(String(data).slice(0, 400))}`); } return write(data, ...rest); };
  }
  const parts = new URL(req.url, "http://x").pathname.split("/").filter(Boolean);
  const code = (parts[1] || "").toUpperCase();
  if (parts[0] !== "rooms" || parts[2] !== "ws" || !isCode(code)) { console.log(`refused ${req.url}: not a room code`); socket.end("HTTP/1.1 404 Not Found\r\nConnection: close\r\nContent-Length: 0\r\n\r\n"); return; }
  wss.handleUpgrade(req, socket, head, (ws) => {
    const room = getRoom(code);
    let id = null;
    const conn = { send: (t) => ws.send(t), close: (c, r) => ws.close(c, r) };
    const counts = {};
    ws.on("message", (data) => {
      let msg;
      try { msg = JSON.parse(data.toString()); } catch { console.log(`${code}: bad JSON from ${id || "?"}: ${String(data).slice(0, 120)}`); return; }
      counts[msg.t] = (counts[msg.t] || 0) + 1;
      if (msg.t === "hb") { ws.send('{"t":"hb"}'); return; }
      if (!id) {
        if (msg.t !== "hello") return;
        const p = room.hello(conn, msg);
        if (p) { id = p.id; console.log(`${code}: ${p.name} joined as ${p.id}`); }
        return;
      }
      room.message(id, msg);
    });
    ws.on("close", () => { if (id) { console.log(`${code}: ${id} left; sent ${JSON.stringify(counts)}`); room.leave(id); } });
  });
});

server.listen(port, "127.0.0.1", () => console.log(`XiWorld local room server on http://127.0.0.1:${port}${fixed ? ` (room ${fixed})` : ""}`));

function worldUpgrade(req, socket, head, near) {
  if (process.env.XIWORLD_LOG_HEADERS) console.log(`world upgrade ${req.url} ${JSON.stringify(req.headers)}`);
  const shardId = world.pick(near);
  const room = getShard(shardId);
  wss.handleUpgrade(req, socket, head, (ws) => {
    let id = null, claiming = false;
    const conn = { send: (t) => ws.send(t), close: (c, r) => ws.close(c, r) };
    const report = () => world.report(shardId, [...room.players.values()].map((p) => p.name));
    ws.on("message", async (data) => {
      let msg;
      try { msg = JSON.parse(data.toString()); } catch { return; }
      if (msg.t === "hb") { ws.send('{"t":"hb"}'); return; }
      if (!id) {
        if (msg.t !== "hello" || claiming) return;
        claiming = true;
        const pic = typeof msg.pic === "string" ? msg.pic : "";
        const who = world.claim({ name: msg.name, keyHash: typeof msg.key === "string" && msg.key.length >= 16 ? await sha256(msg.key) : "",
          adminKeyHash: msg.adminKey ? await sha256(msg.adminKey) : "", transfer: String(msg.transfer || "").toUpperCase(),
          picHash: pic ? await sha256(pic) : "", pic });
        if (!who.ok) { room.error(conn, who.code, who.text); ws.close(4003, who.code); return; }
        const p = room.hello(conn, msg, who);
        if (p) { id = p.id; report(); console.log(`world ${shardId}: ${p.name} joined as ${p.id}${who.admin ? " (owner)" : ""}`); }
        return;
      }
      room.message(id, msg);
    });
    ws.on("close", () => { if (id) { room.leave(id); report(); console.log(`world ${shardId}: ${id} left`); } });
  });
}
