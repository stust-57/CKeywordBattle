/*
 * 任務 3：多人 MQTT PK（M3 完整玩家端 GUI）。
 *
 * 子分頁（5）：首頁／大廳／比賽與觀戰／排行榜／結算。
 *  - 所有網路 I/O 均透過 network/mqtt_worker 在背景 worker thread 執行；
 *    GUI thread 絕不阻塞，亦不從 worker thread 直接操作任何 HWND。
 *  - 支援兩種運行模式（明確區分，不混淆）：
 *    1) MQTT 連線模式：填入遠端／區網 MQTT 3.1.1 Broker Host/Port，
 *       訂閱 ckb/v1/rooms/{room_id}/#，並以 JSON 協定與權威服務端互動。
 *    2) 本機示範模式：無須外部 Broker，直接在應用程式內以相同的
 *       game_server_core 權威核心＋ckb_proto 編解碼驅動完整對戰與觀戰流程，
 *       並模擬電腦對手（Bot_A / Bot_B）方便離線驗證全部 GUI 畫面。
 *  - 觀戰者為唯讀模式（停用答案按鈕並標示「觀戰模式（唯讀）」），
 *    服務端亦會拒絕觀戰者任何 answer payload（CKB_ANS_REJECT_SPECTATOR）。
 *  - 沿用 M1 r1 修法：WM_CTLCOLORSTATIC 回傳實色畫刷，動態文字用 SS_EDITCONTROL。
 */
#include "page_task3.h"
#include "game_server_core.h"
#include "../ui/ui_shell.h"
#include "../domain/domain.h"
#include "../network/ckb_proto.h"
#include "../network/ckb_qr.h"
#include "../network/mqtt_worker.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define WM_APP_CKB_NET  (WM_APP + 31)
#define T3_TIMER_ID     3
#define T3_TICK_MS      100

/* ---- 分頁導覽 ID（5 頁） ---- */
#define ID_T3_NAV_HOME   6001
#define ID_T3_NAV_LOBBY  6002
#define ID_T3_NAV_GAME   6003
#define ID_T3_NAV_RANK   6004
#define ID_T3_NAV_RESULT 6005

/* 首頁：連線與房間 */
#define ID_T3_CONN_BADGE 6010
#define ID_T3_NICK       6011
#define ID_T3_HOST       6012
#define ID_T3_PORT       6013
#define ID_T3_CONNECT    6014
#define ID_T3_DISCONN    6015
#define ID_T3_ROOM_IN    6016
#define ID_T3_ROLE       6017
#define ID_T3_CREATE     6018
#define ID_T3_JOIN       6019
#define ID_T3_DEMO       6020
#define ID_T3_DEMO_SPEC  6021
#define ID_T3_HOME_INFO  6022
#define ID_T3_QR_JOIN    6023

/* 大廳 */
#define ID_T3_LOBBY_HDR  6030
#define ID_T3_LOBBY_LIST 6031
#define ID_T3_READY_BTN  6032
#define ID_T3_START_BTN  6033
#define ID_T3_LEAVE_BTN  6034
#define ID_T3_LOBBY_QR   6035

/* QR 對話框內控制項 */
#define ID_T3_QR_COPY    6070
#define ID_T3_QR_CLOSE   6071
#define ID_T3_QRJ_EDIT   6072
#define ID_T3_QRJ_PASTE  6073
#define ID_T3_QRJ_APPLY  6074
#define ID_T3_QRJ_CANCEL 6075

/* 比賽／觀戰 */
#define ID_T3_G_HEADER   6040
#define ID_T3_G_PROMPT   6041
#define ID_T3_G_OPT1     6042
#define ID_T3_G_OPT2     6043
#define ID_T3_G_OPT3     6044
#define ID_T3_G_OPT4     6045
#define ID_T3_G_FEEDBACK 6046
#define ID_T3_G_MINI     6047
#define ID_T3_G_LEAVE    6048

/* 排行榜 */
#define ID_T3_RANK_TEXT  6050
#define ID_T3_RANK_BACK  6051

/* 結算 */
#define ID_T3_RES_TEXT   6060
#define ID_T3_RES_LOBBY  6061
#define ID_T3_RES_HOME   6062

#define SUB_X  16
#define SUB_Y  68
#define SUB_W  838
#define SUB_H  572
#define NAV_COUNT 5

static const int s_nav_ids[NAV_COUNT] = {
    ID_T3_NAV_HOME, ID_T3_NAV_LOBBY, ID_T3_NAV_GAME,
    ID_T3_NAV_RANK, ID_T3_NAV_RESULT
};
static const wchar_t *const s_subnav_names[NAV_COUNT] = {
    L"首頁", L"大廳", L"比賽／觀戰", L"排行榜", L"結算"
};

typedef struct {
    HWND page;
    CkbShellApi *api;
    HINSTANCE hinst;

    HWND nav[NAV_COUNT];
    HWND subs[NAV_COUNT];
    int sub;

    /* 首頁 */
    HWND conn_badge, nick_edit, host_edit, port_edit;
    HWND btn_connect, btn_disconn, room_edit, role_combo;
    HWND btn_create, btn_join, btn_qr_join, btn_demo, btn_demo_spec, home_info;

    /* 大廳 */
    HWND lobby_hdr, lobby_list, btn_ready, btn_start, btn_leave, btn_lobby_qr;

    /* QR 視窗 */
    HWND qr_show_wnd, qr_join_wnd, qr_join_edit;
    CkbQrCode qr_code;
    char qr_uri[CKB_QR_MAX_URI];

    /* 比賽／觀戰 */
    HWND g_hdr, g_prompt, g_opt[4], g_feedback, g_mini, g_leave;

    /* 排行榜 */
    HWND rank_text, rank_back;

    /* 結算 */
    HWND res_text, res_lobby, res_home;

    /* 狀態 */
    MqttWorker *worker;
    MqttConnState conn_state;
    bool demo_mode;
    bool in_room;
    bool my_ready;
    bool answered_this_round;
    CkbRole my_role;
    char my_id[CKB_MAX_PLAYER_ID + 1];
    char my_nick[CKB_MAX_NICK + 1];
    char room_id[CKB_MAX_ROOM_ID + 1];
    unsigned int answer_seq;

    /* 本機權威服務（demo_mode 使用） */
    CkbGameServer demo_srv;
    int bot_timer_ms;
    RngState ui_rng;

    /* 遠端狀態快取 */
    CkbStateMsg last_state;
    CkbQuestionMsg last_q;
    CkbScoreboardMsg last_board;
    bool has_question;
    bool has_board;
} T3;

static T3 s;

/* ================= 共用小工具 ================= */

static void SetW(HWND h, const wchar_t *t)
{
    if (h) SetWindowTextW(h, t);
}

static void copy_str(char *dst, size_t cap, const char *src)
{
    if (!dst || cap == 0) return;
    snprintf(dst, cap, "%s", src ? src : "");
}

static void utf8_to_wide(const char *src, wchar_t *dst, int cap)
{
    if (!dst || cap <= 0) return;
    dst[0] = L'\0';
    if (!src || !src[0]) return;
    MultiByteToWideChar(CP_UTF8, 0, src, -1, dst, cap);
}

static void wide_to_utf8(const wchar_t *src, char *dst, int cap)
{
    if (!dst || cap <= 0) return;
    dst[0] = '\0';
    if (!src || !src[0]) return;
    WideCharToMultiByte(CP_UTF8, 0, src, -1, dst, cap, NULL, NULL);
}

