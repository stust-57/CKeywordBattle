/*
 * 任務 2：個人競賽（M2 完整離線模組）。
 * 分頁（5）：首頁、結算、歷史、統計、成就。
 *   首頁＝一頁含三段：無比賽時顯示「摘要＋賽前設定（模式／難度／題數＋開始）」；
 *          比賽進行中顯示「答題＋計時＋暫停／結束」；暫停時顯示「繼續／結束」。
 *   結算：比賽結束後自動跳此頁。
 * 規則／計分／計時／逾時全部由 task2/contest_service 提供（純 C、可單測、
 * WndProc 不寫遊戲規則）；紀錄持久化與成就由 services/contest_store
 * （版本化純文字檔 ckb2，%LOCALAPPDATA%\CKeywordBattle\contest_records.dat）。
 * 倒數計時用 WM_TIMER（100 ms tick）驅動 CtmTick；時間注入，服務層不自計時。
 */
#include "page_task2.h"
#include "../ui/ui_shell.h"
#include "../domain/domain.h"
#include "../services/contest_store.h"
#include "../services/path_service.h"
#include "contest_service.h"

#include <string.h>
#include <wchar.h>

#define T2_TIMER_ID 1
#define T2_TICK_MS 100

/* ---- 分頁導覽 ID（5 頁） ---- */
#define ID_T2_NAV_HOME   5001
#define ID_T2_NAV_RESULT 5006
#define ID_T2_NAV_HIST   5007
#define ID_T2_NAV_STAT   5008
#define ID_T2_NAV_BADGE  5009

/* 首頁：賽前設定 */
#define ID_T2_HOME_TEXT  5010
#define ID_T2_M_TIMED    5021
#define ID_T2_M_STAGES   5022
#define ID_T2_M_SURV     5023
#define ID_T2_M_INFO     5024
#define ID_T2_DIFF       5031
#define ID_T2_CNT        5032
#define ID_T2_S_START    5034
/* 首頁：競賽中 */
#define ID_T2_Q_PROMPT   5041
#define ID_T2_Q_OPT1     5042
#define ID_T2_Q_OPT2     5043
#define ID_T2_Q_OPT3     5044
#define ID_T2_Q_OPT4     5045
#define ID_T2_Q_TIMER    5046
#define ID_T2_Q_STATUS   5047
#define ID_T2_Q_FEEDBACK 5048
#define ID_T2_Q_PAUSE    5049
#define ID_T2_Q_END      5050
/* 首頁：暫停中 */
#define ID_T2_P_TEXT     5061
#define ID_T2_P_RESUME   5062
#define ID_T2_P_END      5063
/* 結算 */
#define ID_T2_R_TEXT     5071
#define ID_T2_R_HOME     5072
#define ID_T2_R_HIST     5073
#define ID_T2_R_STAT     5074
/* 歷史 / 統計 / 成就 */
#define ID_T2_H_TEXT     5081
#define ID_T2_T_TEXT     5091
#define ID_T2_B_TEXT     5101

/* 分頁面板（相對頁面客戶區；與任務 1 同規格） */
#define SUB_X  16
#define SUB_Y  68
#define SUB_W  838
#define SUB_H  572
#define NAV_COUNT 5

static const int s_nav_ids[NAV_COUNT] = {
    ID_T2_NAV_HOME, ID_T2_NAV_RESULT, ID_T2_NAV_HIST,
    ID_T2_NAV_STAT, ID_T2_NAV_BADGE
};
static const wchar_t *const s_subnav_names[NAV_COUNT] = {
    L"首頁", L"結算", L"歷史", L"統計", L"成就"
};
static const wchar_t *const t2_mode_names[3] = { L"限時挑戰", L"闖關", L"生存" };
static const wchar_t *const t2_diff_names[3] = { L"簡單", L"普通", L"困難" };

typedef struct {
    HWND page;
    CkbShellApi *api;
    HINSTANCE hinst;

    HWND nav[NAV_COUNT];
    HWND subs[NAV_COUNT];
    int sub;

    /* 首頁：賽前設定 */
    HWND home_text;
    HWND m_btn[3], m_info;
    int mode_sel;
    HWND diff_combo, cnt_combo, s_start;
    /* 首頁：競賽中 */
    HWND q_prompt, q_opt[4], q_timer, q_status, q_feedback, q_pause, q_end;
    CtmSession sess;
    int sess_active;
    int paused;
    int has_result;
    int new_best;
    RngState rng;
    /* 首頁：暫停中 */
    HWND p_text, p_resume, p_end;
    /* 結算 */
    HWND r_text, r_home, r_hist, r_stat;
    /* 歷史 / 統計 / 成就 */
    HWND h_text, t_text, b_text;

    CkbContestStore store;
    int store_loaded;
} T2;

