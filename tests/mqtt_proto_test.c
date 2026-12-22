#include <stdio.h>
#include <string.h>
#include "../src/network/mqtt_packet.h"
#include "../src/network/ckb_proto.h"

static int g_pass = 0, g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; printf("[FAIL] %s (line %d)\n", msg, __LINE__); } \
} while (0)

static void test_remlen(void)
{
    uint32_t cases[] = { 0, 127, 128, 16383, 16384, 2097151, 2097152, 268435455 };
    for (size_t i = 0; i < sizeof(cases)/sizeof(cases[0]); ++i) {
        uint8_t buf[4];
        size_t n = MqttEncodeRemLen(cases[i], buf);
        CHECK(n >= 1 && n <= 4, "encode remlen size");
        uint32_t out = 0;
        int d = MqttDecodeRemLen(buf, n, &out);
        CHECK(d == (int)n && out == cases[i], "decode remlen roundtrip");
    }
    uint8_t bad[4] = { 0x80, 0x80, 0x80, 0x80 };
    uint32_t out = 0;
    CHECK(MqttDecodeRemLen(bad, 4, &out) == -1, "malformed remlen rejected");
    CHECK(MqttEncodeRemLen(268435456u, bad) == 0, "oversized remlen rejected");
}

static void test_mqtt_packets(void)
{
    uint8_t buf[512];
    MqttConnectOpts opts;
    memset(&opts, 0, sizeof(opts));
    opts.client_id = "ckb_test";
    opts.clean_session = true;
    opts.keep_alive_sec = 30;
    opts.will_topic = "ckb/v1/rooms/AB12CD/players/p1/presence";
    const char *will = "{\"online\":false}";
    opts.will_msg = (const uint8_t *)will;
    opts.will_msg_len = strlen(will);
    opts.will_qos = 1;

    size_t n = MqttPktBuildConnect(buf, sizeof(buf), &opts);
    CHECK(n > 10, "CONNECT built");
    CHECK((buf[0] >> 4) == MQTT_PKT_CONNECT, "CONNECT type");
    CHECK(MqttPktReadNext(buf, n) == (int)n, "CONNECT framing");
    CHECK(MqttPktReadNext(buf, n - 1) == 0, "CONNECT incomplete framing");

    uint8_t connack[4] = { 0x20, 0x02, 0x01, 0x00 };
    MqttConnack ca;
    CHECK(MqttPktParseConnack(connack, 4, &ca) && ca.session_present && ca.return_code == 0,
          "CONNACK parse ok");

    size_t sn = MqttPktBuildSubscribe(buf, sizeof(buf), 7, "ckb/v1/rooms/AB12CD/#", 1);
    CHECK(sn > 5 && (buf[0] & 0x0F) == 0x02, "SUBSCRIBE header flags");

    uint8_t suback[5] = { 0x90, 0x03, 0x00, 0x07, 0x01 };
    MqttSuback sa;
    CHECK(MqttPktParseSuback(suback, 5, &sa) && sa.packet_id == 7 && sa.return_code == 1,
          "SUBACK parse ok");

    const char *payload = "{\"ok\":true}";
    size_t pn = MqttPktBuildPublish(buf, sizeof(buf), "ckb/v1/rooms/AB12CD/state",
                                    (const uint8_t *)payload, strlen(payload), 1, false, 42);
    CHECK(pn > 10, "PUBLISH QoS 1 built");
    MqttPublishView pv;
    CHECK(MqttPktParsePublish(buf, pn, &pv), "PUBLISH parse ok");
    CHECK(pv.qos == 1 && pv.packet_id == 42, "PUBLISH qos/pid");
    CHECK(pv.topic_len == strlen("ckb/v1/rooms/AB12CD/state"), "PUBLISH topic len");
    CHECK(pv.payload_len == strlen(payload) && memcmp(pv.payload, payload, pv.payload_len) == 0,
          "PUBLISH payload match");

    CHECK(MqttPktBuildPuback(buf, sizeof(buf), 42) == 4, "PUBACK size");
    CHECK(MqttPktBuildPingreq(buf, sizeof(buf)) == 2, "PINGREQ size");
    CHECK(MqttPktBuildDisconnect(buf, sizeof(buf)) == 2, "DISCONNECT size");
}

