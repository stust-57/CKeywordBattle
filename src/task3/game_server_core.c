#include "game_server_core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../domain/domain.h"

static void copy_str(char *dst, size_t cap, const char *src)
{
    if (!dst || cap == 0) return;
    snprintf(dst, cap, "%s", src ? src : "");
}

static int find_player_idx(const CkbGameServer *srv, const char *player_id)
{
    if (!srv || !player_id) return -1;
    for (unsigned int i = 0; i < CKB_MAX_PLAYERS; ++i) {
        if (srv->players[i].active && strcmp(srv->players[i].player_id, player_id) == 0)
            return (int)i;
    }
    return -1;
}

static void reset_round_answers(CkbGameServer *srv)
{
    for (unsigned int i = 0; i < CKB_MAX_PLAYERS; ++i)
        srv->players[i].answered_this_round = false;
}

static unsigned int count_active_role(const CkbGameServer *srv, CkbRole role)
{
    unsigned int c = 0;
    for (unsigned int i = 0; i < CKB_MAX_PLAYERS; ++i) {
        if (srv->players[i].active && srv->players[i].role == role) ++c;
    }
    return c;
}

static bool all_players_answered(const CkbGameServer *srv)
{
    unsigned int total = 0, answered = 0;
    for (unsigned int i = 0; i < CKB_MAX_PLAYERS; ++i) {
        if (srv->players[i].active && srv->players[i].role == CKB_ROLE_PLAYER) {
            ++total;
            if (srv->players[i].answered_this_round) ++answered;
        }
    }
    return total > 0 && answered == total;
}

static void begin_next_round(CkbGameServer *srv)
{
    srv->round_id++;
    reset_round_answers(srv);
    unsigned int target = RngNext(&srv->rng) % srv->kw_count;
    QuizMakeChoice(&srv->current_q, target, srv->kw_count, &srv->rng);
    srv->current_q.qid = srv->round_id;
    srv->phase = CKB_ROOM_PLAYING;
    srv->phase_timer_ms = srv->time_limit_ms;
    srv->dirty_state = true;
    srv->dirty_question = true;
}

static bool is_seen_answer(const CkbGameServer *srv, unsigned int round_id,
                           const char *player_id, const char *answer_id)
{
    for (unsigned int i = 0; i < srv->seen_count; ++i) {
        const CkbSeenAnswer *s = &srv->seen[i];
        if (s->round_id == round_id &&
            strcmp(s->player_id, player_id) == 0 &&
            strcmp(s->answer_id, answer_id) == 0)
            return true;
    }
    return false;
}

static void record_seen_answer(CkbGameServer *srv, unsigned int round_id,
                               const char *player_id, const char *answer_id)
{
    CkbSeenAnswer *slot = &srv->seen[srv->seen_head];
    slot->round_id = round_id;
    copy_str(slot->player_id, sizeof(slot->player_id), player_id);
    copy_str(slot->answer_id, sizeof(slot->answer_id), answer_id);
    srv->seen_head = (srv->seen_head + 1u) % CKB_SRV_MAX_SEEN_IDS;
    if (srv->seen_count < CKB_SRV_MAX_SEEN_IDS) srv->seen_count++;
}

bool CkbSrvCreateRoom(CkbGameServer *srv, const char *room_id,
                      const char *host_id, const char *host_nick,
                      unsigned int total_rounds, int time_limit_ms,
                      unsigned int kw_count, unsigned int seed)
{
    if (!srv) return false;
    memset(srv, 0, sizeof(*srv));
    if (!CkbValidateRoomId(room_id) || !CkbValidatePlayerId(host_id) ||
        !CkbValidateNickname(host_nick))
        return false;
    if (total_rounds < 1u || total_rounds > 30u) return false;
    if (time_limit_ms < 3000 || time_limit_ms > 60000) return false;
    if (kw_count < 4u) return false;

    strncpy(srv->room_id, room_id, CKB_MAX_ROOM_ID);
    strncpy(srv->host_id, host_id, CKB_MAX_PLAYER_ID);
    srv->phase = CKB_ROOM_LOBBY;
    srv->total_rounds = total_rounds;
    srv->time_limit_ms = time_limit_ms;
    srv->kw_count = kw_count;
    RngSeed(&srv->rng, seed);

    CkbSrvPlayer *h = &srv->players[0];
    h->active = true;
    strncpy(h->player_id, host_id, CKB_MAX_PLAYER_ID);
    strncpy(h->nickname, host_nick, CKB_MAX_NICK);
    h->role = CKB_ROLE_PLAYER;
    h->ready = true;
    h->online = true;
    srv->player_count = 1u;
    srv->dirty_state = true;
    srv->dirty_scoreboard = true;
    return true;
}

