"use strict";

const http = require("node:http");
const crypto = require("node:crypto");

function randomCode(length = 12) {
  const alphabet = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
  const bytes = crypto.randomBytes(length);
  let value = "";
  for (const byte of bytes) value += alphabet[byte % alphabet.length];
  return value;
}

function randomRoomCode() {
  return String(crypto.randomInt(100000, 1000000));
}

function json(res, status, body, cors = {}) {
  const payload = Buffer.from(JSON.stringify(body));
  res.writeHead(status, {
    "content-type": "application/json; charset=utf-8",
    "content-length": payload.length,
    "cache-control": "no-store",
    "x-content-type-options": "nosniff",
    ...cors
  });
  res.end(payload);
}

function ensureReservations(room) {
  if (!(room.joinReservations instanceof Set)) room.joinReservations = new Set();
  return room.joinReservations;
}

function activePlayerIds(room) {
  const ids = new Set();
  if (room.players instanceof Map) {
    for (const [id, player] of room.players) {
      if (player && player.role === 0 && player.online) ids.add(id);
    }
  }
  for (const id of ensureReservations(room)) ids.add(id);
  return ids;
}

function reservePlayerSlot(room, playerId, maxPlayers) {
  const ids = activePlayerIds(room);
  if (ids.size >= maxPlayers) return false;
  ensureReservations(room).add(playerId);
  return true;
}

