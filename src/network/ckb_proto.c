#include "ckb_proto.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool is_safe_id_char(unsigned char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_' || c == '-';
}

static bool has_bad_json_char(const char *s)
{
    for (const unsigned char *p = (const unsigned char *)s; *p; ++p) {
        if (*p < 0x20u || *p == 0x7Fu || *p == '"' || *p == '\\')
            return true;
    }
    return false;
}

bool CkbValidateRoomId(const char *s)
{
    if (!s) return false;
    size_t n = strlen(s);
    if (n < 4u || n > CKB_MAX_ROOM_ID) return false;
    for (size_t i = 0; i < n; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) return false;
    }
    return true;
}

bool CkbValidatePlayerId(const char *s)
{
    if (!s) return false;
    size_t n = strlen(s);
    if (n < 1u || n > CKB_MAX_PLAYER_ID) return false;
    for (size_t i = 0; i < n; ++i) {
        if (!is_safe_id_char((unsigned char)s[i])) return false;
    }
    return true;
}

bool CkbValidateAnswerId(const char *s)
{
    return CkbValidatePlayerId(s);
}

bool CkbValidateNickname(const char *s)
{
    if (!s) return false;
    size_t n = strlen(s);
    if (n < 1u || n > CKB_MAX_NICK) return false;
    if (has_bad_json_char(s)) return false;
    bool has_non_space = false;
    for (size_t i = 0; i < n; ++i) {
        if ((unsigned char)s[i] != ' ') { has_non_space = true; break; }
    }
    return has_non_space;
}

static bool fmt_topic(char *out, size_t cap, const char *room_id, const char *suffix)
{
    if (!out || cap == 0 || !CkbValidateRoomId(room_id)) return false;
    int n = snprintf(out, cap, "ckb/v1/rooms/%s/%s", room_id, suffix);
    return n > 0 && (size_t)n < cap;
}

bool CkbTopicState(char *out, size_t cap, const char *room_id)
{
    return fmt_topic(out, cap, room_id, "state");
}

bool CkbTopicQuestion(char *out, size_t cap, const char *room_id)
{
    return fmt_topic(out, cap, room_id, "question");
}

bool CkbTopicScoreboard(char *out, size_t cap, const char *room_id)
{
    return fmt_topic(out, cap, room_id, "scoreboard");
}

bool CkbTopicEvents(char *out, size_t cap, const char *room_id)
{
    return fmt_topic(out, cap, room_id, "events");
}

bool CkbTopicRoomWildcard(char *out, size_t cap, const char *room_id)
{
    return fmt_topic(out, cap, room_id, "#");
}

bool CkbTopicPresence(char *out, size_t cap, const char *room_id, const char *player_id)
{
    if (!out || cap == 0 || !CkbValidateRoomId(room_id) || !CkbValidatePlayerId(player_id))
        return false;
    int n = snprintf(out, cap, "ckb/v1/rooms/%s/players/%s/presence", room_id, player_id);
    return n > 0 && (size_t)n < cap;
}

bool CkbTopicAnswer(char *out, size_t cap, const char *room_id, const char *player_id)
{
    if (!out || cap == 0 || !CkbValidateRoomId(room_id) || !CkbValidatePlayerId(player_id))
        return false;
    int n = snprintf(out, cap, "ckb/v1/rooms/%s/players/%s/answer", room_id, player_id);
    return n > 0 && (size_t)n < cap;
}

/* ---- Minimal strict JSON field extractors ---- */

static const char *find_key_value(const char *json, size_t len, const char *key)
{
    char needle[64];
    int klen = snprintf(needle, sizeof(needle), "\"%s\"", key);
    if (klen <= 0 || (size_t)klen >= sizeof(needle)) return NULL;

    const char *end = json + len;
    const char *p = json;
    while (p < end) {
        const char *hit = strstr(p, needle);
        if (!hit || hit >= end) return NULL;
        const char *after = hit + klen;
        while (after < end && (*after == ' ' || *after == '\t' || *after == '\r' || *after == '\n'))
            ++after;
        if (after < end && *after == ':') {
            ++after;
            while (after < end && (*after == ' ' || *after == '\t' || *after == '\r' || *after == '\n'))
                ++after;
            return after;
        }
        p = hit + 1;
    }
    return NULL;
}

