#ifndef CKB_DOMAIN_H
#define CKB_DOMAIN_H

#include <stdbool.h>
#include <stddef.h>

/*
 * C Keyword Battle - 共用領域模型（M0：關鍵字題庫資料層）。
 * 資料以寬字元（UTF-16）保存，供 Win32 GUI 直接使用；
 * 正式 M1 起會加上 Difficulty、問題型別等完整模型（見 資料模型與MQTT協定.md）。
 */

/* 單一關鍵字題庫筆錄。M0 由 baseline 原型的 44 個 C11 標準關鍵字遷移而來的共用資源。 */
typedef struct {
    const wchar_t *word;      /* 關鍵字，例如 "static" */
    const wchar_t *category;  /* 分類，例如 "儲存類別" */
    const wchar_t *meaning;   /* 中文說明 */
    const wchar_t *example;   /* 程式範例 */
} CkbKeyword;

#define CKB_KEYWORD_COUNT 44

extern const CkbKeyword g_ckb_keywords[CKB_KEYWORD_COUNT];

/* 寬字元→窄字串（C 關鍵字本身純 ASCII；含非 ASCII 或空間不足時回 FALSE）。 */
bool CkbKeywordToAscii(int idx, char *out, size_t cap);

#endif /* CKB_DOMAIN_H */
