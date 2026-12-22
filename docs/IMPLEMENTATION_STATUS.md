# IMPLEMENTATION_STATUS（C Keyword Battle）

- 更新：2026-12-22（M1 交付）→ 同日 M1 hotfix r1/r2/r3 → 題型裁減（僅留四選一）→ M2 個人競賽 → **M3 多人 MQTT PK（MQTT 3.1.1 封包＋ckb/v1 協定＋權威遊戲核心＋Winsock2 背景 worker thread＋5 子頁 GUI）**｜由接手 AI 依交接指令維護
- 狀態定義：未開始／進行中／已實作未驗證／已測試／已驗收（見交接包模板）

## 一、baseline 盤點（交接包內既有程式碼）

| 物件 | 位置 | 盤點結果 |
|---|---|---|
| `c_keyword_game_gui.c`（91 行） | `baseline/` | 早期 Win32 GUI 原型（`CKeywordArena`）：44 個 C11 關鍵字字典、四選一測驗、中文猜關鍵字/綜合測驗入口（共用同一套 10 題流程）、本次執行期間錯題、最高分存 `c_keyword_progress.dat`（執行目錄）。**無**：文字輸入、跨次錯題、任務 2/3、App Shell/Dashboard、AppData 資料路徑。 |
| `c_keyword_game_gui.c`（112 行） | `baseline/Windows_Installer_工程草稿/` | 上述原型＋分數檔改存 LocalAppData 的草稿版。 |
| `CKeywordBattle.iss`、`建置_開發者使用.ps1`、`編譯與執行_GUI.bat` | installer 草稿 | Inno Setup 工程草稿；**未產出、未驗證過任何 Setup.exe**。自述「不是已完成簽章、通過 Windows 10/11 實機測試的正式安裝程式」。 |

baseline 原型的 44 筆關鍵字資料已遷移至新架構 `src/domain/keyword_table.c`（M0 共用題庫資源）。
baseline 原始檔保留於交接包，未被覆蓋。

## 二、里程碑狀態（M0 + M1 完成）

| 範圍 | 狀態 | 證據/測試 | 備註 |
|---|---|---|---|
| 單一 App Shell（`src/app/app_main.c`，唯一 WinMain） | 已測試 | 2026-12-22 於 Windows 11（build 26200）實際建置、啟動；主視窗標題「C Keyword Battle - C 語言關鍵字學習與競賽」正常出現，訊息迴圈 5 秒不凍結，正常關閉 | 不產生 task1/2/3.exe |
| Dashboard（`src/ui/page_dashboard.c`） | 已實作未驗證 | 三張模組卡片（owner-draw）導向三模組；共用狀態區塊顯示題庫 44 筆、AppData 資料目錄、離線/連線狀態 | 卡片點擊導航未在自動化中逐項點測（人工可驗） |
| 共用導覽（側邊 6 項：Dashboard/任務1/2/3/設定/關於） | 已實作未驗證 | `goto_page` 切換同主視窗內頁面；owner-draw 高亮；Alt+1..6 鍵盤切換 | 切換不啟動第二個 EXE（架構上不可能：全部為子視窗） |
| 任務 1 入口 | 已替換為完整 M1 模組（下） | | |
| 任務 2 入口（`src/task2/page_task2.c`） | 已替換為完整 M2 模組（下） | 競賽功能完成 | |
| 任務 3 入口（`src/task3/page_task3.c`） | 已替換為 M3 模組（下） | 含 5 子頁 GUI＋MQTT worker＋本機示範模式 | 遠端 TLS Broker 實連尚未驗證 |
| 設定頁（`src/ui/page_settings.c`） | 已實作未驗證 | 顯示資料目錄、可開啟資料夾；schema_version=1 標示 | 主題/音效等設定項 M1+ |
| 關於頁（`src/ui/page_about.c`） | 已實作未驗證 | 版本 0.1.0-M1、里程碑說明 | |
| 共用題庫 domain（`src/domain/`，44 筆） | 已測試 | 自 baseline 逐筆遷移（44/44 行比對）；編譯通過；`CkbKeywordToAscii` 供答案比對 | 測試：全部 44 筆轉 ASCII 非空 + 越界拒絕 |
| 路徑服務（`src/services/path_service.c`） | 已測試 | 啟動後 `%LOCALAPPDATA%\CKeywordBattle` 實際建立成功 | 不寫入 Program Files |
| 單一 Windows 安裝程式 | 未開始（草稿未驗證） | 僅沿用交接包 Inno Setup 草稿 | 屬 M4；需乾淨 VM 驗證 |
| Windows 10 x64 / Windows 11 x64（無開發工具） | Windows 11 已實測；Windows 10 未驗證 | 本機為 Win11 build 26200；EXE 僅依賴系統 DLL（GDI32/USER32/SHELL32/KERNEL32/api-ms-win-crt-*，無 MinGW/MSYS2 DLL） | 乾淨 Win10 VM 測試屬 M4 |

