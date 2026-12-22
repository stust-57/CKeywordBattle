/*
 * C Keyword Battle - M2 服務層單元測試：contest_store（console 執行檔）。
 * 建置：build\build.bat 產出 build\tests\contest_store_test.exe
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/services/contest_store.h"

static int s_fail = 0;

#define CHECK(cond, name) do { \
    if (cond) { printf("  ok  %s\n", name); } \
    else { printf("  FAIL %s  (%s:%d)\n", name, __FILE__, __LINE__); s_fail++; } \
} while (0)

static CkbContestResult mkres(int mode, int diff, int score, unsigned int c,
                              unsigned int w, unsigned int to, unsigned int streak,
                              unsigned int stage, int reason)
{
    CkbContestResult r;
    r.mode = mode; r.diff = diff; r.score = score;
    r.correct = c; r.wrong = w; r.timeouts = to; r.max_streak = streak;
    r.stage_reached = stage; r.end_reason = reason;
    return r;
}

static void test_add_cap(void)
{
    printf("[ContestStoreAdd / cap]\n");
    CkbContestStore st;
    ContestStoreReset(&st);
    for (int i = 0; i < 105; ++i) {
        CkbContestResult r = mkres(0, 1, 100 + i, 1, 0, 0, 1, 1, 1);
        ContestStoreAdd(&st, &r);
    }
    CHECK(st.total_matches == 105, "total_matches counts all (105)");
    CHECK(st.rec_count == CONTEST_RECORD_CAP, "recs capped at 100");
    CHECK(st.recs[0].seq == 6, "oldest kept is seq 6");
    CHECK(st.recs[CONTEST_RECORD_CAP - 1].seq == 105, "newest kept is seq 105");
    CHECK(st.recs[CONTEST_RECORD_CAP - 1].score == 204, "newest record content");
}

static void test_roundtrip(void)
{
    printf("[save/load round-trip]\n");
    CkbContestStore st;
    ContestStoreReset(&st);
    CkbContestResult r1 = mkres(0, 0, 120, 2, 0, 0, 2, 1, 1);
    CkbContestResult r2 = mkres(1, 1, 3900, 23, 0, 0, 23, 3, 2);
    CkbContestResult r3 = mkres(2, 1, 450, 3, 2, 1, 2, 1, 4);
    ContestStoreAdd(&st, &r1);
    ContestStoreAdd(&st, &r2);
    ContestStoreAdd(&st, &r3);

    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    wchar_t dir[MAX_PATH];
    swprintf(dir, MAX_PATH, L"%sckb_store_%lu", tmp, GetTickCount());
    CreateDirectoryW(dir, 0);

    CkbContestStore st2;
    st2.total_matches = 7;
    BOOL absent = ContestStoreLoad(&st2, dir);
    CHECK(!absent, "load missing file = FALSE (not an error)");
    CHECK(st2.total_matches == 0, "zero-initialized on missing file");
    BOOL loaded;
    CHECK(ContestStoreSave(&st, dir), "save ok");
    st2.total_matches = 0;
    loaded = ContestStoreLoad(&st2, dir);
    CHECK(loaded, "load existing file");
    CHECK(st2.total_matches == st.total_matches, "total_matches round-trip");
    CHECK(st2.rec_count == st.rec_count, "rec_count round-trip");
    CHECK(st2.recs[0].seq == st.recs[0].seq && st2.recs[0].score == st.recs[0].score,
          "rec0 round-trip");
    CHECK(st2.recs[2].end_reason == 4 && st2.recs[2].timeouts == 1, "rec2 fields round-trip");

    /* 缺目錄 → FALSE 且零初始化 */
    CkbContestStore st3;
    st3.total_matches = 99;
    BOOL missing = ContestStoreLoad(&st3, L"C:\\ckb_nonexistent_dir_xyz");
    CHECK(!missing, "load missing dir returns FALSE");
    CHECK(st3.total_matches == 0, "load zero-inits on missing");

    /* 非 ckb2 頭 → 拒絕（零初始化＋FALSE） */
    {
        wchar_t badfile[MAX_PATH];
        swprintf(badfile, MAX_PATH, L"%s\\%s", dir, L"contest_records.dat");
        FILE *f = _wfopen(badfile, L"w");
        if (f) { fputs("ckb9\n99\n", f); fclose(f); }
        st3.total_matches = 42;
        BOOL bad = ContestStoreLoad(&st3, dir);
        CHECK(!bad, "foreign schema header rejected");
        CHECK(st3.total_matches == 0, "foreign schema zero-inits");
    }
    RemoveDirectoryW(dir);
}

