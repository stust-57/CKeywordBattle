#ifndef CKB_PROGRESS_STORE_H
#define CKB_PROGRESS_STORE_H

#include <windows.h>

/*
 * C Keyword Battle - 任務 1 進度與錯題持久化（M1）。
 * 使用版本化純文字檔（技術基線：任務 1 可採版本化資料檔），
 * 存放於 %LOCALAPPDATA%\CKeywordBattle\task1_progress.dat。
 * 任務 2 起改採 SQLite（多場次紀錄需要），此檔格式不動。
 *
 * 檔格式（schema v1）：
 *   ckb1
 *   best <int>
 *   quizzes <int>
 *   answered <int>
 *   correct <int>
 *   wrong <n> [id ...]
 */

#define PROGRESS_WRONG_CAP 44 /* 錯題集合上限＝全部關鍵字數 */

typedef struct {
    int best_score;             /* 歷最高單場得分（每題 100 分） */
    int quizzes;               /* 已完成測驗場數 */
    int answered;              /* 累計作答題數 */
    int correct;               /* 累計答對題數 */
    int wrong_ids[PROGRESS_WRONG_CAP]; /* 錯題關鍵字索引（去重） */
    int wrong_count;
} Task1Progress;

void ProgressReset(Task1Progress *p);

/* 從資料目錄載入；檔案不存在時零初始化並回 FALSE（非錯誤）。 */
BOOL ProgressLoad(Task1Progress *p, const wchar_t *data_dir);

/* 寫入資料目錄；成功回 TRUE。 */
BOOL ProgressSave(const Task1Progress *p, const wchar_t *data_dir);

/* 完成一場測驗：場數 +1、累計作答/答對、更新最佳分。 */
void ProgressOnQuizDone(Task1Progress *p, int score, int answered, int correct);

/* 加入一筆錯題關鍵字（去重、上限 44）；一題一筆，於答錯當下呼叫。 */
void ProgressAddWrong(Task1Progress *p, int wrong_id);

#endif /* CKB_PROGRESS_STORE_H */
