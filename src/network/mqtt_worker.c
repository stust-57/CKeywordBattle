#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mqtt_worker.h"
#include "mqtt_packet.h"

typedef enum {
    NET_CMD_SUBSCRIBE = 0,
    NET_CMD_PUBLISH
} NetCmdType;

typedef struct {
    NetCmdType type;
    char topic[CKB_MAX_TOPIC];
    char payload[CKB_PROTO_MAX_PAYLOAD + 1];
    size_t payload_len;
    uint8_t qos;
    bool retain;
} NetCmd;

struct MqttWorker {
    CRITICAL_SECTION lock;
    HANDLE thread;
    volatile LONG stop_flag;
    volatile LONG state;
    MqttWorkerConfig cfg;
    uint16_t next_pkt_id;

    CkbNetEvent evts[CKB_NET_EVT_CAP];
    unsigned int evt_head, evt_tail, evt_count;

    NetCmd cmds[CKB_NET_CMD_CAP];
    unsigned int cmd_head, cmd_tail, cmd_count;
};

static void push_event(MqttWorker *w, const CkbNetEvent *ev)
{
    EnterCriticalSection(&w->lock);
    if (w->evt_count == CKB_NET_EVT_CAP) {
        w->evt_head = (w->evt_head + 1u) % CKB_NET_EVT_CAP;
        w->evt_count--;
    }
    w->evts[w->evt_tail] = *ev;
    w->evt_tail = (w->evt_tail + 1u) % CKB_NET_EVT_CAP;
    w->evt_count++;
    HWND hw = w->cfg.notify_hwnd;
    UINT msg = w->cfg.notify_msg;
    LeaveCriticalSection(&w->lock);

    if (hw && msg && IsWindow(hw))
        PostMessageW(hw, msg, 0, 0);
}

static void set_state(MqttWorker *w, MqttConnState st, const char *detail)
{
    InterlockedExchange(&w->state, (LONG)st);
    CkbNetEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = NET_EVT_STATE;
    ev.state = st;
    if (detail) strncpy(ev.detail, detail, sizeof(ev.detail) - 1);
    push_event(w, &ev);
}

static bool pop_cmd(MqttWorker *w, NetCmd *out)
{
    bool ok = false;
    EnterCriticalSection(&w->lock);
    if (w->cmd_count > 0) {
        *out = w->cmds[w->cmd_head];
        w->cmd_head = (w->cmd_head + 1u) % CKB_NET_CMD_CAP;
        w->cmd_count--;
        ok = true;
    }
    LeaveCriticalSection(&w->lock);
    return ok;
}

static uint16_t alloc_pid(MqttWorker *w)
{
    w->next_pkt_id++;
    if (w->next_pkt_id == 0) w->next_pkt_id = 1;
    return w->next_pkt_id;
}

static bool send_all(SOCKET sock, const uint8_t *buf, size_t len)
{
    size_t sent = 0;
    while (sent < len) {
        int n = send(sock, (const char *)(buf + sent), (int)(len - sent), 0);
        if (n <= 0) return false;
        sent += (size_t)n;
    }
    return true;
}

static SOCKET tcp_connect_timeout(const char *host, uint16_t port, int timeout_ms, volatile LONG *stop_flag)
{
    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    char port_s[16];
    snprintf(port_s, sizeof(port_s), "%u", (unsigned int)port);
    if (getaddrinfo(host, port_s, &hints, &res) != 0 || !res)
        return INVALID_SOCKET;

    SOCKET sock = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (sock == INVALID_SOCKET) {
        freeaddrinfo(res);
        return INVALID_SOCKET;
    }

    u_long nb = 1;
    ioctlsocket(sock, FIONBIO, &nb);
    connect(sock, res->ai_addr, (int)res->ai_addrlen);
    freeaddrinfo(res);

    int elapsed = 0;
    while (elapsed < timeout_ms && !InterlockedCompareExchange(stop_flag, 0, 0)) {
        fd_set wfds, efds;
        FD_ZERO(&wfds);
        FD_ZERO(&efds);
        FD_SET(sock, &wfds);
        FD_SET(sock, &efds);
        struct timeval tv;
        tv.tv_sec = 0;
        tv.tv_usec = 100000;
        int r = select(0, NULL, &wfds, &efds, &tv);
        if (r > 0) {
            int err = 0;
            int elen = (int)sizeof(err);
            getsockopt(sock, SOL_SOCKET, SO_ERROR, (char *)&err, &elen);
            if (err == 0 && FD_ISSET(sock, &wfds)) return sock;
            closesocket(sock);
            return INVALID_SOCKET;
        }
        elapsed += 100;
    }
    closesocket(sock);
    return INVALID_SOCKET;
}

