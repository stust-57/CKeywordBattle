/* 任務 1：學習與練習（完全離線） */
window.CKB = window.CKB || {};

CKB.Task1 = (function () {
  const SUBS = [
    ["home", "首頁"], ["dict", "字典"], ["card", "學習卡"],
    ["quiz", "四選一測驗"], ["wrong", "錯題本"], ["progress", "進度"]
  ];

  let sub = "home";
  let dictQuery = "";
  let dictSel = 0;
  let cardIdx = Math.floor(Math.random() * CKB.KEYWORDS.length);
  let cardFlipped = false;

  let quiz = null; // { pool, idx, score, correct, wrong, answered, q }
  let quizCount = 10;

  function renderSubnav() {
    return `<div class="subnav">${SUBS.map(([id, label]) =>
      `<button class="subnav-btn ${sub === id ? "active" : ""}" data-t1sub="${id}">${label}</button>`
    ).join("")}</div>`;
  }

  function render(el) {
    const st = CKB.Store.getTask1();
    const acc = st.answered > 0 ? Math.round((st.correct / st.answered) * 100) : 0;
    let body = "";

    if (sub === "home") {
      body = `
        <div class="stats-row">
          <div class="stat-box"><div class="stat-label">累積測驗場次</div><div class="stat-val">${st.quizzes}</div></div>
          <div class="stat-box"><div class="stat-label">累積答題數</div><div class="stat-val">${st.answered}</div></div>
          <div class="stat-box"><div class="stat-label">正確率</div><div class="stat-val">${acc}%</div></div>
          <div class="stat-box"><div class="stat-label">單場最高分</div><div class="stat-val">${st.best}</div></div>
          <div class="stat-box"><div class="stat-label">錯題本數量</div><div class="stat-val">${st.wrongIds.length}</div></div>
        </div>
        <div class="panel">
          <h3>快速開始</h3>
          <div class="row">
            <button class="btn btn-primary" data-t1sub="quiz">開始四選一測驗</button>
            <button class="btn" data-t1sub="dict">瀏覽 C11 關鍵字字典（44 筆）</button>
            <button class="btn" data-t1sub="card">隨機學習卡</button>
            <button class="btn" data-t1sub="wrong">複習錯題本</button>
          </div>
        </div>`;
    } else if (sub === "dict") {
      const q = dictQuery.trim().toLowerCase();
      const filtered = CKB.KEYWORDS.map((k, i) => ({ ...k, i })).filter((k) =>
        !q || k.word.toLowerCase().startsWith(q) || k.cat.includes(q) || k.meaning.includes(q)
      );
      if (!filtered.some((k) => k.i === dictSel) && filtered.length) dictSel = filtered[0].i;
      const cur = CKB.KEYWORDS[dictSel];
      body = `
        <div class="panel">
          <div class="row-between">
            <input class="input" id="t1-dict-search" placeholder="搜尋關鍵字開頭、分類或中文說明…" value="${CKB.esc(dictQuery)}" style="min-width:280px;flex:1;">
            <span class="muted">符合 ${filtered.length} / ${CKB.KEYWORDS.length} 筆</span>
          </div>
          <div class="dict-layout mt-12">
            <div class="dict-list">
              ${filtered.map((k) =>
                `<button class="dict-item ${k.i === dictSel ? "active" : ""}" data-t1kw="${k.i}">
                  <span>${CKB.esc(k.word)}</span><span class="muted" style="font-size:12px;">${CKB.esc(k.cat)}</span>
                </button>`
              ).join("") || `<div class="muted" style="padding:12px;">無符合結果</div>`}
            </div>
            <div class="panel" style="margin:0;background:var(--bg);">
              <h2 style="margin:0 0 8px;color:var(--accent);">${CKB.esc(cur.word)}</h2>
              <div class="tag">${CKB.esc(cur.cat)}</div>
              <p class="mt-12"><strong>功能說明：</strong>${CKB.esc(cur.meaning)}</p>
              <div class="muted" style="font-size:13px;margin-bottom:6px;">程式範例：</div>
              <div class="code-box">${CKB.esc(cur.example)}</div>
            </div>
          </div>
        </div>`;
    } else if (sub === "card") {
      const k = CKB.KEYWORDS[cardIdx];
      body = `
        <div class="panel" style="text-align:center;padding:32px 24px;">
          <div class="muted" style="font-size:13px;">關鍵字學習卡（${cardIdx + 1} / ${CKB.KEYWORDS.length}）</div>
          <div style="font-size:40px;font-weight:700;color:var(--accent);margin:14px 0;">${CKB.esc(k.word)}</div>
          <div class="tag">${CKB.esc(k.cat)}</div>
          ${cardFlipped
            ? `<p style="font-size:19px;margin:20px 0 12px;">${CKB.esc(k.meaning)}</p>
               <div class="code-box" style="text-align:left;max-width:520px;margin:0 auto;">${CKB.esc(k.example)}</div>`
            : `<p class="muted" style="margin:24px 0;">想一想它的用途，再按下方翻開解答</p>`}
          <div class="row mt-16" style="justify-content:center;">
            <button class="btn btn-primary" id="t1-card-flip">${cardFlipped ? "隱藏解答" : "翻開解答"}</button>
            <button class="btn" id="t1-card-next">下一張（隨機）</button>
          </div>
        </div>`;
    } else if (sub === "quiz") {
      if (!quiz) {
        body = `
          <div class="panel">
            <h3>四選一測驗設定</h3>
            <p class="muted">每題 100 分；作答後立即顯示解析，錯題會自動收進跨次保存的錯題本。</p>
            <div class="row mt-12">
              <label>題數：
                <select id="t1-q-count">
                  ${[5, 10, 20].map((n) => `<option value="${n}" ${n === quizCount ? "selected" : ""}>${n} 題</option>`).join("")}
                </select>
              </label>
              <button class="btn btn-primary" id="t1-q-start">開始測驗</button>
            </div>
          </div>`;
      } else if (quiz.done) {
        body = `
          <div class="panel">
            <h3>測驗結果</h3>
            <div class="stats-row mt-12">
              <div class="stat-box"><div class="stat-label">總題數</div><div class="stat-val">${quiz.total}</div></div>
              <div class="stat-box"><div class="stat-label">答對</div><div class="stat-val" style="color:var(--ok);">${quiz.correct}</div></div>
              <div class="stat-box"><div class="stat-label">本次得分</div><div class="stat-val">${quiz.score}</div></div>
              <div class="stat-box"><div class="stat-label">歷史最高分</div><div class="stat-val">${st.best}</div></div>
            </div>
            <div class="row">
              <button class="btn btn-primary" id="t1-q-again">再測一次</button>
              <button class="btn" data-t1sub="wrong">查看錯題本</button>
            </div>
          </div>`;
      } else {
        const kw = CKB.KEYWORDS[quiz.q.keywordId];
        body = `
          <div class="panel">
            <div class="row-between">
              <span class="tag">第 ${quiz.idx + 1} / ${quiz.total} 題</span>
              <span class="muted">目前得分：${quiz.score}</span>
            </div>
            <p style="font-size:19px;margin:16px 0 8px;">${CKB.esc(kw.meaning)}</p>
            <div class="muted" style="font-size:13px;">請選出對應的 C11 關鍵字：</div>
            <div class="options-grid">
              ${quiz.q.options.map((oid, i) => {
                let cls = "btn opt-btn";
                if (quiz.answered) {
                  if (i === quiz.q.correct) cls += " correct";
                  else if (i === quiz.picked) cls += " wrong";
                }
                return `<button class="${cls}" data-t1opt="${i}" ${quiz.answered ? "disabled" : ""}>${i + 1}. ${CKB.esc(CKB.KEYWORDS[oid].word)}</button>`;
              }).join("")}
            </div>
            ${quiz.answered
              ? `<p class="${quiz.picked === quiz.q.correct ? "feedback-ok" : "feedback-bad"}">
                   ${quiz.picked === quiz.q.correct ? "✓ 正確！" : `✗ 正確答案：${CKB.esc(kw.word)}`}
                 </p>
                 <div class="code-box">${CKB.esc(kw.example)}</div>
                 <div class="mt-12"><button class="btn btn-primary" id="t1-q-next">${quiz.idx + 1 >= quiz.total ? "查看結果" : "下一題"}</button></div>`
              : `<div class="muted" style="font-size:13px;">點選一個選項即可批改並顯示解析</div>`}
          </div>`;
      }
    } else if (sub === "wrong") {
      const list = st.wrongIds.filter((i) => i >= 0 && i < CKB.KEYWORDS.length);
      body = `
        <div class="panel">
          <div class="row-between">
            <h3 style="margin:0;">錯題本（共 ${list.length} 筆，跨次保存）</h3>
            <div class="row">
              <button class="btn btn-primary btn-sm" id="t1-w-retry" ${list.length ? "" : "disabled"}>重測錯題</button>
              <button class="btn btn-danger btn-sm" id="t1-w-clear" ${list.length ? "" : "disabled"}>清空錯題本</button>
            </div>
          </div>
          ${list.length
            ? `<table class="table mt-12"><thead><tr><th>關鍵字</th><th>分類</th><th>中文說明</th></tr></thead><tbody>
                ${list.map((i) => {
                  const k = CKB.KEYWORDS[i];
                  return `<tr><td style="color:var(--accent);font-weight:700;">${CKB.esc(k.word)}</td><td>${CKB.esc(k.cat)}</td><td>${CKB.esc(k.meaning)}</td></tr>`;
                }).join("")}
               </tbody></table>`
            : `<p class="muted mt-12">目前沒有錯題！完成測驗後答錯的關鍵字會自動收集在此。</p>`}
        </div>`;
    } else if (sub === "progress") {
      body = `
        <div class="panel">
          <h3>學習進度與紀錄（本機 localStorage）</h3>
          <div class="stats-row mt-12">
            <div class="stat-box"><div class="stat-label">累積測驗</div><div class="stat-val">${st.quizzes}</div></div>
            <div class="stat-box"><div class="stat-label">累積答題</div><div class="stat-val">${st.answered}</div></div>
            <div class="stat-box"><div class="stat-label">累積答對</div><div class="stat-val">${st.correct}</div></div>
            <div class="stat-box"><div class="stat-label">正確率</div><div class="stat-val">${acc}%</div></div>
            <div class="stat-box"><div class="stat-label">單場最佳</div><div class="stat-val">${st.best}</div></div>
          </div>
          <button class="btn btn-danger" id="t1-reset-progress">重置任務 1 進度</button>
        </div>`;
    }

    el.innerHTML = `<h1 class="page-title">任務 1 · 學習與練習</h1>
      <p class="page-sub">完全離線可用；共用 44 筆 C11 標準關鍵字題庫。</p>
      ${renderSubnav()}${body}`;
    bind(el);
  }

  function startQuiz(pool, count) {
    const usePool = pool && pool.length ? pool.slice() : null;
    const total = usePool ? usePool.length : count;
    quiz = {
      pool: usePool, total, idx: 0, score: 0, correct: 0,
      answered: false, picked: -1, done: false,
      q: CKB.makeChoiceQuestion(usePool ? usePool[0] : undefined)
    };
    sub = "quiz";
  }

  function bind(el) {
    el.querySelectorAll("[data-t1sub]").forEach((b) => {
      b.onclick = () => { sub = b.dataset.t1sub; render(el); };
    });
    el.querySelectorAll("[data-t1kw]").forEach((b) => {
      b.onclick = () => { dictSel = Number(b.dataset.t1kw); render(el); };
    });
    const search = el.querySelector("#t1-dict-search");
    if (search) {
      search.oninput = () => {
        dictQuery = search.value;
        const pos = search.selectionStart;
        render(el);
        const s2 = el.querySelector("#t1-dict-search");
        if (s2) { s2.focus(); s2.setSelectionRange(pos, pos); }
      };
    }
    const flip = el.querySelector("#t1-card-flip");
    if (flip) flip.onclick = () => { cardFlipped = !cardFlipped; render(el); };
    const nextCard = el.querySelector("#t1-card-next");
    if (nextCard) nextCard.onclick = () => {
      cardIdx = Math.floor(Math.random() * CKB.KEYWORDS.length);
      cardFlipped = false;
      render(el);
    };
    const qCnt = el.querySelector("#t1-q-count");
    if (qCnt) qCnt.onchange = () => { quizCount = Number(qCnt.value); };
    const qStart = el.querySelector("#t1-q-start");
    if (qStart) qStart.onclick = () => { startQuiz(null, quizCount); render(el); };
    const qAgain = el.querySelector("#t1-q-again");
    if (qAgain) qAgain.onclick = () => { quiz = null; render(el); };

    el.querySelectorAll("[data-t1opt]").forEach((b) => {
      b.onclick = () => {
        if (!quiz || quiz.answered) return;
        const p = Number(b.dataset.t1opt);
        quiz.picked = p;
        quiz.answered = true;
        const st = CKB.Store.getTask1();
        st.answered++;
        if (p === quiz.q.correct) {
          quiz.correct++;
          quiz.score += 100;
          st.correct++;
        } else if (!st.wrongIds.includes(quiz.q.keywordId)) {
          st.wrongIds.push(quiz.q.keywordId);
        }
        CKB.Store.saveTask1(st);
        render(el);
      };
    });

    const qNext = el.querySelector("#t1-q-next");
    if (qNext) qNext.onclick = () => {
      quiz.idx++;
      if (quiz.idx >= quiz.total) {
        quiz.done = true;
        const st = CKB.Store.getTask1();
        st.quizzes++;
        if (quiz.score > st.best) st.best = quiz.score;
        CKB.Store.saveTask1(st);
      } else {
        quiz.answered = false;
        quiz.picked = -1;
        quiz.q = CKB.makeChoiceQuestion(quiz.pool ? quiz.pool[quiz.idx] : undefined);
      }
      render(el);
    };

    const wRetry = el.querySelector("#t1-w-retry");
    if (wRetry) wRetry.onclick = () => {
      const st = CKB.Store.getTask1();
      if (st.wrongIds.length) { startQuiz(st.wrongIds, st.wrongIds.length); render(el); }
    };
    const wClear = el.querySelector("#t1-w-clear");
    if (wClear) wClear.onclick = () => {
      if (confirm("確定清空錯題本嗎？")) {
        const st = CKB.Store.getTask1();
        st.wrongIds = [];
        CKB.Store.saveTask1(st);
        render(el);
      }
    };
    const reset = el.querySelector("#t1-reset-progress");
    if (reset) reset.onclick = () => {
      if (confirm("確定重置任務 1 所有學習進度與錯題本嗎？")) {
        CKB.Store.saveTask1({ quizzes: 0, answered: 0, correct: 0, best: 0, wrongIds: [] });
        render(el);
      }
    };
  }

  return { render, leave() {} };
})();
