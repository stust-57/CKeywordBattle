#ifndef CKB_QUIZ_SERVICE_H
#define CKB_QUIZ_SERVICE_H

#include <stdbool.h>

/*
 * C Keyword Battle - 題目與計分核心（M1）。
 * GUI 無關、純 C：任務 1 與任務 2 共用，可被 console 單元測試直接呼叫。
 *
 * 設計原則：服務層只操作「關鍵字索引 + 選項索引 + 驗證規則」，
 * 不複製題庫文字（文字一律經 domain 層取用，符合 APP-06 共用題庫）。
 */

typedef enum { QT_CHOICE = 0, QT_GUESS } QuizType;

typedef struct {
    unsigned int qid;          /* 題序（本場內唯一，供錯題記錄） */
    unsigned int keyword_id;   /* 正確關鍵字索引（0..count-1） */
    QuizType type;
    /* QT_CHOICE：四個選項＝關鍵字索引（正確者位於 options[correct]） */
    unsigned int options[4];
    unsigned int correct;      /* 正確選項位置 0..3 */
} QuizQ;

/* 簡易 xorshift32 定式亂數；呼叫端控種子以重現結果。state==0 為無效（RngSeed 會修正）。 */
typedef struct { unsigned int state; } RngState;
unsigned int RngNext(RngState *s);
void RngSeed(RngState *s, unsigned int seed);

/* 產生一題「看中文選關鍵字」四選一：target + 3 個不同分心項，洗牌後存入
 * q->options，正確位置於 q->correct。kw_count 必須 >= 4。 */
bool QuizMakeChoice(QuizQ *q, unsigned int target, unsigned int kw_count, RngState *rng);

/* 產生一題「看中文猜關鍵字」：使用者須鍵入 target 的英文關鍵字。 */
bool QuizMakeGuess(QuizQ *q, unsigned int target, RngState *rng);

/* 四選一判定：chosen 為 0..3 的選項位置。 */
bool QuizCheckChoice(const QuizQ *q, unsigned int chosen);

/* 猜關鍵字判定：input 與 expected（英文關鍵字）比對，大小寫不敏感、
 * 忽略首尾空白；空字串一律不正確。
 * GUESS 題的 expected 由 GUI 經 CkbKeywordToAscii(q->keyword_id) 取得。 */
bool QuizCheckGuessText(const char *expected, const char *input);

/* 計分：每題 100 分，本場得分。 */
int QuizScore(int correct_count);

#endif /* CKB_QUIZ_SERVICE_H */
