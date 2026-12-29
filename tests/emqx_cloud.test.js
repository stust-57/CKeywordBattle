"use strict";

const test = require("node:test");
const assert = require("node:assert/strict");
const { createEmqxCloudCredentialManager, makeEmqxRules } = require("../server/emqx_cloud");

function fakeFetch({ failPath = "" } = {}) {
  const calls = [];
  const fetchImpl = async (url, options) => {
    calls.push({ url, ...options, parsedBody: options.body ? JSON.parse(options.body) : undefined });
    const failed = failPath && url.includes(failPath);
    const status = failed ? 403 : (options.method === "POST" && url.endsWith("/users") ? 201 : 204);
    return {
      ok: !failed,
      status,
      statusText: failed ? "Forbidden" : "",
      async text() { return failed ? JSON.stringify({ message: "permission denied" }) : ""; }
    };
  };
  return { calls, fetchImpl };
}

function manager(fake, extra = {}) {
  return createEmqxCloudCredentialManager({
    apiUrl: "https://emqx-api.example.test",
    apiKey: "test-app-id",
    apiSecret: "test-app-secret",
    fetchImpl: fake.fetchImpl,
    credentialTtlMs: 60_000,
    ...extra
  });
}

test("player ACLs allow only same-room reads and own presence/answer writes", () => {
  const rules = makeEmqxRules("ROOM12", "p_abc", "player");
  assert.ok(rules.some(x => x.action === "subscribe" && x.topic === "ckb/v1/rooms/ROOM12/state"));
  assert.ok(rules.some(x => x.action === "publish" && x.topic === "ckb/v1/rooms/ROOM12/players/p_abc/presence"));
  assert.ok(rules.some(x => x.action === "publish" && x.topic === "ckb/v1/rooms/ROOM12/players/p_abc/answer"));
  assert.deepEqual(rules.at(-1), {
    action: "all", permission: "deny", topic: "ckb/v1/rooms/#"
  });
});

test("spectator ACLs do not grant answer publishing", () => {
  const rules = makeEmqxRules("ROOM12", "p_spec", "spectator");
  assert.ok(!rules.some(x => x.action === "publish" && x.topic.endsWith("/answer")));
  assert.ok(rules.some(x => x.action === "subscribe" && x.topic.endsWith("/players/+/presence")));
});

test("EMQX Cloud manager creates a temporary user and scoped username ACL", async () => {
  const fake = fakeFetch();
  const credentials = await manager(fake).issueCredentials({
    roomId: "ROOM12", playerId: "p_abc", role: "player"
  });

  assert.equal(fake.calls.length, 2);
  assert.match(fake.calls[0].url, /\/api\/v5\/authentication\/password_based:built_in_database\/users$/);
  assert.equal(fake.calls[0].method, "POST");
  assert.equal(fake.calls[0].parsedBody.user_id, "ckb_ROOM12_p_abc");
  assert.equal(fake.calls[0].parsedBody.is_superuser, false);
  assert.equal(fake.calls[0].headers.authorization,
    "Basic " + Buffer.from("test-app-id:test-app-secret").toString("base64"));

  assert.match(fake.calls[1].url, /\/api\/v5\/authorization\/sources\/built_in_database\/rules\/users$/);
  assert.equal(fake.calls[1].method, "POST");
  assert.equal(fake.calls[1].parsedBody[0].username, credentials.username);
  assert.ok(credentials.password.length >= 40);
  assert.equal(credentials.clientId, "ckb_p_abc");
  assert.ok(credentials.expiresAt > Date.now());
});

test("failed ACL creation rolls back the temporary EMQX user", async () => {
  const fake = fakeFetch({ failPath: "/authorization/sources/" });
  const credentialManager = manager(fake);
  await assert.rejects(
    credentialManager.issueCredentials({ roomId: "ROOM12", playerId: "p_abc", role: "player" }),
    /EMQX API POST .*failed \(403\)/
  );
  assert.equal(fake.calls.length, 3);
  assert.equal(fake.calls[2].method, "DELETE");
  assert.match(fake.calls[2].url, /\/authentication\/password_based:built_in_database\/users\/ckb_ROOM12_p_abc$/);
  await credentialManager.close();
});