static bool json_get_int(const char *json, size_t len, const char *key, long *out)
{
    const char *v = find_key_value(json, len, key);
    if (!v) return false;
    const char *end = json + len;
    if (v >= end) return false;
    char *eptr = NULL;
    long val = strtol(v, &eptr, 10);
    if (eptr == v || eptr > end) return false;
    *out = val;
    return true;
}

static bool json_get_bool(const char *json, size_t len, const char *key, bool *out)
{
    const char *v = find_key_value(json, len, key);
    if (!v) return false;
    size_t rem = (size_t)((json + len) - v);
    if (rem >= 4u && strncmp(v, "true", 4u) == 0) { *out = true; return true; }
    if (rem >= 5u && strncmp(v, "false", 5u) == 0) { *out = false; return true; }
    return false;
}

static bool json_get_str(const char *json, size_t len, const char *key, char *out, size_t cap)
{
    if (!out || cap == 0) return false;
    const char *v = find_key_value(json, len, key);
    if (!v) return false;
    const char *end = json + len;
    if (v >= end || *v != '"') return false;
    ++v;
    size_t i = 0;
    while (v < end && *v != '"') {
        if ((unsigned char)*v < 0x20u || *v == '\\') return false;
        if (i + 1u >= cap) return false;
        out[i++] = *v++;
    }
    if (v >= end || *v != '"') return false;
    out[i] = '\0';
    return true;
}

static bool precheck_json(const char *json, size_t len, char *buf, size_t buf_cap)
{
    if (!json || len == 0 || len > CKB_PROTO_MAX_PAYLOAD || len >= buf_cap) return false;
    memcpy(buf, json, len);
    buf[len] = '\0';
    return buf[0] == '{' && buf[len - 1u] == '}';
}

/* ---- Encoders ---- */

size_t CkbEncodeAnswer(const CkbAnswerMsg *m, char *out, size_t cap)
{
    if (!m || !out || cap == 0) return 0;
    if (!CkbValidateRoomId(m->room_id) || !CkbValidatePlayerId(m->player_id) ||
        !CkbValidateAnswerId(m->answer_id) || has_bad_json_char(m->answer))
        return 0;
    int n = snprintf(out, cap,
        "{\"protocol_version\":%d,\"room_id\":\"%s\",\"round_id\":%u,"
        "\"player_id\":\"%s\",\"answer_id\":\"%s\",\"question_id\":%u,\"answer\":\"%s\"}",
        CKB_PROTO_VERSION, m->room_id, m->round_id,
        m->player_id, m->answer_id, m->question_id, m->answer);
    return (n > 0 && (size_t)n < cap && (size_t)n <= CKB_PROTO_MAX_PAYLOAD) ? (size_t)n : 0;
}

size_t CkbEncodePresence(const CkbPresenceMsg *m, char *out, size_t cap)
{
    if (!m || !out || cap == 0) return 0;
    if (!CkbValidateRoomId(m->room_id) || !CkbValidatePlayerId(m->player_id) ||
        !CkbValidateNickname(m->nickname))
        return 0;
    int n = snprintf(out, cap,
        "{\"protocol_version\":%d,\"room_id\":\"%s\",\"player_id\":\"%s\","
        "\"nickname\":\"%s\",\"role\":%d,\"ready\":%s,\"online\":%s}",
        CKB_PROTO_VERSION, m->room_id, m->player_id, m->nickname,
        (int)m->role, m->ready ? "true" : "false", m->online ? "true" : "false");
    return (n > 0 && (size_t)n < cap && (size_t)n <= CKB_PROTO_MAX_PAYLOAD) ? (size_t)n : 0;
}

