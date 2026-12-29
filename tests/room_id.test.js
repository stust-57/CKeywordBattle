"use strict";

const test = require("node:test");
const assert = require("node:assert/strict");
const { validRoomId, parsePlayerTopic } = require("../server/room_id");

test("only six-digit numeric room ids are valid", () => {
  assert.equal(validRoomId("583921"), true);
  for (const value of ["ROOM12", "12345", "1234567", "../1234", "", null]) {
    assert.equal(validRoomId(value), false, String(value));
  }
});

test("game service player topics parse six-digit room ids", () => {
  assert.deepEqual(parsePlayerTopic("ckb/v1/rooms/583921/players/p_abc123/presence"), {
    roomId: "583921", playerId: "p_abc123", kind: "presence"
  });
  assert.deepEqual(parsePlayerTopic("ckb/v1/rooms/583921/players/p_abc123/answer"), {
    roomId: "583921", playerId: "p_abc123", kind: "answer"
  });
  assert.equal(parsePlayerTopic("ckb/v1/rooms/ROOM12/players/p_abc123/presence"), null);
  assert.equal(parsePlayerTopic("ckb/v1/rooms/583921/players/p_abc123/admin"), null);
});