static void test_badges(void)
{
    printf("[badges]\n");
    CkbContestStore st;
    ContestStoreReset(&st);
    int d = -1;
    CkbContestResult b1 = mkres(0, 1, 100, 1, 0, 0, 1, 1, 1);
    CHECK(!ContestBadgeDone(&st, 0, &d), "fresh: 初臨門 not done");
    CHECK(!ContestBadgeDone(&st, 99, &d), "out-of-range badge rejected");

    ContestStoreAdd(&st, &b1);
    CHECK(ContestBadgeDone(&st, 0, &d) && d == 1, "初臨門 after 1 match, detail 1");
    CHECK(ContestBadgeDone(&st, 1, &d) && d == 100, "百點 (100), detail = top score");
    CHECK(!ContestBadgeDone(&st, 2, &d), "五百 not yet");

    CkbContestResult b2 = mkres(1, 1, 3900, 23, 0, 0, 23, 3, 2);
    ContestStoreAdd(&st, &b2);
    CHECK(ContestBadgeDone(&st, 2, &d) && d == 3900, "五百 (3900)");
    CHECK(ContestBadgeDone(&st, 3, &d) && d == 3900, "千點 (3900)");
    CHECK(ContestBadgeDone(&st, 4, &d) && d == 23, "連對高手 (23 ≥ 10)");
    CHECK(ContestBadgeDone(&st, 6, &d) && d == 1, "闖關王者 (LEVELS_DONE)");
    /* 全對：score 3900 那場 0 錯 0 逾時 23 對 */
    CHECK(ContestBadgeDone(&st, 5, &d) && d == 23, "全對大師 (23 correct, clean)");
    /* 三模式：目前只 0/1，缺 2 */
    CHECK(!ContestBadgeDone(&st, 7, &d) && d == 2, "三模式 not yet, detail 2");

    CkbContestResult b3 = mkres(2, 1, 1500, 12, 0, 0, 12, 1, 4);
    ContestStoreAdd(&st, &b3);
    CHECK(ContestBadgeDone(&st, 7, &d) && d == 3, "三模式 now done, detail 3");
    CHECK(ContestBadgeDone(&st, 8, &d) && d == 12, "生存者 (12 correct)");

    CHECK(ContestBestScore(&st, 0) == 100, "best timed 100");
    CHECK(ContestBestScore(&st, 1) == 3900, "best stages 3900");
    CHECK(ContestBestScore(&st, 2) == 1500, "best survival 1500");
    CHECK(ContestBestScore(&st, 9) == -1, "best unknown mode -1");
}

static void test_all_clear_no_timeout(void)
{
    printf("[全對大師 edge: wrong-only match not eligible]\n");
    CkbContestStore st;
    ContestStoreReset(&st);
    int d;
    /* 6 對但 2 錯 → 不合格 */
    CkbContestResult e1 = mkres(0, 0, 600, 6, 2, 0, 6, 1, 1);
    ContestStoreAdd(&st, &e1);
    CHECK(!ContestBadgeDone(&st, 5, &d), "6 correct + 2 wrong: not clean");
    /* 4 對全清 → 答對 < 5 不合格 */
    ContestStoreReset(&st);
    CkbContestResult e2 = mkres(0, 0, 400, 4, 0, 0, 4, 1, 1);
    ContestStoreAdd(&st, &e2);
    CHECK(!ContestBadgeDone(&st, 5, &d), "4 correct clean: under 5");
    /* 5 對全清 → 合格 */
    CkbContestResult e3 = mkres(0, 0, 500, 5, 0, 0, 5, 1, 1);
    ContestStoreAdd(&st, &e3);
    CHECK(ContestBadgeDone(&st, 5, &d) && d == 5, "5 correct clean: done, detail 5");
}

int main(void)
{
    test_add_cap();
    test_roundtrip();
    test_badges();
    test_all_clear_no_timeout();
    printf("\n%s (%d failure%s)\n", s_fail ? "FAIL" : "PASS", s_fail, s_fail == 1 ? "" : "s");
    return s_fail ? 1 : 0;
}
