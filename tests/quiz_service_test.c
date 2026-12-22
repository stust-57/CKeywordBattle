/*
 * C Keyword Battle - M1 服務層單元測試（console 執行檔，非 GUI）。
 * 建置：build\build.bat 會一併產出 build\tests\quiz_service_test.exe
 * 執行：build\tests\quiz_service_test.exe  （全部通過時印出 PASS，回 0）
 */
#include <windows.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/services/quiz_service.h"
#include "../src/services/progress_store.h"
#include "../src/domain/domain.h"

static int s_fail = 0;

#define CHECK(cond, name) do { \
    if (cond) { printf("  ok  %s\n", name); } \
    else { printf("  FAIL %s  (%s:%d)\n", name, __FILE__, __LINE__); s_fail++; } \
} while (0)

static void test_rng(void)
{
    printf("[Rng]\n");
    RngState a, b;
    RngSeed(&a, 42); RngSeed(&b, 42);
    CHECK(RngNext(&a) == RngNext(&b), "same seed -> same stream");
    RngState z; RngSeed(&z, 0);
    CHECK(z.state != 0, "seed 0 normalized to valid state");
}

static void test_make_choice(void)
{
    printf("[QuizMakeChoice]\n");
    RngState rng; RngSeed(&rng, 7);
    for (unsigned int t = 0; t < CKB_KEYWORD_COUNT; ++t) {
        QuizQ q;
        if (!QuizMakeChoice(&q, t, CKB_KEYWORD_COUNT, &rng)) {
            printf("  make_choice failed for target %u\n", t);
            s_fail++;
            return;
        }
        int seen[CKB_KEYWORD_COUNT];
        memset(seen, 0, sizeof(seen));
        int ok = 1;
        for (int i = 0; i < 4; ++i) {
            if (q.options[i] >= CKB_KEYWORD_COUNT) { ok = 0; break; }
            if (seen[q.options[i]]) ok = 0; /* 重複 */
            seen[q.options[i]] = 1;
            if (i == (int)q.correct && q.options[i] != t) ok = 0;
        }
        if (!ok || seen[t] != 1) {
            printf("  target %u: bad options/distinct/contain\n", t);
            s_fail++;
        }
    }
    /* 200 輪隨機 target 再確認不變式 */
    RngSeed(&rng, 1234);
    int invariant_bad = 0;
    for (int i = 0; i < 200; ++i) {
        QuizQ q;
        unsigned int t = RngNext(&rng) % CKB_KEYWORD_COUNT;
        if (!QuizMakeChoice(&q, t, CKB_KEYWORD_COUNT, &rng) || q.options[q.correct] != t)
            invariant_bad++;
    }
    CHECK(invariant_bad == 0, "200 random trials: options[correct] == target");
    /* 邊界：kw_count < 4 拒絕 */
    RngSeed(&rng, 1);
    QuizQ q;
    CHECK(!QuizMakeChoice(&q, 0, 3, &rng), "reject kw_count < 4");
    CHECK(!QuizMakeChoice(&q, 44, 44, &rng), "reject target out of range");
}

static void test_checks(void)
{
    printf("[QuizCheck]\n");
    RngState rng; RngSeed(&rng, 99);
    QuizQ q;
    QuizMakeChoice(&q, 5, CKB_KEYWORD_COUNT, &rng);
    CHECK(QuizCheckChoice(&q, q.correct), "choice: correct position passes");
    for (unsigned int i = 0; i < 4; ++i)
        if (i != q.correct)
            CHECK(!QuizCheckChoice(&q, i), "choice: wrong position fails");
    CHECK(!QuizCheckChoice(&q, 4), "choice: option index 4 rejected");

    QuizQ g;
    QuizMakeGuess(&g, 5, &rng);
    char expected[32];
    CHECK(CkbKeywordToAscii(5, expected, sizeof(expected)), "to-ascii(5) ok");
    CHECK(QuizCheckGuessText(expected, expected), "guess: exact match");
    {
        char p[64];
        snprintf(p, sizeof(p), "   %s   ", expected);
        CHECK(QuizCheckGuessText(expected, p), "guess: trims whitespace");
    }
    char upper[32];
    for (size_t i = 0; expected[i]; ++i) upper[i] = (char)toupper((unsigned char)expected[i]);
    upper[strlen(expected)] = 0;
    CHECK(QuizCheckGuessText(expected, upper), "guess: case-insensitive");
    CHECK(!QuizCheckGuessText(expected, ""), "guess: empty rejected");
    CHECK(!QuizCheckGuessText(expected, "zzz"), "guess: wrong word rejected");
    {
        char longer[64];
        snprintf(longer, sizeof(longer), "%sx", expected);
        CHECK(!QuizCheckGuessText(expected, longer), "guess: longer rejected");
    }
}

