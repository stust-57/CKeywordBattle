#ifndef CKB_UI_STUB_H
#define CKB_UI_STUB_H

#include <windows.h>
#include "ui_shell.h"

/*
 * M0 模組入口 stub 頁：標題、里程碑狀態、計畫中的子頁面清單、返回 Dashboard。
 * 三個任務模組在 M1/M2/M3 之前共用此頁面殼層；內容文字由各模組提供。
 * 注意：stub 頁只證明入口掛接成功，不代表模組功能完成
 * （見 IMPLEMENTATION_STATUS.md 的狀態定義）。
 */
HWND CkbStubCreate(HINSTANCE hinst, HWND parent, const RECT *rc, CkbShellApi *api,
                   const wchar_t *title, const wchar_t *status,
                   const wchar_t *planned, const wchar_t *extra_status);
void CkbStubDestroy(HWND page);

#endif /* CKB_UI_STUB_H */
