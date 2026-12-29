[CmdletBinding()]
param(
 [string]$MosquittoDir="$env:ProgramFiles\mosquitto",
 [string]$DataDir="$env:ProgramData\mosquitto",
 [string]$LanInterfaceAlias="",
 [string]$LanIPAddress="",
 [int]$WebPort=8080,[int]$ApiPort=3000,[int]$MqttPort=1883,[int]$WsPort=8083
)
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
function Test-Administrator {
  $identity=[Security.Principal.WindowsIdentity]::GetCurrent()
  $principal=[Security.Principal.WindowsPrincipal]::new($identity)
  return $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
}
function Get-LanIPv4 {
  if($LanIPAddress){
    $parsed=$null
    if(-not [System.Net.IPAddress]::TryParse($LanIPAddress,[ref]$parsed)-or $parsed.AddressFamily -ne [System.Net.Sockets.AddressFamily]::InterNetwork){throw "LanIPAddress 必須是有效 IPv4。"}
    if(-not(Get-NetIPAddress -AddressFamily IPv4 -IPAddress $LanIPAddress -ErrorAction SilentlyContinue)){throw "指定 IP 不屬於本機介面。"}
    return $LanIPAddress
  }
  $physical=@(Get-NetAdapter -Physical -ErrorAction SilentlyContinue|Where-Object{$_.Status -eq "Up"})
  $indexes=@($physical|ForEach-Object{$_.ifIndex})
  $configs=@(Get-NetIPConfiguration -ErrorAction SilentlyContinue|Where-Object{$indexes -contains $_.InterfaceIndex -and $_.IPv4Address})
  $items=@()
  foreach($c in $configs){
    if($LanInterfaceAlias -and $c.InterfaceAlias -ne $LanInterfaceAlias){continue}
    foreach($ip in $c.IPv4Address){if($ip.IPAddress -notmatch '^(127\.|169\.254\.|0\.)'){$items += [pscustomobject]@{Alias=$c.InterfaceAlias;IP=$ip.IPAddress;Gateway=[bool]$c.IPv4DefaultGateway}}}
  }
  if(-not $items){throw "找不到啟用中的實體 Wi-Fi／乙太網路 IPv4。"}
  if(-not $LanInterfaceAlias){$g=@($items|Where-Object{$_.Gateway});if($g.Count -gt 0){$items=$g}}
  if($items.Count -gt 1){$items|ForEach-Object{Write-Host ("{0}  {1}" -f $_.Alias,$_.IP)};throw "偵測到多張網卡，請以 -LanInterfaceAlias 指定。"}
  return $items[0].IP
}
function Wait-TcpPort([string]$Address,[int]$Port,[int]$TimeoutSeconds=30){
  $deadline=(Get-Date).AddSeconds($TimeoutSeconds)
  while((Get-Date)-lt $deadline){
    $client=[System.Net.Sockets.TcpClient]::new()
    try{$task=$client.ConnectAsync($Address,$Port);if($task.Wait(500)){$task.GetAwaiter().GetResult();return}}catch{}finally{$client.Close()}
    Start-Sleep -Milliseconds 250
  }
  throw "等待 $($Address):$($Port) 啟動逾時。"
}
function Add-PrivateFirewallRules {
  foreach($item in @(@{Name="CKB Web LAN";Port=$WebPort},@{Name="CKB API LAN";Port=$ApiPort},@{Name="CKB MQTT LAN";Port=$MqttPort},@{Name="CKB MQTT WS LAN";Port=$WsPort})){
    if(-not(Get-NetFirewallRule -DisplayName $item.Name -ErrorAction SilentlyContinue)){New-NetFirewallRule -DisplayName $item.Name -Direction Inbound -Action Allow -Protocol TCP -LocalPort $item.Port -Profile Private|Out-Null}
  }
}
function Test-TcpPort([int]$Port) {
  $listener=[System.Net.Sockets.TcpListener]::new([System.Net.IPAddress]::Loopback,$Port)
  try{$listener.Start();return $true}catch{return $false}finally{$listener.Stop()}
}
try {
  Write-Host "C Keyword Battle - Windows LAN Server" -ForegroundColor Cyan
  if(-not(Test-Administrator)){throw "請以系統管理員身分執行，需寫入 ProgramData 並建立 Private 防火牆規則。"}
  if(-not(Get-Command node -ErrorAction SilentlyContinue)){throw "找不到 Node.js。請先安裝 Node.js 20 LTS 或更新版本。"}
  if(-not(Test-Path $Mosquitto)){throw "找不到 $Mosquitto。請安裝 Mosquitto 2.x，或使用 -MosquittoDir 指定安裝目錄。"}
  if(-not(Test-Path $MosquittoPasswd)-or-not(Test-Path $MosquittoCtrl)){throw "Mosquitto 工具不完整：需要 mosquitto_passwd.exe 與 mosquitto_ctrl.exe。"}
  if(-not(Test-Path $DynsecDll)){throw "找不到 Dynamic Security Plugin：$DynsecDll。"}
  $ports=@($WebPort,$ApiPort,$MqttPort,$WsPort)
  if(($ports|Select-Object -Unique).Count -ne 4){throw "連接埠不可重複。"}
  foreach($port in $ports){if($port -lt 1 -or $port -gt 65535){throw "連接埠超出有效範圍。"};if(-not(Test-TcpPort $port)){throw "連接埠 $port 已被占用。"}}
  $LanIp=Get-LanIPv4
  New-Item -ItemType Directory -Force -Path $DataDir|Out-Null
  Copy-Item (Join-Path $PSScriptRoot "acl.conf") $AclFile -Force
  $mosquittoPath=$MosquittoDir.Replace("\","/").TrimEnd("/")
  $dataPath=$DataDir.Replace("\","/").TrimEnd("/")
  $config=Get-Content (Join-Path $PSScriptRoot "mosquitto.windows.conf") -Raw
  $config=$config.Replace("@MOSQUITTO_DIR@",$mosquittoPath).Replace("@DATA_DIR@",$dataPath).Replace("@MQTT_PORT@",[string]$MqttPort).Replace("@WS_PORT@",[string]$WsPort)
  [System.IO.File]::WriteAllText($BrokerConfig,$config,[System.Text.UTF8Encoding]::new($false))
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
  Add-PrivateFirewallRules
  $profiles=@(Get-NetConnectionProfile -ErrorAction SilentlyContinue|Where-Object{$_.IPv4Connectivity -ne "Disconnected"})
  if($profiles|Where-Object{$_.NetworkCategory -ne "Private"}){Write-Host "警告：防火牆規則僅允許 Private profile，請將可信任 LAN 設為私人網路。" -ForegroundColor Yellow}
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
  $PtrService=[Runtime.InteropServices.Marshal]::SecureStringToBSTR($secureService)
  $PtrAdmin=[Runtime.InteropServices.Marshal]::SecureStringToBSTR($secureAdmin)
  $env:MQTT_PASS=[Runtime.InteropServices.Marshal]::PtrToStringBSTR($PtrService)
  $env:DYNSEC_PASS=[Runtime.InteropServices.Marshal]::PtrToStringBSTR($PtrAdmin)
  if(-not $env:MQTT_PASS -or -not $env:DYNSEC_PASS){throw "帳號密碼不可為空。"}
  Push-Location $PSScriptRoot
  try {
    if(-not(Test-Path (Join-Path $PSScriptRoot "node_modules\mqtt"))){Write-Host "正在安裝 Node.js 相依套件…";npm install;if($LASTEXITCODE-ne 0){throw "npm install 失敗。"}}
    Write-Host "正在啟動 Mosquitto Broker…"
    $BrokerProcess=Start-Process -FilePath $Mosquitto -ArgumentList @("-c",$BrokerConfig,"-v") -PassThru -WindowStyle Minimized
    Wait-TcpPort -Address "127.0.0.1" -Port $MqttPort -TimeoutSeconds 30
    Wait-TcpPort -Address "127.0.0.1" -Port $WsPort -TimeoutSeconds 30
    $WebProcess=Start-Process -FilePath (Get-Command node).Source -ArgumentList @((Join-Path $PSScriptRoot "lan_web_server.js")) -PassThru -WindowStyle Minimized
    Wait-TcpPort -Address "127.0.0.1" -Port $WebPort -TimeoutSeconds 20
    Write-Host ""
    Write-Host "網站：       http://${LanIp}:$WebPort" -ForegroundColor Green
    Write-Host "Credential： http://${LanIp}:$ApiPort"
    Write-Host "MQTT WS：    ws://${LanIp}:$WsPort"
    Write-Host "任務 3 設定：Credential API Base=http://${LanIp}:$ApiPort；Broker Host=$LanIp；WebSocket Port=$WsPort；TLS 關閉。"
    Write-Host "手機與 Windows 電腦請連接同一 Wi-Fi。按 Ctrl+C 停止服務。"
    Start-Process "http://${LanIp}:$WebPort"
    $GameLog=Join-Path $DataDir "game-service.log"
    $GameErrorLog=Join-Path $DataDir "game-service-error.log"
    $GameProcess=Start-Process -FilePath (Get-Command node).Source -ArgumentList @((Join-Path $PSScriptRoot "game_service.js")) -PassThru -WindowStyle Minimized -RedirectStandardOutput $GameLog -RedirectStandardError $GameErrorLog
    Wait-TcpPort -Address "127.0.0.1" -Port $ApiPort -TimeoutSeconds 40
    Write-Host "Game Service 日誌：$GameLog"
    while(-not $GameProcess.HasExited){Start-Sleep -Seconds 1}
    throw "Game Service 已停止，結束代碼：$($GameProcess.ExitCode)。請檢查 $GameErrorLog。"
  } finally {Pop-Location}
} catch {Write-Host "啟動失敗：$($_.Exception.Message)" -ForegroundColor Red;exit 1}
finally {
  foreach($process in @($GameProcess,$WebProcess,$BrokerProcess)){if($null -ne $process -and -not $process.HasExited){Stop-Process -Id $process.Id -Force -ErrorAction SilentlyContinue}}
  if($PtrService -ne [IntPtr]::Zero){[Runtime.InteropServices.Marshal]::ZeroFreeBSTR($PtrService)}
  if($PtrAdmin -ne [IntPtr]::Zero){[Runtime.InteropServices.Marshal]::ZeroFreeBSTR($PtrAdmin)}
  Remove-Item Env:MQTT_PASS -ErrorAction SilentlyContinue
  Remove-Item Env:DYNSEC_PASS -ErrorAction SilentlyContinue
}
