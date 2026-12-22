#ifndef CKB_UI_SHELL_H
#define CKB_UI_SHELL_H

#include <windows.h>

/*
 * C Keyword Battle - 共用 GUI Shell 元件（M0）。
 * 單一主視窗、共用導覽、頁面容器、主題色、共用控制項輔助。
 * 三模組頁面皆掛接在同一個主視窗上，不產生第二個遊戲 EXE。
 */

/* 頁面索引（與共用導覽一致） */
typedef enum {
    PAGE_DASHBOARD = 0,
    PAGE_TASK1,
    PAGE_TASK2,
    PAGE_TASK3,
    PAGE_SETTINGS,
    PAGE_ABOUT,
    PAGE_COUNT
} CkbPageId;

/* 導覽按鈕控制項 ID（父視窗＝主視窗） */
#define NAV_DASHBOARD 2001
#define NAV_ABOUT    2006  /* NAV_DASHBOARD + PAGE_COUNT - 1 */

/* 模組頁面可透過 shell_api 呼叫的共用能力。 */
typedef struct CkbShellApi {
    HWND main_hwnd;
    void (*goto_page)(int page_id);
    void (*set_status)(const wchar_t *msg);
} CkbShellApi;

/* 模組頁面建立/毀滅共簽名。 */
typedef HWND (*CkbPageCreateFn)(HINSTANCE hinst, HWND parent, const RECT *rc, CkbShellApi *shell_api);
typedef void (*CkbPageDestroyFn)(HWND page);

/* 主題色（全 App 共用，維持 baseline 原型的深藍色調）。 */
#define THEME_BG     RGB(13, 25, 43)
#define THEME_PANEL  RGB(23, 42, 65)
#define THEME_ACTIVE RGB(31, 58, 86)
#define THEME_ACCENT RGB(48, 190, 210)
#define THEME_TEXT   RGB(235, 244, 250)
#define THEME_MUTED  RGB(160, 181, 199)

typedef enum { FONT_TITLE = 0, FONT_BODY, FONT_SMALL, FONT_COUNT } CkbFontId;
typedef enum { BRUSH_BG = 0, BRUSH_PANEL, BRUSH_ACTIVE, BRUSH_ACCENT, BRUSH_COUNT } CkbBrushId;

/* 主視窗 WM_CREATE 時呼叫：建立共用字型與畫刷。 */
void CkbShellInit(void);
HFONT  CkbShellFont(CkbFontId id);
HBRUSH CkbShellBrush(CkbBrushId id);

/* 共用控制項建立輔助（parent 的 hinstance 以 GetModuleHandleW 取得）。 */
HWND CkbShellMakeStatic(HWND parent, const wchar_t *text, int x, int y, int w, int h, int id, CkbFontId font);
/* 多行文字版 static（SS_EDITCONTROL：換行與自動折行；文字會改變時用它，避免舊字殘留）。 */
HWND CkbShellMakeStaticML(HWND parent, const wchar_t *text, int x, int y, int w, int h, int id, CkbFontId font);
HWND CkbShellMakeButton(HWND parent, const wchar_t *text, DWORD extra_style, int x, int y, int w, int h, int id);

/* 頁面 WndProc 共用的 WM_CTLCOLOR* 主題化處理；回傳 0 代表交由 DefWindowProc。 */
LRESULT CkbShellThemeColor(HWND hctl, HDC dc);

/* 導覽/狀態列文字（與 CkbPageId 對應）。 */
const wchar_t *CkbPageName(int page_id);

#endif /* CKB_UI_SHELL_H */
