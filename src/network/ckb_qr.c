#include "ckb_qr.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ================= Join URI encode / decode ================= */

static bool is_safe_host_char(unsigned char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_' || c == ':';
}

bool CkbQrBuildJoinUri(const char *host, uint16_t port,
                       const char *room_id, CkbRole role,
                       char *out, size_t cap)
{
    if (!out || cap == 0 || !CkbValidateRoomId(room_id)) return false;
    if (!host || !host[0] || port == 0) return false;
    for (const unsigned char *p = (const unsigned char *)host; *p; ++p) {
        if (!is_safe_host_char(*p)) return false;
    }
    int n = snprintf(out, cap, "ckb://join?host=%s&port=%u&room=%s&role=%s",
                     host, (unsigned int)port, room_id,
                     (role == CKB_ROLE_SPECTATOR) ? "spectator" : "player");
    return n > 0 && (size_t)n < cap;
}

static bool parse_kv(const char *query, const char *key, char *out, size_t cap)
{
    size_t klen = strlen(key);
    const char *p = query;
    while (*p) {
        const char *amp = strchr(p, '&');
        size_t seg_len = amp ? (size_t)(amp - p) : strlen(p);
        if (seg_len > klen + 1 && strncmp(p, key, klen) == 0 && p[klen] == '=') {
            size_t vlen = seg_len - (klen + 1);
            if (vlen >= cap) return false;
            memcpy(out, p + klen + 1, vlen);
            out[vlen] = '\0';
            return true;
        }
        if (!amp) break;
        p = amp + 1;
    }
    return false;
}

bool CkbQrParseJoinUri(const char *text, CkbJoinUri *out)
{
    if (!text || !out) return false;
    memset(out, 0, sizeof(*out));

    /* Copy and trim whitespace */
    char buf[CKB_QR_MAX_URI + 1];
    size_t n = strlen(text);
    while (n > 0 && (text[n - 1] == ' ' || text[n - 1] == '\t' ||
                     text[n - 1] == '\r' || text[n - 1] == '\n'))
        --n;
    size_t start = 0;
    while (start < n && (text[start] == ' ' || text[start] == '\t' ||
                         text[start] == '\r' || text[start] == '\n'))
        ++start;
    n -= start;
    if (n == 0 || n >= sizeof(buf)) return false;
    memcpy(buf, text + start, n);
    buf[n] = '\0';

    const char *prefix = "ckb://join?";
    if (strncmp(buf, prefix, strlen(prefix)) == 0) {
        const char *q = buf + strlen(prefix);
        char port_s[16], role_s[16];
        if (!parse_kv(q, "room", out->room_id, sizeof(out->room_id))) return false;
        for (char *c = out->room_id; *c; ++c) *c = (char)toupper((unsigned char)*c);
        if (!CkbValidateRoomId(out->room_id)) return false;

        if (!parse_kv(q, "host", out->host, sizeof(out->host)) || !out->host[0])
            return false;
        for (const unsigned char *p = (const unsigned char *)out->host; *p; ++p) {
            if (!is_safe_host_char(*p)) return false;
        }

        if (!parse_kv(q, "port", port_s, sizeof(port_s))) return false;
        char *ep = NULL;
        long port = strtol(port_s, &ep, 10);
        if (ep == port_s || *ep != '\0' || port < 1 || port > 65535) return false;
        out->port = (uint16_t)port;

        out->role = CKB_ROLE_PLAYER;
        if (parse_kv(q, "role", role_s, sizeof(role_s))) {
            if (strcmp(role_s, "spectator") == 0) out->role = CKB_ROLE_SPECTATOR;
            else if (strcmp(role_s, "player") != 0) return false;
        }
        out->has_broker = true;
        return true;
    }

    /* Shorthand: room code only */
    for (size_t i = 0; i < n; ++i) buf[i] = (char)toupper((unsigned char)buf[i]);
    if (CkbValidateRoomId(buf)) {
        memcpy(out->room_id, buf, n + 1);
        out->role = CKB_ROLE_PLAYER;
        out->has_broker = false;
        return true;
    }
    return false;
}

/* ================= ISO/IEC 18004 QR Encoder (ECC-L, v1..v6) ================= */

/* Version parameters for single-block / two-block ECC Level L (ISO/IEC 18004 Table 9) */
typedef struct {
    int version;
    int size;
    int data_codewords;
    int ecc_per_block;
    int num_blocks;
    int align_pos; /* 0 if none (v1) */
} QrVerSpec;