static T2 s;

/* ================= 小工具 ================= */

static void SetW(HWND h, const wchar_t *t)
{
    if (h) SetWindowTextW(h, t);
}

static void persist_now(void)
{
    if (!s.store_loaded) return;
    wchar_t dir[MAX_PATH];
    if (CkbGetUserDataPath(dir, MAX_PATH))
        ContestStoreSave(&s.store, dir);
}

static int ComboCur(HWND c, int dflt)
{
    int i = (int)SendMessageW(c, CB_GETCURSEL, 0, 0);
    return (i < 0) ? dflt : i;
}

/* 顯隱三群組：setup（賽前）/ play（答題）/ pause（暫停）。 */
enum { G_SETUP = 0, G_PLAY, G_PAUSE };

static void zone_setup(HWND *win, int n, int show)
{
    int sw = show ? SW_SHOWNOACTIVATE : SW_HIDE;
    for (int i = 0; i < n; ++i)
        if (win[i]) ShowWindow(win[i], sw);
}

/* 依比賽狀態決定首頁顯示哪個群組。 */
static void home_show_zone(void)
{
    int g;
    if (!s.sess_active)
        g = G_SETUP;
    else if (s.paused)
        g = G_PAUSE;
    else
        g = G_PLAY;

    /* 收集三群組 */
    HWND setup[16], play[16], pause[16];
    int ns = 0, np = 0, npp = 0;
    setup[ns++] = s.home_text;
    setup[ns++] = s.m_btn[0];
    setup[ns++] = s.m_btn[1];
    setup[ns++] = s.m_btn[2];
    setup[ns++] = s.diff_combo;
    setup[ns++] = s.cnt_combo;
    setup[ns++] = s.s_start;
    setup[ns++] = s.m_info;

    play[np++] = s.q_timer;
    play[np++] = s.q_status;
    play[np++] = s.q_prompt;
    play[np++] = s.q_opt[0];
    play[np++] = s.q_opt[1];
    play[np++] = s.q_opt[2];
    play[np++] = s.q_opt[3];
    play[np++] = s.q_feedback;
    play[np++] = s.q_pause;
    play[np++] = s.q_end;

    pause[npp++] = s.p_text;
    pause[npp++] = s.p_resume;
    pause[npp++] = s.p_end;

    zone_setup(setup, ns, g == G_SETUP);
    zone_setup(play, np, g == G_PLAY);
    zone_setup(pause, npp, g == G_PAUSE);
}

/* ================= 文字重建 ================= */

static void rebuild_home_text(void)
{
    if (!s.home_text) return;
    int bt = ContestBestScore(&s.store, 0);
    int bs = ContestBestScore(&s.store, 1);
    int bv = ContestBestScore(&s.store, 2);
    int badges = 0;
    for (int i = 0; i < CKB_BADGE_COUNT; ++i) {
        int d;
        if (ContestBadgeDone(&s.store, i, &d))
            badges++;
    }
    wchar_t b1[24], b2[24], b3[24];
    swprintf(b1, 24, bt < 0 ? L"—" : L"%d", bt);
    swprintf(b2, 24, bs < 0 ? L"—" : L"%d", bs);
    swprintf(b3, 24, bv < 0 ? L"—" : L"%d", bv);
    wchar_t buf[512];
    swprintf(buf, 512,
             L"總場次：%u｜最佳分 — 限時：%s 闖關：%s 生存：%s｜成就：%d/%d",
             s.store.total_matches, b1, b2, b3, badges, CKB_BADGE_COUNT);
    SetW(s.home_text, buf);
}

static void update_rules_text(void)
{
    if (!s.m_info) return;
    int d = s.diff_combo ? ComboCur(s.diff_combo, 1) : 1;
    int n = s.cnt_combo ? ComboCur(s.cnt_combo, 1) : 1;
    int qn = n == 0 ? 5 : n == 1 ? 10 : 20;
    wchar_t buf[768];
    switch (s.mode_sel) {
    case 0:
        swprintf(buf, 768,
                 L"限時挑戰：%d 題、每題 %d 秒（%s）。答錯或逾時＝0 分且連對歸零。",
                 qn, CtmQuestionTimeMs(CTM_TIMED, (CtmDifficulty)d, 1) / 1000, t2_diff_names[d]);
        break;
    case 1:
        swprintf(buf, 768,
                 L"闖關：3 關（5/8/10 題），過關需答對率 ≥ 60%%，過關加分 +100/+200/+300；"
                 L"三關限時 %d/%d/%d 秒（%s）。",
                 CtmQuestionTimeMs(CTM_STAGES, (CtmDifficulty)d, 1) / 1000,
                 CtmQuestionTimeMs(CTM_STAGES, (CtmDifficulty)d, 2) / 1000,
                 CtmQuestionTimeMs(CTM_STAGES, (CtmDifficulty)d, 3) / 1000,
                 t2_diff_names[d]);
        break;
    default:
        swprintf(buf, 768,
                 L"生存：無窮題、3 條命，每錯（含逾時）-1 命；每題 %d 秒（%s）。",
                 CtmQuestionTimeMs(CTM_SURVIVAL, (CtmDifficulty)d, 1) / 1000, t2_diff_names[d]);
        break;
    }
    SetW(s.m_info, buf);
}

