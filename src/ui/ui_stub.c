#include "ui_stub.h"

#include <stdlib.h>
#include <string.h>

#define ID_STUB_BACK 3100

typedef struct {
    CkbShellApi *api;
} StubCtx;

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
        if (LOWORD(w) == ID_STUB_BACK) {
            StubCtx *ctx = (StubCtx *)GetWindowLongPtrW(h, GWLP_USERDATA);
            if (ctx && ctx->api) ctx->api->goto_page(PAGE_DASHBOARD);
            return 0;
        }
        return 0;
    case WM_DESTROY:
        free((void *)GetWindowLongPtrW(h, GWLP_USERDATA));
        SetWindowLongPtrW(h, GWLP_USERDATA, 0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

HWND CkbStubCreate(HINSTANCE hinst, HWND parent, const RECT *rc, CkbShellApi *api,
                   const wchar_t *title, const wchar_t *status,
                   const wchar_t *planned, const wchar_t *extra_status)
{
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = Proc;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = CkbShellBrush(BRUSH_BG);
    wc.lpszClassName = L"CkbPageStub";
    if (!RegisterClassExW(&wc))
        wc.lpszClassName = L"CkbPageStub";

    HWND page = CreateWindowExW(0, wc.lpszClassName, L"Stub",
                                WS_CHILD | WS_CLIPCHILDREN,
                                rc->left, rc->top,
                                rc->right - rc->left, rc->bottom - rc->top,
                                parent, NULL, hinst, NULL);
    if (!page) return 0;

    StubCtx *ctx = (StubCtx *)malloc(sizeof(StubCtx));
    if (ctx) {
        ctx->api = api;
        SetWindowLongPtrW(page, GWLP_USERDATA, (LONG_PTR)ctx);
    }

    CkbShellMakeStatic(page, title, 36, 18, 700, 52, 0, FONT_TITLE);
    CkbShellMakeStatic(page, status, 36, 84, 800, 30, 0, FONT_SMALL);
    CkbShellMakeStatic(page, planned, 36, 130, 800, 220, 0, FONT_SMALL);
    if (extra_status)
        CkbShellMakeStatic(page, extra_status, 36, 372, 800, 60, 0, FONT_SMALL);
    CkbShellMakeButton(page, L"← 返回 Dashboard", 0, 36, 452, 240, 48, ID_STUB_BACK);
    return page;
}

void CkbStubDestroy(HWND page)
{
    (void)page; /* 頁面子控制項隨頁面視窗自動釋放 */
}