static const QrVerSpec s_ver[6] = {
    { 1, 21,  19,  7, 1,  0 },
    { 2, 25,  34, 10, 1, 18 },
    { 3, 29,  55, 15, 1, 22 },
    { 4, 33,  80, 20, 1, 26 },
    { 5, 37, 108, 26, 1, 30 },
    { 6, 41, 136, 18, 2, 34 },
};

static uint8_t gf_mul(uint8_t x, uint8_t y)
{
    uint8_t z = 0;
    for (int i = 7; i >= 0; --i) {
        z = (uint8_t)((z << 1) ^ ((z >> 7) * 0x11Du));
        z = (uint8_t)(z ^ (((y >> i) & 1u) * x));
    }
    return z;
}

static void rs_compute_divisor(int degree, uint8_t *out)
{
    memset(out, 0, (size_t)degree);
    out[degree - 1] = 1;
    uint8_t root = 1;
    for (int i = 0; i < degree; ++i) {
        for (int j = 0; j < degree; ++j) {
            out[j] = gf_mul(out[j], root);
            if (j + 1 < degree) out[j] ^= out[j + 1];
        }
        root = gf_mul(root, 0x02);
    }
}

static void rs_compute_remainder(const uint8_t *data, int data_len,
                                 const uint8_t *gen, int degree, uint8_t *out)
{
    memset(out, 0, (size_t)degree);
    for (int i = 0; i < data_len; ++i) {
        uint8_t factor = (uint8_t)(data[i] ^ out[0]);
        memmove(out, out + 1, (size_t)(degree - 1));
        out[degree - 1] = 0;
        for (int j = 0; j < degree; ++j)
            out[j] ^= gf_mul(gen[j], factor);
    }
}

static void set_mod(uint8_t *m, uint8_t *isfn, int sz, int x, int y, bool dark, bool fn)
{
    if (x < 0 || y < 0 || x >= sz || y >= sz) return;
    m[y * sz + x] = dark ? 1u : 0u;
    if (fn && isfn) isfn[y * sz + x] = 1u;
}

static bool get_mod(const uint8_t *m, int sz, int x, int y)
{
    if (x < 0 || y < 0 || x >= sz || y >= sz) return false;
    return m[y * sz + x] != 0u;
}

static void draw_finder(uint8_t *m, uint8_t *isfn, int sz, int cx, int cy)
{
    for (int dy = -4; dy <= 4; ++dy) {
        for (int dx = -4; dx <= 4; ++dx) {
            int dist = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
            bool dark = (dist != 2 && dist != 4);
            set_mod(m, isfn, sz, cx + dx, cy + dy, dark, true);
        }
    }
}

static void draw_alignment(uint8_t *m, uint8_t *isfn, int sz, int cx, int cy)
{
    for (int dy = -2; dy <= 2; ++dy) {
        for (int dx = -2; dx <= 2; ++dx) {
            int dist = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
            set_mod(m, isfn, sz, cx + dx, cy + dy, dist != 1, true);
        }
    }
}

static void draw_function_patterns(uint8_t *m, uint8_t *isfn, const QrVerSpec *vs)
{
    int sz = vs->size;
    /* Timing patterns */
    for (int i = 0; i < sz; ++i) {
        set_mod(m, isfn, sz, 6, i, (i % 2) == 0, true);
        set_mod(m, isfn, sz, i, 6, (i % 2) == 0, true);
    }
    /* Finder patterns + separators */
    draw_finder(m, isfn, sz, 3, 3);
    draw_finder(m, isfn, sz, sz - 4, 3);
    draw_finder(m, isfn, sz, 3, sz - 4);

    /* Alignment pattern (versions 2..6 have single inner alignment at (align_pos, align_pos)) */
    if (vs->align_pos > 0)
        draw_alignment(m, isfn, sz, vs->align_pos, vs->align_pos);

    /* Dark module */
    set_mod(m, isfn, sz, 8, sz - 8, true, true);

    /* Reserve format info modules */
    for (int i = 0; i <= 5; ++i) {
        set_mod(m, isfn, sz, 8, i, false, true);
        set_mod(m, isfn, sz, i, 8, false, true);
    }
    set_mod(m, isfn, sz, 8, 7, false, true);
    set_mod(m, isfn, sz, 8, 8, false, true);
    set_mod(m, isfn, sz, 7, 8, false, true);
    for (int i = 0; i < 8; ++i) set_mod(m, isfn, sz, sz - 1 - i, 8, false, true);
    for (int i = 0; i < 7; ++i) set_mod(m, isfn, sz, 8, sz - 7 + i, false, true);
}

