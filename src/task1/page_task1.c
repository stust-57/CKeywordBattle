/*
 * 任務 1：學習與練習（M1 完整離線模組）。
 * 子頁面：學習首頁、字典、學習卡、測驗（四選一）、錯題本、進度。
 * 全部操作於 GUI 內完成；進度與錯題持久化於 %LOCALAPPDATA%\CKeywordBattle。
 * 題型與判定邏輯由 services/quiz_service 提供（可單元測試、任務 2 共用）。
 */
#include "page_task1.h"
#include "../ui/ui_shell.h"
#include "../domain/domain.h"
#include "../services/quiz_service.h"
#include "../services/progress_store.h"
#include "../services/path_service.h"

#include <string.h>
#include <wchar.h>
#include <wctype.h>

/* ---- 控制項 ID ---- */
#define ID_SUBNAV_HOME    4001
#define ID_SUBNAV_DICT    4002
#define ID_SUBNAV_CARD    4003
#define ID_SUBNAV_QUIZ    4004
#define ID_SUBNAV_WRONG   4005
#define ID_SUBNAV_PROG    4006

#define ID_SEARCH         4100
#define ID_LIST           4101
#define ID_DETAIL         4102

#define ID_CARD_WORD      4110
#define ID_CARD_INFO      4111
#define ID_CARD_IDX       4112
#define ID_CARD_REVEAL    4113
#define ID_CARD_NEXT      4114

#define ID_Q_COUNT        4120
#define ID_Q_START        4122

#define ID_Q_PROMPT       4130
#define ID_Q_OPT1         4131
#define ID_Q_OPT2         4132
#define ID_Q_OPT3         4133
#define ID_Q_OPT4         4134
#define ID_Q_FEEDBACK     4137
#define ID_Q_NEXT         4138

#define ID_Q_RESULT       4140
#define ID_Q_BACKSETUP    4141

#define ID_WRONG_TEXT     4150
#define ID_WRONG_REVIEW   4151
#define ID_WRONG_CLEAR    4152

#define ID_PROG_TEXT      4160
#define ID_PROG_RESET     4161

/* 子頁面板（相對頁面客戶區） */
#define SUB_X  16
#define SUB_Y  68
#define SUB_W  838
#define SUB_H  572

/* ---- 模組狀態（單一頁面實例） ---- */
typedef struct {
    HWND page;
    CkbShellApi *api;
    HINSTANCE hinst;

    HWND nav[6];             /* 子頁導覽按鈕 */
    HWND subs[6];
    int sub;

    HWND home_text;
    HWND search, list, detail;
    int list_map[CKB_KEYWORD_COUNT];
    int list_n;

    HWND card_word, card_info, card_idx;
    int card_i;
    int card_shown;

    HWND q_count, q_start;
    HWND q_prompt, q_opt[4], q_feedback, q_next;
    HWND q_result, q_back;
    int quiz_phase;         /* 0 設定、1 答題、2 結果 */
    int q_total;
    int q_index, q_correct;
    QuizQ q;
    int q_answered;
    int pool[CKB_KEYWORD_COUNT];
    int pool_n;
    RngState rng;

    HWND wrong_text, wrong_review, wrong_clear;
    HWND prog_text, prog_reset;

    Task1Progress prog;
    int prog_loaded;
} T1;

static T1 s;

static const wchar_t *const s_subnav_names[6] = {
    L"首頁", L"字典", L"學習卡", L"測驗", L"錯題本", L"進度"
};

/* ================= 小工具 ================= */

static void SetW(HWND h, const wchar_t *t)
{
    if (h) SetWindowTextW(h, t);
}

static void ShowCtrls(const HWND *hs, int n, int code)
{
    for (int i = 0; i < n; ++i)
        if (hs[i]) ShowWindow(hs[i], code);
}

static void persist_now(void)
{
    if (!s.prog_loaded) return;
    wchar_t dir[MAX_PATH];
    if (CkbGetUserDataPath(dir, MAX_PATH))
        ProgressSave(&s.prog, dir);
}

/* ================= 文字重建 ================= */