static void update_hud(void)
{
    if (!s.q_timer) return;
    wchar_t buf[128];
    swprintf(buf, 128, L"剩餘 %d.%01d 秒", s.sess.time_left_ms / 1000,
             (s.sess.time_left_ms % 1000) / 100);
    SetW(s.q_timer, buf);
    buf[0] = 0;
    swprintf(buf, 128, L"得分 %d　連對 %d（最佳 %d）", s.sess.score, s.sess.streak,
             s.sess.max_streak);
    if (s.sess.mode == CTM_STAGES) {
        wchar_t b2[160];
        swprintf(b2, 160, L"%s　關 %d", buf, s.sess.stage);
        swprintf(buf, 128, L"%s", b2);
    }
    if (s.sess.mode == CTM_SURVIVAL) {
        wchar_t b2[160];
        swprintf(b2, 160, L"%s　生命 %d", buf, s.sess.lives);
        swprintf(buf, 128, L"%s", b2);
    }
    SetW(s.q_status, buf);
}

static int t2_rec_cmp_desc(const void *a, const void *b)
{
    const CkbContestRecord *ra = a, *rb = b;
    if (ra->score != rb->score)
        return ra->score < rb->score ? 1 : -1;
    return (int)ra->seq - (int)rb->seq; /* 同分：場次早者在前 */
}

static void rebuild_hist_text(void)
{
    if (!s.h_text) return;
    if (s.store.rec_count == 0) {
        SetW(s.h_text, L"尚無競賽紀錄。\n完成一場後會記在這裡（保留最近 100 場），\n並自動更新排行榜、統計與成就。");
        return;
    }
    CkbContestRecord copy[CONTEST_RECORD_CAP];
    memcpy(copy, s.store.recs, sizeof(CkbContestRecord) * s.store.rec_count);
    qsort(copy, s.store.rec_count, sizeof(copy[0]), t2_rec_cmp_desc);

    wchar_t buf[4096];
    int pos = 0;
    swprintf(buf + pos, 4096 - pos, L"個人排行榜（TOP 10）：\n");
    pos += (int)wcslen(buf + pos);
    for (int i = 0; i < 10 && i < s.store.rec_count; ++i) {
        const CkbContestRecord *r = &copy[i];
        swprintf(buf + pos, 4096 - pos,
                 L"%2d.  #%u　%s·%s　得分 %d（對 %u／錯 %u／逾時 %u）\n",
                 i + 1, r->seq, t2_mode_names[r->mode > 2 ? 0 : r->mode],
                 t2_diff_names[r->diff > 2 ? 1 : r->diff],
                 r->score, r->correct, r->wrong, r->timeouts);
        pos += (int)wcslen(buf + pos);
    }
    swprintf(buf + pos, 4096 - pos, L"\n最近 10 場（舊→新）：\n");
    pos += (int)wcslen(buf + pos);
    int start = s.store.rec_count > 10 ? s.store.rec_count - 10 : 0;
    for (int i = start; i < s.store.rec_count; ++i) {
        const CkbContestRecord *r = &s.store.recs[i];
        swprintf(buf + pos, 4096 - pos,
                 L"#%u　%s·%s　得分 %d（對 %u／錯 %u／逾時 %u，連對 %u，%s）\n",
                 r->seq, t2_mode_names[r->mode > 2 ? 0 : r->mode],
                 t2_diff_names[r->diff > 2 ? 1 : r->diff],
                 r->score, r->correct, r->wrong, r->timeouts, r->max_streak,
                 r->end_reason == 2 ? L"過關" : r->end_reason == 3 ? L"未過關"
                : r->end_reason == 4 ? L"生命歸零" : L"");
        pos += (int)wcslen(buf + pos);
    }
    SetW(s.h_text, buf);
}