size_t CkbEncodeScoreboard(const CkbScoreboardMsg *m, char *out, size_t cap)
{
    if (!m || !out || cap == 0 || !CkbValidateRoomId(m->room_id)) return 0;
    if (m->count > CKB_MAX_PLAYERS) return 0;
    size_t pos = 0;
    int n = snprintf(out, cap,
        "{\"protocol_version\":%d,\"room_id\":\"%s\",\"round_id\":%u,\"ranking\":[",
        CKB_PROTO_VERSION, m->room_id, m->round_id);
    if (n <= 0 || (size_t)n >= cap) return 0;
    pos = (size_t)n;
    for (unsigned int i = 0; i < m->count; ++i) {
        const CkbRankEntry *r = &m->ranking[i];
        if (!CkbValidatePlayerId(r->player_id) || !CkbValidateNickname(r->nickname)) return 0;
        n = snprintf(out + pos, cap - pos,
            "%s{\"rank\":%u,\"player_id\":\"%s\",\"nickname\":\"%s\",\"score\":%d,\"correct\":%u}",
            i ? "," : "", r->rank, r->player_id, r->nickname, r->score, r->correct);
        if (n <= 0 || pos + (size_t)n >= cap) return 0;
        pos += (size_t)n;
    }
    if (pos + 3u > cap) return 0;
    out[pos++] = ']';
    out[pos++] = '}';
    out[pos] = '\0';
    return pos <= CKB_PROTO_MAX_PAYLOAD ? pos : 0;
}

size_t CkbEncodeQuestion(const CkbQuestionMsg *m, char *out, size_t cap)
{
    if (!m || !out || cap == 0 || !CkbValidateRoomId(m->room_id)) return 0;
    int n = snprintf(out, cap,
        "{\"protocol_version\":%d,\"room_id\":\"%s\",\"round_id\":%u,"
        "\"question_id\":%u,\"keyword_id\":%u,\"options\":[%u,%u,%u,%u],\"time_limit_ms\":%u}",
        CKB_PROTO_VERSION, m->room_id, m->round_id, m->question_id, m->keyword_id,
        m->options[0], m->options[1], m->options[2], m->options[3], m->time_limit_ms);
    return (n > 0 && (size_t)n < cap && (size_t)n <= CKB_PROTO_MAX_PAYLOAD) ? (size_t)n : 0;
}

size_t CkbEncodeState(const CkbStateMsg *m, char *out, size_t cap)
{
    if (!m || !out || cap == 0 || !CkbValidateRoomId(m->room_id) ||
        !CkbValidatePlayerId(m->host_id))
        return 0;
    int n = snprintf(out, cap,
        "{\"protocol_version\":%d,\"room_id\":\"%s\",\"phase\":%d,"
        "\"host_id\":\"%s\",\"round_id\":%u,\"total_rounds\":%u,\"countdown_sec\":%u}",
        CKB_PROTO_VERSION, m->room_id, (int)m->phase, m->host_id,
        m->round_id, m->total_rounds, m->countdown_sec);
    return (n > 0 && (size_t)n < cap && (size_t)n <= CKB_PROTO_MAX_PAYLOAD) ? (size_t)n : 0;
}

/* ---- Decoders ---- */