static void rebuild_home_text(void)
{
    if (!s.home_text) return;
    wchar_t buf[512];
    int pct = s.prog.answered > 0 ? (s.prog.correct * 100) / s.prog.answered : 0;
    swprintf(buf, 512,
        L"關鍵字題庫：44 筆（C11 標準）\n"
        L"測驗場數：%d　｜　最佳單場得分：%d\n"
        L"累計作答：%d 題　答對：%d 題（正確率 %d%%）\n"
        L"錯題本：%d 筆待複習\n\n"
        L"上方導覽可切換：字典／學習卡／測驗／錯題本／進度",
        s.prog.quizzes, s.prog.best_score,
        s.prog.answered, s.prog.correct, pct, s.prog.wrong_count);
    SetW(s.home_text, buf);
}

static void rebuild_wrong_text(void)
{
    if (!s.wrong_text) return;
    wchar_t buf[2048];
    if (s.prog.wrong_count == 0) {
        wcscpy_s(buf, 2048, L"目前沒有錯題。\n完成測驗後答錯的關鍵字會自動收錄在這裡。");
    } else {
        buf[0] = 0;
        int shown = 0;
        for (int i = 0; i < s.prog.wrong_count; ++i) {
            if (shown >= 14) {
                swprintf_s(buf + wcslen(buf), 2048 - wcslen(buf),
                           L"…（共 %d 筆）\n", s.prog.wrong_count);
                break;
            }
            const CkbKeyword *k = &g_ckb_keywords[s.prog.wrong_ids[i]];
            wchar_t line[512];
            swprintf(line, 512, L"%s — %s（%s）\n", k->word, k->meaning, k->category);
            if (wcslen(buf) + wcslen(line) >= 2048) break;
            wcscat_s(buf, 2048, line);
            shown++;
        }
    }
    SetW(s.wrong_text, buf);
}

static void rebuild_progress_text(void)
{
    if (!s.prog_text) return;
    wchar_t buf[512];
    wchar_t dir[MAX_PATH];
    int pct = s.prog.answered > 0 ? (s.prog.correct * 100) / s.prog.answered : 0;
    CkbGetUserDataPath(dir, MAX_PATH);
    swprintf(buf, 512,
        L"schema version：1（版本化資料檔 task1_progress.dat）\n"
        L"檔案位置：%s\n"
        L"（依產品規則，資料放使用者 AppData，不寫入安裝目錄）\n\n"
        L"測驗場數：%d\n"
        L"最佳單場得分：%d\n"
        L"累計作答：%d 題　答對：%d 題　正確率：%d%%\n"
        L"錯題集合：%d 筆",
        dir, s.prog.quizzes, s.prog.best_score,
        s.prog.answered, s.prog.correct, pct, s.prog.wrong_count);
    SetW(s.prog_text, buf);
}

/* ================= 字典 ================= */

static int kw_match(const CkbKeyword *k, const wchar_t *filter)
{
    if (!filter || !filter[0]) return 1;  /* 空搜尋＝顯示全部 */
    if (wcsstr(k->meaning, filter)) return 1;
    if (wcsstr(k->category, filter)) return 1;
    /* 關鍵字：大小寫不敏感的「開頭比對」（搜 "def" 找到 default） */
    size_t a = 0, b = 0;
    while (filter[b]) {
        wchar_t x = iswlower(k->word[a]) ? towupper(k->word[a]) : k->word[a];
        wchar_t y = iswlower(filter[b]) ? towupper(filter[b]) : filter[b];
        if (x != y) return 0;
        ++a; ++b;
    }
    return 1;
}

static void dict_rebuild_list(void)
{
    wchar_t filter[64];
    GetWindowTextW(s.search, filter, 64);

    s.list_n = 0;
    for (int i = 0; i < CKB_KEYWORD_COUNT; ++i) {
        if (kw_match(&g_ckb_keywords[i], filter))
            s.list_map[s.list_n++] = i;
    }

    SendMessageW(s.list, LB_RESETCONTENT, 0, 0); /* 清空 */
    for (int i = 0; i < s.list_n; ++i)
        SendMessageW(s.list, LB_ADDSTRING, 0,
                     (LPARAM)g_ckb_keywords[s.list_map[i]].word);
    if (s.list_n > 0)
        SendMessageW(s.list, LB_SETCURSEL, 0, 0);

    if (s.list_n == 0)
        SetW(s.detail, L"沒有符合的關鍵字。");
}

static void dict_update_detail(void)
{
    int sel = (int)SendMessageW(s.list, LB_GETCURSEL, 0, 0);
    if (sel < 0 || sel >= s.list_n) return;
    const CkbKeyword *k = &g_ckb_keywords[s.list_map[sel]];
    wchar_t buf[1024];
    swprintf(buf, 1024,
             L"關鍵字：%s\n\n分類：%s\n\n功能說明：%s\n\n程式範例：%s",
             k->word, k->category, k->meaning, k->example);
    SetW(s.detail, buf);
}