static void trim_ascii(char *buf)
{
    size_t n = strlen(buf);
    while (n > 0 && (buf[n - 1] == ' ' || buf[n - 1] == '\r' || buf[n - 1] == '\n'))
        buf[--n] = '\0';
    size_t start = 0;
    while (buf[start] == ' ' || buf[start] == '\t') ++start;
    if (start > 0) memmove(buf, buf + start, strlen(buf + start) + 1);
}

static void upper_str(char *buf)
{
    for (; *buf; ++buf) {
        if (*buf >= 'a' && *buf <= 'z') *buf = (char)(*buf - ('a' - 'A'));
    }
}

static const wchar_t *conn_state_text(MqttConnState st)
{
    if (s.demo_mode) return L"模式：本機示範（使用內建權威遊戲核心，無須外部 Broker）";
    switch (st) {
    case MQTT_ST_OFFLINE:      return L"連線狀態：離線（任務 1／2 仍可正常離線使用）";
    case MQTT_ST_CONNECTING:   return L"連線狀態：連線中…";
    case MQTT_ST_CONNECTED:    return L"連線狀態：已連線至 MQTT Broker";
    case MQTT_ST_RECONNECTING: return L"連線狀態：斷線，自動重連中…";
    case MQTT_ST_ERROR:        return L"連線狀態：連線錯誤（請檢查 Broker 位址／連接埠或改用本機示範）";
    default:                   return L"連線狀態：未知";
    }
}

static const wchar_t *phase_text(CkbRoomPhase p)
{
    switch (p) {
    case CKB_ROOM_LOBBY:     return L"大廳等待中";
    case CKB_ROOM_COUNTDOWN: return L"即將開始倒數";
    case CKB_ROOM_PLAYING:   return L"答題進行中";
    case CKB_ROOM_ROUND_END: return L"本回合結算";
    case CKB_ROOM_FINISHED:  return L"比賽已結束";
    default:                 return L"未知";
    }
}

static void switch_sub(int idx)
{
    if (idx < 0 || idx >= NAV_COUNT) return;
    for (int i = 0; i < NAV_COUNT; ++i) {
        if (s.subs[i]) ShowWindow(s.subs[i], (i == idx) ? SW_SHOW : SW_HIDE);
        if (s.nav[i]) InvalidateRect(s.nav[i], NULL, TRUE);
    }
    s.sub = idx;
}

static void refresh_conn_ui(void)
{
    SetW(s.conn_badge, conn_state_text(s.conn_state));
    BOOL connected = (s.conn_state == MQTT_ST_CONNECTED);
    EnableWindow(s.btn_disconn, connected || s.demo_mode);
}

static void refresh_lobby_ui(void)
{
    if (!s.in_room) {
        SetW(s.lobby_hdr, L"尚未加入房間。請至「首頁」建立／加入房間或啟動本機示範對戰。");
        SetW(s.lobby_list, L"（目前無房間資料）");
        EnableWindow(s.btn_ready, FALSE);
        EnableWindow(s.btn_start, FALSE);
        EnableWindow(s.btn_leave, FALSE);
        EnableWindow(s.btn_lobby_qr, FALSE);
        return;
    }

    wchar_t room_w[32], hdr[256];
    utf8_to_wide(s.room_id, room_w, 32);
    swprintf(hdr, 256, L"房間碼：%ls　｜　狀態：%ls　｜　您的身分：%ls",
             room_w,
             phase_text(s.demo_mode ? s.demo_srv.phase : s.last_state.phase),
             s.my_role == CKB_ROLE_SPECTATOR ? L"觀戰者（唯讀）" : L"參賽玩家");
    SetW(s.lobby_hdr, hdr);

    wchar_t buf[1024];
    buf[0] = L'\0';
    if (s.demo_mode) {
        for (unsigned int i = 0; i < CKB_MAX_PLAYERS; ++i) {
            const CkbSrvPlayer *p = &s.demo_srv.players[i];
            if (!p->active) continue;
            wchar_t nw[64], line[160];
            utf8_to_wide(p->nickname, nw, 64);
            BOOL is_host = (strcmp(p->player_id, s.demo_srv.host_id) == 0);
            swprintf(line, 160, L"%ls%ls  —  %ls  —  %ls\n",
                     nw,
                     is_host ? L" [房主]" : L"",
                     p->role == CKB_ROLE_SPECTATOR ? L"觀戰者" : L"玩家",
                     p->ready ? L"已準備" : L"未準備");
            wcsncat(buf, line, 1023 - wcslen(buf));
        }
        BOOL am_host = (strcmp(s.my_id, s.demo_srv.host_id) == 0);
        EnableWindow(s.btn_start, am_host && s.demo_srv.phase == CKB_ROOM_LOBBY);
    } else {
        swprintf(buf, 1024,
                 L"已訂閱房間 ckb/v1/rooms/%ls/#\n等待遠端權威遊戲服務同步玩家名單與狀態…\n",
                 room_w);
        EnableWindow(s.btn_start, FALSE);
    }
    SetW(s.lobby_list, buf);
    EnableWindow(s.btn_ready, s.my_role == CKB_ROLE_PLAYER);
    EnableWindow(s.btn_leave, TRUE);
    EnableWindow(s.btn_lobby_qr, TRUE);
    SetW(s.btn_ready, s.my_ready ? L"取消準備" : L"已準備");
}

static void format_board(const CkbScoreboardMsg *b, wchar_t *out, size_t cap, unsigned int max_rows)
{
    out[0] = L'\0';
    if (!b || b->count == 0) {
        wcsncpy(out, L"尚無排行資料。", cap - 1);
        out[cap - 1] = L'\0';
        return;
    }
    unsigned int lim = (max_rows > 0 && max_rows < b->count) ? max_rows : b->count;
    for (unsigned int i = 0; i < lim; ++i) {
        wchar_t nw[64], line[160];
        utf8_to_wide(b->ranking[i].nickname, nw, 64);
        swprintf(line, 160, L"#%u  %ls　—　%d 分（答對 %u 題）\n",
                 b->ranking[i].rank, nw, b->ranking[i].score, b->ranking[i].correct);
        size_t cur = wcslen(out);
        if (cur + wcslen(line) + 1 >= cap) break;
        wcscat(out, line);
    }
}

static void refresh_rank_ui(void)
{
    wchar_t buf[1024];
    if (s.demo_mode) {
        CkbScoreboardMsg b;
        CkbSrvBuildScoreboard(&s.demo_srv, &b);
        format_board(&b, buf, 1024, CKB_MAX_PLAYERS);
    } else if (s.has_board) {
        format_board(&s.last_board, buf, 1024, CKB_MAX_PLAYERS);
    } else {
        wcscpy(buf, L"尚無權威排行榜資料（加入房間開始比賽後自動同步）。");
    }
    SetW(s.rank_text, buf);
}