static void rebuild_stats_text(void)
{
    if (!s.t_text) return;
    wchar_t buf[4096];
    buf[0] = 0;
    int pos = 0;
    int answered = 0, correct = 0;
    for (int i = 0; i < s.store.rec_count; ++i) {
        answered += (int)(s.store.recs[i].correct + s.store.recs[i].wrong);
        correct += (int)s.store.recs[i].correct;
    }
    int pct = answered > 0 ? (correct * 100) / answered : 0;
    swprintf(buf + pos, 4096 - pos,
             L"總場次：%u（統計以最近 100 場為樣本）\n"
             L"最近 100 場累計：作答 %d 題、答對 %d 題（正確率 %d%%）\n\n"
             L"最近 10 場得分趨勢（每 █＝100 分，舊→新）：\n",
             s.store.total_matches, answered, correct, pct);
    pos += (int)wcslen(buf + pos);
    int n = s.store.rec_count;
    int start = n > 10 ? n - 10 : 0;
    if (n == 0)
        swprintf(buf + pos, 4096 - pos, L"（尚無紀錄）\n");
    else
        for (int i = start; i < n; ++i) {
            const CkbContestRecord *r = &s.store.recs[i];
            wchar_t bar[40];
            int bars = r->score / 100;
            if (r->score > 0 && bars < 1) bars = 1;
            if (bars > 30) bars = 30;
            for (int b = 0; b < bars; ++b)
                bar[b] = L'█';
            bar[bars] = 0;
            swprintf(buf + pos, 4096 - pos, L"　#%u  %5d  %s\n",
                     r->seq, r->score, bar);
            pos += (int)wcslen(buf + pos);
        }
    SetW(s.t_text, buf);
}

static void rebuild_badge_text(void)
{
    if (!s.b_text) return;
    int done_n = 0;
    for (int i = 0; i < CKB_BADGE_COUNT; ++i) {
        int d;
        if (ContestBadgeDone(&s.store, i, &d))
            done_n++;
    }
    wchar_t buf[2048];
    int pos = 0;
    swprintf(buf + pos, 2048 - pos, L"成就（%d / %d 達成）：\n\n",
             done_n, CKB_BADGE_COUNT);
    pos += (int)wcslen(buf + pos);
    for (int i = 0; i < CKB_BADGE_COUNT; ++i) {
        int d = 0;
        int done = ContestBadgeDone(&s.store, i, &d);
        const CkbBadgeDef *b = &g_ckb_badges[i];
        swprintf(buf + pos, 2048 - pos, L"%s %s — %s（進度：%d）\n",
                 done ? L"✓" : L"✗", b->name, b->desc, d);
        pos += (int)wcslen(buf + pos);
    }
    SetW(s.b_text, buf);
}

/* ================= 競賽流程 ================= */

static void show_sub(int i); /* 前向 */

static void contest_show_question(void)
{
    const CkbKeyword *k = &g_ckb_keywords[s.sess.q.keyword_id];
    wchar_t buf[512];
    if (s.sess.mode == CTM_STAGES) {
        swprintf(buf, 512, L"關 %u · 第 %u / %u 題\n\n【%s】%s\n\n選出對應的 C 關鍵字：",
                 s.sess.stage, s.sess.stage_done + 1, CtmSTAGE_QUESTIONS(s.sess.stage),
                 k->category, k->meaning);
    } else if (s.sess.mode == CTM_TIMED) {
        swprintf(buf, 512, L"第 %u / %u 題\n\n【%s】%s\n\n選出對應的 C 關鍵字：",
                 s.sess.question_index + 1, s.sess.question_count, k->category, k->meaning);
    } else {
        swprintf(buf, 512, L"第 %u 題（生存無窮）\n\n【%s】%s\n\n選出對應的 C 關鍵字：",
                 s.sess.question_index + 1, k->category, k->meaning);
    }
    for (int i = 0; i < 4; ++i)
        SetW(s.q_opt[i], g_ckb_keywords[s.sess.q.options[i]].word);
    for (int i = 0; i < 4; ++i)
        EnableWindow(s.q_opt[i], TRUE);
    SetW(s.q_prompt, buf);
    SetW(s.q_feedback, L"");
    update_hud();
}

