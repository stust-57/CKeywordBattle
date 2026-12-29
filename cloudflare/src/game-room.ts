import { DurableObject } from "cloudflare:workers";
import { buildRanking, KEYWORDS, KEYWORD_MEANINGS, makeChoiceQuestion, scoreAnswer } from "./game-engine";

export type RoomRole = "host" | "player" | "spectator";
export type RoomPhase = "LOBBY" | "COUNTDOWN" | "PLAYING" | "ROUND_END" | "FINISHED";

export interface RoomMember {
  playerId: string;
  displayName: string;
  role: RoomRole;
  joinedAt: number;
  score: number;
  correct: number;
  streak: number;
  answered: boolean;
  online?: boolean;
}

export interface RoomMetadata {
  roomId: string;
  phase: RoomPhase;
  createdAt: number;
  members: RoomMember[];
  hostId: string;
  roundId: number;
  totalRounds: number;
  timeLimitMs: number;
  phaseEndsAt?: number;
  currentQuestion?: { keyword_id: number; options: number[] };
  correctAnswer?: string;
  seenAnswers: string[];
}

export interface GameRoomEnv {}

interface InternalRequest {
  roomId?: string;
  displayName?: string;
  role?: "player" | "spectator";
  playerId?: string;
  roundId?: number;
  answerId?: string;
  answer?: string;
  ticket?: string;
}

const MAX_MEMBERS = 8;
const DEFAULT_ROUNDS = 5;
const DEFAULT_TIME_LIMIT_MS = 12_000;
const COUNTDOWN_MS = 3_000;
const ROUND_END_MS = 1_500;

function json(body: unknown, status = 200): Response {
  return Response.json(body, {
    status,
    headers: { "cache-control": "no-store", "x-content-type-options": "nosniff" }
  });
}

function validDisplayName(value: unknown): value is string {
  return typeof value === "string" &&
    value.trim().length >= 1 &&
    value.trim().length <= 16 &&
    !/[\u0000-\u001f\u007f]/.test(value);
}

function newMember(playerId: string, displayName: string, role: RoomRole, joinedAt: number): RoomMember {
  return {
    playerId,
    displayName: displayName.trim(),
    role,
    joinedAt,
    score: 0,
    correct: 0,
    streak: 0,
    answered: false,
    online: false
  };
}

interface TicketRecord {
  playerId: string;
  role: RoomRole;
  expiresAt: number;
}

interface SocketAttachment {
  playerId: string;
  role: RoomRole;
}

function randomTicket(): string {
  const bytes = crypto.getRandomValues(new Uint8Array(32));
  let binary = "";
  for (const byte of bytes) binary += String.fromCharCode(byte);
  return btoa(binary).replaceAll("=", "").replaceAll("+", "-").replaceAll("/", "_");
}

async function hashTicket(ticket: string): Promise<string> {
  const digest = await crypto.subtle.digest("SHA-256", new TextEncoder().encode(ticket));
  return Array.from(new Uint8Array(digest), (byte) => byte.toString(16).padStart(2, "0")).join("");
}

function publicSnapshot(room: RoomMetadata) {
  const {
    correctAnswer: _correctAnswer,
    seenAnswers: _seenAnswers,
    currentQuestion,
    ...safeRoom
  } = room;
  return {
    room: {
      ...safeRoom,
      currentQuestion: currentQuestion ? { prompt: KEYWORD_MEANINGS[currentQuestion.keyword_id], options: currentQuestion.options } : undefined
    },
    scoreboard: buildRanking(room.members.filter((member) => member.role === "player"))
  };
}

function beginNextRound(room: RoomMetadata, now: number): void {
  room.roundId += 1;
  room.currentQuestion = makeChoiceQuestion();
  room.correctAnswer = undefined;
  for (const member of room.members) {
    if (member.role === "player") member.answered = false;
  }
  room.phase = "PLAYING";
  room.phaseEndsAt = now + room.timeLimitMs;
}

export class GameRoom extends DurableObject<GameRoomEnv> {
  constructor(state: DurableObjectState, env: GameRoomEnv) {
    super(state, env);
  }

