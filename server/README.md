# C Keyword Battle — 遠端 MQTT Broker 與權威遊戲服務部署指南

本目錄提供 **Mosquitto MQTT Broker（WebSocket + TLS + ACL）** 與 **權威遊戲服務端（`game_service.js`）** 的正式部署範本。

> **安全原則**：請勿把 Broker 密碼、憑證私鑰或 token 寫進前端網頁或桌機版原始碼。
> 玩家與觀戰者一律使用 **後端自動簽發的臨時 MQTT 憑證**（單場比賽臨時 Player ID），本專案不建立永久使用者帳號。

## 1. 建立 Mosquitto 帳號與密碼檔
```bash
# 建立權威服務端帳號
sudo mosquitto_passwd -c /etc/mosquitto/passwd ckb_service

# 建立 Dynamic Security 管理帳號（僅存在後端環境變數，絕不送往前端）
sudo mosquitto_passwd -b /etc/mosquitto/passwd ckb_dynsec_admin "CHANGE_ME_STRONG_PASSWORD"

# 建立唯讀觀戰帳號（選用）
sudo mosquitto_passwd -b /etc/mosquitto/passwd ckb_spectator "CHANGE_ME_STRONG_PASSWORD"

# 建立玩家帳號（傳統靜態帳號：ACL 只允許寫自己的 presence；answer 發布一律改由後端 Credential API 簽發的臨時 Dynamic Security 憑證授權，勿依賴靜態玩家帳號）
sudo mosquitto_passwd -b /etc/mosquitto/passwd player1 "CHANGE_ME_STRONG_PASSWORD"
```

## 2. 套用設定與 TLS 憑證
1. 將 `mosquitto.conf` 與 `acl.conf` 複製到 `/etc/mosquitto/`。
2. 將 `mosquitto.conf` 中的 `YOUR_DOMAIN` 替換為您的網域（可用 Let's Encrypt `certbot` 取得免費 TLS 憑證）。
3. 開放防火牆連接埠：`8883`（桌機 TLS MQTT）、`8443`（網頁 WSS）與 Credential API 連接埠（預設 `3000`）。
4. 重啟服務：
   ```bash
   sudo systemctl restart mosquitto
   ```

> **本機開發測試（無 TLS）**：可自行另建開發用 config 監聽 `listener 8083` + `protocol websockets` + `listener 1883` + `protocol mqtt`（僅限 localhost，勿公開至網際網路）。

## 3. 啟動權威遊戲服務端
```bash
cd server
npm install

# 以環境變數傳入連線資訊（切勿寫死於原始碼）
MQTT_URL=mqtts://YOUR_DOMAIN:8883 \
MQTT_USER=ckb_service \
MQTT_PASS=YOUR_SERVICE_PASSWORD \
DYNSEC_USER=ckb_dynsec_admin \
DYNSEC_PASS=YOUR_DYNSEC_ADMIN_PASSWORD \
WEB_ORIGIN=https://YOUR_WEB_DOMAIN \
API_HOST=0.0.0.0 \
API_PORT=3000 \
node game_service.js
```
Windows PowerShell：
```powershell
$env:MQTT_URL="mqtts://YOUR_DOMAIN:8883"
$env:MQTT_USER="ckb_service"
$env:MQTT_PASS="YOUR_SERVICE_PASSWORD"
$env:DYNSEC_USER="ckb_dynsec_admin"
$env:DYNSEC_PASS="YOUR_DYNSEC_ADMIN_PASSWORD"
$env:WEB_ORIGIN="https://YOUR_WEB_DOMAIN"
$env:API_HOST="0.0.0.0"
$env:API_PORT="3000"
node game_service.js
```

### 環境變數說明

