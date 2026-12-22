#include "contest_service.h"

#include <string.h>

/*
 * C Keyword Battle - 任務 2 個人競賽規則核心（M2）。
 * 實作依 TDD：先於 tests/contest_service_test.c 寫失敗單測，再逐片填實。
 */

int CtmQuestionTimeMs(CtmMode m, CtmDifficulty d, unsigned int stage);
static void ctm_on_answer(CtmSession *s, bool good, bool was_timeout);
static void ctm_advance(CtmSession *s);

/* 難度×模式×關卡 限時表（ms）。規則固定於 contest_service.h 說明。 */
int CtmQuestionTimeMs(CtmMode m, CtmDifficulty d, unsigned int stage)
{
    int di = (int)d;
    if (m == CTM_TIMED)
        return (int[]){ 30000, 15000, 8000 }[di];
    if (m == CTM_SURVIVAL)
        return (int[]){ 15000, 10000, 6000 }[di];
    /* CTM_STAGES */
    static const int T[3][3] = {
        { 20000, 15000, 10000 }, /* easy   s1..s3 */
        { 15000, 12000, 8000 },  /* normal s1..s3 */
        { 10000, 8000, 5000 },   /* hard   s1..s3 */
    };
    unsigned int st = stage;
    if (st < 1) st = 1;
    if (st > CtmSTAGES_TOTAL) st = CtmSTAGES_TOTAL;
    return T[st - 1][di];
}

bool CtmNew(CtmSession *s, const CtmConfig *cfg, RngState *rng, unsigned int kw_count)
{
    if (s == 0 || cfg == 0 || rng == 0 || kw_count < 4)
        return false;
    memset(s, 0, sizeof *s);
    s->mode = cfg->mode;
    s->diff = cfg->diff;
    s->kw_count = kw_count;
    s->rng = *rng; /* 內部亂數流（複製呼叫端位置，後續換題自動推進） */
    s->stage = 1;
    s->reason = CTR_NONE;
    if (cfg->mode == CTM_TIMED) {
        if (cfg->question_count < 1 || cfg->question_count > 50)
            return false; /* 會話已零初始化 */
        s->question_count = cfg->question_count;
    }
    if (cfg->mode == CTM_SURVIVAL)
        s->lives = CtmSURVIVAL_LIVES;
    s->status = CTS_RUNNING;
    s->time_per_ms = CtmQuestionTimeMs(s->mode, s->diff, 1);
    s->time_left_ms = s->time_per_ms;
    unsigned int target = RngNext(&s->rng) % s->kw_count;
    QuizMakeChoice(&s->q, target, s->kw_count, &s->rng);
    return true;
}

static void ctm_on_answer(CtmSession *s, bool good, bool was_timeout)
{
    s->questions_done++;
    if (good) {
        s->correct_count++;
        int bonus = (int)(s->streak * 10u); /* 連對加成，上限 50 */
        if (bonus > 50)
            bonus = 50;
        s->score += 100 + bonus;
        s->streak++;
        if (s->streak > s->max_streak)
            s->max_streak = s->streak;
        s->stage_correct++;
    } else {
        s->wrong_count++;
        s->streak = 0;
        if (was_timeout)
            s->timeout_count++;
        if (s->mode == CTM_SURVIVAL && s->lives > 0)
            s->lives--;
    }
    s->stage_done++;
    ctm_advance(s);
}

static void ctm_advance(CtmSession *s)
{
    if (s->status != CTS_RUNNING)
        return;
    /* 模式結束條件 */
    if (s->mode == CTM_TIMED && s->questions_done >= s->question_count) {
        s->status = CTS_FINISHED;
        s->reason = CTR_ALL_DONE;
        return;
    }
    if (s->mode == CTM_SURVIVAL && s->lives == 0) {
        s->status = CTS_FINISHED;
        s->reason = CTR_OUT_OF_LIVES;
        return;
    }
    if (s->mode == CTM_STAGES && s->stage_done >= CtmSTAGE_QUESTIONS(s->stage)) {
        unsigned int total = CtmSTAGE_QUESTIONS(s->stage);
        bool pass = s->stage_correct * 5u >= total * 3u; /* ≥60% */
        if (!pass) {
            s->status = CTS_FINISHED;
            s->reason = CTR_STAGE_FAILED;
            return;
        }
        s->score += 100 * (int)s->stage; /* 過關加分 +100/+200/+300 */
        if (s->stage >= CtmSTAGES_TOTAL) {
            s->status = CTS_FINISHED;
            s->reason = CTR_LEVELS_DONE;
            return;
        }
        s->stage++;
        s->stage_done = 0;
        s->stage_correct = 0;
    }
    /* 下一題 + 重新計時 */
    unsigned int target = RngNext(&s->rng) % s->kw_count;
    QuizMakeChoice(&s->q, target, s->kw_count, &s->rng);
    s->question_index++;
    s->time_per_ms = CtmQuestionTimeMs(s->mode, s->diff, s->stage);
    s->time_left_ms = s->time_per_ms;
}

bool CtmAnswer(CtmSession *s, unsigned int choice)
{
    if (s == 0 || s->status != CTS_RUNNING || choice > 3)
        return false;
    ctm_on_answer(s, QuizCheckChoice(&s->q, choice), false);
    return true;
}

void CtmTick(CtmSession *s, int dt_ms)
{
    if (s == 0 || s->status != CTS_RUNNING || dt_ms <= 0)
        return;
    if (dt_ms >= s->time_left_ms) {
        /* 逾時：記一答錯並自動換題（可能觸發結束條件） */
        s->time_left_ms = 0;
        ctm_on_answer(s, false, true);
        return;
    }
    s->time_left_ms -= dt_ms;
}

bool CtmPause(CtmSession *s)
{
    if (s == 0 || s->status != CTS_RUNNING)
        return false;
    s->status = CTS_PAUSED;
    return true;
}

bool CtmResume(CtmSession *s)
{
    if (s == 0 || s->status != CTS_PAUSED)
        return false;
    s->status = CTS_RUNNING;
    return true;
}

bool CtmFinishEarly(CtmSession *s)
{
    if (s == 0 || s->status == CTS_FINISHED)
        return false;
    s->status = CTS_FINISHED;
    s->reason = CTR_VOLUNTARY;
    return true;
}

int CtmAccuracy(const CtmSession *s)
{
    if (s == 0)
        return 0;
    unsigned int total = s->correct_count + s->wrong_count;
    if (total == 0)
        return 0;
    return (int)(s->correct_count * 100u / total);
}