/* ================= 學習卡 ================= */

static void card_show(void)
{
    s.card_shown = 0;
    const CkbKeyword *k = &g_ckb_keywords[s.card_i];
    SetW(s.card_word, k->word);
    SetW(s.card_info, L"按「翻開答案」查看分類、說明與程式範例。");
    wchar_t idx[32];
    swprintf(idx, 32, L"%d / %d", s.card_i + 1, CKB_KEYWORD_COUNT);
    SetW(s.card_idx, idx);
}

static void card_reveal(void)
{
    s.card_shown = 1;
    const CkbKeyword *k = &g_ckb_keywords[s.card_i];
    wchar_t buf[1024];
    swprintf(buf, 1024, L"分類：%s\n\n說明：%s\n\n範例：%s",
             k->category, k->meaning, k->example);
    SetW(s.card_info, buf);
}

static void card_next(void)
{
    RngSeed(&s.rng, (unsigned)GetTickCount());
    s.card_i = RngNext(&s.rng) % CKB_KEYWORD_COUNT;
    card_show();
}

/* ================= 測驗流程 ================= */

static int QuizCountValue(HWND combo)
{
    int i = (int)SendMessageW(combo, CB_GETCURSEL, 0, 0);
    switch (i) { case 0: return 5; case 1: return 10; case 2: return 20; default: return 10; }
}

static void quiz_show_groups(void)
{
    /* 題型已砍至只剩四選一：選項按鈕不再需要依題型切換顯隱，
       改回純頁面級群組管理（答題頁＝題幹＋選項＋回饋＋下一題） */
    HWND setup[2] = { s.q_count, s.q_start };
    HWND qgrp[7] = { s.q_prompt, s.q_opt[0], s.q_opt[1], s.q_opt[2], s.q_opt[3],
                    s.q_feedback, s.q_next };
    HWND rgrp[2] = { s.q_result, s.q_back };
    ShowCtrls(setup, 2, s.quiz_phase == 0 ? SW_SHOW : SW_HIDE);
    ShowCtrls(qgrp, 7, s.quiz_phase == 1 ? SW_SHOW : SW_HIDE);
    ShowCtrls(rgrp, 2, s.quiz_phase == 2 ? SW_SHOW : SW_HIDE);
}

static void quiz_show_question(void)
{
    int target = s.pool[RngNext(&s.rng) % s.pool_n];

    QuizMakeChoice(&s.q, target, CKB_KEYWORD_COUNT, &s.rng);
    s.q_answered = 0;

    const CkbKeyword *k = &g_ckb_keywords[s.q.keyword_id];
    wchar_t buf[512];
    swprintf(buf, 512, L"第 %d / %d 題（四選一）\n\n【%s】%s\n\n選出對應的 C 關鍵字：",
             s.q_index + 1, s.q_total, k->category, k->meaning);
    for (int i = 0; i < 4; ++i)
        SetW(s.q_opt[i], g_ckb_keywords[s.q.options[i]].word);
    for (int i = 0; i < 4; ++i)
        EnableWindow(s.q_opt[i], TRUE);
    SetW(s.q_prompt, buf);
    SetW(s.q_feedback, L"");
    SetW(s.q_next, s.q_index + 1 >= s.q_total ? L"完成測驗" : L"下一題 →");
    EnableWindow(s.q_next, FALSE);
}

static void quiz_submit_answer(int correct, int wrong_id)
{
    if (s.q_answered) return;
    s.q_answered = 1;

    if (correct) {
        s.q_correct++;
        SetW(s.q_feedback, L"✓ 正確！");
    } else {
        ProgressAddWrong(&s.prog, wrong_id);
        wchar_t buf[256];
        swprintf(buf, 256, L"✗ 正確答案：%s", g_ckb_keywords[wrong_id].word);
        SetW(s.q_feedback, buf);
    }
    for (int i = 0; i < 4; ++i) EnableWindow(s.q_opt[i], FALSE);
    EnableWindow(s.q_next, TRUE);
}

static void quiz_answer_choice(unsigned int chosen)
{
    if (s.q.type != QT_CHOICE) return;
    quiz_submit_answer(QuizCheckChoice(&s.q, chosen) ? 1 : 0, s.q.keyword_id);
}

