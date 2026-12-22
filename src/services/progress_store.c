#include "progress_store.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define kFileName L"task1_progress.dat"

void ProgressReset(Task1Progress *p)
{
    memset(p, 0, sizeof(*p));
}

static void BuildPath(const wchar_t *data_dir, wchar_t *out, size_t cap)
{
    swprintf(out, cap, L"%s\\%s", data_dir, kFileName);
}

static int ParseInt(const char *s, int dflt)
{
    if (!s || !*s) return dflt;
    char *end = 0;
    long v = strtol(s, &end, 10);
    if (end == s) return dflt;
    return (int)v;
}

BOOL ProgressLoad(Task1Progress *p, const wchar_t *data_dir)
{
    ProgressReset(p);
    if (!data_dir) return FALSE;

    wchar_t path[MAX_PATH];
    BuildPath(data_dir, path, MAX_PATH);
    FILE *f = _wfopen(path, L"r");
    if (!f) return FALSE;

    char line[512];
    while (fgets(line, sizeof(line), f)) {
        /* 去尾換行 */
        line[strcspn(line, "\r\n")] = '\0';
        char key[16], val[512];
        int n = sscanf(line, "%15s %511s", key, val);
        if (n < 1) continue;
        if (strcmp(key, "ckb1") == 0) {
            continue; /* schema 標頭 */
        } else if (strcmp(key, "best") == 0) {
            p->best_score = ParseInt(val, 0);
        } else if (strcmp(key, "quizzes") == 0) {
            p->quizzes = ParseInt(val, 0);
        } else if (strcmp(key, "answered") == 0) {
            p->answered = ParseInt(val, 0);
        } else if (strcmp(key, "correct") == 0) {
            p->correct = ParseInt(val, 0);
        } else if (strcmp(key, "wrong") == 0) {
            /* wrong <n> [id ...]：n 為筆數（僅供參考），其後逐 token 為關鍵字索引 */
            char *tok = strtok(line, " \t"); /* "wrong" */
            tok = strtok(NULL, " \t");        /* 筆數，忽略（以實際 token 為準） */
            tok = strtok(NULL, " \t");        /* 第一個 id */
            while (tok && p->wrong_count < PROGRESS_WRONG_CAP) {
                char *e2 = 0;
                long v = strtol(tok, &e2, 10);
                if (e2 == tok) break;
                p->wrong_ids[p->wrong_count++] = (int)v;
                tok = strtok(NULL, " \t");
            }
        }
    }
    fclose(f);
    return TRUE;
}

BOOL ProgressSave(const Task1Progress *p, const wchar_t *data_dir)
{
    if (!p || !data_dir) return FALSE;

    wchar_t path[MAX_PATH];
    BuildPath(data_dir, path, MAX_PATH);
    FILE *f = _wfopen(path, L"w");
    if (!f) return FALSE;

    fprintf(f, "ckb1\n");
    fprintf(f, "best %d\n", p->best_score);
    fprintf(f, "quizzes %d\n", p->quizzes);
    fprintf(f, "answered %d\n", p->answered);
    fprintf(f, "correct %d\n", p->correct);
    fprintf(f, "wrong %d", p->wrong_count);
    for (int i = 0; i < p->wrong_count; ++i)
        fprintf(f, " %d", p->wrong_ids[i]);
    fprintf(f, "\n");

    fclose(f);
    return TRUE;
}

void ProgressOnQuizDone(Task1Progress *p, int score, int answered, int correct)
{
    if (!p) return;
    p->quizzes += 1;
    p->answered += answered;
    p->correct += correct;
    if (score > p->best_score)
        p->best_score = score;
}

void ProgressAddWrong(Task1Progress *p, int wrong_id)
{
    if (!p || wrong_id < 0) return;
    if (wrong_id >= PROGRESS_WRONG_CAP) return;
    for (int i = 0; i < p->wrong_count; ++i)
        if (p->wrong_ids[i] == wrong_id)
            return; /* 已存在 */
    if (p->wrong_count < PROGRESS_WRONG_CAP)
        p->wrong_ids[p->wrong_count++] = wrong_id;
}
