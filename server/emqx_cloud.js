"use strict";

const crypto = require("node:crypto");

function validRoomId(value) {
  return typeof value === "string" && /^[A-Z0-9]{4,12}$/.test(value);
}

function validPlayerId(value) {
  return typeof value === "string" && /^[A-Za-z0-9_-]{1,24}$/.test(value);
}

function randomToken(bytes = 32) {
  return crypto.randomBytes(bytes).toString("base64url");
}

function makeEmqxRules(roomId, playerId, role) {
  const root = `ckb/v1/rooms/${roomId}`;
  const rules = [
    { action: "subscribe", permission: "allow", topic: `${root}/state` },
    { action: "subscribe", permission: "allow", topic: `${root}/question` },
    { action: "subscribe", permission: "allow", topic: `${root}/scoreboard` },
    { action: "subscribe", permission: "allow", topic: `${root}/players/+/presence` },
    { action: "publish", permission: "allow", topic: `${root}/players/${playerId}/presence` }
  ];

  if (role === "player") {
    rules.push({
      action: "publish",
      permission: "allow",
      topic: `${root}/players/${playerId}/answer`
    });
  }

  // Username rules are evaluated before All Users rules in EMQX.
  // This explicit final deny prevents a temporary account from using another
  // room even if the deployment is configured in blacklist mode.
  rules.push({
    action: "all",
    permission: "deny",
    topic: "ckb/v1/rooms/#"
  });
  return rules;
}

function createEmqxCloudCredentialManager({
  apiUrl,
  apiKey,
  apiSecret,
  fetchImpl = globalThis.fetch,
  credentialTtlMs = 4 * 60 * 60 * 1000
}) {
  if (!apiUrl || !apiKey || !apiSecret) {
    throw new Error("EMQX_API_URL, EMQX_API_KEY and EMQX_API_SECRET are required");
  }
  if (typeof fetchImpl !== "function") throw new TypeError("fetch implementation is required");
  if (!Number.isFinite(credentialTtlMs) || credentialTtlMs <= 0) {
    throw new Error("credentialTtlMs must be positive");
  }

  const parsed = new URL(apiUrl);
  if (parsed.protocol !== "https:") {
    throw new Error("EMQX_API_URL must use HTTPS");
  }
  const apiPath = parsed.pathname.replace(/\\/+$/, "");
  if (apiPath && apiPath !== "/api/v5") {
    throw new Error("EMQX_API_URL must be a host URL, optionally ending in /api/v5");
  }
  if (parsed.search || parsed.hash) {
    throw new Error("EMQX_API_URL must not include query parameters or fragments");
  }
  const apiBase = `${parsed.origin}/api/v5`;
  const authorization = `Basic ${Buffer.from(`${apiKey}:${apiSecret}`).toString("base64")}`;
  const expiryTimers = new Map();
  const roomCredentials = new Map();

  async function request(method, path, body, { allowNotFound = false } = {}) {
    const response = await fetchImpl(`${apiBase}${path}`, {
      method,
      headers: {
        authorization,
        accept: "application/json",
        ...(body === undefined ? {} : { "content-type": "application/json" })
      },
      ...(body === undefined ? {} : { body: JSON.stringify(body) })
    });
    const text = typeof response.text === "function" ? await response.text() : "";
    let data = null;
    if (text) {
      try { data = JSON.parse(text); } catch { data = { message: text.slice(0, 300) }; }
    }
    if (allowNotFound && response.status === 404) return data;
    if (!response.ok) {
      const detail = data?.message || data?.reason || data?.code || response.statusText || "request failed";
      throw new Error(`EMQX API ${method} ${path} failed (${response.status}): ${detail}`);
    }
    return data;
  }

  async function issueCredentials({ roomId, playerId, role = "player" }) {
    if (!validRoomId(roomId)) throw new Error("Invalid room id");
    if (!validPlayerId(playerId)) throw new Error("Invalid player id");
    if (role !== "player" && role !== "spectator") throw new Error("Invalid member role");

    const username = `ckb_${roomId}_${playerId}`;
    const clientId = `ckb_${playerId}`;
    const memberPassword = randomToken(32);
    const credentials = {
      roomId, playerId, role, username,
      password: memberPassword, clientId,
      expiresAt: Date.now() + credentialTtlMs
    };

    await request("POST", "/authentication/password_based:built_in_database/users", {
      user_id: username,
      password: memberPassword,
      is_superuser: false
    });

    try {
      await request("POST", "/authorization/sources/built_in_database/rules/users", [{
        username,
        rules: makeEmqxRules(roomId, playerId, role)
      }]);
    } catch (err) {
      await request(
        "DELETE",
        `/authentication/password_based:built_in_database/users/${encodeURIComponent(username)}`,
        undefined,
        { allowNotFound: true }
      ).catch(() => {});
      throw err;
    }

    if (!roomCredentials.has(roomId)) roomCredentials.set(roomId, new Map());
    roomCredentials.get(roomId).set(username, credentials);

    const timer = setTimeout(() => {
      revokeCredentials(credentials).catch(err => {
        console.error("[ckb-emqx] credential expiry revoke failed:", err.message);
      });
    }, credentialTtlMs);
    if (typeof timer.unref === "function") timer.unref();
    expiryTimers.set(username, timer);
    return credentials;
  }

  async function revokeCredentials(credentials) {
    if (!credentials?.username || !credentials?.clientId) return;
    const timer = expiryTimers.get(credentials.username);
    if (timer) clearTimeout(timer);

    const encodedUser = encodeURIComponent(credentials.username);
    const encodedClient = encodeURIComponent(credentials.clientId);
    const failures = [];
    // Wait for the kick-out response before removing ACL/auth records. Deleting
    // an authentication record alone does not terminate an already connected client.
    for (const [method, path] of [
      ["DELETE", `/clients/${encodedClient}`],
      ["DELETE", `/authorization/sources/built_in_database/rules/users/${encodedUser}`],
      ["DELETE", `/authentication/password_based:built_in_database/users/${encodedUser}`]
    ]) {
      try {
        await request(method, path, undefined, { allowNotFound: true });
      } catch (err) {
        failures.push(err);
      }
    }
    if (failures.length) {
      throw new AggregateError(failures, "One or more EMQX temporary credential cleanup operations failed");
    }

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
    const results = await Promise.allSettled(Array.from(members.values()).map(revokeCredentials));
    const failures = results.filter(x => x.status === "rejected");
    if (failures.length) {
      throw new AggregateError(failures.map(x => x.reason), "One or more room credentials could not be revoked");
    }
  }

  async function close() {
    for (const timer of expiryTimers.values()) clearTimeout(timer);
    expiryTimers.clear();
    roomCredentials.clear();
  }

  return {
    ready: Promise.resolve(),
    issueCredentials,
    revokeCredentials,
    revokeRoomCredentials,
    close,
    _request: request
  };
}

module.exports = {
  createEmqxCloudCredentialManager,
  makeEmqxRules,
  validRoomId,
  validPlayerId
};