static void refresh_game_ui(void)
{
    if (!s.in_room) {
        SetW(s.g_hdr, L"尚未進入任何比賽房間");
        SetW(s.g_prompt, L"請先在「首頁」建立／加入房間或啟動本機示範對戰。");
        for (int i = 0; i < 4; ++i) {
            SetW(s.g_opt[i], L"—");
            EnableWindow(s.g_opt[i], FALSE);
        }
        SetW(s.g_feedback, L"");
        SetW(s.g_mini, L"");
        return;
    }

    CkbRoomPhase phase = s.demo_mode ? s.demo_srv.phase : s.last_state.phase;
    unsigned int round_id = s.demo_mode ? s.demo_srv.round_id : s.last_state.round_id;
    unsigned int total = s.demo_mode ? s.demo_srv.total_rounds : s.last_state.total_rounds;
    int sec = s.demo_mode
        ? (s.demo_srv.phase_timer_ms > 0 ? (s.demo_srv.phase_timer_ms + 999) / 1000 : 0)
        : (int)s.last_state.countdown_sec;

    wchar_t room_w[32], hdr[256];
    utf8_to_wide(s.room_id, room_w, 32);
    swprintf(hdr, 256, L"房間 %ls ｜ 第 %u/%u 回合 ｜ %ls ｜ 剩餘 %d 秒 ｜ %ls",
             room_w, round_id, total, phase_text(phase), sec,
             s.my_role == CKB_ROLE_SPECTATOR ? L"觀戰模式（唯讀）" : L"參賽玩家");
    SetW(s.g_hdr, hdr);

    CkbScoreboardMsg b;
    if (s.demo_mode) {
        CkbSrvBuildScoreboard(&s.demo_srv, &b);
    } else if (s.has_board) {
        b = s.last_board;
    } else {
        memset(&b, 0, sizeof(b));
    }
    wchar_t mini[512];
    format_board(&b, mini, 512, 4);
    SetW(s.g_mini, mini);

    if (phase == CKB_ROOM_COUNTDOWN) {
        wchar_t ptxt[256];
        swprintf(ptxt, 256, L"比賽即將開始！\n倒數 %d 秒…", sec);
        SetW(s.g_prompt, ptxt);
        for (int i = 0; i < 4; ++i) {
            SetW(s.g_opt[i], L"準備中…");
            EnableWindow(s.g_opt[i], FALSE);
        }
        return;
    }

    if (phase == CKB_ROOM_PLAYING && (s.demo_mode || s.has_question)) {
        unsigned int kw_id = s.demo_mode ? s.demo_srv.current_q.keyword_id : s.last_q.keyword_id;
        unsigned int *opts = s.demo_mode ? s.demo_srv.current_q.options : s.last_q.options;
        if (kw_id >= CKB_KEYWORD_COUNT) return;

        wchar_t ptxt[512];
        swprintf(ptxt, 512, L"中文說明：\n%ls\n\n請選出對應的 C11 關鍵字：",
                 g_ckb_keywords[kw_id].meaning);
        SetW(s.g_prompt, ptxt);

        BOOL can_answer = (s.my_role == CKB_ROLE_PLAYER) && !s.answered_this_round;
        for (int i = 0; i < 4; ++i) {
            wchar_t obuf[64];
            unsigned int oid = opts[i] < CKB_KEYWORD_COUNT ? opts[i] : 0;
            swprintf(obuf, 64, L"%d. %ls", i + 1, g_ckb_keywords[oid].word);
            SetW(s.g_opt[i], obuf);
            EnableWindow(s.g_opt[i], can_answer);
        }
        if (s.my_role == CKB_ROLE_SPECTATOR) {
            SetW(s.g_feedback, L"觀戰模式（唯讀）：無法提交答案，僅即時觀看比賽與排行榜。");
        }
        return;
    }

    if (phase == CKB_ROOM_ROUND_END) {
        unsigned int kw_id = s.demo_mode ? s.demo_srv.current_q.keyword_id : s.last_q.keyword_id;
        if (kw_id < CKB_KEYWORD_COUNT) {
            wchar_t ptxt[256];
            swprintf(ptxt, 256, L"本回合結束！正確答案：%ls", g_ckb_keywords[kw_id].word);
            SetW(s.g_prompt, ptxt);
        }
        for (int i = 0; i < 4; ++i) EnableWindow(s.g_opt[i], FALSE);
        return;
    }

    for (int i = 0; i < 4; ++i) EnableWindow(s.g_opt[i], FALSE);
}

static void refresh_result_ui(void)
{
    wchar_t board[768], full[1024];
    if (s.demo_mode) {
        CkbScoreboardMsg b;
        CkbSrvBuildScoreboard(&s.demo_srv, &b);
        format_board(&b, board, 768, CKB_MAX_PLAYERS);
    } else if (s.has_board) {
        format_board(&s.last_board, board, 768, CKB_MAX_PLAYERS);
    } else {
        wcscpy(board, L"尚無結算資料。");
    }
    swprintf(full, 1024, L"比賽結束 · 權威最終名次\n\n%ls", board);
    SetW(s.res_text, full);
}

static void read_nick_from_ui(void)
{
    wchar_t nw[64];
    GetWindowTextW(s.nick_edit, nw, 64);
    wide_to_utf8(nw, s.my_nick, sizeof(s.my_nick));
    trim_ascii(s.my_nick);
    if (!CkbValidateNickname(s.my_nick)) {
        strcpy(s.my_nick, "Player");
        SetW(s.nick_edit, L"Player");
    }
}

static void leave_room(void)
{
    if (s.demo_mode) {
        s.demo_mode = false;
        KillTimer(s.page, T3_TIMER_ID);
    } else if (s.in_room && s.conn_state == MQTT_ST_CONNECTED) {
        char topic[CKB_MAX_TOPIC], payload[256];
        CkbPresenceMsg pm;
        memset(&pm, 0, sizeof(pm));
        pm.protocol_version = CKB_PROTO_VERSION;
        copy_str(pm.room_id, sizeof(pm.room_id), s.room_id);
        copy_str(pm.player_id, sizeof(pm.player_id), s.my_id);
        copy_str(pm.nickname, sizeof(pm.nickname), s.my_nick);
        pm.role = s.my_role;
        pm.ready = false;
        pm.online = false;
        size_t n = CkbEncodePresence(&pm, payload, sizeof(payload));
        if (n > 0 && CkbTopicPresence(topic, sizeof(topic), s.room_id, s.my_id))
            MqttWorkerPublish(s.worker, topic, payload, n, 1, false);
    }
    s.in_room = false;
    s.answered_this_round = false;
    s.has_question = false;
    s.has_board = false;
    s.room_id[0] = '\0';
    refresh_conn_ui();
    refresh_lobby_ui();
    refresh_game_ui();
    refresh_rank_ui();
    switch_sub(0);
    if (s.api && s.api->set_status) s.api->set_status(L"已離開多人房間");
}

static void start_demo(CkbRole role)
{
    read_nick_from_ui();
    s.demo_mode = true;
    s.in_room = true;
    s.my_role = role;
    s.my_ready = (role == CKB_ROLE_PLAYER);
    s.answered_this_round = false;
    strcpy(s.room_id, "DEMO01");
    strcpy(s.my_id, "p_local");

    unsigned int seed = (unsigned int)GetTickCount() ^ 0xA5A51234u;
    RngSeed(&s.ui_rng, seed);

    CkbSrvCreateRoom(&s.demo_srv, s.room_id, "p_local",
                     role == CKB_ROLE_PLAYER ? s.my_nick : "Bot_A",
                     5u, 12000, CKB_KEYWORD_COUNT, seed);
    if (role == CKB_ROLE_SPECTATOR) {
        strcpy(s.demo_srv.host_id, "bot_a");
        CkbSrvCreateRoom(&s.demo_srv, s.room_id, "bot_a", "Bot_A",
                         5u, 12000, CKB_KEYWORD_COUNT, seed);
        CkbSrvJoin(&s.demo_srv, s.room_id, "bot_b", "Bot_B", CKB_ROLE_PLAYER);
        CkbSrvSetReady(&s.demo_srv, s.room_id, "bot_b", true);
        CkbSrvJoin(&s.demo_srv, s.room_id, s.my_id, s.my_nick, CKB_ROLE_SPECTATOR);
        CkbSrvStartGame(&s.demo_srv, s.room_id, "bot_a");
        switch_sub(2);
    } else {
        CkbSrvJoin(&s.demo_srv, s.room_id, "bot_a", "Bot_A", CKB_ROLE_PLAYER);
        CkbSrvSetReady(&s.demo_srv, s.room_id, "bot_a", true);
        CkbSrvJoin(&s.demo_srv, s.room_id, "bot_b", "Bot_B", CKB_ROLE_PLAYER);
        CkbSrvSetReady(&s.demo_srv, s.room_id, "bot_b", true);
        switch_sub(1);
    }

    s.bot_timer_ms = 2500;
    SetTimer(s.page, T3_TIMER_ID, T3_TICK_MS, NULL);
    refresh_conn_ui();
    refresh_lobby_ui();
    refresh_game_ui();
    refresh_rank_ui();
    if (s.api && s.api->set_status)
        s.api->set_status(role == CKB_ROLE_SPECTATOR
            ? L"本機示範模式：觀戰中（唯讀）"
            : L"本機示範模式：已建立示範房間 DEMO01");
}

