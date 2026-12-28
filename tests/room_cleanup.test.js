/* W2 regression tests for the 0-minute room cleanup sequence.
 *
 * Spec source (handoff v2.0, §4.4 特別注意 + P2-1/P2-2):
 *  - FINISHED 後必須先讓最終 state/scoreboard 有機會送達已訂閱玩家
 *    (QoS 1 live, non-retained, 等待 Broker ACK)，
 *  - 才能進行 retained tombstone 清除、憑證撤銷與房間 Map 刪除。
 * Run: node --test tests/room_cleanup.test.js
 */
"use strict";

const test = require("node:test");
const assert = require("node:assert/strict");
const roomCleanup = require("../server/room_cleanup");

const ROOM = {
  roomId: "ROOM12",
  hostId: "p_a",
  phase: 4, // FINISHED
  roundId: 5,
  totalRounds: 5,
  timerMs: 0,
  currentQ: null,
  players: new Map([
    ["p_a", { playerId: "p_a", nickname: "A", role: 0, score: 350, correct: 3, streak: 1, answered: false, online: true }],
    ["p_b", { playerId: "p_b", nickname: "B", role: 0, score: 200, correct: 2, streak: 0, answered: false, online: true }],
    ["s_c", { playerId: "s_c", nickname: "C", role: 1, score: 0, correct: 0, streak: 0, answered: false, online: true }]
  ])
};

// Records every observable event so the test can assert delivery ORDER,
// not just final state. ACKs are deferred to a microtask to simulate a
// real Broker PUBACK that the caller must await.
function makeWorld({ failFinalScoreboard = false } = {}) {
  const events = [];
  const client = {
    publish(topic, payload, options, callback) {
      events.push(["publish", topic, payload, options && options.retain === true, options && options.qos]);
      if (failFinalScoreboard && topic.endsWith("/scoreboard") && payload !== "") {
        queueMicrotask(() => callback && callback(new Error("PUBACK timeout")));
        return;
      }
      queueMicrotask(() => {
        events.push(["ack", topic]);
        if (callback) callback(null);
      });
      return true;
    }
  };
  const manager = {
    async revokeRoomCredentials(roomId) {
      events.push(["revoke", roomId]);
    }
  };
  const rooms = new Map([[ROOM.roomId, ROOM]]);
  return { events, client, manager, rooms };
}

test("final state and scoreboard are delivered (non-retained, QoS 1) before any tombstone or revocation", async () => {
  const world = makeWorld();
  await roomCleanup.finishRoom({
    client: world.client, room: ROOM, rooms: world.rooms,
    credentialManager: world.manager, protocolVersion: 1
  });

  const events = world.events;
  const publishAt = (topic, isEmpty) => events.findIndex(
    (e) => e[0] === "publish" && e[1] === topic && (isEmpty ? e[2] === "" : e[2] !== "")
  );
  const ackAt = (topic) => events.findIndex((e) => e[0] === "ack" && e[1] === topic);

  const stateFinal = publishAt("ckb/v1/rooms/ROOM12/state", false);
  const boardFinal = publishAt("ckb/v1/rooms/ROOM12/scoreboard", false);
  const stateTomb = publishAt("ckb/v1/rooms/ROOM12/state", true);
  const boardTomb = publishAt("ckb/v1/rooms/ROOM12/scoreboard", true);
  const stateFinalAck = ackAt("ckb/v1/rooms/ROOM12/state");
  const boardFinalAck = ackAt("ckb/v1/rooms/ROOM12/scoreboard");
  const revokeIdx = events.findIndex((e) => e[0] === "revoke");

  assert.ok(stateFinal !== -1 && boardFinal !== -1, "final live messages must be published");
  // Final messages are live: non-retained, QoS 1.
  assert.equal(events[stateFinal][3], false, "final state must not be retained");
  assert.equal(events[boardFinal][3], false, "final scoreboard must not be retained");
  assert.equal(events[stateFinal][4], 1, "final state must be QoS 1");
  assert.equal(events[boardFinal][4], 1, "final scoreboard must be QoS 1");
  // Both finals must be broker-ACKed before any tombstone goes out.
  assert.ok(stateTomb > stateFinalAck, "retained state tombstone must wait for the final state ACK");
  assert.ok(boardTomb > boardFinalAck, "retained scoreboard tombstone must wait for the final scoreboard ACK");
  // Tombstones are retained empty payloads.
  assert.equal(events[stateTomb][3], true, "state tombstone must be retained");
  assert.equal(events[boardTomb][3], true, "scoreboard tombstone must be retained");
  // Revocation happens only after the tombstones are accepted.
  assert.ok(revokeIdx > stateTomb && revokeIdx > boardTomb, "revoke must happen after tombstones");
  assert.ok(revokeIdx !== -1, "room credentials must be revoked on room end");
  // The room is removed from memory, and nothing was published after the revoke.
  assert.equal(world.rooms.has("ROOM12"), false, "room Map entry must be deleted after cleanup");
  assert.equal(events.length, revokeIdx + 1, "no MQTT traffic after credential revocation");
});

