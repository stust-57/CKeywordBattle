#ifndef CKB_GAME_SERVER_CORE_H
#define CKB_GAME_SERVER_CORE_H

#include <stdbool.h>
#include "../network/ckb_proto.h"
#include "../services/quiz_service.h"

/*
 * C Keyword Battle - Authoritative Game Service Core (M3).
 * Pure ISO C11, zero OS/socket/GUI dependencies; fully unit-testable.
 *
 * Security & fairness invariants:
 *  - Client never computes final score or ranking; only this core validates
 *    answers and updates scores.
 *  - Client timestamps are ignored; round deadlines advance only via CkbSrvTick().
 *  - Spectators are strictly read-only (CKB_ANS_REJECT_SPECTATOR).
 *  - Duplicate answers are rejected (same answer_id OR already answered this round).
 *  - Wrong room / wrong round / expired round / wrong protocol_version rejected.
 */

#define CKB_SRV_COUNTDOWN_MS  3000
#define CKB_SRV_ROUND_END_MS  1500
#define CKB_SRV_MAX_SEEN_IDS  128

typedef enum {
    CKB_ANS_ACCEPTED_CORRECT = 0,
    CKB_ANS_ACCEPTED_WRONG,
    CKB_ANS_REJECT_VERSION,
    CKB_ANS_REJECT_ROOM,
    CKB_ANS_REJECT_PHASE,
    CKB_ANS_REJECT_ROUND,
    CKB_ANS_REJECT_PLAYER,
    CKB_ANS_REJECT_SPECTATOR,
    CKB_ANS_REJECT_DUPLICATE,
    CKB_ANS_REJECT_EXPIRED
} CkbAnswerResult;

typedef struct {
    bool active;
    char player_id[CKB_MAX_PLAYER_ID + 1];
    char nickname[CKB_MAX_NICK + 1];
    CkbRole role;
    bool ready;
    bool online;
    int score;
    unsigned int correct_count;
    unsigned int streak;
    bool answered_this_round;
} CkbSrvPlayer;

typedef struct {
    unsigned int round_id;
    char player_id[CKB_MAX_PLAYER_ID + 1];
    char answer_id[CKB_MAX_ANSWER_ID + 1];
} CkbSeenAnswer;

typedef struct {
    char room_id[CKB_MAX_ROOM_ID + 1];
    char host_id[CKB_MAX_PLAYER_ID + 1];
    CkbRoomPhase phase;
    unsigned int round_id;
    unsigned int total_rounds;
    int time_limit_ms;
    int phase_timer_ms;
    unsigned int kw_count;
    QuizQ current_q;
    RngState rng;
    CkbSrvPlayer players[CKB_MAX_PLAYERS];
    unsigned int player_count;
    CkbSeenAnswer seen[CKB_SRV_MAX_SEEN_IDS];
    unsigned int seen_head;
    unsigned int seen_count;
    bool dirty_state;
    bool dirty_question;
    bool dirty_scoreboard;
} CkbGameServer;

bool CkbSrvCreateRoom(CkbGameServer *srv, const char *room_id,
                      const char *host_id, const char *host_nick,
                      unsigned int total_rounds, int time_limit_ms,
                      unsigned int kw_count, unsigned int seed);

bool CkbSrvJoin(CkbGameServer *srv, const char *room_id,
                const char *player_id, const char *nick, CkbRole role);

bool CkbSrvLeave(CkbGameServer *srv, const char *room_id, const char *player_id);

bool CkbSrvSetReady(CkbGameServer *srv, const char *room_id,
                    const char *player_id, bool ready);

bool CkbSrvStartGame(CkbGameServer *srv, const char *room_id, const char *requester_id);

/* Reset finished room back to lobby, clearing scores/streaks. Only host allowed. */
bool CkbSrvReturnLobby(CkbGameServer *srv, const char *room_id, const char *requester_id);

/* Injected clock tick (ms). */
void CkbSrvTick(CkbGameServer *srv, int dt_ms);

/* Authoritative answer validation and scoring. */
CkbAnswerResult CkbSrvSubmitAnswer(CkbGameServer *srv, const CkbAnswerMsg *msg);

/* Outbound snapshot builders. */
bool CkbSrvBuildStateMsg(const CkbGameServer *srv, CkbStateMsg *out);
bool CkbSrvBuildQuestionMsg(const CkbGameServer *srv, CkbQuestionMsg *out);
bool CkbSrvBuildScoreboard(const CkbGameServer *srv, CkbScoreboardMsg *out);

const CkbSrvPlayer *CkbSrvFindPlayer(const CkbGameServer *srv, const char *player_id);
const char *CkbAnswerResultText(CkbAnswerResult r);

#endif /* CKB_GAME_SERVER_CORE_H */
