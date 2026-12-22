#ifndef CKB_MQTT_PACKET_H
#define CKB_MQTT_PACKET_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * C Keyword Battle - MQTT 3.1.1 wire-protocol packet codec (M3).
 * Pure ISO C11, zero OS/socket/GUI dependencies; fully unit-testable.
 */

#define MQTT_PKT_CONNECT     1
#define MQTT_PKT_CONNACK     2
#define MQTT_PKT_PUBLISH     3
#define MQTT_PKT_PUBACK      4
#define MQTT_PKT_SUBSCRIBE   8
#define MQTT_PKT_SUBACK      9
#define MQTT_PKT_PINGREQ    12
#define MQTT_PKT_PINGRESP   13
#define MQTT_PKT_DISCONNECT 14

typedef struct {
    const char *client_id;
    const char *username;      /* optional, may be NULL */
    const char *password;      /* optional, may be NULL */
    const char *will_topic;    /* optional, may be NULL */
    const uint8_t *will_msg;   /* optional, may be NULL */
    size_t will_msg_len;
    uint8_t will_qos;
    bool will_retain;
    bool clean_session;
    uint16_t keep_alive_sec;
} MqttConnectOpts;

typedef struct {
    bool session_present;
    uint8_t return_code; /* 0 = accepted */
} MqttConnack;

typedef struct {
    uint16_t packet_id;
    uint8_t return_code; /* 0/1/2 = granted QoS, 0x80 = failure */
} MqttSuback;

typedef struct {
    bool dup;
    uint8_t qos;
    bool retain;
    const char *topic;       /* points into caller buffer (not NUL-terminated) */
    size_t topic_len;
    const uint8_t *payload;  /* points into caller buffer */
    size_t payload_len;
    uint16_t packet_id;      /* valid when qos > 0 */
} MqttPublishView;

/* Remaining length encoding/decoding (MQTT 3.1.1 spec section 2.2.3). */
size_t MqttEncodeRemLen(uint32_t value, uint8_t out[4]);
/* Returns bytes consumed (1..4), 0 if incomplete, -1 if malformed. */
int MqttDecodeRemLen(const uint8_t *buf, size_t len, uint32_t *out_value);

/*
 * Check if buffer starts with a complete MQTT packet.
 * Returns: >0 = full packet byte length, 0 = need more bytes, -1 = malformed.
 */
int MqttPktReadNext(const uint8_t *buf, size_t len);

/* Packet builders. Return encoded byte length, or 0 on error / insufficient cap. */
size_t MqttPktBuildConnect(uint8_t *out, size_t cap, const MqttConnectOpts *opts);
size_t MqttPktBuildSubscribe(uint8_t *out, size_t cap, uint16_t packet_id,
                             const char *topic, uint8_t qos);
size_t MqttPktBuildPublish(uint8_t *out, size_t cap, const char *topic,
                           const uint8_t *payload, size_t payload_len,
                           uint8_t qos, bool retain, uint16_t packet_id);
size_t MqttPktBuildPuback(uint8_t *out, size_t cap, uint16_t packet_id);
size_t MqttPktBuildPingreq(uint8_t *out, size_t cap);
size_t MqttPktBuildDisconnect(uint8_t *out, size_t cap);

/* Packet parsers (expect a complete packet slice of length pkt_len). */
bool MqttPktParseConnack(const uint8_t *pkt, size_t pkt_len, MqttConnack *out);
bool MqttPktParseSuback(const uint8_t *pkt, size_t pkt_len, MqttSuback *out);
bool MqttPktParsePublish(const uint8_t *pkt, size_t pkt_len, MqttPublishView *out);

#endif /* CKB_MQTT_PACKET_H */