static void quiz_next(void)
{
    if (!s.q_answered) return;
    s.q_index++;
    if (s.q_index >= s.q_total) {
        int score = QuizScore(s.q_correct);
        ProgressOnQuizDone(&s.prog, score, s.q_total, s.q_correct);
        persist_now();
        wchar_t buf[384];
        swprintf(buf, 384,
                 L"測驗完成！\n\n"
                 L"總題數：%d\n答對：%d\n本場得分：%d / %d\n"
                 L"最佳單場得分：%d%s\n\n"
                 L"答錯的關鍵字已收錄到「錯題本」，可去複習。",
                 s.q_total, s.q_correct, score, s.q_total * 100,
                 s.prog.best_score,
                 score >= s.prog.best_score && s.q_correct > 0 ? L"（新紀錄）" : L"");
        SetW(s.q_result, buf);
        s.quiz_phase = 2;
        rebuild_home_text();
        rebuild_wrong_text();
        rebuild_progress_text();
    } else {
        quiz_show_question();
    }
    quiz_show_groups();
}

static void quiz_start(int pool_from_wrong)
{
    s.pool_n = 0;
    if (pool_from_wrong) {
        for (int i = 0; i < s.prog.wrong_count; ++i)
            s.pool[s.pool_n++] = s.prog.wrong_ids[i];
    } else {
        for (int i = 0; i < CKB_KEYWORD_COUNT; ++i)
            s.pool[s.pool_n++] = i;
    }
    if (s.pool_n == 0) return;

    s.q_total = QuizCountValue((HWND)s.q_count);
    s.q_index = 0;
    s.q_correct = 0;
    RngSeed(&s.rng, (unsigned)GetTickCount());
    s.quiz_phase = 1;
    quiz_show_question();
    quiz_show_groups();
}

/* ================= 子頁切換 ================= */

static void show_sub(int i)
{
    s.sub = i;
    for (int j = 0; j < 6; ++j)
        if (s.subs[j]) ShowWindow(s.subs[j], j == i ? SW_SHOWNOACTIVATE : SW_HIDE);
    switch (i) {
    case 0: rebuild_home_text(); break;
    case 1: dict_rebuild_list(); break;
    case 2: card_show(); break;
    case 4: rebuild_wrong_text(); break;
    case 5: rebuild_progress_text(); break;
    }
    /* 子頁導覽高亮 */
    for (int j = 0; j < 6; ++j)
        if (s.nav[j]) InvalidateRect(s.nav[j], NULL, TRUE);
}

/* ================= 面板（容器）proc：主題化 + 轉發命令 ================= */