### M1 任務 1：學習與練習（`src/task1/page_task1.c` + 兩 service）

| 項目 | 狀態 | 證據/測試 | 備註 |
|---|---|---|---|
| 題目/答案驗證/計分服務（`src/services/quiz_service.{h,c}`） | 已測試 | `tests/quiz_service_test.c` 30 項全過（2026-12-22 實際執行）：RNG 決定性、四選一 200 次隨機 trial 正確位元不變式 + 44 個 target 全掃、答案大小寫/空白修剪判定、計分 0..300 夾取 | 純 C11，無 GUI 依賴，可複用 |
| 進度與錯題服務（`src/services/progress_store.{h,c}`） | 已測試 | 同測試檔：累加、最佳分取 max、錯題集去重保序、`task1_progress.dat`（schema `ckb1`）存檔/讀檔 round-trip（暫存目錄）、缺目錄回 FALSE | 錯題**跨次**保存（M1 需求） |
| 字典（分類/搜尋/詳情） | 已實作未驗證 | 搜尋（中文含義/分類/關鍵字大小寫不敏感）+ 44 筆清單 + 詳情面板；PrintWindow 截圖已目視測驗設定頁 | 搜尋逐字元未自動化 |
| 學習卡（翻開/下一張） | 已實作未驗證 | 隨機卡序 + 答案翻開 | 未自動化 |
| 四選一 / 中文猜關鍵字 / 綜合測驗 | 已實作未驗證 | 設定頁（題數 5/10/20、三题型）→ 答題頁（四選項或文字輸入）→ 回饋與下一題 → 結果（得分、正誤、回設定）；PrintWindow 截圖顯示測驗設定頁正常渲染（2026-12-22） | 完整作答→計分→存檔路徑已於服務層單測覆蓋；GUI 逐題點測未自動化 |
| 錯題本（跨次） | 已實作未驗證 | 錯題清單 + 詳情 + 從錯題本重測 + 清除；資料經 `ProgressAddWrong` 跨次保存 | 同上 |
| 進度檢視（統計、最佳紀錄、重置） | 已實作未驗證 | 統計文字重建 + 重置確認 | 同上 |

M1 未變項：單一 EXE、全部 GUI（無 CLI/設定檔操作）、資料在 `%LOCALAPPDATA%\CKeywordBattle`。
「已實作未驗證」的 GUI 逐項點測與 Win10 乾淨機測試，列入 M4 驗收清單（§四 未驗證事項）。

### M1 hotfix r1（使用者回饋「字典/學習卡重影」後修正，2026-12-22）

