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
  const activePlayers = room.players
    ? Array.from(room.players.values()).filter((p) => p.role === 0 && p.online)
    : [];
  const payload = {
    protocol_version: protocolVersion,
    room_id: room.roomId,
    phase: room.phase,
    host_id: room.hostId,
    round_id: room.roundId,
    total_rounds: room.totalRounds,
    countdown_sec: room.timerMs > 0 ? Math.ceil(room.timerMs / 1000) : 0,
    answered_count: activePlayers.filter((p) => p.answered).length,
    total_players: activePlayers.length,
    presenter_mode: Boolean(room.presenterMode)
  };
  if (room.phase === 3 && room.correctWord) {
    payload.correct_answer = room.correctWord;
  }
  return payload;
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

/**
 * Clear the retained `state`/`scoreboard` left behind by rooms that existed in
 * the previous service incarnation (W2.5). For every stale room id it
 * tombstones the retained topics and revokes the room's temporary
 * credentials, one room at a time, so a failure on one room does not stop the
 * rest. Returns a per-room result so the caller can log/report.
 *
 * @param {Object} p
 * @param {Iterable<string>} p.ids stale room ids to reconcile.
 * @param {(id:string)=>Promise<void>} p.clearRetainedData tombstone retained topics for a room.
 * @param {(id:string)=>Promise<void>} p.revokeRoomCredentials revoke a room's credentials.
 * @param {(msg:string)=>void} [p.log]
 * @param {(msg:string)=>void} [p.logError]
 * @returns {Promise<Array<{roomId:string, ok:boolean, error?:string}>>}
 */
async function cleanupStaleRetainedData({ ids, clearRetainedData, revokeRoomCredentials, log = () => {}, logError = () => {} }) {
  if (typeof clearRetainedData !== "function") throw new TypeError("clearRetainedData is required");
  if (typeof revokeRoomCredentials !== "function") throw new TypeError("revokeRoomCredentials is required");
  const results = [];
  for (const id of ids || []) {
    try {
      await clearRetainedData(id);
      await revokeRoomCredentials(id);
      results.push({ roomId: id, ok: true });
      log(`[ckb-service] Startup: cleared retained data and credentials for stale room ${id}`);
    } catch (err) {
      results.push({ roomId: id, ok: false, error: err.message });
      logError(`[ckb-service] Startup: failed to reconcile stale room ${id}: ${err.message}`);
    }
  }
  return results;
}

module.exports = {
  buildStatePayload,
  buildScoreboardPayload,
  publishAsync,
  clearRetainedRoomData,
  finishRoom,
  cleanupStaleRetainedData
};
