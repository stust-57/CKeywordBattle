"use strict";

const test = require("node:test");
const assert = require("node:assert/strict");
const { EventEmitter } = require("node:events");
const {
  CONTROL_TOPIC, RESPONSE_TOPIC, createDynamicSecurityManager, makeRoleAcl
} = require("../server/dynamic_security");

function fakeMqtt() {
  const client = new EventEmitter();
  client.subscriptions = [];
  client.published = [];
  client.subscribe = (topic, options, callback) => {
    client.subscriptions.push({ topic, options });
    callback(null);
  };
  client.publish = (topic, payload, options, callback) => {
    const parsed = JSON.parse(payload);
    client.published.push({ topic, payload: parsed, options });
    const command = parsed.commands[0];
    queueMicrotask(() => client.emit("message", RESPONSE_TOPIC, Buffer.from(JSON.stringify({
      responses: [{ command: command.command, data: {} }]
    }))));
    if (callback) callback(null);
  };
  client.end = () => {};
  return {
    client,
    connect(url, options) {
      client.connection = { url, options };
      queueMicrotask(() => client.emit("connect"));
      return client;
    }
  };
}

const managerFor = (fake, extra = {}) => createDynamicSecurityManager({
  mqtt: fake, url: "mqtts://broker.example:8883", username: "dynsec-admin",
  password: "server-secret", credentialTtlMs: 60_000, ...extra
});

test("player and spectator ACLs are restricted to the same room and own write topics", () => {
  const player = makeRoleAcl("ROOM12", "p_abc", "player");
  const spectator = makeRoleAcl("ROOM12", "s_abc", "spectator");
  assert.ok(player.some(x => x.acltype === "publishClientSend" && x.topic.endsWith("/p_abc/answer")));
  assert.ok(spectator.some(x => x.acltype === "publishClientSend" && x.topic.endsWith("/s_abc/presence")));
  assert.ok(!spectator.some(x => x.topic.endsWith("/s_abc/answer")));
  assert.ok(!player.some(x => x.topic === "ckb/v1/rooms/ROOM12/#"));
  assert.ok(player.every(x => x.topic.startsWith("ckb/v1/rooms/ROOM12/")), "player ACL must never escape its room");
  assert.ok(spectator.every(x => x.topic.startsWith("ckb/v1/rooms/ROOM12/")), "spectator ACL must never escape its room");
  assert.ok(player.some(x => x.acltype === "subscribePattern" && x.topic.endsWith("/players/+/presence")));
});

test("temporary credentials create a role and client and return an independent secret", async () => {
  const fake = fakeMqtt();
  const manager = managerFor(fake);
  const issued = await manager.issueCredentials({ roomId: "ROOM12", playerId: "p_abc", role: "player" });
  assert.equal(fake.client.subscriptions[0].topic, RESPONSE_TOPIC);
  assert.equal(fake.client.published[0].topic, CONTROL_TOPIC);
  assert.equal(fake.client.published[0].payload.commands[0].command, "createRole");
  assert.equal(fake.client.published[1].payload.commands[0].command, "createClient");
  assert.equal(issued.username, "ckb_ROOM12_p_abc");
  assert.equal(issued.clientId, "ckb_p_abc");
  assert.ok(issued.password.length >= 40);
  assert.notEqual(issued.password, "server-secret");
  assert.ok(issued.expiresAt > Date.now());
  await manager.close();
});

test("failed client creation rolls back its temporary role", async () => {
  const fake = fakeMqtt();
  fake.client.publish = (topic, payload, options, callback) => {
    const command = JSON.parse(payload).commands[0];
    fake.client.published.push({ topic, payload: JSON.parse(payload), options });
    queueMicrotask(() => fake.client.emit("message", RESPONSE_TOPIC, Buffer.from(JSON.stringify({
      responses: [{ command: command.command, ...(command.command === "createClient" ? { error: "rejected" } : { data: {} }) }]
    }))));
    if (callback) callback(null);
  };
  const manager = managerFor(fake);
  await assert.rejects(manager.issueCredentials({ roomId: "ROOM12", playerId: "p_abc", role: "player" }), /rejected/);
  assert.deepEqual(fake.client.published.map(x => x.payload.commands[0].command), ["createRole", "createClient", "deleteRole"]);
  await manager.close();
});

test("invalid room, player and role are rejected before broker mutation", async () => {
  const fake = fakeMqtt();
  const manager = managerFor(fake);
  await assert.rejects(manager.issueCredentials({ roomId: "../bad", playerId: "p1" }), /Invalid room/);
  await assert.rejects(manager.issueCredentials({ roomId: "ROOM12", playerId: "p/1" }), /Invalid player/);
  await assert.rejects(manager.issueCredentials({ roomId: "ROOM12", playerId: "p1", role: "admin" }), /Invalid member role/);
  assert.equal(fake.client.published.length, 0);
  await manager.close();
});

test("revocation removes both temporary client and role", async () => {
  const fake = fakeMqtt();
  const manager = managerFor(fake);
  const issued = await manager.issueCredentials({ roomId: "ROOM12", playerId: "p_abc", role: "player" });
  fake.client.published.length = 0;
  await manager.revokeCredentials(issued);
  assert.deepEqual(fake.client.published.map(x => x.payload.commands[0].command), ["deleteClient", "deleteRole"]);
  await manager.close();
});

test("room cleanup revokes all credentials issued for that room", async () => {
  const fake = fakeMqtt();
  const manager = managerFor(fake);
  await manager.issueCredentials({ roomId: "ROOM12", playerId: "p_abc", role: "player" });
  await manager.issueCredentials({ roomId: "ROOM12", playerId: "s_abc", role: "spectator" });
  fake.client.published.length = 0;
  await manager.revokeRoomCredentials("ROOM12");
  assert.deepEqual(fake.client.published.map(x => x.payload.commands[0].command).sort(),
    ["deleteClient", "deleteClient", "deleteRole", "deleteRole"]);
  await manager.close();
});

test("temporary credentials expire automatically", async () => {
  const fake = fakeMqtt();
  const manager = managerFor(fake, { credentialTtlMs: 20 });
  await manager.issueCredentials({ roomId: "ROOM12", playerId: "p_expire", role: "player" });
  await new Promise(resolve => setTimeout(resolve, 60));
  assert.ok(fake.client.published.some(x => x.payload.commands[0].command === "deleteClient"));
  assert.ok(fake.client.published.some(x => x.payload.commands[0].command === "deleteRole"));
  await manager.close();
});