static void submit_choice(int opt_idx)
{
    if (!s.in_room || s.my_role != CKB_ROLE_PLAYER || s.answered_this_round) return;
    if (opt_idx < 0 || opt_idx >= 4) return;

    unsigned int kw_opt = s.demo_mode
        ? s.demo_srv.current_q.options[opt_idx]
        : s.last_q.options[opt_idx];
    if (kw_opt >= CKB_KEYWORD_COUNT) return;

    char ans_ascii[CKB_MAX_ANSWER_TEXT + 1];
    if (!CkbKeywordToAscii((int)kw_opt, ans_ascii, sizeof(ans_ascii))) return;

    CkbAnswerMsg am;
    memset(&am, 0, sizeof(am));
    am.protocol_version = CKB_PROTO_VERSION;
    copy_str(am.room_id, sizeof(am.room_id), s.room_id);
    am.round_id = s.demo_mode ? s.demo_srv.round_id : s.last_q.round_id;
    copy_str(am.player_id, sizeof(am.player_id), s.my_id);
    snprintf(am.answer_id, sizeof(am.answer_id), "a_%05u", ++s.answer_seq);
    am.question_id = s.demo_mode ? s.demo_srv.current_q.qid : s.last_q.question_id;
    copy_str(am.answer, sizeof(am.answer), ans_ascii);

    if (s.demo_mode) {
        CkbAnswerResult r = CkbSrvSubmitAnswer(&s.demo_srv, &am);
        s.answered_this_round = true;
        if (r == CKB_ANS_ACCEPTED_CORRECT) {
            SetW(s.g_feedback, L"✓ 正確！權威核心已加分（含連對加成）。");
        } else if (r == CKB_ANS_ACCEPTED_WRONG) {
            wchar_t fb[160];
            swprintf(fb, 160, L"✗ 答錯！正確答案：%ls",
                     g_ckb_keywords[s.demo_srv.current_q.keyword_id].word);
            SetW(s.g_feedback, fb);
        } else {
            wchar_t fb[160], rt[64];
            utf8_to_wide(CkbAnswerResultText(r), rt, 64);
            swprintf(fb, 160, L"答案未採計：%ls", rt);
            SetW(s.g_feedback, fb);
        }
        refresh_game_ui();
        refresh_rank_ui();
    } else if (s.conn_state == MQTT_ST_CONNECTED) {
        char topic[CKB_MAX_TOPIC], payload[CKB_PROTO_MAX_PAYLOAD];
        size_t n = CkbEncodeAnswer(&am, payload, sizeof(payload));
        if (n > 0 && CkbTopicAnswer(topic, sizeof(topic), s.room_id, s.my_id)) {
            MqttWorkerPublish(s.worker, topic, payload, n, 1, false);
            s.answered_this_round = true;
            SetW(s.g_feedback, L"已送出答案，等待遠端權威遊戲服務判分…");
            refresh_game_ui();
        }
    }
}

static void bot_try_answer(const char *bot_id)
{
    const CkbSrvPlayer *p = CkbSrvFindPlayer(&s.demo_srv, bot_id);
    if (!p || p->role != CKB_ROLE_PLAYER || p->answered_this_round) return;
    unsigned int pick;
    if ((RngNext(&s.ui_rng) % 100u) < 65u) {
        pick = s.demo_srv.current_q.keyword_id;
    } else {
        pick = s.demo_srv.current_q.options[RngNext(&s.ui_rng) % 4u];
    }
    char ans[CKB_MAX_ANSWER_TEXT + 1];
    if (!CkbKeywordToAscii((int)pick, ans, sizeof(ans))) return;

    CkbAnswerMsg am;
    memset(&am, 0, sizeof(am));
    am.protocol_version = CKB_PROTO_VERSION;
    copy_str(am.room_id, sizeof(am.room_id), s.room_id);
    am.round_id = s.demo_srv.round_id;
    copy_str(am.player_id, sizeof(am.player_id), bot_id);
    snprintf(am.answer_id, sizeof(am.answer_id), "b_%05u", ++s.answer_seq);
    am.question_id = s.demo_srv.current_q.qid;
    copy_str(am.answer, sizeof(am.answer), ans);
    CkbSrvSubmitAnswer(&s.demo_srv, &am);
}

static void on_demo_tick(void)
{
    if (!s.demo_mode) return;
    CkbRoomPhase prev_phase = s.demo_srv.phase;
    unsigned int prev_round = s.demo_srv.round_id;

    CkbSrvTick(&s.demo_srv, T3_TICK_MS);

    if (s.demo_srv.phase == CKB_ROOM_PLAYING) {
        s.bot_timer_ms -= T3_TICK_MS;
        if (s.bot_timer_ms <= 0) {
            bot_try_answer("bot_a");
            bot_try_answer("bot_b");
            s.bot_timer_ms = 2200 + (int)(RngNext(&s.ui_rng) % 1500u);
        }
    }

    if (s.demo_srv.phase != prev_phase || s.demo_srv.round_id != prev_round) {
        if (s.demo_srv.phase == CKB_ROOM_PLAYING) {
            s.answered_this_round = false;
            s.bot_timer_ms = 2000 + (int)(RngNext(&s.ui_rng) % 1500u);
            if (s.my_role == CKB_ROLE_PLAYER)
                SetW(s.g_feedback, L"請點選答案（每回合限答一次）。");
            if (s.sub == 1) switch_sub(2);
        } else if (s.demo_srv.phase == CKB_ROOM_FINISHED) {
            refresh_result_ui();
            refresh_rank_ui();
            switch_sub(4);
            if (s.api && s.api->set_status)
                s.api->set_status(L"本機示範對戰結束，已顯示最終權威排行榜");
        }
    }

    refresh_lobby_ui();
    refresh_game_ui();
    refresh_rank_ui();
}

static void drain_net_events(void)
{
    if (!s.worker) return;
    CkbNetEvent ev;
    while (MqttWorkerPopEvent(s.worker, &ev)) {
        if (ev.type == NET_EVT_STATE) {
            s.conn_state = ev.state;
            refresh_conn_ui();
            if (s.api && s.api->set_status)
                s.api->set_status(conn_state_text(ev.state));
        } else if (ev.type == NET_EVT_MESSAGE && !s.demo_mode && s.in_room) {
            if (strstr(ev.topic, "/state")) {
                CkbStateMsg st;
                if (CkbDecodeState(ev.payload, ev.payload_len, &st) &&
                    strcmp(st.room_id, s.room_id) == 0) {
                    s.last_state = st;
                    if (st.phase == CKB_ROOM_PLAYING && s.sub == 1) switch_sub(2);
                    if (st.phase == CKB_ROOM_FINISHED) {
                        refresh_result_ui();
                        switch_sub(4);
                    }
                    refresh_lobby_ui();
                    refresh_game_ui();
                }
            } else if (strstr(ev.topic, "/question")) {
                CkbQuestionMsg qm;
                if (CkbDecodeQuestion(ev.payload, ev.payload_len, &qm) &&
                    strcmp(qm.room_id, s.room_id) == 0) {
                    if (!s.has_question || qm.round_id != s.last_q.round_id)
                        s.answered_this_round = false;
                    s.last_q = qm;
                    s.has_question = true;
                    refresh_game_ui();
                }
            } else if (strstr(ev.topic, "/scoreboard")) {
                CkbScoreboardMsg bm;
                if (CkbDecodeScoreboard(ev.payload, ev.payload_len, &bm) &&
                    strcmp(bm.room_id, s.room_id) == 0) {
                    s.last_board = bm;
                    s.has_board = true;
                    refresh_game_ui();
                    refresh_rank_ui();
                    refresh_result_ui();
                }
            }
        }
    }
}