| 變數 | 必填 | 預設值 | 說明 |
|---|---|---|---|
| `MQTT_URL` | 是 | — | 權威服務端連線的 Broker（如 `mqtts://YOUR_DOMAIN:8883`）。未設定時服務端直接退出。 |
| `MQTT_USER` / `MQTT_PASS` | 依 Broker 設定 | 空 | 服務端帳號（`acl.conf` 的 `ckb_service`）。 |
| `DYNSEC_URL` | 否 | 同 `MQTT_URL` | Dynamic Security 控制連線。 |
| `DYNSEC_USER` / `DYNSEC_PASS` | 是 | — | Dynamic Security 管理帳密（只存在後端環境變數）。**未設定時 `game_service.js` 啟動即失敗**（`dynamic_security.js` 明確要求三者齊全）。 |
| `WEB_ORIGIN` | 前端（瀏覽器）使用 API 時必填 | 空 | 允許呼叫 Credential API 的網頁來源（CORS）。未設定時，任何帶 `Origin` 標頭的瀏覽器請求都會收到 403；無 Origin 的伺服器端呼叫（curl）仍可通行。 |
| `API_HOST` / `API_PORT` | 否 | `127.0.0.1` / `3000` | Credential API 監聽位址。公開部署需 `API_HOST=0.0.0.0` 並由反向代理／防火牆保護。 |
| `API_RATE_LIMIT` | 否 | `30` | 每 IP 每分鐘最多請求數。 |
| `MQTT_WS_HOST` | 是（Web 版） | — | 公開 Broker 網域，不含協定。API 會將此值回傳前端。 |
| `MQTT_WS_PORT` | 否 | `8443` | Mosquitto WSS listener 連接埠。 |
| `MQTT_WS_TLS` | 否 | `true` | 正式環境必須使用 WSS。 |
| `CKB_STATE_FILE` | 否 | `/var/lib/ckb-service/rooms.json` | W2.5：service 持久化「目前擁有 retained 資料的 room id」清單。service 啟動時讀出上一個世代的房間、逐一 tombstone 其 retained `state`/`scoreboard` 並撤銷憑證，再重置為空；房間建立／清理時即時更新。需可寫目錄（`mkdir -p` 由 service 自動建立）。 |

> **啟動順序**：Credential API 在「Broker 已連線」且「Dynamic Security 已就緒」之後才會監聽；
> 這兩個前置條件之一未滿足前，API 不會啟動。Dynamic Security 初始化失敗會使整個服務端退出。

## 4. Credential API（臨時憑證簽發）

| Endpoint | 方法 | 說明 |
|---|---|---|
| `/api/rooms` | POST | 建立新房間並為建立者簽發臨時玩家憑證。回應 201。 |
| `/api/rooms/{roomId}/join` | POST | 加入既有房間（`body.role` 可為 `player`／`spectator`）。房間不存在時 404。 |

回應欄位：

```json
{
  "roomId": "ROOM12",
  "playerId": "p_ABC...",
  "role": "player",
  "mqtt": { "username": "ckb_ROOM12_p_ABC...", "password": "<random>", "clientId": "ckb_p_ABC..." },
  "expiresAt": 1799999999999
}
```

- 憑證由後端依玩家角色動態建立 Dynamic Security role 與 MQTT client（`dynamic_security.js`），到期自動撤銷。
- 比賽結束（FINISHED）：最終 state 與 scoreboard 先以 **live（non-retained）QoS 1** 送達已訂閱玩家、等待 Broker ACK 後，才清除 retained state／scoreboard（tombstone）、撤銷該房間全部憑證並刪除房間資料（**保留時間 0 分鐘**，實作於 `room_cleanup.js`，測試於 `tests/room_cleanup.test.js`）。
- **service 重啟清掃（W2.5）**：`retained_state.js` 以 `CKB_STATE_FILE` 持久化目前擁有 retained 資料的 room id；service 啟動時讀出上一世代的房間並逐一 tombstone 其 retained `state`/`scoreboard`（`room_cleanup.cleanupStaleRetainedData`），避免 `persistence true` 落碟的舊 retained 資料被下次同 room 的 joiner 重放。
- QR Code 不包含 MQTT 密碼；前端（`web/js/task3.js`）建立／加入遠端房間時先向 Credential API 取得臨時憑證，再以該憑證連線 Broker。

## 5. 部署網頁版至 GitHub Pages / Cloudflare Pages
- **GitHub Pages**：將 `web/` 內容推送至分支並於 Settings → Pages 啟用 HTTPS。
- **Cloudflare Pages**：連結 Repo，Build output directory 設為 `web`（Build command 留空即可）。
- 部署完成後，網頁會自動使用 `https://...#join?room=...` 產生可掃描 QR 碼，手機掃描即可開啟並啟用相機掃碼。

