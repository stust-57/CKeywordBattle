"use strict";

// Static ACL must not grant broad room access to temporary players.
// Per-room player/spectator permissions are granted only by Dynamic Security.

const fs = require("node:fs");
const path = require("node:path");
const test = require("node:test");
const assert = require("node:assert/strict");

function parseAcl(confText) {
  const userRules = new Map();
  const globalPatterns = [];
  let currentUser = null;
  for (const rawLine of confText.split(/\r?\n/)) {
    const line = rawLine.trim();
    if (!line || line.startsWith("#")) continue;
    const parts = line.split(/\s+/);
    const [directive, ...rest] = parts;
    if (directive === "user") {
      currentUser = rest[0];
      if (!userRules.has(currentUser)) userRules.set(currentUser, []);
      continue;
    }
    if (directive === "topic") {
      const [mode, pattern] = rest;
      assert.ok(currentUser !== null, `topic rule outside a user block: ${line}`);
      userRules.get(currentUser).push({ mode, pattern });
      continue;
    }
    if (directive === "pattern") {
      const [mode, pattern] = rest;
      globalPatterns.push({ mode, pattern });
      continue;
    }
    assert.fail(`unrecognized acl.conf directive: ${line}`);
  }
  return { userRules, globalPatterns };
}

const aclText = fs.readFileSync(path.join(__dirname, "..", "server", "acl.conf"), "utf8");
const { userRules, globalPatterns } = parseAcl(aclText);

test("static ACL contains no global patterns that bypass per-room Dynamic Security roles", () => {
  assert.deepEqual(globalPatterns, []);
});

test("only the authoritative service has broad room read/write access", () => {
  const service = userRules.get("ckb_service") || [];
  assert.deepEqual(service, [{ mode: "readwrite", pattern: "ckb/v1/rooms/#" }]);
  for (const [username, rules] of userRules) {
    if (username === "ckb_service") continue;
    assert.ok(rules.every(rule => rule.pattern.startsWith("$CONTROL/")),
      `${username} must not have static room access: ${JSON.stringify(rules)}`);
  }
});

test("Dynamic Security administrator is limited to its control request/response topics", () => {
  const admin = userRules.get("ckb_dynsec_admin") || [];
  assert.deepEqual(admin, [
    { mode: "write", pattern: "$CONTROL/dynamic-security/v1" },
    { mode: "read", pattern: "$CONTROL/dynamic-security/v1/response" }
  ]);
});