static void contest_finished(void)
{
    KillTimer(s.page, T2_TIMER_ID);
    CkbContestResult r;
    r.mode = (int)s.sess.mode;
    r.diff = (int)s.sess.diff;
    r.score = s.sess.score;
    r.correct = s.sess.correct_count;
    r.wrong = s.sess.wrong_count;
    r.timeouts = s.sess.timeout_count;
    r.max_streak = s.sess.max_streak;
    r.stage_reached = s.sess.stage;
    r.end_reason = (int)s.sess.reason;
    s.new_best = (r.score > 0 && r.score > ContestBestScore(&s.store, r.mode));
    ContestStoreAdd(&s.store, &r);
    persist_now();
    s.sess_active = 0;
    s.paused = 0;
    s.has_result = 1;

    const wchar_t *why;
    switch (s.sess.reason) {
    case CTR_ALL_DONE:     why = L"題數答完"; break;
    case CTR_LEVELS_DONE:  why = L"三關全清"; break;
    case CTR_STAGE_FAILED: why = L"未過關（答對率不足 60%）"; break;
    case CTR_OUT_OF_LIVES: why = L"生命歸零"; break;
    default:               why = L"主動結束"; break;
    }
    wchar_t buf[512];
    swprintf(buf, 512,
             L"結束原因：%s\n"
             L"模式：%s　難度：%s\n\n"
             L"得分 %d%s\n"
             L"答對 %u ／ 答錯 %u（其中逾時 %u）\n"
             L"最高連對 %u　正確率 %d%%",
             why, t2_mode_names[r.mode], t2_diff_names[r.diff],
             s.sess.score, s.new_best ? L"（新模式最佳！）" : L"",
             s.sess.correct_count, s.sess.wrong_count, s.sess.timeout_count,
             s.sess.max_streak, CtmAccuracy(&s.sess));
    SetW(s.r_text, buf);
    rebuild_home_text();
    if (s.api) s.api->set_status(L"任務 2：比賽結束，已結算並存檔");
    show_sub(1); /* 結算 */
}

static void contest_answer(unsigned int choice)
{
    if (!s.sess_active || s.sess.status != CTS_RUNNING)
        return;
    unsigned int kw = s.sess.q.keyword_id;
    unsigned int c_before = s.sess.correct_count;
    CtmAnswer(&s.sess, choice);
    int good = s.sess.correct_count > c_before;
    if (s.sess.status == CTS_FINISHED) {
        contest_finished();
        return;
    }
    contest_show_question();
    wchar_t fb[160];
    if (good) {
        SetW(s.q_feedback, L"✓ 正確！");
    } else {
        swprintf(fb, 160, L"✗ 正確答案：%s", g_ckb_keywords[kw].word);
        SetW(s.q_feedback, fb);
    }
}

static void start_match(void)
{
    CtmConfig cfg;
    memset(&cfg, 0, sizeof cfg);
    cfg.mode = (CtmMode)s.mode_sel;
    cfg.diff = (CtmDifficulty)ComboCur(s.diff_combo, 1);
    if (cfg.mode == CTM_TIMED) {
        int n = ComboCur(s.cnt_combo, 1);
        cfg.question_count = n == 0 ? 5 : n == 1 ? 10 : 20;
    }
    RngSeed(&s.rng, (unsigned)GetTickCount());
    if (!CtmNew(&s.sess, &cfg, &s.rng, CKB_KEYWORD_COUNT)) {
        if (s.api) s.api->set_status(L"任務 2：無法開始比賽");
        return;
    }
    s.sess_active = 1;
    s.paused = 0;
    s.new_best = 0;
    SetTimer(s.page, T2_TIMER_ID, T2_TICK_MS, NULL);
    contest_show_question();
    home_show_zone();
    if (s.api) s.api->set_status(L"任務 2：比賽進行中");
}

/* ================= 分頁切換 ================= */

static void show_sub(int i)
{
    s.sub = i;
    for (int j = 0; j < NAV_COUNT; ++j)
        if (s.subs[j]) ShowWindow(s.subs[j], j == i ? SW_SHOWNOACTIVATE : SW_HIDE);
    switch (i) {
    case 0:
        rebuild_home_text();
        update_rules_text();
        home_show_zone();
        break;
    case 1:
        if (!s.has_result)
            SetW(s.r_text, L"目前沒有結算結果。\n請先從「首頁」開始一場比賽。");
        break;
    case 2: rebuild_hist_text(); break;
    case 3: rebuild_stats_text(); break;
    case 4: rebuild_badge_text(); break;
    }
    for (int j = 0; j < NAV_COUNT; ++j)
        if (s.nav[j]) InvalidateRect(s.nav[j], NULL, TRUE);
}

/* ================= 面板（容器）proc：主題化＋轉發命令 ================= */

static LRESULT CALLBACK PanelProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_ERASEBKGND: {
        RECT r;
        GetClientRect(h, &r);
        FillRect((HDC)w, &r, CkbShellBrush(BRUSH_BG));
        return 1;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
        return CkbShellThemeColor((HWND)l, (HDC)w);
    case WM_COMMAND:
        return SendMessageW(s.page, WM_COMMAND, w, l);
    }
    return DefWindowProcW(h, m, w, l);
}

