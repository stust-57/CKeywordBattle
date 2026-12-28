/* 任務 3：多人 PK（含 QR 碼產生／掃描／連結加入 + 本機示範權威服務模式） */
window.CKB = window.CKB || {};

CKB.Task3 = (function () {
  const SUBS = [["home", "首頁"], ["lobby", "大廳"], ["game", "比賽／觀戰"], ["rank", "排行榜"], ["result", "結算"]];
  const PHASE_TEXT = {
    LOBBY: "大廳等待中", COUNTDOWN: "即將開始倒數", PLAYING: "答題進行中",
    ROUND_END: "本回合結算", FINISHED: "比賽已結束"
  };

  let sub = "home";
  let cfg = CKB.Store.getConfig();
  if (
    location.protocol === "https:" &&
    location.hostname &&
    !/^(localhost|127(?:[.][0-9]{1,3}){3})$/i.test(location.hostname) &&
    (!cfg.brokerHost || /^(localhost|127(?:[.][0-9]{1,3}){3})$/i.test(String(cfg.brokerHost)))
  ) {
    cfg.brokerHost = location.hostname;
    cfg.brokerPort = Number(location.port) || 443;
    CKB.Store.saveConfig(cfg);
  }
  let roomInput = "RM1001";
  let roleInput = "player";
  let useTls = location.protocol === "https:";
  let mqttUser = "";
  let mqttPass = "";
  let mqttExpiresAt = null;
  let apiBase = String(cfg.apiBase || "").trim();
  let mqttState = "offline";
  let mqttDetail = "";
  let myId = `p_${Math.floor(Math.random() * 1e5)}`;
  let answerSeq = 0;
  let remote = null; // { roomId, myRole, phase, round, totalRounds, timerSec, q, board, answered, feedback, ready }
  let demo = null;
  let timer = null;
  let elRef = null;
  let scanStream = null;
  let pendingJoin = null;

  const mqttClient = CKB.MqttWs.createClient({
    onState(st, detail) {
      mqttState = st;
      mqttDetail = detail || "";
      CKB.setStatus(`MQTT 狀態：${st}${detail ? "（" + detail + "）" : ""}`);
      if (st === "connected") {
        if (pendingJoin) {
          const next = pendingJoin;
          pendingJoin = null;
          roomInput = next.room;
          roleInput = next.role;
          joinRemoteRoom();
        } else if (remote) {
          subscribeAndAnnounce(remote);
        }
      }
      if (elRef && sub === "home") render(elRef);
    },
    onMessage(topic, payload) {
      if (!remote) return;
      let msg;
      try { msg = JSON.parse(payload); } catch { return; }
      if (!msg || msg.protocol_version !== 1 || msg.room_id !== remote.roomId) return;
      if (topic.endsWith("/state")) {
        const names = ["LOBBY", "COUNTDOWN", "PLAYING", "ROUND_END", "FINISHED"];
        remote.phase = names[msg.phase] || "LOBBY";
        remote.round = msg.round_id || 0;
        remote.totalRounds = msg.total_rounds || 5;
        remote.timerSec = msg.countdown_sec || 0;
        if (remote.phase === "PLAYING" && sub === "lobby") sub = "game";
        if (remote.phase === "FINISHED") sub = "result";
      } else if (topic.endsWith("/question")) {
        if (!remote.q || remote.q.round_id !== msg.round_id) remote.answered = false;
        remote.q = msg;
        remote.feedback = remote.myRole === "spectator" ? "觀戰模式（唯讀）：無法提交答案" : "請點選答案";
      } else if (topic.endsWith("/scoreboard")) {
        remote.board = msg.ranking || [];
      }
      if (elRef && (sub === "lobby" || sub === "game" || sub === "rank" || sub === "result"))
        render(elRef);
    }
  });

  function credentialApiBase() {
    const value = String(apiBase || cfg.apiBase || "").trim();
    const fallback = `${useTls ? "https" : "http"}://${cfg.brokerHost}`;
    const parsed = new URL(value || fallback);
    if (parsed.protocol !== "https:" && parsed.protocol !== "http:") throw new Error("Credential API 必須使用 HTTPS（本機測試可使用 HTTP）。");
    return parsed.origin;
  }

  async function requestTemporaryCredentials(room, role, create = false) {
    const base = credentialApiBase();
    const endpoint = create ? `${base}/api/rooms` : `${base}/api/rooms/${encodeURIComponent(room)}/join`;
    const response = await fetch(endpoint, {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      cache: "no-store",
      body: JSON.stringify({ role })
    });
    const data = await response.json().catch(() => ({}));
    if (!response.ok) throw new Error(data.error || `Credential API 錯誤（${response.status}）`);
    if (!data.roomId || !data.playerId || !data.mqtt?.username || !data.mqtt?.password || !data.mqtt?.clientId)
      throw new Error("Credential API 回傳資料不完整。");
    myId = data.playerId;
    mqttUser = data.mqtt.username;
    mqttPass = data.mqtt.password;
    mqttExpiresAt = Number.isFinite(data.expiresAt) ? data.expiresAt : null;
    roomInput = data.roomId;
    roleInput = data.role;
    return data;
  }

  async function prepareAndJoinRemoteRoom(room, role, create = false) {
    try {
      CKB.setStatus(create ? "正在建立遠端房間並取得臨時憑證…" : "正在取得房間臨時憑證…");
      const data = await requestTemporaryCredentials(room, role, create);
      pendingJoin = { room: data.roomId, role: data.role };
      if (mqttState !== "offline") mqttClient.disconnect();
      connectMqtt();
      CKB.setStatus(`已取得房間 ${data.roomId} 的臨時憑證，正在連線 Broker…`);
      if (elRef) render(elRef);
    } catch (err) {
      pendingJoin = null;
      CKB.setStatus("遠端房間加入失敗：" + err.message);
      alert("遠端房間加入失敗：" + err.message);
    }
  }

  function subscribeAndAnnounce(r) {
    mqttClient.subscribe(`ckb/v1/rooms/${r.roomId}/state`, 1);
    mqttClient.subscribe(`ckb/v1/rooms/${r.roomId}/question`, 1);
    mqttClient.subscribe(`ckb/v1/rooms/${r.roomId}/scoreboard`, 1);
    publishPresence(r, true);
  }

  function publishPresence(r, online) {
    mqttClient.publish(`ckb/v1/rooms/${r.roomId}/players/${myId}/presence`, JSON.stringify({
      protocol_version: 1,
      room_id: r.roomId,
      player_id: myId,
      nickname: (cfg.nickname || "Player1").trim(),
      role: r.myRole === "spectator" ? 1 : 0,
      ready: r.ready,
      online
    }), 1, false);
  }

  function connectMqtt() {
    const scheme = useTls ? "wss" : "ws";
    const url = `${scheme}://${cfg.brokerHost}:${cfg.brokerPort}/mqtt`;
    mqttClient.connect({
      url,
      clientId: `ckb_${myId}`,
      username: mqttUser.trim(),
      password: mqttPass,
      expiresAt: mqttExpiresAt
    });
  }

  function joinRemoteRoom() {
    if (mqttState !== "connected") {
      return alert("尚未連線至 MQTT Broker。請先點擊「連線 Broker」，或使用「本機示範模式」。");
    }
    const code = roomInput.trim().toUpperCase();
    if (!/^[A-Z0-9]{4,12}$/.test(code)) return alert("房間碼需為 4–12 碼英數大寫。");
    stopTimer();
    demo = null;
    remote = {
      roomId: code, myRole: roleInput, phase: "LOBBY",
      round: 0, totalRounds: 5, timerSec: 0, q: null,
      board: [], answered: false, ready: roleInput === "spectator",
      feedback: roleInput === "spectator" ? "觀戰模式（唯讀）" : "等待開始…"
    };
    subscribeAndAnnounce(remote);
    sub = roleInput === "spectator" ? "game" : "lobby";
    if (elRef) render(elRef);
  }

  function stopTimer() {
    if (timer) { clearInterval(timer); timer = null; }
  }

  function stopCamera() {
    if (scanStream) {
      scanStream.getTracks().forEach((t) => t.stop());
      scanStream = null;
    }
  }

  function startDemo(role, roomCode) {
    stopTimer();
    const code = (roomCode || "DEMO01").toUpperCase();
    const nick = (cfg.nickname || "Player1").trim() || "Player1";
    const players = [
      { id: "bot_a", nick: "Bot_A", role: "player", ready: true, score: 0, correct: 0, streak: 0, answered: false },
      { id: "bot_b", nick: "Bot_B", role: "player", ready: true, score: 0, correct: 0, streak: 0, answered: false }
    ];
    if (role === "player") {
      players.unshift({ id: "me", nick, role: "player", ready: true, score: 0, correct: 0, streak: 0, answered: false });
    } else {
      players.push({ id: "me", nick, role: "spectator", ready: true, score: 0, correct: 0, streak: 0, answered: false });
    }
    demo = {
      roomId: code,
      myRole: role,
      hostId: role === "player" ? "me" : "bot_a",
      phase: "LOBBY",
      round: 0,
      totalRounds: 5,
      timerMs: 0,
      botCdMs: 2200,
      q: null,
      feedback: "",
      players
    };
    if (role === "spectator") {
      startGame();
      sub = "game";
    } else {
      sub = "lobby";
    }
    timer = setInterval(tick, 100);
    CKB.setStatus(role === "spectator" ? `示範房間 ${code}：觀戰模式（唯讀）` : `已建立示範房間 ${code}`);
    if (elRef) render(elRef);
  }

  function startGame() {
    if (!demo) return;
    demo.players.forEach((p) => { p.score = 0; p.correct = 0; p.streak = 0; p.answered = false; });
    demo.round = 0;
    demo.phase = "COUNTDOWN";
    demo.timerMs = 3000;
    demo.feedback = "";
    sub = "game";
    if (elRef) render(elRef);
  }

  function nextRound() {
    demo.round++;
    demo.q = CKB.makeChoiceQuestion();
    demo.players.forEach((p) => { p.answered = false; });
    demo.phase = "PLAYING";
    demo.timerMs = 12000;
    demo.botCdMs = 1800 + Math.floor(Math.random() * 1400);
    demo.feedback = demo.myRole === "spectator" ? "觀戰模式（唯讀）：無法提交答案" : "請點選答案（每回合限答一次）";
  }

  function submitAnswer(playerId, optIdx) {
    if (!demo || demo.phase !== "PLAYING") return;
    const p = demo.players.find((x) => x.id === playerId);
    if (!p || p.role === "spectator" || p.answered) return;
    p.answered = true;
    const ok = optIdx === demo.q.correct;
    if (ok) {
      const bonus = Math.min(p.streak * 10, 50);
      p.score += 100 + bonus;
      p.correct++;
      p.streak++;
      if (playerId === "me") demo.feedback = `✓ 正確！+${100 + bonus} 分（權威核心已計分）`;
    } else {
      p.streak = 0;
      if (playerId === "me") demo.feedback = `✗ 答錯！正確答案：${CKB.KEYWORDS[demo.q.keywordId].word}`;
    }
    const activePlayers = demo.players.filter((x) => x.role === "player");
    if (activePlayers.every((x) => x.answered)) {
      demo.phase = "ROUND_END";
      demo.timerMs = 1500;
    }
  }

  function ranking() {
    if (!demo) return [];
    return demo.players
      .filter((p) => p.role === "player")
      .slice()
      .sort((a, b) => b.score - a.score || b.correct - a.correct || a.id.localeCompare(b.id));
  }

  function tick() {
    if (!demo || demo.phase === "LOBBY" || demo.phase === "FINISHED") return;
    demo.timerMs -= 100;
    if (demo.phase === "PLAYING") {
      demo.botCdMs -= 100;
      if (demo.botCdMs <= 0) {
        ["bot_a", "bot_b"].forEach((bid) => {
          const pick = Math.random() < 0.65 ? demo.q.correct : Math.floor(Math.random() * 4);
          submitAnswer(bid, pick);
        });
        demo.botCdMs = 2000;
      }
    }
    if (demo.timerMs <= 0) {
      if (demo.phase === "COUNTDOWN") {
        nextRound();
      } else if (demo.phase === "PLAYING") {
        demo.players.forEach((p) => { if (!p.answered) p.streak = 0; });
        demo.phase = "ROUND_END";
        demo.timerMs = 1500;
      } else if (demo.phase === "ROUND_END") {
        if (demo.round >= demo.totalRounds) {
          demo.phase = "FINISHED";
          sub = "result";
          CKB.setStatus("本機示範對戰結束，已顯示最終權威排行榜");
        } else {
          nextRound();
        }
      }
    }
    if (elRef && (sub === "game" || sub === "result" || sub === "rank")) render(elRef);
  }

  function leaveRoom() {
    stopTimer();
    if (remote && mqttState === "connected") publishPresence(remote, false);
    remote = null;
    demo = null;
    sub = "home";
    CKB.setStatus("已離開多人房間");
    if (elRef) render(elRef);
  }

  function openQrShowModal() {
    const code = demo ? demo.roomId : roomInput;
    const ckbUri = CKB.QR.buildJoinUri(cfg.brokerHost || "127.0.0.1", cfg.brokerPort || 1883, code, "player");
    const webUrl = CKB.QR.buildWebJoinUrl(code, "player", cfg.brokerHost, cfg.brokerPort);
    CKB.openModal(`房間 ${code} QR 碼`, `
      <div class="qr-wrap">
        <canvas class="qr-canvas" id="qr-show-canvas"></canvas>
        <div class="muted" style="font-size:12px;word-break:break-all;text-align:center;">${CKB.esc(webUrl)}</div>
        ${/^(localhost|127(?:[.][0-9]{1,3}){3})(?:$|:)/i.test(String(cfg.brokerHost || "")) ? '<p class="muted" style="font-size:12px;">目前 Broker 是本機位址，其他裝置無法透過此 QR 連線。請先設定公開網域與 WSS 連接埠，再分享 QR 碼。</p>' : ""}
        <div class="row">
          <button class="btn btn-primary btn-sm" id="qr-copy-web">複製網頁加入連結</button>
          <button class="btn btn-sm" id="qr-copy-ckb">複製桌機 ckb:// 連結</button>
        </div>
      </div>`);
    CKB.QR.renderCanvas(document.getElementById("qr-show-canvas"), webUrl, 240);
    document.getElementById("qr-copy-web").onclick = () => {
      navigator.clipboard?.writeText(webUrl);
      CKB.setStatus("已複製網頁 QR 加入連結");
    };
    document.getElementById("qr-copy-ckb").onclick = () => {
      navigator.clipboard?.writeText(ckbUri);
      CKB.setStatus("已複製桌機 ckb:// 加入連結");
    };
  }

  function openCreateQrModal() {
    const createUrl = CKB.QR.buildWebCreateUrl(cfg.brokerHost, cfg.brokerPort);
    CKB.openModal("一掃即開房 QR 碼", `
      <div class="qr-wrap">
        <canvas class="qr-canvas" id="qr-create-canvas"></canvas>
        <div class="muted" style="font-size:12px;word-break:break-all;text-align:center;">${CKB.esc(createUrl)}</div>
        ${/^(localhost|127(?:[.][0-9]{1,3}){3})(?:$|:)/i.test(String(cfg.brokerHost || "")) ? '<p class="muted" style="font-size:12px;">目前 Broker 是本機位址，其他裝置無法透過此 QR 連線。請先設定公開網域與 WSS 連接埠，再分享 QR 碼。</p>' : ""}
        <div class="row">
          <button class="btn btn-primary btn-sm" id="qr-copy-create">複製開房連結</button>
        </div>
      </div>`);
    CKB.QR.renderCanvas(document.getElementById("qr-create-canvas"), createUrl, 240);
    document.getElementById("qr-copy-create").onclick = () => {
      navigator.clipboard?.writeText(createUrl);
      CKB.setStatus("已複製一掃即開房連結");
    };
  }

  function handleHashCreate(hash) {
    const parsed = CKB.QR.parseCreateText(hash);
    if (!parsed) return;
    if (parsed.hasBroker) {
      cfg.brokerHost = parsed.host;
      cfg.brokerPort = parsed.port;
      CKB.Store.saveConfig(cfg);
    }
    return prepareAndJoinRemoteRoom("", "player", true);
  }

  function applyJoinParsed(parsed) {
    roomInput = parsed.room;
    roleInput = parsed.role;
    CKB.closeModal();

    if (parsed.hasBroker) {
      cfg.brokerHost = parsed.host;
      cfg.brokerPort = parsed.port;
      CKB.Store.saveConfig(cfg);
      return prepareAndJoinRemoteRoom(roomInput, roleInput, false);
    }

    if (mqttState === "connected" && mqttUser) {
      joinRemoteRoom();
      return;
    }

    pendingJoin = null;
    sub = "home";
    CKB.setStatus("此加入連結未包含 Broker 位址。請設定 Broker 後，再按「加入遠端房間」。");
    if (elRef) render(elRef);
  }

  function openQrJoinModal() {
    const canCam = "BarcodeDetector" in window && navigator.mediaDevices?.getUserMedia;
    CKB.openModal("透過 QR 碼／連結加入房間", `
      <p class="muted" style="font-size:13px;margin-top:0;">
        支援掃碼槍輸入、貼上 <code>ckb://join?...</code>／網頁連結，或直接輸入 4–12 碼房間碼。
      </p>
      <div class="row">
        <input class="input" id="qr-join-input" placeholder="貼上 QR 連結或房間碼（如 RM1001）" style="flex:1;">
        <button class="btn btn-primary" id="qr-join-go">加入</button>
      </div>
      <div class="row mt-12">
        <button class="btn btn-sm" id="qr-join-paste">從剪貼簿貼上並加入</button>
        ${canCam ? `<button class="btn btn-sm" id="qr-join-cam">開啟相機掃描 QR</button>` : `<span class="muted" style="font-size:12px;">此瀏覽器不支援即時相機 BarcodeDetector，請用手機掃描或貼上連結。</span>`}
      </div>
      <div id="qr-cam-area" class="mt-12 hidden" style="text-align:center;">
        <video id="qr-video" autoplay playsinline style="width:100%;max-height:240px;border-radius:8px;background:#000;"></video>
        <div class="muted" style="font-size:12px;margin-top:4px;">將相機對準房間 QR 碼…</div>
      </div>`, () => stopCamera());

    const input = document.getElementById("qr-join-input");
    document.getElementById("qr-join-go").onclick = () => {
      const p = CKB.QR.parseJoinText(input.value);
      if (!p) return alert("格式不正確，請輸入有效的 QR 連結或 4–12 碼英數房間碼。");
      return applyJoinParsed(p);
    };
    document.getElementById("qr-join-paste").onclick = async () => {
      try {
        const txt = await navigator.clipboard.readText();
        const p = CKB.QR.parseJoinText(txt);
        if (!p) return alert("剪貼簿內容不是有效的 QR 加入連結或房間碼。");
        applyJoinParsed(p);
      } catch {
        alert("無法讀取剪貼簿，請手動貼上。");
      }
    };
    const camBtn = document.getElementById("qr-join-cam");
    if (camBtn) camBtn.onclick = async () => {
      try {
        scanStream = await navigator.mediaDevices.getUserMedia({ video: { facingMode: "environment" } });
        const area = document.getElementById("qr-cam-area");
        const video = document.getElementById("qr-video");
        area.classList.remove("hidden");
        video.srcObject = scanStream;
        const det = new BarcodeDetector({ formats: ["qr_code"] });
        const loop = async () => {
          if (!scanStream) return;
          try {
            const codes = await det.detect(video);
            if (codes.length) {
              const p = CKB.QR.parseJoinText(codes[0].rawValue);
              if (p) { stopCamera(); applyJoinParsed(p); return; }
            }
          } catch {}
          requestAnimationFrame(loop);
        };
        requestAnimationFrame(loop);
      } catch {
        alert("無法開啟相機，請確認權限並使用 HTTPS 或 localhost。");
      }
    };
  }

  function renderBoardHtml(list) {
    if (!list.length) return `<p class="muted">尚無排行資料。</p>`;
    return `<table class="table"><thead><tr><th>名次</th><th>玩家</th><th>分數</th><th>答對</th></tr></thead><tbody>
      ${list.map((p, i) => `<tr><td>#${i + 1}</td><td>${CKB.esc(p.nick)}${p.id === "me" ? " (你)" : ""}</td><td style="color:var(--accent);font-weight:700;">${p.score}</td><td>${p.correct}</td></tr>`).join("")}
    </tbody></table>`;
  }

  function render(el) {
    elRef = el;
    let body = "";
    const connBadge = demo
      ? `<span class="tag ok">本機示範：${demo.roomId}</span>`
      : remote && mqttState === "connected"
        ? `<span class="tag ok">已連遠端：${remote.roomId}</span>`
        : mqttState === "connected"
          ? `<span class="tag ok">Broker 已連線</span>`
          : mqttState === "connecting" || mqttState === "reconnecting"
            ? `<span class="tag warn">${mqttState === "connecting" ? "連線中…" : "重連中…"}</span>`
            : mqttState === "expired"
              ? `<span class="tag bad">憑證已過期</span>`
              : mqttState === "error"
              ? `<span class="tag bad">連線錯誤</span>`
              : `<span class="tag">離線</span>`;
    if (sub === "home") {
      body = `
        <div class="panel">
          <div class="row-between">
            <h3 style="margin:0;">連線與房間設定（MQTT over WebSocket / WSS）</h3>
            ${connBadge}
          </div>
          <div class="row mt-12">
            <label>暱稱：<input class="input" id="t3-nick" value="${CKB.esc(cfg.nickname)}" style="width:150px;"></label>
            <label>Host：<input class="input" id="t3-host" value="${CKB.esc(cfg.brokerHost)}" style="width:170px;"></label>
            <label>Port：<input class="input" id="t3-port" type="number" value="${cfg.brokerPort}" style="width:86px;"></label>
            <label style="display:flex;align-items:center;gap:6px;"><input type="checkbox" id="t3-tls" ${useTls ? "checked" : ""}>TLS (WSS)</label>
          </div>
          <div class="row mt-12">
            <label>Credential API（選填）：<input class="input" id="t3-api-base" value="${CKB.esc(apiBase)}" placeholder="https://your-api-domain" style="width:260px;"></label>
            <button class="btn" id="t3-disconnect" ${mqttState === "offline" ? "disabled" : ""}>中斷</button>
          </div>
          <div class="row mt-12">
            <label>房間碼：<input class="input" id="t3-room" value="${CKB.esc(roomInput)}" style="width:130px;text-transform:uppercase;"></label>
            <label>身分：
              <select id="t3-role">
                <option value="player" ${roleInput === "player" ? "selected" : ""}>參賽玩家</option>
                <option value="spectator" ${roleInput === "spectator" ? "selected" : ""}>觀戰者（唯讀）</option>
              </select>
            </label>
            <button class="btn btn-primary" id="t3-create-remote">建立遠端房間</button>
            <button class="btn" id="t3-show-create-qr">開房 QR 碼</button>
            <button class="btn" id="t3-join-remote">加入遠端房間</button>
            <button class="btn" id="t3-qr-join">QR 碼／連結加入</button>
          </div>
          <div class="row mt-12">
            <button class="btn btn-primary" id="t3-demo-play">本機示範對戰（玩家）</button>
            <button class="btn" id="t3-demo-spec">本機示範（觀戰模式）</button>
          </div>
          <p class="muted mt-12" style="font-size:13px;">
            ${mqttDetail ? `訊息：${CKB.esc(mqttDetail)} ｜ ` : ""}使用純 JS MQTT 3.1.1 over WS/WSS（零外部 CDN）；正式環境請搭配 <code>server/mosquitto.conf</code>（TLS + ACL）。帳號密碼絕不寫死在程式碼。
          </p>
        </div>`;
    } else if (sub === "lobby") {
      if (remote) {
        body = `
          <div class="panel">
            <div class="row-between">
              <div><strong>遠端房間：</strong><span style="color:var(--accent);font-size:20px;font-weight:700;">${remote.roomId}</span>　<span class="tag">${PHASE_TEXT[remote.phase] || remote.phase}</span></div>
              <button class="btn btn-sm" id="t3-show-qr">顯示房間 QR 碼</button>
            </div>
            <p class="muted mt-12">已訂閱 <code>ckb/v1/rooms/${remote.roomId}/#</code>。所有玩家準備就緒後由權威服務端自動倒數開始。</p>
            <div class="row mt-16">
              ${remote.myRole === "player" ? `<button class="btn ${remote.ready ? "btn-primary" : ""}" id="t3-remote-ready">${remote.ready ? "取消準備" : "已準備"}</button>` : `<span class="tag warn">觀戰模式（唯讀）</span>`}
              <button class="btn btn-danger" id="t3-leave">離開房間</button>
            </div>
          </div>`;
      } else {
        body = demo ? `
          <div class="panel">
            <div class="row-between">
              <div><strong>房間碼：</strong><span style="color:var(--accent);font-size:20px;font-weight:700;">${demo.roomId}</span>　<span class="tag">${PHASE_TEXT[demo.phase]}</span></div>
              <button class="btn btn-sm" id="t3-show-qr">顯示房間 QR 碼</button>
            </div>
            <table class="table mt-12"><thead><tr><th>玩家</th><th>身分</th><th>狀態</th></tr></thead><tbody>
              ${demo.players.map((p) => `<tr><td>${CKB.esc(p.nick)}${p.id === demo.hostId ? " [房主]" : ""}${p.id === "me" ? " (你)" : ""}</td><td>${p.role === "spectator" ? "觀戰者" : "玩家"}</td><td>${p.ready ? `<span class="tag ok">已準備</span>` : `<span class="tag">未準備</span>`}</td></tr>`).join("")}
            </tbody></table>
            <div class="row mt-16">
              ${demo.myRole === "player" ? `<button class="btn" id="t3-toggle-ready">切換準備狀態</button>` : ""}
              ${demo.hostId === "me" && demo.phase === "LOBBY" ? `<button class="btn btn-primary" id="t3-start-game">開始比賽（房主）</button>` : ""}
              <button class="btn btn-danger" id="t3-leave">離開房間</button>
            </div>
          </div>` : `<div class="panel muted">尚未加入房間，請先回首頁建立／加入房間。</div>`;
      }
    } else if (sub === "game") {
      if (remote) {
        const kw = remote.q ? CKB.KEYWORDS[remote.q.keyword_id] : null;
        const canAns = remote.phase === "PLAYING" && remote.myRole === "player" && !remote.answered && kw;
        const rBoard = remote.board.map((p) => ({ id: p.player_id, nick: p.nickname, score: p.score, correct: p.correct }));
        body = `
          <div class="panel">
            <div class="row-between">
              <div class="row">
                <span class="tag">遠端 ${remote.roomId}</span>
                <span class="tag">${PHASE_TEXT[remote.phase] || remote.phase}</span>
                <span class="tag ${remote.myRole === "spectator" ? "warn" : "ok"}">${remote.myRole === "spectator" ? "觀戰模式（唯讀）" : "參賽玩家"}</span>
              </div>
              <strong>第 ${remote.round}/${remote.totalRounds} 回合</strong>
            </div>
            ${kw
              ? `<p style="font-size:20px;margin:16px 0 8px;">${CKB.esc(kw.meaning)}</p>
                 <div class="options-grid">
                   ${remote.q.options.map((oid, i) =>
                     `<button class="btn opt-btn" data-t3ropt="${i}" ${canAns ? "" : "disabled"}>${i + 1}. ${CKB.esc(CKB.KEYWORDS[oid].word)}</button>`
                   ).join("")}
                 </div>
                 <div class="muted">${CKB.esc(remote.feedback)}</div>`
              : `<p class="muted mt-12">等待遠端權威遊戲服務同步題目…</p>`}
          </div>
          <div class="panel">
            <div class="row-between"><h3 style="margin:0;">即時排行榜（權威計分）</h3><button class="btn btn-danger btn-sm" id="t3-leave">離開房間</button></div>
            <div class="mt-12">${renderBoardHtml(rBoard)}</div>
          </div>`;
      } else if (!demo) {
        body = `<div class="panel muted">尚未進入任何比賽房間。</div>`;
      } else {
        const sec = Math.max(0, Math.ceil(demo.timerMs / 1000));
        const kw = demo.q ? CKB.KEYWORDS[demo.q.keywordId] : null;
        const me = demo.players.find((p) => p.id === "me");
        const canAns = demo.phase === "PLAYING" && demo.myRole === "player" && me && !me.answered;
        body = `
          <div class="panel">
            <div class="row-between">
              <div class="row">
                <span class="tag">房間 ${demo.roomId}</span>
                <span class="tag">${PHASE_TEXT[demo.phase]}</span>
                <span class="tag ${demo.myRole === "spectator" ? "warn" : "ok"}">${demo.myRole === "spectator" ? "觀戰模式（唯讀）" : "參賽玩家"}</span>
              </div>
              <strong>第 ${demo.round}/${demo.totalRounds} 回合 · 剩餘 ${sec} 秒</strong>
            </div>
            ${demo.phase === "COUNTDOWN"
              ? `<h2 style="text-align:center;margin:32px 0;">比賽即將開始：${sec}…</h2>`
              : kw
                ? `<p style="font-size:20px;margin:16px 0 8px;">${CKB.esc(kw.meaning)}</p>
                   <div class="options-grid">
                     ${demo.q.options.map((oid, i) =>
                       `<button class="btn opt-btn" data-t3opt="${i}" ${canAns ? "" : "disabled"}>${i + 1}. ${CKB.esc(CKB.KEYWORDS[oid].word)}</button>`
                     ).join("")}
                   </div>
                   <div class="muted">${CKB.esc(demo.feedback)}</div>`
                : ""}
          </div>
          <div class="panel">
            <div class="row-between"><h3 style="margin:0;">即時排行榜（權威計分）</h3><button class="btn btn-danger btn-sm" id="t3-leave">離開房間</button></div>
            <div class="mt-12">${renderBoardHtml(ranking())}</div>
          </div>`;
      }
    } else if (sub === "rank") {
      const list = remote
        ? remote.board.map((p) => ({ id: p.player_id, nick: p.nickname, score: p.score, correct: p.correct }))
        : ranking();
      body = `<div class="panel"><h3>權威即時排行榜</h3>${renderBoardHtml(list)}</div>`;
    } else if (sub === "result") {
      const list = remote
        ? remote.board.map((p) => ({ id: p.player_id, nick: p.nickname, score: p.score, correct: p.correct }))
        : ranking();
      body = `<div class="panel">
        <h3>比賽結束 · 最終名次</h3>
        <div class="mt-12">${renderBoardHtml(list)}</div>
        <div class="row mt-16">
          ${demo ? `<button class="btn btn-primary" id="t3-back-lobby">回到大廳</button>` : ""}
          <button class="btn" id="t3-leave">回首頁</button>
        </div>
      </div>`;
    }

    el.innerHTML = `<h1 class="page-title">任務 3 · 多人 PK</h1>
      <p class="page-sub">支援 QR 碼產生與掃描／連結加入房間、即時同步答題、觀戰唯讀與權威排行榜。</p>
      <div class="subnav">${SUBS.map(([id, label]) =>
        `<button class="subnav-btn ${sub === id ? "active" : ""}" data-t3sub="${id}">${label}</button>`
      ).join("")}</div>${body}`;

    el.querySelectorAll("[data-t3sub]").forEach((b) => b.onclick = () => { sub = b.dataset.t3sub; render(el); });
    const nick = el.querySelector("#t3-nick");
    if (nick) nick.onchange = () => { cfg.nickname = nick.value.trim() || "Player1"; CKB.Store.saveConfig(cfg); };
    const host = el.querySelector("#t3-host");
    if (host) host.onchange = () => { cfg.brokerHost = host.value.trim() || "127.0.0.1"; CKB.Store.saveConfig(cfg); };
    const port = el.querySelector("#t3-port");
    if (port) port.onchange = () => { cfg.brokerPort = Number(port.value) || 1883; CKB.Store.saveConfig(cfg); };
    const room = el.querySelector("#t3-room");
    if (room) room.onchange = () => { roomInput = room.value.trim().toUpperCase() || "RM1001"; };
    const role = el.querySelector("#t3-role");
    if (role) role.onchange = () => { roleInput = role.value; };

    const dp = el.querySelector("#t3-demo-play");
    if (dp) dp.onclick = () => startDemo("player", roomInput);
    const ds = el.querySelector("#t3-demo-spec");
    if (ds) ds.onclick = () => startDemo("spectator", roomInput);
    const tls = el.querySelector("#t3-tls");
    if (tls) tls.onchange = () => { useTls = tls.checked; };
    const api = el.querySelector("#t3-api-base");
    if (api) api.onchange = () => { apiBase = api.value.trim(); cfg.apiBase = apiBase; CKB.Store.saveConfig(cfg); };
    const cr = el.querySelector("#t3-create-remote");
    if (cr) cr.onclick = () => prepareAndJoinRemoteRoom("", "player", true);
    const dc = el.querySelector("#t3-disconnect");
    if (dc) dc.onclick = () => mqttClient.disconnect();
    const jr = el.querySelector("#t3-join-remote");
    if (jr) jr.onclick = () => prepareAndJoinRemoteRoom(roomInput, roleInput, false);
    const qj = el.querySelector("#t3-qr-join");
    if (qj) qj.onclick = openQrJoinModal;
    const cq = el.querySelector("#t3-show-create-qr");
    if (cq) cq.onclick = openCreateQrModal;
    const sq = el.querySelector("#t3-show-qr");
    if (sq) sq.onclick = openQrShowModal;

    const tr = el.querySelector("#t3-toggle-ready");
    if (tr) tr.onclick = () => {
      const me = demo.players.find((p) => p.id === "me");
      if (me) me.ready = !me.ready;
      render(el);
    };
    const rr = el.querySelector("#t3-remote-ready");
    if (rr) rr.onclick = () => {
      remote.ready = !remote.ready;
      publishPresence(remote, true);
      render(el);
    };
    el.querySelectorAll("[data-t3ropt]").forEach((b) => b.onclick = () => {
      if (!remote || remote.answered || !remote.q || remote.myRole === "spectator") return;
      const oid = remote.q.options[Number(b.dataset.t3ropt)];
      const word = CKB.KEYWORDS[oid]?.word || "";
      remote.answered = true;
      remote.feedback = "已送出答案，等待遠端權威遊戲服務計分…";
      mqttClient.publish(`ckb/v1/rooms/${remote.roomId}/players/${myId}/answer`, JSON.stringify({
        protocol_version: 1,
        room_id: remote.roomId,
        round_id: remote.q.round_id,
        player_id: myId,
        answer_id: `w_${++answerSeq}`,
        question_id: remote.q.question_id,
        answer: word
      }), 1, false);
      render(el);
    });
    const sg = el.querySelector("#t3-start-game");
    if (sg) sg.onclick = startGame;
    el.querySelectorAll("[data-t3opt]").forEach((b) => b.onclick = () => {
      submitAnswer("me", Number(b.dataset.t3opt));
      render(el);
    });
    const lv = el.querySelector("#t3-leave");
    if (lv) lv.onclick = leaveRoom;
    const bl = el.querySelector("#t3-back-lobby");
    if (bl) bl.onclick = () => { demo.phase = "LOBBY"; sub = "lobby"; render(el); };
  }

  return {
    render,
    handleHashJoin(hash) {
      const p = CKB.QR.parseJoinText(hash);
      if (p) return applyJoinParsed(p);
    },
    handleHashCreate,
    leave() { stopCamera(); }
  };
})();