static LRESULT CALLBACK PanelProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_ERASEBKGND: {
        RECT r; GetClientRect(h, &r);
        FillRect((HDC)w, &r, CkbShellBrush(BRUSH_BG));
        return 1;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
    case WM_CTLCOLORLISTBOX:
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
        RECT r; GetClientRect(h, &r);
        FillRect((HDC)w, &r, CkbShellBrush(BRUSH_BG));
        return 1;
    }
    case WM_CTLCOLORSTATIC:
        return CkbShellThemeColor((HWND)l, (HDC)w);

    case WM_DRAWITEM:
        {
            LPDRAWITEMSTRUCT di = (LPDRAWITEMSTRUCT)l;
            int idx = (int)di->CtlID - ID_SUBNAV_HOME;
            if (idx < 0 || idx > 5) return 0;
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

    case WM_COMMAND:
        {
            int id = LOWORD(w);
            int code = HIWORD(w);
            switch (id) {
            /* 子頁導覽 */
            case ID_SUBNAV_HOME:  show_sub(0); return 0;
            case ID_SUBNAV_DICT:  show_sub(1); return 0;
            case ID_SUBNAV_CARD:  show_sub(2); return 0;
            case ID_SUBNAV_QUIZ:  show_sub(3); return 0;
            case ID_SUBNAV_WRONG: show_sub(4); return 0;
            case ID_SUBNAV_PROG:  show_sub(5); return 0;

            /* 字典 */
            case ID_SEARCH:
                if (code == EN_CHANGE) dict_rebuild_list();
                return 0;
            case ID_LIST:
                if (code == LBN_SELCHANGE) dict_update_detail();
                return 0;

            /* 學習卡 */
            case ID_CARD_REVEAL: card_reveal(); return 0;
            case ID_CARD_NEXT:   card_next();   return 0;

            /* 測驗：設定 */
            case ID_Q_START: quiz_start(0); return 0;

            /* 測驗：答題 */
            case ID_Q_OPT1: quiz_answer_choice(0); return 0;
            case ID_Q_OPT2: quiz_answer_choice(1); return 0;
            case ID_Q_OPT3: quiz_answer_choice(2); return 0;
            case ID_Q_OPT4: quiz_answer_choice(3); return 0;
            case ID_Q_NEXT: quiz_next(); return 0;

            /* 測驗：結果 */
            case ID_Q_BACKSETUP:
                s.quiz_phase = 0;
                quiz_show_groups();
                return 0;

            /* 錯題本 */
            case ID_WRONG_REVIEW:
                if (s.prog.wrong_count > 0) {
                    show_sub(3);
                    quiz_start(1);
                }
                return 0;
            case ID_WRONG_CLEAR:
                if (MessageBoxW(h, L"確定清空錯題本？（統計數字不會被清除）",
                                L"清空錯題本", MB_OKCANCEL | MB_ICONQUESTION) == IDOK) {
                    s.prog.wrong_count = 0;
                    persist_now();
                    rebuild_wrong_text();
                    rebuild_home_text();
                    rebuild_progress_text();
                }
                return 0;

            /* 進度 */
            case ID_PROG_RESET:
                if (MessageBoxW(h, L"確定重設全部進度與錯題本？此動作無法復原。",
                                L"重設進度", MB_OKCANCEL | MB_ICONWARNING) == IDOK) {
                    ProgressReset(&s.prog);
                    persist_now();
                    rebuild_home_text();
                    rebuild_wrong_text();
                    rebuild_progress_text();
                }
                return 0;
            }
            return 0;
        }

    case WM_DESTROY:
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
    wc.lpszClassName = L"CkbPageTask1";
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
    wc.lpszClassName = L"CkbT1Panel";
    RegisterClassExW(&wc);
    s_panel_class_registered = 1;
}

static HWND MakePanel(HWND page, HINSTANCE hinst)
{
    HWND p = CreateWindowExW(0, L"CkbT1Panel", L"",
                             WS_CHILD | WS_CLIPCHILDREN,
                             SUB_X, SUB_Y, SUB_W, SUB_H,
                             page, NULL, hinst, NULL);
    if (!p) return 0;
    ShowWindow(p, SW_HIDE);
    return p;
}

