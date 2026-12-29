// © 2026 King Ximan. All rights reserved.
// XiWorld 1.42 room server: a Cloudflare Worker with one Durable Object per room (SQLite storage, WebSocket
// hibernation, so a quiet room costs nothing). The room's rules are in room.js.
//
//   POST /rooms                    make a room -> { code, hostKey }
//   GET  /rooms/<CODE>             does it exist -> { code, players, locked }
//   GET  /rooms/<CODE>/ws          the game's WebSocket (Upgrade: websocket)
//   GET  /world/ws?near=<name>     the shared main world (a group of up to 24; near = join a friend's group)
//   GET  /health                   { ok, protocol }
//   GET  /admin/reports            reports for Xi (header X-Admin-Key must match the ADMIN_KEY secret)
//
// Nothing here is reachable until Xi says yes to putting the Worker online.
import { DurableObject } from "cloudflare:workers";
import { Room, PROTOCOL, makeCode, isCode, makeKey } from "./room.js";
import { World, sha256 } from "./world.js";

const JSON_HEADERS = { "content-type": "application/json; charset=utf-8", "cache-control": "no-store" };
const json = (obj, status = 200) => new Response(JSON.stringify(obj), { status, headers: JSON_HEADERS });

function sameKey(a, b) {
  if (typeof a !== "string" || typeof b !== "string" || a.length !== b.length || !a.length) return false;
  let d = 0;
  for (let i = 0; i < a.length; i++) d |= a.charCodeAt(i) ^ b.charCodeAt(i);
  return d === 0;
}

export default {
  async fetch(request, env) {
    const url = new URL(request.url);
    const parts = url.pathname.split("/").filter(Boolean);
    if (parts.length === 1 && parts[0] === "health") return json({ ok: true, protocol: PROTOCOL });

    if (parts[0] === "admin" && parts[1] === "reports") {
      if (!env.ADMIN_KEY || !sameKey(request.headers.get("x-admin-key") || "", env.ADMIN_KEY)) return json({ error: "no" }, 403);
      return env.REPORTS.get(env.REPORTS.idFromName("reports")).fetch("https://reports/list");
    }

    if (parts[0] === "world" && parts[1] === "ws") {
      if (request.headers.get("upgrade") !== "websocket") return json({ error: "WebSocket only" }, 426);
      const near = (url.searchParams.get("near") || "").slice(0, 24);
      const picked = await (await env.WORLD.get(env.WORLD.idFromName("main")).fetch(`https://world/pick?near=${encodeURIComponent(near)}`)).json();
      return env.SHARDS.get(env.SHARDS.idFromName(picked.shard)).fetch(`https://shard/ws?shard=${picked.shard}`, request);
    }

    if (parts[0] !== "rooms") return json({ error: "not found" }, 404);

    if (parts.length === 1 && request.method === "POST") {
      // A new code; try again on the rare clash with a room that already exists.
      for (let i = 0; i < 5; i++) {
        const code = makeCode(() => crypto.getRandomValues(new Uint32Array(1))[0] / 2 ** 32);
        const hostKey = makeKey(() => crypto.getRandomValues(new Uint32Array(1))[0] / 2 ** 32);
        const res = await env.ROOMS.get(env.ROOMS.idFromName(code)).fetch("https://room/create", {
          method: "POST", body: JSON.stringify({ code, hostKey }),
        });
        if (res.status === 200) return json({ code, hostKey });
      }
      return json({ error: "busy" }, 503);
    }

    const code = (parts[1] || "").toUpperCase();
    if (!isCode(code)) return json({ error: "That isn't a room code." }, 404);
    const stub = env.ROOMS.get(env.ROOMS.idFromName(code));
    if (parts.length === 2 && request.method === "GET") return stub.fetch(`https://room/info?code=${code}`);
    if (parts.length === 3 && parts[2] === "ws") {
      if (request.headers.get("upgrade") !== "websocket") return json({ error: "WebSocket only" }, 426);
      return stub.fetch(`https://room/ws?code=${code}`, request);
    }
    return json({ error: "not found" }, 404);
  },
};