static void start_mqtt_connect(void)
{
    read_nick_from_ui();
    wchar_t hw[128], pw[16];
    GetWindowTextW(s.host_edit, hw, 128);
    GetWindowTextW(s.port_edit, pw, 16);

    MqttWorkerConfig cfg;
    memset(&cfg, 0, sizeof(cfg));
    wide_to_utf8(hw, cfg.host, sizeof(cfg.host));
    trim_ascii(cfg.host);
    int port = _wtoi(pw);
    if (!cfg.host[0] || port <= 0 || port > 65535) {
        MessageBoxW(s.page, L"請輸入有效的 MQTT Broker Host 與 Port（1..65535）。",
                    L"連線設定錯誤", MB_OK | MB_ICONWARNING);
        return;
    }
    cfg.port = (uint16_t)port;
    snprintf(cfg.client_id, sizeof(cfg.client_id), "ckb_%08lx", (unsigned long)GetTickCount());
    cfg.keep_alive_sec = 20;
    cfg.notify_hwnd = s.page;
    cfg.notify_msg = WM_APP_CKB_NET;

    s.demo_mode = false;
    MqttWorkerStart(s.worker, &cfg);
    refresh_conn_ui();
}

static void enter_mqtt_room(bool create)
{
    read_nick_from_ui();
    wchar_t rw[32];
    GetWindowTextW(s.room_edit, rw, 32);
    char room[CKB_MAX_ROOM_ID + 1];
    wide_to_utf8(rw, room, sizeof(room));
    trim_ascii(room);
    upper_str(room);

    if (create && !room[0]) {
        unsigned int r = (unsigned int)GetTickCount();
        snprintf(room, sizeof(room), "RM%04u", r % 10000u);
        wchar_t rw2[32];
        utf8_to_wide(room, rw2, 32);
        SetW(s.room_edit, rw2);
    }
    if (!CkbValidateRoomId(room)) {
        MessageBoxW(s.page, L"房間碼需為 4..12 個英數大寫字元。", L"房間碼錯誤", MB_OK | MB_ICONWARNING);
        return;
    }
    if (s.conn_state != MQTT_ST_CONNECTED) {
        MessageBoxW(s.page,
                    L"目前未連線至 MQTT Broker。\n可先點「連線 Broker」，或按「本機示範對戰」離線體驗全部流程。",
                    L"尚未連線", MB_OK | MB_ICONINFORMATION);
        return;
    }

    int sel = (int)SendMessageW(s.role_combo, CB_GETCURSEL, 0, 0);
    s.my_role = (sel == 1) ? CKB_ROLE_SPECTATOR : CKB_ROLE_PLAYER;
    s.my_ready = false;
    s.demo_mode = false;
    s.in_room = true;
    strncpy(s.room_id, room, CKB_MAX_ROOM_ID);
    s.room_id[CKB_MAX_ROOM_ID] = '\0';

    char sub[CKB_MAX_TOPIC];
    if (CkbTopicRoomWildcard(sub, sizeof(sub), s.room_id))
        MqttWorkerSubscribe(s.worker, sub, 1);

    char topic[CKB_MAX_TOPIC], payload[256];
    CkbPresenceMsg pm;
    memset(&pm, 0, sizeof(pm));
    pm.protocol_version = CKB_PROTO_VERSION;
    copy_str(pm.room_id, sizeof(pm.room_id), s.room_id);
    copy_str(pm.player_id, sizeof(pm.player_id), s.my_id);
    copy_str(pm.nickname, sizeof(pm.nickname), s.my_nick);
    pm.role = s.my_role;
    pm.ready = s.my_ready;
    pm.online = true;
    size_t n = CkbEncodePresence(&pm, payload, sizeof(payload));
    if (n > 0 && CkbTopicPresence(topic, sizeof(topic), s.room_id, s.my_id))
        MqttWorkerPublish(s.worker, topic, payload, n, 1, false);

    refresh_lobby_ui();
    refresh_game_ui();
    switch_sub(1);
}

/* ================= QR 碼顯示／加入視窗 ================= */

static void copy_text_to_clipboard(HWND owner, const char *utf8)
{
    if (!utf8 || !utf8[0]) return;
    int wlen = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, NULL, 0);
    if (wlen <= 0) return;
    if (!OpenClipboard(owner)) return;
    EmptyClipboard();
    HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, (size_t)wlen * sizeof(wchar_t));
    if (hg) {
        wchar_t *dst = (wchar_t *)GlobalLock(hg);
        if (dst) {
            MultiByteToWideChar(CP_UTF8, 0, utf8, -1, dst, wlen);
            GlobalUnlock(hg);
            SetClipboardData(CF_UNICODETEXT, hg);
        } else {
            GlobalFree(hg);
        }
    }
    CloseClipboard();
}

