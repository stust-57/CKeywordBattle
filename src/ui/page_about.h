#ifndef CKB_PAGE_ABOUT_H
#define CKB_PAGE_ABOUT_H

#include <windows.h>
#include "ui/ui_shell.h"

HWND PageAboutCreate(HINSTANCE hinst, HWND parent, const RECT *rc, CkbShellApi *api);
void PageAboutDestroy(HWND page);

#endif /* CKB_PAGE_ABOUT_H */