  async fetch(request: Request): Promise<Response> {
    const url = new URL(request.url);

    if (request.method !== "POST" && !(request.method === "GET" && url.pathname === "/ws")) {
      return json({ error: "Method not allowed" }, 405);
    }

    if (url.pathname === "/internal/create") {
      const response = await this.createRoom(await request.json<InternalRequest>());
      if (response.ok) await this.broadcastSnapshot();
      return response;
    }
    if (url.pathname === "/internal/join") {
      const response = await this.joinRoom(await request.json<InternalRequest>());
      if (response.ok) await this.broadcastSnapshot();
      return response;
    }
    if (url.pathname === "/internal/start") {
      const response = await this.startGame(await request.json<InternalRequest>());
      if (response.ok) await this.broadcastSnapshot();
      return response;
    }
    if (url.pathname === "/internal/answer") {
      const response = await this.submitAnswer(await request.json<InternalRequest>());
      if (response.ok) await this.broadcastSnapshot();
      return response;
    }
    if (url.pathname === "/internal/ws-ticket") {
      return this.issueWebSocketTicket(await request.json<InternalRequest>());
    }
    if (url.pathname === "/ws") {
      return this.upgradeWebSocket(request, url);
    }
    if (url.pathname === "/internal/snapshot") {
      const room = await this.ctx.storage.get<RoomMetadata>("metadata");
      if (!room) return json({ error: "Room not found" }, 404);
      return json(publicSnapshot(room));
    }

    return json({ error: "Not found" }, 404);
  }

  private async createRoom(input: InternalRequest): Promise<Response> {
    if (!/^\d{6}$/.test(input.roomId || "") || !validDisplayName(input.displayName)) {
      return json({ error: "Invalid room creation request" }, 400);
    }

    const playerId = crypto.randomUUID();
    const now = Date.now();

    const created = await this.ctx.storage.transaction(async (txn) => {
      const existing = await txn.get<RoomMetadata>("metadata");
      if (existing) return false;

      const metadata: RoomMetadata = {
        roomId: input.roomId!,
        phase: "LOBBY",
        createdAt: now,
        hostId: playerId,
        roundId: 0,
        totalRounds: DEFAULT_ROUNDS,
        timeLimitMs: DEFAULT_TIME_LIMIT_MS,
        members: [newMember(playerId, input.displayName!, "host", now)],
        seenAnswers: []
      };
      await txn.put("metadata", metadata);
      return true;
    });

    if (!created) return json({ error: "Room code already exists" }, 409);
    return json({ roomId: input.roomId, playerId, role: "host" }, 201);
  }

  private async joinRoom(input: InternalRequest): Promise<Response> {
    if (!validDisplayName(input.displayName) ||
        (input.role !== "player" && input.role !== "spectator")) {
      return json({ error: "Invalid join request" }, 400);
    }

    const playerId = crypto.randomUUID();
    const now = Date.now();

    const result = await this.ctx.storage.transaction(async (txn) => {
      const room = await txn.get<RoomMetadata>("metadata");
      if (!room) return { error: "ROOM_NOT_FOUND", status: 404 as const };
      if (room.phase !== "LOBBY") return { error: "ROOM_CLOSED", status: 409 as const };
      if (room.members.length >= MAX_MEMBERS) {
        return { error: "ROOM_FULL", status: 409 as const };
      }

      room.members.push(newMember(playerId, input.displayName!, input.role!, now));
      await txn.put("metadata", room);
      return { playerId, role: input.role, roomId: room.roomId };
    });

    if ("error" in result) return json({ error: result.error }, result.status);
    return json(result, 201);
  }

  private async startGame(input: InternalRequest): Promise<Response> {
    if (!input.playerId) return json({ error: "Missing host identity" }, 400);
    const now = Date.now();

    const result = await this.ctx.storage.transaction(async (txn) => {
      const room = await txn.get<RoomMetadata>("metadata");
      if (!room) return { error: "ROOM_NOT_FOUND", status: 404 as const };
      if (room.hostId !== input.playerId) return { error: "HOST_ONLY", status: 403 as const };
      if (room.phase !== "LOBBY") return { error: "ROOM_NOT_IN_LOBBY", status: 409 as const };
      if (!room.members.some((member) => member.role === "player")) {
        return { error: "NO_PLAYERS", status: 400 as const };
      }

      for (const member of room.members) {
        member.score = 0;
        member.correct = 0;
        member.streak = 0;
        member.answered = false;
      }
      room.roundId = 0;
      room.seenAnswers = [];
      room.phase = "COUNTDOWN";
      room.phaseEndsAt = now + COUNTDOWN_MS;
      await txn.put("metadata", room);
      return { ok: true, phase: room.phase, phaseEndsAt: room.phaseEndsAt };
    });

    if ("error" in result) return json({ error: result.error }, result.status);
    await this.ctx.storage.setAlarm(result.phaseEndsAt);
    return json(result, 200);
  }