HWND PageTask1Create(HINSTANCE hinst, HWND parent, const RECT *rc, CkbShellApi *api)
{
    memset(&s, 0, sizeof(s));
    s.api = api;
    s.hinst = hinst;

    register_page_class(hinst);
    HWND page = CreateWindowExW(0, L"CkbPageTask1", L"Task1",
                                WS_CHILD | WS_CLIPCHILDREN,
                                rc->left, rc->top,
                                rc->right - rc->left, rc->bottom - rc->top,
                                parent, NULL, hinst, NULL);
    if (!page) return 0;
    s.page = page;

    /* 載入既有進度 */
    {
        wchar_t dir[MAX_PATH];
        if (CkbGetUserDataPath(dir, MAX_PATH))
            s.prog_loaded = ProgressLoad(&s.prog, dir);
    }

    /* 子頁導覽 */
    for (int i = 0; i < 6; ++i)
        s.nav[i] = CkbShellMakeButton(page, s_subnav_names[i], BS_OWNERDRAW,
                                       SUB_X + i * 140, 16, 132, 40,
                                       ID_SUBNAV_HOME + i);

    /* 面板 */
    register_panel_class(hinst);
    for (int i = 0; i < 6; ++i)
        s.subs[i] = MakePanel(page, hinst);

    /* P0 首頁 */
    s.home_text = CkbShellMakeStaticML(s.subs[0], L"", 12, 24, 760, 300, 0, FONT_BODY);

    /* P1 字典 */
    s.search = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                               12, 8, 300, 28, s.subs[1], (HMENU)(INT_PTR)ID_SEARCH,
                               hinst, NULL);
    SendMessageW(s.search, WM_SETFONT, (WPARAM)CkbShellFont(FONT_SMALL), TRUE);
    s.list = CreateWindowExW(0, L"LISTBOX", L"",
                              WS_CHILD | WS_VISIBLE | LBS_NOTIFY | LBS_HASSTRINGS |
                              WS_VSCROLL | WS_BORDER,
                              12, 44, 260, 480, s.subs[1], (HMENU)(INT_PTR)ID_LIST,
                              hinst, NULL);
    SendMessageW(s.list, WM_SETFONT, (WPARAM)CkbShellFont(FONT_BODY), TRUE);
    s.detail = CkbShellMakeStaticML(s.subs[1], L"", 290, 44, 530, 480, 0, FONT_SMALL);
    dict_rebuild_list();
    dict_update_detail();

    /* P2 學習卡 */
    s.card_word = CkbShellMakeStatic(s.subs[2], L"", 12, 12, 540, 60, 0, FONT_TITLE);
    s.card_info = CkbShellMakeStaticML(s.subs[2], L"", 12, 84, 540, 200, 0, FONT_SMALL);
    s.card_idx  = CkbShellMakeStatic(s.subs[2], L"", 12, 292, 540, 24, 0, FONT_SMALL);
    CkbShellMakeButton(s.subs[2], L"翻開答案", 0, 580, 12, 240, 44, ID_CARD_REVEAL);
    CkbShellMakeButton(s.subs[2], L"下一張", 0, 580, 64, 240, 44, ID_CARD_NEXT);
    card_next();

    /* P3 測驗 */
    s.q_count = CreateWindowExW(0, L"COMBOBOX", L"",
                                WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_TABSTOP,
                                12, 8, 130, 200, s.subs[3], (HMENU)(INT_PTR)ID_Q_COUNT,
                                hinst, NULL);
    {
        const wchar_t *cnt[3] = { L"5 題", L"10 題", L"20 題" };
        for (int i = 0; i < 3; ++i)
            SendMessageW(s.q_count, CB_ADDSTRING, 0, (LPARAM)cnt[i]);
        SendMessageW(s.q_count, CB_SETCURSEL, 1, 0);
    }
    s.q_start = CkbShellMakeButton(s.subs[3], L"開始測驗", 0, 160, 8, 180, 40, ID_Q_START);

    s.q_prompt = CkbShellMakeStaticML(s.subs[3], L"", 12, 60, 800, 120, 0, FONT_BODY);
    s.q_opt[0] = CkbShellMakeButton(s.subs[3], L"", 0, 12, 190, 394, 42, ID_Q_OPT1);
    s.q_opt[1] = CkbShellMakeButton(s.subs[3], L"", 0, 418, 190, 400, 42, ID_Q_OPT2);
    s.q_opt[2] = CkbShellMakeButton(s.subs[3], L"", 0, 12, 240, 394, 42, ID_Q_OPT3);
    s.q_opt[3] = CkbShellMakeButton(s.subs[3], L"", 0, 418, 240, 400, 42, ID_Q_OPT4);
    s.q_feedback = CkbShellMakeStatic(s.subs[3], L"", 12, 286, 800, 32, 0, FONT_BODY);
    s.q_next = CkbShellMakeButton(s.subs[3], L"下一題 →", 0, 620, 320, 200, 44, ID_Q_NEXT);
    EnableWindow(s.q_next, FALSE);

    s.q_result = CkbShellMakeStaticML(s.subs[3], L"", 12, 60, 800, 220, 0, FONT_BODY);
    s.q_back = CkbShellMakeButton(s.subs[3], L"回測驗設定", 0, 12, 300, 240, 44, ID_Q_BACKSETUP);
    quiz_show_groups();

    /* P4 錯題本 */
    s.wrong_text = CkbShellMakeStaticML(s.subs[4], L"", 12, 12, 800, 400, 0, FONT_SMALL);
    s.wrong_review = CkbShellMakeButton(s.subs[4], L"複習錯題", 0, 12, 430, 240, 44, ID_WRONG_REVIEW);
    s.wrong_clear = CkbShellMakeButton(s.subs[4], L"清空錯題本", 0, 264, 430, 180, 44, ID_WRONG_CLEAR);
    rebuild_wrong_text();

    /* P5 進度 */
    s.prog_text = CkbShellMakeStaticML(s.subs[5], L"", 12, 12, 800, 380, 0, FONT_SMALL);
    s.prog_reset = CkbShellMakeButton(s.subs[5], L"重設全部進度", 0, 12, 404, 240, 44, ID_PROG_RESET);
    rebuild_progress_text();

    rebuild_home_text();
    show_sub(0);
    return page;
}

void PageTask1Destroy(HWND page)
{
    (void)page;
    persist_now();
}
