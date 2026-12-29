import { DurableObject } from "cloudflare:workers";

export type RoomRole = "host" | "player" | "spectator";
export type RoomPhase = "LOBBY" | "COUNTDOWN" | "PLAYING" | "FINISHED";

export interface RoomMember {
  playerId: string;
  displayName: string;
  role: RoomRole;
  joinedAt: number;
}

export interface RoomMetadata {
  roomId: string;
  phase: RoomPhase;
  createdAt: number;
  members: RoomMember[];
}

export interface GameRoomEnv {}

interface InternalRequest {
  roomId?: string;
  displayName?: string;
  role?: "player" | "spectator";
}

const MAX_MEMBERS = 8;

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

    if (url.pathname === "/internal/snapshot") {
      const room = await this.ctx.storage.get<RoomMetadata>("metadata");
      return room ? json({ room }) : json({ error: "Room not found" }, 404);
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
        members: [{
          playerId,
          displayName: input.displayName!.trim(),
          role: "host",
          joinedAt: now
        }]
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

      room.members.push({
        playerId,
        displayName: input.displayName!.trim(),
        role: input.role!,
        joinedAt: now
      });
      await txn.put("metadata", room);
      return { playerId, role: input.role, roomId: room.roomId };
    });

    if ("error" in result) return json({ error: result.error }, result.status);
    return json(result, 201);
  }

  // WebSocket Hibernation API handlers are added with the gameplay protocol.
  webSocketMessage(_socket: WebSocket, _message: string | ArrayBuffer): void {}
  webSocketClose(_socket: WebSocket, _code: number, _reason: string, _wasClean: boolean): void {}
  webSocketError(_socket: WebSocket, _error: unknown): void {}
}
