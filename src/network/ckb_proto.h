#ifndef CKB_PROTO_H
#define CKB_PROTO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * C Keyword Battle - v1 JSON & MQTT topic protocol codec (M3).
 * Matches docs/資料模型與MQTT協定.md.
 * Pure ISO C11, zero OS/socket/GUI dependencies; strictly validates lengths,
 * protocol_version, room/player IDs, and control characters.
 */

#define CKB_PROTO_VERSION     1
#define CKB_PROTO_MAX_PAYLOAD 2048u
#define CKB_MAX_ROOM_ID       12u
#define CKB_MAX_PLAYER_ID     24u
#define CKB_MAX_NICK          32u
#define CKB_MAX_ANSWER_ID     24u
#define CKB_MAX_ANSWER_TEXT   32u
#define CKB_MAX_PLAYERS       8u
#define CKB_MAX_TOPIC         160u

typedef enum {
    CKB_ROLE_PLAYER = 0,
    CKB_ROLE_SPECTATOR = 1
} CkbRole;

typedef enum {
    CKB_ROOM_LOBBY = 0,
    CKB_ROOM_COUNTDOWN,
    CKB_ROOM_PLAYING,
    CKB_ROOM_ROUND_END,
    CKB_ROOM_FINISHED
} CkbRoomPhase;

typedef struct {
    int protocol_version;
    char room_id[CKB_MAX_ROOM_ID + 1];
    unsigned int round_id;
    char player_id[CKB_MAX_PLAYER_ID + 1];
    char answer_id[CKB_MAX_ANSWER_ID + 1];
    unsigned int question_id;
    char answer[CKB_MAX_ANSWER_TEXT + 1];
} CkbAnswerMsg;

typedef struct {
    int protocol_version;
    char room_id[CKB_MAX_ROOM_ID + 1];
    char player_id[CKB_MAX_PLAYER_ID + 1];
    char nickname[CKB_MAX_NICK + 1];
    CkbRole role;
    bool ready;
    bool online;
} CkbPresenceMsg;

typedef struct {
    unsigned int rank;
    char player_id[CKB_MAX_PLAYER_ID + 1];
    char nickname[CKB_MAX_NICK + 1];
    int score;
    unsigned int correct;
} CkbRankEntry;

typedef struct {
    int protocol_version;
    char room_id[CKB_MAX_ROOM_ID + 1];
    unsigned int round_id;
    unsigned int count;
    CkbRankEntry ranking[CKB_MAX_PLAYERS];
} CkbScoreboardMsg;

typedef struct {
    int protocol_version;
    char room_id[CKB_MAX_ROOM_ID + 1];
    unsigned int round_id;
    unsigned int question_id;
    unsigned int keyword_id;
    unsigned int options[4];
    unsigned int time_limit_ms;
} CkbQuestionMsg;

typedef struct {
    int protocol_version;
    char room_id[CKB_MAX_ROOM_ID + 1];
    CkbRoomPhase phase;
    char host_id[CKB_MAX_PLAYER_ID + 1];
    unsigned int round_id;
    unsigned int total_rounds;
    unsigned int countdown_sec;
} CkbStateMsg;

/* Validators */
bool CkbValidateRoomId(const char *s);
bool CkbValidatePlayerId(const char *s);
bool CkbValidateNickname(const char *s);
bool CkbValidateAnswerId(const char *s);

/* Topic builders */
bool CkbTopicState(char *out, size_t cap, const char *room_id);
bool CkbTopicQuestion(char *out, size_t cap, const char *room_id);
bool CkbTopicScoreboard(char *out, size_t cap, const char *room_id);
bool CkbTopicEvents(char *out, size_t cap, const char *room_id);
bool CkbTopicPresence(char *out, size_t cap, const char *room_id, const char *player_id);
bool CkbTopicAnswer(char *out, size_t cap, const char *room_id, const char *player_id);
bool CkbTopicRoomWildcard(char *out, size_t cap, const char *room_id);

/* JSON encoders (return bytes written excluding NUL, or 0 on error) */
size_t CkbEncodeAnswer(const CkbAnswerMsg *m, char *out, size_t cap);
size_t CkbEncodePresence(const CkbPresenceMsg *m, char *out, size_t cap);
size_t CkbEncodeScoreboard(const CkbScoreboardMsg *m, char *out, size_t cap);
size_t CkbEncodeQuestion(const CkbQuestionMsg *m, char *out, size_t cap);
size_t CkbEncodeState(const CkbStateMsg *m, char *out, size_t cap);

/* JSON decoders (reject oversized payloads, missing fields, unknown protocol_version) */
bool CkbDecodeAnswer(const char *json, size_t len, CkbAnswerMsg *out);
bool CkbDecodePresence(const char *json, size_t len, CkbPresenceMsg *out);
bool CkbDecodeScoreboard(const char *json, size_t len, CkbScoreboardMsg *out);
bool CkbDecodeQuestion(const char *json, size_t len, CkbQuestionMsg *out);
bool CkbDecodeState(const char *json, size_t len, CkbStateMsg *out);

#endif /* CKB_PROTO_H */
