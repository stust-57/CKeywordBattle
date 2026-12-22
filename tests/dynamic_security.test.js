"use strict";

const test = require("node:test");
const assert = require("node:assert/strict");
const { EventEmitter } = require("node:events");
const {
  CONTROL_TOPIC,
  RESPONSE_TOPIC,
  createDynamicSecurityManager,
  makeRoleAcl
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
    client.published.push({ topic, payload: JSON.parse(payload), options });
    const command = JSON.parse(payload).commands[0];
    queueMicrotask(() => client.emit("message", RESPONSE_TOPIC, Buffer.from(JSON.stringify({
      responses: [{ command: command.command, data: {} }]
    }))));
    if (callback) callback(null);
  };
  client.end = () => {};
  return { connect(url, options) {
    client.connection = { url, options };
    queueMicrotask(() => client.emit("connect"));
    return client;
  }, client };
}

test("role ACL grants only room reads and the member's own presence/answer", () => {
  const player = makeRoleAcl("ROOM12", "p_abc", "player");
  const spectator = makeRoleAcl("ROOM12", "s_abc", "spectator");

  assert.ok(player.some(x => x.acltype === "publishClientSend" && x.topic.endsWith("/p_abc/answer")));
  assert.ok(spectator.some(x => x.acltype === "publishClientSend" && x.topic.endsWith("/s_abc/presence")));
  assert.ok(!spectator.some(x => x.topic.endsWith("/s_abc/answer")));
  assert.ok(!player.some(x => x.topic === "ckb/v1/rooms/ROOM12/#"));
});

test("temporary credentials create a role then a client and return an independent secret", async () => {
  const fake = fakeMqtt();
  const manager = createDynamicSecurityManager({
    mqtt: fake, url: "mqtts://broker.example:8883", username: "dynsec-admin", password: "server-secret"
  });
  const issued = await manager.issueCredentials({ roomId: "ROOM12", playerId: "p_abc", role: "player" });

  assert.equal(fake.client.subscriptions[0].topic, RESPONSE_TOPIC);
  assert.equal(fake.client.published[0].topic, CONTROL_TOPIC);
  assert.equal(fake.client.published[0].payload.commands[0].command, "createRole");
  assert.equal(fake.client.published[1].payload.commands[0].command, "createClient");
  assert.equal(issued.username, "ckb_ROOM12_p_abc");
  assert.equal(issued.clientId, "ckb_p_abc");
  assert.ok(issued.password.length >= 40);
  assert.notEqual(issued.password, "server-secret");
  await manager.close();
});

test("failed client creation removes the temporary role", async () => {
  const fake = fakeMqtt();
  const originalPublish = fake.client.publish;
  fake.client.publish = (topic, payload, options, callback) => {
    const command = JSON.parse(payload).commands[0];
    fake.client.published.push({ topic, payload: JSON.parse(payload), options });
    queueMicrotask(() => fake.client.emit("message", RESPONSE_TOPIC, Buffer.from(JSON.stringify({
      responses: [{ command: command.command, ...(command.command === "createClient" ? { error: "rejected" } : { data: {} }) }]
    }))));
    if (callback) callback(null);
  };
  const manager = createDynamicSecurityManager({
    mqtt: fake, url: "mqtts://broker.example:8883", username: "dynsec-admin", password: "server-secret"
  });

  await assert.rejects(
    manager.issueCredentials({ roomId: "ROOM12", playerId: "p_abc", role: "player" }),
    /rejected/
  );
  assert.deepEqual(
    fake.client.published.map(x => x.payload.commands[0].command),
    ["createRole", "createClient", "deleteRole"]
  );
  fake.client.publish = originalPublish;
  await manager.close();
});

test("invalid room, player and role are rejected before broker mutation", async () => {
  const fake = fakeMqtt();
  const manager = createDynamicSecurityManager({
    mqtt: fake, url: "mqtts://broker.example:8883", username: "dynsec-admin", password: "server-secret"
  });
  await assert.rejects(manager.issueCredentials({ roomId: "../bad", playerId: "p1" }), /Invalid room/);
  await assert.rejects(manager.issueCredentials({ roomId: "ROOM12", playerId: "p/1" }), /Invalid player/);
  await assert.rejects(manager.issueCredentials({ roomId: "ROOM12", playerId: "p1", role: "admin" }), /Invalid member role/);
  assert.equal(fake.client.published.length, 0);
  await manager.close();
});

test("credential revocation deletes the broker client and its role", async () => {
  const fake = fakeMqtt();
  const manager = createDynamicSecurityManager({
    mqtt: fake, url: "mqtts://broker.example:8883", username: "dynsec-admin", password: "server-secret"
  });
  await manager.revokeCredentials({ username: "ckb_ROOM12_p_abc", roleName: "role_123" });
  assert.deepEqual(
    fake.client.published.map(x => x.payload.commands[0].command),
    ["deleteClient", "deleteRole"]
  );
  await manager.close();
});
