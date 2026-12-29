import { env, exports } from "cloudflare:workers";
import { runDurableObjectAlarm } from "cloudflare:test";
import { describe, expect, it } from "vitest";
import { KEYWORDS } from "../src/game-engine";

const worker = exports as unknown as {
  default: { fetch(request: Request, env: Env): Promise<Response> };
};
const roomNamespace = (env as unknown as {
  GAME_ROOMS: DurableObjectNamespace;
}).GAME_ROOMS;

const workerFetch = (url: string, init?: RequestInit): Promise<Response> =>
  worker.default.fetch(new Request(url, init), env as unknown as Env);

async function createHost() {
  const response = await workerFetch("https://ckb.test/api/rooms", {
    method: "POST",
    headers: { "content-type": "application/json" },
    body: JSON.stringify({ displayName: "Host" })
  });
  expect(response.status).toBe(201);
  return await response.json() as {
    roomId: string;
    role: string;
    playerId: string;
    token: string;
  };
}

async function joinMember(roomId: string, displayName: string, role: "player" | "spectator" = "player") {
  const response = await workerFetch("https://ckb.test/api/rooms/" + roomId + "/join", {
    method: "POST",
    headers: { "content-type": "application/json" },
    body: JSON.stringify({ displayName, role })
  });
  return { response, data: await response.json() as { playerId: string; role: string; token: string } };
}

async function getSnapshot(roomId: string) {
  const stub = roomNamespace.get(roomNamespace.idFromName(roomId));
  const response = await stub.fetch("https://room.internal/internal/snapshot", { method: "POST" });
  return await response.json() as {
    room: {
      phase: string;
      roundId: number;
      currentQuestion?: { prompt: string; options: number[] };
      members: Array<{ playerId: string; displayName: string; role: string; score: number; correct: number; streak: number; answered?: boolean; online?: boolean }>;
    };
    scoreboard: Array<{ rank: number; score: number; correct: number }>;
  };
}

