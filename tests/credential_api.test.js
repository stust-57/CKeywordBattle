"use strict";

const test = require("node:test");
const assert = require("node:assert/strict");
const { createCredentialApiServer, randomRoomCode } = require("../server/credential_api");

async function withServer(options, run) {
  const server = createCredentialApiServer(options);
  await new Promise(resolve => server.listen(0, "127.0.0.1", resolve));
  const address = server.address();
  try { await run(`http://127.0.0.1:${address.port}`); }
  finally { await new Promise(resolve => server.close(resolve)); }
}

function fakeManager() {
  const issued = [];
  return {
    issued,
    async issueCredentials(input) {
      issued.push(input);
      return {
        username: `ckb_${input.roomId}_${input.playerId}`,
        password: "temporary-secret",
        clientId: `ckb_${input.playerId}`,
        expiresAt: Date.now() + 60000
      };
    }
  };
}

test("room code generator always returns a six-digit numeric code", () => {
  for (let i = 0; i < 1000; i++) assert.match(randomRoomCode(), /^\d{6}$/);
});

test("room creation allocates a six-digit room code and issues host credentials", async () => {
  const rooms = new Map();
  const manager = fakeManager();
  await withServer({ credentialManager: manager, rooms, createRoom: id => rooms.set(id, { roomId: id, phase: 0, players: new Map() }), mqttHost: "mqtt.example.test", mqttWsPort: 8443, mqttWsTls: true }, async base => {
    const response = await fetch(base + "/api/rooms", { method: "POST", headers: { "content-type": "application/json" }, body: JSON.stringify({ role: "host" }) });
    const data = await response.json();
    assert.equal(response.status, 201);
    assert.match(data.roomId, /^\d{6}$/);
    assert.equal(data.role, "host");
    assert.equal(data.mqtt.password, "temporary-secret");
    assert.equal(data.mqtt.host, "mqtt.example.test");
    assert.equal(data.mqtt.port, 8443);
    assert.equal(data.mqtt.tls, true);
    assert.ok(rooms.has(data.roomId));
    assert.ok(rooms.get(data.roomId).joinReservations.has(data.playerId));
    assert.equal(manager.issued.length, 1);
  });
});

test("join endpoint issues player or spectator credentials only for an existing six-digit room", async () => {
  const rooms = new Map([["583921", { roomId: "583921", phase: 0, players: new Map() }]]);
  const manager = fakeManager();
  await withServer({ credentialManager: manager, rooms, createRoom: id => rooms.set(id, { roomId: id }) }, async base => {
    const response = await fetch(base + "/api/rooms/583921/join", {
      method: "POST", headers: { "content-type": "application/json" }, body: JSON.stringify({ role: "spectator" })
    });
    const data = await response.json();
    assert.equal(response.status, 200);
    assert.equal(data.roomId, "583921");
    assert.equal(data.role, "spectator");
    assert.equal(manager.issued[0].role, "spectator");
    const invalidRole = await fetch(base + "/api/rooms/583921/join", {
      method: "POST", headers: { "content-type": "application/json" }, body: JSON.stringify({ role: "admin" })
    });
    assert.equal(invalidRole.status, 400);
  });
});

test("join endpoint rejects unknown rooms and non-six-digit codes", async () => {
  const rooms = new Map();
  const manager = fakeManager();
  await withServer({ credentialManager: manager, rooms, createRoom: id => rooms.set(id, { roomId: id }), webOrigin: "https://app.example" }, async base => {
    const unknown = await fetch(base + "/api/rooms/123456/join", { method: "POST", headers: { "content-type": "application/json" }, body: "{}" });
    assert.equal(unknown.status, 404);
    const malformed = await fetch(base + "/api/rooms/ROOM12/join", { method: "POST", headers: { "content-type": "application/json" }, body: "{}" });
    assert.equal(malformed.status, 404);
    const forbidden = await fetch(base + "/api/rooms", { method: "POST", headers: { origin: "https://evil.example", "content-type": "application/json" }, body: "{}" });
    assert.equal(forbidden.status, 403);
    const preflight = await fetch(base + "/api/rooms", { method: "OPTIONS", headers: { origin: "https://app.example", "access-control-request-method": "POST" } });
    assert.equal(preflight.status, 204);
    assert.equal(preflight.headers.get("access-control-allow-origin"), "https://app.example");
  });
});