## 6. 尚待真實 Broker 環境驗收（Mock 測試不能替代）

下列項目必須在真實 Mosquitto + Dynamic Security Plugin 環境驗證（W2.3 之後的階段）：

1. Mosquitto Dynamic Security Plugin 已安裝，控制主題 `$CONTROL/dynamic-security/v1` 可正常 `createRole`／`createClient`／`deleteClient`／`deleteRole`。
2. Dynamic Security 管理帳號僅存在後端環境變數，且只能存取 `$CONTROL/#`。
3. **`acl.conf` 的靜態 answer 寫入規則已收緊（W2.3 完成）**：原來的 `pattern write ... players/%u/answer` 是靜態寬鬆規則——啟用 Dynamic Security Plugin 後靜態 ACL 與動態 ACL 會併合（union），會把 answer 發布權給任何使用者（包含動態簽發的觀戰者帳號）。該規則已從 `server/acl.conf` 移除（回歸測試：`tests/acl_conf.test.js`），answer 發布權改由 Dynamic Security 依角色簽發（player 可、spectator 不可）。**已於真實 Broker + Plugin 環境驗收（2026-12-24）：觀戰者帳號無法發布 answer（broker `Denied PUBLISH`，PUBACK rc135）。**
4. 玩家無法跨房間發布、無法冒用他人 playerId（憑證綁定 clientid `ckb_{playerId}`）。**已於真實 Broker 驗收（2026-12-24）：跨 player 發布 answer 被拒（rc135）。**
5. 過期憑證重連被 Broker 拒絕；前端重連不無限重播過期憑證（W2.4）。**已驗收：** Broker 端——憑證被 `deleteClient` 撤銷（等同 TTL 過期）後，舊憑證重連被 CONNACK 拒絕（Not authorized）；前端端——`web/js/mqtt_ws.js` 在 `expiresAt` 過期後停止自動重連（改為 `expired` 狀態請重新加入，回歸測試 `tests/web_mqtt_ws.test.js`）。
6. Game Service 重啟後，不會留下舊房間的 retained 資料（W2.5）。**已實作並驗收：** service 以 `CKB_STATE_FILE`（預設 `/var/lib/ckb-service/rooms.json`）持久化「目前擁有 retained 資料的 room id」清單（`retained_state.js`）；房間建立時 `track`、`finishRoom` 成功後 `untrack`。啟動時（首次 Broker 連線＋Dynamic Security 就緒）讀出上一世代的房間，逐一 tombstone 其 retained `state`/`scoreboard` 並撤銷憑證（`room_cleanup.cleanupStaleRetainedData`），再重置清單為空。因 `persistence true` 會把 retained 資料落碟，重啟後仍能正確清掃。實測：建立房間→落 retained state→重啟 service→retained state 被清（probe 讀到空）。**限制：** 重啟後 service 端已無該房間的 in-memory 憑證記錄，故啟動時撤銷僅為 best-effort；retained 資料的 tombstone 才是 W2.5 的核心保證。
7. 公開 Broker 網域、WSS 連接埠、TLS 憑證與 Game Service 部署位置（W2.7）。

> **真實 Broker 部署陷阱（Mock 測試抓不到，2026-12-24 本地驗收發現）**
> - `per_listener_settings true` 時，`plugin` 指令必須寫在「每個」listener block 內；寫在全域會讓 `$CONTROL` 分發找不到 callback、控制通道靜默無回應。
> - `$CONTROL` 存取需由「靜態 ACL」先給管理帳號（plugin 自身 ACL 永不 fall-through 到 `$CONTROL`，且不能自己簽發第一份管理憑證）。`server/acl.conf` 目前**沒有** `ckb_dynsec_admin` 的 `$CONTROL` 條目，公開部署（W2.7）前需補上或明令部署者自加。
> - dynsec data store `dynsec.json` 須預建（0-byte 即可），缺檔 plugin 不啟動。
> - Windows 上 dynsec 落盤用 `rename(tmp,target)` 對已存在目標回 EEXIST → `dynsec.json` 事實上不更新；記憶體態照樣運作，重啟後所有動態憑證消失（對暫時憑證屬正確行為）。


## 7. W2 Credential API 設定補充