// One room. Its state lives in SQLite; the players come back from their sockets after hibernation.
export class XiWorldRoom extends DurableObject {
  constructor(ctx, env) {
    super(ctx, env);
    this.env = env;
    const sql = ctx.storage.sql;
    sql.exec("CREATE TABLE IF NOT EXISTS meta (k TEXT PRIMARY KEY, v TEXT)");
    sql.exec("CREATE TABLE IF NOT EXISTS pieces (id INTEGER PRIMARY KEY, data TEXT)");
    sql.exec("CREATE TABLE IF NOT EXISTS pics (pid TEXT PRIMARY KEY, data TEXT)");
    const reports = [];
    const store = {
      getMeta: () => { const r = sql.exec("SELECT v FROM meta WHERE k = 'room'").toArray(); return r.length ? JSON.parse(r[0].v) : null; },
      setMeta: (m) => sql.exec("INSERT OR REPLACE INTO meta (k, v) VALUES ('room', ?)", JSON.stringify(m)),
      allPieces: () => sql.exec("SELECT data FROM pieces ORDER BY id").toArray().map((r) => JSON.parse(r.data)),
      putPiece: (p) => sql.exec("INSERT OR REPLACE INTO pieces (id, data) VALUES (?, ?)", p.id, JSON.stringify(p)),
      delPiece: (id) => sql.exec("DELETE FROM pieces WHERE id = ?", id),
      clearPieces: () => sql.exec("DELETE FROM pieces"),
      setPic: (pid, d) => sql.exec("INSERT OR REPLACE INTO pics (pid, data) VALUES (?, ?)", pid, d),
      getPic: (pid) => { const r = sql.exec("SELECT data FROM pics WHERE pid = ?", pid).toArray(); return r.length ? r[0].data : null; },
      delPic: (pid) => sql.exec("DELETE FROM pics WHERE pid = ?", pid),
      addReport: (r) => reports.push(r),
    };
    this.pendingReports = reports;
    const meta = store.getMeta();
    this.room = new Room({ store, code: meta?.code || "" });
    // Players already connected before the object slept.
    for (const ws of ctx.getWebSockets()) this.room.restore(this.conn(ws), ws.deserializeAttachment());
    // Heartbeats are answered without waking the room.
    ctx.setWebSocketAutoResponse(new WebSocketRequestResponsePair('{"t":"hb"}', '{"t":"hb"}'));
  }

  conn(ws) {
    return {
      send: (text) => ws.send(text),
      close: (code, reason) => { try { ws.close(code, reason); } catch { /* closed */ } },
      setAttachment: (a) => ws.serializeAttachment(a),
    };
  }

  async flushReports() {
    while (this.pendingReports.length) {
      const r = this.pendingReports.shift();
      await this.env.REPORTS.get(this.env.REPORTS.idFromName("reports")).fetch("https://reports/add", { method: "POST", body: JSON.stringify(r) });
    }
  }

  async fetch(request) {
    const url = new URL(request.url);
    if (url.pathname === "/create") {
      const { code, hostKey } = await request.json();
      if (this.room.exists) return json({ error: "taken" }, 409);
      this.room.code = code;
      this.room.create(hostKey);
      await this.ctx.storage.setAlarm(Date.now() + Room.IDLE_MS);
      return json({ ok: true });
    }
    if (url.pathname === "/info") {
      if (!this.room.exists) return json({ error: "There is no room with that code." }, 404);
      return json({ code: this.room.code, players: this.room.players.size, locked: this.room.meta.locked });
    }
    if (url.pathname === "/ws") {
      const pair = new WebSocketPair();
      const [client, server] = Object.values(pair);
      this.ctx.acceptWebSocket(server);
      server.serializeAttachment({});
      if (this.room.exists) await this.ctx.storage.setAlarm(Date.now() + Room.IDLE_MS);   // used: keep it 30 more days
      return new Response(null, { status: 101, webSocket: client });
    }
    return json({ error: "not found" }, 404);
  }

  async webSocketMessage(ws, data) {
    if (typeof data !== "string" || data.length > 100000) return;
    let msg;
    try { msg = JSON.parse(data); } catch { return; }
    const att = ws.deserializeAttachment() || {};
    if (!att.id) {
      if (msg.t !== "hello") return;
      this.room.hello(this.conn(ws), msg);
      return;
    }
    if (!this.room.players.has(att.id)) this.room.restore(this.conn(ws), att);
    this.room.message(att.id, msg);
    if (this.pendingReports.length) await this.flushReports();
  }

  async webSocketClose(ws) {
    const att = ws.deserializeAttachment() || {};
    if (att.id) this.room.leave(att.id);
  }

  async webSocketError(ws) {
    await this.webSocketClose(ws);
  }

  async alarm() {
    // Cleared after 30 days with nobody in it.
    if (this.ctx.getWebSockets().length) { await this.ctx.storage.setAlarm(Date.now() + Room.IDLE_MS); return; }
    await this.ctx.storage.deleteAll();
  }
}

// Reports from every room, for Xi to read (newest 500 kept).
export class XiWorldReports extends DurableObject {
  constructor(ctx, env) {
    super(ctx, env);
    ctx.storage.sql.exec("CREATE TABLE IF NOT EXISTS reports (n INTEGER PRIMARY KEY AUTOINCREMENT, data TEXT)");
  }

