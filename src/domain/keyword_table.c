/*
 * C Keyword Battle - shared keyword bank (44 C11 standard keywords).
 * Data migrated from the baseline Win32 prototype (baseline/c_keyword_game_gui.c).
 * Wide-character (UTF-16) strings for direct Win32 GUI use.
 */
#include "domain.h"

#include <wchar.h>

const CkbKeyword g_ckb_keywords[CKB_KEYWORD_COUNT] = {
{L"auto",L"儲存類別",L"宣告自動儲存期的區域變數（通常可省略）",L"auto int count = 0;"},
{L"break",L"流程控制",L"立即離開最近一層迴圈或 switch",L"if (x == 0) break;"},
{L"case",L"條件判斷",L"指定 switch 中的一個分支標籤",L"case 1: puts(\"one\"); break;"},
{L"char",L"資料型態",L"字元型態，也可用來存放小整數",L"char grade = 'A';"},
{L"const",L"型態修飾",L"表示物件不可透過該名稱修改",L"const int MAX = 100;"},
{L"continue",L"流程控制",L"跳過本次迴圈剩餘部分，進入下一次迭代",L"if (x < 0) continue;"},
{L"default",L"條件判斷",L"switch 沒有其他 case 符合時執行的分支",L"default: puts(\"other\");"},
{L"do",L"迴圈",L"建立先執行一次、再檢查條件的 do-while 迴圈",L"do { x++; } while (x < 5);"},
{L"double",L"資料型態",L"雙精度浮點數型態",L"double pi = 3.14159;"},
{L"else",L"條件判斷",L"搭配 if，處理條件不成立的分支",L"if (x > 0) {} else {}"},
{L"enum",L"自訂型態",L"定義列舉型態及其具名常數",L"enum Color { RED, BLUE };"},
{L"extern",L"儲存類別",L"宣告在其他地方定義的外部連結物件或函式",L"extern int total;"},
{L"float",L"資料型態",L"單精度浮點數型態",L"float temperature = 25.5f;"},
{L"for",L"迴圈",L"建立具有初始化、條件及更新部分的迴圈",L"for (int i = 0; i < 5; i++) {}"},
{L"goto",L"流程控制",L"跳轉到同一函式內指定的標籤（應謹慎使用）",L"goto finish;"},
{L"if",L"條件判斷",L"依照條件真假決定是否執行程式區塊",L"if (score >= 60) puts(\"pass\");"},
{L"inline",L"函式修飾",L"向編譯器建議以內嵌方式處理函式",L"inline int square(int x) { return x*x; }"},
{L"int",L"資料型態",L"整數型態",L"int age = 18;"},
{L"long",L"型態修飾",L"將整數或浮點型態修飾為 long 版本",L"long distance = 100000L;"},
{L"register",L"儲存類別",L"建議編譯器將區域變數放在快速存取位置",L"register int i;"},
{L"restrict",L"指標修飾",L"限定指標存取方式的承諾，供編譯器最佳化",L"int * restrict p = data;"},
{L"return",L"流程控制",L"結束函式並可傳回結果",L"return 0;"},
{L"short",L"型態修飾",L"將整數型態修飾為 short",L"short int n = 10;"},
{L"signed",L"型態修飾",L"指定整數型態可表示正數與負數",L"signed int value = -5;"},
{L"sizeof",L"運算子",L"取得型態或物件所占的位元組數",L"size_t n = sizeof(int);"},
{L"static",L"儲存類別",L"控制物件的儲存期或識別名稱的連結方式",L"static int calls = 0;"},
{L"struct",L"自訂型態",L"定義由多個成員組成的結構型態",L"struct Student { int id; };"},
{L"switch",L"條件判斷",L"依整數或列舉運算式的值選擇 case 分支",L"switch (choice) { case 1: break; }"},
{L"typedef",L"自訂型態",L"為既有型態建立別名",L"typedef unsigned int uint;"},
{L"union",L"自訂型態",L"定義多個成員共用同一段記憶體的聯合型態",L"union Data { int i; float f; };"},
{L"unsigned",L"型態修飾",L"指定整數型態不表示負數",L"unsigned int count = 10;"},
{L"void",L"資料型態",L"表示沒有值、沒有參數或泛型指標相關用途",L"void show(void);"},
{L"volatile",L"型態修飾",L"告知編譯器物件可能以非一般程式流程改變",L"volatile int flag;"},
{L"while",L"迴圈",L"當條件成立時重複執行程式區塊",L"while (x > 0) { x--; }"},
{L"_Alignas",L"C11 對齊",L"指定物件或成員的對齊需求",L"_Alignas(16) char buffer[16];"},
{L"_Alignof",L"C11 對齊",L"取得型態的對齊需求",L"size_t a = _Alignof(int);"},
{L"_Atomic",L"C11 原子型態",L"宣告原子型態或原子限定型態",L"_Atomic int counter;"},
{L"_Bool",L"C99 布林型態",L"C 語言內建的布林整數型態",L"_Bool done = 1;"},
{L"_Complex",L"C99 複數型態",L"宣告複數浮點型態",L"_Complex double z;"},
{L"_Generic",L"C11 泛型選擇",L"依運算式型態選擇對應的關聯運算式",L"_Generic(x, int: 1, default: 0);"},
{L"_Imaginary",L"C99 虛數型態",L"宣告虛數浮點型態（實作支援情況可能不同）",L"_Imaginary double y;"},
{L"_Noreturn",L"C11 函式修飾",L"表示函式不會將控制流程正常返回呼叫端",L"_Noreturn void stop(void);"},
{L"_Static_assert",L"C11 編譯期檢查",L"在編譯期間檢查條件，不成立時產生診斷",L"_Static_assert(sizeof(int)>=2, \"small\");"},
{L"_Thread_local",L"C11 執行緒儲存期",L"讓物件具有每個執行緒各自的儲存實例",L"_Thread_local int local_count;"}
};

bool CkbKeywordToAscii(int idx, char *out, size_t cap)
{
    if (idx < 0 || idx >= CKB_KEYWORD_COUNT || out == 0 || cap == 0)
        return false;
    const wchar_t *w = g_ckb_keywords[idx].word;
    size_t n = wcslen(w);
    if (n + 1 > cap)
        return false;
    for (size_t i = 0; i < n; ++i) {
        if (w[i] > 0x7F)
            return false; /* 非 ASCII，不可轉換 */
        out[i] = (char)w[i];
    }
    out[n] = '\0';
    return true;
}