#ifndef CKB_PAGE_DASHBOARD_H
#define CKB_PAGE_DASHBOARD_H

#include <windows.h>
#include "ui_shell.h"

HWND PageDashboardCreate(HINSTANCE hinst, HWND parent, const RECT *rc, CkbShellApi *api);
void PageDashboardDestroy(HWND page);

#endif /* CKB_PAGE_DASHBOARD_H */
