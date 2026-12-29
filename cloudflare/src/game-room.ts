import { DurableObject } from "cloudflare:workers";
import { buildRanking, KEYWORDS, makeChoiceQuestion, scoreAnswer } from "./game-engine";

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
    answered: false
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

    if (request.method !== "POST") return json({ error: "Method not allowed" }, 405);

    if (url.pathname === "/internal/create") {
      return this.createRoom(await request.json<InternalRequest>());
    }
    if (url.pathname === "/internal/join") {
      return this.joinRoom(await request.json<InternalRequest>());
    }
    if (url.pathname === "/internal/start") {
      return this.startGame(await request.json<InternalRequest>());
    }
    if (url.pathname === "/internal/answer") {
      return this.submitAnswer(await request.json<InternalRequest>());
    }
    if (url.pathname === "/internal/snapshot") {
      const room = await this.ctx.storage.get<RoomMetadata>("metadata");
      if (!room) return json({ error: "Room not found" }, 404);
      return json({
        room,
        scoreboard: buildRanking(room.members.filter((member) => member.role === "player"))
      });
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

      const activePlayers = room.members.filter((item) => item.role === "player");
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

    if (now < room.phaseEndsAt) {
      await this.ctx.storage.setAlarm(room.phaseEndsAt);
      return;
    }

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

    await this.ctx.storage.put("metadata", room);
    if (room.phaseEndsAt) await this.ctx.storage.setAlarm(room.phaseEndsAt);
    else await this.ctx.storage.deleteAlarm();
  }

  // Hibernatable WebSocket handlers are implemented in the real-time transport stage.
  webSocketMessage(_socket: WebSocket, _message: string | ArrayBuffer): void {}
  webSocketClose(_socket: WebSocket, _code: number, _reason: string, _wasClean: boolean): void {}
  webSocketError(_socket: WebSocket, _error: unknown): void {}
}
