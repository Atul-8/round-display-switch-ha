# ws_cfg_test.ps1 — 用 WebSocket 测试 C5 配置通道，并验证与串口的同步
param([string]$Ip = '', [string]$SerialPort = '')  # 传设备 IP 与串口

$ws = New-Object System.Net.WebSockets.ClientWebSocket
$ws.Options.Proxy = $null   # 关键：绕过系统代理
$cts = New-Object System.Threading.CancellationTokenSource
$tok = $cts.Token

function Recv([int]$ms) {
    $buf = New-Object byte[] 1024
    $seg = [System.ArraySegment[byte]]::new($buf)
    $t = $ws.ReceiveAsync($seg, $tok)
    if (-not $t.Wait($ms)) { return '(timeout)' }
    return [Text.Encoding]::UTF8.GetString($buf, 0, $t.Result.Count)
}
function Send([string]$s) {
    $b = [Text.Encoding]::UTF8.GetBytes($s)
    $seg = [System.ArraySegment[byte]]::new($b)
    $ws.SendAsync($seg, [System.Net.WebSockets.WebSocketMessageType]::Text, $true, $tok).Wait(2000) | Out-Null
}

$ws.ConnectAsync([Uri]"ws://$Ip/ws", $tok).Wait(5000) | Out-Null
"state=$($ws.State)"
"snapshot : " + (Recv 3000)

Send 'set hold 9'
"ack      : " + (Recv 2000)
"push     : " + (Recv 2000)

Send 'get hold'
"get      : " + (Recv 2000)

Send 'set ring_r 110'
"ack2     : " + (Recv 2000)

# 串口侧读同一个键，验证"一处修改、处处生效"
$sp = New-Object System.IO.Ports.SerialPort $SerialPort,115200,'None',8,'One'
$sp.ReadTimeout = 500
$sp.DtrEnable = $false; $sp.RtsEnable = $false
$sp.Open()
$sp.DiscardInBuffer(); $sp.Write("cfg get hold`r`n"); Start-Sleep -Milliseconds 800
$r1 = $sp.ReadExisting()
$sp.DiscardInBuffer(); $sp.Write("cfg get ring_r`r`n"); Start-Sleep -Milliseconds 800
$r2 = $sp.ReadExisting()
$sp.Close()
"serial hold   : " + (($r1 -split "`n" | Where-Object { $_ -match 'hold=' }) -join '')
"serial ring_r : " + (($r2 -split "`n" | Where-Object { $_ -match 'ring_r=' }) -join '')

$ws.CloseAsync([System.Net.WebSockets.WebSocketCloseStatus]::NormalClosure, 'bye', $tok).Wait(2000) | Out-Null