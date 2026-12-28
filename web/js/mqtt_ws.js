/*
 * 純 JavaScript MQTT 3.1.1 over WebSocket 用戶端（零外部 CDN 依賴）
 * 支援：CONNECT（含選填帳密、cleanSession、keepAlive）、CONNACK、
 *       SUBSCRIBE、SUBACK、PUBLISH（QoS 0/1）、PUBACK、PINGREQ、DISCONNECT
 *       以及自動指數退避重連（1s -> 2s -> 4s -> 上限 10s）。
 */
window.CKB = window.CKB || {};

CKB.MqttWs = (function () {
  const enc = new TextEncoder();
  const dec = new TextDecoder();

  function encRemLen(val) {
    const out = [];
    do {
      let b = val % 128;
      val = Math.floor(val / 128);
      if (val > 0) b |= 0x80;
      out.push(b);
    } while (val > 0);
    return out;
  }

  function decRemLen(buf, offset) {
    let mult = 1, val = 0, i = 0;
    while (i < 4) {
      if (offset + i >= buf.length) return null;
      const b = buf[offset + i];
      val += (b & 127) * mult;
      if ((b & 128) === 0) return { val, bytes: i + 1 };
      if (i === 3) return { val: -1, bytes: -1 };
      mult *= 128;
      i++;
    }
    return null;
  }

  function pushStr(arr, s) {
    const b = enc.encode(s || "");
    arr.push((b.length >> 8) & 0xff, b.length & 0xff);
    for (let i = 0; i < b.length; i++) arr.push(b[i]);
  }

  function framePacket(header, body) {
    const rl = encRemLen(body.length);
    const out = new Uint8Array(1 + rl.length + body.length);
    out[0] = header;
    out.set(rl, 1);
    out.set(body, 1 + rl.length);
    return out;
  }

  function buildConnect({ clientId, username, password, keepAlive = 20 }) {
    const body = [];
    pushStr(body, "MQTT");
    body.push(4); // Protocol level 3.1.1
    let flags = 0x02; // cleanSession
    if (username) flags |= 0x80;
    if (password) flags |= 0x40;
    body.push(flags);
    body.push((keepAlive >> 8) & 0xff, keepAlive & 0xff);
    pushStr(body, clientId);
    if (username) pushStr(body, username);
    if (password) pushStr(body, password);
    return framePacket(0x10, body);
  }

  function buildSubscribe(pid, topic, qos = 1) {
    const body = [(pid >> 8) & 0xff, pid & 0xff];
    pushStr(body, topic);
    body.push(qos & 0x03);
    return framePacket(0x82, body);
  }

  function buildPublish(topic, payload, qos = 1, retain = false, pid = 1) {
    const pbytes = typeof payload === "string" ? enc.encode(payload) : payload;
    const body = [];
    pushStr(body, topic);
    if (qos > 0) body.push((pid >> 8) & 0xff, pid & 0xff);
    for (let i = 0; i < pbytes.length; i++) body.push(pbytes[i]);
    const header = 0x30 | ((qos & 0x03) << 1) | (retain ? 1 : 0);
    return framePacket(header, body);
  }

  function buildPuback(pid) {
    return new Uint8Array([0x40, 0x02, (pid >> 8) & 0xff, pid & 0xff]);
  }

  function buildPingreq() { return new Uint8Array([0xc0, 0x00]); }
  function buildDisconnect() { return new Uint8Array([0xe0, 0x00]); }

  function createClient(opts) {
    let ws = null;
    let state = "offline";
    let manualClose = false;
    let backoffMs = 1000;
    let reconnectTimer = null;
    let pingTimer = null;
    let rx = new Uint8Array(0);
    let nextPid = 1;
    let lastOpts = opts || {};

    const emitState = (st, detail) => {
      state = st;
      if (lastOpts.onState) lastOpts.onState(st, detail || "");
    };

    const allocPid = () => {
      const id = nextPid++;
      if (nextPid > 65535) nextPid = 1;
      return id;
    };

    const clearTimers = () => {
      if (pingTimer) { clearInterval(pingTimer); pingTimer = null; }
      if (reconnectTimer) { clearTimeout(reconnectTimer); reconnectTimer = null; }
    };

    const concatRx = (chunk) => {
      const merged = new Uint8Array(rx.length + chunk.length);
      merged.set(rx, 0);
      merged.set(chunk, rx.length);
      rx = merged;
    };

    const processRx = () => {
      while (rx.length >= 2) {
        const rl = decRemLen(rx, 1);
        if (!rl) return;
        if (rl.val < 0) { ws.close(); return; }
        const total = 1 + rl.bytes + rl.val;
        if (rx.length < total) return;
        const pkt = rx.subarray(0, total);
        const type = pkt[0] >> 4;
        const off = 1 + rl.bytes;

        if (type === 2) { // CONNACK
          if (pkt[off + 1] === 0) {
            backoffMs = 1000;
            emitState("connected", "已連線");
            pingTimer = setInterval(() => {
              if (ws && ws.readyState === WebSocket.OPEN) ws.send(buildPingreq());
            }, 10000);
          } else {
            if (lastOpts.expiresAt && Date.now() >= lastOpts.expiresAt) {
              emitState("expired", "憑證已過期，請重新加入房間");
            } else {
              emitState("error", `Broker 拒絕連線（代碼 ${pkt[off + 1]}）`);
            }
            manualClose = true;
            ws.close();
          }
        } else if (type === 3) { // PUBLISH
          const qos = (pkt[0] >> 1) & 0x03;
          const tlen = (pkt[off] << 8) | pkt[off + 1];
          const topic = dec.decode(pkt.subarray(off + 2, off + 2 + tlen));
          let poff = off + 2 + tlen;
          if (qos > 0) {
            const pid = (pkt[poff] << 8) | pkt[poff + 1];
            poff += 2;
            if (qos === 1 && ws.readyState === WebSocket.OPEN) ws.send(buildPuback(pid));
          }
          const payload = dec.decode(pkt.subarray(poff, total));
          if (lastOpts.onMessage) lastOpts.onMessage(topic, payload);
        }

        rx = rx.subarray(total);
      }
    };

    const connect = (newOpts) => {
      if (newOpts) lastOpts = { ...lastOpts, ...newOpts };
      manualClose = false;
      clearTimers();
      rx = new Uint8Array(0);
      emitState(backoffMs === 1000 ? "connecting" : "reconnecting", lastOpts.url);

      try {
        ws = new WebSocket(lastOpts.url, "mqtt");
        ws.binaryType = "arraybuffer";
      } catch (err) {
        emitState("error", err.message || "WebSocket 初始化失敗");
        return;
      }

      ws.onopen = () => {
        ws.send(buildConnect({
          clientId: lastOpts.clientId || `ckb_web_${Math.floor(Math.random() * 1e6)}`,
          username: lastOpts.username || "",
          password: lastOpts.password || "",
          keepAlive: 20
        }));
      };

      ws.onmessage = (ev) => {
        if (ev.data instanceof ArrayBuffer) {
          concatRx(new Uint8Array(ev.data));
          processRx();
        }
      };

      ws.onerror = () => {
        if (!manualClose) emitState("error", "連線失敗或憑證／網路異常");
      };

      ws.onclose = () => {
        clearTimers();
        if (manualClose) {
          emitState("offline", "已中斷連線");
        } else if (lastOpts.expiresAt && Date.now() >= lastOpts.expiresAt) {
          // W2.4: the credential expired — stop replaying it, ask the user to re-join.
          emitState("expired", "憑證已過期，請重新加入房間");
        } else {
          emitState("reconnecting", `${backoffMs / 1000} 秒後重連…`);
          reconnectTimer = setTimeout(() => connect(), backoffMs);
          backoffMs = Math.min(10000, backoffMs * 2);
        }
      };
    };

    const disconnect = () => {
      manualClose = true;
      clearTimers();
      if (ws) {
        if (ws.readyState === WebSocket.OPEN) {
          try { ws.send(buildDisconnect()); } catch {}
        }
        try { ws.close(); } catch {}
        ws = null;
      }
      emitState("offline", "離線");
    };

    const subscribe = (topic, qos = 1) => {
      if (ws && ws.readyState === WebSocket.OPEN) {
        ws.send(buildSubscribe(allocPid(), topic, qos));
        return true;
      }
      return false;
    };

    const publish = (topic, payload, qos = 1, retain = false) => {
      if (ws && ws.readyState === WebSocket.OPEN) {
        ws.send(buildPublish(topic, payload, qos, retain, allocPid()));
        return true;
      }
      return false;
    };

    return {
      connect, disconnect, subscribe, publish,
      getState: () => state,
      _codec: { encRemLen, decRemLen, buildConnect, buildSubscribe, buildPublish, buildPuback, buildPingreq, buildDisconnect }
    };
  }

  return { createClient };
})();