static void draw_format_bits(uint8_t *m, int sz, int mask)
{
    /* ECC Level L = format bits 01 */
    int data = (1 << 3) | mask;
    int rem = data;
    for (int i = 0; i < 10; ++i)
        rem = (rem << 1) ^ (((rem >> 9) & 1) * 0x537);
    int bits = ((data << 10) | rem) ^ 0x5412;

    for (int i = 0; i <= 5; ++i) set_mod(m, NULL, sz, 8, i, ((bits >> i) & 1) != 0, false);
    set_mod(m, NULL, sz, 8, 7, ((bits >> 6) & 1) != 0, false);
    set_mod(m, NULL, sz, 8, 8, ((bits >> 7) & 1) != 0, false);
    set_mod(m, NULL, sz, 7, 8, ((bits >> 8) & 1) != 0, false);
    for (int i = 9; i < 15; ++i) set_mod(m, NULL, sz, 14 - i, 8, ((bits >> i) & 1) != 0, false);

    for (int i = 0; i < 8; ++i) set_mod(m, NULL, sz, sz - 1 - i, 8, ((bits >> i) & 1) != 0, false);
    for (int i = 8; i < 15; ++i) set_mod(m, NULL, sz, 8, sz - 15 + i, ((bits >> i) & 1) != 0, false);
    set_mod(m, NULL, sz, 8, sz - 8, true, false);
}

static void append_bits(uint8_t *dst, int *bit_len, uint32_t val, int nbits)
{
    for (int i = nbits - 1; i >= 0; --i) {
        int byte_idx = *bit_len / 8;
        int bit_off = 7 - (*bit_len % 8);
        if ((val >> i) & 1u)
            dst[byte_idx] |= (uint8_t)(1u << bit_off);
        (*bit_len)++;
    }
}

static void apply_mask(uint8_t *m, const uint8_t *isfn, int sz, int mask)
{
    for (int y = 0; y < sz; ++y) {
        for (int x = 0; x < sz; ++x) {
            if (isfn[y * sz + x]) continue;
            bool inv = false;
            switch (mask) {
            case 0: inv = ((x + y) % 2) == 0; break;
            case 1: inv = (y % 2) == 0; break;
            case 2: inv = (x % 3) == 0; break;
            case 3: inv = ((x + y) % 3) == 0; break;
            case 4: inv = ((x / 3 + y / 2) % 2) == 0; break;
            case 5: inv = ((x * y) % 2 + (x * y) % 3) == 0; break;
            case 6: inv = (((x * y) % 2 + (x * y) % 3) % 2) == 0; break;
            case 7: inv = (((x + y) % 2 + (x * y) % 3) % 2) == 0; break;
            }
            if (inv) m[y * sz + x] ^= 1u;
        }
    }
}

static int penalty_score(const uint8_t *m, int sz)
{
    int pen = 0;
    /* Adjacent modules in row/col */
    for (int y = 0; y < sz; ++y) {
        int run = 1;
        for (int x = 1; x < sz; ++x) {
            if (get_mod(m, sz, x, y) == get_mod(m, sz, x - 1, y)) {
                run++;
                if (run == 5) pen += 3;
                else if (run > 5) pen += 1;
            } else run = 1;
        }
    }
    for (int x = 0; x < sz; ++x) {
        int run = 1;
        for (int y = 1; y < sz; ++y) {
            if (get_mod(m, sz, x, y) == get_mod(m, sz, x, y - 1)) {
                run++;
                if (run == 5) pen += 3;
                else if (run > 5) pen += 1;
            } else run = 1;
        }
    }
    /* 2x2 blocks */
    for (int y = 0; y < sz - 1; ++y) {
        for (int x = 0; x < sz - 1; ++x) {
            bool c = get_mod(m, sz, x, y);
            if (c == get_mod(m, sz, x + 1, y) &&
                c == get_mod(m, sz, x, y + 1) &&
                c == get_mod(m, sz, x + 1, y + 1))
                pen += 3;
        }
    }
    /* Dark ratio balance */
    int dark = 0;
    for (int i = 0; i < sz * sz; ++i) dark += m[i];
    int total = sz * sz;
    int k = abs(dark * 20 - total * 10) / total;
    pen += k * 10;
    return pen;
}

