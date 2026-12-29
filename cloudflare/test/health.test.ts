import { env, exports } from "cloudflare:workers";
import { describe, expect, it } from "vitest";

const worker = exports as unknown as {
  default: { fetch(request: Request): Promise<Response> };
};
const roomNamespace = (env as unknown as {
  GAME_ROOMS: DurableObjectNamespace;
}).GAME_ROOMS;

const workerFetch = (url: string, init?: RequestInit): Promise<Response> =>
  worker.default.fetch(new Request(url, init));

describe("Cloudflare Worker room management", () => {
  it("reports room-management readiness without claiming gameplay readiness", async () => {
    const response = await workerFetch("https://ckb.test/api/health");
    expect(response.status).toBe(200);
    await expect(response.json()).resolves.toMatchObject({
      ok: true,
      service: "ckb-game-backend",
      stage: "room-management",
      roomCapacity: 8,
      roomCodeLength: 6,
      multiplayerReady: false
    });
  });

  it("rejects cross-origin browser requests", async () => {
    const response = await workerFetch("https://ckb.test/api/health", {
      headers: { origin: "https://attacker.example" }
    });
    expect(response.status).toBe(403);
  });

  it("validates six-digit room codes", async () => {
    const response = await workerFetch("https://ckb.test/api/rooms/not-a-code/join", {
      method: "POST",
      headers: { "content-type": "application/json" },
      body: JSON.stringify({ displayName: "Guest" })
    });
    expect(response.status).toBe(400);
  });

  it("creates a host token and atomically caps concurrent members at eight", async () => {
    const createdResponse = await workerFetch("https://ckb.test/api/rooms", {
      method: "POST",
      headers: { "content-type": "application/json" },
      body: JSON.stringify({ displayName: "Host" })
    });
    expect(createdResponse.status).toBe(201);
    const created = await createdResponse.json() as {
      roomId: string;
      role: string;
      token: string;
    };
    expect(created.roomId).toMatch(/^\d{6}$/);
    expect(created.role).toBe("host");
    expect(created.token.split(".")).toHaveLength(2);

    const attempts: Response[] = await Promise.all(
      Array.from({ length: 12 }, (_, index) =>
        workerFetch("https://ckb.test/api/rooms/" + created.roomId + "/join", {
          method: "POST",
          headers: { "content-type": "application/json" },
          body: JSON.stringify({
            displayName: "Player" + index,
            role: index % 3 === 0 ? "spectator" : "player"
          })
        })
      )
    );

    expect(attempts.filter((response) => response.status === 201)).toHaveLength(7);
    expect(attempts.filter((response) => response.status === 409)).toHaveLength(5);

    const stub = roomNamespace.get(roomNamespace.idFromName(created.roomId));
    const snapshot = await stub.fetch("https://room.internal/internal/snapshot", {
      method: "POST"
    });
    const payload = await snapshot.json() as { room: { members: unknown[] } };
    expect(payload.room.members).toHaveLength(8);
  });

  it("rejects joins for a room that does not exist", async () => {
    const stub = roomNamespace.get(roomNamespace.idFromName("000001"));
    const response = await stub.fetch("https://room.internal/internal/join", {
      method: "POST",
      headers: { "content-type": "application/json" },
      body: JSON.stringify({ displayName: "Guest", role: "player" })
    });
    expect(response.status).toBe(404);
  });
});