function createCredentialApiServer({
  credentialManager,
  rooms,
  createRoom,
  startRoom,
  webOrigin = "",
  mqttHost = "",
  mqttWsPort = 8443,
  mqttWsTls = true,
  maxBodyBytes = 2048,
  maxPlayers = 8,
  rateLimit = 30,
  rateWindowMs = 60_000
}) {
  if (!credentialManager || typeof credentialManager.issueCredentials !== "function")
    throw new TypeError("credentialManager is required");
  if (!(rooms instanceof Map)) throw new TypeError("rooms must be a Map");
  if (typeof createRoom !== "function") throw new TypeError("createRoom callback is required");
  if (!Number.isInteger(maxPlayers) || maxPlayers < 1 || maxPlayers > 8)
    throw new TypeError("maxPlayers must be an integer from 1 to 8");

  const buckets = new Map();
  const corsHeaders = (origin) => origin && origin === webOrigin ? {
    "access-control-allow-origin": origin,
    "vary": "Origin",
    "access-control-allow-methods": "POST, OPTIONS",
    "access-control-allow-headers": "content-type"
  } : {};

  function allowRequest(ip) {
    const now = Date.now();
    let bucket = buckets.get(ip);
    if (!bucket || now - bucket.start >= rateWindowMs) {
      bucket = { start: now, count: 0 };
      buckets.set(ip, bucket);
    }
    bucket.count++;
    return bucket.count <= rateLimit;
  }

  async function readBody(req) {
    const chunks = [];
    let size = 0;
    for await (const chunk of req) {
      size += chunk.length;
      if (size > maxBodyBytes) throw Object.assign(new Error("Request body too large"), { statusCode: 413 });
      chunks.push(chunk);
    }
    if (!size) return {};
    try {
      const body = JSON.parse(Buffer.concat(chunks).toString("utf8"));
      if (!body || typeof body !== "object" || Array.isArray(body)) throw new Error("Invalid JSON object");
      return body;
    } catch {
      throw Object.assign(new Error("Invalid JSON body"), { statusCode: 400 });
    }
  }

  async function issueForRoom(roomId, role) {
    const playerId = `p_${randomCode(12)}`;
    const mqttRole = role === "host" ? "spectator" : role;
    const credentials = await credentialManager.issueCredentials({ roomId, playerId, role: mqttRole });
    return {
      roomId,
      playerId,
      role,
      mqtt: {
        username: credentials.username,
        password: credentials.password,
        clientId: credentials.clientId,
        ...(mqttHost ? { host: mqttHost } : {}),
        ...(mqttHost ? { port: Number(mqttWsPort), tls: Boolean(mqttWsTls) } : {})
      },
      expiresAt: credentials.expiresAt
    };
  }

  const server = http.createServer(async (req, res) => {
    const origin = req.headers.origin || "";
    if (origin && origin !== webOrigin) return json(res, 403, { error: "Origin not allowed" });
    const cors = corsHeaders(origin);
    if (req.method === "OPTIONS") {
      res.writeHead(204, { ...cors, "access-control-max-age": "600" });
      return res.end();
    }
    if (!allowRequest(req.socket.remoteAddress || "unknown"))
      return json(res, 429, { error: "Too many requests" }, cors);

    const url = new URL(req.url, "http://localhost");
    if (req.method !== "POST") return json(res, 405, { error: "Method not allowed" }, cors);

    try {
      const body = await readBody(req);
      if (url.pathname === "/api/rooms") {
        let roomId;
        for (let i = 0; i < 100; i++) {
          const candidate = randomRoomCode();
          if (!rooms.has(candidate)) { roomId = candidate; break; }
        }
        if (!roomId) return json(res, 503, { error: "Unable to allocate room" }, cors);
        const requestedRole = body.role === "host" ? "host" : "player";
        createRoom(roomId);
        const room = rooms.get(roomId);
        if (!room) return json(res, 503, { error: "Unable to initialize room" }, cors);
        const playerId = `p_${randomCode(12)}`;
        if (!reservePlayerSlot(room, playerId, maxPlayers)) {
          rooms.delete(roomId);
          return json(res, 503, { error: "Unable to reserve room host slot" }, cors);
        }
        try {
          const issued = await issueForRoom(roomId, requestedRole);
          // issueForRoom generates its own player id; move the reservation to it.
          ensureReservations(room).delete(playerId);
          ensureReservations(room).add(issued.playerId);
          if (requestedRole === "host") {
            const hostToken = randomCode(24);
            room.hostId = issued.playerId;
            room.presenterMode = true;
            room.hostToken = hostToken;
            return json(res, 201, { ...issued, hostToken }, cors);
          }
          return json(res, 201, issued, cors);
        } catch (err) {
          rooms.delete(roomId);
          throw err;
        }
      }

      const startMatch = url.pathname.match(/^\/api\/rooms\/(\d{6})\/start$/);
      if (startMatch) {
        const roomId = startMatch[1];
        const room = rooms.get(roomId);
        if (!room) return json(res, 404, { error: "Room not found" }, cors);
        const token = typeof body.hostToken === "string" ? body.hostToken : "";
        if (!room.hostToken || token.length !== room.hostToken.length ||
            !crypto.timingSafeEqual(Buffer.from(token), Buffer.from(room.hostToken))) {
          return json(res, 403, { error: "Invalid host token" }, cors);
        }
        if (typeof startRoom !== "function") return json(res, 501, { error: "Host start not supported" }, cors);
        const result = startRoom(roomId);
        if (!result || !result.ok)
          return json(res, result?.status || 400, { error: result?.error || "Unable to start room" }, cors);
        return json(res, 200, { ok: true, roomId }, cors);
      }

      const match = url.pathname.match(/^\/api\/rooms\/(\d{6})\/join$/);
      if (match) {
        const roomId = match[1];
        const room = rooms.get(roomId);
        if (!room) return json(res, 404, { error: "Room not found" }, cors);
        if (room.phase !== undefined && room.phase !== 0)
          return json(res, 409, { error: "比賽已開始，無法加入此房間" }, cors);
        const role = body.role || "player";
        if (role !== "player" && role !== "spectator")
          return json(res, 400, { error: "role must be player or spectator" }, cors);

        const playerId = `p_${randomCode(12)}`;
        if (role === "player" && !reservePlayerSlot(room, playerId, maxPlayers))
          return json(res, 409, { error: "房間已滿，最多 8 位玩家" }, cors);
        try {
          const issued = await issueForRoom(roomId, role);
          if (role === "player") {
            ensureReservations(room).delete(playerId);
            ensureReservations(room).add(issued.playerId);
          }
          return json(res, 200, issued, cors);
        } catch (err) {
          ensureReservations(room).delete(playerId);
          throw err;
        }
      }
      return json(res, 404, { error: "Not found" }, cors);
    } catch (err) {
      return json(res, err.statusCode || 503, { error: err.statusCode ? err.message : "Credential service unavailable" }, cors);
    }
  });

  return server;
}

module.exports = { createCredentialApiServer, randomCode, randomRoomCode, activePlayerIds };