  private async submitAnswer(input: InternalRequest): Promise<Response> {
    if (
      !input.playerId ||
      !Number.isInteger(input.roundId) ||
      typeof input.answerId !== "string" ||
      !/^[A-Za-z0-9_-]{1,64}$/.test(input.answerId) ||
      typeof input.answer !== "string" ||
      input.answer.length > 64
    ) return json({ error: "Invalid answer payload" }, 400);

    const submittedAnswer = input.answer.trim().toLowerCase();
    const now = Date.now();
    const result = await this.ctx.storage.transaction(async (txn) => {
      const room = await txn.get<RoomMetadata>("metadata");
      if (!room) return { error: "ROOM_NOT_FOUND", status: 404 as const };
      if (room.phase !== "PLAYING" || !room.currentQuestion || !room.phaseEndsAt || now >= room.phaseEndsAt) {
        return { error: "ROUND_NOT_ACTIVE", status: 409 as const };
      }
      if (room.roundId !== input.roundId) return { error: "WRONG_ROUND", status: 409 as const };

      const member = room.members.find((item) => item.playerId === input.playerId);
      if (!member) return { error: "NOT_A_MEMBER", status: 403 as const };
      if (member.role !== "player") return { error: "READ_ONLY_ROLE", status: 403 as const };

      const dedupKey = room.roundId + ":" + member.playerId + ":" + input.answerId;
      if (room.seenAnswers.includes(dedupKey) || member.answered) {
        return { error: "DUPLICATE_ANSWER", status: 409 as const };
      }

      const expected = KEYWORDS[room.currentQuestion.keyword_id];
      const correct = submittedAnswer === expected.toLowerCase();
      const scored = scoreAnswer(member.streak, correct);
      room.seenAnswers.push(dedupKey);
      member.answered = true;
      member.score += scored.scoreDelta;
      member.correct += scored.correctDelta;
      member.streak = scored.nextStreak;

      const allPlayers = room.members.filter((item) => item.role === "player");
      const onlinePlayers = allPlayers.filter((item) => item.online);
      // During the temporary HTTP bridge, there may be no WebSocket clients yet.
      // Once at least one player is connected, disconnected players do not block the round.
      const activePlayers = onlinePlayers.length > 0 ? onlinePlayers : allPlayers;
      const allAnswered = activePlayers.length > 0 && activePlayers.every((item) => item.answered);
      if (allAnswered) {
        room.phase = "ROUND_END";
        room.phaseEndsAt = now + ROUND_END_MS;
        room.correctAnswer = expected;
      }

      await txn.put("metadata", room);
      return {
        accepted: true,
        correct,
        scoreDelta: scored.scoreDelta,
        score: member.score,
        allAnswered,
        nextAlarmAt: allAnswered ? room.phaseEndsAt : undefined
      };
    });

    if ("error" in result) return json({ error: result.error }, result.status);
    if (result.nextAlarmAt) await this.ctx.storage.setAlarm(result.nextAlarmAt);
    return json({
      accepted: result.accepted,
      correct: result.correct,
      scoreDelta: result.scoreDelta,
      score: result.score
    }, 200);
  }

