#include "page_about.h"

#include <string.h>
#include <wchar.h>

#define ID_BACK 3301

static CkbShellApi *s_api;

static LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_ERASEBKGND: {
        RECT r; GetClientRect(h, &r);
        FillRect((HDC)w, &r, CkbShellBrush(BRUSH_BG));
        return 1;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
        return CkbShellThemeColor((HWND)l, (HDC)w);
    case WM_COMMAND:
        if (LOWORD(w) == ID_BACK && s_api) s_api->goto_page(PAGE_DASHBOARD);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

HWND PageAboutCreate(HINSTANCE hinst, HWND parent, const RECT *rc, CkbShellApi *api)
{
    s_api = api;

    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = Proc;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = CkbShellBrush(BRUSH_BG);
    wc.lpszClassName = L"CkbPageAbout";
    if (!RegisterClassExW(&wc))
        wc.lpszClassName = L"CkbPageAbout";

    HWND page = CreateWindowExW(0, wc.lpszClassName, L"About",
                                WS_CHILD | WS_CLIPCHILDREN,
                                rc->left, rc->top,
                                rc->right - rc->left, rc->bottom - rc->top,
                                parent, NULL, hinst, NULL);
    if (!page) return 0;

    wchar_t ver[256];
    swprintf(ver, 256, L"C Keyword Battle\n版本 0.1.0-M1（App Shell + 任務 1）\n建置：%s", __DATE__);
    CkbShellMakeStatic(page, ver, 36, 18, 800, 110, 0, FONT_BODY);

    CkbShellMakeStatic(page,
        L"平台：Windows 10 / 11 x64　｜　語言：C11　｜　GUI：Win32（純 C）",
        36, 140, 820, 28, 0, FONT_SMALL);
    CkbShellMakeStatic(page,
        L"里程碑：M0、M1 完成（App Shell + 任務 1 學習與練習）\n"
        L"         M2 個人競賽 → M3 多人 PK → M4 發行驗收",
        36, 180, 820, 70, 0, FONT_SMALL);
    CkbShellMakeStatic(page,
        L"本版本為開發里程碑建置（alpha），非正式安裝程式。",
        36, 264, 820, 28, 0, FONT_SMALL);

    CkbShellMakeButton(page, L"← 返回 Dashboard", 0, 36, 330, 240, 48, ID_BACK);
    return page;
}

void PageAboutDestroy(HWND page)
{
    (void)page;
    s_api = 0;
}
