# C Keyword Battle — 專案交接文件

**文件版本：** 1.7
**交接日期：** 2026-12-29
**專案名稱：** C Keyword Battle
**目前階段：** Stage 6 收尾完成（含 GitHub Pages 正式前端上線），準備進入 Stage 7 跨裝置實測
**目前狀態：** 大廳改名與防重複加入已部署並經使用者於正式站點 Windows 瀏覽器實測確認通過；跨裝置（Android／iPhone）與多人同時 PK 實測尚未執行

## 相對 v1.6 的變更（v1.7）

純文件更新，無程式碼改動：

- **使用者實測確認（2026-12-29，正式站 stust-57.github.io，Windows 瀏覽器）**：
  - 大廳改名成功（改名按鈕＋即時同步）
  - 重複加入已不再發生（sessionStorage 沿用既有身分）
- Stage 7 增加驗收狀態對照表（第 8 節）；`multiplayerReady` 維持 `false`。

## 相對 v1.5 的變更（v1.6）

使用者在正式站點實測回報兩項問題，已修正並部署：

1. **大廳改名（新增功能）**：
   - 伺服器：`webSocketMessage` 新增 `rename` 訊息（`cloudflare/src/game-room.ts`）。規則：僅 `phase === LOBBY` 可改名；只能改自己（以 WS 連線的 playerId 為準）；新名稱需 1–16 字元（與建立／加入的 `validDisplayName` 相同規則）；改名後寫回 metadata 並廣播 snapshot。比賽開始後回 `RENAME_NOT_ALLOWED`。
   - 前端：`web/js/task3.js` 在遠端大廳（房主 Wayground 主控台與玩家視圖）新增「玩家名稱」輸入＋「改名」按鈕（Enter 同效）；`rename_result` 更新 `remote.myName`；同步寫回 `cfg.nickname`。觀戰者無改名輸入。
   - 測試：`cloudflare/test/health.test.ts` 新增 1 個測試（大廳改名成功＋名稱過長被拒＋開始後被拒），Vitest 12/12 PASS。
2. **同一分頁重複加入（防制）**：
   - 前端以 `sessionStorage`（key `ckb-room-cred:<apiBase>:<roomCode>`）儲存加入／建房的臨時 Token；再按「加入遠端房間」或重新整理頁面時，**沿用既有成員身分重新連線**（ws-ticket 附路），不再呼叫 join API 建立新成員；憑證失效（房間已清除）才自動退回全新加入。
   - 限制：防的是「同一分頁重複加入」；兩台裝置／兩個分頁仍是兩個獨立成員（匿名架構使然，規格允許）。既有房間內已存在的重複 entries（如 890446 的 4787×2）要等該房間清空後才會消失。

## 相對 v1.4 的變更（v1.5）

- **經使用者明確授權，`feature/cloudflare-durable-objects` 已 fast-forward 合併進 `main`**（main 現在 = `1421536`）。合併觸發 `deploy-pages.yml` 自動部署，正式站點 https://stust-57.github.io/CKeywordBattle/ 已換上新版 Cloudflare 前端（`game_ws.js`；`mqtt_ws.js` 已 404）。
- 背景：GitHub Pages production 部署綁定 default branch（main）。嘗試在 feature 分支手動 dispatch `deploy-pages.yml` 會被 GitHub 拒絕（job 0 秒失敗、無步驟），因此合併是唯一正路。
- Stage 6「GitHub Pages 與 Worker 正式環境整合」條目轉為完成（含瀏覽器端 UI 路徑）。

## 相對 v1.3 的變更

