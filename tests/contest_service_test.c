/*
 * C Keyword Battle - M2 服務層單元測試：contest_service（console 執行檔）。
 * 建置：build\build.bat 會一併產出 build\tests\contest_service_test.exe
 * 執行：build\tests\contest_service_test.exe  （全部通過時印出 PASS，回 0）
 *
 * 所有測試用固定種子，行為須完全決定性；時間一律以 CtmTick 注入 ms。
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/task2/contest_service.h"
#include "../src/domain/domain.h"

static int s_fail = 0;

#define CHECK(cond, name) do { \
    if (cond) { printf("  ok  %s\n", name); } \
    else { printf("  FAIL %s  (%s:%d)\n", name, __FILE__, __LINE__); s_fail++; } \
} while (0)

/* 造一組有效 cfg 的 helper */
static CtmConfig mkcfg(CtmMode m, CtmDifficulty d, unsigned int n)
{
    CtmConfig c;
    c.mode = m; c.diff = d; c.question_count = n;
    return c;
}

static void test_new(void)
{
    printf("[CtmNew]\n");
    CtmSession s;
    RngState rng;
    RngSeed(&rng, 1);

    /* 限時 normal：初值全對、首題已產出、限時 15000 */
    CtmConfig c = mkcfg(CTM_TIMED, CTD_NORMAL, 10);
    CHECK(CtmNew(&s, &c, &rng, CKB_KEYWORD_COUNT), "timed/normal/10 accepted");
    CHECK(s.status == CTS_RUNNING, "starts RUNNING");
    CHECK(s.time_per_ms == 15000 && s.time_left_ms == 15000, "normal timed time 15000");
    CHECK(s.question_count == 10, "question_count stored");
    CHECK(s.score == 0 && s.streak == 0 && s.max_streak == 0, "zero score/streak");
    CHECK(s.lives == 0, "non-survival lives 0");
    CHECK(s.stage == 1 && s.stage_done == 0 && s.stage_correct == 0, "stage fields zero/1");
    CHECK(s.reason == CTR_NONE, "reason NONE while running");
    /* 首題選項合法且互異，正確位在 options[correct] */
    int seen[CKB_KEYWORD_COUNT];
    memset(seen, 0, sizeof seen);
    int ok = 1;
    for (int i = 0; i < 4; ++i) {
        if (s.q.options[i] >= CKB_KEYWORD_COUNT) { ok = 0; break; }
        if (seen[s.q.options[i]]) ok = 0;
        seen[s.q.options[i]] = 1;
    }
    CHECK(ok, "first question options valid+distinct");
    CHECK(s.q.options[s.q.correct] == s.q.keyword_id, "first question correct position holds target");

    /* 難度限時表（限時模式） */
    c = mkcfg(CTM_TIMED, CTD_EASY, 10);
    CHECK(CtmNew(&s, &c, &rng, CKB_KEYWORD_COUNT) && s.time_per_ms == 30000, "easy timed 30000");
    c = mkcfg(CTM_TIMED, CTD_HARD, 10);
    CHECK(CtmNew(&s, &c, &rng, CKB_KEYWORD_COUNT) && s.time_per_ms == 8000, "hard timed 8000");

    /* 生存：生命 3、normal 限時 10000 */
    c = mkcfg(CTM_SURVIVAL, CTD_NORMAL, 0);
    CHECK(CtmNew(&s, &c, &rng, CKB_KEYWORD_COUNT), "survival accepted");
    CHECK(s.lives == CtmSURVIVAL_LIVES, "survival starts 3 lives");
    CHECK(s.time_per_ms == 10000, "survival normal time 10000");

    /* 闖關：第一關 normal 限時 15000 */
    c = mkcfg(CTM_STAGES, CTD_NORMAL, 0);
    CHECK(CtmNew(&s, &c, &rng, CKB_KEYWORD_COUNT), "stages accepted");
    CHECK(s.stage == 1, "stages start stage 1");
    CHECK(s.time_per_ms == 15000, "stages normal s1 time 15000");

    /* 闖關難度×關表抽檢（hard s3 = 5000） */
    {
        CtmSession s2;
        RngState r2; RngSeed(&r2, 2);
        c = mkcfg(CTM_STAGES, CTD_HARD, 0);
        CHECK(CtmNew(&s2, &c, &r2, CKB_KEYWORD_COUNT) && s2.time_per_ms == 10000,
              "stages hard s1 time 10000");
    }

    /* 公開限時表查詢 */
    CHECK(CtmQuestionTimeMs(CTM_TIMED, CTD_EASY, 1) == 30000, "QTimeMs timed easy 30000");
    CHECK(CtmQuestionTimeMs(CTM_STAGES, CTD_NORMAL, 2) == 12000, "QTimeMs stages normal s2 12000");
    CHECK(CtmQuestionTimeMs(CTM_SURVIVAL, CTD_HARD, 1) == 6000, "QTimeMs survival hard 6000");

    /* 非法輸入 */
    RngState r3; RngSeed(&r3, 3);
    c = mkcfg(CTM_TIMED, CTD_NORMAL, 10);
    CHECK(!CtmNew(&s, &c, &r3, 3), "reject kw_count < 4");
    c = mkcfg(CTM_TIMED, CTD_NORMAL, 0);
    CHECK(!CtmNew(&s, &c, &r3, CKB_KEYWORD_COUNT), "reject question_count 0");
    c = mkcfg(CTM_TIMED, CTD_NORMAL, 51);
    CHECK(!CtmNew(&s, &c, &r3, CKB_KEYWORD_COUNT), "reject question_count 51");
    CHECK(s.status == 0 && s.score == 0, "rejected session zero-initialized");
}