bool CkbSrvJoin(CkbGameServer *srv, const char *room_id,
                const char *player_id, const char *nick, CkbRole role)
{
    if (!srv || !room_id || strcmp(srv->room_id, room_id) != 0) return false;
    if (!CkbValidatePlayerId(player_id) || !CkbValidateNickname(nick)) return false;
    if (role != CKB_ROLE_PLAYER && role != CKB_ROLE_SPECTATOR) return false;

    int existing = find_player_idx(srv, player_id);
    if (existing >= 0) {
        CkbSrvPlayer *p = &srv->players[existing];
        p->online = true;
        strncpy(p->nickname, nick, CKB_MAX_NICK);
        p->nickname[CKB_MAX_NICK] = '\0';
        srv->dirty_scoreboard = true;
        return true;
    }

    int free_idx = -1;
    for (unsigned int i = 0; i < CKB_MAX_PLAYERS; ++i) {
        if (!srv->players[i].active) { free_idx = (int)i; break; }
    }
    if (free_idx < 0) return false;

    CkbSrvPlayer *p = &srv->players[free_idx];
    memset(p, 0, sizeof(*p));
    p->active = true;
    strncpy(p->player_id, player_id, CKB_MAX_PLAYER_ID);
    strncpy(p->nickname, nick, CKB_MAX_NICK);
    p->role = role;
    p->ready = (role == CKB_ROLE_SPECTATOR);
    p->online = true;
    srv->player_count++;
    srv->dirty_scoreboard = true;
    return true;
}

bool CkbSrvLeave(CkbGameServer *srv, const char *room_id, const char *player_id)
{
    if (!srv || !room_id || strcmp(srv->room_id, room_id) != 0) return false;
    int idx = find_player_idx(srv, player_id);
    if (idx < 0) return false;
    srv->players[idx].active = false;
    if (srv->player_count > 0) srv->player_count--;
    if (strcmp(srv->host_id, player_id) == 0) {
        srv->host_id[0] = '\0';
        for (unsigned int i = 0; i < CKB_MAX_PLAYERS; ++i) {
            if (srv->players[i].active && srv->players[i].role == CKB_ROLE_PLAYER) {
                strncpy(srv->host_id, srv->players[i].player_id, CKB_MAX_PLAYER_ID);
                break;
            }
        }
        srv->dirty_state = true;
    }
    srv->dirty_scoreboard = true;
    return true;
}

bool CkbSrvSetReady(CkbGameServer *srv, const char *room_id,
                    const char *player_id, bool ready)
{
    if (!srv || !room_id || strcmp(srv->room_id, room_id) != 0) return false;
    if (srv->phase != CKB_ROOM_LOBBY) return false;
    int idx = find_player_idx(srv, player_id);
    if (idx < 0) return false;
    srv->players[idx].ready = ready;
    return true;
}

bool CkbSrvStartGame(CkbGameServer *srv, const char *room_id, const char *requester_id)
{
    if (!srv || !room_id || strcmp(srv->room_id, room_id) != 0) return false;
    if (srv->phase != CKB_ROOM_LOBBY) return false;
    if (!requester_id || strcmp(srv->host_id, requester_id) != 0) return false;
    if (count_active_role(srv, CKB_ROLE_PLAYER) < 1u) return false;

    for (unsigned int i = 0; i < CKB_MAX_PLAYERS; ++i) {
        srv->players[i].score = 0;
        srv->players[i].correct_count = 0;
        srv->players[i].streak = 0;
        srv->players[i].answered_this_round = false;
    }
    srv->seen_count = 0;
    srv->seen_head = 0;
    srv->round_id = 0;
    srv->phase = CKB_ROOM_COUNTDOWN;
    srv->phase_timer_ms = CKB_SRV_COUNTDOWN_MS;
    srv->dirty_state = true;
    srv->dirty_scoreboard = true;
    return true;
}