static bool read_clipboard_utf8(HWND owner, char *out, size_t cap)
{
    if (!out || cap == 0) return false;
    out[0] = '\0';
    if (!OpenClipboard(owner)) return false;
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    bool ok = false;
    if (h) {
        const wchar_t *ws = (const wchar_t *)GlobalLock(h);
        if (ws) {
            int n = WideCharToMultiByte(CP_UTF8, 0, ws, -1, out, (int)cap, NULL, NULL);
            ok = (n > 1);
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    return ok;
}

static LRESULT CALLBACK QrShowProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT cr;
        GetClientRect(h, &cr);
        FillRect(dc, &cr, CkbShellBrush(BRUSH_BG));

        /* 繪製 QR 碼（含 4-module 白色 quiet zone，確保手機與掃碼槍可掃描） */
        int quiet = 4;
        int total_mod = s.qr_code.size + quiet * 2;
        int box_px = 280;
        int cell = total_mod > 0 ? box_px / total_mod : 4;
        if (cell < 3) cell = 3;
        int draw_sz = cell * total_mod;
        int ox = (cr.right - draw_sz) / 2;
        int oy = 24;

        RECT bg = { ox, oy, ox + draw_sz, oy + draw_sz };
        HBRUSH white_br = (HBRUSH)GetStockObject(WHITE_BRUSH);
        HBRUSH black_br = (HBRUSH)GetStockObject(BLACK_BRUSH);
        FillRect(dc, &bg, white_br);

        for (int y = 0; y < s.qr_code.size; ++y) {
            for (int x = 0; x < s.qr_code.size; ++x) {
                if (CkbQrGetModule(&s.qr_code, x, y)) {
                    RECT mr = {
                        ox + (x + quiet) * cell,
                        oy + (y + quiet) * cell,
                        ox + (x + quiet + 1) * cell,
                        oy + (y + quiet + 1) * cell
                    };
                    FillRect(dc, &mr, black_br);
                }
            }
        }
        EndPaint(h, &ps);
        return 0;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
        return CkbShellThemeColor((HWND)l, (HDC)w);
    case WM_COMMAND:
        if (LOWORD(w) == ID_T3_QR_COPY) {
            copy_text_to_clipboard(h, s.qr_uri);
            if (s.api && s.api->set_status)
                s.api->set_status(L"已複製房間 QR 加入連結至剪貼簿");
            return 0;
        }
        if (LOWORD(w) == ID_T3_QR_CLOSE) {
            DestroyWindow(h);
            return 0;
        }
        return 0;
    case WM_DESTROY:
        s.qr_show_wnd = NULL;
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static void open_qr_show_dialog(void)
{
    if (!s.in_room) return;
    if (s.qr_show_wnd && IsWindow(s.qr_show_wnd)) {
        SetForegroundWindow(s.qr_show_wnd);
        return;
    }

    char host[128];
    wchar_t hw[128], pw[16];
    GetWindowTextW(s.host_edit, hw, 128);
    GetWindowTextW(s.port_edit, pw, 16);
    wide_to_utf8(hw, host, sizeof(host));
    trim_ascii(host);
    if (!host[0]) copy_str(host, sizeof(host), "127.0.0.1");
    int port = _wtoi(pw);
    if (port < 1 || port > 65535) port = 1883;

    if (!CkbQrBuildJoinUri(host, (uint16_t)port, s.room_id, CKB_ROLE_PLAYER,
                           s.qr_uri, sizeof(s.qr_uri)) ||
        !CkbQrEncode(s.qr_uri, &s.qr_code)) {
        MessageBoxW(s.page, L"無法產生房間 QR 碼（連結過長或房間碼無效）。",
                    L"QR 碼錯誤", MB_OK | MB_ICONWARNING);
        return;
    }

    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = QrShowProc;
    wc.hInstance = s.hinst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = CkbShellBrush(BRUSH_BG);
    wc.lpszClassName = L"CkbQrShowWnd";
    RegisterClassExW(&wc);

    HWND owner = s.api ? s.api->main_hwnd : s.page;
    s.qr_show_wnd = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName,
                                    L"房間 QR 碼（掃描或複製加入）",
                                    WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                                    CW_USEDEFAULT, CW_USEDEFAULT, 420, 460,
                                    owner, NULL, s.hinst, NULL);
    if (!s.qr_show_wnd) return;

    wchar_t uri_w[CKB_QR_MAX_URI + 1];
    utf8_to_wide(s.qr_uri, uri_w, CKB_QR_MAX_URI + 1);
    CkbShellMakeStaticML(s.qr_show_wnd, uri_w, 20, 322, 366, 46, 0, FONT_SMALL);
    CkbShellMakeButton(s.qr_show_wnd, L"複製加入連結", 0, 20, 376, 190, 38, ID_T3_QR_COPY);
    CkbShellMakeButton(s.qr_show_wnd, L"關閉", 0, 226, 376, 160, 38, ID_T3_QR_CLOSE);
}

static bool apply_qr_join_text(const char *raw)
{
    CkbJoinUri parsed;
    if (!CkbQrParseJoinUri(raw, &parsed)) return false;

    wchar_t rw[32];
    utf8_to_wide(parsed.room_id, rw, 32);
    SetW(s.room_edit, rw);
    SendMessageW(s.role_combo, CB_SETCURSEL,
                 parsed.role == CKB_ROLE_SPECTATOR ? 1 : 0, 0);

    if (parsed.has_broker) {
        wchar_t hw[128], pw[16];
        utf8_to_wide(parsed.host, hw, 128);
        swprintf(pw, 16, L"%u", (unsigned int)parsed.port);
        SetW(s.host_edit, hw);
        SetW(s.port_edit, pw);
    }

    if (s.api && s.api->set_status) {
        wchar_t msg[160];
        swprintf(msg, 160, L"已從 QR 連結填入房間 %ls（請連線 Broker 或按加入房間）", rw);
        s.api->set_status(msg);
    }

    if (s.conn_state == MQTT_ST_CONNECTED) {
        enter_mqtt_room(false);
    } else if (parsed.has_broker) {
        start_mqtt_connect();
    }
    return true;
}

static LRESULT CALLBACK QrJoinProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
        return CkbShellThemeColor((HWND)l, (HDC)w);
    case WM_COMMAND:
        switch (LOWORD(w)) {
        case ID_T3_QRJ_PASTE: {
            char clip[CKB_QR_MAX_URI + 1];
            if (read_clipboard_utf8(h, clip, sizeof(clip))) {
                wchar_t cw[CKB_QR_MAX_URI + 1];
                utf8_to_wide(clip, cw, CKB_QR_MAX_URI + 1);
                SetW(s.qr_join_edit, cw);
                if (apply_qr_join_text(clip)) {
                    DestroyWindow(h);
                } else {
                    MessageBoxW(h, L"剪貼簿內容不是有效的 QR 加入連結或房間碼。",
                                L"解析失敗", MB_OK | MB_ICONWARNING);
                }
            } else {
                MessageBoxW(h, L"剪貼簿目前沒有文字內容。", L"提示", MB_OK | MB_ICONINFORMATION);
            }
            return 0;
        }
        case ID_T3_QRJ_APPLY: {
            wchar_t tw[CKB_QR_MAX_URI + 1];
            char utf8[CKB_QR_MAX_URI + 1];
            GetWindowTextW(s.qr_join_edit, tw, CKB_QR_MAX_URI + 1);
            wide_to_utf8(tw, utf8, sizeof(utf8));
            if (apply_qr_join_text(utf8)) {
                DestroyWindow(h);
            } else {
                MessageBoxW(h,
                            L"格式不正確。\n請貼上 ckb://join?host=...&port=...&room=... 連結，或 4..12 碼英數房間碼。",
                            L"解析失敗", MB_OK | MB_ICONWARNING);
            }
            return 0;
        }
        case ID_T3_QRJ_CANCEL:
            DestroyWindow(h);
            return 0;
        }
        return 0;
    case WM_DESTROY:
        s.qr_join_wnd = NULL;
        s.qr_join_edit = NULL;
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static void open_qr_join_dialog(void)
{
    if (s.qr_join_wnd && IsWindow(s.qr_join_wnd)) {
        SetForegroundWindow(s.qr_join_wnd);
        return;
    }
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = QrJoinProc;
    wc.hInstance = s.hinst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = CkbShellBrush(BRUSH_BG);
    wc.lpszClassName = L"CkbQrJoinWnd";
    RegisterClassExW(&wc);

    HWND owner = s.api ? s.api->main_hwnd : s.page;
    s.qr_join_wnd = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName,
                                    L"透過 QR 碼／連結加入房間",
                                    WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                                    CW_USEDEFAULT, CW_USEDEFAULT, 520, 250,
                                    owner, NULL, s.hinst, NULL);
    if (!s.qr_join_wnd) return;

    CkbShellMakeStaticML(s.qr_join_wnd,
        L"請用掃碼槍掃描、或從手機複製房間 QR 連結貼至下方\n"
        L"支援：ckb://join?host=IP&port=1883&room=RM1001&role=player 或純房間碼",
        18, 14, 470, 48, 0, FONT_SMALL);

    s.qr_join_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                     WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                     18, 72, 470, 34, s.qr_join_wnd,
                                     (HMENU)(INT_PTR)ID_T3_QRJ_EDIT, s.hinst, NULL);
    SendMessageW(s.qr_join_edit, WM_SETFONT, (WPARAM)CkbShellFont(FONT_BODY), TRUE);

    CkbShellMakeButton(s.qr_join_wnd, L"從剪貼簿貼上並加入", 0, 18, 128, 220, 42, ID_T3_QRJ_PASTE);
    CkbShellMakeButton(s.qr_join_wnd, L"解析並加入", 0, 252, 128, 130, 42, ID_T3_QRJ_APPLY);
    CkbShellMakeButton(s.qr_join_wnd, L"取消", 0, 394, 128, 94, 42, ID_T3_QRJ_CANCEL);
    SetFocus(s.qr_join_edit);
}