bool CkbDecodeAnswer(const char *json, size_t len, CkbAnswerMsg *out)
{
    if (!out) return false;
    char buf[CKB_PROTO_MAX_PAYLOAD + 1];
    if (!precheck_json(json, len, buf, sizeof(buf))) return false;
    memset(out, 0, sizeof(*out));
    long ver = 0, round_id = 0, qid = 0;
    if (!json_get_int(buf, len, "protocol_version", &ver) || ver != CKB_PROTO_VERSION)
        return false;
    if (!json_get_str(buf, len, "room_id", out->room_id, sizeof(out->room_id)) ||
        !CkbValidateRoomId(out->room_id))
        return false;
    if (!json_get_int(buf, len, "round_id", &round_id) || round_id < 0) return false;
    if (!json_get_str(buf, len, "player_id", out->player_id, sizeof(out->player_id)) ||
        !CkbValidatePlayerId(out->player_id))
        return false;
    if (!json_get_str(buf, len, "answer_id", out->answer_id, sizeof(out->answer_id)) ||
        !CkbValidateAnswerId(out->answer_id))
        return false;
    if (!json_get_int(buf, len, "question_id", &qid) || qid < 0) return false;
    if (!json_get_str(buf, len, "answer", out->answer, sizeof(out->answer))) return false;
    out->protocol_version = (int)ver;
    out->round_id = (unsigned int)round_id;
    out->question_id = (unsigned int)qid;
    return true;
}

bool CkbDecodePresence(const char *json, size_t len, CkbPresenceMsg *out)
{
    if (!out) return false;
    char buf[CKB_PROTO_MAX_PAYLOAD + 1];
    if (!precheck_json(json, len, buf, sizeof(buf))) return false;
    memset(out, 0, sizeof(*out));
    long ver = 0, role = 0;
    if (!json_get_int(buf, len, "protocol_version", &ver) || ver != CKB_PROTO_VERSION)
        return false;
    if (!json_get_str(buf, len, "room_id", out->room_id, sizeof(out->room_id)) ||
        !CkbValidateRoomId(out->room_id))
        return false;
    if (!json_get_str(buf, len, "player_id", out->player_id, sizeof(out->player_id)) ||
        !CkbValidatePlayerId(out->player_id))
        return false;
    if (!json_get_str(buf, len, "nickname", out->nickname, sizeof(out->nickname)) ||
        !CkbValidateNickname(out->nickname))
        return false;
    if (!json_get_int(buf, len, "role", &role) || (role != 0 && role != 1)) return false;
    if (!json_get_bool(buf, len, "ready", &out->ready)) return false;
    if (!json_get_bool(buf, len, "online", &out->online)) return false;
    out->protocol_version = (int)ver;
    out->role = (CkbRole)role;
    return true;
}

bool CkbDecodeScoreboard(const char *json, size_t len, CkbScoreboardMsg *out)
{
    if (!out) return false;
    char buf[CKB_PROTO_MAX_PAYLOAD + 1];
    if (!precheck_json(json, len, buf, sizeof(buf))) return false;
    memset(out, 0, sizeof(*out));
    long ver = 0, round_id = 0;
    if (!json_get_int(buf, len, "protocol_version", &ver) || ver != CKB_PROTO_VERSION)
        return false;
    if (!json_get_str(buf, len, "room_id", out->room_id, sizeof(out->room_id)) ||
        !CkbValidateRoomId(out->room_id))
        return false;
    if (!json_get_int(buf, len, "round_id", &round_id) || round_id < 0) return false;
    out->protocol_version = (int)ver;
    out->round_id = (unsigned int)round_id;

    const char *arr = find_key_value(buf, len, "ranking");
    if (!arr || *arr != '[') return false;
    const char *p = arr + 1;
    const char *end = buf + len;
    while (p < end && out->count < CKB_MAX_PLAYERS) {
        while (p < end && (*p == ' ' || *p == '\t' || *p == ',' || *p == '\r' || *p == '\n'))
            ++p;
        if (p >= end || *p == ']') break;
        if (*p != '{') return false;
        const char *obj_end = strchr(p, '}');
        if (!obj_end || obj_end >= end) return false;
        size_t olen = (size_t)(obj_end - p + 1);
        CkbRankEntry *r = &out->ranking[out->count];
        long rank = 0, score = 0, correct = 0;
        if (!json_get_int(p, olen, "rank", &rank) || rank <= 0) return false;
        if (!json_get_str(p, olen, "player_id", r->player_id, sizeof(r->player_id)) ||
            !CkbValidatePlayerId(r->player_id))
            return false;
        if (!json_get_str(p, olen, "nickname", r->nickname, sizeof(r->nickname)) ||
            !CkbValidateNickname(r->nickname))
            return false;
        if (!json_get_int(p, olen, "score", &score)) return false;
        if (!json_get_int(p, olen, "correct", &correct) || correct < 0) return false;
        r->rank = (unsigned int)rank;
        r->score = (int)score;
        r->correct = (unsigned int)correct;
        out->count++;
        p = obj_end + 1;
    }
    return true;
}

