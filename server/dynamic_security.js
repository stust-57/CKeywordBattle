"use strict";

const crypto = require("node:crypto");

const CONTROL_TOPIC = "$CONTROL/dynamic-security/v1";
const RESPONSE_TOPIC = "$CONTROL/dynamic-security/v1/response";

function validRoomId(value) {
  return typeof value === "string" && /^[A-Z0-9]{4,12}$/.test(value);
}

function validPlayerId(value) {
  return typeof value === "string" && /^[A-Za-z0-9_-]{1,24}$/.test(value);
}

function randomToken(bytes = 32) {
  return crypto.randomBytes(bytes).toString("base64url");
}

function makeRoleAcl(roomId, playerId, role) {
  const root = `ckb/v1/rooms/${roomId}`;
  const acls = [
    { acltype: "subscribeLiteral", topic: `${root}/state`, priority: 10, allow: true },
    { acltype: "subscribeLiteral", topic: `${root}/question`, priority: 10, allow: true },
    { acltype: "subscribeLiteral", topic: `${root}/scoreboard`, priority: 10, allow: true },
    { acltype: "subscribePattern", topic: `${root}/players/+/presence`, priority: 10, allow: true },
    { acltype: "publishClientSend", topic: `${root}/players/${playerId}/presence`, priority: 10, allow: true }
  ];
  if (role === "player") {
    acls.push({
      acltype: "publishClientSend",
      topic: `${root}/players/${playerId}/answer`,
      priority: 10,
      allow: true
    });
  }
  return acls;
}

function createDynamicSecurityManager({ mqtt, url, username, password, timeoutMs = 5000, credentialTtlMs = 4 * 60 * 60 * 1000 }) {
  if (!mqtt || typeof mqtt.connect !== "function") throw new TypeError("mqtt client factory is required");
  if (!url || !username || !password) throw new Error("DYNSEC_URL, DYNSEC_USER and DYNSEC_PASS are required");
  if (!Number.isFinite(credentialTtlMs) || credentialTtlMs <= 0) throw new Error("credentialTtlMs must be positive");

  const client = mqtt.connect(url, {
    username,
    password,
    reconnectPeriod: 3000,
    clean: true,
    clientId: `ckb_dynsec_${randomToken(8)}`
  });

  let readyResolve;
  let readyReject;
  const ready = new Promise((resolve, reject) => {
    readyResolve = resolve;
    readyReject = reject;
  });
  let readySettled = false;
  client.on("connect", () => {
    client.subscribe(RESPONSE_TOPIC, { qos: 1 }, err => {
      if (err) {
        if (!readySettled) { readySettled = true; readyReject(err); }
        return;
      }
      if (!readySettled) { readySettled = true; readyResolve(); }
    });
  });
  client.on("error", err => {
    if (!readySettled) { readySettled = true; readyReject(err); }
  });

  let queue = Promise.resolve();
  const expiryTimers = new Map();
  const roomCredentials = new Map();

  function request(command) {
    const run = async () => {
      await ready;
      return new Promise((resolve, reject) => {
        let settled = false;
        const finish = (err, value) => {
          if (settled) return;
          settled = true;
          clearTimeout(timer);
          client.removeListener("message", onMessage);
          if (err) reject(err);
          else resolve(value);
        };
        const timer = setTimeout(() => finish(new Error(`Dynamic Security timeout: ${command.command}`)), timeoutMs);
        const onMessage = (topic, payload) => {
          if (topic !== RESPONSE_TOPIC) return;
          let response;
          try { response = JSON.parse(payload.toString("utf8")); }
          catch { return finish(new Error("Invalid Dynamic Security response JSON")); }
          const responses = Array.isArray(response?.responses) ? response.responses : [];
          const item = responses.find(x => x.command === command.command);
          if (!item) return;
          if (item.error) return finish(new Error(`Dynamic Security ${command.command}: ${item.error}`));
          finish(null, item.data || {});
        };
        client.on("message", onMessage);
        client.publish(CONTROL_TOPIC, JSON.stringify({ commands: [command] }), { qos: 1, retain: false }, err => {
          if (err) finish(err);
        });
      });
    };
    const result = queue.then(run, run);
    queue = result.catch(() => {});
    return result;
  }

  async function issueCredentials({ roomId, playerId, role = "player" }) {
    if (!validRoomId(roomId)) throw new Error("Invalid room id");
    if (!validPlayerId(playerId)) throw new Error("Invalid player id");
    if (role !== "player" && role !== "spectator") throw new Error("Invalid member role");

    const memberUsername = `ckb_${roomId}_${playerId}`;
    const clientId = `ckb_${playerId}`;
    const memberPassword = randomToken(32);
    const roleName = `ckb_${roomId}_${playerId}_${randomToken(6)}`;

    await request({
      command: "createRole",
      rolename: roleName,
      textname: `C Keyword Battle ${role}`,
      textdescription: `Temporary ${role} role for room ${roomId}`,
      acls: makeRoleAcl(roomId, playerId, role)
    });

    try {
      await request({
        command: "createClient",
        username: memberUsername,
        password: memberPassword,
        clientid: clientId,
        textname: `Temporary CKB ${role}`,
        textdescription: `Room ${roomId}; player ${playerId}`,
        roles: [{ rolename: roleName, priority: 1 }]
      });
    } catch (err) {
      await request({ command: "deleteRole", rolename: roleName }).catch(() => {});
      throw err;
    }

    const credentials = {
      roomId, playerId, role, username: memberUsername,
      password: memberPassword, clientId, roleName,
      expiresAt: Date.now() + credentialTtlMs
    };
    if (!roomCredentials.has(roomId)) roomCredentials.set(roomId, new Map());
    roomCredentials.get(roomId).set(memberUsername, credentials);

    const timer = setTimeout(() => {
      revokeCredentials(credentials).catch(err => {
        console.error("[ckb-dynsec] credential expiry revoke failed:", err.message);
      });
    }, credentialTtlMs);
    if (typeof timer.unref === "function") timer.unref();
    expiryTimers.set(memberUsername, timer);
    return credentials;
  }

  async function revokeCredentials(credentials) {
    if (!credentials || !credentials.username || !credentials.roleName) return;
    const timer = expiryTimers.get(credentials.username);
    if (timer) clearTimeout(timer);
    await request({ command: "deleteClient", username: credentials.username });
    await request({ command: "deleteRole", rolename: credentials.roleName });
    expiryTimers.delete(credentials.username);
    const members = roomCredentials.get(credentials.roomId);
    if (members) {
      members.delete(credentials.username);
      if (members.size === 0) roomCredentials.delete(credentials.roomId);
    }
  }

  async function revokeRoomCredentials(roomId) {
    const members = roomCredentials.get(roomId);
    if (!members) return;
    const credentials = Array.from(members.values());
    const results = await Promise.allSettled(credentials.map(revokeCredentials));
    const failures = results.filter(x => x.status === "rejected");
    if (failures.length) throw new AggregateError(failures.map(x => x.reason), "One or more room credentials could not be revoked");
  }

  async function close() {
    for (const timer of expiryTimers.values()) clearTimeout(timer);
    expiryTimers.clear();
    roomCredentials.clear();
    if (typeof client.end === "function") client.end(true);
  }

  return { ready, issueCredentials, revokeCredentials, revokeRoomCredentials, close, _request: request };
}

module.exports = {
  CONTROL_TOPIC,
  RESPONSE_TOPIC,
  createDynamicSecurityManager,
  makeRoleAcl,
  validRoomId,
  validPlayerId
};