| 項目 | 修正內容 | 驗證 |
|---|---|---|
| 動態文字重影（字典詳情、學習卡、首頁/錯題/進度文字區塊） | 根因：static 控制項的 `WM_CTLCOLORSTATIC` 回傳 `NULL_BRUSH`（透明背景）→ 重繪時不擦除舊像素，舊文字殘留。改回傳實色頁面背景畫刷（`ui_shell.c` `CkbShellThemeColor`） | PrintWindow 截圖＋目視：字典選 `default`→`const`、學習卡連按「下一張」後詳情/卡片區無殘留文字（2026-12-22 實機執行驗證） |
| 多行文字不換行（詳情面板 `\n` 被 SS_LEFT 靜態控制項忽略/疊行） | 7 個動態文字區塊改用 `SS_EDITCONTROL`（換行＋自動折行）：`CkbShellMakeStaticML` 新 helper（`ui_shell.{h,c}`）；套用於字典詳情、學習卡答案、測驗題幹/結果、首頁/錯題/進度文字 | 同上截圖：各欄位獨立成行、完整顯示、無裁切 |
| 字典搜尋 `kw_match` 關鍵字比對 | 由「整字比對」（須輸入完整關鍵字）改為「大小寫不敏感的開頭比對」（搜 "def" 即找到 default）；空搜尋顯示全部、中文含義/分類子串比對維持不變（`page_task1.c`） | `LB_GETCOUNT`=44（空搜尋全量）實測；屬 UX 改善，未加單測（static 函式） |

r1 後重建：`build\CKeywordBattle.exe`（202,663 B，0 警告 0 錯誤）＋ `quiz_service_test.exe` 30 項全 PASS；`objdump -p` 依賴不變（僅系統 DLL）。

### M1 hotfix r2（使用者回饋「測驗選項被遮擋」後修正，2026-12-22）

| 項目 | 修正內容 | 驗證 |
|---|---|---|
| 測驗頁「猜關鍵字」輸入列蓋住四選一選項按鈕 | `quiz_show_groups()` 在答案頁（phase 1）把 `q_input`/`q_submit` 隨群組 `SW_SHOW`，覆蓋了 `quiz_show_question()` 依題型設定的隱藏狀態。改為：輸入列兩件不進群組顯示，答案頁由 `quiz_show_question` 單獨管理；設定/結果頁（phase 0/2）仍隨群組隱藏（`page_task1.c`） | 截圖實測：四選一題（第 1、2 題）四選項完整、無輸入列；綜合型別第 2 題（猜關鍵字）顯示輸入列＋送出、無選項按鈕殘留 |
| 不透明 static 暴露舊座標重疊（`q_feedback` 文字塊 y=262 蓋住下排選項 y=240–282、右側 8px 裁切） | 上修 r1 把 static 改不透明後，原本被透明背景隱藏的座標重疊顯形。下移 `q_feedback`（262→286）與 `q_next`（306→320），避開選項兩排（y=190–232、240–282） | 同上截圖：下排選項完整可見、無裁切 |

r2 後重建：`build\CKeywordBattle.exe`（202,663 B，0 警告 0 錯誤，12:51）＋ 單測 30 項全 PASS；測試腳本：`tests/` 不變，GUI 驗證走 PrintWindow＋SendMessage 自動化（LB_*/CB_* 常數已對 win32metadata 核對：`LB_SETCURSEL=0x0186`、`CB_SETCURSEL=0x014E`、`CB_GETCURSEL=0x0147`）。

### M1 hotfix r3（使用者 14:21 回饋「猜關鍵字題出現 void/break 灰色舊按鈕」後修正，2026-12-22）

