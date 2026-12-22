#include "contest_store.h"

#include <stdio.h>
#include <string.h>

/*
 * C Keyword Battle - 任務 2 競賽紀錄持久化＋成就（M2）。
 * 檔格式與成就規則見 contest_store.h。
 */

#define CONTEST_FILE L"contest_records.dat"
#define CKB_CONTEST_SCHEMA L"ckb2"

const CkbBadgeDef g_ckb_badges[CKB_BADGE_COUNT] = {
    { L"初臨門",     L"完成第 1 場個人競賽" },
    { L"百點俱樂部", L"單場得分達到 100 分" },
    { L"五百點俱樂部", L"單場得分達到 500 分" },
    { L"千點俱樂部", L"單場得分達到 1000 分" },
    { L"連對高手",   L"單場連對 10 題以上" },
    { L"全對大師",   L"一場 0 錯 0 逾時，且答對 5 題以上" },
    { L"闖關王者",   L"完成三關全清" },
    { L"三模式通關", L"三種模式各完成至少 1 場" },
    { L"生存者",     L"生存模式單場答對 10 題以上" },
};

void ContestStoreReset(CkbContestStore *st)
{
    if (st)
        memset(st, 0, sizeof *st);
}

BOOL ContestStoreSave(const CkbContestStore *st, const wchar_t *data_dir)
{
    if (st == 0 || data_dir == 0)
        return FALSE;
    wchar_t path[MAX_PATH];
    swprintf(path, MAX_PATH, L"%s\\%s", data_dir, CONTEST_FILE);
    FILE *f = _wfopen(path, L"w");
    if (f == 0)
        return FALSE;
    fputs("ckb2\r\n", f);
    fprintf(f, "%u\r\n", st->total_matches);
    for (int i = 0; i < st->rec_count; ++i) {
        const CkbContestRecord *r = &st->recs[i];
        fprintf(f, "%u %d %d %d %u %u %u %u %u %d\r\n",
                r->seq, r->mode, r->diff, r->score,
                r->correct, r->wrong, r->timeouts, r->max_streak,
                r->stage_reached, r->end_reason);
    }
    return fclose(f) == 0;
}

BOOL ContestStoreLoad(CkbContestStore *st, const wchar_t *data_dir)
{
    ContestStoreReset(st);
    if (st == 0 || data_dir == 0)
        return FALSE;
    wchar_t path[MAX_PATH];
    swprintf(path, MAX_PATH, L"%s\\%s", data_dir, CONTEST_FILE);
    FILE *f = _wfopen(path, L"r");
    if (f == 0)
        return FALSE; /* 檔案不存在＝零初始化，非錯誤 */

    char schema[8] = { 0 };
    unsigned total = 0;
    if (fscanf(f, "%7s", schema) != 1 || strcmp(schema, "ckb2") != 0 ||
        fscanf(f, "%u", &total) != 1) {
        fclose(f);
        ContestStoreReset(st);
        return FALSE; /* 頭不符（非 ckb2）＝拒絕載入 */
    }
    st->total_matches = total;
    unsigned seq;
    int mode, diff, score, reason;
    unsigned c, w, to, streak, stage;
    for (int i = 0; i < CONTEST_RECORD_CAP; ++i) {
        if (fscanf(f, "%u %d %d %d %u %u %u %u %u %d",
                   &seq, &mode, &diff, &score, &c, &w, &to, &streak, &stage, &reason) != 10)
            break;
        CkbContestRecord *r = &st->recs[st->rec_count++];
        r->seq = seq;
        r->mode = mode;
        r->diff = diff;
        r->score = score;
        r->correct = c;
        r->wrong = w;
        r->timeouts = to;
        r->max_streak = streak;
        r->stage_reached = stage;
        r->end_reason = reason;
    }
    fclose(f);
    return TRUE;
}

void ContestStoreAdd(CkbContestStore *st, const CkbContestResult *r)
{
    if (st == 0 || r == 0)
        return;
    st->total_matches++;
    if (st->rec_count >= CONTEST_RECORD_CAP) {
        /* 丟最舊一筆，騰出最後一槽 */
        memmove(&st->recs[0], &st->recs[1],
                sizeof(CkbContestRecord) * (CONTEST_RECORD_CAP - 1));
        st->rec_count = CONTEST_RECORD_CAP - 1;
    }
    CkbContestRecord *d = &st->recs[st->rec_count++];
    d->seq = st->total_matches;
    d->mode = r->mode;
    d->diff = r->diff;
    d->score = r->score;
    d->correct = r->correct;
    d->wrong = r->wrong;
    d->timeouts = r->timeouts;
    d->max_streak = r->max_streak;
    d->stage_reached = r->stage_reached;
    d->end_reason = r->end_reason;
}

int ContestBestScore(const CkbContestStore *st, int mode)
{
    if (st == 0 || mode < 0 || mode > 2)
        return -1;
    int best = -1;
    for (int i = 0; i < st->rec_count; ++i) {
        if (st->recs[i].mode == mode && st->recs[i].score > best)
            best = st->recs[i].score;
    }
    return best;
}

BOOL ContestBadgeDone(const CkbContestStore *st, int i, int *detail)
{
    if (detail)
        *detail = 0;
    if (st == 0 || i < 0 || i >= CKB_BADGE_COUNT)
        return FALSE;

    int top_score = 0, top_streak = 0, clean_correct = 0, levels_done = 0;
    int modes[3] = { 0, 0, 0 };
    int surv_correct = 0;
    for (int j = 0; j < st->rec_count; ++j) {
        const CkbContestRecord *r = &st->recs[j];
        if (r->score > top_score)
            top_score = r->score;
        if ((int)r->max_streak > top_streak)
            top_streak = (int)r->max_streak;
        if (r->wrong == 0 && r->timeouts == 0 && r->correct > 0 &&
            (int)r->correct > clean_correct)
            clean_correct = (int)r->correct;
        if (r->end_reason == 2 /* CTR_LEVELS_DONE */ && r->stage_reached >= 3)
            levels_done++;
        if (r->mode >= 0 && r->mode <= 2)
            modes[r->mode] = 1;
        if (r->mode == 2 && (int)r->correct > surv_correct)
            surv_correct = (int)r->correct;
    }
    int modes_played = modes[0] + modes[1] + modes[2];

    switch (i) {
    case 0:
        if (detail) *detail = (int)st->total_matches;
        return st->total_matches >= 1;
    case 1:
        if (detail) *detail = top_score;
        return top_score >= 100;
    case 2:
        if (detail) *detail = top_score;
        return top_score >= 500;
    case 3:
        if (detail) *detail = top_score;
        return top_score >= 1000;
    case 4:
        if (detail) *detail = top_streak;
        return top_streak >= 10;
    case 5:
        if (detail) *detail = clean_correct;
        return clean_correct >= 5;
    case 6:
        if (detail) *detail = levels_done;
        return levels_done >= 1;
    case 7:
        if (detail) *detail = modes_played;
        return modes_played == 3;
    case 8:
        if (detail) *detail = surv_correct;
        return surv_correct >= 10;
    }
    return FALSE;
}