bool CkbSrvReturnLobby(CkbGameServer *srv, const char *room_id, const char *requester_id)
{
    if (!srv || !room_id || strcmp(srv->room_id, room_id) != 0) return false;
    if (!requester_id || strcmp(srv->host_id, requester_id) != 0) return false;
    srv->phase = CKB_ROOM_LOBBY;
    srv->round_id = 0;
    srv->phase_timer_ms = 0;
    reset_round_answers(srv);
    srv->dirty_state = true;
    return true;
}

void CkbSrvTick(CkbGameServer *srv, int dt_ms)
{
    if (!srv || dt_ms <= 0) return;
    if (srv->phase == CKB_ROOM_LOBBY || srv->phase == CKB_ROOM_FINISHED) return;

    srv->phase_timer_ms -= dt_ms;
    if (srv->phase_timer_ms > 0) return;

    if (srv->phase == CKB_ROOM_COUNTDOWN) {
        begin_next_round(srv);
    } else if (srv->phase == CKB_ROOM_PLAYING) {
        /* Timeout: unanswered players lose streak */
        for (unsigned int i = 0; i < CKB_MAX_PLAYERS; ++i) {
            if (srv->players[i].active && srv->players[i].role == CKB_ROLE_PLAYER &&
                !srv->players[i].answered_this_round) {
                srv->players[i].streak = 0;
            }
        }
        srv->phase = CKB_ROOM_ROUND_END;
        srv->phase_timer_ms = CKB_SRV_ROUND_END_MS;
        srv->dirty_state = true;
        srv->dirty_scoreboard = true;
    } else if (srv->phase == CKB_ROOM_ROUND_END) {
        if (srv->round_id >= srv->total_rounds) {
            srv->phase = CKB_ROOM_FINISHED;
            srv->phase_timer_ms = 0;
            srv->dirty_state = true;
            srv->dirty_scoreboard = true;
        } else {
            begin_next_round(srv);
        }
    }
}

CkbAnswerResult CkbSrvSubmitAnswer(CkbGameServer *srv, const CkbAnswerMsg *msg)
{
    if (!srv || !msg) return CKB_ANS_REJECT_VERSION;
    if (msg->protocol_version != CKB_PROTO_VERSION) return CKB_ANS_REJECT_VERSION;
    if (strcmp(srv->room_id, msg->room_id) != 0) return CKB_ANS_REJECT_ROOM;
    if (srv->phase != CKB_ROOM_PLAYING) return CKB_ANS_REJECT_PHASE;
    if (srv->phase_timer_ms <= 0) return CKB_ANS_REJECT_EXPIRED;
    if (msg->round_id != srv->round_id) return CKB_ANS_REJECT_ROUND;

    int idx = find_player_idx(srv, msg->player_id);
    if (idx < 0) return CKB_ANS_REJECT_PLAYER;
    CkbSrvPlayer *p = &srv->players[idx];
    if (p->role == CKB_ROLE_SPECTATOR) return CKB_ANS_REJECT_SPECTATOR;

    if (is_seen_answer(srv, msg->round_id, msg->player_id, msg->answer_id) ||
        p->answered_this_round)
        return CKB_ANS_REJECT_DUPLICATE;

    record_seen_answer(srv, msg->round_id, msg->player_id, msg->answer_id);
    p->answered_this_round = true;

    char expected[32];
    bool ok = CkbKeywordToAscii((int)srv->current_q.keyword_id, expected, sizeof(expected));
    bool correct = ok && QuizCheckGuessText(expected, msg->answer);

    if (correct) {
        unsigned int bonus = p->streak * 10u;
        if (bonus > 50u) bonus = 50u;
        p->score += 100 + (int)bonus;
        p->correct_count++;
        p->streak++;
    } else {
        p->streak = 0;
    }

    srv->dirty_scoreboard = true;
    if (all_players_answered(srv)) {
        srv->phase = CKB_ROOM_ROUND_END;
        srv->phase_timer_ms = CKB_SRV_ROUND_END_MS;
        srv->dirty_state = true;
    }
    return correct ? CKB_ANS_ACCEPTED_CORRECT : CKB_ANS_ACCEPTED_WRONG;
}

