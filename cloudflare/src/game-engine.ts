export const KEYWORDS = [
  "auto", "break", "case", "char", "const", "continue", "default", "do",
  "double", "else", "enum", "extern", "float", "for", "goto", "if",
  "inline", "int", "long", "register", "restrict", "return", "short", "signed",
  "sizeof", "static", "struct", "switch", "typedef", "union", "unsigned", "void",
  "volatile", "while", "_Alignas", "_Alignof", "_Atomic", "_Bool", "_Complex",
  "_Generic", "_Imaginary", "_Noreturn", "_Static_assert", "_Thread_local"
] as const;


export const KEYWORD_MEANINGS = [
  "宣告自動儲存期的區域變數（通常可省略）",
  "立即離開最近一層迴圈或 switch",
  "指定 switch 中的一個分支標籤",
  "字元型態，也可用來存放小整數",
  "表示物件不可透過該名稱修改",
  "跳過本次迴圈剩餘部分，進入下一次迭代",
  "switch 沒有其他 case 符合時執行的分支",
  "建立先執行一次、再檢查條件的 do-while 迴圈",
  "雙精度浮點數型態",
  "搭配 if，處理條件不成立的分支",
  "定義列舉型態及其具名常數",
  "宣告在其他地方定義的外部連結物件或函式",
  "單精度浮點數型態",
  "建立具有初始化、條件及更新部分的迴圈",
  "跳轉到同一函式內指定的標籤（應謹慎使用）",
  "依照條件真假決定是否執行程式區塊",
  "向編譯器建議以內嵌方式處理函式",
  "整數型態",
  "將整數或浮點型態修飾為 long 版本",
  "建議編譯器將區域變數放在快速存取位置",
  "限定指標存取方式的承諾，供編譯器最佳化",
  "結束函式並可傳回結果",
  "將整數型態修飾為 short",
  "指定整數型態可表示正數與負數",
  "取得型態或物件所占的位元組數",
  "控制物件的儲存期或識別名稱的連結方式",
  "定義由多個成員組成的結構型態",
  "依整數或列舉運算式的值選擇 case 分支",
  "為既有型態建立別名",
  "定義多個成員共用同一段記憶體的聯合型態",
  "指定整數型態不表示負數",
  "表示沒有值、沒有參數或泛型指標相關用途",
  "告知編譯器物件可能以非一般程式流程改變",
  "當條件成立時重複執行程式區塊",
  "指定物件或成員的對齊需求",
  "取得型態的對齊需求",
  "宣告原子型態或原子限定型態",
  "C 語言內建的布林整數型態",
  "宣告複數浮點型態",
  "依運算式型態選擇對應的關聯運算式",
  "宣告虛數浮點型態（實作支援情況可能不同）",
  "表示函式不會將控制流程正常返回呼叫端",
  "在編譯期間檢查條件，不成立時產生診斷",
  "讓物件具有每個執行緒各自的儲存實例"
] as const;

export interface ChoiceQuestion {
  keyword_id: number;
  options: number[];
}

function randomInt(max: number): number {
  const limit = Math.floor(0x1_0000_0000 / max) * max;
  const sample = new Uint32Array(1);
  do {
    crypto.getRandomValues(sample);
  } while (sample[0] >= limit);
  return sample[0] % max;
}

export function makeChoiceQuestion(): ChoiceQuestion {
  const target = randomInt(KEYWORDS.length);
  const options = [target];

  while (options.length < 4) {
    const candidate = randomInt(KEYWORDS.length);
    if (!options.includes(candidate)) options.push(candidate);
  }

  for (let i = options.length - 1; i > 0; i--) {
    const j = randomInt(i + 1);
    [options[i], options[j]] = [options[j], options[i]];
  }

  return { keyword_id: target, options };
}

export interface ScoreEntry {
  playerId: string;
  displayName: string;
  score: number;
  correct: number;
}

export function buildRanking(players: ScoreEntry[]) {
  return players
    .slice()
    .sort((a, b) =>
      b.score - a.score ||
      b.correct - a.correct ||
      a.playerId.localeCompare(b.playerId)
    )
    .map((player, index) => ({
      rank: index + 1,
      player_id: player.playerId,
      nickname: player.displayName,
      score: player.score,
      correct: player.correct
    }));
}

export function scoreAnswer(streak: number, correct: boolean) {
  if (!correct) return { scoreDelta: 0, nextStreak: 0, correctDelta: 0 };
  const scoreDelta = 100 + Math.min(streak * 10, 50);
  return { scoreDelta, nextStreak: streak + 1, correctDelta: 1 };
}
