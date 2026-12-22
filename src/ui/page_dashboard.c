#include "page_dashboard.h"
#include "../domain/domain.h"
#include "../services/path_service.h"

#include <string.h>
#include <wchar.h>

/* Dashboard 頁內控制項 ID（頁面為其父視窗，WM_COMMAND 落在本頁 WndProc）。 */
#define ID_CARD_TASK1  3001
#define ID_CARD_TASK2  3002
#define ID_CARD_TASK3  3003

static CkbShellApi *s_api;

/* 三張模組入口卡片（M0：只負責導航到對應頁面；功能於 M1/M2/M3 展開）。 */
static const struct {
    int id;
    const wchar_t *title;
    const wchar_t *sub;
    int page;
} s_cards[3] = {
    { ID_CARD_TASK1, L"任務 1 · 學習與練習",
      L"離線字典、學習卡、四選一測驗、錯題與進度（M1）", PAGE_TASK1 },
    { ID_CARD_TASK2, L"任務 2 · 個人競賽",
      L"限時、闖關、生存、暫停結算、最佳紀錄與成就（M2）", PAGE_TASK2 },
    { ID_CARD_TASK3, L"任務 3 · 多人 PK",
      L"建立/加入房間、即時答題、觀戰、排行榜、斷線重連（M3）", PAGE_TASK3 },
};

/* 卡片座標（相對於頁面客戶區；rc 僅提供頁面寬度）。 */
static void card_rects(const RECT *rc, RECT out[3])
{
    int w = rc->right - rc->left;
    int gap = 18;
    int cw = (w - 72 - 2 * gap) / 3;
    int top = 132;
    int ch = 168;
    for (int i = 0; i < 3; ++i) {
        out[i].left   = 36 + i * (cw + gap);
        out[i].top    = top;
        out[i].right  = out[i].left + cw;
        out[i].bottom = top + ch;
    }
}

static void draw_card(LPDRAWITEMSTRUCT di)
{
    int idx = -1;
    for (int i = 0; i < 3; ++i)
        if ((UINT)s_cards[i].id == di->CtlID) { idx = i; break; }
    if (idx < 0) return;

    HDC dc = di->hDC;
    RECT r = di->rcItem;
    FillRect(dc, &r, CkbShellBrush(BRUSH_PANEL));

    /* 頂端彩色指示條 */
    RECT bar = r; bar.bottom = r.top + 4;
    FillRect(dc, &bar, CkbShellBrush(BRUSH_ACCENT));

    /* 標題 */
    HFONT old = (HFONT)SelectObject(dc, CkbShellFont(FONT_BODY));
    SetBkMode(dc, TRANSPARENT);
    RECT tr = r; tr.left += 18; tr.top += 16; tr.right -= 14; tr.bottom = tr.top + 34;
    SetTextColor(dc, THEME_TEXT);
    DrawTextW(dc, s_cards[idx].title, -1, &tr, DT_LEFT | DT_TOP | DT_SINGLELINE);

    /* 副標（換行） */
    SelectObject(dc, CkbShellFont(FONT_SMALL));
    RECT sr = r; sr.left += 18; sr.top += 58; sr.right -= 14; sr.bottom -= 14;
    SetTextColor(dc, THEME_MUTED);
    DrawTextW(dc, s_cards[idx].sub, -1, &sr, DT_LEFT | DT_TOP | DT_WORDBREAK);

    /* 「進入」提示 */
    RECT er = r; er.left += 18; er.top = r.bottom - 34; er.right -= 14; er.bottom = r.bottom - 12;
    SetTextColor(dc, THEME_ACCENT);
    DrawTextW(dc, L"進入模組 →", -1, &er, DT_LEFT | DT_TOP | DT_SINGLELINE);

    SelectObject(dc, old);
}

static void build_status_block(HWND page, CkbShellApi *api)
{
    wchar_t data_dir[MAX_PATH];
    wchar_t text[512];
    CkbGetUserDataPath(data_dir, MAX_PATH);

    int y = 330;
    CkbShellMakeStatic(page, L"共用狀態", 36, y, 400, 30, 0, FONT_BODY); y += 40;
    CkbShellMakeStatic(page, L"共用題庫：44 個 C11 關鍵字（domain 共用資源）",
                       36, y, 700, 26, 0, FONT_SMALL); y += 30;
    swprintf(text, 512, L"本機資料：%s\\（使用者 AppData，非安裝目錄）", data_dir);
    CkbShellMakeStatic(page, text, 36, y, 820, 26, 0, FONT_SMALL); y += 30;
    CkbShellMakeStatic(page, L"任務 1、2：離線可用　｜　任務 3：需網路與遠端 MQTT 遊戲服務",
                       36, y, 820, 26, 0, FONT_SMALL); y += 30;
    CkbShellMakeStatic(page, L"單一 App Shell：三個模組皆在此主視窗內切換，無第二個遊戲 EXE",
                       36, y, 820, 26, 0, FONT_SMALL);

    (void)api;
}

static LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_ERASEBKGND: {
        RECT r; GetClientRect(h, &r);
        FillRect((HDC)w, &r, CkbShellBrush(BRUSH_BG));
        return 1;
    }
    case WM_DRAWITEM:
        draw_card((LPDRAWITEMSTRUCT)l);
        return 0;
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
    case WM_CTLCOLORLISTBOX:
        return CkbShellThemeColor((HWND)l, (HDC)w);
    case WM_COMMAND:
        switch (LOWORD(w)) {
        case ID_CARD_TASK1: if (s_api) s_api->goto_page(PAGE_TASK1); return 0;
        case ID_CARD_TASK2: if (s_api) s_api->goto_page(PAGE_TASK2); return 0;
        case ID_CARD_TASK3: if (s_api) s_api->goto_page(PAGE_TASK3); return 0;
        }
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

HWND PageDashboardCreate(HINSTANCE hinst, HWND parent, const RECT *rc, CkbShellApi *api)
{
    s_api = api;

    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = Proc;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = CkbShellBrush(BRUSH_BG);
    wc.lpszClassName = L"CkbPageDashboard";
    if (!RegisterClassExW(&wc))
        wc.lpszClassName = L"CkbPageDashboard"; /* 已註冊過 */

    HWND page = CreateWindowExW(0, wc.lpszClassName, L"Dashboard",
                                WS_CHILD | WS_CLIPCHILDREN,
                                rc->left, rc->top,
                                rc->right - rc->left, rc->bottom - rc->top,
                                parent, NULL, hinst, NULL);
    if (!page) return 0;

    /* 標題區（相對於頁面客戶區） */
    CkbShellMakeStatic(page, L"功能總覽 Dashboard", 36, 18, 600, 52, 0, FONT_TITLE);
    CkbShellMakeStatic(page,
                       L"由同一主視窗進入三個功能模組；共用題庫、設定與本機資料服務。",
                       36, 82, 780, 28, 0, FONT_SMALL);

    /* 三張模組入口卡 */
    RECT cr[3];
    card_rects(rc, cr);
    for (int i = 0; i < 3; ++i) {
        /* owner-draw 卡片：外觀由 draw_card 繪製，控制項只負責點擊與 WM_COMMAND */
        CkbShellMakeButton(page, L"", BS_OWNERDRAW,
                           cr[i].left, cr[i].top,
                           cr[i].right - cr[i].left, cr[i].bottom - cr[i].top,
                           s_cards[i].id);
    }

    build_status_block(page, api);
    return page;
}

void PageDashboardDestroy(HWND page)
{
    (void)page;
    s_api = 0;
}
