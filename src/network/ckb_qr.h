#ifndef CKB_QR_H
#define CKB_QR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "ckb_proto.h"

/*
 * C Keyword Battle - QR Code join URI & ISO/IEC 18004 QR generator (M3+).
 * Pure ISO C11, zero OS/GUI/external-DLL dependencies.
 * Supports Byte mode, Error Correction Level L, Versions 1..6 (up to 134 bytes).
 */

#define CKB_QR_MAX_SIZE   41  /* Version 6 = 17 + 4*6 = 41 modules */
#define CKB_QR_MAX_URI    160

typedef struct {
    int version;                                 /* 1..6 */
    int size;                                    /* modules per side (21..41) */
    uint8_t modules[CKB_QR_MAX_SIZE * CKB_QR_MAX_SIZE]; /* 1 = dark, 0 = light */
} CkbQrCode;

typedef struct {
    char host[128];
    uint16_t port;
    char room_id[CKB_MAX_ROOM_ID + 1];
    CkbRole role;
    bool has_broker; /* false if shorthand room code only */
} CkbJoinUri;

/* Build canonical URI: ckb://join?host=<h>&port=<p>&room=<R>&role=<player|spectator> */
bool CkbQrBuildJoinUri(const char *host, uint16_t port,
                       const char *room_id, CkbRole role,
                       char *out, size_t cap);

/* Parse full ckb://join?... URI or plain room code (e.g. RM1001). */
bool CkbQrParseJoinUri(const char *text, CkbJoinUri *out);

/* Encode UTF-8/ASCII text into a scannable QR code (ECC Level L, v1..v6). */
bool CkbQrEncode(const char *text, CkbQrCode *out);

/* Query module color at (x, y); out-of-bounds returns false (light). */
bool CkbQrGetModule(const CkbQrCode *qr, int x, int y);

#endif /* CKB_QR_H */
