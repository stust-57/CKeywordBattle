# C Keyword Battle W2 — Windows 區域網路自架部署

本分支使用 **Mosquitto MQTT Broker + Dynamic Security Plugin + Node.js Credential API**。
不使用 EMQX Cloud，也不需要 VPS 或網域。玩家與觀戰者由後端按場次建立臨時 MQTT 憑證；不建立永久帳號。

> 本部署範本只供可信任的家庭／教室／辦公室區域網路測試。預設 MQTT 與 WebSocket 不加密，絕不可將 1883、8083、3000 直接轉發到公網。

## 1. 架構與連接埠

- Windows 主機：Mosquitto、Dynamic Security Plugin、Node.js Game Service、Credential API。
- 同一 Wi-Fi/LAN 的手機或電腦：瀏覽器連線至 Windows 主機。
- TCP 1883：Node.js Game Service 的 MQTT 連線。
- TCP 8083：瀏覽器的 MQTT WebSocket 連線。
- TCP 3000：Credential API。
- TCP 8080：本機 LAN 前端測試伺服器（可自行更換）。

HTTPS GitHub Pages 不適合直接連線這份無 TLS 的 LAN WebSocket 設定，因瀏覽器會阻擋 HTTPS 頁面連線到不安全的 `ws://`。請在 LAN 內以 HTTP 提供 `web/` 前端，並將 API Base 設為同一台 Windows 主機的 LAN IP。

## 2. 安裝 Windows 元件

1. 安裝 Node.js 20 或更新的 LTS 版本。
2. 安裝 Mosquitto 2.x Windows 版本，並確認安裝目錄內有：
   - `mosquitto.exe`
   - `mosquitto_ctrl.exe`
   - `mosquitto_passwd.exe`
   - `mosquitto_dynamic_security.dll`
3. 將專案中的 `server/mosquitto.windows.conf`、`server/acl.conf` 複製到 `C:\ProgramData\mosquitto\`。
4. 建立資料目錄並確認執行 Mosquitto 的 Windows 使用者有讀寫權限：
   ```powershell
   New-Item -ItemType Directory -Force C:\ProgramData\mosquitto
   ```
5. 若 Mosquitto 安裝路徑不同，請修改 `mosquitto.windows.conf` 中的 DLL 路徑。

## 3. 初始化 Broker 與管理帳號

以系統管理員 PowerShell 執行。先初始化 Dynamic Security 資料庫（依提示輸入管理密碼）：

```powershell
mosquitto_ctrl dynsec init C:\ProgramData\mosquitto\dynamic-security.json ckb_dynsec_admin
```

記下此管理帳號密碼，之後設為後端環境變數 `DYNSEC_PASS`。不要將密碼提交至 Git。

建立 Game Service 靜態帳號：

```powershell
mosquitto_passwd -c C:\ProgramData\mosquitto\passwd ckb_service
```

依提示輸入服務端密碼。確認 `C:\ProgramData\mosquitto\acl.conf` 保留：
- `ckb_service` 對 `ckb/v1/rooms/#` 的 read/write。
- `ckb_dynsec_admin` 對 Dynamic Security 控制與回應 Topic 的權限。
- 靜態 ACL 不得包含玩家用的全域 `pattern read`／`pattern write` 規則，否則會繞過房間隔離；玩家／觀戰者的所有房間權限只由 Dynamic Security 的單房間角色簽發。

啟動 Broker（先以互動模式觀察日誌）：

```powershell
mosquitto -c C:\ProgramData\mosquitto\mosquitto.windows.conf -v
```

保持此視窗開啟。確認沒有 plugin 載入錯誤，且 1883、8083 監聽成功。

## 4. 設定 Credential API 與 Game Service

複製 `.env.example` 作為設定參考；程式不會自動載入 .env 檔，請在啟動 Node.js 前設定 PowerShell 環境變數。

先查 Windows 主機的區域網路 IPv4：

```powershell
ipconfig
```

假設主機 IP 為 `192.168.1.100`，在新的 PowerShell 視窗執行：

```powershell
$env:BROKER_PROVIDER = "mosquitto-dynsec"
$env:MQTT_URL = "mqtt://127.0.0.1:1883"
$env:MQTT_USER = "ckb_service"
$env:MQTT_PASS = "你的服務端密碼"
$env:DYNSEC_URL = "mqtt://127.0.0.1:1883"
$env:DYNSEC_USER = "ckb_dynsec_admin"
$env:DYNSEC_PASS = "你的DynamicSecurity管理密碼"
$env:WEB_ORIGIN = "http://192.168.1.100:8080"
$env:MQTT_WS_HOST = "192.168.1.100"
$env:MQTT_WS_PORT = "8083"
$env:MQTT_WS_TLS = "false"
$env:API_HOST = "0.0.0.0"
$env:API_PORT = "3000"
$env:API_RATE_LIMIT = "30"
$env:CKB_STATE_FILE = ".\data\rooms.json"

cd server
npm install
npm test
npm start
```

Credential API 只有在 Game Service 與 Dynamic Security 控制連線都就緒後才會啟動。成功時應看到 Broker connected 與 Credential API listening 訊息。

## 5. 提供 LAN 前端

在另一個 PowerShell 視窗，從 Repository 根目錄執行：

```powershell
python -m http.server 8080 --bind 0.0.0.0 --directory web
```

手機及其他電腦使用 `http://192.168.1.100:8080` 開啟網站。請在 C Keyword Battle 任務 3 設定中填入：

- Credential API Base：`http://192.168.1.100:3000`
- Broker Host：`192.168.1.100`
- WebSocket Port：`8083`
- TLS：關閉（僅限可信任 LAN 測試）