static void test_ckb_proto(void)
{
    CHECK(CkbValidateRoomId("AB12CD"), "valid room id");
    CHECK(!CkbValidateRoomId("ab12"), "lowercase room id rejected");
    CHECK(!CkbValidateRoomId("A1"), "short room id rejected");
    CHECK(CkbValidatePlayerId("p_82f1"), "valid player id");
    CHECK(!CkbValidatePlayerId("p/bad"), "slash in player id rejected");
    CHECK(CkbValidateNickname("PlayerA"), "valid nick");
    CHECK(!CkbValidateNickname("   "), "blank nick rejected");
    CHECK(!CkbValidateNickname("bad\"nick"), "quote in nick rejected");

    char topic[CKB_MAX_TOPIC];
    CHECK(CkbTopicAnswer(topic, sizeof(topic), "AB12CD", "p_82f1") &&
          strcmp(topic, "ckb/v1/rooms/AB12CD/players/p_82f1/answer") == 0,
          "topic answer format");

    CkbAnswerMsg am = { CKB_PROTO_VERSION, "AB12CD", 3, "p_82f1", "a_00031", 1204, "static" };
    char json[CKB_PROTO_MAX_PAYLOAD];
    size_t jn = CkbEncodeAnswer(&am, json, sizeof(json));
    CHECK(jn > 0, "encode answer");
    CkbAnswerMsg am2;
    CHECK(CkbDecodeAnswer(json, jn, &am2), "decode answer");
    CHECK(strcmp(am2.answer, "static") == 0 && am2.round_id == 3 && am2.question_id == 1204,
          "answer roundtrip");

    /* Unknown protocol version rejected */
    const char *bad_ver = "{\"protocol_version\":99,\"room_id\":\"AB12CD\",\"round_id\":3,"
                          "\"player_id\":\"p1\",\"answer_id\":\"a1\",\"question_id\":1,\"answer\":\"if\"}";
    CHECK(!CkbDecodeAnswer(bad_ver, strlen(bad_ver), &am2), "bad protocol_version rejected");

    CkbPresenceMsg pm = { CKB_PROTO_VERSION, "AB12CD", "p1", "Alice", CKB_ROLE_PLAYER, true, true };
    jn = CkbEncodePresence(&pm, json, sizeof(json));
    CHECK(jn > 0, "encode presence");
    CkbPresenceMsg pm2;
    CHECK(CkbDecodePresence(json, jn, &pm2) && pm2.ready && pm2.online && pm2.role == CKB_ROLE_PLAYER,
          "decode presence roundtrip");

    CkbScoreboardMsg sm;
    memset(&sm, 0, sizeof(sm));
    sm.protocol_version = CKB_PROTO_VERSION;
    strcpy(sm.room_id, "AB12CD");
    sm.round_id = 3;
    sm.count = 2;
    sm.ranking[0] = (CkbRankEntry){ 1, "p1", "Alice", 210, 2 };
    sm.ranking[1] = (CkbRankEntry){ 2, "p2", "Bob", 100, 1 };
    jn = CkbEncodeScoreboard(&sm, json, sizeof(json));
    CHECK(jn > 0, "encode scoreboard");
    CkbScoreboardMsg sm2;
    CHECK(CkbDecodeScoreboard(json, jn, &sm2) && sm2.count == 2 &&
          sm2.ranking[0].score == 210 && strcmp(sm2.ranking[1].nickname, "Bob") == 0,
          "decode scoreboard roundtrip");

    CkbQuestionMsg qm = { CKB_PROTO_VERSION, "AB12CD", 1, 1, 5, { 1, 5, 10, 20 }, 15000 };
    jn = CkbEncodeQuestion(&qm, json, sizeof(json));
    CHECK(jn > 0, "encode question");
    CkbQuestionMsg qm2;
    CHECK(CkbDecodeQuestion(json, jn, &qm2) && qm2.keyword_id == 5 && qm2.options[2] == 10,
          "decode question roundtrip");

    CkbStateMsg st = { CKB_PROTO_VERSION, "AB12CD", CKB_ROOM_PLAYING, "p1", 2, 5, 12 };
    jn = CkbEncodeState(&st, json, sizeof(json));
    CHECK(jn > 0, "encode state");
    CkbStateMsg st2;
    CHECK(CkbDecodeState(json, jn, &st2) && st2.phase == CKB_ROOM_PLAYING && st2.countdown_sec == 12,
          "decode state roundtrip");
}

int main(void)
{
    test_remlen();
    test_mqtt_packets();
    test_ckb_proto();
    printf("mqtt_proto_test: %d ok, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