static void test_score(void)
{
    printf("[QuizScore]\n");
    CHECK(QuizScore(3) == 300, "3 correct -> 300");
    CHECK(QuizScore(0) == 0, "0 correct -> 0");
    CHECK(QuizScore(-2) == 0, "negative clamps to 0");
}

static void test_domain(void)
{
    printf("[CkbKeywordToAscii / domain]\n");
    int all_ok = 1;
    for (int i = 0; i < CKB_KEYWORD_COUNT; ++i) {
        char buf[32];
        if (!CkbKeywordToAscii(i, buf, sizeof(buf)) || buf[0] == '\0') { all_ok = 0; break; }
        for (char *p = buf; *p; ++p)
            if ((unsigned char)*p > 0x7F) { all_ok = 0; break; }
    }
    CHECK(all_ok, "all 44 keywords convert to non-empty ASCII");
    char buf[32];
    CHECK(!CkbKeywordToAscii(-1, buf, sizeof(buf)), "reject idx -1");
    CHECK(!CkbKeywordToAscii(CKB_KEYWORD_COUNT, buf, sizeof(buf)), "reject idx == count");
    CHECK(!CkbKeywordToAscii(0, buf, 1), "reject cap too small");
}

static void test_progress(void)
{
    printf("[Progress]\n");
    Task1Progress p;
    ProgressReset(&p);
    ProgressOnQuizDone(&p, 400, 10, 4);
    ProgressOnQuizDone(&p, 300, 10, 3);
    CHECK(p.quizzes == 2, "quizzes cumulative");
    CHECK(p.answered == 20 && p.correct == 7, "answered/correct cumulative");
    CHECK(p.best_score == 400, "best = max single session");

    ProgressAddWrong(&p, 3);
    ProgressAddWrong(&p, 3);
    ProgressAddWrong(&p, 41);
    CHECK(p.wrong_count == 2 && p.wrong_ids[0] == 3 && p.wrong_ids[1] == 41,
          "wrong set dedup + order");

    /* 持久化往返（暫存目錄） */
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    wchar_t sub[MAX_PATH];
    swprintf(sub, MAX_PATH, L"%sckb_test_%d", tmp, (int)(GetTickCount() & 0xFFFFF));
    CreateDirectoryW(sub, 0);
    BOOL saved = ProgressSave(&p, sub);
    Task1Progress p2;
    BOOL loaded = ProgressLoad(&p2, sub);
    {
        wchar_t path[MAX_PATH];
        swprintf(path, MAX_PATH, L"%stask1_progress.dat", sub);
        DeleteFileW(path);
        RemoveDirectoryW(sub);
    }
    CHECK(saved && loaded, "save/load round-trip in temp dir");
    CHECK(p2.quizzes == 2 && p2.best_score == 400 && p2.answered == 20 && p2.correct == 7,
          "loaded scalars match");
    CHECK(p2.wrong_count == 2 && p2.wrong_ids[0] == 3 && p2.wrong_ids[1] == 41,
          "loaded wrong set matches");

    Task1Progress none;
    BOOL missing = ProgressLoad(&none, L"C:\\ckb_nonexistent_dir_xyz");
    CHECK(!missing, "load from missing dir returns FALSE (zero-init)");
}

int main(void)
{
    test_rng();
    test_make_choice();
    test_checks();
    test_score();
    test_domain();
    test_progress();
    printf("\n%s (%d failure%s)\n", s_fail ? "FAIL" : "PASS", s_fail, s_fail == 1 ? "" : "s");
    return s_fail ? 1 : 0;
}