| 項目 | 修正內容 | 驗證 |
|---|---|---|
| 猜關鍵字題顯示上一題四選一的舊選項按鈕（灰、disabled、殘留文字） | r2 的 `quiz_show_groups()` phase 1 仍把 `q_opt[0..3]` 隨群組 `SW_SHOW`，蓋過 `quiz_show_question()` 對猜題型的隱藏。改為：所有「依題型顯隱」控制項（`q_opt`、`q_input`、`q_submit`）一律由 `quiz_show_question` 管理，群組只管頁面級控制項（`q_prompt`/`q_feedback`/`q_next`）；非答題頁時整體隱藏（`page_task1.c`） | 綜合型別連跑 3 題截圖：Q1 四選一（4 選項）→ Q2 猜關鍵字（無舊選項殘留、輸入列正常）→ Q3 四選一（選項恢復、無輸入列） |
| 「題型：」小標籤在答題頁殘留 | 該 static 未存句柄、未入任何顯隱群組。存為 `s.q_type_label` 並加入 setup 群組（phase 0 顯示、1/2 隱藏） | 同上截圖：Q1/Q2 畫面上均無「題型：」標籤 |

r3 後重建：`build\CKeywordBattle.exe`（202,663 B，0 警告 0 錯誤，14:27）＋ 單測 30 項全 PASS。

### M1 題型裁減：砍除「中文猜關鍵字／綜合混合」（使用者指示，2026-12-22）

| 項目 | 變更 | 說明 |
|---|---|---|
| 測驗題型 | 僅保留「四選一」；移除「中文猜關鍵字」與「綜合混合」 | 使用者指示「砍掉中文猜字」；綜合混合以猜題交替，隨之一併移除 |
| `page_task1.c` | 刪除題型 combo＋「題型：」標籤、輸入列（`q_input`/`q_submit` EDIT/送出鍵）、`quiz_answer_guess()`、`WideToAsciiBuf()`、ID 常數（ID_Q_TYPE/ID_Q_INPUT/ID_Q_SUBMIT）；`quiz_show_question()` 固定 `QuizMakeChoice`；`quiz_show_groups()` 回歸純頁面級群組（題型單一後不再需要依題型切換顯隱，r2/r3 的遮擋問題一併消除）；設定頁「開始測驗」左移 x=160 | 答題頁固定：題幹＋四選項＋回饋＋下一題 |
| `page_dashboard.c` | 任務 1 卡片描述改「四選一測驗」 | — |
| 服務層保留 | `QuizMakeGuess`/`QuizCheckGuessText`/`QT_GUESS` 與單位測試保留（共享核心、任務 2/3 可再啟用） | 目前 GUI 無呼叫；`CkbKeywordToAscii` 保留 |

重建：`build\CKeywordBattle.exe`（0 警告 0 錯誤）＋ 單測 30 項全 PASS；GUI 截圖驗證：設定頁（僅題數 combo＋開始測驗）、Q1/Q2 四選一（無輸入列、無殘留）。

### M2 任務 2：個人競賽（`src/task2/contest_service.{h,c}` + `src/services/contest_store.{h,c}` + 9 頁 GUI，2026-12-22）