- Stage 6 部署完成：Worker `ckb-game-backend` 已上線，Durable Objects + SQLite migration v1 已生效。
- 正式 Worker URL：**`https://ckb-game-backend.4b530057.workers.dev`**
- 帳號：`4b530057@stust.edu.tw`（Account ID `7870cd70a1b432185536bceeb2e69bc8`），workers.dev 子域名 `4b530057`。
- `TOKEN_SECRET` 已設定為 64 位隨機 hex（32 bytes），存放於 Cloudflare account secrets（未寫入 Git）。
- `ALLOWED_ORIGIN` 已明確固定為 `https://stust-57.github.io`（wrangler.toml `[vars]`，commit 6eacd01）。
- 修正一個部署前安全檢查發現的漏洞：`.dev.vars` 未列進 `.gitignore`（commit 6cc45e8，連同 `cloudflare/package-lock.json` 加入版本控制）。
- 分支最新狀態：`feature/cloudflare-durable-objects` 於本文件撰寫時 HEAD = `6eacd01`（含 6cc45e8 與 6eacd01 兩個本機 commit；推送後最新 commit 為「docs: handoff doc v1.4 (Stage 6 complete)」）。

---

## 1. 專案基本資訊

| 項目 | 目前資料 |
|---|---|
| GitHub Repository | https://github.com/stust-57/CKeywordBattle |
| GitHub Pages | https://stust-57.github.io/CKeywordBattle/ |
| 前端目錄 | `web/` |
| 後端目錄 | `cloudflare/` |
| 主要分支 | `main` |
| 目前開發分支 | `feature/cloudflare-durable-objects` |
| 目前架構 | GitHub Pages + Cloudflare Workers + Durable Objects |
| 房間通訊 | Native WebSocket |
| 房間狀態儲存 | Durable Objects SQLite |
| 正式 Worker | `https://ckb-game-backend.4b530057.workers.dev`（Version `0e748bb4` 或更新） |
| 正式帳號 | `4b530057@stust.edu.tw`（Account ID `7870cd70a1b432185536bceeb2e69bc8`） |
| PR #3 | Open / Draft / 尚未合併（描述仍為已废弃的 Mosquitto-VPS 架構，維持原樣不合併） |

### 目前 Git 狀態

- `main` 現為正式 trunk（經使用者於 2026-12-29 明確授權，`feature/cloudflare-durable-objects` 已 fast-forward 合併進 `main`；含 v1.6 功能 commit `d4c6176` 與本文件 commit）
- 正式 Worker 版本：`7febea2f`（含 rename 功能）；網址 `https://ckb-game-backend.4b530057.workers.dev`
- `feature/cloudflare-durable-objects` 與 `main` 保持同步（合併後隨每次 main commit 一起 fast-forward）
- 開發規則調整：新 commit 直接落在 `main`（Pages 由 main 自動部署）；feature 分支為同步備份
- PR #3：`feature/room-code-join` → `main`，維持 Open / Draft，不得擅自合併（其 Mosquitto-VPS 架構已廢棄；`server/` 目錄內的舊 MQTT 範例檔案僅為歷史參考，非正式架構）

---

## 2. 產品功能與需求

（與 v1.3 完全相同，未變更。）

### Task 1：C 語言學習與練習
- 44 個 C11 關鍵字。關鍵字學習與練習。保留現有 GUI 及既有功能。

### Task 2：單人競賽
- 單人答題競賽。保留既有 GUI 及功能。不建立永久個人成績或雲端個人紀錄。

### Task 3：多人即時 PK
- 建立比賽房間、六位數字房號、手動輸入房號加入、QR Code 建立及快速加入、多人即時答題、即時排行榜、觀戰模式、比賽結束排行榜。

### 多人房間規則

| 項目 | 規格 |
|---|---|
| 房號 | 六位數字 |
| 房號唯一性 | 有效房間不可重複 |
| 房間人數 | 最多 8 人 |
| 房主 | 建立房間並等待玩家，不參與競賽 |
| 玩家 | 可在比賽開始前加入 |
| 觀戰者 | 唯讀，不可提交答案 |
| 比賽開始後 | 禁止新玩家加入 |
| QR Code | 保留建立及快速加入功能（QR 連結已含 `api` 參數，正式 API URL 由前端 UI 的「Credential API」欄位或 QR `api` 參數帶入） |
| 房間保留 | 比賽結束後 0 分鐘（E2E 已驗證 FINISHED 後 `/join` 回 404） |
| 最終排行榜 | 必須先廣播，再清除房間資料（E2E 已驗證 final_result 先於清除） |