bool CkbSrvBuildStateMsg(const CkbGameServer *srv, CkbStateMsg *out)
{
    if (!srv || !out) return false;
    memset(out, 0, sizeof(*out));
    out->protocol_version = CKB_PROTO_VERSION;
    copy_str(out->room_id, sizeof(out->room_id), srv->room_id);
    out->phase = srv->phase;
    copy_str(out->host_id, sizeof(out->host_id), srv->host_id);
    out->round_id = srv->round_id;
    out->total_rounds = srv->total_rounds;
    out->countdown_sec = (srv->phase_timer_ms > 0)
        ? (unsigned int)((srv->phase_timer_ms + 999) / 1000) : 0u;
    return true;
}

bool CkbSrvBuildQuestionMsg(const CkbGameServer *srv, CkbQuestionMsg *out)
{
    if (!srv || !out) return false;
    memset(out, 0, sizeof(*out));
    out->protocol_version = CKB_PROTO_VERSION;
    copy_str(out->room_id, sizeof(out->room_id), srv->room_id);
    out->round_id = srv->round_id;
    out->question_id = srv->current_q.qid;
    out->keyword_id = srv->current_q.keyword_id;
    for (int i = 0; i < 4; ++i) out->options[i] = srv->current_q.options[i];
    out->time_limit_ms = (unsigned int)(srv->phase_timer_ms > 0 ? srv->phase_timer_ms : srv->time_limit_ms);
    return true;
}

static int cmp_rank(const void *a, const void *b)
{
    const CkbRankEntry *ra = (const CkbRankEntry *)a;
    const CkbRankEntry *rb = (const CkbRankEntry *)b;
    if (rb->score != ra->score) return rb->score - ra->score;
    if (rb->correct != ra->correct) return (rb->correct > ra->correct) ? 1 : -1;
    return strcmp(ra->player_id, rb->player_id);
}

bool CkbSrvBuildScoreboard(const CkbGameServer *srv, CkbScoreboardMsg *out)
{
    if (!srv || !out) return false;
    memset(out, 0, sizeof(*out));
    out->protocol_version = CKB_PROTO_VERSION;
    copy_str(out->room_id, sizeof(out->room_id), srv->room_id);
    out->round_id = srv->round_id;

    for (unsigned int i = 0; i < CKB_MAX_PLAYERS; ++i) {
        if (srv->players[i].active && srv->players[i].role == CKB_ROLE_PLAYER) {
            CkbRankEntry *e = &out->ranking[out->count++];
            strncpy(e->player_id, srv->players[i].player_id, CKB_MAX_PLAYER_ID);
            strncpy(e->nickname, srv->players[i].nickname, CKB_MAX_NICK);
            e->score = srv->players[i].score;
            e->correct = srv->players[i].correct_count;
        }
    }
    if (out->count > 1u) qsort(out->ranking, out->count, sizeof(CkbRankEntry), cmp_rank);
    for (unsigned int i = 0; i < out->count; ++i) out->ranking[i].rank = i + 1u;
    return true;
}

const CkbSrvPlayer *CkbSrvFindPlayer(const CkbGameServer *srv, const char *player_id)
{
    int idx = find_player_idx(srv, player_id);
    return (idx >= 0) ? &srv->players[idx] : NULL;
}

const char *CkbAnswerResultText(CkbAnswerResult r)
{
    switch (r) {
    case CKB_ANS_ACCEPTED_CORRECT: return "correct";
    case CKB_ANS_ACCEPTED_WRONG:   return "wrong";
    case CKB_ANS_REJECT_VERSION:   return "bad_version";
    case CKB_ANS_REJECT_ROOM:      return "wrong_room";
    case CKB_ANS_REJECT_PHASE:     return "bad_phase";
    case CKB_ANS_REJECT_ROUND:     return "wrong_round";
    case CKB_ANS_REJECT_PLAYER:    return "not_in_room";
    case CKB_ANS_REJECT_SPECTATOR: return "spectator_readonly";
    case CKB_ANS_REJECT_DUPLICATE: return "duplicate";
    case CKB_ANS_REJECT_EXPIRED:   return "expired";
    default:                       return "unknown";
    }
}