| 項目 | 狀態 | 證據/測試 | 備註 |
|---|---|---|---|
| 競賽規則核心（`src/task2/contest_service.{h,c}`） | 已測試 | `tests/contest_service_test.c` 94 項全 PASS：三模式（限時 1..50 題／闖關 3 關 5/8/10 題 60% 過關＋100/200/300 過關加分／生存 3 命）、計分 100＋連對加成 min(10×streak,50)、三難度×模式固定限時表、逾時記錯並自動換題、暫停/繼續/主動結束、`CtmQuestionTimeMs` 查詢 | 純 C、時間注入（GUI 定時器傳 dt_ms），無 GetTickCount/sleep，可 console 單測；題目共用 `quiz_service`（不另建題庫） |
| 紀錄持久化與成就（`src/services/contest_store.{h,c}`） | 已測試 | `tests/contest_store_test.c` 37 項全 PASS：`contest_records.dat`（schema `ckb2`）存檔/讀檔 round-trip、100 場上限環狀覆蓋、`ContestBestScore`、9 枚成就徽章判定、缺目錄零初始化 | 資料在 `%LOCALAPPDATA%\CKeywordBattle`，未引入 SQLite（M2 規格允許純文字檔；升級屬後繼里程碑） |
| 競賽 GUI 9 子頁（`src/task2/page_task2.c`，仿 task1 子頁結構） | 已測試 | PrintWindow＋SendMessage 自動化全流跑通（2026-12-22）：首頁→模式（選限時）→賽前（難度/題數 combo，預設普通/10 題）→開始→第 1 題（剩餘 15.0 秒、四選項、暫停/結束）→暫停頁→繼續→答完 10 題→結算（題數答完、得分 200「新模式最佳」、3 按鈕）→歷史（TOP 10＋最近 10 場）→統計（條塊趨勢圖正常渲染）→成就（2/9）→第二場闖關主動結束（0 分）→回首頁（總場次 2、各模式最佳分、2/9 成就）；全程無重影/殘留/裁切（vision 逐頁判讀） | 計時用 `WM_TIMER`（100ms tick）驅動 `CtmTick`；WndProc 不寫遊戲規則（全走 contest_service）；`WM_CTLCOLORSTATIC` 回實色畫刷（沿用 r1 修法）；結算後狀態列顯示「比賽結束，已結算並存檔」 |
| 建置整合（`build\build.bat`） | 已測試 | 四步：GUI EXE（新增 contest_service.c＋contest_store.c）＋ quiz/contest_service/contest_store 三套單測；0 警告 0 錯誤；EXE ≈207 KB | 三套測試全 PASS（32＋94＋37 項） |

M2 未變項：單一 EXE、全 GUI、資料在 `%LOCALAPPDATA%\CKeywordBattle`、題目共用 44 筆 C11 關鍵字題庫。

### M3 任務 3：多人 MQTT PK（2026-12-22）

| 項目 | 狀態 | 證據/測試 | 備註 |
|---|---|---|---|
| MQTT 3.1.1 封包編解碼（`src/network/mqtt_packet.{h,c}`） | 已測試 | `tests/mqtt_proto_test.c`（與 ckb_proto 合測 **54 ok, 0 failed**）：remaining length 編解碼與異常長度拒絕、CONNECT/CONNACK/SUBSCRIBE/SUBACK/PUBLISH(QoS 0/1)/PUBACK/PINGREQ/DISCONNECT、TCP 串流分幀 | 純 ISO C11，無 OS/socket 依賴 |
| `ckb/v1` JSON 與 Topic 協定（`src/network/ckb_proto.{h,c}`） | 已測試 | 同上：Topic 產生、RoomId/PlayerId/Nickname/AnswerId 驗證（拒小寫、控制字元、引號）、未知 `protocol_version` 拒絕、5 種訊息 round-trip | 對應 `資料模型與MQTT協定.md` |
| 權威遊戲服務核心（`src/task3/game_server_core.{h,c}`） | 已測試 | `tests/game_server_test.c`（**29 ok, 0 failed**）：建房/加入/離開/房主開局、倒數→回合→結算→回大廳、觀戰者唯讀拒絕、錯房/錯回合/錯誤版本拒絕、重複 `answer_id` 去重、逾時清連對、分數 100+min(10×streak,50)、排行榜排序 | 時間由呼叫端注入（不信 client timestamp）；題目共用 44 筆 C11 題庫 |
| 背景網路 Worker（`src/network/mqtt_worker.{h,c}`） | 已實作未驗證 | 編譯通過（0 警告 0 錯誤），Winsock2 非阻塞連線＋`PINGREQ` keepalive＋指數退避重連（1s→10s）＋`CRITICAL_SECTION` 事件佇列＋`PostMessageW` 通知 UI thread | Worker 絕不直接操作 HWND；尚待真實遠端 Broker 實測（目前為 TCP 1883，正式公開部署仍須接上 TLS/OpenSSL 與 ACL） |
| 任務 3 玩家端 GUI 5 子頁（`src/task3/page_task3.c`） | 已實作未驗證 | 編譯通過（0 警告 0 錯誤）＋ EXE 啟動冒煙通過（`ALIVE=True`）；含首頁（連線/房間/角色/QR加入/本機示範）、大廳（含顯示房間 QR 碼視窗）、比賽／觀戰（觀戰唯讀停用答案）、排行榜、結算 | 沿用 M1 r1 實色畫刷修法；尚未做 Task 3 逐頁截圖自動化驗收 |
| 房間 QR 碼產生與連結加入（`src/network/ckb_qr.{h,c}`） | 已測試 | `tests/qr_test.c`（**22 ok, 0 failed**）：`ckb://join?host=&port=&room=&role=` 編解碼、純房間碼簡寫、非法輸入拒絕、純 C11 ISO/IEC 18004 QR 碼（ECC-L v1..v6，含 finder/dark module） | 零外部 DLL；Win32 GDI 繪製（含 4-module quiet zone）；目前支援複製／貼上／USB 掃碼槍輸入，尚未內建筆電攝影機即時掃描 |
| 建置整合（`build\build.bat`） | 已測試 | 七步建置（GUI EXE＋6 套單測），新增 `-lws2_32`；**0 警告 0 錯誤**；EXE ~285 KB | 全數 6 套單元測試合計 **268 ok, 0 failed** |