  async alarm(): Promise<void> {
    const now = Date.now();
    const room = await this.ctx.storage.get<RoomMetadata>("metadata");
    if (!room || !room.phaseEndsAt) return;

    if (room.phase === "COUNTDOWN") {
      beginNextRound(room, now);
    } else if (room.phase === "PLAYING") {
      for (const member of room.members) {
        if (member.role === "player" && !member.answered) member.streak = 0;
      }
      room.phase = "ROUND_END";
      room.phaseEndsAt = now + ROUND_END_MS;
      if (room.currentQuestion) room.correctAnswer = KEYWORDS[room.currentQuestion.keyword_id];
    } else if (room.phase === "ROUND_END") {
      if (room.roundId >= room.totalRounds) {
        room.phase = "FINISHED";
        room.phaseEndsAt = undefined;
      } else {
        beginNextRound(room, now);
      }
    } else {
      return;
    }

    if (room.phase === "FINISHED") {
      await this.ctx.storage.put("metadata", room);
      await this.broadcastSnapshot();
      for (const socket of this.ctx.getWebSockets()) {
        try { socket.close(1000, "Match finished"); } catch { /* already closed */ }
      }
      await this.ctx.storage.deleteAll();
      return;
    }
    await this.ctx.storage.put("metadata", room);
    await this.broadcastSnapshot();
    if (room.phaseEndsAt) await this.ctx.storage.setAlarm(room.phaseEndsAt);
    else await this.ctx.storage.deleteAlarm();
  }

  private async issueWebSocketTicket(input: InternalRequest): Promise<Response> {
    if (!input.playerId) return json({ error: "Missing player identity" }, 400);
    const room = await this.ctx.storage.get<RoomMetadata>("metadata");
    if (!room) return json({ error: "Room not found" }, 404);
    if (room.phase === "FINISHED") return json({ error: "Room has finished" }, 410);
    const member = room.members.find((item) => item.playerId === input.playerId);
    if (!member) return json({ error: "Not a room member" }, 403);

    const ticket = randomTicket();
    const hash = await hashTicket(ticket);
    const expiresAt = Date.now() + 30_000;
    await this.ctx.storage.transaction(async (txn) => {
      const playerTicketKey = "ticket-player:" + member.playerId;
      const previousHash = await txn.get<string>(playerTicketKey);
      if (previousHash) await txn.delete("ticket:" + previousHash);
      await txn.put("ticket:" + hash, {
        playerId: member.playerId,
        role: member.role,
        expiresAt
      } satisfies TicketRecord);
      await txn.put(playerTicketKey, hash);
    });
    return json({ ticket, expiresIn: 30 });
  }

  private async consumeTicket(ticket: string): Promise<TicketRecord | null> {
    if (ticket.length < 32 || ticket.length > 128) return null;
    const key = "ticket:" + await hashTicket(ticket);
    return this.ctx.storage.transaction(async (txn) => {
      const record = await txn.get<TicketRecord>(key);
      if (!record) return null;
      await txn.delete(key);
      const playerTicketKey = "ticket-player:" + record.playerId;
      if (await txn.get<string>(playerTicketKey) === key.slice("ticket:".length)) {
        await txn.delete(playerTicketKey);
      }
      if (record.expiresAt <= Date.now()) return null;
      const room = await txn.get<RoomMetadata>("metadata");
      if (!room || room.phase === "FINISHED") return null;
      const member = room.members.find((item) => item.playerId === record.playerId);
      if (!member || member.role !== record.role) return null;
      return record;
    });
  }

  private async upgradeWebSocket(request: Request, url: URL): Promise<Response> {
    if (request.headers.get("upgrade")?.toLowerCase() !== "websocket") {
      return json({ error: "WebSocket upgrade required" }, 426);
    }
    const ticket = url.searchParams.get("ticket") || "";
    const identity = await this.consumeTicket(ticket);
    if (!identity) return json({ error: "Invalid or expired WebSocket ticket" }, 401);

    const pair = new WebSocketPair();
    const client = pair[0];
    const server = pair[1];
    server.serializeAttachment({
      playerId: identity.playerId,
      role: identity.role
    } satisfies SocketAttachment);
    this.ctx.acceptWebSocket(server, [identity.playerId]);

    const room = await this.ctx.storage.get<RoomMetadata>("metadata");
    if (room) {
      const member = room.members.find((item) => item.playerId === identity.playerId);
      if (member) {
        member.online = true;
        await this.ctx.storage.put("metadata", room);
      }
    }
    // The room-wide broadcast below also delivers the initial snapshot to this socket.
    await this.broadcastSnapshot();
    return new Response(null, { status: 101, webSocket: client });
  }

