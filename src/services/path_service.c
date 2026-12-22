#include "path_service.h"

#include <wchar.h>

BOOL CkbGetUserDataPath(wchar_t *out, unsigned int cap) {
    wchar_t env[MAX_PATH];
    if (out == 0 || cap == 0) return FALSE;
    out[0] = L'\0';
    unsigned int n = GetEnvironmentVariableW(L"LOCALAPPDATA", env, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return FALSE;
    /* L"\CKeywordBattle" = 15 chars + NUL */
    if (n + 15 + 1 > cap) return FALSE;
    if (swprintf(out, cap, L"%s\\CKeywordBattle", env) < 0) return FALSE;
    return TRUE;
}

BOOL CkbEnsureUserDataDir(wchar_t *out, unsigned int cap) {
    if (!CkbGetUserDataPath(out, cap)) return FALSE;
    DWORD attr = GetFileAttributesW(out);
    if (attr == INVALID_FILE_ATTRIBUTES) {
        if (!CreateDirectoryW(out, 0)) return FALSE;
        attr = GetFileAttributesW(out);
        if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY))
            return FALSE;
    }
    return TRUE;
}
