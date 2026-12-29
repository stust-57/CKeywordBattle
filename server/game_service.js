/*
 * C Keyword Battle - Authoritative MQTT Game Service (ckb/v1)
 *
 * Security invariants:
 *  - Temporary player credentials are issued by Mosquitto Dynamic Security.
 *  - Broker only transports messages; THIS service validates answers, checks
 *    spectator read-only rules, deduplicates answer_id, ignores client timestamps,
 *    and computes authoritative scores and rankings.
 *  - Reuses the exact 44-keyword C11 bank from ../web/js/data.js.
 */
"use strict";

const mqtt = require("mqtt");
const fs = require("fs");
const path = require("path");
const { createDynamicSecurityManager } = require("./dynamic_security");
const { createCredentialApiServer } = require("./credential_api");
const { createRetainedRegistry } = require("./retained_state");
const {
  buildStatePayload,
  buildScoreboardPayload,
  clearRetainedRoomData,
  cleanupStaleRetainedData,
  finishRoom: runRoomCleanup
} = require("./room_cleanup");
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
const BROKER_PROVIDER = String(process.env.BROKER_PROVIDER || "mosquitto-dynsec").toLowerCase();
const DYNSEC_URL = process.env.DYNSEC_URL || MQTT_URL;
const DYNSEC_USER = process.env.DYNSEC_USER;
const DYNSEC_PASS = process.env.DYNSEC_PASS;

if (!MQTT_URL) {
  console.error("ERROR: MQTT_URL env var is required (e.g. mqtts://your-domain:8883)");
  process.exit(1);
}

const rooms = new Map();
if (BROKER_PROVIDER !== "mosquitto-dynsec") {
  throw new Error("This W2 build supports only BROKER_PROVIDER=mosquitto-dynsec");
}
const credentialManager = createDynamicSecurityManager({
  mqtt, url: DYNSEC_URL, username: DYNSEC_USER, password: DYNSEC_PASS
});