  private async broadcastSnapshot(): Promise<void> {
    const room = await this.ctx.storage.get<RoomMetadata>("metadata");
    if (!room) return;
    const payload = JSON.stringify({
      type: room.phase === "FINISHED" ? "final_result" : "snapshot",
      data: publicSnapshot(room)
    });
    for (const socket of this.ctx.getWebSockets()) {
      try { socket.send(payload); } catch { /* closed sockets are handled by close/error events */ }
    }
  }

  private async markSocketOffline(socket: WebSocket): Promise<void> {
    const attachment = socket.deserializeAttachment() as SocketAttachment | null;
    if (!attachment?.playerId) return;
    const anotherConnection = this.ctx.getWebSockets(attachment.playerId)
      .some((candidate) => candidate !== socket);
    if (anotherConnection) return;
    const room = await this.ctx.storage.get<RoomMetadata>("metadata");
    if (!room) return;
    const member = room.members.find((item) => item.playerId === attachment.playerId);
    if (member && member.online) {
      member.online = false;
      await this.ctx.storage.put("metadata", room);
      await this.broadcastSnapshot();
    }
  }

  async webSocketMessage(socket: WebSocket, message: string | ArrayBuffer): Promise<void> {
    const attachment = socket.deserializeAttachment() as SocketAttachment | null;
    if (!attachment?.playerId) {
      socket.close(1008, "Missing connection identity");
      return;
    }
    let payload: Record<string, unknown>;
    try {
      const text = typeof message === "string" ? message : new TextDecoder().decode(message);
      const parsed: unknown = JSON.parse(text);
      if (!parsed || typeof parsed !== "object" || Array.isArray(parsed)) throw new Error("invalid");
      payload = parsed as Record<string, unknown>;
    } catch {
      socket.send(JSON.stringify({ type: "error", error: "Invalid message JSON" }));
      return;
    }

    if (payload.type === "ping") {
      socket.send(JSON.stringify({ type: "pong", at: Date.now() }));
      return;
    }
    if (payload.type === "get_snapshot") {
      const room = await this.ctx.storage.get<RoomMetadata>("metadata");
      socket.send(JSON.stringify({ type: "snapshot", data: room ? publicSnapshot(room) : null }));
      return;
    }
    if (payload.type === "rename") {
      const room = await this.ctx.storage.get<RoomMetadata>("metadata");
      if (!room || room.phase !== "LOBBY") {
        socket.send(JSON.stringify({ type: "error", error: "RENAME_NOT_ALLOWED" }));
        return;
      }
      const member = room.members.find((item) => item.playerId === attachment.playerId);
      if (!member) {
        socket.send(JSON.stringify({ type: "error", error: "UNKNOWN_MEMBER" }));
        return;
      }
      const raw = typeof payload.displayName === "string" ? payload.displayName : "";
      const trimmed = raw.trim();
      if (trimmed.length < 1 || trimmed.length > 16 || /[\u0000-\u001f\u007f]/.test(raw)) {
        socket.send(JSON.stringify({ type: "error", error: "displayName must be 1–16 characters" }));
        return;
      }
      if (member.displayName !== trimmed) {
        member.displayName = trimmed;
        await this.ctx.storage.put("metadata", room);
      }
      socket.send(JSON.stringify({ type: "rename_result", display_name: trimmed }));
      await this.broadcastSnapshot();
      return;
    }
    if (payload.type !== "answer" || attachment.role !== "player") {
      socket.send(JSON.stringify({ type: "error", error: "READ_ONLY_OR_UNSUPPORTED" }));
      return;
    }

    const response = await this.submitAnswer({
      playerId: attachment.playerId,
      roundId: payload.roundId as number,
      answerId: payload.answerId as string,
      answer: payload.answer as string
    });
    const result = await response.json() as Record<string, unknown>;
    socket.send(JSON.stringify({
      type: response.ok ? "answer_result" : "error",
      ...result
    }));
    if (response.ok) await this.broadcastSnapshot();
  }

  async webSocketClose(socket: WebSocket, _code: number, _reason: string, _wasClean: boolean): Promise<void> {
    await this.markSocketOffline(socket);
  }

  async webSocketError(socket: WebSocket, _error: unknown): Promise<void> {
    await this.markSocketOffline(socket);
  }
}
