#include "mqtt_packet.h"

#include <limits.h>
#include <string.h>

static bool put_u16(uint8_t *out, size_t cap, size_t *pos, uint16_t v)
{
    if (*pos + 2 > cap) return false;
    out[(*pos)++] = (uint8_t)((v >> 8) & 0xFFu);
    out[(*pos)++] = (uint8_t)(v & 0xFFu);
    return true;
}

static bool put_str(uint8_t *out, size_t cap, size_t *pos, const char *s)
{
    if (!s) return false;
    size_t n = strlen(s);
    if (n > 65535u) return false;
    if (!put_u16(out, cap, pos, (uint16_t)n)) return false;
    if (*pos + n > cap) return false;
    if (n > 0) memcpy(out + *pos, s, n);
    *pos += n;
    return true;
}

static bool put_bytes_prefixed(uint8_t *out, size_t cap, size_t *pos,
                               const uint8_t *data, size_t len)
{
    if (len > 65535u) return false;
    if (!put_u16(out, cap, pos, (uint16_t)len)) return false;
    if (*pos + len > cap) return false;
    if (len > 0) {
        if (!data) return false;
        memcpy(out + *pos, data, len);
    }
    *pos += len;
    return true;
}

static size_t finalize_packet(uint8_t *out, size_t cap, uint8_t header,
                              const uint8_t *body, size_t body_len)
{
    if (body_len > 268435455u) return 0;
    uint8_t rl[4];
    size_t rl_len = MqttEncodeRemLen((uint32_t)body_len, rl);
    if (rl_len == 0) return 0;
    size_t total = 1u + rl_len + body_len;
    if (total > cap) return 0;
    out[0] = header;
    memcpy(out + 1, rl, rl_len);
    if (body_len > 0) memcpy(out + 1 + rl_len, body, body_len);
    return total;
}

size_t MqttEncodeRemLen(uint32_t value, uint8_t out[4])
{
    if (value > 268435455u) return 0;
    size_t i = 0;
    do {
        uint8_t byte = (uint8_t)(value % 128u);
        value /= 128u;
        if (value > 0u) byte |= 0x80u;
        out[i++] = byte;
    } while (value > 0u && i < 4u);
    return i;
}

int MqttDecodeRemLen(const uint8_t *buf, size_t len, uint32_t *out_value)
{
    if (!buf || !out_value) return -1;
    uint32_t mult = 1u;
    uint32_t value = 0u;
    for (size_t i = 0; i < 4u; ++i) {
        if (i >= len) return 0;
        uint8_t byte = buf[i];
        value += (uint32_t)(byte & 127u) * mult;
        if ((byte & 128u) == 0u) {
            *out_value = value;
            return (int)(i + 1u);
        }
        if (i == 3u) return -1; /* malformed remaining length (> 4 bytes) */
        mult *= 128u;
    }
    return -1;
}

int MqttPktReadNext(const uint8_t *buf, size_t len)
{
    if (!buf || len < 2u) return 0;
    uint32_t rem_len = 0;
    int rl_bytes = MqttDecodeRemLen(buf + 1, len - 1u, &rem_len);
    if (rl_bytes <= 0) return rl_bytes;
    size_t total = 1u + (size_t)rl_bytes + (size_t)rem_len;
    if (total > (size_t)INT_MAX) return -1;
    if (len < total) return 0;
    return (int)total;
}

size_t MqttPktBuildConnect(uint8_t *out, size_t cap, const MqttConnectOpts *opts)
{
    if (!out || !opts || !opts->client_id || opts->client_id[0] == '\0') return 0;
    if (opts->will_qos > 2u) return 0;

    uint8_t body[1024];
    size_t pos = 0;

    /* Protocol Name "MQTT" + Level 4 (3.1.1) */
    if (!put_str(body, sizeof(body), &pos, "MQTT")) return 0;
    if (pos + 4 > sizeof(body)) return 0;
    body[pos++] = 4u;

    uint8_t flags = 0;
    if (opts->clean_session) flags |= 0x02u;
    if (opts->will_topic && opts->will_topic[0] != '\0') {
        flags |= 0x04u;
        flags |= (uint8_t)((opts->will_qos & 0x03u) << 3);
        if (opts->will_retain) flags |= 0x20u;
    }
    if (opts->password && opts->password[0] != '\0') flags |= 0x40u;
    if (opts->username && opts->username[0] != '\0') flags |= 0x80u;
    body[pos++] = flags;

    if (!put_u16(body, sizeof(body), &pos, opts->keep_alive_sec)) return 0;
    if (!put_str(body, sizeof(body), &pos, opts->client_id)) return 0;

    if (flags & 0x04u) {
        if (!put_str(body, sizeof(body), &pos, opts->will_topic)) return 0;
        if (!put_bytes_prefixed(body, sizeof(body), &pos, opts->will_msg, opts->will_msg_len))
            return 0;
    }
    if (flags & 0x80u) {
        if (!put_str(body, sizeof(body), &pos, opts->username)) return 0;
    }
    if (flags & 0x40u) {
        if (!put_str(body, sizeof(body), &pos, opts->password)) return 0;
    }

    return finalize_packet(out, cap, (uint8_t)(MQTT_PKT_CONNECT << 4), body, pos);
}

size_t MqttPktBuildSubscribe(uint8_t *out, size_t cap, uint16_t packet_id,
                             const char *topic, uint8_t qos)
{
    if (!out || !topic || topic[0] == '\0' || qos > 2u || packet_id == 0u) return 0;
    uint8_t body[512];
    size_t pos = 0;
    if (!put_u16(body, sizeof(body), &pos, packet_id)) return 0;
    if (!put_str(body, sizeof(body), &pos, topic)) return 0;
    if (pos + 1 > sizeof(body)) return 0;
    body[pos++] = qos;
    return finalize_packet(out, cap, (uint8_t)((MQTT_PKT_SUBSCRIBE << 4) | 0x02u), body, pos);
}

