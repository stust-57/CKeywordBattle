#ifndef CKB_PAGE_TASK3_H
#define CKB_PAGE_TASK3_H

#include <windows.h>
#include "ui/ui_shell.h"

HWND PageTask3Create(HINSTANCE hinst, HWND parent, const RECT *rc, CkbShellApi *api);
void PageTask3Destroy(HWND page);

#endif /* CKB_PAGE_TASK3_H */
