/*
 * C Keyword Battle - Authoritative MQTT Game Service (ckb/v1)
 *
 * Security invariants:
 *  - Credentials come ONLY from environment variables (MQTT_URL, MQTT_USER, MQTT_PASS).
 *  - Broker only transports messages; THIS service validates answers, checks
 *    spectator read-only rules, deduplicates answer_id, ignores client timestamps,
 *    and computes authoritative scores and rankings.
 *  - Reuses the exact 44-keyword C11 bank from ../web/js/data.js.
 */
"use strict";

const mqtt = require("mqtt");
const { createDynamicSecurityManager } = require("./dynamic_security");
const { createCredentialApiServer } = require("./credential_api");
global.window = { CKB: {} };
global.CKB = global.window.CKB;
require("../web/js/data.js");

const KEYWORDS = CKB.KEYWORDS;
const PROTO_VERSION = 1;
const MAX_PAYLOAD = 2048;
const COUNTDOWN_MS = 3000;
const ROUND_END_MS = 1500;
const DEFAULT_ROUNDS = 5;
const DEFAULT_TIME_LIMIT_MS = 12000;
const TICK_MS = 250;

const MQTT_URL = process.env.MQTT_URL;
const MQTT_USER = process.env.MQTT_USER || "";
const MQTT_PASS = process.env.MQTT_PASS || "";
const DYNSEC_URL = process.env.DYNSEC_URL || MQTT_URL;
const DYNSEC_USER = process.env.DYNSEC_USER;
const DYNSEC_PASS = process.env.DYNSEC_PASS;

if (!MQTT_URL) {
  console.error("ERROR: MQTT_URL env var is required (e.g. mqtts://your-domain:8883)");
  process.exit(1);
}

const rooms = new Map();
const credentialManager = createDynamicSecurityManager({
  mqtt, url: DYNSEC_URL, username: DYNSEC_USER, password: DYNSEC_PASS
});