static unsigned __stdcall worker_thread_main(void *arg)
{
    MqttWorker *w = (MqttWorker *)arg;
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        set_state(w, MQTT_ST_ERROR, "WSAStartup failed");
        return 0;
    }

    int backoff_ms = 1000;
    bool first_attempt = true;

    while (!InterlockedCompareExchange(&w->stop_flag, 0, 0)) {
        set_state(w, first_attempt ? MQTT_ST_CONNECTING : MQTT_ST_RECONNECTING,
                  first_attempt ? "connecting" : "reconnecting");
        first_attempt = false;

        SOCKET sock = tcp_connect_timeout(w->cfg.host, w->cfg.port, 3000, &w->stop_flag);
        if (sock == INVALID_SOCKET) {
            if (InterlockedCompareExchange(&w->stop_flag, 0, 0)) break;
            set_state(w, MQTT_ST_ERROR, "cannot connect to broker");
            int waited = 0;
            while (waited < backoff_ms && !InterlockedCompareExchange(&w->stop_flag, 0, 0)) {
                Sleep(100);
                waited += 100;
            }
            backoff_ms = (backoff_ms * 2 > 10000) ? 10000 : backoff_ms * 2;
            continue;
        }

        /* Send MQTT CONNECT */
        uint8_t pkt[CKB_PROTO_MAX_PAYLOAD + 256];
        MqttConnectOpts copts;
        memset(&copts, 0, sizeof(copts));
        copts.client_id = w->cfg.client_id;
        copts.clean_session = true;
        copts.keep_alive_sec = w->cfg.keep_alive_sec ? w->cfg.keep_alive_sec : 20u;
        if (w->cfg.will_topic[0]) {
            copts.will_topic = w->cfg.will_topic;
            copts.will_msg = (const uint8_t *)w->cfg.will_payload;
            copts.will_msg_len = strlen(w->cfg.will_payload);
            copts.will_qos = 1;
            copts.will_retain = false;
        }
        size_t plen = MqttPktBuildConnect(pkt, sizeof(pkt), &copts);
        if (plen == 0 || !send_all(sock, pkt, plen)) {
            closesocket(sock);
            set_state(w, MQTT_ST_ERROR, "send CONNECT failed");
            continue;
        }

        uint8_t rx[CKB_PROTO_MAX_PAYLOAD * 2 + 512];
        size_t rx_len = 0;
        bool connacked = false;
        ULONGLONG last_tx = GetTickCount64();

        while (!InterlockedCompareExchange(&w->stop_flag, 0, 0)) {
            /* Drain outbound commands once connected */
            if (connacked) {
                NetCmd cmd;
                while (pop_cmd(w, &cmd)) {
                    size_t n = 0;
                    if (cmd.type == NET_CMD_SUBSCRIBE) {
                        n = MqttPktBuildSubscribe(pkt, sizeof(pkt), alloc_pid(w), cmd.topic, cmd.qos);
                    } else {
                        n = MqttPktBuildPublish(pkt, sizeof(pkt), cmd.topic,
                                                (const uint8_t *)cmd.payload, cmd.payload_len,
                                                cmd.qos, cmd.retain,
                                                cmd.qos > 0 ? alloc_pid(w) : 0);
                    }
                    if (n > 0 && !send_all(sock, pkt, n)) goto disconnected;
                    last_tx = GetTickCount64();
                }

                /* Keepalive PINGREQ */
                ULONGLONG now = GetTickCount64();
                ULONGLONG keep_ms = (ULONGLONG)(copts.keep_alive_sec * 1000u) / 2u;
                if (now - last_tx >= keep_ms) {
                    size_t n = MqttPktBuildPingreq(pkt, sizeof(pkt));
                    if (n > 0 && !send_all(sock, pkt, n)) goto disconnected;
                    last_tx = now;
                }
            }

            fd_set rfds;
            FD_ZERO(&rfds);
            FD_SET(sock, &rfds);
            struct timeval tv;
            tv.tv_sec = 0;
            tv.tv_usec = 80000;
            int r = select(0, &rfds, NULL, NULL, &tv);
            if (r > 0 && FD_ISSET(sock, &rfds)) {
                int avail = (int)(sizeof(rx) - rx_len);
                if (avail <= 0) goto disconnected;
                int got = recv(sock, (char *)(rx + rx_len), avail, 0);
                if (got <= 0) goto disconnected;
                rx_len += (size_t)got;

                for (;;) {
                    int n = MqttPktReadNext(rx, rx_len);
                    if (n < 0) goto disconnected;
                    if (n == 0) break;

                    uint8_t type = (uint8_t)(rx[0] >> 4);
                    if (type == MQTT_PKT_CONNACK) {
                        MqttConnack ca;
                        if (!MqttPktParseConnack(rx, (size_t)n, &ca) || ca.return_code != 0) {
                            set_state(w, MQTT_ST_ERROR, "broker rejected CONNECT");
                            goto disconnected;
                        }
                        connacked = true;
                        backoff_ms = 1000;
                        set_state(w, MQTT_ST_CONNECTED, "connected");
                        if (w->cfg.initial_sub[0]) {
                            size_t sn = MqttPktBuildSubscribe(pkt, sizeof(pkt), alloc_pid(w),
                                                              w->cfg.initial_sub, 1);
                            if (sn > 0) send_all(sock, pkt, sn);
                        }
                    } else if (type == MQTT_PKT_PUBLISH) {
                        MqttPublishView pv;
                        if (MqttPktParsePublish(rx, (size_t)n, &pv)) {
                            if (pv.qos == 1) {
                                size_t an = MqttPktBuildPuback(pkt, sizeof(pkt), pv.packet_id);
                                if (an > 0) send_all(sock, pkt, an);
                            }
                            if (pv.topic_len < CKB_MAX_TOPIC && pv.payload_len <= CKB_PROTO_MAX_PAYLOAD) {
                                CkbNetEvent ev;
                                memset(&ev, 0, sizeof(ev));
                                ev.type = NET_EVT_MESSAGE;
                                ev.state = MQTT_ST_CONNECTED;
                                memcpy(ev.topic, pv.topic, pv.topic_len);
                                ev.topic[pv.topic_len] = '\0';
                                if (pv.payload_len > 0)
                                    memcpy(ev.payload, pv.payload, pv.payload_len);
                                ev.payload[pv.payload_len] = '\0';
                                ev.payload_len = pv.payload_len;
                                push_event(w, &ev);
                            }
                        }
                    }

                    size_t remain = rx_len - (size_t)n;
                    if (remain > 0) memmove(rx, rx + n, remain);
                    rx_len = remain;
                }
            }
        }

    disconnected:
        if (InterlockedCompareExchange(&w->stop_flag, 0, 0)) {
            size_t dn = MqttPktBuildDisconnect(pkt, sizeof(pkt));
            if (dn > 0) send_all(sock, pkt, dn);
        }
        closesocket(sock);
        if (!InterlockedCompareExchange(&w->stop_flag, 0, 0)) {
            int waited = 0;
            while (waited < backoff_ms && !InterlockedCompareExchange(&w->stop_flag, 0, 0)) {
                Sleep(100);
                waited += 100;
            }
            backoff_ms = (backoff_ms * 2 > 10000) ? 10000 : backoff_ms * 2;
        }
    }

    WSACleanup();
    set_state(w, MQTT_ST_OFFLINE, "offline");
    return 0;
}

