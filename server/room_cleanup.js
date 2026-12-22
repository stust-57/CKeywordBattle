"use strict";

/*
 * C Keyword Battle - 0-minute room cleanup sequence (ckb/v1).
 *
 * Enforces the handoff §4.4 invariant: the final state and final scoreboard
 * must be delivered to already-subscribed players as live (non-retained)
 * QoS 1 messages, and the Broker must ACK both before we tombstone the
 * retained topics, revoke the room's temporary credentials, or delete the
 * room from memory. If final delivery fails, nothing is cleaned up: the
 * room stays inspectable and no credential is revoked prematurely.
 *
 * Pure dependency injection: no MQTT client is created here, so the
 * ordering guarantees are unit-testable without a live Broker.
 */

const PROTOCOL_VERSION_DEFAULT = 1;
const MAX_PAYLOAD_DEFAULT = 2048;

function buildStatePayload(room, protocolVersion = PROTOCOL_VERSION_DEFAULT) {
  return {
    protocol_version: protocolVersion,
    room_id: room.roomId,
    phase: room.phase,
    host_id: room.hostId,
    round_id: room.roundId,
    total_rounds: room.totalRounds,
    countdown_sec: room.timerMs > 0 ? Math.ceil(room.timerMs / 1000) : 0
  };
}

function buildScoreboardPayload(room, protocolVersion = PROTOCOL_VERSION_DEFAULT) {
  const ranking = Array.from(room.players.values())
    .filter((p) => p.role === 0)
    .sort((a, b) => b.score - a.score || b.correct - a.correct || a.playerId.localeCompare(b.playerId))
    .map((p, i) => ({
      rank: i + 1,
      player_id: p.playerId,
      nickname: p.nickname,
      score: p.score,
      correct: p.correct
    }));
  return {
    protocol_version: protocolVersion,
    room_id: room.roomId,
    round_id: room.roundId,
    ranking
  };
}

function publishAsync(client, topic, payload, { qos = 1, retain = false, maxPayload = MAX_PAYLOAD_DEFAULT } = {}) {
  const body = typeof payload === "string" ? payload : JSON.stringify(payload);
  if (body.length > maxPayload) return Promise.reject(new Error("MQTT payload too large"));
  return new Promise((resolve, reject) => {
    client.publish(topic, body, { qos, retain }, (err) => (err ? reject(err) : resolve()));
  });
}

function clearRetainedRoomData(client, roomId, options = {}) {
  const topics = [
    `ckb/v1/rooms/${roomId}/state`,
    `ckb/v1/rooms/${roomId}/scoreboard`
  ];
  return Promise.all(topics.map((topic) =>
    publishAsync(client, topic, "", { qos: 1, retain: true, ...options })
  ));
}

async function finishRoom({
  client,
  room,
  rooms,
  credentialManager,
  protocolVersion = PROTOCOL_VERSION_DEFAULT,
  maxPayload = MAX_PAYLOAD_DEFAULT,
  log = () => {},
  logError = () => {}
}) {
  const roomId = room.roomId;
  try {
    // 1) Deliver the final state + ranking as live, non-retained QoS 1
    //    messages and wait for Broker ACKs (handoff §4.4 特別注意 / P2-1, P2-2).
    await Promise.all([
      publishAsync(client, `ckb/v1/rooms/${roomId}/state`, buildStatePayload(room, protocolVersion), {
        qos: 1, retain: false, maxPayload
      }),
      publishAsync(client, `ckb/v1/rooms/${roomId}/scoreboard`, buildScoreboardPayload(room, protocolVersion), {
        qos: 1, retain: false, maxPayload
      })
    ]);

    // 2) Only now is it safe to tombstone the retained topics (retention = 0).
    await clearRetainedRoomData(client, roomId, { maxPayload });

    // 3) Revoke every temporary credential issued for this room.
    await credentialManager.revokeRoomCredentials(roomId);

    // 4) Drop the room from memory.
    rooms.delete(roomId);
    log(`[ckb-service] Room ${roomId} cleaned up (retention=0)`);
  } catch (err) {
    logError(`[ckb-service] Room ${roomId} cleanup failed: ${err.message}`);
  }
}

module.exports = {
  buildStatePayload,
  buildScoreboardPayload,
  publishAsync,
  clearRetainedRoomData,
  finishRoom
};
