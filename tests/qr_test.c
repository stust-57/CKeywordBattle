#include <stdio.h>
#include <string.h>
#include "../src/network/ckb_qr.h"

static int g_pass = 0, g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; printf("[FAIL] %s (line %d)\n", msg, __LINE__); } \
} while (0)

int main(void)
{
    char uri[CKB_QR_MAX_URI];
    CHECK(CkbQrBuildJoinUri("192.168.1.10", 1883, "RM1001", CKB_ROLE_PLAYER,
                            uri, sizeof(uri)), "build player uri");
    CHECK(strcmp(uri, "ckb://join?host=192.168.1.10&port=1883&room=RM1001&role=player") == 0,
          "uri format exact");

    CkbJoinUri parsed;
    CHECK(CkbQrParseJoinUri(uri, &parsed), "parse full uri");
    CHECK(parsed.has_broker && strcmp(parsed.host, "192.168.1.10") == 0 &&
          parsed.port == 1883 && strcmp(parsed.room_id, "RM1001") == 0 &&
          parsed.role == CKB_ROLE_PLAYER, "parsed fields match");

    CHECK(CkbQrBuildJoinUri("broker.local", 8883, "AB12CD", CKB_ROLE_SPECTATOR,
                            uri, sizeof(uri)), "build spectator uri");
    CHECK(CkbQrParseJoinUri(uri, &parsed) && parsed.role == CKB_ROLE_SPECTATOR &&
          parsed.port == 8883, "parse spectator uri");

    /* Shorthand room code with whitespace & lowercase */
    CHECK(CkbQrParseJoinUri("  rm9999 \n", &parsed) && !parsed.has_broker &&
          strcmp(parsed.room_id, "RM9999") == 0, "shorthand room code");

    /* Invalid inputs rejected */
    CHECK(!CkbQrParseJoinUri("http://example.com", &parsed), "reject foreign scheme");
    CHECK(!CkbQrParseJoinUri("ckb://join?host=127.0.0.1&port=99999&room=RM1001", &parsed),
          "reject invalid port");
    CHECK(!CkbQrParseJoinUri("ckb://join?host=bad host&port=1883&room=RM1001", &parsed),
          "reject bad host");
    CHECK(!CkbQrParseJoinUri("ckb://join?host=127.0.0.1&port=1883&room=RM1001&role=admin", &parsed),
          "reject bad role");
    CHECK(!CkbQrParseJoinUri("A1", &parsed), "reject short shorthand");

    /* QR encoding sanity checks */
    CkbQrCode qr;
    CHECK(CkbQrEncode("RM1001", &qr), "encode short qr");
    CHECK(qr.version == 1 && qr.size == 21, "short uses version 1");
    /* Check top-left finder pattern outer ring (dark) */
    CHECK(CkbQrGetModule(&qr, 0, 0) && CkbQrGetModule(&qr, 6, 0) &&
          CkbQrGetModule(&qr, 0, 6) && !CkbQrGetModule(&qr, 1, 1) &&
          CkbQrGetModule(&qr, 3, 3), "finder pattern top-left intact");
    /* Dark module at (8, size-8) */
    CHECK(CkbQrGetModule(&qr, 8, qr.size - 8), "dark module present");
    /* Out-of-bounds is light */
    CHECK(!CkbQrGetModule(&qr, -1, 0) && !CkbQrGetModule(&qr, qr.size, 0),
          "oob is light");

    CHECK(CkbQrBuildJoinUri("192.168.1.10", 1883, "RM1001", CKB_ROLE_PLAYER,
                            uri, sizeof(uri)), "rebuild uri for qr");
    CHECK(CkbQrEncode(uri, &qr), "encode join uri qr");
    CHECK(qr.version >= 3 && qr.version <= 6, "uri fits v3..v6");
    CHECK(CkbQrGetModule(&qr, 0, 0) && CkbQrGetModule(&qr, qr.size - 1, 0) &&
          CkbQrGetModule(&qr, 0, qr.size - 1), "all 3 finder corners dark");

    CHECK(!CkbQrEncode("", &qr), "empty string rejected");

    printf("qr_test: %d ok, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