Web 版任務 3 的「Credential API」欄位必須填入後端 API 的 HTTPS origin（例如 `https://api.example.com`），不可填 MQTT Broker 網址。API 會在憑證回應中提供 `mqtt.host`、`mqtt.port` 與 `mqtt.tls`，前端依此連線，不再把 Broker Host 當作 API fallback。

Mosquitto WSS listener 範本使用 `8443`。請將 `MQTT_WS_HOST` 設為同一個公開 DNS 名稱，並確認其 TLS 憑證涵蓋該名稱。GitHub Pages 本身只提供靜態前端，不會執行此 Credential API 或 MQTT Broker。

範例環境變數請參考 `.env.example`。部署時請把 `WEB_ORIGIN=https://stust-57.github.io`、`MQTT_WS_HOST`、`MQTT_WS_PORT=8443`、`MQTT_WS_TLS=true` 與既有 MQTT/Dynamic Security 機密設定一併放在後端環境變數。

## EMQX Cloud deployment (W2)

The W2 branch supports **EMQX Cloud Dedicated / Dedicated Flex** through
`server/emqx_cloud.js`. The manager creates a non-superuser MQTT account,
adds username-scoped topic rules, and on expiry/room cleanup kicks the active
client and deletes both the authorization rules and authentication account.

**EMQX Cloud Serverless is not supported for automatic temporary credential
provisioning**: its documented Broker Deployment API exposes client, subscription,
and message operations, but not the built-in authentication-user / authorization
rule management endpoints used by this implementation. Use Dedicated or
Dedicated Flex for this W2 credential flow.

### One-time EMQX Cloud console setup

1. Create a Dedicated or Dedicated Flex deployment.
2. Under Access Control -> Authentication, enable the password-based built-in
   database authenticator.
3. Under Access Control -> Authorization, enable the built-in database
   authorizer. Configure the global fallback to deny unmatched operations
   (whitelist mode where available; otherwise add an All Users deny rule for
   `#`). Ensure no earlier authorizer grants broad access.
4. Create a non-superuser service account named `ckb_service` under
   Authentication. Give this account permission to publish and subscribe to
   `ckb/v1/rooms/#` using a username-scoped authorization rule. Do not grant
   this account superuser status.
5. Create a Deployment API Key with the required permissions for:
   - POST/DELETE `/api/v5/authentication/password_based:built_in_database/users`
   - POST/DELETE `/api/v5/authorization/sources/built_in_database/rules/users`
   - DELETE `/api/v5/clients/{clientid}`
6. Copy the Deployment App ID and App Secret into the backend environment only.
   Never put them in `web/`, browser JavaScript, or a public repository.
7. Set `MQTT_URL`, `MQTT_WS_HOST`, and `MQTT_WS_PORT` to the exact broker
   connection values shown in the deployment Overview. Serverless uses WSS
   port 8084; Dedicated Flex commonly exposes WSS on 8084 when TLS is enabled.
   Verify the actual port shown by your deployment.

### Environment

Copy `.env.example` into a private environment file or process manager secret
store, then set `BROKER_PROVIDER=emqx-cloud`. Required variables are
`MQTT_URL`, `MQTT_USER`, `MQTT_PASS`, `EMQX_API_URL`, `EMQX_API_KEY`,
`EMQX_API_SECRET`, and `MQTT_WS_HOST`. The API URL should be the HTTPS
management API host; the manager appends `/api/v5`.

Run:

```sh
npm install
npm test
npm start
```

The API manager uses EMQX Cloud's built-in database API. It creates each
temporary username as `ckb_{roomId}_{playerId}`, applies same-room read
permissions, allows only that player's presence and (for players) answer
publish, and appends a room-topic deny rule. Spectators do not receive answer
publish permission. Credential expiry and match cleanup attempt to kick the
client, remove its ACL rules, and delete its authentication user.

### Required broker authorization checks

Before public play, verify with two disposable users that:
- player A can publish only its own presence and answer topics;
- player B cannot publish as player A;
- spectators cannot publish any answer;
- users cannot subscribe to another room;
- the service account can receive presence/answer and publish room state,
  question, and scoreboard;
- a revoked user's existing connection is kicked and cannot reconnect.

EMQX Cloud API reference: https://docs.emqx.com/en/cloud/latest/api/dedicated.html