function validRoomId(s) { return typeof s === "string" && /^[A-Z0-9]{4,12}$/.test(s); }
function validPlayerId(s) { return typeof s === "string" && /^[A-Za-z0-9_-]{1,24}$/.test(s); }
function validNick(s) {
  return typeof s === "string" && s.trim().length >= 1 && Buffer.byteLength(s, "utf8") <= 32 &&
    !/[\x00-\x1f\x7f"\\]/.test(s);
}

function getOrCreateRoom(roomId, creatorId) {
  if (!rooms.has(roomId)) {
    rooms.set(roomId, {
      roomId,
      hostId: creatorId || "",
      phase: 0, // 0=LOBBY, 1=COUNTDOWN, 2=PLAYING, 3=ROUND_END, 4=FINISHED
      roundId: 0,
      totalRounds: DEFAULT_ROUNDS,
      timeLimitMs: DEFAULT_TIME_LIMIT_MS,
      timerMs: 0,
      currentQ: null,
      players: new Map(),
      seenAnswers: new Set()
    });
  }
  return rooms.get(roomId);
}

function publishJson(client, topic, obj, retain = false, callback) {
  const payload = JSON.stringify(obj);
  if (payload.length > MAX_PAYLOAD) {
    if (callback) callback(new Error("MQTT payload too large"));
    return;
  }
  client.publish(topic, payload, { qos: 1, retain }, callback);
}

function broadcastState(client, r, retain = true) {
  publishJson(client, `ckb/v1/rooms/${r.roomId}/state`, {
    protocol_version: PROTO_VERSION,
    room_id: r.roomId,
    phase: r.phase,
    host_id: r.hostId,
    round_id: r.roundId,
    total_rounds: r.totalRounds,
    countdown_sec: r.timerMs > 0 ? Math.ceil(r.timerMs / 1000) : 0
  }, true);
}

function broadcastQuestion(client, r) {
  if (!r.currentQ) return;
  publishJson(client, `ckb/v1/rooms/${r.roomId}/question`, {
    protocol_version: PROTO_VERSION,
    room_id: r.roomId,
    round_id: r.roundId,
    question_id: r.roundId,
    keyword_id: r.currentQ.keywordId,
    options: r.currentQ.options,
    time_limit_ms: Math.max(1000, r.timerMs)
  }, false);
}

function broadcastScoreboard(client, r, retain = true) {
  const list = Array.from(r.players.values())
    .filter((p) => p.role === 0)
    .sort((a, b) => b.score - a.score || b.correct - a.correct || a.playerId.localeCompare(b.playerId))
    .map((p, i) => ({
      rank: i + 1,
      player_id: p.playerId,
      nickname: p.nickname,
      score: p.score,
      correct: p.correct
    }));
  publishJson(client, `ckb/v1/rooms/${r.roomId}/scoreboard`, {
    protocol_version: PROTO_VERSION,
    room_id: r.roomId,
    round_id: r.roundId,
    ranking: list
  }, true);
}

function clearRetainedRoomData(client, roomId) {
  const topics = [
    `ckb/v1/rooms/${roomId}/state`,
    `ckb/v1/rooms/${roomId}/scoreboard`
  ];
  return Promise.all(topics.map(topic => new Promise((resolve, reject) => {
    client.publish(topic, "", { qos: 1, retain: true }, err => err ? reject(err) : resolve());
  })));
}

async function finishRoom(client, r) {
  const roomId = r.roomId;
  // Connected participants receive the final state and ranking as live messages.
  // Then retained snapshots are tombstoned immediately (0-minute retention).
  broadcastState(client, r, false);
  broadcastScoreboard(client, r, false);
  try {
    await clearRetainedRoomData(client, roomId);
    await credentialManager.revokeRoomCredentials(roomId);
    rooms.delete(roomId);
    console.log(`[ckb-service] Room ${roomId} cleaned up (retention=0)`);
  } catch (err) {
    console.error(`[ckb-service] Room ${roomId} cleanup failed:`, err.message);
  }
}

function beginNextRound(client, r) {
  r.roundId++;
  r.currentQ = CKB.makeChoiceQuestion();
  for (const p of r.players.values()) p.answered = false;
  r.phase = 2; // PLAYING
  r.timerMs = r.timeLimitMs;
  broadcastState(client, r);
  broadcastQuestion(client, r);
}

function maybeStartGame(client, r) {
  if (r.phase !== 0) return;
  const players = Array.from(r.players.values()).filter((p) => p.role === 0 && p.online);
  if (players.length >= 2 && players.every((p) => p.ready)) {
    for (const p of r.players.values()) {
      p.score = 0; p.correct = 0; p.streak = 0; p.answered = false;
    }
    r.seenAnswers.clear();
    r.roundId = 0;
    r.phase = 1; // COUNTDOWN
    r.timerMs = COUNTDOWN_MS;
    broadcastState(client, r);
    broadcastScoreboard(client, r);
  }
}

const client = mqtt.connect(MQTT_URL, {
  username: MQTT_USER || undefined,
  password: MQTT_PASS || undefined,
  reconnectPeriod: 3000,
  clean: true
});

let brokerConnected = false;
let dynsecReady = false;
let apiStarted = false;

function startCredentialApiWhenReady() {
  if (!brokerConnected || !dynsecReady || apiStarted) return;
  apiStarted = true;
  const api = createCredentialApiServer({
    credentialManager,
    rooms,
    createRoom: roomId => getOrCreateRoom(roomId, ""),
    webOrigin: process.env.WEB_ORIGIN || "",
    rateLimit: Number(process.env.API_RATE_LIMIT) || 30
  });
  const port = Number(process.env.API_PORT) || 3000;
  const host = process.env.API_HOST || "127.0.0.1";
  api.listen(port, host, () => console.log(`[ckb-api] Credential API listening on ${host}:${port}`));
}

client.on("connect", () => {
  brokerConnected = true;
  console.log(`[ckb-service] Connected to ${MQTT_URL}`);
  client.subscribe("ckb/v1/rooms/+/players/+/presence", { qos: 1 });
  client.subscribe("ckb/v1/rooms/+/players/+/answer", { qos: 1 });
  startCredentialApiWhenReady();
});

client.on("error", (err) => console.error("[ckb-service] MQTT error:", err.message));

credentialManager.ready.then(() => {
  dynsecReady = true;
  startCredentialApiWhenReady();
}).catch(err => {
  console.error("[ckb-api] Dynamic Security initialization failed:", err.message);
  process.exit(1);
});

client.on("message", (topic, buf) => {
  if (buf.length === 0 || buf.length > MAX_PAYLOAD) return;
  const m = topic.match(/^ckb\/v1\/rooms\/([A-Z0-9]{4,12})\/players\/([A-Za-z0-9_-]{1,24})\/(presence|answer)$/);
  if (!m) return;
  const [, roomId, topicPlayerId, kind] = m;

  let msg;
  try { msg = JSON.parse(buf.toString("utf8")); } catch { return; }
  if (!msg || msg.protocol_version !== PROTO_VERSION) return;
  if (msg.room_id !== roomId || msg.player_id !== topicPlayerId) return;

  if (kind === "presence") {
    if (!validRoomId(roomId) || !validPlayerId(topicPlayerId) || !validNick(msg.nickname)) return;
    const role = msg.role === 1 ? 1 : 0;
    const r = getOrCreateRoom(roomId, role === 0 ? topicPlayerId : "");
    if (!r.hostId && role === 0 && msg.online) r.hostId = topicPlayerId;
    if (!msg.online) {
      r.players.delete(topicPlayerId);
      if (r.hostId === topicPlayerId) {
        const nextHost = Array.from(r.players.values()).find((p) => p.role === 0);
        r.hostId = nextHost ? nextHost.playerId : "";
      }
    } else {
      const prev = r.players.get(topicPlayerId) || { score: 0, correct: 0, streak: 0, answered: false };
      r.players.set(topicPlayerId, {
        ...prev,
        playerId: topicPlayerId,
        nickname: msg.nickname.trim(),
        role,
        ready: Boolean(msg.ready),
        online: true
      });
    }
    broadcastState(client, r);
    broadcastScoreboard(client, r);
    maybeStartGame(client, r);
    return;
  }

  // Answer handling (authoritative)
  const r = rooms.get(roomId);
  if (!r || r.phase !== 2 || r.timerMs <= 0) return;
  if (msg.round_id !== r.roundId) return;
  const p = r.players.get(topicPlayerId);
  if (!p || p.role === 1) return; // Spectators are strictly read-only
  if (!validPlayerId(msg.answer_id)) return;

  const dedupKey = `${roomId}:${r.roundId}:${topicPlayerId}:${msg.answer_id}`;
  if (r.seenAnswers.has(dedupKey) || p.answered) return;
  r.seenAnswers.add(dedupKey);
  p.answered = true;

  const expected = KEYWORDS[r.currentQ.keywordId].word.toLowerCase();
  const given = String(msg.answer || "").trim().toLowerCase();
  if (given === expected) {
    const bonus = Math.min(p.streak * 10, 50);
    p.score += 100 + bonus;
    p.correct++;
    p.streak++;
  } else {
    p.streak = 0;
  }
  broadcastScoreboard(client, r);

  const activePlayers = Array.from(r.players.values()).filter((x) => x.role === 0 && x.online);
  if (activePlayers.length > 0 && activePlayers.every((x) => x.answered)) {
    r.phase = 3; // ROUND_END
    r.timerMs = ROUND_END_MS;
    broadcastState(client, r);
  }
});

setInterval(() => {
  for (const r of rooms.values()) {
    if (r.phase === 0 || r.phase === 4) continue;
    r.timerMs -= TICK_MS;
    if (r.timerMs > 0) continue;
    if (r.phase === 1) {
      beginNextRound(client, r);
    } else if (r.phase === 2) {
      for (const p of r.players.values()) if (p.role === 0 && !p.answered) p.streak = 0;
      r.phase = 3;
      r.timerMs = ROUND_END_MS;
      broadcastState(client, r);
      broadcastScoreboard(client, r);
    } else if (r.phase === 3) {
      if (r.roundId >= r.totalRounds) {
        r.phase = 4; // FINISHED
        r.timerMs = 0;
        void finishRoom(client, r);
      } else {
        beginNextRound(client, r);
      }
    }
  }
}, TICK_MS);
