"use strict";

// W2.3: the static acl.conf must NOT grant answer publishing.
// Answer publishing is granted per-role by Dynamic Security (see
// tests/dynamic_security.test.js: player roles get publishClientSend for
// their own /answer; spectator roles do not). A static `pattern write ...
// %u/answer` would be unioned with the dynamic ACLs by Mosquitto and hand
// answer publishing to ANY user, including dynamically issued spectators.

const fs = require("node:fs");
const path = require("node:path");
const test = require("node:test");
const assert = require("node:assert/strict");

function parseAcl(confText) {
  // Returns { userRules: Map<username, [rule]>, globalPatterns: [rule] }
  // where rule = { mode: "read"|"write"|"readwrite", pattern: string }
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
      // `pattern` rules are global in Mosquitto ACL files, independent of user blocks
      const [mode, pattern] = rest;
      globalPatterns.push({ mode, pattern });
      continue;
    }
    assert.fail(`unrecognized acl.conf directive: ${line}`);
  }
  return { userRules, globalPatterns };
}

const aclText = fs.readFileSync(
  path.join(__dirname, "..", "server", "acl.conf"),
  "utf8"
);
const { userRules, globalPatterns } = parseAcl(aclText);

test("no static rule grants answer publishing", () => {
  const writeish = r => r.mode === "write" || r.mode === "readwrite";
  const answerWrites = globalPatterns.filter(
    r => writeish(r) && r.pattern.includes("/answer")
  );
  assert.equal(
    answerWrites.length,
    0,
    `static answer write rules must be removed (Dynamic Security manages them), found: ${JSON.stringify(answerWrites)}`
  );
  const userAnswerWrites = [...userRules.entries()]
    .filter(([name, rules]) => name === "ckb_service")
    .flatMap(([name, rules]) =>
      rules.filter(r => writeish(r) && !r.pattern.includes("#") && r.pattern.includes("/answer"))
    );
  // ckb_service keeps `topic readwrite ckb/v1/rooms/#` (wildcard, intentional);
  // no per-topic answer write rule may be added for any static user.
  assert.equal(userAnswerWrites.length, 0, JSON.stringify(userAnswerWrites));
});

test("spectator static account stays read-only", () => {
  const spectator = userRules.get("ckb_spectator") || [];
  assert.ok(spectator.length > 0, "ckb_spectator must keep its read rules");
  assert.ok(
    spectator.every(r => r.mode === "read"),
    `ckb_spectator must have zero write rules, got: ${JSON.stringify(spectator)}`
  );
});

test("static ACL still grants room reads and service full room control", () => {
  const service = userRules.get("ckb_service") || [];
  assert.ok(
    service.some(r => r.mode === "readwrite" && r.pattern === "ckb/v1/rooms/#"),
    "ckb_service must keep readwrite on ckb/v1/rooms/#"
  );
  const globals = globalPatterns.map(r => r.pattern);
  for (const suffix of ["state", "question", "scoreboard", "events", "players/+/presence"]) {
    assert.ok(
      globals.some(p => p === `ckb/v1/rooms/+/${suffix}`),
      `static read rule for ckb/v1/rooms/+/${suffix} must remain`
    );
  }
});
