#ifndef CKB_PATH_SERVICE_H
#define CKB_PATH_SERVICE_H

#include <windows.h>

/*
 * C Keyword Battle - 本機資料路徑服務。
 * 產品規則：使用者資料一律放 %LOCALAPPDATA%\CKeywordBattle，
 * 不可寫入 Program Files 安裝目錄（見 需求規格與功能清單 §5）。
 */

/* 取回資料目錄路徑（不建立目錄；成功時 out 結尾不含後斜線）。 */
BOOL CkbGetUserDataPath(wchar_t *out, unsigned int cap);

/* 取回並嘗試建立資料目錄（best-effort；已存在或建立成功皆回 TRUE）。 */
BOOL CkbEnsureUserDataDir(wchar_t *out, unsigned int cap);

#endif /* CKB_PATH_SERVICE_H */
