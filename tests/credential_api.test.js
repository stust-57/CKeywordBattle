"use strict";

const test = require("node:test");
const assert = require("node:assert/strict");
const { createCredentialApiServer } = require("../server/credential_api");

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

test("room creation allocates an unguessable room and issues host credentials", async () => {
  const rooms = new Map();
  const manager = fakeManager();
  await withServer({ credentialManager: manager, rooms, createRoom: id => rooms.set(id, { roomId: id }), mqttHost: "mqtt.example.test", mqttWsPort: 8443, mqttWsTls: true }, async base => {
    const response = await fetch(base + "/api/rooms", { method: "POST", headers: { "content-type": "application/json" }, body: "{}" });
    const data = await response.json();
    assert.equal(response.status, 201);
    assert.match(data.roomId, /^[A-Z2-9]{12}$/);
    assert.equal(data.role, "player");
    assert.equal(data.mqtt.password, "temporary-secret");
    assert.equal(data.mqtt.host, "mqtt.example.test");
    assert.equal(data.mqtt.port, 8443);
    assert.equal(data.mqtt.tls, true);
    assert.ok(rooms.has(data.roomId));
    assert.equal(manager.issued.length, 1);
  });
});

test("join endpoint issues player or spectator credentials only for an existing room", async () => {
  const rooms = new Map([["ROOM12", { roomId: "ROOM12" }]]);
  const manager = fakeManager();
  await withServer({ credentialManager: manager, rooms, createRoom: id => rooms.set(id, { roomId: id }) }, async base => {
    const response = await fetch(base + "/api/rooms/ROOM12/join", {
      method: "POST", headers: { "content-type": "application/json" }, body: JSON.stringify({ role: "spectator" })
    });
    const data = await response.json();
    assert.equal(response.status, 200);
    assert.equal(data.role, "spectator");
    assert.equal(manager.issued[0].role, "spectator");
    const invalidRole = await fetch(base + "/api/rooms/ROOM12/join", {
      method: "POST", headers: { "content-type": "application/json" }, body: JSON.stringify({ role: "admin" })
    });
    assert.equal(invalidRole.status, 400);
  });
});

test("join endpoint rejects unknown rooms and API rejects disallowed origins", async () => {
  const rooms = new Map();
  const manager = fakeManager();
  await withServer({ credentialManager: manager, rooms, createRoom: id => rooms.set(id, { roomId: id }), webOrigin: "https://app.example" }, async base => {
    const unknown = await fetch(base + "/api/rooms/ROOM12/join", { method: "POST", headers: { "content-type": "application/json" }, body: "{}" });
    assert.equal(unknown.status, 404);
    const forbidden = await fetch(base + "/api/rooms", { method: "POST", headers: { origin: "https://evil.example", "content-type": "application/json" }, body: "{}" });
    assert.equal(forbidden.status, 403);
    const preflight = await fetch(base + "/api/rooms", { method: "OPTIONS", headers: { origin: "https://app.example", "access-control-request-method": "POST" } });
    assert.equal(preflight.status, 204);
    assert.equal(preflight.headers.get("access-control-allow-origin"), "https://app.example");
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
