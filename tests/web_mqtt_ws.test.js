/* W2.4 regression tests: web/js/mqtt_ws.js must stop replaying expired credentials.
 * Run: node --test tests/web_mqtt_ws.test.js  (wired into server npm test)
 *
 * The browser IIFE is loaded in a vm sandbox with a fake WebSocket and recorded
 * timers, so we can drive network drops / CONNACK results deterministically.
 */
"use strict";

const test = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");

const SOURCE_ROOT = path.resolve(__dirname, "..");

function makeHarness() {
  const fakeInstances = [];
  function FakeWebSocket(url) {
    this.url = url;
    this.readyState = 0; // CONNECTING
    this.sent = [];
    this._open = null; this._message = null; this._error = null; this._close = null;
    // Wire the handler assignments that mqtt_ws.js makes.
    const self = this;
    Object.defineProperties(this, {
      onopen: { set(fn) { this._open = fn; }, get() { return this._open; } },
      onmessage: { set(fn) { this._message = fn; }, get() { return this._message; } },
      onerror: { set(fn) { this._error = fn; }, get() { return this._error; } },
      onclose: { set(fn) { this._close = fn; }, get() { return this._close; } }
    });
    fakeInstances.push(this);
  }
  FakeWebSocket.prototype.send = function (data) { this.sent.push(data); };
  FakeWebSocket.prototype.close = function () { this.readyState = 3; };
  FakeWebSocket.OPEN = 1;
  FakeWebSocket.CLOSED = 3;

  const timers = []; // { fn, ms, canceled }
  const recorded = {
    set() {}, get() { return null; }
  };
  const sandbox = {
    window: null,
    WebSocket: FakeWebSocket,
    TextEncoder, TextDecoder, Uint8Array, ArrayBuffer,
    Math, console,
    // Date is the real one so callers can pass absolute expiresAt.
    setTimeout(fn, ms) { timers.push({ fn, ms, canceled: false }); return timers.length; },
    clearTimeout(id) { if (timers[id - 1]) timers[id - 1].canceled = true; },
    setInterval() { return timers.length; },
    clearInterval() {}
  };
  sandbox.window = sandbox;
  vm.createContext(sandbox);
  vm.runInContext(
    fs.readFileSync(path.join(SOURCE_ROOT, "web", "js", "mqtt_ws.js"), "utf8"),
    sandbox, { filename: "web/js/mqtt_ws.js" }
  );

  const states = [];
  const client = sandbox.CKB.MqttWs.createClient({ onState: (st, detail) => states.push({ st, detail: detail || "" }) });

  function lastSocket() { return fakeInstances[fakeInstances.length - 1]; }
  // Drive a socket to OPEN then hand the broker a CONNACK result back to it.
  function openAndAck(rc) {
    const s = lastSocket();
    s.readyState = 1;
    s.onopen();
    if (rc != null) {
      const connack = new Uint8Array([0x20, 0x02, 0x00, rc]);
      s.onmessage({ data: connack.buffer });
    }
  }
  function networkDrop() {
    const s = lastSocket();
    s.readyState = 3;
    s.onclose({ wasClean: false });
  }

  return {
    client, states, timers, fakeInstances,
    openAndAck, networkDrop,
    lastSocket,
    // A reconnect was scheduled iff a live (non-canceled) timer exists.
    willReconnect() { return timers.some(t => t.fn && !t.canceled); }
  };
}

test("network drop WITH valid credentials still schedules a reconnect", () => {
  const h = makeHarness();
  h.client.connect({
    url: "ws://broker/mqtt", clientId: "ckb_p_x", username: "u", password: "p",
    expiresAt: Date.now() + 60_000
  });
  h.openAndAck(0x00); // connected
  assert.equal(h.states.at(-1).st, "connected");
  h.networkDrop();
  assert.equal(h.states.at(-1).st, "reconnecting");
  assert.ok(h.willReconnect(), "a backoff timer must be scheduled for a still-valid credential");
});

test("network drop AFTER the credential expired must NOT schedule a reconnect", () => {
  const h = makeHarness();
  h.client.connect({
    url: "ws://broker/mqtt", clientId: "ckb_p_x", username: "u", password: "p",
    expiresAt: Date.now() - 1_000 // already expired
  });
  h.openAndAck(0x00);
  h.networkDrop();
  assert.equal(h.states.at(-1).st, "expired");
  assert.match(h.states.at(-1).detail, /過期/);
  assert.ok(!h.willReconnect(), "must not replay an expired credential");
});

test("CONNACK rejection (bad credentials) stops the reconnect loop", () => {
  const h = makeHarness();
  h.client.connect({ url: "ws://broker/mqtt", clientId: "ckb_p_x", username: "u", password: "p" });
  h.openAndAck(0x04); // bad user name / password
  assert.equal(h.states.at(-1).st, "error");
  assert.ok(!h.willReconnect(), "must not keep reconnecting after a rejected CONNACK");
});

test("manual disconnect stays offline with no reconnect", () => {
  const h = makeHarness();
  h.client.connect({ url: "ws://broker/mqtt", clientId: "ckb_p_x", username: "u", password: "p" });
  h.openAndAck(0x00);
  h.client.disconnect();
  assert.equal(h.states.at(-1).st, "offline");
  assert.ok(!h.willReconnect());
});