size_t MqttPktBuildPublish(uint8_t *out, size_t cap, const char *topic,
                           const uint8_t *payload, size_t payload_len,
                           uint8_t qos, bool retain, uint16_t packet_id)
{
    if (!out || !topic || topic[0] == '\0' || qos > 2u) return 0;
    if (qos > 0u && packet_id == 0u) return 0;
    if (payload_len > 0 && !payload) return 0;

    uint8_t header = (uint8_t)(MQTT_PKT_PUBLISH << 4);
    header |= (uint8_t)((qos & 0x03u) << 1);
    if (retain) header |= 0x01u;

    size_t tlen = strlen(topic);
    if (tlen > 65535u) return 0;
    size_t body_len = 2u + tlen + (qos > 0u ? 2u : 0u) + payload_len;
    if (body_len > 268435455u) return 0;

    uint8_t rl[4];
    size_t rl_len = MqttEncodeRemLen((uint32_t)body_len, rl);
    if (rl_len == 0 || 1u + rl_len + body_len > cap) return 0;

    size_t pos = 0;
    out[pos++] = header;
    memcpy(out + pos, rl, rl_len);
    pos += rl_len;
    out[pos++] = (uint8_t)((tlen >> 8) & 0xFFu);
    out[pos++] = (uint8_t)(tlen & 0xFFu);
    memcpy(out + pos, topic, tlen);
    pos += tlen;
    if (qos > 0u) {
        out[pos++] = (uint8_t)((packet_id >> 8) & 0xFFu);
        out[pos++] = (uint8_t)(packet_id & 0xFFu);
    }
    if (payload_len > 0) {
        memcpy(out + pos, payload, payload_len);
        pos += payload_len;
    }
    return pos;
}

size_t MqttPktBuildPuback(uint8_t *out, size_t cap, uint16_t packet_id)
{
    if (!out || cap < 4u || packet_id == 0u) return 0;
    out[0] = (uint8_t)(MQTT_PKT_PUBACK << 4);
    out[1] = 2u;
    out[2] = (uint8_t)((packet_id >> 8) & 0xFFu);
    out[3] = (uint8_t)(packet_id & 0xFFu);
    return 4u;
}

size_t MqttPktBuildPingreq(uint8_t *out, size_t cap)
{
    if (!out || cap < 2u) return 0;
    out[0] = (uint8_t)(MQTT_PKT_PINGREQ << 4);
    out[1] = 0u;
    return 2u;
}

size_t MqttPktBuildDisconnect(uint8_t *out, size_t cap)
{
    if (!out || cap < 2u) return 0;
    out[0] = (uint8_t)(MQTT_PKT_DISCONNECT << 4);
    out[1] = 0u;
    return 2u;
}

bool MqttPktParseConnack(const uint8_t *pkt, size_t pkt_len, MqttConnack *out)
{
    if (!pkt || !out || pkt_len != 4u) return false;
    if ((pkt[0] >> 4) != MQTT_PKT_CONNACK || pkt[1] != 2u) return false;
    out->session_present = (pkt[2] & 0x01u) != 0u;
    out->return_code = pkt[3];
    return true;
}

bool MqttPktParseSuback(const uint8_t *pkt, size_t pkt_len, MqttSuback *out)
{
    if (!pkt || !out || pkt_len < 5u) return false;
    if ((pkt[0] >> 4) != MQTT_PKT_SUBACK) return false;
    uint32_t rem_len = 0;
    int rl_bytes = MqttDecodeRemLen(pkt + 1, pkt_len - 1u, &rem_len);
    if (rl_bytes <= 0 || rem_len < 3u) return false;
    size_t off = 1u + (size_t)rl_bytes;
    if (off + rem_len != pkt_len) return false;
    out->packet_id = (uint16_t)(((uint16_t)pkt[off] << 8) | pkt[off + 1u]);
    out->return_code = pkt[off + 2u];
    return true;
}

bool MqttPktParsePublish(const uint8_t *pkt, size_t pkt_len, MqttPublishView *out)
{
    if (!pkt || !out || pkt_len < 4u) return false;
    if ((pkt[0] >> 4) != MQTT_PKT_PUBLISH) return false;
    uint32_t rem_len = 0;
    int rl_bytes = MqttDecodeRemLen(pkt + 1, pkt_len - 1u, &rem_len);
    if (rl_bytes <= 0) return false;
    size_t off = 1u + (size_t)rl_bytes;
    if (off + rem_len != pkt_len || rem_len < 2u) return false;

    uint8_t flags = pkt[0] & 0x0Fu;
    uint8_t qos = (uint8_t)((flags >> 1) & 0x03u);
    if (qos > 2u) return false;

    size_t tlen = ((size_t)pkt[off] << 8) | pkt[off + 1u];
    off += 2u;
    if (off + tlen > pkt_len) return false;
    const char *topic = (const char *)(pkt + off);
    off += tlen;

    uint16_t pid = 0;
    if (qos > 0u) {
        if (off + 2u > pkt_len) return false;
        pid = (uint16_t)(((uint16_t)pkt[off] << 8) | pkt[off + 1u]);
        off += 2u;
    }

    out->dup = (flags & 0x08u) != 0u;
    out->qos = qos;
    out->retain = (flags & 0x01u) != 0u;
    out->topic = topic;
    out->topic_len = tlen;
    out->payload = pkt + off;
    out->payload_len = pkt_len - off;
    out->packet_id = pid;
    return true;
}
