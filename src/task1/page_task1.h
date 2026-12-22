#ifndef CKB_PAGE_TASK1_H
#define CKB_PAGE_TASK1_H

#include <windows.h>
#include "ui/ui_shell.h"

HWND PageTask1Create(HINSTANCE hinst, HWND parent, const RECT *rc, CkbShellApi *api);
void PageTask1Destroy(HWND page);

#endif /* CKB_PAGE_TASK1_H */
