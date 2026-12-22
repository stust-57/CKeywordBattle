# CONTEXT COMPACT 交接檔（2026-12-22 14:40）

> 用途：把「M0/M1 全部已完成狀態＋技術坑＋M2 規格」壓成一頁。新上下文只讀本檔＋
> `IMPLEMENTATION_STATUS.md`（同一目錄上一層）即可接手，無需回溯對話。

## 1. 專案一句話
C Keyword Battle：單一 Windows 桌機 EXE（C11＋Win32 GUI，MSYS2 UCRT64 GCC 建置），
三模組：任務 1 學習（離線）／任務 2 個人競賽（離線）／任務 3 多人 MQTT PK。
**M0 完成、M1 完成（含 r1–r3 熱修＋題型裁減），M2 未開始。**

## 2. 已完成狀態（全部實機驗證過）
- **M1 學習模組**：字典（44 個 C11 關鍵字、前綴搜尋、詳情）、學習卡（翻卡）、
  測驗（**只有四選一**：題數 5/10/20）、錯題本、進度頁。
- **題型裁減（使用者指示「砍掉中文猜字」）**：中文猜關鍵字／綜合混合題型已移除，
  輸入列（EDIT＋送出）整列刪除。服務層 `QuizMakeGuess`/`QuizCheckGuessText`/`QT_GUESS`
  **保留**（共享核心＋單測 30 項全 PASS），GUI 不再呼叫；要復活只需加回 UI。
- **r1**：static 改實色畫刷＋`CkbShellMakeStaticML`（SS_EDITCONTROL）消除文字重影／換行。
- **r2/r3**：測驗顯隱改「群組只碰頁面級控制項」；因題型只剩一種，r2/r3 的遮擋問題結構性消失。
- 建置：0 警告 0 錯誤；EXE ≈202 KB；資料 `%LOCALAPPDATA%\CKeywordBattle`。

## 3. M2 規格（任務 2 個人競賽，摘自需求規格 v2）
- 模式：**限時挑戰、闖關、生存**（規則要固定且可測試→服務層寫單測）。
- 賽前：難度／題數／時間設定＋確認；競賽中：倒數計時、暫停／繼續、結束確認、逾時判定。
- 計分：**連續答對加成**、錯誤規則（須固定可測試）。
- 結算：個人最佳紀錄、歷史場次、趨勢圖表、成就／徽章、本機個人排行榜。
- 必要 GUI：競賽首頁、模式／難度選擇、賽前設定、競賽畫面、暫停畫面、結算畫面、
  歷史紀錄、統計圖表、成就頁。
- 資料：本地持久化（沿用 M1 的 progress 檔案或升級為 SQLite；schema version＋升級備份）。
- 架構約定：`task2`（Game Session 用例）＋`ui_task2`（GUI 頁）兩層；WndProc 不寫遊戲規則；
  共用 domain／services，不另建題庫。

## 4. 工作區與工具鏈
- 專案：`C:\Users\User\CKeywordBattle\`（src/app、src/ui、src/task1、src/services、
  src/domain、tests、build、docs、docs/handover）。
- 建置：`build\build.bat`（两步：EXE＋單測）；先 kill 舊 `CKeywordBattle` 再重建（EXE 會被鎖）。
- 單測：`build\tests\quiz_service_test.exe`（目前 30 項全 PASS）。
- GUI 自動化驗證（不用人點）：PowerShell `Add-Type` P/Invoke（`EnumChildWindows`、
  `SendMessage`、`PrintWindow` 截圖→vision 判讀）。腳本範例在 scratch 目錄
  （`no_guess_test.ps1`、`r3_test.ps1` 可抄）。
- **Win32 消息常數（已對 win32metadata 核對，勿憑記憶）**：
  `LB_ADDSTRING=0x0180 LB_RESETCONTENT=0x0184 LB_SETCURSEL=0x0186 LB_GETCURSEL=0x0188 LB_GETCOUNT=0x018B`；
  `CB_ADDSTRING=0x040C CB_GETCURSEL=0x0147 CB_SETCURSEL=0x014E`；
  `WM_COMMAND=0x111 WM_SETTEXT=0x000D`。
- PowerShell 注意：`.ps1` 純 ASCII 內容＋`-ExecutionPolicy Bypass`；
  截圖用 `System.Drawing`（需 `Add-Type -AssemblyName System.Windows.Forms`）；
  `WM_CTLCOLORSTATIC` 回 NULL_BRUSH 會造成重影（已修，勿回退）。

## 5. 未辦／開放
- M2、M3 全未開始。M3 需 MQTT（使用者端 GUI 只顯示，權威驗證在服务端）。
- 正式發行（單一 `CKeywordBattle_Setup.exe`、安裝包、解除安裝）未做（M4 前的事）。
- 趨勢圖表、成就徽章：M2 內，圖表可先用最簡靜態文字/自繪條塊，不必引第三方圖控。

## 6. M2 建議起點（新上下文第一步）
1. 開 `src/task2/`：`contest_service.{h,c}`（模式/計時/連對加成/逾時/生命規則，純 C＋單測），
   仿 `quiz_service` 的寫法（定式 Rng、GUI 無關、可被 console 單測呼叫）。
2. 單測先寫（RED）：每模式計分、連對加成、逾時判定、闖關升級、生存生命扣減。
3. 再開 `src/ui/page_task2.c` 掛進 app shell（仿 `page_task1` 的子頁結構），
   依 §3 的 9 個 GUI 頁；持久化沿用 `%LOCALAPPDATA%\CKeywordBattle`（新增 contest 檔或 SQLite）。
4. 驗收走 §4 的 PrintWindow＋vision 流程，不需人工點按鈕。
