export const KEYWORDS = [
  "auto", "break", "case", "char", "const", "continue", "default", "do",
  "double", "else", "enum", "extern", "float", "for", "goto", "if",
  "inline", "int", "long", "register", "restrict", "return", "short", "signed",
  "sizeof", "static", "struct", "switch", "typedef", "union", "unsigned", "void",
  "volatile", "while", "_Alignas", "_Alignof", "_Atomic", "_Bool", "_Complex",
  "_Generic", "_Imaginary", "_Noreturn", "_Static_assert", "_Thread_local"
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
