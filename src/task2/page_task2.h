#ifndef CKB_PAGE_TASK2_H
#define CKB_PAGE_TASK2_H

#include <windows.h>
#include "ui/ui_shell.h"

HWND PageTask2Create(HINSTANCE hinst, HWND parent, const RECT *rc, CkbShellApi *api);
void PageTask2Destroy(HWND page);

#endif /* CKB_PAGE_TASK2_H */