### 使用者識別規則

不需要使用者註冊、Email 登入、登出、永久使用者資料、個人成績或雲端個人歷史紀錄。採用匿名／臨時玩家識別，只保存單場比賽必要資料。（未變更）

---

## 3. 正式技術架構

**GitHub Pages + Cloudflare Workers + Durable Objects + WebSocket**（未變更）

| 層級 | 技術 | 負責功能 |
|---|---|---|
| 前端 | GitHub Pages | 網頁及 GUI |
| API | Cloudflare Workers | 房間、驗證及 Ticket API |
| 房間管理 | Durable Objects | 房間狀態及連線管理 |
| 儲存 | Durable Objects SQLite | 房間必要資料 |
| 即時通訊 | Native WebSocket | 玩家及觀戰者即時同步 |
| 連線管理 | WebSocket Hibernation API | 連線生命週期管理 |

已取消的舊架構：MQTT、EMQX Cloud、自架 Mosquitto、VPS MQTT Broker、MQTT Credential API。後續不得再將 MQTT／EMQX 當成目前正式開發方向。

---

## 4. Stage 4：後端 WebSocket 實作

**狀態：完成（與 v1.3 相同，未變更。）**

主要檔案：`cloudflare/src/game-room.ts`、`cloudflare/src/index.ts`、`cloudflare/test/health.test.ts`。
已完成項目：一次性 WebSocket Ticket（30 秒、SHA-256 雜湊、單次使用、可輪替及撤銷）、Origin 驗證、Hibernation API、Snapshot 廣播、上線／離線、Ping／Pong、伺服器端答案驗證與計分、觀戰唯讀、相同 Token 重新連線、公開 Snapshot 隱藏答案、最終排行榜先廣播再清除、暫時保留 HTTP 答題橋接。

---

## 5. Stage 5：前端 MQTT → WebSocket 遷移

**狀態：完成（與 v1.3 相同，未變更。）**

最新 CI 基點為 `e3fa365`（Run #48 通過），其後 8b67eca／e3fa365 修正 host QR 攜帶 Worker API base。

---

## 6. Stage 6：Cloudflare 正式部署

**狀態：完成（API 層）。**

### 6.1 部署執行記錄（2026-12-29）

| 步驟 | 結果 |
|---|---|
| 分支基準確認 | `feature/cloudflare-durable-objects` @ `e3fa365`（交接文件 v1.3 記錄的 6204f7e 之後多了 2 個 QR API-base commit，以實際遠端為準） |
| 本地驗證 | `npm install`、`tsc --noEmit` PASS、Vitest 11/11 PASS、`web/js/*.js` node --check PASS、Task 3 smoke test PASS |
| wrangler 版本 | 4.177.0（cloudflare/ devDependencies） |
| 授權 | `npx wrangler login`（OAuth），帳號 `4b530057@stust.edu.tw` |
| workers.dev 子域名 | `4b530057`（dashboard 上完成註冊；此端點不接受 wrangler OAuth token，只能經 dashboard/API token） |
| 部署 | `npx wrangler deploy` 成功，Version `f0cd47b7`，DO migration v1 隨部署生效 |
| Secret | `TOKEN_SECRET` = 64 位隨機 hex，`wrangler secret put TOKEN_SECRET` 成功（值不在 Git，也不在本文） |
| Variable | `ALLOWED_ORIGIN = https://stust-57.github.io` 寫入 `wrangler.toml [vars]`（commit 6eacd01）並隨重新部署上線，Version `0e748bb4` |
| 健康檢查 | `GET /api/health` → `{"ok":true,"service":"ckb-game-backend","stage":"realtime-transport","roomCapacity":8,"roomCodeLength":6,"tokenTtlSeconds":900,"webSocketReady":true,"multiplayerReady":false}` |
| E2E（部署後） | 完整生命周期全數 PASS，見 6.2 |

