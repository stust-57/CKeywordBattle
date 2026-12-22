#ifndef CKB_PAGE_SETTINGS_H
#define CKB_PAGE_SETTINGS_H

#include <windows.h>
#include "ui/ui_shell.h"

HWND PageSettingsCreate(HINSTANCE hinst, HWND parent, const RECT *rc, CkbShellApi *api);
void PageSettingsDestroy(HWND page);

#endif /* CKB_PAGE_SETTINGS_H */