/* ================= 頁面主 proc ================= */

static LRESULT CALLBACK PageProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_ERASEBKGND: {
        RECT r;
        GetClientRect(h, &r);
        FillRect((HDC)w, &r, CkbShellBrush(BRUSH_BG));
        return 1;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
        return CkbShellThemeColor((HWND)l, (HDC)w);

    case WM_DRAWITEM:
        {
            LPDRAWITEMSTRUCT di = (LPDRAWITEMSTRUCT)l;
            int idx = -1;
            for (int i = 0; i < NAV_COUNT; ++i)
                if ((int)di->CtlID == s_nav_ids[i]) { idx = i; break; }
            if (idx < 0)
                return 0;
            BOOL active = (idx == s.sub);
            HDC dc = di->hDC;
            FillRect(dc, &di->rcItem, active ? CkbShellBrush(BRUSH_ACTIVE)
                                             : CkbShellBrush(BRUSH_PANEL));
            HFONT old = (HFONT)SelectObject(dc, CkbShellFont(FONT_BODY));
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, active ? THEME_TEXT : THEME_MUTED);
            RECT tr = di->rcItem;
            DrawTextW(dc, s_subnav_names[idx], -1, &tr, DT_CENTER | DT_VCENTER);
            SelectObject(dc, old);
            return 0;
        }

    case WM_TIMER:
        if (w == T2_TIMER_ID) {
            if (s.sess_active && !s.paused && s.sess.status == CTS_RUNNING) {
                unsigned int to_before = s.sess.timeout_count;
                unsigned int kw = s.sess.q.keyword_id;
                CtmTick(&s.sess, T2_TICK_MS);
                int timed_out = s.sess.timeout_count != to_before;
                if (s.sess.status == CTS_FINISHED) {
                    contest_finished();
                } else if (timed_out) {
                    /* 逾時：服務層已自動換題，顯示新題＋逾時回饋 */
                    contest_show_question();
                    wchar_t fb[160];
                    swprintf(fb, 160, L"⏰ 逾時！正確答案：%s", g_ckb_keywords[kw].word);
                    SetW(s.q_feedback, fb);
                } else {
                    update_hud(); /* 只刷新倒數／得分，不動題面與回饋 */
                }
            }
            return 0;
        }
        return DefWindowProcW(h, m, w, l);

    case WM_COMMAND:
        {
            int id = LOWORD(w);
            int code = HIWORD(w);
            switch (id) {
            /* 分頁導覽 */
            case ID_T2_NAV_HOME:   show_sub(0); return 0;
            case ID_T2_NAV_RESULT: show_sub(1); return 0;
            case ID_T2_NAV_HIST:   show_sub(2); return 0;
            case ID_T2_NAV_STAT:   show_sub(3); return 0;
            case ID_T2_NAV_BADGE:  show_sub(4); return 0;

            /* 首頁：模式 */
            case ID_T2_M_TIMED:  s.mode_sel = 0; update_rules_text(); return 0;
            case ID_T2_M_STAGES: s.mode_sel = 1; update_rules_text(); return 0;
            case ID_T2_M_SURV:   s.mode_sel = 2; update_rules_text(); return 0;
            /* 首頁：賽前 */
            case ID_T2_DIFF:
                if (code == CBN_SELCHANGE) update_rules_text();
                return 0;
            case ID_T2_CNT:
                if (code == CBN_SELCHANGE) update_rules_text();
                return 0;
            case ID_T2_S_START: start_match(); return 0;

            /* 首頁：競賽 */
            case ID_T2_Q_OPT1: contest_answer(0); return 0;
            case ID_T2_Q_OPT2: contest_answer(1); return 0;
            case ID_T2_Q_OPT3: contest_answer(2); return 0;
            case ID_T2_Q_OPT4: contest_answer(3); return 0;
            case ID_T2_Q_PAUSE:
                if (s.sess_active && s.sess.status == CTS_RUNNING && !s.paused) {
                    CtmPause(&s.sess);
                    s.paused = 1;
                    KillTimer(h, T2_TIMER_ID);
                    SetW(s.p_text, L"已暫停 — 計時器停止。\n可繼續作答，或結束比賽並結算。");
                    home_show_zone();
                }
                return 0;
            case ID_T2_Q_END:
                if (s.sess_active) {
                    CtmFinishEarly(&s.sess);
                    contest_finished();
                }
                return 0;

            /* 首頁：暫停 */
            case ID_T2_P_RESUME:
                if (s.paused && s.sess.status == CTS_PAUSED) {
                    CtmResume(&s.sess);
                    s.paused = 0;
                    SetTimer(h, T2_TIMER_ID, T2_TICK_MS, NULL);
                    contest_show_question();
                    home_show_zone();
                }
                return 0;
            case ID_T2_P_END:
                if (s.sess_active) {
                    CtmFinishEarly(&s.sess);
                    contest_finished();
                }
                return 0;

            /* 結算 */
            case ID_T2_R_HOME: show_sub(0); return 0;
            case ID_T2_R_HIST: show_sub(2); return 0;
            case ID_T2_R_STAT: show_sub(3); return 0;
            }
            return 0;
        }

    case WM_DESTROY:
        KillTimer(h, T2_TIMER_ID);
        persist_now();
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

