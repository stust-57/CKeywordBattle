#include "quiz_service.h"

#include <ctype.h>
#include <string.h>

/* ---- xorshift32 ---- */

void RngSeed(RngState *s, unsigned int seed)
{
    s->state = seed ? seed : 0x9E3779B9u; /* 0 為無效，改填黃金比例常數 */
}

unsigned int RngNext(RngState *s)
{
    unsigned int x = s->state ? s->state : (s->state = 0x9E3779B9u);
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s->state = x;
    return x;
}

static unsigned int RngBelow(RngState *s, unsigned int n)
{
    if (n == 0) return 0;
    return RngNext(s) % n;
}

/* ---- 題目產生 ---- */

bool QuizMakeChoice(QuizQ *q, unsigned int target, unsigned int kw_count, RngState *rng)
{
    if (q == 0 || rng == 0 || target >= kw_count || kw_count < 4)
        return false;

    /* 正確項 + 3 個不重複分心項（依序跳過 target，保證互異） */
    q->keyword_id = target;
    q->type = QT_CHOICE;
    q->options[0] = target;
    unsigned int filled = 1;
    for (unsigned int i = 0; i < kw_count && filled < 4; ++i) {
        if (i == target) continue;
        q->options[filled++] = i;
    }

    /* Fisher–Yates 洗牌 */
    for (int i = 3; i > 0; --i) {
        unsigned int j = RngBelow(rng, (unsigned int)(i + 1));
        unsigned int t = q->options[i];
        q->options[i] = q->options[j];
        q->options[j] = t;
    }
    for (unsigned int i = 0; i < 4; ++i)
        if (q->options[i] == target) q->correct = i;
    return true;
}

bool QuizMakeGuess(QuizQ *q, unsigned int target, RngState *rng)
{
    if (q == 0 || rng == 0)
        return false;
    q->keyword_id = target;
    q->type = QT_GUESS;
    q->correct = 0;
    return true;
}

/* ---- 驗證 ---- */

bool QuizCheckChoice(const QuizQ *q, unsigned int chosen)
{
    if (q == 0 || q->type != QT_CHOICE || chosen > 3)
        return false;
    return q->options[chosen] == q->keyword_id;
}

bool QuizCheckGuessText(const char *expected, const char *input)
{
    if (expected == 0 || input == 0)
        return false;
    /* 去首尾空白 */
    while (isspace((unsigned char)*input)) input++;
    size_t len = strlen(input);
    while (len > 0 && isspace((unsigned char)input[len - 1])) len--;
    if (len == 0) return false; /* 空答案不正確 */

    size_t elen = strlen(expected);
    if (len != elen) return false;
    for (size_t i = 0; i < len; ++i) {
        unsigned char a = tolower((unsigned char)input[i]);
        unsigned char b = tolower((unsigned char)expected[i]);
        if (a != b) return false;
    }
    return true;
}

int QuizScore(int correct_count)
{
    return correct_count < 0 ? 0 : correct_count * 100;
}