M3 未變項：單一 EXE、全部 GUI、零第三方 DLL、無內嵌任何密碼／token／私鑰。

## 三、建置

- 環境：MSYS2 UCRT64 GCC 16.1.0（Rev5），Windows 11 x64
- 命令：`build\build.bat`（M3 起為六步：GUI EXE＋五套單測）：`-std=c11 -Wall -Wextra -Wpedantic -O2 -municode -static-libgcc -mwindows`（連結 `-lgdi32 -luser32 -lshell32 -lws2_32`）
- 結果（M3）：**0 警告 0 錯誤**，產出 `build\CKeywordBattle.exe`（279,488 B，含任務 1＋任務 2＋任務 3 GUI）＋ 五套 console 測試
- 測試：`quiz_service_test.exe` 32 項、`contest_service_test.exe` 94 項、`contest_store_test.exe` 37 項、`mqtt_proto_test.exe` 54 項、`game_server_test.exe` 29 項，全 PASS（合計 246 ok, 0 failed，2026-12-22 實際執行）
- 依賴檢查：`objdump -p` 僅系統 DLL（`GDI32`、`USER32`、`SHELL32`、`KERNEL32`、`WS2_32` + `api-ms-win-crt-*`）；無 MinGW/MSYS2/第三方 DLL

### 未驗證事項（誠實標示）
- M3 真實遠端 MQTT Broker（含 TLS、ACL、帳號認證、跨機多人與斷線重連）尚未部署與實測
- M3 任務 3 GUI 逐頁截圖自動化驗收（首頁→本機示範大廳→比賽→觀戰唯讀→排行榜→結算）尚未執行
- M1 任務 1 GUI 逐項點測未自動化
- 高 DPI、鍵盤焦點全流、長字串截斷行為未測
- Dashboard 卡片點擊導航未自動化點測
- `build\baseline_root.exe`（168 KB）：**已依使用者指示刪除**（2026-12-22）
- 開發重心已轉向網頁版（`web/`）；桌機版暫停擴充與 M4 打包

## 四、下一步（依交接指令）

1. ~~M1 任務 1~~ **已完成**。
2. ~~M2 任務 2~~ **已完成**。
3. ~~M3 任務 3（核心／協定／Worker／GUI／QR 碼）~~ **桌機版已完成編譯與 268 項單元測試**；依 2026-12-22 決策暫停桌機版擴充與 M4 打包。
4. **目前重心：網頁版（`web/`）** — 準備部署至公開靜態網站（GitHub Pages / Cloudflare Pages），並規劃 Mosquitto MQTT Broker（WebSocket + TLS/ACL）供跨裝置即時對戰。
