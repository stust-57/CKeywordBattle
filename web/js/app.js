/* C Keyword Battle Web App — 單一入口、Dashboard、導覽路由、共用 Modal */
window.CKB = window.CKB || {};

(function () {
  let currentPage = "dashboard";
  let onModalClose = null;
  const content = document.getElementById("app-content");
  const statusBar = document.getElementById("status-bar");

  CKB.setStatus = function (msg) { statusBar.textContent = msg; };

  CKB.openModal = function (title, html, onClose) {
    onModalClose = onClose || null;
    document.getElementById("modal-title").textContent = title;
    document.getElementById("modal-body").innerHTML = html;
    document.getElementById("modal-backdrop").classList.remove("hidden");
  };

  CKB.closeModal = function () {
    document.getElementById("modal-backdrop").classList.add("hidden");
    document.getElementById("modal-body").innerHTML = "";
    if (onModalClose) { const fn = onModalClose; onModalClose = null; fn(); }
  };

  document.getElementById("modal-close").onclick = CKB.closeModal;
  document.getElementById("modal-backdrop").onclick = (e) => {
    if (e.target.id === "modal-backdrop") CKB.closeModal();
  };

  function renderDashboard() {
    const t1 = CKB.Store.getTask1();
    const t2 = CKB.Store.getTask2();
    const acc = t1.answered > 0 ? Math.round((t1.correct / t1.answered) * 100) : 0;
    content.innerHTML = `
      <h1 class="page-title">功能總覽 Dashboard</h1>
      <p class="page-sub">由同一網頁應用程式進入三個功能模組；共用 44 筆 C11 題庫、設定與本機資料服務。</p>
      <div class="cards-grid">
        <div class="card clickable" data-go="task1">
          <h2>任務 1 · 學習與練習</h2>
          <p>離線字典、學習卡、四選一測驗、跨次錯題本與進度統計。</p>
          <span class="card-link">進入模組 →</span>
        </div>
        <div class="card clickable" data-go="task2">
          <h2>任務 2 · 個人競賽</h2>
          <p>限時、闖關、生存三模式，連對加成、歷史紀錄、趨勢圖與 9 枚成就。</p>
          <span class="card-link">進入模組 →</span>
        </div>
        <div class="card clickable" data-go="task3">
          <h2>任務 3 · 多人 PK</h2>
          <p>QR 碼建立／加入房間、即時答題、觀戰唯讀與權威排行榜。</p>
          <span class="card-link">進入模組 →</span>
        </div>
      </div>
      <div class="panel">
        <h3>共用狀態</h3>
        <p class="muted" style="margin:6px 0;">共用題庫：44 個 C11 關鍵字（與桌機版 <code>src/domain/keyword_table.c</code> 逐筆一致）</p>
        <p class="muted" style="margin:6px 0;">學習摘要：已測 ${t1.quizzes} 場 ｜ 正確率 ${acc}% ｜ 錯題 ${t1.wrongIds.length} 筆</p>
        <p class="muted" style="margin:6px 0;">競賽摘要：已完成 ${t2.totalMatches} 場競賽（儲存於瀏覽器 <code>localStorage</code>）</p>
      </div>`;
    content.querySelectorAll("[data-go]").forEach((c) => c.onclick = () => gotoPage(c.dataset.go));
  }

  function renderSettings() {
    const cfg = CKB.Store.getConfig();
    content.innerHTML = `
      <h1 class="page-title">設定</h1>
      <p class="page-sub">管理玩家預設暱稱與本機資料備份（localStorage）。</p>
      <div class="panel">
        <h3>玩家設定</h3>
        <div class="row">
          <label>預設暱稱：<input class="input" id="cfg-nick" value="${CKB.esc(cfg.nickname)}"></label>
          <button class="btn btn-primary" id="cfg-save">儲存</button>
        </div>
      </div>
      <div class="panel">
        <h3>資料管理</h3>
        <div class="row">
          <button class="btn" id="cfg-export">匯出本機紀錄（JSON）</button>
          <button class="btn btn-danger" id="cfg-reset">清除全部本機資料</button>
        </div>
      </div>`;
    content.querySelector("#cfg-save").onclick = () => {
      cfg.nickname = content.querySelector("#cfg-nick").value.trim() || "Player1";
      CKB.Store.saveConfig(cfg);
      CKB.setStatus("已儲存設定");
    };
    content.querySelector("#cfg-export").onclick = () => {
      const blob = new Blob([CKB.Store.exportAll()], { type: "application/json" });
      const a = document.createElement("a");
      a.href = URL.createObjectURL(blob);
      a.download = "ckb_backup.json";
      a.click();
      CKB.setStatus("已匯出 ckb_backup.json");
    };
    content.querySelector("#cfg-reset").onclick = () => {
      if (confirm("確定清除全部任務 1／2 紀錄與設定嗎？")) {
        CKB.Store.resetAll();
        CKB.setStatus("已清除本機資料");
        renderSettings();
      }
    };
  }

  function renderAbout() {
    content.innerHTML = `
      <h1 class="page-title">關於 / 版本</h1>
      <p class="page-sub">C Keyword Battle — Web 版（v0.3.0-Web）</p>
      <div class="panel">
        <p>本網頁版完整移植自 <strong>C Keyword Battle</strong>（ISO C11 + Win32 GUI 桌機版），保留三大功能模組與所有規則：</p>
        <ul class="muted">
          <li>零建置工具、零外部框架、純 HTML5 + CSS3 + ES6 JavaScript</li>
          <li>共用 44 筆 C11 標準關鍵字題庫</li>
          <li>支援桌面、平板與手機響應式操作</li>
          <li>內建純 JS ISO/IEC 18004 QR Code 產生器與加入連結解析</li>
        </ul>
      </div>`;
  }

  const PAGES = ["dashboard", "task1", "task2", "task3", "settings", "about"];
  const NAMES = {
    dashboard: "功能總覽 Dashboard", task1: "任務 1 · 學習與練習",
    task2: "任務 2 · 個人競賽", task3: "任務 3 · 多人 PK",
    settings: "設定", about: "關於 / 版本"
  };

  function gotoPage(page) {
    if (!PAGES.includes(page)) return;
    if (currentPage === "task1") CKB.Task1.leave();
    if (currentPage === "task2") CKB.Task2.leave();
    if (currentPage === "task3") CKB.Task3.leave();
    currentPage = page;
    document.querySelectorAll("#main-nav .nav-btn").forEach((b) =>
      b.classList.toggle("active", b.dataset.page === page)
    );
    CKB.setStatus(`已進入：${NAMES[page]}`);
    if (page === "dashboard") renderDashboard();
    else if (page === "task1") CKB.Task1.render(content);
    else if (page === "task2") CKB.Task2.render(content);
    else if (page === "task3") CKB.Task3.render(content);
    else if (page === "settings") renderSettings();
    else if (page === "about") renderAbout();
  }

  document.querySelectorAll("#main-nav .nav-btn").forEach((b) => {
    b.onclick = () => gotoPage(b.dataset.page);
  });

  window.addEventListener("keydown", (e) => {
    if (e.altKey && e.key >= "1" && e.key <= "6") {
      e.preventDefault();
      gotoPage(PAGES[Number(e.key) - 1]);
    }
  });

  // 支援掃描 QR 碼或切換網址 hash 直接透過 #join?room=... 或 #create?host=... 進入房間
  function handleLocationHash() {
    if (location.hash && location.hash.includes("join?")) {
      gotoPage("task3");
      CKB.Task3.handleHashJoin(location.hash);
      return true;
    }
    if (location.hash && location.hash.includes("create")) {
      gotoPage("task3");
      CKB.Task3.handleHashCreate(location.hash);
      return true;
    }
    return false;
  }

  window.addEventListener("hashchange", handleLocationHash);
  if (!handleLocationHash()) {
    gotoPage("dashboard");
  }
})();
