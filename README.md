# C Keyword Battle

單一 Windows 桌面應用程式：以 C 語言關鍵字為核心的學習與競賽系統。
**一個 `CKeywordBattle.exe`、三個功能模組、全部 GUI、一個安裝程式**（M4 前為開發建置）。

## 模組

| 模組 | 內容 | 里程碑 |
|---|---|---|
| 任務 1 學習與練習 | 字典、學習卡、四選一、中文猜關鍵字、錯題、進度（離線） | M1（stub 已掛接） |
| 任務 2 個人競賽 | 限時／闖關／生存、紀錄、統計、成就（離線） | M2（stub 已掛接） |
| 任務 3 多人 PK | MQTT 房間、即時答題、觀戰、排行榜、斷線重連 | M3（stub 已掛接） |

三模組掛接於同一主視窗的共用 Dashboard 與側邊導覽；不產生 `taskN.exe`。

## 目錄

```
src/app/       唯一 WinMain、主視窗、頁面路由
src/ui/        共用 GUI Shell（主題、導覽、stub 頁、設定/關於頁、Dashboard）
src/task1..3/  各任務模組頁面（M0：入口 stub）
src/domain/    共用領域模型：44 個 C11 關鍵字題庫
src/services/  本機資料路徑服務（%LOCALAPPDATA%\CKeywordBattle）
build/         開發者建置腳本 build.bat 與產出 EXE
docs/          交接文件、IMPLEMENTATION_STATUS.md
```

## 建置（開發者）

需 MinGW-w64 GCC（MSYS2）：

```
build\build.bat
```

產出 `build\CKeywordBattle.exe`。最終使用者不需任何開發工具（M4 以
`CKeywordBattle_Setup.exe` 發行）。

## 現況

M0、M1 完成：App Shell + Dashboard + 任務 1（學習與練習）完整 GUI；任務 2/3 入口已掛接（M2/M3）。
詳細狀態見 `docs/IMPLEMENTATION_STATUS.md`（含未驗證事項誠實標示）。