/* ================= 子頁視窗程序 ================= */

static LRESULT CALLBACK SubProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_ERASEBKGND: {
        RECT r; GetClientRect(h, &r);
        FillRect((HDC)w, &r, CkbShellBrush(BRUSH_BG));
        return 1;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
    case WM_CTLCOLORLISTBOX:
        return CkbShellThemeColor((HWND)l, (HDC)w);
    case WM_COMMAND:
        SendMessageW(s.page, WM_COMMAND, w, l);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static HWND make_sub_panel(HWND parent)
{
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = SubProc;
    wc.hInstance = s.hinst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = CkbShellBrush(BRUSH_BG);
    wc.lpszClassName = L"CkbTask3Sub";
    RegisterClassExW(&wc);
    return CreateWindowExW(0, wc.lpszClassName, L"",
                           WS_CHILD | WS_CLIPCHILDREN,
                           SUB_X, SUB_Y, SUB_W, SUB_H,
                           parent, NULL, s.hinst, NULL);
}

static HWND make_edit(HWND parent, const wchar_t *text, int x, int y, int w, int h, int id)
{
    HWND e = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", text,
                             WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                             x, y, w, h, parent, (HMENU)(INT_PTR)id, s.hinst, NULL);
    if (e) SendMessageW(e, WM_SETFONT, (WPARAM)CkbShellFont(FONT_BODY), TRUE);
    return e;
}

static void build_home(HWND p)
{
    s.conn_badge = CkbShellMakeStaticML(p, conn_state_text(MQTT_ST_OFFLINE),
                                        16, 12, 800, 32, ID_T3_CONN_BADGE, FONT_BODY);

    CkbShellMakeStatic(p, L"玩家暱稱：", 16, 60, 120, 28, 0, FONT_BODY);
    s.nick_edit = make_edit(p, L"Player1", 136, 56, 220, 32, ID_T3_NICK);

    CkbShellMakeStatic(p, L"Broker 位址：", 16, 108, 120, 28, 0, FONT_BODY);
    s.host_edit = make_edit(p, L"127.0.0.1", 136, 104, 240, 32, ID_T3_HOST);

    CkbShellMakeStatic(p, L"連接埠：", 396, 108, 86, 28, 0, FONT_BODY);
    s.port_edit = make_edit(p, L"1883", 482, 104, 90, 32, ID_T3_PORT);

    s.btn_connect = CkbShellMakeButton(p, L"連線 Broker", 0, 588, 100, 114, 38, ID_T3_CONNECT);
    s.btn_disconn = CkbShellMakeButton(p, L"中斷連線", 0, 710, 100, 104, 38, ID_T3_DISCONN);
    EnableWindow(s.btn_disconn, FALSE);

    CkbShellMakeStatic(p, L"房間碼：", 16, 166, 120, 28, 0, FONT_BODY);
    s.room_edit = make_edit(p, L"RM1001", 136, 162, 180, 32, ID_T3_ROOM_IN);

    CkbShellMakeStatic(p, L"身分：", 336, 166, 70, 28, 0, FONT_BODY);
    s.role_combo = CreateWindowExW(0, L"COMBOBOX", L"",
                                   WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST,
                                   406, 162, 170, 120, p, (HMENU)(INT_PTR)ID_T3_ROLE,
                                   s.hinst, NULL);
    SendMessageW(s.role_combo, WM_SETFONT, (WPARAM)CkbShellFont(FONT_BODY), TRUE);
    SendMessageW(s.role_combo, CB_ADDSTRING, 0, (LPARAM)L"參賽玩家");
    SendMessageW(s.role_combo, CB_ADDSTRING, 0, (LPARAM)L"觀戰者（唯讀）");
    SendMessageW(s.role_combo, CB_SETCURSEL, 0, 0);

    s.btn_create = CkbShellMakeButton(p, L"建立房間", 0, 16, 222, 180, 44, ID_T3_CREATE);
    s.btn_join   = CkbShellMakeButton(p, L"加入房間", 0, 212, 222, 180, 44, ID_T3_JOIN);
    s.btn_qr_join = CkbShellMakeButton(p, L"QR 碼／連結加入", 0, 408, 222, 220, 44, ID_T3_QR_JOIN);
    s.btn_demo   = CkbShellMakeButton(p, L"本機示範對戰（玩家）", 0, 16, 290, 260, 46, ID_T3_DEMO);
    s.btn_demo_spec = CkbShellMakeButton(p, L"本機示範（觀戰模式）", 0, 292, 290, 260, 46, ID_T3_DEMO_SPEC);

    s.home_info = CkbShellMakeStaticML(p,
        L"說明：\n"
        L"• MQTT 連線模式：使用內建 C11 MQTT 3.1.1 Worker Thread（背景執行緒＋非同步佇列），不凍結 UI。\n"
        L"• 協定主題：ckb/v1/rooms/{room_id}/state｜question｜scoreboard｜players/{id}/presence｜answer。\n"
        L"• 本機示範模式：無須外部 Broker，直接在應用程式內以相同的權威遊戲核心驅動\n"
        L"  大廳→準備→倒數→即時答題／觀戰→排行榜→結算完整流程。\n"
        L"• 安全性：不內嵌任何密碼／私鑰；正式公開環境請搭配 TLS、ACL 與遠端權威遊戲服務。",
        16, 366, 800, 175, ID_T3_HOME_INFO, FONT_SMALL);
}

static void build_lobby(HWND p)
{
    s.lobby_hdr = CkbShellMakeStaticML(p, L"尚未加入房間", 16, 16, 800, 44, ID_T3_LOBBY_HDR, FONT_BODY);
    s.lobby_list = CkbShellMakeStaticML(p, L"（目前無房間資料）", 16, 80, 800, 320, ID_T3_LOBBY_LIST, FONT_BODY);
    s.btn_ready = CkbShellMakeButton(p, L"已準備", 0, 16, 430, 160, 46, ID_T3_READY_BTN);
    s.btn_start = CkbShellMakeButton(p, L"開始比賽（房主）", 0, 190, 430, 200, 46, ID_T3_START_BTN);
    s.btn_lobby_qr = CkbShellMakeButton(p, L"顯示房間 QR 碼", 0, 404, 430, 200, 46, ID_T3_LOBBY_QR);
    s.btn_leave = CkbShellMakeButton(p, L"離開房間", 0, 618, 430, 160, 46, ID_T3_LEAVE_BTN);
}

static void build_game(HWND p)
{
    s.g_hdr = CkbShellMakeStaticML(p, L"尚未進入任何比賽房間", 16, 12, 800, 36, ID_T3_G_HEADER, FONT_BODY);
    s.g_prompt = CkbShellMakeStaticML(p, L"等待題目同步…", 16, 58, 800, 118, ID_T3_G_PROMPT, FONT_BODY);

    for (int i = 0; i < 4; ++i) {
        int col = i % 2, row = i / 2;
        s.g_opt[i] = CkbShellMakeButton(p, L"—", 0,
                                        16 + col * 410, 192 + row * 56, 390, 46,
                                        ID_T3_G_OPT1 + i);
        EnableWindow(s.g_opt[i], FALSE);
    }

    s.g_feedback = CkbShellMakeStaticML(p, L"", 16, 314, 800, 38, ID_T3_G_FEEDBACK, FONT_BODY);
    CkbShellMakeStatic(p, L"即時排行榜（權威計分）：", 16, 366, 300, 26, 0, FONT_SMALL);
    s.g_mini = CkbShellMakeStaticML(p, L"尚無排行資料。", 16, 396, 580, 130, ID_T3_G_MINI, FONT_SMALL);
    s.g_leave = CkbShellMakeButton(p, L"離開房間", 0, 650, 474, 160, 44, ID_T3_G_LEAVE);
}