bool CkbQrEncode(const char *text, CkbQrCode *out)
{
    if (!text || !out) return false;
    size_t len = strlen(text);
    if (len == 0) return false;

    /* Pick smallest version that fits Byte mode: 4 (mode) + 8 (len) + 8*len bits */
    const QrVerSpec *vs = NULL;
    for (int i = 0; i < 6; ++i) {
        if (len + 2 <= (size_t)s_ver[i].data_codewords) { vs = &s_ver[i]; break; }
    }
    if (!vs) return false;

    uint8_t data[140];
    memset(data, 0, sizeof(data));
    int bit_len = 0;
    append_bits(data, &bit_len, 0x4u, 4);        /* Byte mode */
    append_bits(data, &bit_len, (uint32_t)len, 8);
    for (size_t i = 0; i < len; ++i)
        append_bits(data, &bit_len, (uint8_t)text[i], 8);

    int cap_bits = vs->data_codewords * 8;
    int term = cap_bits - bit_len;
    if (term > 4) term = 4;
    append_bits(data, &bit_len, 0u, term);
    while (bit_len % 8 != 0) append_bits(data, &bit_len, 0u, 1);

    uint8_t pad = 0xEC;
    while (bit_len < cap_bits) {
        append_bits(data, &bit_len, pad, 8);
        pad = (pad == 0xEC) ? 0x11 : 0xEC;
    }

    /* Reed-Solomon ECC + interleave (all blocks equal size for v1..v6 ECC-L) */
    uint8_t gen[32];
    rs_compute_divisor(vs->ecc_per_block, gen);
    int bdata = vs->data_codewords / vs->num_blocks;
    uint8_t ecc[2][32];
    for (int b = 0; b < vs->num_blocks; ++b)
        rs_compute_remainder(data + b * bdata, bdata, gen, vs->ecc_per_block, ecc[b]);

    uint8_t final_bytes[180];
    int fpos = 0;
    for (int i = 0; i < bdata; ++i)
        for (int b = 0; b < vs->num_blocks; ++b)
            final_bytes[fpos++] = data[b * bdata + i];
    for (int i = 0; i < vs->ecc_per_block; ++i)
        for (int b = 0; b < vs->num_blocks; ++b)
            final_bytes[fpos++] = ecc[b][i];

    /* Build base matrix */
    memset(out, 0, sizeof(*out));
    out->version = vs->version;
    out->size = vs->size;
    int sz = vs->size;

    uint8_t base[CKB_QR_MAX_SIZE * CKB_QR_MAX_SIZE];
    uint8_t isfn[CKB_QR_MAX_SIZE * CKB_QR_MAX_SIZE];
    memset(base, 0, sizeof(base));
    memset(isfn, 0, sizeof(isfn));
    draw_function_patterns(base, isfn, vs);

    /* Place data bits (zigzag right-to-left) */
    int bit_idx = 0;
    int total_bits = fpos * 8;
    for (int right = sz - 1; right >= 1; right -= 2) {
        if (right == 6) right = 5;
        for (int vert = 0; vert < sz; ++vert) {
            for (int j = 0; j < 2; ++j) {
                int x = right - j;
                bool upward = ((right + 1) & 2) == 0;
                int y = upward ? (sz - 1 - vert) : vert;
                if (!isfn[y * sz + x] && bit_idx < total_bits) {
                    bool dark = ((final_bytes[bit_idx >> 3] >> (7 - (bit_idx & 7))) & 1u) != 0;
                    set_mod(base, NULL, sz, x, y, dark, false);
                    bit_idx++;
                }
            }
        }
    }

    /* Evaluate all 8 mask patterns and pick lowest penalty */
    int best_mask = 0;
    int best_pen = 0x7FFFFFFF;
    uint8_t trial[CKB_QR_MAX_SIZE * CKB_QR_MAX_SIZE];
    for (int mask = 0; mask < 8; ++mask) {
        memcpy(trial, base, sizeof(trial));
        apply_mask(trial, isfn, sz, mask);
        draw_format_bits(trial, sz, mask);
        int pen = penalty_score(trial, sz);
        if (pen < best_pen) {
            best_pen = pen;
            best_mask = mask;
            memcpy(out->modules, trial, sizeof(out->modules));
        }
    }
    (void)best_mask;
    return true;
}

bool CkbQrGetModule(const CkbQrCode *qr, int x, int y)
{
    if (!qr || x < 0 || y < 0 || x >= qr->size || y >= qr->size) return false;
    return qr->modules[y * qr->size + x] != 0u;
}
