#include "page_settings.h"
#include "../services/path_service.h"

#include <shellapi.h>
#include <string.h>
#include <wchar.h>

#define ID_OPEN_DIR 3201
#define ID_BACK     3202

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
        switch (LOWORD(w)) {
        case ID_OPEN_DIR: {
            wchar_t dir[MAX_PATH];
            if (CkbGetUserDataPath(dir, MAX_PATH)) {
                /* 以系統預設方式開啟資料夾（檔案總管） */
                ShellExecuteW(NULL, L"open", dir, NULL, NULL, SW_SHOWNORMAL);
            }
            return 0;
        }
        case ID_BACK:
            if (s_api) s_api->goto_page(PAGE_DASHBOARD);
            return 0;
        }
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

HWND PageSettingsCreate(HINSTANCE hinst, HWND parent, const RECT *rc, CkbShellApi *api)
{
    s_api = api;

    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = Proc;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = CkbShellBrush(BRUSH_BG);
    wc.lpszClassName = L"CkbPageSettings";
    if (!RegisterClassExW(&wc))
        wc.lpszClassName = L"CkbPageSettings";

    HWND page = CreateWindowExW(0, wc.lpszClassName, L"Settings",
                                WS_CHILD | WS_CLIPCHILDREN,
                                rc->left, rc->top,
                                rc->right - rc->left, rc->bottom - rc->top,
                                parent, NULL, hinst, NULL);
    if (!page) return 0;

    wchar_t dir[MAX_PATH];
    wchar_t text[512];
    CkbGetUserDataPath(dir, MAX_PATH);

    CkbShellMakeStatic(page, L"設定", 36, 18, 600, 52, 0, FONT_TITLE);

    swprintf(text, 512, L"本機資料目錄：%s", dir);
    CkbShellMakeStatic(page, text, 36, 88, 820, 30, 0, FONT_SMALL);
    CkbShellMakeButton(page, L"開啟資料目錄", 0, 36, 124, 220, 44, ID_OPEN_DIR);

    CkbShellMakeStatic(page,
        L"M0 說明：資料目錄與 schema version（=1）已建立；"
        L"主題／音效／題數等設定項目將於 M1 起逐項完成。",
        36, 196, 820, 60, 0, FONT_SMALL);

    CkbShellMakeButton(page, L"← 返回 Dashboard", 0, 36, 280, 240, 48, ID_BACK);
    return page;
}

void PageSettingsDestroy(HWND page)
{
    (void)page;
    s_api = 0;
}