test("final scoreboard carries the authoritative ranking and final state is phase FINISHED", async () => {
  const world = makeWorld();
  await roomCleanup.finishRoom({
    client: world.client, room: ROOM, rooms: world.rooms,
    credentialManager: world.manager, protocolVersion: 1
  });

  const publish = (topic, isEmpty) => world.events
    .filter((e) => e[0] === "publish" && e[1] === topic && (isEmpty ? e[2] === "" : e[2] !== ""))
    .map((e) => JSON.parse(e[2]));
  const [state] = publish("ckb/v1/rooms/ROOM12/state", false);
  const [board] = publish("ckb/v1/rooms/ROOM12/scoreboard", false);

  assert.equal(state.phase, 4);
  assert.equal(state.room_id, "ROOM12");
  assert.deepEqual(board.ranking.map((p) => p.player_id), ["p_a", "p_b"], "spectators excluded, players by score");
  assert.equal(board.ranking[0].score, 350);
  assert.equal(board.ranking[0].rank, 1);
});

test("if final delivery fails, the room is NOT deleted and nothing is tombstoned or revoked", async () => {
  const world = makeWorld({ failFinalScoreboard: true });
  await roomCleanup.finishRoom({
    client: world.client, room: ROOM, rooms: world.rooms,
    credentialManager: world.manager, protocolVersion: 1
  });

  assert.equal(world.rooms.has("ROOM12"), true, "room must persist when final delivery failed");
  const tombstones = world.events.filter((e) => e[0] === "publish" && e[2] === "");
  assert.equal(tombstones.length, 0, "retained data must not be cleared while delivery may have failed");
  assert.equal(world.events.some((e) => e[0] === "revoke"), false, "credentials must not be revoked in that case");
});

test("clearRetainedRoomData publishes retained empty payloads for state and scoreboard", async () => {
  const world = makeWorld();
  await roomCleanup.clearRetainedRoomData(world.client, "ROOM12");

  const tombstones = world.events.filter((e) => e[0] === "publish" && e[2] === "");
  assert.deepEqual(tombstones.map((e) => e[1]).sort(), [
    "ckb/v1/rooms/ROOM12/scoreboard",
    "ckb/v1/rooms/ROOM12/state"
  ]);
  assert.ok(tombstones.every((e) => e[3] === true), "tombstones must be retained");
});

test("oversized payloads are rejected without touching the Broker", async () => {
  const world = makeWorld();
  const room = {
    ...ROOM,
    players: new Map(Array.from(ROOM.players.entries()).map(([id, p]) => [
      id, { ...p, nickname: "N".repeat(4000) }
    ]))
  };
  await assert.rejects(
    roomCleanup.publishAsync(
      world.client,
      "ckb/v1/rooms/ROOM12/scoreboard",
      roomCleanup.buildScoreboardPayload(room, 1),
      { qos: 1, retain: false, maxPayload: 2048 }
    ),
    /payload too large/
  );
  assert.equal(world.events.length, 0, "no publish must reach the Broker");
});

// ---- W2.5: reconcile stale retained data left by a previous service run ----

test("cleanupStaleRetainedData clears retained data and revokes credentials for every stale room", async () => {
  const ops = [];
  const results = await roomCleanup.cleanupStaleRetainedData({
    ids: ["AAA", "BBB", "CCC"],
    clearRetainedData: async (id) => ops.push(["clear", id]),
    revokeRoomCredentials: async (id) => ops.push(["revoke", id])
  });
  // Per room: clear happens before that room's revoke; rooms are sequential.
  assert.deepEqual(ops, [
    ["clear", "AAA"], ["revoke", "AAA"],
    ["clear", "BBB"], ["revoke", "BBB"],
    ["clear", "CCC"], ["revoke", "CCC"]
  ]);
  assert.deepEqual(results.map((r) => [r.roomId, r.ok]), [
    ["AAA", true], ["BBB", true], ["CCC", true]
  ]);
});

test("cleanupStaleRetainedData isolates a failing room so the rest still get reconciled", async () => {
  const results = await roomCleanup.cleanupStaleRetainedData({
    ids: ["AAA", "BAD", "CCC"],
    clearRetainedData: async (id) => { if (id === "BAD") throw new Error("broker timeout"); },
    revokeRoomCredentials: async () => {}
  });
  assert.deepEqual(results, [
    { roomId: "AAA", ok: true },
    { roomId: "BAD", ok: false, error: "broker timeout" },
    { roomId: "CCC", ok: true }
  ], "a failing room must not stop the others");
});

test("cleanupStaleRetainedData does nothing and reports no rooms when the set is empty", async () => {
  let touched = false;
  const results = await roomCleanup.cleanupStaleRetainedData({
    ids: [],
    clearRetainedData: async () => { touched = true; },
    revokeRoomCredentials: async () => { touched = true; }
  });
  assert.deepEqual(results, []);
  assert.equal(touched, false, "no reconcile operation should run for an empty set");
});

test("cleanupStaleRetainedData requires its callbacks", async () => {
  await assert.rejects(
    roomCleanup.cleanupStaleRetainedData({ ids: ["A"], clearRetainedData: async () => {} }),
    /revokeRoomCredentials is required/
  );
  await assert.rejects(
    roomCleanup.cleanupStaleRetainedData({ ids: ["A"], revokeRoomCredentials: async () => {} }),
    /clearRetainedData is required/
  );
});