  async fetch(request) {
    const sql = this.ctx.storage.sql;
    const url = new URL(request.url);
    if (url.pathname === "/add" && request.method === "POST") {
      const r = await request.json();
      sql.exec("INSERT INTO reports (data) VALUES (?)", JSON.stringify(r));
      sql.exec("DELETE FROM reports WHERE n NOT IN (SELECT n FROM reports ORDER BY n DESC LIMIT 500)");
      return json({ ok: true });
    }
    if (url.pathname === "/list") {
      return json(sql.exec("SELECT data FROM reports ORDER BY n DESC").toArray().map((r) => JSON.parse(r.data)));
    }
    return json({ error: "not found" }, 404);
  }
}

// The shared main world: who owns which Muse name, Xi's owner tools, and which group a player goes to.
export class XiWorldWorld extends DurableObject {
  constructor(ctx, env) {
    super(ctx, env);
    this.env = env;
    const sql = ctx.storage.sql;
    sql.exec("CREATE TABLE IF NOT EXISTS meta (k TEXT PRIMARY KEY, v TEXT)");
    sql.exec("CREATE TABLE IF NOT EXISTS names (lower TEXT PRIMARY KEY, data TEXT)");
    sql.exec("CREATE TABLE IF NOT EXISTS pending (lower TEXT PRIMARY KEY, data TEXT)");
    this.store = {
      getMeta: () => { const r = sql.exec("SELECT v FROM meta WHERE k = 'world'").toArray(); return r.length ? JSON.parse(r[0].v) : null; },
      setMeta: (m) => sql.exec("INSERT OR REPLACE INTO meta (k, v) VALUES ('world', ?)", JSON.stringify(m)),
      getName: (l) => { const r = sql.exec("SELECT data FROM names WHERE lower = ?", l).toArray(); return r.length ? JSON.parse(r[0].data) : null; },
      setName: (l, d) => sql.exec("INSERT OR REPLACE INTO names (lower, data) VALUES (?, ?)", l, JSON.stringify(d)),
      pending: () => sql.exec("SELECT data FROM pending").toArray().map((r) => JSON.parse(r.data)),
      setPending: (l, d) => sql.exec("INSERT OR REPLACE INTO pending (lower, data) VALUES (?, ?)", l, JSON.stringify(d)),
      delPending: (l) => sql.exec("DELETE FROM pending WHERE lower = ?", l),
    };
    this.world = null;
  }

  async ready() {
    if (!this.world) this.world = new World({ store: this.store, adminKeyHash: this.env.WORLD_ADMIN_KEY ? await sha256(this.env.WORLD_ADMIN_KEY) : "" });
    return this.world;
  }

  async pushAll(messages) {
    const world = await this.ready();
    for (const id of world.shards.keys())
      for (const m of messages)
        await this.env.SHARDS.get(this.env.SHARDS.idFromName(id)).fetch("https://shard/push", { method: "POST", body: JSON.stringify(m) });
  }

  async fetch(request) {
    const world = await this.ready();
    const url = new URL(request.url);
    if (url.pathname === "/pick") return json({ shard: world.pick(url.searchParams.get("near") || "") });
    const body = request.method === "POST" ? await request.json() : {};
    if (url.pathname === "/claim") return json(world.claim(body));
    if (url.pathname === "/report") { world.report(body.shard, body.names || []); return json({ ok: true }); }
    if (url.pathname === "/name-code") return json({ code: world.nameCode(body.name, body.keyHash) });
    if (url.pathname === "/admin") {
      const r = world.admin(body.by || {}, body.msg || {});
      if (r.push?.length) await this.pushAll(r.push);
      return json({ ok: r.ok, reply: r.reply || null });
    }
    return json({ error: "not found" }, 404);
  }
}

// One group of the main world (up to 24 players who see each other). A Room in world mode.
export class XiWorldShard extends DurableObject {
  constructor(ctx, env) {
    super(ctx, env);
    this.env = env;
    const sql = ctx.storage.sql;
    sql.exec("CREATE TABLE IF NOT EXISTS meta (k TEXT PRIMARY KEY, v TEXT)");
    sql.exec("CREATE TABLE IF NOT EXISTS pics (pid TEXT PRIMARY KEY, data TEXT)");
    const store = {
      getMeta: () => { const r = sql.exec("SELECT v FROM meta WHERE k = 'room'").toArray(); return r.length ? JSON.parse(r[0].v) : null; },
      setMeta: (m) => sql.exec("INSERT OR REPLACE INTO meta (k, v) VALUES ('room', ?)", JSON.stringify(m)),
      allPieces: () => [], putPiece: () => {}, delPiece: () => {}, clearPieces: () => {},
      setPic: (pid, d) => sql.exec("INSERT OR REPLACE INTO pics (pid, data) VALUES (?, ?)", pid, d),
      getPic: (pid) => { const r = sql.exec("SELECT data FROM pics WHERE pid = ?", pid).toArray(); return r.length ? r[0].data : null; },
      delPic: (pid) => sql.exec("DELETE FROM pics WHERE pid = ?", pid),
      addReport: (r) => this.pendingReports.push(r),
    };
    this.pendingReports = [];
    this.waiting = [];
    const meta = store.getMeta();
    this.room = new Room({ store, code: meta?.code || "", world: true, onWorld: (p, msg) => this.waiting.push({ p, msg }) });
    for (const ws of ctx.getWebSockets()) this.room.restore(this.conn(ws), ws.deserializeAttachment());
    ctx.setWebSocketAutoResponse(new WebSocketRequestResponsePair('{"t":"hb"}', '{"t":"hb"}'));
  }