請將範例 IP 換成實際 Windows 主機 IPv4，並確保手機與主機連接同一個 Wi-Fi／子網路。

## 6. Windows 防火牆（私人網路）

以系統管理員 PowerShell 建立僅限 Private profile 的規則：

```powershell
New-NetFirewallRule -DisplayName "CKB MQTT 1883 LAN" -Direction Inbound -Protocol TCP -LocalPort 1883 -Action Allow -Profile Private
New-NetFirewallRule -DisplayName "CKB MQTT WebSocket 8083 LAN" -Direction Inbound -Protocol TCP -LocalPort 8083 -Action Allow -Profile Private
New-NetFirewallRule -DisplayName "CKB Credential API 3000 LAN" -Direction Inbound -Protocol TCP -LocalPort 3000 -Action Allow -Profile Private
New-NetFirewallRule -DisplayName "CKB Web Preview 8080 LAN" -Direction Inbound -Protocol TCP -LocalPort 8080 -Action Allow -Profile Private
```

不要將上述連接埠設定為路由器的 WAN Port Forwarding。

## 7. Credential API

| Method | Endpoint | 功能 |
|---|---|---|
| POST | `/api/rooms` | 建立房間並簽發建立者玩家憑證 |
| POST | `/api/rooms/{roomId}/join` | 加入既有房間，role 為 player 或 spectator |

憑證由 `server/dynamic_security.js` 執行：
1. 建立隨機密碼及單場玩家 ID。
2. 建立該房間／玩家專屬 Dynamic Security role。
3. 建立臨時 MQTT client，套用角色 ACL。
4. 玩家只可發布自己的 presence 與 answer；觀戰者沒有 answer 發布權。
5. 僅能訂閱所屬房間的 state、question、scoreboard 與玩家 presence。
6. 憑證預設 4 小時到期自動撤銷；比賽結束時立即撤銷該房間所有憑證。

比賽結束時，服務端先送出最終排行榜並等待 Broker ACK，再清除 retained state／scoreboard、撤銷憑證及刪除房間（保留時間 0 分鐘）。服務重啟時透過 `CKB_STATE_FILE` 清除前次留下的 retained 房間資料。

## 8. 測試與驗收

自動化測試（Mock Broker）涵蓋：
- Dynamic Security 建立角色、建立臨時 client、失敗回滾、到期與撤銷。
- Credential API 建立房間、玩家／觀戰者加入、CORS、錯誤請求及大小限制。
- QR Code 遠端加入、MQTT 連線設定、憑證到期後停止重連。
- 玩家／觀戰者 ACL、最終排行榜交付順序、房間 0 分鐘清理、服務重啟 retained 清除。
- Windows LAN Mosquitto 設定檔基本檢查。

Mock 測試通過不等於已完成你這台 Windows 電腦的真實 Broker 驗收。真實驗收仍需在主機上確認：
1. Mosquitto Dynamic Security Plugin 成功載入。
2. 建立房間後，Broker 動態出現臨時玩家 client 與 role。
3. 玩家可作答，觀戰者不能發布 answer。
4. 不同房間的玩家無法跨房間讀寫。
5. 比賽結束後憑證被撤銷、retained 資料被清除。
6. 同一 Wi-Fi 的第二台裝置可透過 QR Code 加入。

## 9. 安全限制與公開部署

此 Windows LAN 設定使用未加密的 `mqtt://`、`ws://` 與 HTTP，只適用於可信任的私人網路。若日後要讓 GitHub Pages 或外部網路玩家加入，必須另行部署 HTTPS Credential API、MQTTS/WSS TLS 憑證、公開 DNS／可達主機與防火牆安全策略；不能直接沿用本 LAN 設定公開上網。


## 10. 一鍵啟動 Windows 區域網路伺服器（W2 LAN）

完成 Mosquitto 2.x（含 Dynamic Security DLL）與 Node.js 安裝後，從 Repository 根目錄雙擊：

```text
server\\start-lan.cmd
```

或在 PowerShell 執行：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\\server\\start-lan.ps1
```

啟動器會檢查 Node.js、Mosquitto 執行檔、Dynamic Security DLL 與連接埠；將 Windows Broker 設定與 ACL 複製到 `C:\\ProgramData\\mosquitto`；首次執行時互動初始化 Dynamic Security 管理帳號與 Game Service 帳號；自動偵測 LAN IPv4，啟動 Mosquitto、靜態 Web 服務及權威 Game Service。帳密由 PowerShell 安全提示讀取，不寫入 Repository。

啟動後，Windows 與同一 Wi-Fi 的 Android／iPhone 使用：

- 網站：`http://<Windows-LAN-IP>:8080`
- Credential API：`http://<Windows-LAN-IP>:3000`
- MQTT WebSocket：`ws://<Windows-LAN-IP>:8083`

在任務 3 設定 Credential API Base、Broker Host、WebSocket Port（8083）並關閉 TLS。建立房間後分享 QR Code，其他手機掃描加入。此版本的 Web、API 與 Broker 必須位於同一台 Windows 主機；主機休眠或關機時房間服務會中斷。

> **防火牆提醒：** 首次使用請將 Windows 網路設定為「私人網路」，並僅允許私人網路中的 TCP 8080、3000、8083（若使用本機 Game Service，1883 僅需本機連線）。不要設定路由器 WAN Port Forwarding。LAN 版使用未加密 HTTP／WebSocket，只適合可信任的私人網路。

> **停止服務：** 在啟動器所在 PowerShell 視窗按 Ctrl+C。若 Broker 子程序仍在執行，請於工作管理員確認並停止 Mosquitto 程序。