MqttWorker *MqttWorkerCreate(void)
{
    MqttWorker *w = (MqttWorker *)calloc(1, sizeof(MqttWorker));
    if (!w) return NULL;
    InitializeCriticalSection(&w->lock);
    w->next_pkt_id = 1;
    w->state = MQTT_ST_OFFLINE;
    return w;
}

void MqttWorkerDestroy(MqttWorker *w)
{
    if (!w) return;
    MqttWorkerStop(w);
    DeleteCriticalSection(&w->lock);
    free(w);
}

bool MqttWorkerStart(MqttWorker *w, const MqttWorkerConfig *cfg)
{
    if (!w || !cfg || !cfg->host[0] || cfg->port == 0) return false;
    MqttWorkerStop(w);
    EnterCriticalSection(&w->lock);
    w->cfg = *cfg;
    w->stop_flag = 0;
    w->cmd_head = w->cmd_tail = w->cmd_count = 0;
    LeaveCriticalSection(&w->lock);

    uintptr_t th = _beginthreadex(NULL, 0, worker_thread_main, w, 0, NULL);
    if (th == 0) {
        set_state(w, MQTT_ST_ERROR, "failed to spawn worker thread");
        return false;
    }
    w->thread = (HANDLE)th;
    return true;
}

void MqttWorkerStop(MqttWorker *w)
{
    if (!w) return;
    InterlockedExchange(&w->stop_flag, 1);
    if (w->thread) {
        WaitForSingleObject(w->thread, 5000);
        CloseHandle(w->thread);
        w->thread = NULL;
    }
    InterlockedExchange(&w->state, MQTT_ST_OFFLINE);
}

