/* W2.5 regression tests for the persisted retained-data room registry.
 *
 * The registry tracks which room ids own retained Broker data so a restarted
 * service can reconcile (tombstone + revoke) the rooms the previous
 * incarnation left behind. Pure DI: read/write are injected, no disk here.
 *
 * Run: node --test tests/retained_state.test.js
 */
"use strict";

const test = require("node:test");
const assert = require("node:assert/strict");
const { createRetainedRegistry, parseRaw } = require("../server/retained_state");

// In-memory store standing in for the on-disk registry file.
function memRegistry(initial = "") {
  let store = initial;
  const writes = [];
  const reg = createRetainedRegistry({
    read: () => (store === "" ? null : store),
    write: (s) => { store = s; writes.push(s); }
  });
  return { reg, store: () => store, writes };
}

test("load() parses the previous incarnation's room set and reports the count via all()", () => {
  const { reg } = memRegistry(JSON.stringify({ rooms: ["AAA", "BBB"] }));
  const loaded = reg.load();
  assert.deepEqual(loaded, ["AAA", "BBB"]);
  assert.deepEqual(reg.all(), ["AAA", "BBB"]);
  assert.equal(reg.isTracked("AAA"), true);
  assert.equal(reg.isTracked("CCC"), false);
});

test("load() tolerates a missing, empty, or corrupt registry file", () => {
  const missing = memRegistry(""); // read returns null
  assert.deepEqual(missing.reg.load(), []);

  const empty = memRegistry("");
  assert.deepEqual(empty.reg.load(), []);

  const corrupt = createRetainedRegistry({
    read: () => "{ this is not json", write: () => {}
  });
  assert.deepEqual(corrupt.load(), [], "corrupt JSON must degrade to an empty set, not throw");
});

test("track() records a room once and persists; re-tracking the same id is a no-op", () => {
  const { reg, writes } = memRegistry("");
  reg.track("AAA");
  reg.track("AAA"); // idempotent
  assert.deepEqual(reg.all(), ["AAA"]);
  assert.equal(writes.length, 1, "tracking the same room twice must not re-persist");
  assert.deepEqual(JSON.parse(writes[0]), { rooms: ["AAA"] });
});

test("track() ignores empty or non-string ids", () => {
  const { reg, writes } = memRegistry("");
  reg.track("");
  reg.track(null);
  reg.track(42);
  assert.deepEqual(reg.all(), []);
  assert.equal(writes.length, 0, "invalid ids must never be persisted");
});

test("untrack() drops a room and persists; untracking an unknown id is a no-op", () => {
  const { reg, writes } = memRegistry(JSON.stringify({ rooms: ["AAA", "BBB"] }));
  reg.load();
  reg.untrack("ZZZ"); // unknown
  assert.equal(writes.length, 0, "untracking an untracked room must not re-persist");
  reg.untrack("AAA");
  assert.deepEqual(reg.all(), ["BBB"]);
  assert.deepEqual(JSON.parse(writes[0]), { rooms: ["BBB"] });
});

test("reset() clears the set and persists an empty registry for the next run", () => {
  const { reg, writes } = memRegistry(JSON.stringify({ rooms: ["AAA", "BBB"] }));
  reg.load();
  reg.reset();
  assert.deepEqual(reg.all(), []);
  assert.deepEqual(JSON.parse(writes[0]), { rooms: [] });
});

test("the full W2.5 lifecycle: load stale -> reconcile -> reset -> track new room", () => {
  const { reg } = memRegistry(JSON.stringify({ rooms: ["STALE1", "STALE2"] }));
  const stale = reg.load();
  assert.deepEqual(stale, ["STALE1", "STALE2"]);
  reg.reset(); // startup cleanup finished, start clean
  assert.deepEqual(reg.all(), []);
  reg.track("FRESH"); // a brand-new room in this incarnation
  assert.deepEqual(reg.all(), ["FRESH"]);
});

test("createRetainedRegistry requires read and write callbacks", () => {
  assert.throws(() => createRetainedRegistry({ write: () => {} }), /read is required/);
  assert.throws(() => createRetainedRegistry({ read: () => "" }), /write is required/);
});

test("parseRaw() extracts room ids from the accepted shapes and rejects garbage", () => {
  assert.deepEqual(parseRaw(JSON.stringify({ rooms: ["A", "B"] })), ["A", "B"]);
  assert.deepEqual(parseRaw(JSON.stringify(["A"])), ["A"], "bare array is accepted");
  assert.deepEqual(parseRaw(JSON.stringify({ rooms: ["A", 1, null, "", "B"] })), ["A", "B"], "non-strings dropped");
  assert.deepEqual(parseRaw(""), []);
  assert.deepEqual(parseRaw(null), []);
  assert.deepEqual(parseRaw("not json"), []);
});