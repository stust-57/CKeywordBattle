# C Keyword Battle — 遠端 MQTT Broker 與權威遊戲服務部署指南

本目錄提供 **Mosquitto MQTT Broker（WebSocket + TLS + ACL）** 與 **權威遊戲服務端（`game_service.js`）** 的正式部署範本。

> **安全原則**：請勿把 Broker 密碼、憑證私鑰或 token 寫進前端網頁或桌機版原始碼。

## 1. 建立 Mosquitto 帳號與密碼檔
```bash
# 建立權威服務端帳號
sudo mosquitto_passwd -c /etc/mosquitto/passwd ckb_service

# 建立唯讀觀戰帳號（選用）
sudo mosquitto_passwd -b /etc/mosquitto/passwd ckb_spectator "CHANGE_ME_STRONG_PASSWORD"

# 建立玩家帳號（%u 必須對應玩家發送的 player_id，ACL 會限制只能寫自己的 answer/presence）
sudo mosquitto_passwd -b /etc/mosquitto/passwd player1 "CHANGE_ME_STRONG_PASSWORD"
```

## 2. 套用設定與 TLS 憑證
1. 將 `mosquitto.conf` 與 `acl.conf` 複製到 `/etc/mosquitto/`。
2. 將 `mosquitto.conf` 中的 `YOUR_DOMAIN` 替換為您的網域（可用 Let's Encrypt `certbot` 取得免費 TLS 憑證）。
3. 開放防火牆連接埠：`8883`（桌機 TLS MQTT）與 `8443`（網頁 WSS）。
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
node game_service.js
```
Windows PowerShell：
```powershell
$env:MQTT_URL="mqtts://YOUR_DOMAIN:8883"
$env:MQTT_USER="ckb_service"
$env:MQTT_PASS="YOUR_SERVICE_PASSWORD"
node game_service.js
```

## 4. 部署網頁版至 GitHub Pages / Cloudflare Pages
- **GitHub Pages**：將 `web/` 內容推送至分支並於 Settings → Pages 啟用 HTTPS。
- **Cloudflare Pages**：連結 Repo，Build output directory 設為 `web`（Build command 留空即可）。
- 部署完成後，網頁會自動使用 `https://...#join?room=...` 產生可掃描 QR 碼，手機掃描即可開啟並啟用相機掃碼。