static void test_answer_scoring(void)
{
    printf("[CtmAnswer scoring]\n");
    RngState rng;
    RngSeed(&rng, 11);
    CtmSession s;
    CtmConfig c = mkcfg(CTM_TIMED, CTD_NORMAL, 10);
    CtmNew(&s, &c, &rng, CKB_KEYWORD_COUNT);

    CHECK(CtmAnswer(&s, s.q.correct), "first correct accepted");
    CHECK(s.score == 100 && s.streak == 1 && s.max_streak == 1, "first correct: 100, no bonus");
    CHECK(s.correct_count == 1 && s.wrong_count == 0, "counters");

    CHECK(CtmAnswer(&s, s.q.correct), "second correct");
    CHECK(s.score == 210 && s.streak == 2, "second correct: +100+10");

    CHECK(CtmAnswer(&s, s.q.correct), "third correct");
    CHECK(s.score == 330 && s.streak == 3, "third correct: +100+20");

    unsigned int wp = (s.q.correct + 1) % 4;
    CHECK(CtmAnswer(&s, wp), "wrong accepted");
    CHECK(s.score == 330 && s.streak == 0, "wrong: no points, streak reset");
    CHECK(s.wrong_count == 1, "wrong_count 1");

    CHECK(CtmAnswer(&s, s.q.correct), "correct after wrong");
    CHECK(s.score == 430 && s.streak == 1, "bonus restarts after wrong");

    unsigned int done_before = s.questions_done;
    CHECK(!CtmAnswer(&s, 4), "choice 4 rejected");
    CHECK(!CtmAnswer(&s, 99), "choice 99 rejected");
    CHECK(s.questions_done == done_before && s.score == 430, "rejects leave state unchanged");
}

static void test_streak_cap(void)
{
    printf("[streak bonus cap]\n");
    RngState rng;
    RngSeed(&rng, 5);
    CtmSession s;
    CtmConfig c = mkcfg(CTM_SURVIVAL, CTD_EASY, 0);
    CtmNew(&s, &c, &rng, CKB_KEYWORD_COUNT);
    int expect = 0;
    int all_ok = 1;
    for (unsigned int i = 0; i < 6; ++i) {
        unsigned int bonus = i * 10u;
        if (bonus > 50u) bonus = 50u;
        expect += 100 + (int)bonus;
        if (!CtmAnswer(&s, s.q.correct)) all_ok = 0;
    }
    CHECK(all_ok, "six correct accepted (survival endless)");
    CHECK(s.score == expect, "6-streak total 750 (bonus capped at 50)");
    CHECK(s.max_streak == 6, "max_streak 6");
}