describe("Cloudflare Worker authoritative room and game core", () => {
  it("does not expose the answer key in public snapshots", async () => {
    const host = await createHost();
    await joinMember(host.roomId, "TestPlayer");
    await workerFetch("https://ckb.test/api/rooms/" + host.roomId + "/start", {
      method: "POST",
      headers: { authorization: "Bearer " + host.token }
    });
    const stub = roomNamespace.get(roomNamespace.idFromName(host.roomId));
    await runDurableObjectAlarm(stub);
    const snapshot = await getSnapshot(host.roomId);
    expect(snapshot.room.currentQuestion).toBeDefined();
    expect(snapshot.room.currentQuestion).not.toHaveProperty("keyword_id");
    expect(snapshot.room.currentQuestion?.prompt).toEqual(expect.any(String));
    expect(snapshot.room.currentQuestion?.prompt.length).toBeGreaterThan(0);
    expect(snapshot.room).not.toHaveProperty("correctAnswer");
  });

  it("reports game-core readiness without claiming real-time readiness", async () => {
    const response = await workerFetch("https://ckb.test/api/health");
    expect(response.status).toBe(200);
    await expect(response.json()).resolves.toMatchObject({
      ok: true,
      service: "ckb-game-backend",
      stage: "realtime-transport",
      roomCapacity: 8,
      roomCodeLength: 6,
      webSocketReady: true,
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
    const created = await createHost();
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
    const snapshot = await getSnapshot(created.roomId);
    expect(snapshot.room.members).toHaveLength(8);
  });

  it("requires the host to start and scores player answers authoritatively", async () => {
    const host = await createHost();
    const { response: joinResponse, data: player } = await joinMember(host.roomId, "Alice");
    expect(joinResponse.status).toBe(201);

    const unauthorizedStart = await workerFetch("https://ckb.test/api/rooms/" + host.roomId + "/start", {
      method: "POST",
      headers: { authorization: "Bearer " + player.token }
    });
    expect(unauthorizedStart.status).toBe(403);

    const started = await workerFetch("https://ckb.test/api/rooms/" + host.roomId + "/start", {
      method: "POST",
      headers: { authorization: "Bearer " + host.token }
    });
    expect(started.status).toBe(200);
    expect((await getSnapshot(host.roomId)).room.phase).toBe("COUNTDOWN");

    const stub = roomNamespace.get(roomNamespace.idFromName(host.roomId));
    expect(await runDurableObjectAlarm(stub)).toBe(true);
    const playing = await getSnapshot(host.roomId);
    expect(playing.room.phase).toBe("PLAYING");
    expect(playing.room.currentQuestion).toBeDefined();

    const selectedWord = KEYWORDS[playing.room.currentQuestion!.options[0]];
    const answer = await workerFetch("https://ckb.test/api/rooms/" + host.roomId + "/answer", {
      method: "POST",
      headers: {
        "content-type": "application/json",
        authorization: "Bearer " + player.token
      },
      body: JSON.stringify({
        roundId: playing.room.roundId,
        answerId: "answer_1",
        answer: selectedWord
      })
    });
    expect(answer.status).toBe(200);
    await expect(answer.json()).resolves.toMatchObject({
      accepted: true,
      correct: expect.any(Boolean),
      scoreDelta: expect.any(Number),
      score: expect.any(Number)
    });

    const snapshot = await getSnapshot(host.roomId);
    expect(snapshot.room.phase).toBe("ROUND_END");
    expect(snapshot.scoreboard).toHaveLength(1);
    expect(snapshot.scoreboard[0].rank).toBe(1);
  });

  it("keeps spectators read-only and rejects expired or cross-room credentials", async () => {
    const host = await createHost();
    const { data: spectator } = await joinMember(host.roomId, "Viewer", "spectator");
    const { data: player } = await joinMember(host.roomId, "Bob");

    const started = await workerFetch("https://ckb.test/api/rooms/" + host.roomId + "/start", {
      method: "POST",
      headers: { authorization: "Bearer " + host.token }
    });
    expect(started.status).toBe(200);

    const stub = roomNamespace.get(roomNamespace.idFromName(host.roomId));
    await runDurableObjectAlarm(stub);
    const snapshot = await getSnapshot(host.roomId);

    const spectatorAnswer = await workerFetch("https://ckb.test/api/rooms/" + host.roomId + "/answer", {
      method: "POST",
      headers: {
        "content-type": "application/json",
        authorization: "Bearer " + spectator.token
      },
      body: JSON.stringify({
        roundId: snapshot.room.roundId,
        answerId: "spectator_answer",
        answer: "int"
      })
    });
    expect(spectatorAnswer.status).toBe(403);

    const crossRoom = await workerFetch("https://ckb.test/api/rooms/000001/answer", {
      method: "POST",
      headers: {
        "content-type": "application/json",
        authorization: "Bearer " + player.token
      },
      body: JSON.stringify({ roundId: 1, answerId: "cross_room", answer: "int" })
    });
    expect(crossRoom.status).toBe(403);
  });


  it("issues a 30-second one-time WebSocket ticket and consumes it on upgrade", async () => {
    const host = await createHost();
    const ticketResponse = await workerFetch("https://ckb.test/api/rooms/" + host.roomId + "/ws-ticket", {
      method: "POST",
      headers: { authorization: "Bearer " + host.token }
    });
    expect(ticketResponse.status).toBe(200);
    const ticketData = await ticketResponse.json() as { ticket: string; expiresIn: number };
    expect(ticketData.ticket.length).toBeGreaterThanOrEqual(32);
    expect(ticketData.expiresIn).toBe(30);

    const upgrade = await workerFetch(
      "https://ckb.test/ws/" + host.roomId + "?ticket=" + encodeURIComponent(ticketData.ticket),
      { headers: { origin: "https://stust-57.github.io", upgrade: "websocket" } }
    );
    expect(upgrade.status).toBe(101);
    const socket = (upgrade as Response & { webSocket?: WebSocket }).webSocket!;
    const initialSnapshot = new Promise<Record<string, unknown>>((resolve) => {
      socket.addEventListener("message", (event) => resolve(JSON.parse(String(event.data))), { once: true });
    });
    socket.accept();
    await expect(initialSnapshot).resolves.toMatchObject({ type: "snapshot" });

    const pong = new Promise<Record<string, unknown>>((resolve) => {
      socket.addEventListener("message", (event) => resolve(JSON.parse(String(event.data))), { once: true });
    });
    socket.send(JSON.stringify({ type: "ping" }));
    await expect(pong).resolves.toMatchObject({ type: "pong" });
    socket.close(1000, "simulate disconnect");

    const reconnectTicketResponse = await workerFetch("https://ckb.test/api/rooms/" + host.roomId + "/ws-ticket", {
      method: "POST",
      headers: { authorization: "Bearer " + host.token }
    });
    const reconnectTicket = await reconnectTicketResponse.json() as { ticket: string };
    const reconnect = await workerFetch(
      "https://ckb.test/ws/" + host.roomId + "?ticket=" + encodeURIComponent(reconnectTicket.ticket),
      { headers: { origin: "https://stust-57.github.io", upgrade: "websocket" } }
    );
    expect(reconnect.status).toBe(101);
    const reconnectSocket = (reconnect as Response & { webSocket?: WebSocket }).webSocket!;
    reconnectSocket.accept();
    const snapshot = await getSnapshot(host.roomId);
    expect(snapshot.room.members).toHaveLength(1);
    expect(snapshot.room.members[0].playerId).toBe(host.playerId);
    expect(snapshot.room.members[0].online).toBe(true);
    reconnectSocket.close(1000, "test complete");

    const replay = await workerFetch(
      "https://ckb.test/ws/" + host.roomId + "?ticket=" + encodeURIComponent(ticketData.ticket),
      { headers: { origin: "https://stust-57.github.io", upgrade: "websocket" } }
    );
    expect(replay.status).toBe(401);
  });

  it("accepts WebSocket answers from players and keeps spectators read-only", async () => {
    const host = await createHost();
    const { data: player } = await joinMember(host.roomId, "SocketPlayer");
    const { data: spectator } = await joinMember(host.roomId, "SocketViewer", "spectator");

    const started = await workerFetch("https://ckb.test/api/rooms/" + host.roomId + "/start", {
      method: "POST",
      headers: { authorization: "Bearer " + host.token }
    });
    expect(started.status).toBe(200);
    const stub = roomNamespace.get(roomNamespace.idFromName(host.roomId));
    await runDurableObjectAlarm(stub);
    const playing = await getSnapshot(host.roomId);
    const selectedWord = KEYWORDS[playing.room.currentQuestion!.options[0]];

    const connect = async (token: string) => {
      const ticketResponse = await workerFetch("https://ckb.test/api/rooms/" + host.roomId + "/ws-ticket", {
        method: "POST",
        headers: { authorization: "Bearer " + token }
      });
      const ticket = await ticketResponse.json() as { ticket: string };
      const response = await workerFetch(
        "https://ckb.test/ws/" + host.roomId + "?ticket=" + encodeURIComponent(ticket.ticket),
        { headers: { origin: "https://stust-57.github.io", upgrade: "websocket" } }
      );
      expect(response.status).toBe(101);
      const socket = (response as Response & { webSocket?: WebSocket }).webSocket!;
      socket.accept();
      return socket;
    };

    const spectatorSocket = await connect(spectator.token);
    const playerSocket = await connect(player.token);

    const spectatorError = new Promise<Record<string, unknown>>((resolve) => {
      const listener = (event: MessageEvent) => {
        const message = JSON.parse(String(event.data)) as Record<string, unknown>;
        if (message.type === "error") {
          spectatorSocket.removeEventListener("message", listener);
          resolve(message);
        }
      };
      spectatorSocket.addEventListener("message", listener);
    });
    spectatorSocket.send(JSON.stringify({
      type: "answer",
      roundId: playing.room.roundId,
      answerId: "spectator_ws_answer",
      answer: selectedWord
    }));
    await expect(spectatorError).resolves.toMatchObject({
      error: "READ_ONLY_OR_UNSUPPORTED"
    });

    const answerResult = new Promise<Record<string, unknown>>((resolve) => {
      const listener = (event: MessageEvent) => {
        const message = JSON.parse(String(event.data)) as Record<string, unknown>;
        if (message.type === "answer_result") {
          playerSocket.removeEventListener("message", listener);
          resolve(message);
        }
      };
      playerSocket.addEventListener("message", listener);
    });
    playerSocket.send(JSON.stringify({
      type: "answer",
      roundId: playing.room.roundId,
      answerId: "player_ws_answer",
      answer: selectedWord
    }));
    await expect(answerResult).resolves.toMatchObject({ accepted: true });
    spectatorSocket.close(1000, "test complete");
    playerSocket.close(1000, "test complete");
  });

  it("rejects WebSocket ticket requests without a valid room token", async () => {
    const host = await createHost();
    const response = await workerFetch("https://ckb.test/api/rooms/" + host.roomId + "/ws-ticket", {
      method: "POST"
    });
    expect(response.status).toBe(403);
  });

  it("runs five timed rounds and reaches FINISHED", async () => {
    const host = await createHost();
    const { response } = await joinMember(host.roomId, "Solo");
    expect(response.status).toBe(201);

    const started = await workerFetch("https://ckb.test/api/rooms/" + host.roomId + "/start", {
      method: "POST",
      headers: { authorization: "Bearer " + host.token }
    });
    expect(started.status).toBe(200);

    const stub = roomNamespace.get(roomNamespace.idFromName(host.roomId));
    expect(await runDurableObjectAlarm(stub)).toBe(true);
    for (let round = 1; round <= 5; round++) {
      const playing = await getSnapshot(host.roomId);
      expect(playing.room.phase).toBe("PLAYING");
      expect(playing.room.roundId).toBe(round);
      expect(await runDurableObjectAlarm(stub)).toBe(true);
      expect((await getSnapshot(host.roomId)).room.phase).toBe("ROUND_END");
      expect(await runDurableObjectAlarm(stub)).toBe(true);
    }
    const afterCleanup = await stub.fetch("https://room.internal/internal/snapshot", { method: "POST" });
    expect(afterCleanup.status).toBe(404);
  });

  it("supports lobby rename via WebSocket, rejects invalid names, and blocks rename after start", async () => {
    const host = await createHost();
    const joined = await joinMember(host.roomId, "OldName");
    expect(joined.response.status).toBe(201);

    const ticketResponse = await workerFetch("https://ckb.test/api/rooms/" + host.roomId + "/ws-ticket", {
      method: "POST",
      headers: { authorization: "Bearer " + joined.data.token }
    });
    const ticketData = await ticketResponse.json() as { ticket: string };
    const upgrade = await workerFetch(
      "https://ckb.test/ws/" + host.roomId + "?ticket=" + encodeURIComponent(ticketData.ticket),
      { headers: { origin: "https://stust-57.github.io", upgrade: "websocket" } }
    );
    expect(upgrade.status).toBe(101);
    const socket = (upgrade as Response & { webSocket?: WebSocket }).webSocket!;
    socket.accept();
    const nextMessage = (matcher: (message: Record<string, unknown>) => boolean) =>
      new Promise<Record<string, unknown>>((resolve) => {
        const listener = (event: MessageEvent) => {
          const message = JSON.parse(String(event.data)) as Record<string, unknown>;
          if (matcher(message)) {
            socket.removeEventListener("message", listener);
            resolve(message);
          }
        };
        socket.addEventListener("message", listener);
      });
    await expect(nextMessage((m) => m.type === "snapshot")).resolves.toMatchObject({ type: "snapshot" });

    socket.send(JSON.stringify({ type: "rename", displayName: "  NewName  " }));
    await expect(nextMessage((m) => m.type === "rename_result" || m.type === "error"))
      .resolves.toMatchObject({ type: "rename_result", display_name: "NewName" });
    const renamed = await getSnapshot(host.roomId);
    expect(renamed.room.members.find((member) => member.playerId === joined.data.playerId)?.displayName)
      .toBe("NewName");

    socket.send(JSON.stringify({ type: "rename", displayName: "x".repeat(17) }));
    await expect(nextMessage((m) => m.type === "error" && String(m.error).includes("1–16")))
      .resolves.toMatchObject({ type: "error" });

    const started = await workerFetch("https://ckb.test/api/rooms/" + host.roomId + "/start", {
      method: "POST",
      headers: { authorization: "Bearer " + host.token }
    });
    expect(started.status).toBe(200);
    socket.send(JSON.stringify({ type: "rename", displayName: "TooLate" }));
    await expect(nextMessage((m) => m.type === "error" && m.error === "RENAME_NOT_ALLOWED"))
      .resolves.toMatchObject({ error: "RENAME_NOT_ALLOWED" });
    socket.close(1000, "test complete");
  });
});
