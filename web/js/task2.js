/* 任務 2：個人競賽（限時 / 闖關 / 生存 + 歷史 + 趨勢圖 + 9 成就徽章） */
window.CKB = window.CKB || {};

CKB.Task2 = (function () {
  const MODE_NAME = { timed: "限時挑戰", stages: "闖關", survival: "生存" };
  const DIFF_NAME = { easy: "簡單", normal: "普通", hard: "困難" };
  const STAGE_Q = [0, 5, 8, 10];
  const SUBS = [["home", "首頁／競賽"], ["result", "結算"], ["history", "歷史"], ["stats", "統計"], ["badges", "成就"]];

  let sub = "home";
  let cfgMode = "timed", cfgDiff = "normal", cfgCount = 10;
  let sess = null;
  let timer = null;
  let lastResult = null;
  let containerEl = null;

  function timeLimitMs(mode, diff, stage) {
    if (mode === "timed") return { easy: 30000, normal: 15000, hard: 8000 }[diff];
    if (mode === "survival") return { easy: 15000, normal: 10000, hard: 6000 }[diff];
    const table = {
      easy: [0, 20000, 15000, 10000],
      normal: [0, 15000, 12000, 8000],
      hard: [0, 10000, 8000, 5000]
    };
    return table[diff][stage || 1];
  }

  function computeBadges(store) {
    const recs = store.records;
    const topScore = recs.reduce((m, r) => Math.max(m, r.score), 0);
    const maxStreak = recs.reduce((m, r) => Math.max(m, r.maxStreak), 0);
    const stagesDone = recs.some((r) => r.reason === "LEVELS_DONE");
    const clean5 = recs.some((r) => r.wrong === 0 && r.timeout === 0 && r.correct >= 5);
    const modes = new Set(recs.map((r) => r.mode)).size;
    const surv10 = recs.some((r) => r.mode === "survival" && r.correct >= 10);
    return [
      { title: "初臨賽場", desc: "完成第 1 場競賽", done: store.totalMatches >= 1 },
      { title: "百點新秀", desc: "單場得分 ≥ 100", done: topScore >= 100 },
      { title: "五百強者", desc: "單場得分 ≥ 500", done: topScore >= 500 },
      { title: "千點宗師", desc: "單場得分 ≥ 1000", done: topScore >= 1000 },
      { title: "連對高手", desc: "單場最高連對 ≥ 10", done: maxStreak >= 10 },
      { title: "闖關王者", desc: "闖關模式 3 關全破", done: stagesDone },
      { title: "全對大師", desc: "單場答對 ≥ 5 題且零失誤", done: clean5 },
      { title: "三模式制霸", desc: "限時／闖關／生存各完成至少 1 場", done: modes >= 3 },
      { title: "生存者", desc: "生存模式單場答對 ≥ 10 題", done: surv10 }
    ];
  }

  function bestOfMode(store, mode) {
    return store.records.filter((r) => r.mode === mode).reduce((m, r) => Math.max(m, r.score), 0);
  }

  function stopTimer() {
    if (timer) { clearInterval(timer); timer = null; }
  }

  function startMatch() {
    const tlim = timeLimitMs(cfgMode, cfgDiff, 1);
    sess = {
      status: "RUNNING", mode: cfgMode, diff: cfgDiff, totalCount: cfgCount,
      stage: 1, stageDone: 0, stageCorrect: 0,
      lives: cfgMode === "survival" ? 3 : 0,
      done: 0, correct: 0, wrong: 0, timeout: 0,
      score: 0, streak: 0, maxStreak: 0,
      timePerMs: tlim, timeLeftMs: tlim,
      q: CKB.makeChoiceQuestion(), feedback: "", reason: ""
    };
    sub = "home";
    stopTimer();
    timer = setInterval(tick, 100);
    if (containerEl) render(containerEl);
  }

  function finishMatch(reason) {
    stopTimer();
    sess.status = "FINISHED";
    sess.reason = reason;
    const store = CKB.Store.getTask2();
    const prevBest = bestOfMode(store, sess.mode);
    const rec = {
      at: new Date().toLocaleString("zh-Hant"),
      mode: sess.mode, diff: sess.diff, reason,
      score: sess.score, correct: sess.correct, wrong: sess.wrong, timeout: sess.timeout,
      maxStreak: sess.maxStreak
    };
    store.totalMatches++;
    store.records.push(rec);
    if (store.records.length > 100) store.records = store.records.slice(-100);
    CKB.Store.saveTask2(store);
    lastResult = { ...rec, newBest: sess.score > prevBest && sess.score > 0 };
    sess = null;
    sub = "result";
    CKB.setStatus("比賽結束，已結算並存檔");
    if (containerEl) render(containerEl);
  }

  function advanceAfterQuestion() {
    if (sess.mode === "timed") {
      if (sess.done >= sess.totalCount) return finishMatch("ALL_DONE");
    } else if (sess.mode === "survival") {
      if (sess.lives <= 0) return finishMatch("OUT_OF_LIVES");
    } else if (sess.mode === "stages") {
      const need = STAGE_Q[sess.stage];
      if (sess.stageDone >= need) {
        if (sess.stageCorrect * 5 >= need * 3) {
          sess.score += sess.stage * 100;
          if (sess.stage >= 3) return finishMatch("LEVELS_DONE");
          sess.stage++;
          sess.stageDone = 0;
          sess.stageCorrect = 0;
          sess.timePerMs = timeLimitMs("stages", sess.diff, sess.stage);
        } else {
          return finishMatch("STAGE_FAILED");
        }
      }
    }
    sess.timeLeftMs = sess.timePerMs;
    sess.q = CKB.makeChoiceQuestion();
    if (containerEl) render(containerEl);
  }

  function answer(choice) {
    if (!sess || sess.status !== "RUNNING") return;
    sess.done++;
    sess.stageDone++;
    const rightWord = CKB.KEYWORDS[sess.q.keywordId].word;
    if (choice === sess.q.correct) {
      const bonus = Math.min(sess.streak * 10, 50);
      sess.score += 100 + bonus;
      sess.correct++;
      sess.stageCorrect++;
      sess.streak++;
      if (sess.streak > sess.maxStreak) sess.maxStreak = sess.streak;
      sess.feedback = `✓ 正確！+${100 + bonus} 分（連對 ${sess.streak}）`;
    } else {
      sess.wrong++;
      sess.streak = 0;
      if (sess.mode === "survival") sess.lives--;
      sess.feedback = `✗ 答錯！正確答案：${rightWord}`;
    }
    advanceAfterQuestion();
  }

  function tick() {
    if (!sess || sess.status !== "RUNNING") return;
    sess.timeLeftMs -= 100;
    if (sess.timeLeftMs <= 0) {
      sess.done++;
      sess.stageDone++;
      sess.wrong++;
      sess.timeout++;
      sess.streak = 0;
      if (sess.mode === "survival") sess.lives--;
      sess.feedback = "⏱ 逾時！記為答錯，已自動換題";
      advanceAfterQuestion();
      return;
    }
    const bar = containerEl && containerEl.querySelector("#t2-timer-bar");
    const txt = containerEl && containerEl.querySelector("#t2-timer-txt");
    if (bar && txt) {
      const pct = Math.max(0, (sess.timeLeftMs / sess.timePerMs) * 100);
      bar.style.width = `${pct}%`;
      bar.classList.toggle("danger", pct < 30);
      txt.textContent = `${(sess.timeLeftMs / 1000).toFixed(1)} 秒`;
    }
  }

  function drawChart(canvas, records) {
    if (!canvas) return;
    const ctx = canvas.getContext("2d");
    const w = canvas.width = canvas.clientWidth || 680;
    const h = canvas.height = 220;
    ctx.fillStyle = "#0d192b";
    ctx.fillRect(0, 0, w, h);
    const recent = records.slice(-15);
    if (!recent.length) {
      ctx.fillStyle = "#a0b5c7";
      ctx.font = "14px sans-serif";
      ctx.fillText("尚無競賽紀錄，完成比賽後自動繪製趨勢圖。", 20, h / 2);
      return;
    }
    const maxS = Math.max(100, ...recent.map((r) => r.score));
    const pad = 28;
    const bw = Math.max(12, Math.floor((w - pad * 2) / recent.length) - 6);
    recent.forEach((r, i) => {
      const bh = Math.round((r.score / maxS) * (h - 56));
      const x = pad + i * ((w - pad * 2) / recent.length);
      const y = h - 28 - bh;
      ctx.fillStyle = "#30bed2";
      ctx.fillRect(x, y, bw, bh);
      ctx.fillStyle = "#ebf4fa";
      ctx.font = "11px sans-serif";
      ctx.fillText(String(r.score), x, Math.max(14, y - 5));
    });
  }

  function render(el) {
    containerEl = el;
    const store = CKB.Store.getTask2();
    const badges = computeBadges(store);
    const unlockedCount = badges.filter((b) => b.done).length;
    let body = "";

    if (sub === "home") {
      if (!sess) {
        body = `
          <div class="stats-row">
            <div class="stat-box"><div class="stat-label">總場次</div><div class="stat-val">${store.totalMatches}</div></div>
            <div class="stat-box"><div class="stat-label">限時最佳</div><div class="stat-val">${bestOfMode(store, "timed")}</div></div>
            <div class="stat-box"><div class="stat-label">闖關最佳</div><div class="stat-val">${bestOfMode(store, "stages")}</div></div>
            <div class="stat-box"><div class="stat-label">生存最佳</div><div class="stat-val">${bestOfMode(store, "survival")}</div></div>
            <div class="stat-box"><div class="stat-label">成就徽章</div><div class="stat-val">${unlockedCount}/9</div></div>
          </div>
          <div class="panel">
            <h3>賽前設定</h3>
            <div class="row mt-12">
              ${["timed", "stages", "survival"].map((m) =>
                `<button class="btn ${cfgMode === m ? "btn-primary" : ""}" data-t2mode="${m}">${MODE_NAME[m]}</button>`
              ).join("")}
            </div>
            <p class="muted mt-12" style="font-size:14px;">
              ${cfgMode === "timed" ? "限時挑戰：自訂題數（1–50），每題依難度倒數。" :
                cfgMode === "stages" ? "闖關模式：共 3 關（5/8/10 題），答對率 ≥ 60% 過關，過關加分 +100/200/300。" :
                "生存模式：共 3 條生命，答錯或逾時扣 1 命，歸零結束。"}
              計分：100 + min(10×連對, 50)。
            </p>
            <div class="row mt-12">
              <label>難度：
                <select id="t2-diff">
                  ${["easy", "normal", "hard"].map((d) => `<option value="${d}" ${cfgDiff === d ? "selected" : ""}>${DIFF_NAME[d]}</option>`).join("")}
                </select>
              </label>
              ${cfgMode === "timed"
                ? `<label>題數：<input class="input" id="t2-cnt" type="number" min="1" max="50" value="${cfgCount}" style="width:90px;"></label>` : ""}
              <button class="btn btn-primary" id="t2-start">開始比賽</button>
            </div>
          </div>`;
      } else if (sess.status === "PAUSED") {
        body = `
          <div class="panel" style="text-align:center;padding:34px;">
            <h2>比賽已暫停</h2>
            <p class="muted">目前得分：${sess.score} ｜ 已答：${sess.done} ｜ 連對：${sess.streak}</p>
            <div class="row mt-16" style="justify-content:center;">
              <button class="btn btn-primary" id="t2-resume">繼續比賽</button>
              <button class="btn btn-danger" id="t2-end">主動結束並結算</button>
            </div>
          </div>`;
      } else {
        const pct = Math.max(0, (sess.timeLeftMs / sess.timePerMs) * 100);
        const kw = CKB.KEYWORDS[sess.q.keywordId];
        body = `
          <div class="panel">
            <div class="row-between">
              <div class="row">
                <span class="tag">${MODE_NAME[sess.mode]} · ${DIFF_NAME[sess.diff]}</span>
                ${sess.mode === "stages" ? `<span class="tag warn">第 ${sess.stage}/3 關（${sess.stageDone}/${STAGE_Q[sess.stage]}）</span>` : ""}
                ${sess.mode === "survival" ? `<span class="tag bad">生命：${"♥".repeat(sess.lives)}${"♡".repeat(Math.max(0, 3 - sess.lives))}</span>` : ""}
                ${sess.mode === "timed" ? `<span class="tag">題序 ${sess.done + 1}/${sess.totalCount}</span>` : ""}
              </div>
              <strong id="t2-timer-txt">${(sess.timeLeftMs / 1000).toFixed(1)} 秒</strong>
            </div>
            <div class="timer-bar-wrap"><div class="timer-bar ${pct < 30 ? "danger" : ""}" id="t2-timer-bar" style="width:${pct}%"></div></div>
            <div class="muted" style="font-size:14px;">得分：<strong style="color:var(--accent);">${sess.score}</strong> ｜ 連對：${sess.streak}</div>
            <p style="font-size:20px;margin:14px 0 8px;">${CKB.esc(kw.meaning)}</p>
            <div class="options-grid">
              ${sess.q.options.map((oid, i) =>
                `<button class="btn opt-btn" data-t2opt="${i}">${i + 1}. ${CKB.esc(CKB.KEYWORDS[oid].word)}</button>`
              ).join("")}
            </div>
            <div class="row-between">
              <span class="muted">${CKB.esc(sess.feedback)}</span>
              <div class="row">
                <button class="btn btn-sm" id="t2-pause">暫停</button>
                <button class="btn btn-danger btn-sm" id="t2-end">結束比賽</button>
              </div>
            </div>
          </div>`;
      }
    } else if (sub === "result") {
      const r = lastResult;
      body = r ? `
        <div class="panel">
          <h3>本場結算 ${r.newBest ? `<span class="tag ok">新模式最佳！</span>` : ""}</h3>
          <div class="stats-row mt-12">
            <div class="stat-box"><div class="stat-label">模式</div><div class="stat-val" style="font-size:20px;">${MODE_NAME[r.mode]}</div></div>
            <div class="stat-box"><div class="stat-label">得分</div><div class="stat-val">${r.score}</div></div>
            <div class="stat-box"><div class="stat-label">答對 / 答錯</div><div class="stat-val" style="font-size:20px;">${r.correct} / ${r.wrong}</div></div>
            <div class="stat-box"><div class="stat-label">最高連對</div><div class="stat-val">${r.maxStreak}</div></div>
          </div>
          <div class="row">
            <button class="btn btn-primary" data-t2sub="home">回首頁再戰</button>
            <button class="btn" data-t2sub="history">查看歷史</button>
            <button class="btn" data-t2sub="stats">查看趨勢圖</button>
          </div>
        </div>` : `<div class="panel muted">尚無結算資料。</div>`;
    } else if (sub === "history") {
      const recent = store.records.slice().reverse().slice(0, 20);
      body = `
        <div class="panel">
          <h3>歷史紀錄（最近 20 場，上限保存 100 場）</h3>
          ${recent.length ? `<table class="table mt-12"><thead><tr><th>時間</th><th>模式</th><th>難度</th><th>得分</th><th>對/錯/逾時</th><th>連對</th></tr></thead><tbody>
            ${recent.map((r) => `<tr><td>${CKB.esc(r.at)}</td><td>${MODE_NAME[r.mode]}</td><td>${DIFF_NAME[r.diff]}</td><td style="color:var(--accent);font-weight:700;">${r.score}</td><td>${r.correct}/${r.wrong}/${r.timeout}</td><td>${r.maxStreak}</td></tr>`).join("")}
          </tbody></table>` : `<p class="muted">尚無競賽紀錄。</p>`}
        </div>`;
    } else if (sub === "stats") {
      body = `<div class="panel"><h3>最近 15 場分數趨勢圖</h3><canvas class="chart-canvas" id="t2-chart"></canvas></div>`;
    } else if (sub === "badges") {
      body = `
        <div class="panel">
          <h3>成就徽章（已解鎖 ${unlockedCount} / ${badges.length}）</h3>
          <div class="badge-grid mt-12">
            ${badges.map((b) => `
              <div class="badge-item ${b.done ? "unlocked" : ""}">
                <div class="badge-title">${b.done ? "✓ " : "○ "}${b.title}</div>
                <div class="badge-desc">${b.desc}</div>
              </div>`).join("")}
          </div>
        </div>`;
    }

    el.innerHTML = `<h1 class="page-title">任務 2 · 個人競賽</h1>
      <p class="page-sub">完全離線可用；限時／闖關／生存三模式、連對加成、歷史紀錄與 9 枚成就徽章。</p>
      <div class="subnav">${SUBS.map(([id, label]) =>
        `<button class="subnav-btn ${sub === id ? "active" : ""}" data-t2sub="${id}">${label}</button>`
      ).join("")}</div>${body}`;

    if (sub === "stats") drawChart(el.querySelector("#t2-chart"), store.records);

    el.querySelectorAll("[data-t2sub]").forEach((b) => b.onclick = () => { sub = b.dataset.t2sub; render(el); });
    el.querySelectorAll("[data-t2mode]").forEach((b) => b.onclick = () => { cfgMode = b.dataset.t2mode; render(el); });
    const diff = el.querySelector("#t2-diff");
    if (diff) diff.onchange = () => { cfgDiff = diff.value; };
    const cnt = el.querySelector("#t2-cnt");
    if (cnt) cnt.onchange = () => { cfgCount = Math.min(50, Math.max(1, Number(cnt.value) || 10)); };
    const st = el.querySelector("#t2-start");
    if (st) st.onclick = startMatch;
    el.querySelectorAll("[data-t2opt]").forEach((b) => b.onclick = () => answer(Number(b.dataset.t2opt)));
    const pause = el.querySelector("#t2-pause");
    if (pause) pause.onclick = () => { sess.status = "PAUSED"; render(el); };
    const resume = el.querySelector("#t2-resume");
    if (resume) resume.onclick = () => { sess.status = "RUNNING"; render(el); };
    const end = el.querySelector("#t2-end");
    if (end) end.onclick = () => finishMatch("VOLUNTARY");
  }

  return {
    render,
    leave() {
      if (sess && sess.status === "RUNNING") sess.status = "PAUSED";
    }
  };
})();