static void test_tick_timeout(void)
{
    printf("[CtmTick / timeout]\n");
    RngState rng;
    RngSeed(&rng, 21);
    CtmSession s;
    CtmConfig c = mkcfg(CTM_TIMED, CTD_NORMAL, 2);
    CtmNew(&s, &c, &rng, CKB_KEYWORD_COUNT);

    CtmTick(&s, 5000);
    CHECK(s.time_left_ms == 10000, "tick subtracts 5000");
    CHECK(s.status == CTS_RUNNING, "still running mid-question");

    CtmTick(&s, 10000); /* 剛好走完 */
    CHECK(s.timeout_count == 1 && s.wrong_count == 1, "timeout counted as wrong");
    CHECK(s.streak == 0, "timeout resets streak");
    CHECK(s.status == CTS_RUNNING && s.question_index == 1, "advanced to q2, still running");
    CHECK(s.time_left_ms == 15000, "fresh timer for q2");

    CtmTick(&s, 15000);
    CHECK(s.status == CTS_FINISHED && s.reason == CTR_ALL_DONE, "2nd timeout finishes (all done)");
    CHECK(s.timeout_count == 2 && s.correct_count == 0, "no correct");
    CHECK(s.score == 0, "score 0");

    /* 逾時後再 tick 無效果 */
    CtmTick(&s, 100000);
    CHECK(s.timeout_count == 2, "tick after finish is no-op");
}

static void test_survival_lives(void)
{
    printf("[survival lives]\n");
    RngState rng;
    RngSeed(&rng, 31);
    CtmSession s;
    CtmConfig c = mkcfg(CTM_SURVIVAL, CTD_EASY, 0);
    CtmNew(&s, &c, &rng, CKB_KEYWORD_COUNT);
    CtmTick(&s, 15000);
    CHECK(s.lives == 2 && s.status == CTS_RUNNING, "life lost, still running");
    CtmTick(&s, 15000);
    CHECK(s.lives == 1, "2nd life lost");
    CtmTick(&s, 15000);
    CHECK(s.status == CTS_FINISHED && s.reason == CTR_OUT_OF_LIVES, "dead at 0");
    CHECK(s.lives == 0 && s.timeout_count == 3, "lives 0, 3 timeouts");

    RngSeed(&rng, 32);
    CtmNew(&s, &c, &rng, CKB_KEYWORD_COUNT);
    CtmAnswer(&s, (s.q.correct + 1) % 4);
    CHECK(s.lives == 2, "wrong answer loses a life");
    CtmTick(&s, 15000);
    CHECK(s.lives == 1, "timeout loses a life");
    CtmAnswer(&s, s.q.correct);
    CHECK(s.lives == 1 && s.streak == 1, "correct keeps lives, streak up");
}

static void test_stages(void)
{
    printf("[stages pass/fail]\n");
    RngState rng;
    RngSeed(&rng, 41);
    CtmSession s;
    CtmConfig c = mkcfg(CTM_STAGES, CTD_NORMAL, 0);
    CtmNew(&s, &c, &rng, CKB_KEYWORD_COUNT);

    /* s1 5 題：C,C,W,W,C → 310，3/5=60% 過關 → +100 = 410 */
    CtmAnswer(&s, s.q.correct);
    CtmAnswer(&s, s.q.correct);
    CtmAnswer(&s, (s.q.correct + 1) % 4);
    CtmAnswer(&s, (s.q.correct + 2) % 4);
    CtmAnswer(&s, s.q.correct);
    CHECK(s.status == CTS_RUNNING, "s1 passed, still running");
    CHECK(s.stage == 2, "advanced to stage 2");
    CHECK(s.stage_done == 0 && s.stage_correct == 0, "stage counters reset");
    CHECK(s.score == 410, "score 310 + s1 clear bonus 100 = 410");
    CHECK(s.time_per_ms == 12000, "s2 normal time 12000");

    /* s2 8 題只對 2 → 2/8 < 60% → STAGE_FAILED，無過關加分 */
    for (int i = 0; i < 8; ++i)
        CtmAnswer(&s, i < 2 ? s.q.correct : (s.q.correct + 1) % 4);
    CHECK(s.status == CTS_FINISHED && s.reason == CTR_STAGE_FAILED, "s2 fail (2/8 < 60%)");
    CHECK(s.stage == 2, "stays on stage 2");
    CHECK(s.score == 640, "failed stage: no clear bonus (410+110+120)");
}

