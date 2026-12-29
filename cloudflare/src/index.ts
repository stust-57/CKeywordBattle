import { createRoomCode, signRoomToken, verifyRoomToken } from "./auth";
import { GameRoom } from "./game-room";

export { GameRoom };

declare global {
  interface Env {
    GAME_ROOMS: DurableObjectNamespace<GameRoom>;
    ALLOWED_ORIGIN?: string;
    TOKEN_SECRET?: string;
  }
}

const DEFAULT_ORIGIN = "https://stust-57.github.io";
const TOKEN_TTL_SECONDS = 15 * 60;

function json(body: unknown, status = 200, headers: HeadersInit = {}): Response {
  return new Response(JSON.stringify(body), {
    status,
    headers: {
      "content-type": "application/json; charset=utf-8",
      "cache-control": "no-store",
      "x-content-type-options": "nosniff",
      ...headers
    }
  });
}

function validDisplayName(value: unknown): value is string {
  return typeof value === "string" &&
    value.trim().length >= 1 &&
    value.trim().length <= 16 &&
    !/[\u0000-\u001f\u007f]/.test(value);
}

function hasTokenSecret(env: Env): boolean {
  return typeof env.TOKEN_SECRET === "string" && env.TOKEN_SECRET.length >= 32;
}

function corsHeaders(origin: string | null, env: Env): HeadersInit {
  const allowed = env.ALLOWED_ORIGIN || DEFAULT_ORIGIN;
  if (origin !== allowed) return {};
  return {
    "access-control-allow-origin": allowed,
    "access-control-allow-methods": "GET,POST,OPTIONS",
    "access-control-allow-headers": "content-type,authorization",
    "access-control-max-age": "600",
    "vary": "Origin"
  };
}

function withCors(response: Response, cors: HeadersInit): Response {
  const headers = new Headers(response.headers);
  new Headers(cors).forEach((value, key) => headers.set(key, value));
  return new Response(response.body, { status: response.status, headers });
}

async function issueToken(
  env: Env,
  roomId: string,
  playerId: string,
  role: "host" | "player" | "spectator"
): Promise<string> {
  if (!hasTokenSecret(env)) throw new Error("TOKEN_SECRET is not configured");
  const now = Math.floor(Date.now() / 1000);
  return signRoomToken({
    iss: "ckb-worker",
    sub: playerId,
    room: roomId,
    role,
    iat: now,
    exp: now + TOKEN_TTL_SECONDS
  }, env.TOKEN_SECRET!);
}

async function authenticate(
  request: Request,
  env: Env,
  roomId: string
): Promise<Awaited<ReturnType<typeof verifyRoomToken>>> {
  if (!hasTokenSecret(env)) return null;
  const authorization = request.headers.get("authorization") || "";
  const match = authorization.match(/^Bearer\s+(.+)$/i);
  if (!match) return null;
  const payload = await verifyRoomToken(match[1], env.TOKEN_SECRET!);
  if (!payload || payload.room !== roomId) return null;
  return payload;
}

async function readBody(request: Request): Promise<Record<string, unknown> | null> {
  try {
    const value: unknown = await request.json();
    return value && typeof value === "object" && !Array.isArray(value)
      ? value as Record<string, unknown>
      : null;
  } catch {
    return null;
  }
}

async function createRoom(env: Env, body: Record<string, unknown>): Promise<Response> {
  if (!validDisplayName(body.displayName)) {
    return json({ error: "displayName must be 1–16 characters" }, 400);
  }
  if (!hasTokenSecret(env)) return json({ error: "Room service is not configured" }, 503);

  for (let attempt = 0; attempt < 12; attempt++) {
    const roomId = createRoomCode();
    const stub = env.GAME_ROOMS.get(env.GAME_ROOMS.idFromName(roomId));
    const response = await stub.fetch("https://room.internal/internal/create", {
      method: "POST",
      headers: { "content-type": "application/json" },
      body: JSON.stringify({ roomId, displayName: body.displayName })
    });

    if (response.status === 409) continue;
    if (!response.ok) return json({ error: "Unable to create room" }, 500);

    const created = await response.json() as { playerId: string; role: "host" };
    const token = await issueToken(env, roomId, created.playerId, created.role);
    return json({
      roomId,
      playerId: created.playerId,
      role: created.role,
      token,
      expiresIn: TOKEN_TTL_SECONDS
    }, 201);
  }

  return json({ error: "Unable to allocate a unique room code; retry" }, 503);
}

async function joinRoom(env: Env, roomId: string, body: Record<string, unknown>): Promise<Response> {
  if (!/^\d{6}$/.test(roomId)) return json({ error: "Room code must be six digits" }, 400);
  if (!validDisplayName(body.displayName)) {
    return json({ error: "displayName must be 1–16 characters" }, 400);
  }
  if (body.role !== undefined && body.role !== "player" && body.role !== "spectator") {
    return json({ error: "role must be player or spectator" }, 400);
  }
  if (!hasTokenSecret(env)) return json({ error: "Room service is not configured" }, 503);

  const role = body.role === "spectator" ? "spectator" : "player";
  const stub = env.GAME_ROOMS.get(env.GAME_ROOMS.idFromName(roomId));
  const response = await stub.fetch("https://room.internal/internal/join", {
    method: "POST",
    headers: { "content-type": "application/json" },
    body: JSON.stringify({ displayName: body.displayName, role })
  });
  const result = await response.json() as Record<string, unknown>;
  if (!response.ok) return json(result, response.status);

  const playerId = String(result.playerId);
  const token = await issueToken(env, roomId, playerId, role);
  return json({
    roomId,
    playerId,
    role,
    token,
    expiresIn: TOKEN_TTL_SECONDS
  }, 201);
}

