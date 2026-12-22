#include <stdio.h>
#include <string.h>
#include "../src/task3/game_server_core.h"
#include "../src/domain/domain.h"

static int g_pass = 0, g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; printf("[FAIL] %s (line %d)\n", msg, __LINE__); } \
} while (0)

int main(void)
{
    CkbGameServer srv;
    CHECK(CkbSrvCreateRoom(&srv, "ROOM01", "host", "Host", 2, 10000, CKB_KEYWORD_COUNT, 12345u),
          "create room");
    CHECK(srv.phase == CKB_ROOM_LOBBY, "initial phase lobby");
    CHECK(CkbSrvJoin(&srv, "ROOM01", "p2", "Bob", CKB_ROLE_PLAYER), "join player");
    CHECK(CkbSrvJoin(&srv, "ROOM01", "spec1", "Viewer", CKB_ROLE_SPECTATOR), "join spectator");
    CHECK(!CkbSrvJoin(&srv, "WRONG1", "p3", "Eve", CKB_ROLE_PLAYER), "wrong room join rejected");

    CHECK(!CkbSrvStartGame(&srv, "ROOM01", "p2"), "non-host cannot start");
    CHECK(CkbSrvStartGame(&srv, "ROOM01", "host"), "host starts game");
    CHECK(srv.phase == CKB_ROOM_COUNTDOWN, "phase countdown");

    CkbSrvTick(&srv, CKB_SRV_COUNTDOWN_MS);
    CHECK(srv.phase == CKB_ROOM_PLAYING && srv.round_id == 1, "round 1 started");

    char right_ans[32];
    CHECK(CkbKeywordToAscii((int)srv.current_q.keyword_id, right_ans, sizeof(right_ans)),
          "get correct answer ascii");

    /* Spectator must be rejected */
    CkbAnswerMsg spec_msg = { CKB_PROTO_VERSION, "ROOM01", 1, "spec1", "sa1", 1, "" };
    strcpy(spec_msg.answer, right_ans);
    CHECK(CkbSrvSubmitAnswer(&srv, &spec_msg) == CKB_ANS_REJECT_SPECTATOR,
          "spectator rejected");

    /* Wrong room / wrong round / bad version rejected */
    CkbAnswerMsg bad = { CKB_PROTO_VERSION, "OTHER1", 1, "host", "ha0", 1, "" };
    strcpy(bad.answer, right_ans);
    CHECK(CkbSrvSubmitAnswer(&srv, &bad) == CKB_ANS_REJECT_ROOM, "wrong room rejected");
    bad.protocol_version = 2;
    strcpy(bad.room_id, "ROOM01");
    CHECK(CkbSrvSubmitAnswer(&srv, &bad) == CKB_ANS_REJECT_VERSION, "bad version rejected");
    bad.protocol_version = CKB_PROTO_VERSION;
    bad.round_id = 99;
    CHECK(CkbSrvSubmitAnswer(&srv, &bad) == CKB_ANS_REJECT_ROUND, "wrong round rejected");

    /* Host answers correctly */
    CkbAnswerMsg hm = { CKB_PROTO_VERSION, "ROOM01", 1, "host", "ha1", 1, "" };
    strcpy(hm.answer, right_ans);
    CHECK(CkbSrvSubmitAnswer(&srv, &hm) == CKB_ANS_ACCEPTED_CORRECT, "host correct");
    CHECK(CkbSrvSubmitAnswer(&srv, &hm) == CKB_ANS_REJECT_DUPLICATE, "duplicate answer rejected");

    /* Bob answers wrongly -> round ends early because all players answered */
    CkbAnswerMsg bm = { CKB_PROTO_VERSION, "ROOM01", 1, "p2", "ba1", 1, "___invalid___" };
    CHECK(CkbSrvSubmitAnswer(&srv, &bm) == CKB_ANS_ACCEPTED_WRONG, "p2 wrong");
    CHECK(srv.phase == CKB_ROOM_ROUND_END, "round ended after all answered");

    /* Round 2 */
    CkbSrvTick(&srv, CKB_SRV_ROUND_END_MS);
    CHECK(srv.phase == CKB_ROOM_PLAYING && srv.round_id == 2, "round 2 started");
    CHECK(CkbKeywordToAscii((int)srv.current_q.keyword_id, right_ans, sizeof(right_ans)),
          "round 2 answer ascii");

    hm.round_id = 2;
    strcpy(hm.answer_id, "ha2");
    strcpy(hm.answer, right_ans);
    CHECK(CkbSrvSubmitAnswer(&srv, &hm) == CKB_ANS_ACCEPTED_CORRECT, "host streak correct");

    /* Timeout for p2 */
    CkbSrvTick(&srv, 10000);
    CHECK(srv.phase == CKB_ROOM_ROUND_END, "round 2 timeout");

    /* Finish */
    CkbSrvTick(&srv, CKB_SRV_ROUND_END_MS);
    CHECK(srv.phase == CKB_ROOM_FINISHED, "game finished");

    CkbScoreboardMsg sb;
    CHECK(CkbSrvBuildScoreboard(&srv, &sb), "build scoreboard");
    CHECK(sb.count == 2, "spectator excluded from scoreboard");
    CHECK(strcmp(sb.ranking[0].player_id, "host") == 0, "host rank 1");
    CHECK(sb.ranking[0].score == 210, "host score 100 + (100+10)");
    CHECK(sb.ranking[1].score == 0, "p2 score 0");

    CHECK(CkbSrvReturnLobby(&srv, "ROOM01", "host") && srv.phase == CKB_ROOM_LOBBY,
          "return lobby");

    printf("game_server_test: %d ok, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