test("room rejects a ninth member, including spectators", async () => {
  const players = new Map();
  for (let i = 0; i < 8; i++) players.set(`p${i}`, { role: 0, online: true });
  const rooms = new Map([["583921", { roomId: "583921", phase: 0, players }]]);
  const manager = fakeManager();
  await withServer({ credentialManager: manager, rooms, createRoom: id => rooms.set(id, { roomId: id }) }, async base => {
    const denied = await fetch(base + "/api/rooms/583921/join", { method: "POST", headers: { "content-type": "application/json" }, body: "{}" });
    assert.equal(denied.status, 409);
    assert.match((await denied.json()).error, /最多 8/);
    const spectator = await fetch(base + "/api/rooms/583921/join", { method: "POST", headers: { "content-type": "application/json" }, body: JSON.stringify({ role: "spectator" }) });
    assert.equal(spectator.status, 409);
  });
});

test("concurrent joins reserve slots before asynchronous credential issuance", async () => {
  const rooms = new Map([["583921", { roomId: "583921", phase: 0, players: new Map() }]]);
  let issued = 0;
  const manager = { async issueCredentials(input) {
    issued++;
    await new Promise(resolve => setTimeout(resolve, 15));
    return { username: "u" + issued, password: "p", clientId: "c", expiresAt: Date.now() + 60000 };
  }};
  await withServer({ credentialManager: manager, rooms, createRoom: id => rooms.set(id, { roomId: id }) }, async base => {
    const requests = Array.from({ length: 9 }, () => fetch(base + "/api/rooms/583921/join", {
      method: "POST", headers: { "content-type": "application/json" }, body: "{}"
    }));
    const responses = await Promise.all(requests);
    assert.equal(responses.filter(x => x.status === 200).length, 8);
    assert.equal(responses.filter(x => x.status === 409).length, 1);
  });
});

test("join is rejected after the room leaves the lobby phase", async () => {
  const rooms = new Map([["583921", { roomId: "583921", phase: 2, players: new Map() }]]);
  await withServer({ credentialManager: fakeManager(), rooms, createRoom: id => rooms.set(id, { roomId: id }) }, async base => {
    const response = await fetch(base + "/api/rooms/583921/join", { method: "POST", headers: { "content-type": "application/json" }, body: "{}" });
    assert.equal(response.status, 409);
  });
});


test("host occupies one of the eight room slots", async () => {
  const rooms = new Map();
  const manager = fakeManager();
  await withServer({ credentialManager: manager, rooms, createRoom: id => rooms.set(id, { roomId: id, phase: 0, players: new Map() }) }, async base => {
    const created = await fetch(base + "/api/rooms", {
      method: "POST", headers: { "content-type": "application/json" }, body: JSON.stringify({ role: "host" })
    });
    const host = await created.json();
    const joins = await Promise.all(Array.from({ length: 8 }, () => fetch(base + `/api/rooms/${host.roomId}/join`, {
      method: "POST", headers: { "content-type": "application/json" }, body: "{}"
    })));
    assert.equal(joins.filter(x => x.status === 200).length, 7);
    assert.equal(joins.filter(x => x.status === 409).length, 1);
  });
});

test("oversized and malformed request bodies are rejected", async () => {
  const rooms = new Map();
  const manager = fakeManager();
  await withServer({ credentialManager: manager, rooms, createRoom: id => rooms.set(id, { roomId: id }), maxBodyBytes: 8 }, async base => {
    const large = await fetch(base + "/api/rooms", { method: "POST", headers: { "content-type": "application/json" }, body: "{\"long\":\"payload\"}" });
    assert.equal(large.status, 413);
    const malformed = await fetch(base + "/api/rooms", { method: "POST", headers: { "content-type": "application/json" }, body: "not-json" });
    assert.equal(malformed.status, 400);
  });
});