### 6.2 E2E 驗收（對正式 Worker 實際執行，非 CI）

E2E 腳本（Node + `ws` 套件，以 `Origin: https://stust-57.github.io` 發送）依序驗證：

1. 健康檢查 ✓
2. 建立房間（六位數房號，`TOKEN_SECRET` 生效，201）✓
3. 玩家加入 ✓、觀戰者加入 ✓
4. ws-ticket 簽發（host / player）✓
5. 三路 WebSocket Upgrade ✓
6. Snapshot 隱藏 `correctAnswer`／`seenAnswers`／keyword id ✓
7. 觀戰者提交答案被拒（`READ_ONLY_OR_UNSUPPORTED`）✓
8. 已消費 ticket 不可重放 ✓
9. 斷線後以新 ticket 重連，玩家身分保留、`online` 恢復 true ✓
10. host 開賽（`COUNTDOWN`）✓；非 host 開賽被拒（403）✓
11. 無答題時以 alarm 推進 5 回合，`final_result` 先廣播（scoreboard 正確）✓
12. 比賽結束後房間清除（`/join` → 404）✓

結論訊息：
`E2E PASS: health, create, join, tickets, one-time replay, WS upgrade, snapshot hiding, spectator read-only, reconnect, host-only start, final_result broadcast, room cleanup`

### 6.3 前端正式連線方式（v1.5：已上線）

- 前端無硬編譯 API 位址：UI「Credential API（必填）」欄位（或 QR 連結 `api` 參數）填入 `https://ckb-game-backend.4b530057.workers.dev` 即完成正式連線。此為 v1.3 Step 5 的既定設計，未做程式修改。
- 正式站點已發布新版前端（deploy run #52480506003，main @ 1421536，Success）：`index.html` 載入 `game_ws.js`、`mqtt_ws.js` 已 404、`task3.js` 含「Cloudflare 即時連線設定（原生 WebSocket）」標示。
- 舊版 UI 與正式 Worker 不相容（舊版 `POST /api/rooms` 只送 `{role}`、缺 displayName，會回 400 `displayName must be 1–16 characters`）——合併上線後此問題消失。
- 瀏覽器端 WebSocket 連線與跨裝置實測屬 Stage 7（API 層 upgrade 已以正確 Origin 驗證通過）。

### 6.4 已知測試殘留（可接受）

- E2E 執行曾在正式環境留下 2 個 LOBBY 測試房間（`940199`、`001216`）未清（無 host token 無法 API 清場；各佔 1/1,000,000 房號）。其後房間 `196056`、`442518` 已於完整 E2E 中走完生命周期並自動清除。無資料洩露風險。

---

## 7. 尚未完成事項

多人 PK **仍不能宣稱正式上線**：`multiplayerReady` 維持 `false`（健康檢查已確認），跨裝置實機驗收未完成。

1. ~~Cloudflare Worker 正式部署~~（已完成）
2. ~~Durable Objects 正式環境設定及遷移~~（migration v1 已生效）
3. ~~`TOKEN_SECRET` 正式環境設定~~（已設定）
4. ~~`ALLOWED_ORIGIN` 正式環境設定~~（已固定）
5. ~~Worker API URL 設定~~（`https://ckb-game-backend.4b530057.workers.dev`）
6. ~~GitHub Pages 與 Worker 正式環境整合~~（v1.5：已合併 main 並自動部署，正式站點為新版 UI；瀏覽器端跨裝置實測屬 Stage 7）
7. Windows 電腦實機測試（未執行）
8. Android 手機實機測試（未執行）
9. iPhone 手機實機測試（未執行）
10. 多人同房間即時 PK 測試（未執行）
11. 觀戰者唯讀測試（API 層已驗，瀏覽器端未驗）
12. 比賽結束排行榜及房間清除測試（API 層已驗，瀏覽器端未驗）
13. 斷線重連測試（API 層已驗，瀏覽器端未驗）
14. 房間人數上限及重複房號測試（未執行）