// W2.5: retained `state`/`scoreboard` outlive this process on the broker,
// so we persist which room ids own retained data. A restarted process loads that set, tombstones each room and
// revokes its credentials, then starts clean. Path via CKB_STATE_FILE.
const STATE_FILE = process.env.CKB_STATE_FILE || "/var/lib/ckb-service/rooms.json";
const stateRegistry = createRetainedRegistry({
  read: () => { try { return fs.readFileSync(STATE_FILE, "utf8"); } catch { return null; } },
  write: (s) => { fs.mkdirSync(path.dirname(STATE_FILE), { recursive: true }); fs.writeFileSync(STATE_FILE, s, "utf8"); },
  log: (m) => console.log(m),
  logError: (m) => console.error(m)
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
    stateRegistry.track(roomId); // W2.5: from now on this room owns retained data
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

function broadcastState(client, r, retain = true, callback) {
  publishJson(client, `ckb/v1/rooms/${r.roomId}/state`, buildStatePayload(r, PROTO_VERSION), retain, callback);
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

function broadcastScoreboard(client, r, retain = true, callback) {
  publishJson(client, `ckb/v1/rooms/${r.roomId}/scoreboard`, buildScoreboardPayload(r, PROTO_VERSION), retain, callback);
}

async function finishRoom(client, r) {
  await runRoomCleanup({
    client,
    room: r,
    rooms,
    credentialManager,
    protocolVersion: PROTO_VERSION,
    maxPayload: MAX_PAYLOAD,
    log: (msg) => console.log(msg),
    logError: (msg) => console.error(msg)
  });
  // W2.5: only untrack when the room was actually dropped (i.e. cleanup
  // succeeded). If it failed the room stays in `rooms` and stays tracked so a
  // later finishRoom or the next startup can still reconcile its retained data.
  if (!rooms.has(r.roomId)) stateRegistry.untrack(r.roomId);
}

function beginNextRound(client, r) {
  r.roundId++;
  r.currentQ = CKB.makeChoiceQuestion();
  r.correctWord = KEYWORDS[r.currentQ.keywordId].word;
  for (const p of r.players.values()) p.answered = false;
  r.phase = 2; // PLAYING
  r.timerMs = r.timeLimitMs;
  broadcastState(client, r);
  broadcastQuestion(client, r);
}

function beginGame(client, r) {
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

function maybeStartGame(client, r) {
  if (r.phase !== 0 || r.presenterMode) return;
  const players = Array.from(r.players.values()).filter((p) => p.role === 0 && p.online);
  if (players.length >= 2 && players.every((p) => p.ready)) {
    beginGame(client, r);
  }
}

function startPresenterRoom(client, r) {
  if (!r || r.phase !== 0) return { ok: false, status: 409, error: "房間不在等待大廳階段" };
  const players = Array.from(r.players.values()).filter((p) => p.role === 0 && p.online);
  if (players.length < 1) return { ok: false, status: 400, error: "至少需要 1 名玩家加入才能開始比賽" };
  beginGame(client, r);
  return { ok: true };
}

const client = mqtt.connect(MQTT_URL, {
  username: MQTT_USER || undefined,
  password: MQTT_PASS || undefined,
  reconnectPeriod: 3000,
  clean: true
});

let brokerConnected = false;
let credentialManagerReady = false;
let apiStarted = false;
let didStartupCleanup = false;

function startCredentialApiWhenReady() {
  if (!brokerConnected || !credentialManagerReady || apiStarted) return;
  if (!process.env.MQTT_WS_HOST) {
    console.error("[ckb-api] MQTT_WS_HOST is required; refusing to issue credentials without a broker WebSocket endpoint.");
    return;
  }
  apiStarted = true;
  const api = createCredentialApiServer({
    credentialManager,
    rooms,
    createRoom: roomId => getOrCreateRoom(roomId, ""),
    startRoom: roomId => startPresenterRoom(client, rooms.get(roomId)),
    webOrigin: process.env.WEB_ORIGIN || "",
    mqttHost: process.env.MQTT_WS_HOST || "",
    mqttWsPort: Number(process.env.MQTT_WS_PORT) || 8443,
    mqttWsTls: String(process.env.MQTT_WS_TLS || "true") !== "false",
    rateLimit: Number(process.env.API_RATE_LIMIT) || 30
  });
  const port = Number(process.env.API_PORT) || 3000;
  const host = process.env.API_HOST || "127.0.0.1";
  api.listen(port, host, () => console.log(`[ckb-api] Credential API listening on ${host}:${port}`));
}

// W2.5: on the first broker connection of this process, reconcile the retained
// data the previous incarnation left behind: tombstone each stale room's
// retained topics and revoke its credentials, then reset the registry. Runs
// exactly once; later reconnects are no-ops.
async function runStartupCleanup() {
  if (didStartupCleanup || !brokerConnected || !credentialManagerReady) return;
  didStartupCleanup = true;
  const staleIds = stateRegistry.load();
  if (staleIds.length > 0) {
    await cleanupStaleRetainedData({
      ids: staleIds,
      clearRetainedData: (id) => clearRetainedRoomData(client, id, { maxPayload: MAX_PAYLOAD }),
      revokeRoomCredentials: (id) => credentialManager.revokeRoomCredentials(id),
      log: (m) => console.log(m),
      logError: (m) => console.error(m)
    });
  }
  stateRegistry.reset();
}

async function onReady() {
  if (!brokerConnected || !credentialManagerReady) return;
  await runStartupCleanup();
  startCredentialApiWhenReady();
}

client.on("connect", () => {
  brokerConnected = true;
  console.log(`[ckb-service] Connected to ${MQTT_URL}`);
  client.subscribe("ckb/v1/rooms/+/players/+/presence", { qos: 1 });
  client.subscribe("ckb/v1/rooms/+/players/+/answer", { qos: 1 });
  onReady();
});

client.on("error", (err) => console.error("[ckb-service] MQTT error:", err.message));

credentialManager.ready.then(() => {
  credentialManagerReady = true;
  onReady();
}).catch(err => {
  console.error("[ckb-api] Credential manager initialization failed:", err.message);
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
      if (r.joinReservations instanceof Set) r.joinReservations.delete(topicPlayerId);
      r.players.delete(topicPlayerId);
      if (r.hostId === topicPlayerId) {
        const nextHost = Array.from(r.players.values()).find((p) => p.role === 0);
        r.hostId = nextHost ? nextHost.playerId : "";
      }
    } else {
      if (r.joinReservations instanceof Set) r.joinReservations.delete(topicPlayerId);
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
  }
  broadcastState(client, r);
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
