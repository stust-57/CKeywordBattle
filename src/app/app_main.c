/*
 * C Keyword Battle - app 模組：唯一 WinMain、主視窗、Dashboard 路由。
 * M0：單一 App Shell；任務 1/2/3 以 GUI 頁面掛接於同一主視窗。
 * 產品規則：不產生 task1.exe/task2.exe/task3.exe（見 交接規格 §三、§八）。
 */
#include "ui/ui_shell.h"
#include "ui/page_dashboard.h"
#include "task1/page_task1.h"
#include "task2/page_task2.h"
#include "task3/page_task3.h"
#include "ui/page_settings.h"
#include "ui/page_about.h"
#include "services/path_service.h"

#include <string.h>
#include <wchar.h>

#define APP_TITLE_L  L"C Keyword Battle - C 語言關鍵字學習與競賽"

/* 客戶區與版面（固定大小視窗；高 DPI 支援列入 M1+ 非功能驗收） */
#define CLIENT_W    1080
#define CLIENT_H    680
#define SIDEBAR_W   210
#define STATUS_H    34
#define ID_STATUS   3400

static HWND        g_main, g_status;
static HWND        g_nav[PAGE_COUNT];
static HWND        g_pages[PAGE_COUNT];
static int         g_page = PAGE_DASHBOARD;
static HINSTANCE   g_hinst;
static wchar_t     g_data_dir[MAX_PATH];
static CkbShellApi g_shell;

static const CkbPageCreateFn  g_create[PAGE_COUNT] = {
    PageDashboardCreate, PageTask1Create, PageTask2Create,
    PageTask3Create, PageSettingsCreate, PageAboutCreate
};
static const CkbPageDestroyFn g_destroy[PAGE_COUNT] = {
    PageDashboardDestroy, PageTask1Destroy, PageTask2Destroy,
    PageTask3Destroy, PageSettingsDestroy, PageAboutDestroy
};

static void set_status(const wchar_t *msg)
{
    if (g_status) SetWindowTextW(g_status, msg);
}

static void goto_page(int id)
{
    if (id < 0 || id >= PAGE_COUNT || id == g_page) return;
    if (g_pages[g_page]) ShowWindow(g_pages[g_page], SW_HIDE);
    g_page = id;
    if (g_pages[id]) ShowWindow(g_pages[id], SW_SHOWNOACTIVATE);
    if (g_nav[id]) InvalidateRect(g_nav[id], NULL, TRUE);
    wchar_t buf[128];
    swprintf(buf, 128, L"已進入：%s", CkbPageName(id));
    set_status(buf);
}

/* 側邊導覽按鈕（BS_OWNERDRAW；父視窗＝主視窗，繪製於 WM_DRAWITEM）。 */
/* 導覽按鈕短標籤（側欄寬度有限）；完整頁名顯示於狀態列 */
static const wchar_t *const s_nav_labels[PAGE_COUNT] = {
    L"功能總覽", L"任務 1 學習", L"任務 2 競賽", L"任務 3 多人", L"設定", L"關於"
};

static void draw_nav_item(LPDRAWITEMSTRUCT di)
{
    int idx = di->CtlID - NAV_DASHBOARD;
    if (idx < 0 || idx >= PAGE_COUNT) return;
    BOOL active = (idx == g_page);

    HDC dc = di->hDC;
    FillRect(dc, &di->rcItem, active ? CkbShellBrush(BRUSH_ACTIVE)
                                     : CkbShellBrush(BRUSH_PANEL));
    if (active) {
        RECT bar = { di->rcItem.left + 1, di->rcItem.top + 8,
                     di->rcItem.left + 6, di->rcItem.bottom - 8 };
        FillRect(dc, &bar, CkbShellBrush(BRUSH_ACCENT));
    }

    HFONT old = (HFONT)SelectObject(dc, CkbShellFont(FONT_BODY));
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, active ? THEME_TEXT : THEME_MUTED);
    RECT tr = di->rcItem;
    tr.left += 20;
    DrawTextW(dc, s_nav_labels[idx], -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, old);
}