  world() { return this.env.WORLD.get(this.env.WORLD.idFromName("main")); }

  conn(ws) {
    return {
      send: (text) => ws.send(text),
      close: (code, reason) => { try { ws.close(code, reason); } catch { /* closed */ } },
      setAttachment: (a) => ws.serializeAttachment(a),
    };
  }

  async reportCount() {
    await this.world().fetch("https://world/report", { method: "POST",
      body: JSON.stringify({ shard: this.room.code, names: [...this.room.players.values()].map((p) => p.name) }) });
  }

  async fetch(request) {
    const url = new URL(request.url);
    if (url.pathname === "/ws") {
      if (!this.room.code) this.room.code = url.searchParams.get("shard") || "g1";
      const pair = new WebSocketPair();
      const [client, server] = Object.values(pair);
      this.ctx.acceptWebSocket(server);
      server.serializeAttachment({});
      return new Response(null, { status: 101, webSocket: client });
    }
    if (url.pathname === "/push" && request.method === "POST") {
      this.room.push(await request.json());
      await this.reportCount();
      return json({ ok: true });
    }
    return json({ error: "not found" }, 404);
  }

  async webSocketMessage(ws, data) {
    if (typeof data !== "string" || data.length > 100000) return;
    let msg;
    try { msg = JSON.parse(data); } catch { return; }
    const att = ws.deserializeAttachment() || {};
    if (!att.id) {
      if (msg.t !== "hello" || att.claiming) return;
      ws.serializeAttachment({ claiming: true });
      const key = typeof msg.key === "string" && msg.key.length >= 16 ? await sha256(msg.key) : "";
      const adminKeyHash = typeof msg.adminKey === "string" && msg.adminKey ? await sha256(msg.adminKey) : "";
      const pic = typeof msg.pic === "string" && msg.pic.length <= 65536 ? msg.pic : "";
      const who = await (await this.world().fetch("https://world/claim", { method: "POST", body: JSON.stringify({
        name: msg.name, keyHash: key, adminKeyHash, transfer: typeof msg.transfer === "string" ? msg.transfer.toUpperCase() : "",
        picHash: pic ? await sha256(pic) : "", pic }) })).json();
      const conn = this.conn(ws);
      if (!who.ok) { this.room.error(conn, who.code, who.text); conn.close(4003, who.code); return; }
      if (this.room.hello(conn, msg, who)) await this.reportCount();
      return;
    }
    if (!this.room.players.has(att.id)) this.room.restore(this.conn(ws), att);
    this.room.message(att.id, msg);
    while (this.waiting.length) {
      const { p, msg: m } = this.waiting.shift();
      if (m.t === "name-code") {
        const r = await (await this.world().fetch("https://world/name-code", { method: "POST",
          body: JSON.stringify({ name: p.name, keyHash: typeof m.key === "string" ? await sha256(m.key) : "" }) })).json();
        this.room.send(p, { t: "name-code", code: r.code || "" });
      } else {
        const r = await (await this.world().fetch("https://world/admin", { method: "POST",
          body: JSON.stringify({ by: { name: p.name, admin: !!p.admin, mod: !!p.host && !p.admin }, msg: m }) })).json();
        if (r.reply) this.room.send(p, r.reply);
        else this.room.send(p, { t: "admin-done", op: m.op, ok: !!r.ok });
      }
    }
    while (this.pendingReports.length) {
      const r = this.pendingReports.shift();
      await this.env.REPORTS.get(this.env.REPORTS.idFromName("reports")).fetch("https://reports/add", { method: "POST", body: JSON.stringify(r) });
    }
  }

  async webSocketClose(ws) {
    const att = ws.deserializeAttachment() || {};
    if (att.id) { this.room.leave(att.id); await this.reportCount(); }
  }

  async webSocketError(ws) { await this.webSocketClose(ws); }
}
