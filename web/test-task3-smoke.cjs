const assert = require("node:assert/strict");
const fs = require("node:fs");
const vm = require("node:vm");

const config = { nickname: "QAPlayer", apiBase: "https://api.example.test" };
const connections = [];
const requests = [];
const alerts = [];
const ckb = {
  Store: {
    getConfig: () => config,
    saveConfig: () => {}
  },
  GameWs: {
    createClient: () => ({
      connect: (options) => connections.push(options),
      send: () => true,
      disconnect: () => {},
      getState: () => "offline"
    })
  },
  setStatus: () => {},
  esc: (value) => String(value),
  QR: {},
  KEYWORDS: [],
  makeChoiceQuestion: () => ({})
};

const context = {
  CKB: ckb,
  URL,
  URLSearchParams,
  location: { protocol: "https:", origin: "https://pages.example.test", href: "https://pages.example.test/" },
  fetch: async (url, options) => {
    requests.push({ url: String(url), options });
    if (String(url) === "https://api.example.test/api/rooms") {
      return {
        ok: true,
        status: 201,
        json: async () => ({
          roomId: "583921",
          playerId: "host-qa",
          role: "host",
          token: "temporary-room-token"
        })
      };
    }
    if (String(url) === "https://api.example.test/api/rooms/583921/ws-ticket") {
      return {
        ok: true,
        status: 200,
        json: async () => ({ ticket: "one-time-ticket-value-at-least-32-characters" })
      };
    }
    throw new Error("Unexpected request: " + url);
  },
  alert: (message) => alerts.push(String(message)),
  setTimeout,
  clearTimeout,
  setInterval,
  clearInterval,
  console
};
context.window = context;
context.window.CKB = ckb;

const qrSource = fs.readFileSync(require("node:path").join(__dirname, "js/qr.js"), "utf8");
vm.runInNewContext(qrSource, context, { filename: "qr.js" });
const joinUrl = ckb.QR.buildWebJoinUrl("583921", "player", "https://api.example.test");
assert.equal(ckb.QR.parseJoinText(joinUrl).apiBase, "https://api.example.test");
const createUrl = ckb.QR.buildWebCreateUrl("https://api.example.test");
assert.equal(ckb.QR.parseCreateText(createUrl).apiBase, "https://api.example.test");

const source = fs.readFileSync(require("node:path").join(__dirname, "js/task3.js"), "utf8");
assert.match(source, /buildWebJoinUrl\(remote\.roomId, "player", apiBase\)/, "host QR must carry the Worker API base");
vm.runInNewContext(source, context, { filename: "task3.js" });

const createButton = { onclick: null };
const element = {
  innerHTML: "",
  querySelector(selector) {
    return selector === "#t3-create-remote" ? createButton : null;
  },
  querySelectorAll() {
    return [];
  }
};

(async () => {
  ckb.Task3.render(element);
  assert.equal(typeof createButton.onclick, "function", "remote create action should be bound");
  await createButton.onclick();

  assert.deepEqual(alerts, [], "six-digit room code must not be rejected");
  assert.equal(requests.length, 2, "room creation and ticket requests should both be sent");
  assert.equal(requests[0].url, "https://api.example.test/api/rooms");
  assert.equal(requests[1].url, "https://api.example.test/api/rooms/583921/ws-ticket");
  assert.equal(connections.length, 1, "WebSocket connection should be started");
  assert.equal(
    connections[0].url,
    "wss://api.example.test/ws/583921?ticket=one-time-ticket-value-at-least-32-characters"
  );
  console.log("Task 3 frontend smoke test: PASS (create room -> issue ticket -> WebSocket connect)");
})().catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