/* ================= 建立 / 毀滅 ================= */

static int s_page_class_registered = 0;
static int s_panel_class_registered = 0;

static void register_page_class(HINSTANCE hinst)
{
    if (s_page_class_registered) return;
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = PageProc;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = CkbShellBrush(BRUSH_BG);
    wc.lpszClassName = L"CkbPageTask2";
    RegisterClassExW(&wc);
    s_page_class_registered = 1;
}

static void register_panel_class(HINSTANCE hinst)
{
    if (s_panel_class_registered) return;
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = PanelProc;
    wc.hInstance = hinst;
    wc.hbrBackground = CkbShellBrush(BRUSH_BG);
    wc.lpszClassName = L"CkbT2Panel";
    RegisterClassExW(&wc);
    s_panel_class_registered = 1;
}

static HWND MakePanel(HWND page, HINSTANCE hinst)
{
    HWND p = CreateWindowExW(0, L"CkbT2Panel", L"",
                             WS_CHILD | WS_CLIPCHILDREN,
                             SUB_X, SUB_Y, SUB_W, SUB_H,
                             page, NULL, hinst, NULL);
    if (!p) return 0;
    ShowWindow(p, SW_HIDE);
    return p;
}

HWND PageTask2Create(HINSTANCE hinst, HWND parent, const RECT *rc, CkbShellApi *api)
{
    memset(&s, 0, sizeof(s));
    s.api = api;
    s.hinst = hinst;
    s.mode_sel = 0;
    s.sub = 0;

    register_page_class(hinst);
    HWND page = CreateWindowExW(0, L"CkbPageTask2", L"Task2",
                                WS_CHILD | WS_CLIPCHILDREN,
                                rc->left, rc->top,
                                rc->right - rc->left, rc->bottom - rc->top,
                                parent, NULL, hinst, NULL);
    if (!page) return 0;
    s.page = page;

    /* 載入既有紀錄 */
    {
        wchar_t dir[MAX_PATH];
        if (CkbGetUserDataPath(dir, MAX_PATH))
            s.store_loaded = ContestStoreLoad(&s.store, dir);
    }

    /* 分頁導覽（5 格） */
    for (int i = 0; i < NAV_COUNT; ++i)
        s.nav[i] = CkbShellMakeButton(page, s_subnav_names[i], BS_OWNERDRAW,
                                       SUB_X + i * 168, 16, 164, 40,
                                       s_nav_ids[i]);

    /* 面板（5） */
    register_panel_class(hinst);
    for (int i = 0; i < NAV_COUNT; ++i)
        s.subs[i] = MakePanel(page, hinst);

    /* ---- P0 首頁：賽前設定群組 ---- */
    s.home_text = CkbShellMakeStaticML(s.subs[0], L"", 12, 12, 814, 64, 0, FONT_BODY);
    s.m_btn[0] = CkbShellMakeButton(s.subs[0], L"限時挑戰", 0, 12, 88, 140, 44, ID_T2_M_TIMED);
    s.m_btn[1] = CkbShellMakeButton(s.subs[0], L"闖關", 0, 164, 88, 140, 44, ID_T2_M_STAGES);
    s.m_btn[2] = CkbShellMakeButton(s.subs[0], L"生存", 0, 316, 88, 140, 44, ID_T2_M_SURV);
    s.diff_combo = CreateWindowExW(0, L"COMBOBOX", L"",
                                   WS_CHILD | WS_CLIPCHILDREN | WS_TABSTOP |
                                   CBS_DROPDOWNLIST | CBS_HASSTRINGS,
                                   470, 96, 130, 200, s.subs[0],
                                   (HMENU)(INT_PTR)ID_T2_DIFF, hinst, NULL);
    {
        const wchar_t *df[3] = { L"簡單", L"普通", L"困難" };
        for (int i = 0; i < 3; ++i)
            SendMessageW(s.diff_combo, CB_ADDSTRING, 0, (LPARAM)df[i]);
        SendMessageW(s.diff_combo, CB_SETCURSEL, 1, 0);
    }
    s.cnt_combo = CreateWindowExW(0, L"COMBOBOX", L"",
                                   WS_CHILD | WS_CLIPCHILDREN | WS_TABSTOP |
                                   CBS_DROPDOWNLIST | CBS_HASSTRINGS,
                                   612, 96, 130, 200, s.subs[0],
                                   (HMENU)(INT_PTR)ID_T2_CNT, hinst, NULL);
    {
        const wchar_t *ct[3] = { L"5 題", L"10 題", L"20 題" };
        for (int i = 0; i < 3; ++i)
            SendMessageW(s.cnt_combo, CB_ADDSTRING, 0, (LPARAM)ct[i]);
        SendMessageW(s.cnt_combo, CB_SETCURSEL, 1, 0);
    }
    s.m_info = CkbShellMakeStaticML(s.subs[0], L"", 12, 144, 814, 44, 0, FONT_SMALL);
    s.s_start = CkbShellMakeButton(s.subs[0], L"開始比賽", 0, 12, 200, 220, 52, ID_T2_S_START);

    /* ---- P0 首頁：競賽群組 ---- */
    s.q_timer = CkbShellMakeStatic(s.subs[0], L"", 12, 284, 260, 30, 0, FONT_BODY);
    s.q_status = CkbShellMakeStatic(s.subs[0], L"", 284, 284, 540, 30, 0, FONT_SMALL);
    s.q_prompt = CkbShellMakeStaticML(s.subs[0], L"", 12, 322, 600, 96, 0, FONT_BODY);
    s.q_opt[0] = CkbShellMakeButton(s.subs[0], L"", 0, 12, 428, 396, 44, ID_T2_Q_OPT1);
    s.q_opt[1] = CkbShellMakeButton(s.subs[0], L"", 0, 420, 428, 396, 44, ID_T2_Q_OPT2);
    s.q_opt[2] = CkbShellMakeButton(s.subs[0], L"", 0, 12, 480, 396, 44, ID_T2_Q_OPT3);
    s.q_opt[3] = CkbShellMakeButton(s.subs[0], L"", 0, 420, 480, 396, 44, ID_T2_Q_OPT4);
    s.q_feedback = CkbShellMakeStatic(s.subs[0], L"", 12, 534, 600, 30, 0, FONT_BODY);
    s.q_pause = CkbShellMakeButton(s.subs[0], L"暫停", 0, 624, 428, 180, 44, ID_T2_Q_PAUSE);
    s.q_end = CkbShellMakeButton(s.subs[0], L"結束比賽", 0, 624, 480, 180, 44, ID_T2_Q_END);

    /* ---- P0 首頁：暫停群組 ---- */
    s.p_text = CkbShellMakeStaticML(s.subs[0], L"", 12, 322, 600, 96, 0, FONT_BODY);
    s.p_resume = CkbShellMakeButton(s.subs[0], L"繼續作答", 0, 12, 428, 220, 52, ID_T2_P_RESUME);
    s.p_end = CkbShellMakeButton(s.subs[0], L"結束比賽", 0, 252, 428, 220, 52, ID_T2_P_END);

    /* ---- P1 結算 ---- */
    s.r_text = CkbShellMakeStaticML(s.subs[1], L"", 12, 24, 814, 240, 0, FONT_BODY);
    s.r_home = CkbShellMakeButton(s.subs[1], L"回首頁", 0, 12, 300, 180, 52, ID_T2_R_HOME);
    s.r_hist = CkbShellMakeButton(s.subs[1], L"看歷史紀錄", 0, 212, 300, 180, 52, ID_T2_R_HIST);
    s.r_stat = CkbShellMakeButton(s.subs[1], L"看統計圖表", 0, 412, 300, 180, 52, ID_T2_R_STAT);

    /* ---- P2 歷史 / P3 統計 / P4 成就 ---- */
    s.h_text = CkbShellMakeStaticML(s.subs[2], L"", 12, 12, 814, 520, 0, FONT_SMALL);
    s.t_text = CkbShellMakeStaticML(s.subs[3], L"", 12, 12, 814, 520, 0, FONT_SMALL);
    s.b_text = CkbShellMakeStaticML(s.subs[4], L"", 12, 12, 814, 520, 0, FONT_SMALL);

    update_rules_text();
    show_sub(0);
    return page;
}

void PageTask2Destroy(HWND page)
{
    (void)page;
    KillTimer(s.page, T2_TIMER_ID);
    persist_now();
}