async function startRoom(request: Request, env: Env, roomId: string): Promise<Response> {
  const token = await authenticate(request, env, roomId);
  if (!token || token.role !== "host") return json({ error: "Host authorization required" }, 403);

  const stub = env.GAME_ROOMS.get(env.GAME_ROOMS.idFromName(roomId));
  const response = await stub.fetch("https://room.internal/internal/start", {
    method: "POST",
    headers: { "content-type": "application/json" },
    body: JSON.stringify({ playerId: token.sub })
  });
  return new Response(response.body, {
    status: response.status,
    headers: response.headers
  });
}

async function submitAnswer(
  request: Request,
  env: Env,
  roomId: string,
  body: Record<string, unknown>
): Promise<Response> {
  const token = await authenticate(request, env, roomId);
  if (!token || token.role !== "player") return json({ error: "Player authorization required" }, 403);

  const stub = env.GAME_ROOMS.get(env.GAME_ROOMS.idFromName(roomId));
  const response = await stub.fetch("https://room.internal/internal/answer", {
    method: "POST",
    headers: { "content-type": "application/json" },
    body: JSON.stringify({
      playerId: token.sub,
      roundId: body.roundId,
      answerId: body.answerId,
      answer: body.answer
    })
  });
  return new Response(response.body, {
    status: response.status,
    headers: response.headers
  });
}

export default {
  async fetch(request: Request, env: Env): Promise<Response> {
    const url = new URL(request.url);
    const origin = request.headers.get("origin");
    const allowedOrigin = env.ALLOWED_ORIGIN || DEFAULT_ORIGIN;
    const cors = corsHeaders(origin, env);

    if (request.method === "OPTIONS") {
      if (origin && origin !== allowedOrigin) return json({ error: "Origin not allowed" }, 403);
      return new Response(null, { status: 204, headers: cors });
    }

    if (origin && origin !== allowedOrigin) {
      return json({ error: "Origin not allowed" }, 403);
    }

    if (request.method === "GET" && url.pathname === "/api/health") {
      return json({
        ok: true,
        service: "ckb-game-backend",
        stage: "realtime-transport",
        roomCapacity: 8,
        roomCodeLength: 6,
        tokenTtlSeconds: TOKEN_TTL_SECONDS,
        webSocketReady: true,
        multiplayerReady: false
      }, 200, cors);
    }

    if (request.method === "POST" && url.pathname === "/api/rooms") {
      const body = await readBody(request);
      if (!body) return json({ error: "Invalid JSON body" }, 400, cors);
      return withCors(await createRoom(env, body), cors);
    }

    const ticketMatch = url.pathname.match(/^\/api\/rooms\/(\d{6})\/ws-ticket$/);
    if (request.method === "POST" && ticketMatch) {
      const roomId = ticketMatch[1];
      const token = await authenticate(request, env, roomId);
      if (!token) return withCors(json({ error: "Room authorization required" }, 403), cors);
      const stub = env.GAME_ROOMS.get(env.GAME_ROOMS.idFromName(roomId));
      const response = await stub.fetch("https://room.internal/internal/ws-ticket", {
        method: "POST",
        headers: { "content-type": "application/json" },
        body: JSON.stringify({ playerId: token.sub })
      });
      return withCors(response, cors);
    }

    const wsMatch = url.pathname.match(/^\/ws\/(\d{6})$/);
    if (request.method === "GET" && wsMatch) {
      if (request.headers.get("upgrade")?.toLowerCase() !== "websocket") {
        return withCors(json({ error: "WebSocket upgrade required" }, 426), cors);
      }
      if (!origin || origin !== allowedOrigin) {
        return json({ error: "WebSocket Origin not allowed" }, 403);
      }
      const roomId = wsMatch[1];
      const ticket = url.searchParams.get("ticket");
      if (!ticket) return json({ error: "Missing WebSocket ticket" }, 401);
      const stub = env.GAME_ROOMS.get(env.GAME_ROOMS.idFromName(roomId));
      const internalUrl = new URL("https://room.internal/ws");
      internalUrl.searchParams.set("ticket", ticket);
      return stub.fetch(new Request(internalUrl, request));
    }

    const startMatch = url.pathname.match(/^\/api\/rooms\/(\d{6})\/start$/);
    if (request.method === "POST" && startMatch) {
      return withCors(await startRoom(request, env, startMatch[1]), cors);
    }

    const answerMatch = url.pathname.match(/^\/api\/rooms\/(\d{6})\/answer$/);
    if (request.method === "POST" && answerMatch) {
      const body = await readBody(request);
      if (!body) return json({ error: "Invalid JSON body" }, 400, cors);
      return withCors(await submitAnswer(request, env, answerMatch[1], body), cors);
    }

    const joinMatch = url.pathname.match(/^\/api\/rooms\/([^/]+)\/join$/);
    if (request.method === "POST" && joinMatch) {
      const body = await readBody(request);
      if (!body) return json({ error: "Invalid JSON body" }, 400, cors);
      return withCors(await joinRoom(env, joinMatch[1], body), cors);
    }

    return json({ error: "Not found" }, 404, cors);
  }
};
