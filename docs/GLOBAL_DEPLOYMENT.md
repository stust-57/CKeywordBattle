# C Keyword Battle — 全球網際網路多人 PK 部署架構

## 正式決策

- 部署模式：公開雲端 VPS，自架 Mosquitto 2.x + Dynamic Security Plugin。
- 不使用 Windows 區域網路主機，不要求玩家位於同一 Wi-Fi。
- 不依賴 EMQX Cloud。
- 前端、Credential API、MQTT WebSocket 使用同一個 HTTPS hostname。
- 沒有自有網域：優先使用 VPS 供應商提供且可指向該 VPS 的 hostname；若供應商只提供 IP，先配置免費動態 DNS hostname，再啟用 HTTPS。
- GitHub Pages 可保留作為原始靜態預覽；正式多人 PK URL 使用 VPS 的 HTTPS hostname，讓 API、WSS 與前端同源。

## 拓樸

```text
Windows / Android / iPhone / 任意網路
              |
              | HTTPS :443 / WSS :443
              v
       Caddy Reverse Proxy
        |       |       |
        |       |       +-- /mqtt --> Mosquitto WebSocket 127.0.0.1:9001
        |       +---------- /api/* -> Credential API 127.0.0.1:3000
        +------------------ /      -> /opt/ckb/web (static app)
                                  |
                                  v
                          Game Service (Node.js)
                                  |
                                  | mqtt://127.0.0.1:1883
                                  v
                         Mosquitto MQTT Broker
                         + Dynamic Security Plugin
```

## 公開連接埠

| Port | 對外 | 用途 |
|---|---|---|
| 80/TCP | 是 | ACME HTTP challenge / HTTPS redirect |
| 443/TCP | 是 | HTTPS、Credential API、MQTT over WSS |
| 1883/TCP | 否 | 僅 VPS loopback，Game Service 與 Dynamic Security |
| 9001/TCP | 否 | 僅 VPS loopback，Caddy 反向代理到 MQTT WebSocket |
| 3000/TCP | 否 | 僅 VPS loopback，Credential API |

不可將 1883、9001、3000 直接公開到 Internet。不可使用明文 ws:// 或將 MQTT 管理帳密放入前端。

## 房間與憑證規則

- 房號固定 6 位數字；有效房間內不得重複。
- 每房最多 8 位成員，包含房主及觀戰者。
- 房號只識別房間，不是 MQTT 密碼。
- 玩家建立或加入房間時，Credential API 驗證房間並簽發短期、房間隔離的 MQTT Dynamic Security 憑證。
- 玩家只可讀取該房間狀態／題目／排行榜及 presence；玩家只能寫入自己的 presence／answer。觀戰者唯讀。
- 比賽開始後拒絕新加入。
- 比賽結束先送出最終排行榜，再清除 retained state、撤銷該房間所有臨時憑證、刪除房間記憶體資料；保留時間 0 分鐘。
- 不建立帳號、個人資料、永久個人成績或雲端歷史紀錄。

## VPS 設定檔

- `server/mosquitto.vps.conf.example`：Broker loopback listener 與 Dynamic Security。
- `server/Caddyfile.vps.example`：HTTPS 與 /mqtt、/api 反向代理。
- `server/.env.vps.example`：Game Service／Credential API 環境變數。

部署前必須依 VPS 作業系統確認 Mosquitto Dynamic Security Plugin 的實際安裝路徑，將它填入 Mosquitto 設定。管理帳密必須以伺服器端秘密環境變數或權限受限的環境檔保存，不可提交至 Git。

## 首次部署步驟

1. 建立支援 Node.js 及 Mosquitto 2.x 的 Linux VPS，設定固定公網 IP。
2. 準備可解析到該 VPS 的 HTTPS hostname。沒有自有網域時，使用供應商 hostname 或免費動態 DNS hostname；單純裸 IP 不作為正式 HTTPS/WSS 網址。
3. 安裝 Caddy、Node.js、Mosquitto 2.x 及 Dynamic Security Plugin。
4. 建立 Dynamic Security 管理帳號 `ckb_dynsec_admin`、Game Service 帳號 `ckb_service`，並套用 `server/acl.conf`。
5. 套用 `server/mosquitto.vps.conf.example`，只讓 1883 與 9001 綁定 127.0.0.1。
6. 複製 `web/` 至 `/opt/ckb/web`，安裝 `server/` 的 Node 相依套件。
7. 依 `server/.env.vps.example` 設定環境變數：`WEB_ORIGIN=https://hostname`、`MQTT_WS_HOST=hostname`、`MQTT_WS_PORT=443`、`MQTT_WS_TLS=true`。
8. 套用 Caddy 設定，讓 Caddy 自動取得／更新 TLS 憑證，並反向代理 /api 與 /mqtt。
9. 將 Game Service 設為 systemd 常駐服務；Credential API 綁定 127.0.0.1:3000。
10. 驗收 HTTPS、WSS、房間建立、跨網路加入、8 人限制、排行榜與結束清理。

## 前端行為

當正式前端從 HTTPS hostname 載入，Credential API 預設使用同源 `location.origin`；Credential API 回傳 Broker hostname 與 443/TLS 設定，瀏覽器使用 `wss://hostname:443/mqtt`。QR Code／深層連結仍保留房號及 Broker hostname／port metadata。

## 驗收限制

CI 測試不等於 VPS 實機驗收。正式完成條件必須包括：不同外部網路（例如家用 Wi-Fi 與手機 4G/5G）同場加入、至少兩位玩家完成一場比賽、8 人上限、無權限跨房訂閱／發布被拒絕、最終排行榜成功送達、retained data 清除及臨時憑證撤銷。
