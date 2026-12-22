#include "ui_shell.h"

#include <string.h>
#include <wchar.h>

static HFONT   s_fonts[3];
static HBRUSH  s_brushes[BRUSH_COUNT];

static const wchar_t *const s_page_names[PAGE_COUNT] = {
    L"功能總覽 Dashboard",
    L"任務 1 · 學習與練習",
    L"任務 2 · 個人競賽",
    L"任務 3 · 多人 PK",
    L"設定",
    L"關於 / 版本",
};

const wchar_t *CkbPageName(int page_id)
{
    if (page_id < 0 || page_id >= PAGE_COUNT) return L"?";
    return s_page_names[page_id];
}

void CkbShellInit(void)
{
    static const struct { int height; WORD weight; } fs[3] = {
        { -24, FW_BOLD },    /* FONT_TITLE */
        { -19, FW_NORMAL },  /* FONT_BODY */
        { -15, FW_NORMAL },  /* FONT_SMALL */
    };
    LOGFONTW lf;
    memset(&lf, 0, sizeof(lf));
    lstrcpyW(lf.lfFaceName, L"Microsoft JhengHei");
    lf.lfQuality = CLEARTYPE_QUALITY;
    for (int i = 0; i < FONT_COUNT; ++i) {
        lf.lfHeight = fs[i].height;
        lf.lfWeight = fs[i].weight;
        s_fonts[i] = CreateFontIndirectW(&lf);
    }

    static const COLORREF c[BRUSH_COUNT] = {
        THEME_BG, THEME_PANEL, THEME_ACTIVE, THEME_ACCENT
    };
    for (int i = 0; i < BRUSH_COUNT; ++i)
        s_brushes[i] = CreateSolidBrush(c[i]);
}

HFONT CkbShellFont(CkbFontId id)
{
    return s_fonts[id];
}

HBRUSH CkbShellBrush(CkbBrushId id)
{
    return s_brushes[id];
}

HWND CkbShellMakeStatic(HWND parent, const wchar_t *text, int x, int y, int w, int h,
                        int id, CkbFontId font)
{
    HWND c = CreateWindowExW(0, L"STATIC", text,
                             WS_CHILD | WS_VISIBLE | SS_LEFT,
                             x, y, w, h, parent, (HMENU)(INT_PTR)id,
                             GetModuleHandleW(NULL), NULL);
    if (c) SendMessageW(c, WM_SETFONT, (WPARAM)s_fonts[font], TRUE);
    return c;
}

HWND CkbShellMakeStaticML(HWND parent, const wchar_t *text, int x, int y, int w, int h,
                          int id, CkbFontId font)
{
    HWND c = CreateWindowExW(0, L"STATIC", text,
                             WS_CHILD | WS_VISIBLE | SS_EDITCONTROL,
                             x, y, w, h, parent, (HMENU)(INT_PTR)id,
                             GetModuleHandleW(NULL), NULL);
    if (c) SendMessageW(c, WM_SETFONT, (WPARAM)s_fonts[font], TRUE);
    return c;
}

HWND CkbShellMakeButton(HWND parent, const wchar_t *text, DWORD extra_style,
                        int x, int y, int w, int h, int id)
{
    HWND c = CreateWindowExW(0, L"BUTTON", text,
                             WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | extra_style,
                             x, y, w, h, parent, (HMENU)(INT_PTR)id,
                             GetModuleHandleW(NULL), NULL);
    if (c) SendMessageW(c, WM_SETFONT, (WPARAM)s_fonts[FONT_BODY], TRUE);
    return c;
}

LRESULT CkbShellThemeColor(HWND hctl, HDC dc)
{
    wchar_t cls[32];
    if (!hctl || !IsWindow(hctl) || !GetClassNameW(hctl, cls, 32)) return 0;
    if (lstrcmpiW(cls, L"STATIC") == 0) {
        /* 關鍵：回傳實色畫刷而非 NULL_BRUSH。
           透明背景下 static 重繪時不擦除舊像素，文字改短/改動會重影
           （M1 字典詳情、學習卡、進度等動態文字區塊曾因此疊字）。 */
        SetTextColor(dc, THEME_TEXT);
        SetBkColor(dc, THEME_BG);
        return (LRESULT)s_brushes[BRUSH_BG];
    }
    if (lstrcmpiW(cls, L"BUTTON") == 0) {
        SetTextColor(dc, THEME_TEXT);
        SetBkColor(dc, THEME_PANEL);
        return (LRESULT)s_brushes[BRUSH_PANEL];
    }
    if (lstrcmpiW(cls, L"LISTBOX") == 0) {
        SetTextColor(dc, THEME_TEXT);
        SetBkColor(dc, THEME_PANEL);
        return (LRESULT)s_brushes[BRUSH_PANEL];
    }
    return 0; /* 交由預設處理 */
}