test("revocation kicks the active client and deletes its ACL and authentication user", async () => {
  const fake = fakeFetch();
  const credentialManager = manager(fake);
  const credentials = await credentialManager.issueCredentials({
    roomId: "ROOM12", playerId: "p_abc", role: "spectator"
  });
  fake.calls.length = 0;

  await credentialManager.revokeCredentials(credentials);
  assert.equal(fake.calls.length, 3);
  assert.ok(fake.calls[0].url.endsWith("/clients/ckb_p_abc"));
  assert.ok(fake.calls[1].url.endsWith("/rules/users/ckb_ROOM12_p_abc"));
  assert.ok(fake.calls[2].url.endsWith("/users/ckb_ROOM12_p_abc"));
});

test("room revocation removes all temporary credentials", async () => {
  const fake = fakeFetch();
  const credentialManager = manager(fake);
  await credentialManager.issueCredentials({ roomId: "ROOM12", playerId: "p_one", role: "player" });
  await credentialManager.issueCredentials({ roomId: "ROOM12", playerId: "p_two", role: "spectator" });
  fake.calls.length = 0;

  await credentialManager.revokeRoomCredentials("ROOM12");
  assert.equal(fake.calls.filter(x => x.method === "DELETE" && /\/clients\//.test(x.url)).length, 2);
  assert.equal(fake.calls.filter(x => x.method === "DELETE" && /\/rules\/users\//.test(x.url)).length, 2);
  assert.equal(fake.calls.filter(x => x.method === "DELETE" && /\/authentication\//.test(x.url)).length, 2);
});

test("manager rejects invalid configuration, insecure API URL and invalid identities", async () => {
  assert.throws(() => createEmqxCloudCredentialManager({
    apiUrl: "http://emqx-api.example.test", apiKey: "id", apiSecret: "secret"
  }), /must use HTTPS/);
  assert.throws(() => createEmqxCloudCredentialManager({
    apiUrl: "https://emqx-api.example.test", apiKey: "", apiSecret: "secret"
  }), /are required/);
  assert.throws(() => createEmqxCloudCredentialManager({
    apiUrl: "https://emqx-api.example.test/unexpected", apiKey: "id", apiSecret: "secret"
  }), /host URL/);
  const withApiPath = createEmqxCloudCredentialManager({
    apiUrl: "https://emqx-api.example.test/api/v5", apiKey: "id", apiSecret: "secret",
    fetchImpl: async () => ({ ok: true, status: 204, async text() { return ""; } })
  });
  await withApiPath.close();

  const fake = fakeFetch();
  const credentialManager = manager(fake);
  await assert.rejects(credentialManager.issueCredentials({ roomId: "../bad", playerId: "p1" }), /Invalid room/);
  await assert.rejects(credentialManager.issueCredentials({ roomId: "ROOM12", playerId: "p/1" }), /Invalid player/);
  assert.equal(fake.calls.length, 0);
  await credentialManager.close();
});

test("temporary credentials are revoked automatically after their TTL", async () => {
  const fake = fakeFetch();
  const credentialManager = manager(fake, { credentialTtlMs: 20 });
  await credentialManager.issueCredentials({ roomId: "ROOM12", playerId: "p_expire", role: "player" });
  await new Promise(resolve => setTimeout(resolve, 60));
  assert.ok(fake.calls.some(x => x.method === "DELETE" && x.url.endsWith("/clients/ckb_p_expire")));
  assert.ok(fake.calls.some(x => x.method === "DELETE" && x.url.endsWith("/users/ckb_ROOM12_p_expire")));
  await credentialManager.close();
});
