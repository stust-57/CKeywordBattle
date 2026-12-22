# C Keyword Battle — MQTT Broker 與權威遊戲服務部署指南

本目錄提供 Mosquitto TLS/WSS Broker、Dynamic Security 動態憑證管理，以及 Node.js 權威遊戲服務的部署範本。

> 安全原則：Broker 管理員帳密只放在伺服器環境變數或 Secret Store。不可傳給瀏覽器、桌機用戶端或提交到 Git。

## 1. 需求

- Eclipse Mosquitto 2.0+ 並安裝 Dynamic Security Plugin（建議 Mosquitto 2.1+）。
- Node.js 20+。
- 對外 HTTPS API 與 MQTT over WSS；正式部署應由反向代理提供同源 HTTPS API/WSS 網域。
- Linux 範例使用 `/usr/lib/x86_64-linux-gnu/mosquitto_dynamic_security.so`。實際 plugin 路徑依作業系統與套件而異。

## 2. 初始化 Dynamic Security

1. 安裝 Mosquitto Dynamic Security Plugin。
2. 建立持久化目錄並確保 Mosquitto 執行帳號可寫入：
   ```bash
   sudo install -d -o mosquitto -g mosquitto /var/lib/mosquitto
   ```
3. 首次初始化管理員資料庫（此命令不連線 Broker，會互動式要求設定密碼）：
   ```bash
   sudo -u mosquitto mosquitto_ctrl dynsec init \
     /var/lib/mosquitto/dynamic-security.json ckb_dynsec_admin
   ```
4. 將 `mosquitto.conf` 中 plugin 路徑調整為實際安裝位置，再啟動 Broker。
5. 將 Dynamic Security JSON 限制為 Mosquitto 服務帳號可讀寫；不要公開下載或放進 Web 靜態目錄。

設定檔使用 Dynamic Security 後，不可同時保留舊的 `password_file` / `acl_file` 認證設定。請先備份舊設定，再切換。

## 3. 建立權威遊戲服務帳號

以下命令以本機 Broker 管理員執行；遠端管理時請使用 TLS，並依實際主機調整參數：

```bash
mosquitto_ctrl -h localhost -p 8883 -u ckb_dynsec_admin dynsec createRole ckb_service_role
mosquitto_ctrl -h localhost -p 8883 -u ckb_dynsec_admin dynsec addRoleACL ckb_service_role publishClientSend 'ckb/v1/rooms/#' allow 10
mosquitto_ctrl -h localhost -p 8883 -u ckb_dynsec_admin dynsec addRoleACL ckb_service_role subscribePattern 'ckb/v1/rooms/+/players/+/presence' allow 10
mosquitto_ctrl -h localhost -p 8883 -u ckb_dynsec_admin dynsec addRoleACL ckb_service_role subscribePattern 'ckb/v1/rooms/+/players/+/answer' allow 10
mosquitto_ctrl -h localhost -p 8883 -u ckb_dynsec_admin dynsec createClient ckb_service -i ckb_game_service
mosquitto_ctrl -h localhost -p 8883 -u ckb_dynsec_admin dynsec addClientRole ckb_service ckb_service_role 10
mosquitto_ctrl -h localhost -p 8883 -u ckb_dynsec_admin dynsec setDefaultACLAccess publishClientSend deny
mosquitto_ctrl -h localhost -p 8883 -u ckb_dynsec_admin dynsec setDefaultACLAccess subscribe deny
```

`createClient` 會互動式要求設定服務帳號密碼。請使用 Secret Store 保存密碼。Dynamic Security 管理員帳號與遊戲服務帳號必須分開。

## 4. Node.js 服務環境變數

遊戲資料通道與 Dynamic Security 管理通道使用不同帳號：

```bash
cd server
npm install

export MQTT_URL='mqtts://YOUR_DOMAIN:8883'
export MQTT_USER='ckb_service'
export MQTT_PASS='YOUR_GAME_SERVICE_PASSWORD'

export DYNSEC_URL='mqtts://YOUR_DOMAIN:8883'
export DYNSEC_USER='ckb_dynsec_admin'
export DYNSEC_PASS='YOUR_DYNSEC_ADMIN_PASSWORD'

npm start
```

管理員帳密僅供伺服器端使用，絕不可回傳給瀏覽器。請勿將實際密碼貼入 GitHub issue、聊天或程式碼。

## 5. TLS / WSS 與反向代理

- 桌機 MQTT 使用 TLS listener 8883。
- Web 使用 WSS listener 8443。
- Web API 應由同一 HTTPS 網域的反向代理轉送到 Node.js Game Service；不可把管理 MQTT 連線暴露給瀏覽器。
- 將 `YOUR_DOMAIN` 替換為實際網域，並確認 TLS 憑證涵蓋該網域。
- 防火牆只開放必要的 HTTPS/WSS 入口；不要公開 Dynamic Security 管理介面或管理帳號。

## 6. 測試

在 Repository 根目錄執行：

```bash
node --test tests/task3_qr_join.test.js tests/dynamic_security.test.js
```

這些是自動化測試，使用模擬 MQTT client，不等同於真實 Mosquitto Broker 或跨裝置驗收。
