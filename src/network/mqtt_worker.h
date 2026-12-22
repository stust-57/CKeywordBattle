#ifndef CKB_MQTT_WORKER_H
#define CKB_MQTT_WORKER_H

#include <windows.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "ckb_proto.h"

/*
 * C Keyword Battle - Asynchronous MQTT 3.1.1 worker thread (M3).
 *
 * Threading rules (handover v2 §6):
 *  - All Winsock2 TCP I/O runs strictly on the background worker thread.
 *  - The worker NEVER calls UI controls or manipulates HWNDs directly.
 *  - Inbound events are pushed into a CRITICAL_SECTION-protected ring buffer
 *    and signaled via PostMessageW(notify_hwnd, notify_msg, 0, 0).
 *  - Outbound publish/subscribe commands are queued from the UI thread.
 *
 * Security note:
 *  - No broker credentials or tokens are hardcoded here.
 *  - Production public deployments must enable TLS (OpenSSL/Schannel wrapper).
 */

#define CKB_NET_EVT_CAP  64u
#define CKB_NET_CMD_CAP  32u

typedef enum {
    MQTT_ST_OFFLINE = 0,
    MQTT_ST_CONNECTING,
    MQTT_ST_CONNECTED,
    MQTT_ST_RECONNECTING,
    MQTT_ST_ERROR
} MqttConnState;

typedef enum {
    NET_EVT_STATE = 0,
    NET_EVT_MESSAGE,
    NET_EVT_ERROR
} CkbNetEventType;

typedef struct {
    CkbNetEventType type;
    MqttConnState state;
    char topic[CKB_MAX_TOPIC];
    char payload[CKB_PROTO_MAX_PAYLOAD + 1];
    size_t payload_len;
    char detail[128];
} CkbNetEvent;

typedef struct {
    char host[128];
    uint16_t port;
    char client_id[48];
    char will_topic[CKB_MAX_TOPIC];
    char will_payload[256];
    char initial_sub[CKB_MAX_TOPIC];
    uint16_t keep_alive_sec;
    HWND notify_hwnd;
    UINT notify_msg;
} MqttWorkerConfig;

typedef struct MqttWorker MqttWorker;

MqttWorker *MqttWorkerCreate(void);
void MqttWorkerDestroy(MqttWorker *w);

/* Starts background connection + reconnect loop. Non-blocking. */
bool MqttWorkerStart(MqttWorker *w, const MqttWorkerConfig *cfg);

/* Requests clean DISCONNECT and joins worker thread. */
void MqttWorkerStop(MqttWorker *w);

/* Queues an async SUBSCRIBE / PUBLISH (returns immediately, non-blocking). */
bool MqttWorkerSubscribe(MqttWorker *w, const char *topic, uint8_t qos);
bool MqttWorkerPublish(MqttWorker *w, const char *topic,
                       const char *payload, size_t len,
                       uint8_t qos, bool retain);

/* Drains one inbound event on the UI thread; returns false if empty. */
bool MqttWorkerPopEvent(MqttWorker *w, CkbNetEvent *out);

MqttConnState MqttWorkerGetState(MqttWorker *w);

#endif /* CKB_MQTT_WORKER_H */