bool MqttWorkerSubscribe(MqttWorker *w, const char *topic, uint8_t qos)
{
    if (!w || !topic || strlen(topic) >= CKB_MAX_TOPIC) return false;
    bool ok = false;
    EnterCriticalSection(&w->lock);
    if (w->cmd_count < CKB_NET_CMD_CAP) {
        NetCmd *c = &w->cmds[w->cmd_tail];
        memset(c, 0, sizeof(*c));
        c->type = NET_CMD_SUBSCRIBE;
        strncpy(c->topic, topic, CKB_MAX_TOPIC - 1);
        c->qos = qos;
        w->cmd_tail = (w->cmd_tail + 1u) % CKB_NET_CMD_CAP;
        w->cmd_count++;
        ok = true;
    }
    LeaveCriticalSection(&w->lock);
    return ok;
}

bool MqttWorkerPublish(MqttWorker *w, const char *topic,
                       const char *payload, size_t len,
                       uint8_t qos, bool retain)
{
    if (!w || !topic || strlen(topic) >= CKB_MAX_TOPIC || len > CKB_PROTO_MAX_PAYLOAD)
        return false;
    bool ok = false;
    EnterCriticalSection(&w->lock);
    if (w->cmd_count < CKB_NET_CMD_CAP) {
        NetCmd *c = &w->cmds[w->cmd_tail];
        memset(c, 0, sizeof(*c));
        c->type = NET_CMD_PUBLISH;
        strncpy(c->topic, topic, CKB_MAX_TOPIC - 1);
        if (len > 0 && payload) memcpy(c->payload, payload, len);
        c->payload[len] = '\0';
        c->payload_len = len;
        c->qos = qos;
        c->retain = retain;
        w->cmd_tail = (w->cmd_tail + 1u) % CKB_NET_CMD_CAP;
        w->cmd_count++;
        ok = true;
    }
    LeaveCriticalSection(&w->lock);
    return ok;
}

bool MqttWorkerPopEvent(MqttWorker *w, CkbNetEvent *out)
{
    if (!w || !out) return false;
    bool ok = false;
    EnterCriticalSection(&w->lock);
    if (w->evt_count > 0) {
        *out = w->evts[w->evt_head];
        w->evt_head = (w->evt_head + 1u) % CKB_NET_EVT_CAP;
        w->evt_count--;
        ok = true;
    }
    LeaveCriticalSection(&w->lock);
    return ok;
}

MqttConnState MqttWorkerGetState(MqttWorker *w)
{
    return w ? (MqttConnState)InterlockedCompareExchange(&w->state, 0, 0) : MQTT_ST_OFFLINE;
}
