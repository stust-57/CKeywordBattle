/* 共用 44 筆 C11 關鍵字題庫（與 src/domain/keyword_table.c 逐筆一致）與本機儲存 */
window.CKB = window.CKB || {};

CKB.KEYWORDS = [
  { word: "auto", cat: "儲存類別", meaning: "宣告自動儲存期的區域變數（通常可省略）", example: "auto int count = 0;" },
  { word: "break", cat: "流程控制", meaning: "立即離開最近一層迴圈或 switch", example: "if (x == 0) break;" },
  { word: "case", cat: "條件判斷", meaning: "指定 switch 中的一個分支標籤", example: 'case 1: puts("one"); break;' },
  { word: "char", cat: "資料型態", meaning: "字元型態，也可用來存放小整數", example: "char grade = 'A';" },
  { word: "const", cat: "型態修飾", meaning: "表示物件不可透過該名稱修改", example: "const int MAX = 100;" },
  { word: "continue", cat: "流程控制", meaning: "跳過本次迴圈剩餘部分，進入下一次迭代", example: "if (x < 0) continue;" },
  { word: "default", cat: "條件判斷", meaning: "switch 沒有其他 case 符合時執行的分支", example: 'default: puts("other");' },
  { word: "do", cat: "迴圈", meaning: "建立先執行一次、再檢查條件的 do-while 迴圈", example: "do { x++; } while (x < 5);" },
  { word: "double", cat: "資料型態", meaning: "雙精度浮點數型態", example: "double pi = 3.14159;" },
  { word: "else", cat: "條件判斷", meaning: "搭配 if，處理條件不成立的分支", example: "if (x > 0) {} else {}" },
  { word: "enum", cat: "自訂型態", meaning: "定義列舉型態及其具名常數", example: "enum Color { RED, BLUE };" },
  { word: "extern", cat: "儲存類別", meaning: "宣告在其他地方定義的外部連結物件或函式", example: "extern int total;" },
  { word: "float", cat: "資料型態", meaning: "單精度浮點數型態", example: "float temperature = 25.5f;" },
  { word: "for", cat: "迴圈", meaning: "建立具有初始化、條件及更新部分的迴圈", example: "for (int i = 0; i < 5; i++) {}" },
  { word: "goto", cat: "流程控制", meaning: "跳轉到同一函式內指定的標籤（應謹慎使用）", example: "goto finish;" },
  { word: "if", cat: "條件判斷", meaning: "依照條件真假決定是否執行程式區塊", example: 'if (score >= 60) puts("pass");' },
  { word: "inline", cat: "函式修飾", meaning: "向編譯器建議以內嵌方式處理函式", example: "inline int square(int x) { return x*x; }" },
  { word: "int", cat: "資料型態", meaning: "整數型態", example: "int age = 18;" },
  { word: "long", cat: "型態修飾", meaning: "將整數或浮點型態修飾為 long 版本", example: "long distance = 100000L;" },
  { word: "register", cat: "儲存類別", meaning: "建議編譯器將區域變數放在快速存取位置", example: "register int i;" },
  { word: "restrict", cat: "指標修飾", meaning: "限定指標存取方式的承諾，供編譯器最佳化", example: "int * restrict p = data;" },
  { word: "return", cat: "流程控制", meaning: "結束函式並可傳回結果", example: "return 0;" },
  { word: "short", cat: "型態修飾", meaning: "將整數型態修飾為 short", example: "short int n = 10;" },
  { word: "signed", cat: "型態修飾", meaning: "指定整數型態可表示正數與負數", example: "signed int value = -5;" },
  { word: "sizeof", cat: "運算子", meaning: "取得型態或物件所占的位元組數", example: "size_t n = sizeof(int);" },
  { word: "static", cat: "儲存類別", meaning: "控制物件的儲存期或識別名稱的連結方式", example: "static int calls = 0;" },
  { word: "struct", cat: "自訂型態", meaning: "定義由多個成員組成的結構型態", example: "struct Student { int id; };" },
  { word: "switch", cat: "條件判斷", meaning: "依整數或列舉運算式的值選擇 case 分支", example: "switch (choice) { case 1: break; }" },
  { word: "typedef", cat: "自訂型態", meaning: "為既有型態建立別名", example: "typedef unsigned int uint;" },
  { word: "union", cat: "自訂型態", meaning: "定義多個成員共用同一段記憶體的聯合型態", example: "union Data { int i; float f; };" },
  { word: "unsigned", cat: "型態修飾", meaning: "指定整數型態不表示負數", example: "unsigned int count = 10;" },
  { word: "void", cat: "資料型態", meaning: "表示沒有值、沒有參數或泛型指標相關用途", example: "void show(void);" },
  { word: "volatile", cat: "型態修飾", meaning: "告知編譯器物件可能以非一般程式流程改變", example: "volatile int flag;" },
  { word: "while", cat: "迴圈", meaning: "當條件成立時重複執行程式區塊", example: "while (x > 0) { x--; }" },
  { word: "_Alignas", cat: "C11 對齊", meaning: "指定物件或成員的對齊需求", example: "_Alignas(16) char buffer[16];" },
  { word: "_Alignof", cat: "C11 對齊", meaning: "取得型態的對齊需求", example: "size_t a = _Alignof(int);" },
  { word: "_Atomic", cat: "C11 原子型態", meaning: "宣告原子型態或原子限定型態", example: "_Atomic int counter;" },
  { word: "_Bool", cat: "C99 布林型態", meaning: "C 語言內建的布林整數型態", example: "_Bool done = 1;" },
  { word: "_Complex", cat: "C99 複數型態", meaning: "宣告複數浮點型態", example: "_Complex double z;" },
  { word: "_Generic", cat: "C11 泛型選擇", meaning: "依運算式型態選擇對應的關聯運算式", example: "_Generic(x, int: 1, default: 0);" },
  { word: "_Imaginary", cat: "C99 虛數型態", meaning: "宣告虛數浮點型態（實作支援情況可能不同）", example: "_Imaginary double y;" },
  { word: "_Noreturn", cat: "C11 函式修飾", meaning: "表示函式不會將控制流程正常返回呼叫端", example: "_Noreturn void stop(void);" },
  { word: "_Static_assert", cat: "C11 編譯期檢查", meaning: "在編譯期間檢查條件，不成立時產生診斷", example: '_Static_assert(sizeof(int)>=2, "small");' },
  { word: "_Thread_local", cat: "C11 執行緒儲存期", meaning: "讓物件具有每個執行緒各自的儲存實例", example: "_Thread_local int local_count;" }
];