bool CkbDecodeQuestion(const char *json, size_t len, CkbQuestionMsg *out)
{
    if (!out) return false;
    char buf[CKB_PROTO_MAX_PAYLOAD + 1];
    if (!precheck_json(json, len, buf, sizeof(buf))) return false;
    memset(out, 0, sizeof(*out));
    long ver = 0, round_id = 0, qid = 0, kwid = 0, tlim = 0;
    if (!json_get_int(buf, len, "protocol_version", &ver) || ver != CKB_PROTO_VERSION)
        return false;
    if (!json_get_str(buf, len, "room_id", out->room_id, sizeof(out->room_id)) ||
        !CkbValidateRoomId(out->room_id))
        return false;
    if (!json_get_int(buf, len, "round_id", &round_id) || round_id < 0) return false;
    if (!json_get_int(buf, len, "question_id", &qid) || qid < 0) return false;
    if (!json_get_int(buf, len, "keyword_id", &kwid) || kwid < 0) return false;
    if (!json_get_int(buf, len, "time_limit_ms", &tlim) || tlim <= 0) return false;

    const char *arr = find_key_value(buf, len, "options");
    if (!arr || *arr != '[') return false;
    const char *p = arr + 1;
    for (int i = 0; i < 4; ++i) {
        while (*p == ' ' || *p == ',') ++p;
        char *eptr = NULL;
        long ov = strtol(p, &eptr, 10);
        if (eptr == p || ov < 0) return false;
        out->options[i] = (unsigned int)ov;
        p = eptr;
    }
    out->protocol_version = (int)ver;
    out->round_id = (unsigned int)round_id;
    out->question_id = (unsigned int)qid;
    out->keyword_id = (unsigned int)kwid;
    out->time_limit_ms = (unsigned int)tlim;
    return true;
}

bool CkbDecodeState(const char *json, size_t len, CkbStateMsg *out)
{
    if (!out) return false;
    char buf[CKB_PROTO_MAX_PAYLOAD + 1];
    if (!precheck_json(json, len, buf, sizeof(buf))) return false;
    memset(out, 0, sizeof(*out));
    long ver = 0, phase = 0, round_id = 0, total = 0, cd = 0;
    if (!json_get_int(buf, len, "protocol_version", &ver) || ver != CKB_PROTO_VERSION)
        return false;
    if (!json_get_str(buf, len, "room_id", out->room_id, sizeof(out->room_id)) ||
        !CkbValidateRoomId(out->room_id))
        return false;
    if (!json_get_int(buf, len, "phase", &phase) || phase < 0 || phase > CKB_ROOM_FINISHED)
        return false;
    if (!json_get_str(buf, len, "host_id", out->host_id, sizeof(out->host_id)) ||
        !CkbValidatePlayerId(out->host_id))
        return false;
    if (!json_get_int(buf, len, "round_id", &round_id) || round_id < 0) return false;
    if (!json_get_int(buf, len, "total_rounds", &total) || total < 1) return false;
    if (!json_get_int(buf, len, "countdown_sec", &cd) || cd < 0) return false;
    out->protocol_version = (int)ver;
    out->phase = (CkbRoomPhase)phase;
    out->round_id = (unsigned int)round_id;
    out->total_rounds = (unsigned int)total;
    out->countdown_sec = (unsigned int)cd;
    return true;
}
