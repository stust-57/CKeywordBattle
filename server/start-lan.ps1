[CmdletBinding()]
param([string]$MosquittoDir="$env:ProgramFiles\mosquitto",[string]$DataDir="$env:ProgramData\mosquitto",[int]$WebPort=8080,[int]$ApiPort=3000,[int]$MqttPort=1883,[int]$WsPort=8083)
$ErrorActionPreference="Stop"
$RepoRoot=Split-Path -Parent $PSScriptRoot
$Mosquitto=Join-Path $MosquittoDir "mosquitto.exe"
$MosquittoPasswd=Join-Path $MosquittoDir "mosquitto_passwd.exe"
$MosquittoCtrl=Join-Path $MosquittoDir "mosquitto_ctrl.exe"
$DynsecDll=Join-Path $MosquittoDir "mosquitto_dynamic_security.dll"
$BrokerConfig=Join-Path $DataDir "mosquitto.windows.conf"
$AclFile=Join-Path $DataDir "acl.conf"
$DynsecFile=Join-Path $DataDir "dynamic-security.json"
$PasswdFile=Join-Path $DataDir "passwd"
$BrokerProcess=$null
$WebProcess=$null
function Get-LanIPv4 {
  $items=Get-NetIPAddress -AddressFamily IPv4 -ErrorAction SilentlyContinue|Where-Object{$_.IPAddress -notlike "127.*" -and $_.IPAddress -notlike "169.254.*" -and $_.AddressState -eq "Preferred"}
  $candidate=$items|Where-Object{$_.PrefixOrigin -ne "WellKnown"}|Select-Object -First 1
  if(-not $candidate){$candidate=$items|Select-Object -First 1}
  if(-not $candidate){throw "找不到區域網路 IPv4，請先連接 Wi-Fi 或乙太網路。"}
  return $candidate.IPAddress
}
function Test-TcpPort([int]$Port) {
  $listener=[System.Net.Sockets.TcpListener]::new([System.Net.IPAddress]::Loopback,$Port)
  try{$listener.Start();return $true}catch{return $false}finally{$listener.Stop()}
}
try {
  Write-Host "C Keyword Battle - LAN Server" -ForegroundColor Cyan
  if(-not(Get-Command node -ErrorAction SilentlyContinue)){throw "找不到 Node.js。請先安裝 Node.js 20 LTS 或更新版本。"}
  if(-not(Test-Path $Mosquitto)){throw "找不到 $Mosquitto。請安裝 Mosquitto 2.x，或使用 -MosquittoDir 指定安裝目錄。"}
  if(-not(Test-Path $MosquittoPasswd)-or-not(Test-Path $MosquittoCtrl)){throw "Mosquitto 工具不完整：需要 mosquitto_passwd.exe 與 mosquitto_ctrl.exe。"}
  if(-not(Test-Path $DynsecDll)){throw "找不到 Dynamic Security Plugin：$DynsecDll。"}
  foreach($port in @($WebPort,$ApiPort,$MqttPort,$WsPort)){if(-not(Test-TcpPort $port)){throw "連接埠 $port 已被占用，請先釋放或更換連接埠。"}}
  New-Item -ItemType Directory -Force -Path $DataDir|Out-Null
  Copy-Item (Join-Path $PSScriptRoot "mosquitto.windows.conf") $BrokerConfig -Force
  Copy-Item (Join-Path $PSScriptRoot "acl.conf") $AclFile -Force
  if(-not(Test-Path $DynsecFile)){
    Write-Host "首次設定：初始化 Dynamic Security 管理帳號 ckb_dynsec_admin。" -ForegroundColor Yellow
    & $MosquittoCtrl dynsec init $DynsecFile ckb_dynsec_admin
    if($LASTEXITCODE-ne 0-or-not(Test-Path $DynsecFile)){throw "Dynamic Security 初始化失敗。"}
  }
  if(-not(Test-Path $PasswdFile)){
    Write-Host "首次設定：建立 Game Service 帳號 ckb_service。" -ForegroundColor Yellow
    & $MosquittoPasswd -c $PasswdFile ckb_service
    if($LASTEXITCODE-ne 0-or-not(Test-Path $PasswdFile)){throw "Mosquitto 服務帳號建立失敗。"}
  }
  $LanIp=Get-LanIPv4
  $env:BROKER_PROVIDER="mosquitto-dynsec"
  $env:MQTT_URL="mqtt://127.0.0.1:$MqttPort"
  $env:MQTT_USER="ckb_service"
  $env:DYNSEC_URL="mqtt://127.0.0.1:$MqttPort"
  $env:DYNSEC_USER="ckb_dynsec_admin"
  $env:WEB_ORIGIN="http://${LanIp}:$WebPort"
  $env:MQTT_WS_HOST=$LanIp
  $env:MQTT_WS_PORT="$WsPort"
  $env:MQTT_WS_TLS="false"
  $env:API_HOST="0.0.0.0"
  $env:API_PORT="$ApiPort"
  $env:API_RATE_LIMIT="30"
  $env:CKB_STATE_FILE=Join-Path $DataDir "rooms.json"
  $env:CKB_WEB_ROOT=Join-Path $RepoRoot "web"
  $env:CKB_WEB_HOST="0.0.0.0"
  $env:CKB_WEB_PORT="$WebPort"
  $secureService=Read-Host "輸入 ckb_service 密碼" -AsSecureString
  $secureAdmin=Read-Host "輸入 ckb_dynsec_admin 密碼" -AsSecureString
  $ptr1=[Runtime.InteropServices.Marshal]::SecureStringToBSTR($secureService)
  $ptr2=[Runtime.InteropServices.Marshal]::SecureStringToBSTR($secureAdmin)
  try{$env:MQTT_PASS=[Runtime.InteropServices.Marshal]::PtrToStringBSTR($ptr1);$env:DYNSEC_PASS=[Runtime.InteropServices.Marshal]::PtrToStringBSTR($ptr2)}finally{[Runtime.InteropServices.Marshal]::ZeroFreeBSTR($ptr1);[Runtime.InteropServices.Marshal]::ZeroFreeBSTR($ptr2)}
  Push-Location $PSScriptRoot
  try {
    if(-not(Test-Path (Join-Path $PSScriptRoot "node_modules\mqtt"))){Write-Host "正在安裝 Node.js 相依套件…";npm install;if($LASTEXITCODE-ne 0){throw "npm install 失敗。"}}
    Write-Host "正在啟動 Mosquitto Broker…"
    $BrokerProcess=Start-Process -FilePath $Mosquitto -ArgumentList @("-c",$BrokerConfig,"-v") -PassThru -WindowStyle Minimized
    Start-Sleep -Seconds 2
    if($BrokerProcess.HasExited){throw "Mosquitto 啟動失敗，請檢查 $DataDir\mosquitto.log。"}
    $WebProcess=Start-Process -FilePath (Get-Command node).Source -ArgumentList @((Join-Path $PSScriptRoot "lan_web_server.js")) -PassThru -WindowStyle Minimized
    Start-Sleep -Seconds 1
    if($WebProcess.HasExited){throw "Web 服務啟動失敗。"}
    Write-Host ""
    Write-Host "網站：       http://${LanIp}:$WebPort" -ForegroundColor Green
    Write-Host "Credential： http://${LanIp}:$ApiPort"
    Write-Host "MQTT WS：    ws://${LanIp}:$WsPort"
    Write-Host "任務 3 設定：Credential API Base=http://${LanIp}:$ApiPort；Broker Host=$LanIp；WebSocket Port=$WsPort；TLS 關閉。"
    Write-Host "手機與 Windows 電腦請連接同一 Wi-Fi。按 Ctrl+C 停止服務。"
    Start-Process "http://${LanIp}:$WebPort"
    node (Join-Path $PSScriptRoot "game_service.js")
    if($LASTEXITCODE-ne 0){throw "Game Service 已停止，結束代碼：$LASTEXITCODE"}
  } finally {Pop-Location}
} catch {Write-Host "啟動失敗：$($_.Exception.Message)" -ForegroundColor Red;exit 1}
finally {
  if($WebProcess-and-not $WebProcess.HasExited){Stop-Process -Id $WebProcess.Id -Force -ErrorAction SilentlyContinue}
  if($BrokerProcess-and-not $BrokerProcess.HasExited){Stop-Process -Id $BrokerProcess.Id -Force -ErrorAction SilentlyContinue}
  Remove-Item Env:MQTT_PASS -ErrorAction SilentlyContinue
  Remove-Item Env:DYNSEC_PASS -ErrorAction SilentlyContinue
}
