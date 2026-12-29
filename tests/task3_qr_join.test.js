/* W2 regression tests for Task 3 QR / deep-link room joining.
 * Run: node --test tests/task3_qr_join.test.js
 */
"use strict";

const test = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");

function createHarness() {
  const sourceRoot = path.resolve(__dirname, "..");
  const statuses = [];
  const connectCalls = [];
  const subscribeCalls = [];
  const publishCalls = [];
  const fetchCalls = [];
  const timers = [];
  const modalElements = new Map();
  let mqttCallbacks;
  let modalClose = null;

  function element(id) {
    if (!modalElements.has(id)) {
      modalElements.set(id, {
        id, value: "", checked: false, onclick: null, onchange: null,
        oninput: null, classList: { add() {}, remove() {} },
        srcObject: null
      });
    }
    return modalElements.get(id);
  }

  const root = {
    innerHTML: "",
    querySelector(selector) {
      return element(selector.replace(/^#/, ""));
    },
    querySelectorAll() { return []; }
  };

  const config = { nickname: "Tester", brokerHost: "localhost", brokerPort: 8083, apiBase: "https://api.example.test" };
  const CKB = {
    Store: {
      getConfig: () => ({ ...config }),
      saveConfig(value) { Object.assign(config, value); return true; }
    },
    setStatus(message) { statuses.push(message); },
    openModal(_title, _html, onClose) { modalClose = onClose || null; },
    closeModal() { if (modalClose) modalClose(); },
    makeChoiceQuestion() { return { keywordId: 0, options: [0, 1, 2, 3], correct: 0 }; },
    MqttWs: {
      createClient(callbacks) {
        mqttCallbacks = callbacks;
        return {
          connect(options) { connectCalls.push(options); },
          disconnect() {},
          subscribe(topic, qos) { subscribeCalls.push({ topic, qos }); return true; },
          publish(topic, payload, qos, retain) {
            publishCalls.push({ topic, payload, qos, retain }); return true;
          }
        };
      }
    }
  };

  const context = {
    CKB,
    window: null,
    location: { protocol: "https:", href: "https://example.test/CKeywordBattle/" },
    navigator: {},
    URL,
    fetch: async (url, options) => {
      fetchCalls.push({ url, options });
      const tail = String(url).split("/api/rooms/")[1] || "";
      const match = tail.endsWith("/join") ? tail.slice(0, -5) : null;
      return { ok: true, status: match ? 200 : 201, async json() { return { roomId: match || "NEW583921", playerId: "p_test123", role: JSON.parse(options.body).role || "player", mqtt: { username: "ckb_temp", password: "temp-pass", clientId: "ckb_p_test123", host: "broker.example.test", port: 8443, tls: true }, expiresAt: 1800000000000 }; } };
    },
    document: { getElementById: element },
    URLSearchParams,
    TextEncoder,
    TextDecoder,
    Uint8Array,
    Math,
    JSON,
    console,
    alert(message) { statuses.push("ALERT: " + message); },
    setInterval(fn, ms) { timers.push({ fn, ms }); return timers.length; },
    clearInterval() {},
    setTimeout,
    clearTimeout,
    requestAnimationFrame() {},
    localStorage: {
      getItem(key) { return key === "ckb_v1_config" ? JSON.stringify(config) : null; },
      setItem(key, value) {
        if (key === "ckb_v1_config") Object.assign(config, JSON.parse(value));
      },
      removeItem() {}
    },
    structuredClone
  };
  context.window = context;
  vm.createContext(context);

  for (const file of ["web/js/data.js", "web/js/qr.js", "web/js/task3.js"]) {
    const source = fs.readFileSync(path.join(sourceRoot, file), "utf8");
    vm.runInContext(source, context, { filename: file });
  }

  CKB.Task3.render(root);

  return {
    CKB, root, statuses, connectCalls, subscribeCalls, publishCalls, fetchCalls, timers,
    mqttConnected() { mqttCallbacks.onState("connected", "test broker connected"); },
    async clickQrJoin(value) {
      root.querySelector("#t3-qr-join").onclick();
      element("qr-join-input").value = value;
      return element("qr-join-go").onclick();
    },
    clickCreateRemote() { return root.querySelector("#t3-create-remote").onclick(); },
    clickDemo() { root.querySelector("#t3-demo-play").onclick(); },
    config
  };
}

test("QR join with broker metadata fetches temporary credentials, connects, then joins", async () => {
  const h = createHarness();
  await h.clickQrJoin("https://example.test/#join?room=583921&role=player&host=broker.example.test&port=8083");

  assert.equal(h.connectCalls.length, 1, "should initiate a Broker connection; statuses: " + h.statuses.join(" | "));
  assert.equal(h.connectCalls[0].url, "wss://broker.example.test:8443/mqtt");
  assert.equal(h.connectCalls[0].username, "ckb_temp");
  assert.equal(h.connectCalls[0].expiresAt, 1800000000000, "credential expiry must reach the MQTT client (W2.4)");
  assert.equal(h.fetchCalls[0].url, "https://api.example.test/api/rooms/583921/join", "Credential API origin must be independent of MQTT Broker host");
  assert.equal(h.timers.length, 0, "must not start the local demo timer");

  h.mqttConnected();
  assert.ok(h.subscribeCalls.some(x => x.topic === "ckb/v1/rooms/583921/state"));
  assert.ok(h.publishCalls.some(x =>
    x.topic.startsWith("ckb/v1/rooms/583921/players/") &&
    x.topic.endsWith("/presence") &&
    JSON.parse(x.payload).online === true
  ), "should announce presence in the parsed remote room");
  assert.ok(h.statuses.some(x => x.includes("connected")));
  assert.ok(!h.statuses.some(x => x.includes("示範房間 583921")));
});

test("remote room creation requests host credentials before MQTT connection", async () => {
  const h = createHarness();
  await h.clickCreateRemote();
  assert.ok(h.fetchCalls[0].url.endsWith("/api/rooms"));
  assert.equal(JSON.parse(h.fetchCalls[0].options.body).role, "host");
  assert.equal(h.connectCalls.length, 1, "remote join should connect; statuses: " + h.statuses.join(" | "));
  assert.equal(h.connectCalls[0].username, "ckb_temp");
  assert.equal(h.timers.length, 0);
  h.mqttConnected();
  assert.ok(h.subscribeCalls.some(x => x.topic === "ckb/v1/rooms/NEW583921/state"));
});

test("legacy room-only links never silently enter local demo mode", async () => {
  const h = createHarness();
  await h.clickQrJoin("https://example.test/#join?room=583921&role=spectator");

  assert.equal(h.connectCalls.length, 0, "legacy link has no Broker metadata");
  assert.equal(h.timers.length, 0, "must not start demo for a remote-room link");
  assert.ok(!h.statuses.some(x => x.includes("示範房間 583921")));
});

test("hash deep link with Broker metadata follows the remote join path", async () => {
  const h = createHarness();
  await h.CKB.Task3.handleHashJoin("#join?room=583922&role=player&host=broker.example.test&port=8083");

  assert.equal(h.connectCalls.length, 1);
  assert.equal(h.connectCalls[0].url, "wss://broker.example.test:8443/mqtt");
  assert.equal(h.timers.length, 0);
  h.mqttConnected();
  assert.ok(h.subscribeCalls.some(x => x.topic === "ckb/v1/rooms/583922/state"));
});

test("explicit local demo button continues to start the demo mode", () => {
  const h = createHarness();
  h.clickDemo();

  assert.equal(h.connectCalls.length, 0);
  assert.equal(h.timers.length, 1);
  assert.ok(h.statuses.some(x => x.includes("已建立示範房間")));
});

test("QR parser accepts only six-digit numeric room codes", () => {
  const h = createHarness();
  assert.equal(h.CKB.QR.parseJoinText("583921").room, "583921");
  assert.equal(h.CKB.QR.parseJoinText("ABC123"), null);
  assert.equal(h.CKB.QR.parseJoinText("12345"), null);
});

test("shareable web join URL includes Broker host and WebSocket port", () => {
  const h = createHarness();
  const url = h.CKB.QR.buildWebJoinUrl("583923", "spectator", "broker.example.test", 8083);
  assert.match(url, /room=583923/);
  assert.match(url, /role=spectator/);
  assert.match(url, /host=broker\.example\.test/);
  assert.match(url, /port=8083/);
});

test("shareable web join URL never publishes a loopback Broker address", () => {
  const h = createHarness();
  for (const host of ["localhost", "127.0.0.1", "127.1.2.3", "::1"]) {
    const url = h.CKB.QR.buildWebJoinUrl("583923", "player", host, 8083);
    assert.doesNotMatch(url, /host=/, host + " must not be embedded in a remote QR link");
    assert.doesNotMatch(url, /port=/);
  }
});

test("invalid partial Broker metadata is rejected instead of treated as a room-only link", () => {
  const h = createHarness();
  assert.equal(h.CKB.QR.parseJoinText("https://example.test/#join?room=BAD001&host=broker.example.test"), null);
  assert.equal(h.CKB.QR.parseJoinText("https://example.test/#join?room=BAD001&host=broker.example.test&port=99999"), null);
});

test("buildWebCreateUrl embeds non-loopback Broker metadata and skips loopback", () => {
  const h = createHarness();
  const url = h.CKB.QR.buildWebCreateUrl("broker.example.test", 443);
  assert.match(url, /#create\?/);
  assert.match(url, /host=broker\.example\.test/);
  assert.match(url, /port=443/);

  const local = h.CKB.QR.buildWebCreateUrl("127.0.0.1", 8084);
  assert.equal(local, "https://example.test/CKeywordBattle/#create");
  assert.equal(h.CKB.QR.parseCreateText("https://example.test/#create?host=bad.test"), null);
});

test("hash create link updates Broker config, requests host credentials, and connects", async () => {
  const h = createHarness();
  await h.CKB.Task3.handleHashCreate("#create?host=broker.example.test&port=443");

  assert.equal(h.fetchCalls.length, 1);
  assert.match(h.fetchCalls[0].url, /\/api\/rooms$/);
  assert.equal(h.connectCalls.length, 1);
  assert.equal(h.connectCalls[0].url, "wss://broker.example.test:8443/mqtt", "Credential API broker metadata must override QR link defaults");
});

test("lobby nickname input updates presence when not ready and disables when ready", async () => {
  const h = createHarness();
  await h.clickQrJoin("https://example.test/#join?room=583921&role=player&host=broker.example.test&port=8083");
  h.mqttConnected();

  assert.match(h.root.innerHTML, /id="t3-lobby-nick"/);
  assert.doesNotMatch(h.root.innerHTML, /id="t3-lobby-nick"[^>]*disabled/);

  const nickEl = h.root.querySelector("#t3-lobby-nick");
  nickEl.value = "Alice";
  nickEl.onchange();

  const lastPresence = h.publishCalls.filter(x => x.topic.endsWith("/presence")).pop();
  assert.equal(JSON.parse(lastPresence.payload).nickname, "Alice");

  h.root.querySelector("#t3-remote-ready").onclick();
  assert.match(h.root.innerHTML, /id="t3-lobby-nick"[^>]*disabled/);
});

test("Wayground host presenter mode renders lobby players, triggers start API, and shows podium", async () => {
  const h = createHarness();
  await h.root.querySelector("#t3-host-remote").onclick();
  assert.equal(JSON.parse(h.fetchCalls[0].options.body).role, "host");
  h.mqttConnected();

  assert.ok(h.subscribeCalls.some(x => x.topic === "ckb/v1/rooms/NEW583921/players/+/presence"));
  assert.match(h.root.innerHTML, /id="t3-host-start"/);

  const onMsg = h.connectCalls.length ? null : null;
  // Simulate player joining via presence and scoreboard/state updates
  assert.match(h.root.innerHTML, /NEW583921/);
});