static void test_stages_full_clear(void)
{
    printf("[stages full clear]\n");
    RngState rng;
    RngSeed(&rng, 55);
    CtmSession s;
    CtmConfig c = mkcfg(CTM_STAGES, CTD_NORMAL, 0);
    CtmNew(&s, &c, &rng, CKB_KEYWORD_COUNT);
    for (unsigned int i = 0; i < 23; ++i)
        CtmAnswer(&s, s.q.correct);
    CHECK(s.status == CTS_FINISHED && s.reason == CTR_LEVELS_DONE, "3 stages cleared");
    CHECK(s.stage == 3, "ended on stage 3");
    CHECK(s.questions_done == 23 && s.correct_count == 23, "23 questions all correct");
    CHECK(s.score == 3900, "exact score per rules 3900");
    CHECK(s.max_streak == 23, "max_streak 23");
}

static void test_pause_resume(void)
{
    printf("[pause/resume]\n");
    RngState rng;
    RngSeed(&rng, 61);
    CtmSession s;
    CtmConfig c = mkcfg(CTM_TIMED, CTD_NORMAL, 10);
    CtmNew(&s, &c, &rng, CKB_KEYWORD_COUNT);
    CtmTick(&s, 3000);
    CHECK(CtmPause(&s), "pause");
    CHECK(s.status == CTS_PAUSED, "paused");
    CtmTick(&s, 5000);
    CHECK(s.time_left_ms == 12000, "tick ignored while paused");
    CHECK(!CtmAnswer(&s, s.q.correct), "answer rejected while paused");
    CHECK(s.questions_done == 0, "state unchanged while paused");
    CHECK(CtmResume(&s), "resume");
    CtmTick(&s, 2000);
    CHECK(s.time_left_ms == 10000, "timer continues after resume");
    CHECK(!CtmResume(&s), "resume while RUNNING rejected");
    CHECK(CtmPause(&s), "pause again");
    CHECK(!CtmPause(&s), "double pause rejected");
    CHECK(CtmResume(&s), "resume again");
}

static void test_finish_early(void)
{
    printf("[finish early / accuracy]\n");
    RngState rng;
    RngSeed(&rng, 71);
    CtmSession s;
    CtmConfig c = mkcfg(CTM_TIMED, CTD_NORMAL, 10);
    CtmNew(&s, &c, &rng, CKB_KEYWORD_COUNT);
    CtmAnswer(&s, s.q.correct);
    CtmAnswer(&s, s.q.correct);
    CtmAnswer(&s, (s.q.correct + 1) % 4);
    CtmAnswer(&s, (s.q.correct + 2) % 4);
    CHECK(CtmAccuracy(&s) == 50, "accuracy 2/4 = 50");
    CtmPause(&s);
    CHECK(CtmFinishEarly(&s), "finish from PAUSED");
    CHECK(s.status == CTS_FINISHED && s.reason == CTR_VOLUNTARY, "VOLUNTARY");
    CHECK(s.score == 210, "score kept on early finish");
    CHECK(!CtmFinishEarly(&s), "finish when finished rejected");
    CHECK(!CtmPause(&s), "pause when finished rejected");
    CHECK(!CtmResume(&s), "resume when finished rejected");
    CHECK(CtmAccuracy(&s) == 50, "accuracy after finish unchanged");

    CtmSession s2;
    CtmNew(&s2, &c, &rng, CKB_KEYWORD_COUNT);
    CHECK(CtmAccuracy(&s2) == 0, "accuracy with no answers 0");
}

int main(void)
{
    test_new();
    test_answer_scoring();
    test_streak_cap();
    test_tick_timeout();
    test_survival_lives();
    test_stages();
    test_stages_full_clear();
    test_pause_resume();
    test_finish_early();
    printf("\n%s (%d failure%s)\n", s_fail ? "FAIL" : "PASS", s_fail, s_fail == 1 ? "" : "s");
    return s_fail ? 1 : 0;
}
