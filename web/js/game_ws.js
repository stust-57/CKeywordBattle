/*
 * C Keyword Battle native WebSocket transport.
 * The backend authenticates a one-time ticket before upgrade; game messages are JSON.
 */
window.CKB = window.CKB || {};

CKB.GameWs = (function () {
  function createClient(opts) {
    let ws = null;
    let state = "offline";
    let manualClose = false;
    let heartbeatTimer = null;
    let lastOpts = opts || {};

    function emit(next, detail) {
      state = next;
      if (typeof lastOpts.onState === "function") lastOpts.onState(next, detail || "");
    }

    function connect(nextOpts) {
      if (nextOpts) lastOpts = { ...lastOpts, ...nextOpts };
      manualClose = false;
      if (heartbeatTimer) { clearInterval(heartbeatTimer); heartbeatTimer = null; }
      if (ws) {
        try { ws.close(1000, "Replaced connection"); } catch {}
      }
      emit("connecting", lastOpts.url || "");
      try {
        const socket = new WebSocket(lastOpts.url);
        ws = socket;
      } catch (error) {
        emit("error", error && error.message ? error.message : "WebSocket 初始化失敗");
        return;
      }

      const socket = ws;
      socket.onopen = () => {
        emit("connected", "WebSocket 已連線");
        send({ type: "get_snapshot" });
        heartbeatTimer = setInterval(() => send({ type: "ping" }), 20000);
      };
      socket.onmessage = (event) => {
        let message;
        try {
          message = JSON.parse(String(event.data));
        } catch {
          emit("error", "收到無效的伺服器訊息");
          return;
        }
        if (typeof lastOpts.onMessage === "function") lastOpts.onMessage(message);
      };
      socket.onerror = () => {
        if (!manualClose) emit("error", "WebSocket 連線發生錯誤");
      };
      socket.onclose = (event) => {
        if (ws !== socket) return;
        if (heartbeatTimer) { clearInterval(heartbeatTimer); heartbeatTimer = null; }
        ws = null;
        if (manualClose) emit("offline", "已中斷連線");
        else emit("disconnected", event.reason || "連線中斷");
        if (!manualClose && typeof lastOpts.onClose === "function") lastOpts.onClose(event);
      };
    }

    function send(payload) {
      if (!ws || ws.readyState !== WebSocket.OPEN) return false;
      try {
        ws.send(typeof payload === "string" ? payload : JSON.stringify(payload));
        return true;
      } catch {
        return false;
      }
    }

    function disconnect() {
      manualClose = true;
      if (heartbeatTimer) { clearInterval(heartbeatTimer); heartbeatTimer = null; }
      if (ws) {
        try { ws.close(1000, "Client left room"); } catch {}
        ws = null;
      }
      emit("offline", "離線");
    }

    return { connect, send, disconnect, getState: () => state };
  }

  return { createClient };
})();
