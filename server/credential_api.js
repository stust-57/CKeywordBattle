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

function json(res, status, body) {
  const payload = Buffer.from(JSON.stringify(body));
  res.writeHead(status, {
    "content-type": "application/json; charset=utf-8",
    "content-length": payload.length,
    "cache-control": "no-store",
    "x-content-type-options": "nosniff"
  });
  res.end(payload);
}

function createCredentialApiServer({
  credentialManager,
  rooms,
  createRoom,
  webOrigin = "",
  maxBodyBytes = 2048,
  rateLimit = 30,
  rateWindowMs = 60_000
}) {
  if (!credentialManager || typeof credentialManager.issueCredentials !== "function")
    throw new TypeError("credentialManager is required");
  if (!(rooms instanceof Map)) throw new TypeError("rooms must be a Map");
  if (typeof createRoom !== "function") throw new TypeError("createRoom callback is required");

  const buckets = new Map();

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
    const credentials = await credentialManager.issueCredentials({ roomId, playerId, role });
    return {
      roomId,
      playerId,
      role,
      mqtt: {
        username: credentials.username,
        password: credentials.password,
        clientId: credentials.clientId
      },
      expiresAt: credentials.expiresAt
    };
  }

  const server = http.createServer(async (req, res) => {
    const origin = req.headers.origin || "";
    if (webOrigin && origin && origin !== webOrigin) return json(res, 403, { error: "Origin not allowed" });
    if (origin && (!webOrigin || origin === webOrigin)) {
      res.setHeader("access-control-allow-origin", origin);
      res.setHeader("vary", "Origin");
      res.setHeader("access-control-allow-methods", "POST, OPTIONS");
      res.setHeader("access-control-allow-headers", "content-type");
    }
    if (req.method === "OPTIONS") {
      res.writeHead(204);
      return res.end();
    }
    if (!allowRequest(req.socket.remoteAddress || "unknown"))
      return json(res, 429, { error: "Too many requests" });

    const url = new URL(req.url, "http://localhost");
    if (req.method !== "POST") return json(res, 405, { error: "Method not allowed" });

    try {
      const body = await readBody(req);
      if (url.pathname === "/api/rooms") {
        let roomId;
        for (let i = 0; i < 8; i++) {
          const candidate = randomCode(12);
          if (!rooms.has(candidate)) { roomId = candidate; break; }
        }
        if (!roomId) return json(res, 503, { error: "Unable to allocate room" });
        createRoom(roomId);
        try {
          const issued = await issueForRoom(roomId, "player");
          return json(res, 201, issued);
        } catch (err) {
          rooms.delete(roomId);
          throw err;
        }
      }

      const match = url.pathname.match(/^\/api\/rooms\/([A-Z0-9]{4,12})\/join$/);
      if (match) {
        const roomId = match[1];
        if (!rooms.has(roomId)) return json(res, 404, { error: "Room not found" });
        const role = body.role === "spectator" ? "spectator" : "player";
        const issued = await issueForRoom(roomId, role);
        return json(res, 200, issued);
      }
      return json(res, 404, { error: "Not found" });
    } catch (err) {
      return json(res, err.statusCode || 503, { error: err.statusCode ? err.message : "Credential service unavailable" });
    }
  });

  return server;
}

module.exports = { createCredentialApiServer, randomCode };
