#ifndef CKB_CONTEST_STORE_H
#define CKB_CONTEST_STORE_H

#include <windows.h>

/*
 * C Keyword Battle - 任務 2 競賽紀錄持久化＋成就（M2）。
 * 版本化純文字檔（沿用任務 1 技術基線；不引 SQLite：最終 EXE 僅得依賴系統 DLL，
 * 場次量級小，版本化文字檔足夠，符合交接文件「沿用 M1 progress 檔案格式」選項）。
 * 存放於 %LOCALAPPDATA%\CKeywordBattle\contest_records.dat。
 *
 * 檔案格式（schema ckb2，純 ASCII）：
 *   ckb2
 *   <total_matches>
 *   <seq> <mode> <diff> <score> <correct> <wrong> <timeouts> <max_streak> <stage> <reason>
 *   ...（每行一場，只保留最近 100 場；total_matches 為歷場累計）
 */

#define CONTEST_RECORD_CAP 100

/* 一場競賽的快照（由呼叫端自 CtmSession 填寫，mode/diff/reason 為列舉整數值） */
typedef struct {
    int mode;            /* CtmMode：0 限時、1 闖關、2 生存 */
    int diff;           /* CtmDifficulty：0/1/2 */
    int score;
    unsigned int correct;
    unsigned int wrong;
    unsigned int timeouts;
    unsigned int max_streak;
    unsigned int stage_reached;
    int end_reason;     /* CtmEndReason */
} CkbContestResult;

typedef struct {
    unsigned int seq;
    int mode, diff;
    int score;
    unsigned int correct, wrong, timeouts, max_streak;
    unsigned int stage_reached;
    int end_reason;
} CkbContestRecord;

typedef struct {
    unsigned int total_matches;
    CkbContestRecord recs[CONTEST_RECORD_CAP]; /* 由舊到新 */
    int rec_count;
} CkbContestStore;

void ContestStoreReset(CkbContestStore *st);

/* 從資料目錄載入；檔案不存在／頭不符（非 ckb2）時零初始化並回 FALSE（非錯誤）。 */
BOOL ContestStoreLoad(CkbContestStore *st, const wchar_t *data_dir);

/* 寫入資料目錄；成功回 TRUE。 */
BOOL ContestStoreSave(const CkbContestStore *st, const wchar_t *data_dir);

/* 追加一場：total_matches+1，seq＝新累計值；recs 滿 100 時丟最舊。 */
void ContestStoreAdd(CkbContestStore *st, const CkbContestResult *r);

/* 某模式最佳分；該模式無場次回 -1。 */
int ContestBestScore(const CkbContestStore *st, int mode);

/* ---- 成就（純函式，由 store 現算；數值固定可單測） ----
 * 0 初臨門      完成第 1 場                       detail＝總場次
 * 1 百點俱樂部  單場最高分 ≥ 100                   detail＝最高分
 * 2 五百點俱樂部 單場最高分 ≥ 500                   detail＝最高分
 * 3 千點俱樂部  單場最高分 ≥ 1000                   detail＝最高分
 * 4 連對高手    單場最高連對 ≥ 10                   detail＝最高連對
 * 5 全對大師    一場 0 錯 0 逾時且答對 ≥ 5          detail＝全對最長答對數
 * 6 闖關王者    完成過三關全清（LEVELS_DONE）       detail＝達成場數
 * 7 三模式通關  三種模式各至少 1 場                 detail＝已玩模式數 0..3
 * 8 生存者      生存模式單場答對 ≥ 10               detail＝生存最高答對
 */
#define CKB_BADGE_COUNT 9
typedef struct {
    const wchar_t *name;
    const wchar_t *desc;
} CkbBadgeDef;
extern const CkbBadgeDef g_ckb_badges[CKB_BADGE_COUNT];

/* i 在 0..CKB_BADGE_COUNT-1 時回該徽章達成狀態，detail 輸出進度數；i 越界回 FALSE。 */
BOOL ContestBadgeDone(const CkbContestStore *st, int i, int *detail);

#endif /* CKB_CONTEST_STORE_H */