### 重要限制（維持 v1.3 原樣）

- `multiplayerReady` 在完成正式部署與實機驗收前必須維持 `false`。
- 瀏覽器跨裝置實測前，不得宣稱 GitHub Pages 已具備正式可用的多人 PK 後端。
- 不得將 API 層 E2E 結果描述成跨裝置實戰驗收。

---

## 8. 下一階段：Stage 7 — 真實裝置多人 PK 驗收

### 驗收狀態對照（v1.7，2026-12-29）

| 驗收項目 | 狀態 | 證據 |
|---|---|---|
| 六位數房號建立成功 | ✅ | 正式站實測建出 890446 等房間 |
| 玩家可正常加入 | ✅ | 正式站實測（手動輸入房號加入） |
| 同一分頁重複加入防制 | ✅ | 使用者實測確認「沒重複了」（v1.6 功能） |
| 大廳改名（未準備狀態） | ✅ | 使用者實測確認「改名成功」（v1.6 功能） |
| 斷線後可以重新連線 | ✅ | 完整 E2E（ticket 重連保留身分）＋v1.6 sessionStorage 沿用 |
| 正確答案不暴露／伺服器計分 | ✅ | 完整 E2E（snapshot 隱藏、答案伺服器端驗證） |
| 最終排行榜／比賽結束後房間清除 | ✅ | 完整 E2E（final_result 先廣播後清除） |
| 房間人數上限 8 人／重複房號拒絕 | ⬜ 未實測 | 僅 CI 單測覆蓋 |
| 房主不參與答題／比賽開始後禁止新玩家加入 | ⬜ 未實測 | 部分覆蓋（host-only start） |
| QR Code 跨裝置加入（Android／iPhone） | ⬜ 未實測 | 待真機 |
| 即時題目同步／即時排行榜（真人同時答題） | ⬜ 未實測 | 待真機多人 |
| 觀戰者唯讀（真機） | ⬜ 未實測 | API 層 E2E 已覆蓋 |
| `multiplayerReady` 開啟 | ⛔ 禁止 | 維持 `false`，直到上表全 ✅ 且使用者核准 |


（與 v1.3 相同，未變更。所有裝置需在 UI「Credential API」欄位或 QR 中取得 `https://ckb-game-backend.4b530057.workers.dev`。）

| 裝置 | 測試內容 |
|---|---|
| Windows 電腦 A | 建立房間、房主等待 |
| Windows 電腦 B | 輸入六位數房號加入 |
| Android 手機 | 掃描 QR Code 加入 |
| iPhone 手機 | 掃描 QR Code 加入 |
| 其他裝置 | 觀戰 |

驗收項目（與 v1.3 相同清單）。

---

## 9. 開發操作規則

（與 v1.3 相同，未變更。1–12 條全部維持。）

補充一條由 Stage 6 實務得出：

13. Cloudflare 操作：本機憑證為 `npx wrangler login` 之 OAuth token（`C:\Users\User\AppData\Roaming\xdg.config\.wrangler\config\default.toml`）。`/workers/subdomain` API 端點不接受 OAuth（error 10405），子域名相關操作必須走 dashboard 或 API token。

---

## 10. 下一個工作指令

**正式工作：C Keyword Battle Stage 7 — Windows、Android、iPhone 跨裝置多人 PK 實測。**

- 所有裝置的前端 UI「Credential API」填入或 QR 取得：`https://ckb-game-backend.4b530057.workers.dev`。
- 依第 8 節裝置組合與驗收項目執行。
- 驗收全部通過前 `multiplayerReady` 維持 `false`；全部通過後才開啟並更新健康檢查。
- 不修改 `main`，不合併 PR #3，不重新引入 MQTT／EMQX。
- 實測通過後更新本文件至 v1.5。

**目前最重要的結論：Stage 6 正式部署與 API 層驗收完成；下一步是跨裝置瀏覽器實測，不是後端修改。**