static void build_sidebar(HWND main)
{
    CkbShellMakeStatic(main, L"C Keyword Battle", 14, 18, 182, 34, 0, FONT_BODY);
    CkbShellMakeStatic(main, L"單一應用程式 · 三個功能模組", 14, 52, 182, 20, 0, FONT_SMALL);
    CkbShellMakeStatic(main, L"v0.1.0-M1", 14, 74, 182, 18, 0, FONT_SMALL);

    for (int i = 0; i < PAGE_COUNT; ++i) {
        int y = 110 + i * 62;
        g_nav[i] = CkbShellMakeButton(main, s_nav_labels[i], BS_OWNERDRAW,
                                       10, y, SIDEBAR_W - 20, 54,
                                       NAV_DASHBOARD + i);
    }
}

static LRESULT CALLBACK MainProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_CREATE:
        g_main = h;
        g_hinst = ((LPCREATESTRUCT)l)->hInstance;
        CkbShellInit();

        if (!CkbEnsureUserDataDir(g_data_dir, MAX_PATH))
            set_status(L"警告：無法建立本機資料目錄，寫入功能將受限");

        build_sidebar(h);

        g_status = CkbShellMakeStatic(h, L"就緒", 0, CLIENT_H - STATUS_H,
                                      CLIENT_W, STATUS_H - 6, ID_STATUS, FONT_SMALL);

        /* 內容頁：全部建立於同一主視窗；目前只顯示 Dashboard */
        g_shell.main_hwnd = h;
        g_shell.goto_page = goto_page;
        g_shell.set_status = set_status;

        RECT content = { SIDEBAR_W, 0, CLIENT_W, CLIENT_H - STATUS_H };
        for (int i = 0; i < PAGE_COUNT; ++i)
            g_pages[i] = g_create[i](g_hinst, h, &content, &g_shell);
        if (g_pages[0]) ShowWindow(g_pages[0], SW_SHOW);

        set_status(L"就緒 — 由 Dashboard 或左側導覽進入三個功能模組");
        return 0;

    case WM_COMMAND:
        {
            int id = LOWORD(w);
            if (id >= NAV_DASHBOARD && id < NAV_DASHBOARD + PAGE_COUNT)
                goto_page(id - NAV_DASHBOARD);
            return 0;
        }

    case WM_DRAWITEM:
        {
            LPDRAWITEMSTRUCT di = (LPDRAWITEMSTRUCT)l;
            if (di->CtlID >= NAV_DASHBOARD && di->CtlID < NAV_DASHBOARD + PAGE_COUNT)
                draw_nav_item(di);
            return 0;
        }

    case WM_KEYDOWN:
        /* 鍵盤導覽：Alt+1..6 切換頁面（主要流程仍支援滑鼠） */
        if (GetKeyState(VK_MENU) & 0x8000) {
            int k = (int)w - '1';
            if (k >= 0 && k < PAGE_COUNT) goto_page(k);
        }
        return 0;

    case WM_CTLCOLORSTATIC:
        if ((HWND)l == g_status) {
            HDC dc = (HDC)w;
            SetTextColor(dc, THEME_TEXT);
            SetBkColor(dc, THEME_PANEL);
            return (LRESULT)CkbShellBrush(BRUSH_PANEL);
        }
        return CkbShellThemeColor((HWND)l, (HDC)w);

    case WM_ERASEBKGND: {
        RECT r; GetClientRect(h, &r);
        FillRect((HDC)w, &r, CkbShellBrush(BRUSH_BG));
        return 1;
    }

    case WM_DESTROY:
        /* 模組終結（M0 皆為安全 no-op）；子視窗其後隨主視窗自動釋放 */
        for (int i = 0; i < PAGE_COUNT; ++i)
            if (g_pages[i]) g_destroy[i](g_pages[i]);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

int WINAPI wWinMain(HINSTANCE hinst, HINSTANCE prev, PWSTR cmdline, int show)
{
    (void)prev; (void)cmdline;

    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = MainProc;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = L"CkbMainWindow";
    RegisterClassExW(&wc);

    RECT cr = { 0, 0, CLIENT_W, CLIENT_H };
    AdjustWindowRectEx(&cr, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU |
                       WS_MINIMIZEBOX, FALSE, 0);

    HWND h = CreateWindowExW(0, wc.lpszClassName, APP_TITLE_L,
                             WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU |
                             WS_MINIMIZEBOX,
                             CW_USEDEFAULT, CW_USEDEFAULT,
                             cr.right - cr.left, cr.bottom - cr.top,
                             NULL, NULL, hinst, NULL);
    if (!h) return 1;

    ShowWindow(h, show);
    UpdateWindow(h);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return (int)msg.wParam;
}