static void build_rank(HWND p)
{
    CkbShellMakeStatic(p, L"權威即時排行榜", 16, 16, 400, 36, 0, FONT_BODY);
    s.rank_text = CkbShellMakeStaticML(p, L"尚無權威排行榜資料。", 16, 68, 800, 380, ID_T3_RANK_TEXT, FONT_BODY);
    s.rank_back = CkbShellMakeButton(p, L"返回比賽／大廳", 0, 16, 472, 200, 44, ID_T3_RANK_BACK);
}

static void build_result(HWND p)
{
    s.res_text = CkbShellMakeStaticML(p, L"尚無結算資料。", 16, 20, 800, 400, ID_T3_RES_TEXT, FONT_BODY);
    s.res_lobby = CkbShellMakeButton(p, L"回到大廳", 0, 16, 456, 180, 46, ID_T3_RES_LOBBY);
    s.res_home  = CkbShellMakeButton(p, L"回首頁", 0, 212, 456, 180, 46, ID_T3_RES_HOME);
}

static void draw_subnav(LPDRAWITEMSTRUCT di)
{
    int idx = di->CtlID - ID_T3_NAV_HOME;
    if (idx < 0 || idx >= NAV_COUNT) return;
    BOOL active = (idx == s.sub);
    HDC dc = di->hDC;
    FillRect(dc, &di->rcItem, active ? CkbShellBrush(BRUSH_ACTIVE) : CkbShellBrush(BRUSH_PANEL));
    if (active) {
        RECT bar = di->rcItem; bar.top = bar.bottom - 3;
        FillRect(dc, &bar, CkbShellBrush(BRUSH_ACCENT));
    }
    HFONT old = (HFONT)SelectObject(dc, CkbShellFont(FONT_BODY));
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, active ? THEME_TEXT : THEME_MUTED);
    DrawTextW(dc, s_subnav_names[idx], -1, &di->rcItem, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, old);
}

static LRESULT CALLBACK PageProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_ERASEBKGND: {
        RECT r; GetClientRect(h, &r);
        FillRect((HDC)w, &r, CkbShellBrush(BRUSH_BG));
        return 1;
    }
    case WM_DRAWITEM: {
        LPDRAWITEMSTRUCT di = (LPDRAWITEMSTRUCT)l;
        if (di->CtlID >= ID_T3_NAV_HOME && di->CtlID <= ID_T3_NAV_RESULT)
            draw_subnav(di);
        return 0;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
    case WM_CTLCOLORLISTBOX:
        return CkbShellThemeColor((HWND)l, (HDC)w);
    case WM_APP_CKB_NET:
        drain_net_events();
        return 0;
    case WM_TIMER:
        if (w == T3_TIMER_ID) on_demo_tick();
        return 0;
    case WM_COMMAND: {
        int id = LOWORD(w);
        if (id >= ID_T3_NAV_HOME && id <= ID_T3_NAV_RESULT) {
            switch_sub(id - ID_T3_NAV_HOME);
            return 0;
        }
        switch (id) {
        case ID_T3_CONNECT: start_mqtt_connect(); return 0;
        case ID_T3_DISCONN:
            if (s.demo_mode) { leave_room(); return 0; }
            MqttWorkerStop(s.worker);
            s.conn_state = MQTT_ST_OFFLINE;
            refresh_conn_ui();
            return 0;
        case ID_T3_CREATE: enter_mqtt_room(true); return 0;
        case ID_T3_JOIN:   enter_mqtt_room(false); return 0;
        case ID_T3_QR_JOIN: open_qr_join_dialog(); return 0;
        case ID_T3_LOBBY_QR: open_qr_show_dialog(); return 0;
        case ID_T3_DEMO:      start_demo(CKB_ROLE_PLAYER); return 0;
        case ID_T3_DEMO_SPEC: start_demo(CKB_ROLE_SPECTATOR); return 0;
        case ID_T3_READY_BTN:
            s.my_ready = !s.my_ready;
            if (s.demo_mode)
                CkbSrvSetReady(&s.demo_srv, s.room_id, s.my_id, s.my_ready);
            refresh_lobby_ui();
            return 0;
        case ID_T3_START_BTN:
            if (s.demo_mode) {
                if (CkbSrvStartGame(&s.demo_srv, s.room_id, s.my_id)) {
                    s.answered_this_round = false;
                    refresh_lobby_ui();
                    refresh_game_ui();
                    switch_sub(2);
                }
            }
            return 0;
        case ID_T3_LEAVE_BTN:
        case ID_T3_G_LEAVE:
            leave_room();
            return 0;
        case ID_T3_G_OPT1:
        case ID_T3_G_OPT2:
        case ID_T3_G_OPT3:
        case ID_T3_G_OPT4:
            submit_choice(id - ID_T3_G_OPT1);
            return 0;
        case ID_T3_RANK_BACK:
            switch_sub(s.in_room ? 2 : 0);
            return 0;
        case ID_T3_RES_LOBBY:
            if (s.demo_mode) {
                CkbSrvReturnLobby(&s.demo_srv, s.room_id, s.demo_srv.host_id);
                refresh_lobby_ui();
                switch_sub(1);
            } else {
                switch_sub(s.in_room ? 1 : 0);
            }
            return 0;
        case ID_T3_RES_HOME:
            leave_room();
            return 0;
        }
        return 0;
    }
    }
    return DefWindowProcW(h, m, w, l);
}

HWND PageTask3Create(HINSTANCE hinst, HWND parent, const RECT *rc, CkbShellApi *api)
{
    memset(&s, 0, sizeof(s));
    s.hinst = hinst;
    s.api = api;
    snprintf(s.my_id, sizeof(s.my_id), "p_%04lx", (unsigned long)(GetTickCount() & 0xFFFFu));
    strcpy(s.my_nick, "Player1");
    s.worker = MqttWorkerCreate();

    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = PageProc;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = CkbShellBrush(BRUSH_BG);
    wc.lpszClassName = L"CkbPageTask3";
    RegisterClassExW(&wc);

    s.page = CreateWindowExW(0, wc.lpszClassName, L"Task3",
                             WS_CHILD | WS_CLIPCHILDREN,
                             rc->left, rc->top,
                             rc->right - rc->left, rc->bottom - rc->top,
                             parent, NULL, hinst, NULL);
    if (!s.page) return NULL;

    for (int i = 0; i < NAV_COUNT; ++i) {
        s.nav[i] = CkbShellMakeButton(s.page, s_subnav_names[i], BS_OWNERDRAW,
                                      16 + i * 168, 16, 160, 42, s_nav_ids[i]);
        s.subs[i] = make_sub_panel(s.page);
    }

    build_home(s.subs[0]);
    build_lobby(s.subs[1]);
    build_game(s.subs[2]);
    build_rank(s.subs[3]);
    build_result(s.subs[4]);

    refresh_conn_ui();
    refresh_lobby_ui();
    refresh_game_ui();
    refresh_rank_ui();
    switch_sub(0);
    return s.page;
}

void PageTask3Destroy(HWND page)
{
    (void)page;
    if (s.qr_show_wnd && IsWindow(s.qr_show_wnd)) DestroyWindow(s.qr_show_wnd);
    if (s.qr_join_wnd && IsWindow(s.qr_join_wnd)) DestroyWindow(s.qr_join_wnd);
    KillTimer(s.page, T3_TIMER_ID);
    if (s.worker) {
        MqttWorkerDestroy(s.worker);
        s.worker = NULL;
    }
}