CKB.esc = function (s) {
  return String(s).replace(/[&<>"']/g, function (c) {
    return { "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c];
  });
};

CKB.makeChoiceQuestion = function (targetIdx) {
  const n = CKB.KEYWORDS.length;
  const target = (typeof targetIdx === "number" && targetIdx >= 0 && targetIdx < n)
    ? targetIdx : Math.floor(Math.random() * n);
  const opts = [target];
  while (opts.length < 4) {
    const r = Math.floor(Math.random() * n);
    if (!opts.includes(r)) opts.push(r);
  }
  for (let i = opts.length - 1; i > 0; i--) {
    const j = Math.floor(Math.random() * (i + 1));
    [opts[i], opts[j]] = [opts[j], opts[i]];
  }
  return { keywordId: target, options: opts, correct: opts.indexOf(target) };
};

CKB.Store = {
  KEY_T1: "ckb_v1_task1",
  KEY_T2: "ckb_v1_task2",
  KEY_CFG: "ckb_v1_config",

  load(key, fallback) {
    try {
      const raw = localStorage.getItem(key);
      return raw ? Object.assign({}, fallback, JSON.parse(raw)) : structuredClone(fallback);
    } catch {
      return structuredClone(fallback);
    }
  },
  save(key, val) {
    try { localStorage.setItem(key, JSON.stringify(val)); return true; }
    catch { return false; }
  },
  getTask1() {
    return this.load(this.KEY_T1, { quizzes: 0, answered: 0, correct: 0, best: 0, wrongIds: [] });
  },
  saveTask1(d) { return this.save(this.KEY_T1, d); },
  getTask2() {
    return this.load(this.KEY_T2, { totalMatches: 0, records: [] });
  },
  saveTask2(d) { return this.save(this.KEY_T2, d); },
  getConfig() {
    return this.load(this.KEY_CFG, { nickname: "Player1", brokerHost: "127.0.0.1", brokerPort: 8083 });
  },
  saveConfig(d) { return this.save(this.KEY_CFG, d); },
  exportAll() {
    return JSON.stringify({
      schema: "ckb_web_v1",
      exportedAt: new Date().toISOString(),
      task1: this.getTask1(),
      task2: this.getTask2(),
      config: this.getConfig()
    }, null, 2);
  },
  resetAll() {
    localStorage.removeItem(this.KEY_T1);
    localStorage.removeItem(this.KEY_T2);
    localStorage.removeItem(this.KEY_CFG);
  }
};
