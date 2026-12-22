#ifndef CKB_CONTEST_SERVICE_H
#define CKB_CONTEST_SERVICE_H

#include <stdbool.h>
#include "../services/quiz_service.h" /* QuizQ, RngState */

/*
 * C Keyword Battle - 任務 2 個人競賽規則核心（M2）。
 * GUI 無關、純 C：時間一律由呼叫端注入（ms），內部不呼叫 GetTickCount/sleep，
 * 可被 console 單元測試直接驅動；題目產生共用 quiz_service（不另建題庫）。
 *
 * 固定規則（以下數值即規格，單測逐條對照）：
 *
 *  三種模式：
 *   CTM_TIMED    限時挑戰：cfg->question_count 題（1..50），每題限時＝難度表。
 *   CTM_STAGES   闖關：3 關，每關題數 5/8/10；限時＝難度×關表；
 *                過關條件：本關答對率 ≥ 60%（stage_correct*5 >= total*3）；
 *                過關加分 100×關序（+100/+200/+300），連對數跨關不清零。
 *   CTM_SURVIVAL 生存：無窮題目，生命 3，每錯（含逾時）-1，歸零即結束。
 *
 *  計分（每題）：
 *   答對：100 + 連對加成 min(10×(本題前的連對數), 50)
 *   答錯／逾時：0 分，連對歸零
 *  逾時：當題 time_left_ms 走到 0 → 記一答錯（timeout_count++）並自動換下一題；
 *        若因此觸發模式結束條件（題數完成／生命歸零）則結束全場。
 *
 *  難度限時（ms）：
 *   限時：easy 30000 / normal 15000 / hard 8000
 *   闖關：easy   [20000, 15000, 10000]
 *          normal [15000, 12000, 8000]
 *          hard   [10000, 8000, 5000]
 *   生存：easy 15000 / normal 10000 / hard 6000
 *
 *  狀態機：RUNNING →（PAUSED ↔ RUNNING）→ FINISHED（reason 五種，見下）。
 */

typedef enum { CTM_TIMED = 0, CTM_STAGES, CTM_SURVIVAL } CtmMode;
typedef enum { CTD_EASY = 0, CTD_NORMAL, CTD_HARD } CtmDifficulty;
typedef enum { CTS_RUNNING = 0, CTS_PAUSED, CTS_FINISHED } CtmStatus;

typedef enum {
    CTR_NONE = 0,       /* 尚未結束 */
    CTR_ALL_DONE,       /* 限時：題數答完 */
    CTR_LEVELS_DONE,    /* 闖關：三關全破 */
    CTR_STAGE_FAILED,   /* 闖關：關卡答對率不足 */
    CTR_OUT_OF_LIVES,   /* 生存：生命歸零 */
    CTR_VOLUNTARY       /* 使用者主動結束（結算畫面確認） */
} CtmEndReason;

#define CtmSURVIVAL_LIVES 3u
#define CtmSTAGES_TOTAL 3u
#define CtmSTAGE_QUESTIONS(n) ((n) == 1u ? 5u : (n) == 2u ? 8u : 10u)

typedef struct {
    CtmMode mode;
    CtmDifficulty diff;
    unsigned int question_count; /* 僅限時：1..50；其他模式忽略 */
} CtmConfig;

typedef struct {
    /* 狀態與設定 */
    CtmStatus status;
    CtmMode mode;
    CtmDifficulty diff;
    unsigned int question_count; /* 限時：全場題數 */
    CtmEndReason reason;         /* FINISHED 時有效 */
    /* 答題進度 */
    unsigned int question_index; /* 當關內題序（0 起）；限時/生存＝全場題序 */
    unsigned int questions_done; /* 累計已答（含逾時） */
    unsigned int correct_count;
    unsigned int wrong_count;
    unsigned int timeout_count;
    /* 計分與連對 */
    int score;
    unsigned int streak;
    unsigned int max_streak;
    /* 闖關 */
    unsigned int stage;       /* 1..3；限時/生存固定 1 */
    unsigned int stage_done;  /* 當關已答 */
    unsigned int stage_correct;
    /* 生存 */
    unsigned int lives; /* 生存初值 3，其他模式 0 */
    /* 當題計時（呼叫端注入） */
    int time_left_ms;
    int time_per_ms;
    /* 當題 */
    QuizQ q;
    /* 內部（勿由 GUI 直接改動） */
    RngState rng;
    unsigned int kw_count;
} CtmSession;

/* 開新場：產生第一題並設當題限時。kw_count＝題庫關鍵字數（須 ≥ 4）。
 * 限時模式 question_count 不在 1..50 → 回 false 且會話零初始化。 */
bool CtmNew(CtmSession *s, const CtmConfig *cfg, RngState *rng, unsigned int kw_count);

/* 作答當題。僅 RUNNING 且 choice 0..3 有效；其他一律回 false 且狀態不變。 */
bool CtmAnswer(CtmSession *s, unsigned int choice);

/* 計時推進（GUI 定時器回調）。PAUSED/FINISHED 或 dt≤0 時無效果。
 * 時間走完＝一答錯（逾時）自動換題；可能因此結束全場。 */
void CtmTick(CtmSession *s, int dt_ms);

/* 暫停／繼續。FINISHED 時回 false。 */
bool CtmPause(CtmSession *s);
bool CtmResume(CtmSession *s);

/* 主動結束（結算確認）：RUNNING/PAUSED 可用；FINISHED 回 false。 */
bool CtmFinishEarly(CtmSession *s);

/* 結算 helper：答對率 0..100；無作答記 0。 */
int CtmAccuracy(const CtmSession *s);

/* 每題限時查詢（賽前設定頁顯示用）：依模式／難度／關序回 ms（固定表，見檔頭規則）。 */
int CtmQuestionTimeMs(CtmMode m, CtmDifficulty d, unsigned int stage);

#endif /* CKB_CONTEST_SERVICE_H */
