$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot
& .\build.ps1
$qemu = "C:\Program Files\qemu\qemu-system-x86_64.exe"
if (-not (Test-Path $qemu)) { throw "qemu-system-x86_64 not found" }
Get-Process qemu-system-x86_64 -ErrorAction SilentlyContinue | Stop-Process -Force
Copy-Item out/valos.img out/valos2.img -Force
$p = Start-Process -FilePath $qemu -ArgumentList @(
    "-drive", "file=out/valos.img,format=raw,if=ide,index=0",
    "-drive", "file=out/valos2.img,format=raw,if=ide,index=1",
    "-boot", "c", "-m", "128", "-vga", "std",
    "-chardev", "socket,id=serial0,host=127.0.0.1,port=4456,server=on,wait=on",
    "-serial", "chardev:serial0",
    "-display", "none",
    "-netdev", "user,id=n0,hostfwd=tcp:127.0.0.1:18081-:80",
    "-device", "e1000,netdev=n0",
    "-device", "qemu-xhci",
    "-device", "usb-kbd",
    "-device", "usb-mouse",
    "-device", "edu",
    "-no-reboot"
) -PassThru -WindowStyle Hidden
Start-Sleep -Milliseconds 400
$c = New-Object System.Net.Sockets.TcpClient
for ($i = 0; $i -lt 40; $i++) {
    try { $c.Connect("127.0.0.1", 4456); break } catch { Start-Sleep -Milliseconds 150 }
}
$s = $c.GetStream()
$s.ReadTimeout = 250
$buf = New-Object byte[] 8192
$script:acc = ""
function Drain([int]$ms) {
    $end = (Get-Date).AddMilliseconds($ms)
    while ((Get-Date) -lt $end) {
        try {
            $n = $s.Read($buf, 0, $buf.Length)
            if ($n -gt 0) { $script:acc += [Text.Encoding]::ASCII.GetString($buf, 0, $n) }
        } catch { Start-Sleep -Milliseconds 20 }
    }
}
function Wait-Serial([string]$pat, [int]$ms, [int]$from = 0) {
    $end = (Get-Date).AddMilliseconds($ms)
    while ((Get-Date) -lt $end) {
        Drain 120
        $tail = $script:acc.Substring([Math]::Min($from, $script:acc.Length))
        if ($tail -match $pat) { return $true }
    }
    return $false
}
function Send-Serial([string]$line) {
    $b = [Text.Encoding]::ASCII.GetBytes($line + "`n")
    $s.Write($b, 0, $b.Length)
}
function Send-Raw([string]$text) {
    $b = [Text.Encoding]::ASCII.GetBytes($text)
    $s.Write($b, 0, $b.Length)
}
function Mark() { return $script:acc.Length }
try {
    if (-not (Wait-Serial "Username:" 45000)) { throw "login prompt missing" }
    if ($script:acc -match "EXC ") { throw "kernel exception during boot" }
    if ($script:acc -notmatch "1234:11e8") { throw "unknown edu device missing from boot scan" }
    if ($script:acc -notmatch "UNK ") { throw "unknown device self-detect missing" }
    if ($script:acc -notmatch "PORT ") { throw "port scan missing" }
    if ($script:acc -notmatch "ID known ") { throw "device identify missing" }
    if ($script:acc -notmatch "OPT [1-9]") { throw "official driver optimize missing" }
    if ($script:acc -notmatch "LOC [1-9]") { throw "local driver missing" }
    if ($script:acc -notmatch "adapt bound [1-9]") { throw "boot did not bind a generated driver" }
    if ($script:acc -notmatch "drv 15 bind 3 loc") { throw "boot inventory missing generated driver bind" }
    if ($script:acc -notmatch "drv 5 bind 3 opt") { throw "official network driver was not optimized" }
    if ($script:acc -notmatch "\[Fate\] disk ") { throw "fate boot medium missing" }
    if ($script:acc -notmatch "\[Fate\] (first boot|memory restore|hardware changed)") { throw "fate boot decision missing" }
    if ($script:acc -notmatch "\[Fate\] gate pass") { throw "boot optimization gate did not pass" }
    if ($script:acc -notmatch "\[Fate\] tile pools 4") { throw "tile pool count was overwritten" }
    if ($script:acc -notmatch "IDT ready") { throw "IDT not ready" }
    if ($script:acc -notmatch "Val jump Wave") { throw "Wave payload did not start" }
    Send-Serial "val"
    if (-not (Wait-Serial "Password:" 4000 (Mark))) { throw "password prompt missing" }
    $m = Mark
    Send-Serial "val"
    if (-not (Wait-Serial "val-os#" 5000 $m)) { throw "shell prompt missing" }
    $loginTail = $script:acc.Substring($m)
    if ($loginTail -match "Password: val") { throw "password echoed on serial" }
    $m = Mark
    Send-Serial "gpu"
    if (-not (Wait-Serial "layer ok" 20000 $m)) { throw "fate display layer self-test failed" }
    if (-not (Wait-Serial "rend ok" 8000 $m)) { throw "renderer self-test failed" }
    if (-not (Wait-Serial "val-os#" 8000 $m)) { throw "shell prompt missing after gpu" }
    $m = Mark
    Send-Serial "pwd"
    if (-not (Wait-Serial "/home/val" 4000 $m)) { throw "home directory missing" }
    $m = Mark
    Send-Serial "uname"
    if (-not (Wait-Serial "Val-OS Wave" 4000 $m)) { throw "uname failed" }
    $m = Mark
    Send-Serial "search hello.wave"
    if (-not (Wait-Serial "/hello.wave" 4000 $m)) { throw "search failed" }
    $m = Mark
    Send-Serial "search /www.txt"
    if (-not (Wait-Serial "/www.txt" 4000 $m)) { throw "document search failed" }
    $m = Mark
    Send-Serial "cat /www.txt"
    if (-not (Wait-Serial "Val-OS HTTP" 4000 $m)) { throw "document cat failed" }
    $m = Mark
    Send-Serial "search gates"
    if (-not (Wait-Serial "/gates" 4000 $m)) { throw "search missing gates" }
    $m = Mark
    Send-Serial "cd /gates"
    if (-not (Wait-Serial "val-os#" 4000 $m)) { throw "cd gates failed" }
    $m = Mark
    Send-Serial "cd .."
    if (-not (Wait-Serial "val-os#" 4000 $m)) { throw "cd parent failed" }
    $m = Mark
    Send-Serial "pwd"
    if (-not (Wait-Serial "(?m)^/\r?$" 4000 $m)) { throw "cd .. did not return to root" }
    $m = Mark
    Send-Serial "rm /gates"
    if (-not (Wait-Serial "rm failed" 4000 $m)) { throw "non-empty directory was removed" }
    $m = Mark
    Send-Serial "search /gates/hello.wave"
    if (-not (Wait-Serial "/gates/hello.wave" 4000 $m)) { throw "gates search missing after refused rm" }
    $m = Mark
    Send-Serial "cat /var/auth"
    if (-not (Wait-Serial "login ok" 4000 $m)) { throw "auth log missing" }
    $m = Mark
    Send-Serial "cat /var/crash"
    if (-not (Wait-Serial "no crash" 4000 $m)) { throw "crash log missing" }
    $m = Mark
    Send-Serial "organize"
    if (-not (Wait-Serial "val-os#" 8000 $m)) { throw "organize prompt missing" }
    $m = Mark
    Send-Serial "head /www.txt"
    if (-not (Wait-Serial "Val-OS HTTP" 4000 $m)) { throw "head failed" }
    $m = Mark
    Send-Serial "grep HTTP /www.txt"
    if (-not (Wait-Serial "Val-OS HTTP" 4000 $m)) { throw "grep failed" }
    $m = Mark
    Send-Serial "find hello.wave"
    if (-not (Wait-Serial "/hello.wave" 4000 $m)) { throw "find failed" }
    $m = Mark
    Send-Serial "wc /www.txt"
    if (-not (Wait-Serial "val-os#" 4000 $m)) { throw "wc failed" }
    $m = Mark
    Send-Serial "du /www.txt"
    if (-not (Wait-Serial "val-os#" 4000 $m)) { throw "du failed" }
    $m = Mark
    Send-Serial "basename /gates/hello.wave"
    if (-not (Wait-Serial "hello.wave" 4000 $m)) { throw "basename failed" }
    $m = Mark
    Send-Serial "dirname /gates/hello.wave"
    if (-not (Wait-Serial "/gates" 4000 $m)) { throw "dirname failed" }
    $m = Mark
    Send-Serial "cut 1 6 /www.txt"
    if (-not (Wait-Serial "Val-OS" 4000 $m)) { throw "cut failed" }
    $m = Mark
    Send-Serial "tr V X /www.txt"
    if (-not (Wait-Serial "Xal-OS HTTP" 4000 $m)) { throw "tr failed" }
    $m = Mark
    Send-Serial "sort /www.txt"
    if (-not (Wait-Serial "Val-OS HTTP" 4000 $m)) { throw "sort failed" }
    $m = Mark
    Send-Serial "uniq /www.txt"
    if (-not (Wait-Serial "Val-OS HTTP" 4000 $m)) { throw "uniq failed" }
    $m = Mark
    Send-Serial "more /www.txt"
    if (-not (Wait-Serial "Val-OS HTTP" 4000 $m)) { throw "more failed" }
    $m = Mark
    Send-Serial "hexdump /www.txt"
    if (-not (Wait-Serial "56 61 6c" 4000 $m)) { throw "hexdump failed" }
    $m = Mark
    Send-Serial "diff /www.txt /www.txt"
    if (-not (Wait-Serial "same" 4000 $m)) { throw "diff failed" }
    $m = Mark
    Send-Serial "echo tee-ok | tee /tee.txt"
    if (-not (Wait-Serial "tee-ok" 4000 $m)) { throw "tee failed" }
    $m = Mark
    Send-Serial "cat /tee.txt"
    if (-not (Wait-Serial "tee-ok" 4000 $m)) { throw "tee file missing" }
    $m = Mark
    Send-Serial "mkdir /emptyd"
    if (-not (Wait-Serial "val-os#" 4000 $m)) { throw "mkdir empty dir failed" }
    $m = Mark
    Send-Serial "rm /emptyd"
    if (-not (Wait-Serial "val-os#" 4000 $m)) { throw "empty dir rm failed" }
    $rmTail = $script:acc.Substring($m)
    if ($rmTail -match "rm failed") { throw "empty directory was not removed" }
    $m = Mark
    Send-Serial "echo reclaim > /reclaim.txt"
    if (-not (Wait-Serial "val-os#" 4000 $m)) { throw "reclaim write failed" }
    $m = Mark
    Send-Serial "rm /reclaim.txt"
    if (-not (Wait-Serial "val-os#" 4000 $m)) { throw "reclaim rm failed" }
    $m = Mark
    Send-Serial "gc"
    if (-not (Wait-Serial "(?m)^[1-9]\d*\r?$" 6000 $m)) { throw "gc did not reclaim tombstones" }
    $m = Mark
    Send-Serial "jobs"
    if (-not (Wait-Serial "no jobs" 4000 $m)) { throw "jobs listing missing" }
    $m = Mark
    Send-Serial "dns example.com"
    if (-not (Wait-Serial "val-os#" 5000 $m)) { throw "dns failed" }
    $m = Mark
    Send-Serial "net"
    if (-not (Wait-Serial "167772687" 5000 $m)) { throw "net failed" }
    if (-not (Wait-Serial "(?m)^1\r?$" 4000 $m)) { throw "net link flag missing" }
    $m = Mark
    Send-Serial "vol"
    if (-not (Wait-Serial "(?m)^aux\r?$" 4000 $m)) { throw "second volume missing" }
    $m = Mark
    Send-Serial "cat /aux/www.txt"
    if (-not (Wait-Serial "Val-OS HTTP" 4000 $m)) { throw "second volume cat failed" }
    $m = Mark
    Send-Serial "echo aux-ok > /aux/w.txt"
    if (-not (Wait-Serial "val-os#" 4000 $m)) { throw "second volume write failed" }
    $m = Mark
    Send-Serial "cat /aux/w.txt"
    if (-not (Wait-Serial "aux-ok" 4000 $m)) { throw "second volume write did not stick" }
    $m = Mark
    Send-Serial "cat /www.txt"
    if (-not (Wait-Serial "Val-OS HTTP" 4000 $m)) { throw "boot volume cat failed after volume read" }
    $m = Mark
    Send-Serial "ping 167772674"
    if (-not (Wait-Serial "(?m)^0\r?$" 4000 $m)) { throw "ping failed" }
    if (-not (Wait-Serial "val-os#" 4000 $m)) { throw "ping prompt missing" }
    $m = Mark
    Send-Serial "usb"
    if (-not (Wait-Serial "val-os#" 4000 $m)) { throw "usb failed" }
    $m = Mark
    Send-Serial "hw"
    if (-not (Wait-Serial "00:03.00" 4000 $m)) { throw "hw inventory missing e1000" }
    if (-not (Wait-Serial "drv " 4000 $m)) { throw "hw inventory missing driver bind" }
    $m = Mark
    Send-Serial "drivers"
    if (-not (Wait-Serial "adapt bound" 25000 $m)) { throw "unknown device driver compile missing" }
    if (-not (Wait-Serial "val-os#" 8000 $m)) { throw "drivers adapt failed" }
    $drvTail = $script:acc.Substring($m)
    if ($drvTail -notmatch "adapt compiled [1-9]") { throw "adapted driver was not compiled" }
    if ($drvTail -notmatch "adapt bound [1-9]") { throw "adapted driver did not bind" }
    if ($drvTail -notmatch "gate pass") { throw "driver rematch gate did not pass" }
    if ($drvTail -notmatch "(?m)^0\r?$") { throw "drivers still reported an unbound unknown device" }
    if ($drvTail -notmatch "(?m)^[1-9]\d*\r?$") { throw "drivers reported no devices" }
    $m = Mark
    Send-Serial "hw"
    if (-not (Wait-Serial "0200 drv 5 bind 3 opt" 4000 $m)) { throw "drivers dropped the live network bind" }
    if (-not (Wait-Serial "0c03 drv 4 bind 3 opt" 4000 $m)) { throw "drivers dropped the live usb bind" }
    if (-not (Wait-Serial "1234:11e8" 4000 $m)) { throw "adapted edu device missing" }
    if (-not (Wait-Serial "drv 15 bind 3 loc" 4000 $m)) { throw "compiled driver did not stay live" }
    $m = Mark
    Send-Serial "gate"
    if (-not (Wait-Serial "small pass" 4000 $m)) { throw "small loop gate did not pass" }
    if (-not (Wait-Serial "large pass" 4000 $m)) { throw "large loop gate did not pass" }
    $m = Mark
    Send-Serial "settings"
    if (-not (Wait-Serial "mode " 4000 $m)) { throw "settings missing mode" }
    if (-not (Wait-Serial "limit " 4000 $m)) { throw "settings missing limit" }
    if (-not (Wait-Serial "wifi " 4000 $m)) { throw "settings missing wifi" }
    $m = Mark
    Send-Serial "settings min"
    if (-not (Wait-Serial "mode 1" 6000 $m)) { throw "settings min mode failed" }
    if (-not (Wait-Serial "limit 55" 4000 $m)) { throw "settings min limit failed" }
    $m = Mark
    Send-Serial "settings full"
    if (-not (Wait-Serial "mode 3" 6000 $m)) { throw "settings full mode failed" }
    if (-not (Wait-Serial "limit 90" 4000 $m)) { throw "settings full limit failed" }
    $m = Mark
    Send-Serial "settings limit 72"
    if (-not (Wait-Serial "limit 72" 6000 $m)) { throw "settings limit failed" }
    $m = Mark
    Send-Serial "settings bal"
    if (-not (Wait-Serial "mode 2" 6000 $m)) { throw "settings balance mode failed" }
    if (-not (Wait-Serial "limit 70" 4000 $m)) { throw "settings balance limit failed" }
    $m = Mark
    Send-Serial "wifi"
    if (-not (Wait-Serial "wifi no radio" 4000 $m)) { throw "wifi scan missing" }
    if (-not (Wait-Serial "(?m)^0\r?$" 4000 $m)) { throw "wifi radio count missing" }
    $m = Mark
    Send-Serial "wifi connect"
    if (-not (Wait-Serial "wifi no radio" 4000 $m)) { throw "wifi connect did not report the missing radio" }
    $m = Mark
    Send-Serial "bt"
    if (-not (Wait-Serial "bt no radio" 4000 $m)) { throw "bluetooth scan missing" }
    if (-not (Wait-Serial "val-os#" 4000 $m)) { throw "bluetooth prompt missing" }
    $btTail = $script:acc.Substring($m)
    if ($btTail -match "unknown command") { throw "bluetooth command was not accepted" }
    $m = Mark
    Send-Serial "cp /adapt/d4660_4584.wave /adapt/keep.wave"
    if (-not (Wait-Serial "val-os#" 4000 $m)) { throw "driver source copy failed" }
    $m = Mark
    Send-Serial "echo broken > /adapt/d4660_4584.wave"
    if (-not (Wait-Serial "val-os#" 4000 $m)) { throw "bad driver write failed" }
    $m = Mark
    Send-Serial "drivers"
    if (-not (Wait-Serial "gate hold" 25000 $m)) { throw "bad driver optimization was released" }
    if (-not (Wait-Serial "val-os#" 8000 $m)) { throw "drivers after bad driver failed" }
    $m = Mark
    Send-Serial "hw"
    if (-not (Wait-Serial "drv 15 bind 3 loc" 4000 $m)) { throw "bad driver dropped the previous live bind" }
    $m = Mark
    Send-Serial "cp /adapt/keep.wave /adapt/d4660_4584.wave"
    if (-not (Wait-Serial "val-os#" 4000 $m)) { throw "driver source restore failed" }
    $m = Mark
    Send-Serial "drivers"
    if (-not (Wait-Serial "gate pass" 25000 $m)) { throw "restored driver gate did not pass" }
    if (-not (Wait-Serial "val-os#" 8000 $m)) { throw "drivers after restore failed" }
    $m = Mark
    Send-Serial "run /hello.wave"
    if (-not (Wait-Serial "Hello from Wave!" 6000 $m)) { throw "run failed" }
    if (-not (Wait-Serial "val-os#" 4000 $m)) { throw "shell prompt after run missing" }
    $m = Mark
    Send-Serial "whoami"
    if (-not (Wait-Serial "(?m)^val\r?$" 4000 $m)) { throw "whoami failed" }
    $m = Mark
    Send-Serial "id"
    if (-not (Wait-Serial "uid 1" 4000 $m)) { throw "id uid missing" }
    if (-not (Wait-Serial "gid 1" 4000 $m)) { throw "id gid missing" }
    $m = Mark
    Send-Serial "groups"
    if (-not (Wait-Serial "val:1:val" 4000 $m)) { throw "group file missing" }
    $m = Mark
    Send-Serial "fsck"
    if (-not (Wait-Serial "fsck clean" 8000 $m)) { throw "fsck failed" }
    $m = Mark
    Send-Serial "mkdir /grow"
    if (-not (Wait-Serial "val-os#" 4000 $m)) { throw "grow dir failed" }
    foreach ($name in @("a", "b", "c", "d", "e", "f", "g", "h")) {
        $m = Mark
        Send-Serial ("echo grow > /grow/" + $name)
        if (-not (Wait-Serial "val-os#" 4000 $m)) { throw "grow file failed" }
    }
    $m = Mark
    Send-Serial "cat /grow/h"
    if (-not (Wait-Serial "grow" 4000 $m)) { throw "grown container missing" }
    $m = Mark
    Send-Serial "fsck"
    if (-not (Wait-Serial "fsck clean" 8000 $m)) { throw "fsck after container growth failed" }
    $m = Mark
    Send-Serial "store"
    if (-not (Wait-Serial "val-os#" 6000 $m)) { throw "store after growth failed" }
    $m = Mark
    Send-Serial "stat /hello.wave"
    if (-not (Wait-Serial "size " 4000 $m)) { throw "stat size missing" }
    if (-not (Wait-Serial "time " 4000 $m)) { throw "stat time missing" }
    $m = Mark
    Send-Serial "compile /gates/netid.wave /netid.wave"
    if (-not (Wait-Serial "val-os#" 8000 $m)) { throw "netid compile failed" }
    $m = Mark
    Send-Serial "run /netid.wave"
    if (-not (Wait-Serial "167772687" 6000 $m)) { throw "user network interface failed" }
    $m = Mark
    Send-Serial "ps"
    if (-not (Wait-Serial "PID STATE" 4000 $m)) { throw "ps failed" }
    if (-not (Wait-Serial "(?m)^1 1 \d+ [0-3]" 4000 $m)) { throw "ps fields missing" }
    if (-not (Wait-Serial "val-os#" 4000 $m)) { throw "ps prompt missing" }
    $m = Mark
    Send-Serial "fate"
    if (-not (Wait-Serial "(?m)^[0-3]\r?$" 4000 $m)) { throw "fate pool missing" }
    $m = Mark
    $long = "/" + ("p" * 108)
    Send-Serial ("echo long-ok > " + $long)
    if (-not (Wait-Serial "val-os#" 4000 $m)) { throw "long path write failed" }
    $m = Mark
    Send-Serial ("cat " + $long)
    if (-not (Wait-Serial "long-ok" 4000 $m)) { throw "long path cat failed" }
    $m = Mark
    Send-Serial "cat /gates/span.txt"
    if (-not (Wait-Serial "span-end" 6000 $m)) { throw "windowed cat missed the file tail" }
    $listener = [System.Net.Sockets.TcpListener]::new([System.Net.IPAddress]::Any, 18080)
    $listener.Start()
    try {
        $m = Mark
        Send-Serial "http 10.0.2.2 / 18080"
        $client = $listener.AcceptTcpClient()
        $cs = $client.GetStream()
        $req = New-Object byte[] 512
        [void]$cs.Read($req, 0, $req.Length)
        $body = [Text.Encoding]::ASCII.GetBytes("Val HTTP host`n")
        $head = [Text.Encoding]::ASCII.GetBytes("HTTP/1.0 200 OK`r`nContent-Length: $($body.Length)`r`n`r`n")
        $cs.Write($head, 0, $head.Length)
        $cs.Write($body, 0, $body.Length)
        $client.Close()
        if (-not (Wait-Serial "Val HTTP host" 6000 $m)) { throw "http client failed" }
        if (-not (Wait-Serial "val-os#" 4000 $m)) { throw "http prompt missing" }
    } finally {
        $listener.Stop()
    }
    $m = Mark
    Send-Serial "httpd"
    if (-not (Wait-Serial "httpd listen" 4000 $m)) { throw "httpd listen failed" }
    $page = Invoke-WebRequest -Uri "http://127.0.0.1:18081/" -UseBasicParsing -TimeoutSec 6
    $body = $page.Content
    if ($body -is [byte[]]) { $body = [Text.Encoding]::ASCII.GetString($body) }
    if ("$body" -notmatch "Val-OS HTTP") { throw "httpd body mismatch: $body" }
    if (-not (Wait-Serial "httpd done" 4000 $m)) { throw "httpd did not finish" }
    if (-not (Wait-Serial "val-os#" 4000 $m)) { throw "httpd prompt missing" }
    $m = Mark
    $listener = [System.Net.Sockets.TcpListener]::new([System.Net.IPAddress]::Any, 18080)
    $listener.Start()
    try {
        $m = Mark
        Send-Serial "web 10.0.2.2 / 18080"
        $accept = $listener.AcceptTcpClientAsync()
        if (-not $accept.Wait(20000)) { throw "browser did not connect" }
        $client = $accept.Result
        $cs = $client.GetStream()
        $cs.ReadTimeout = 5000
        $req = New-Object byte[] 512
        [void]$cs.Read($req, 0, $req.Length)
        $body = [Text.Encoding]::ASCII.GetBytes("<html><body><h1>Val Web</h1><p>Hello rendered browser</p></body></html>`n")
        $head = [Text.Encoding]::ASCII.GetBytes("HTTP/1.0 200 OK`r`nContent-Type: text/html`r`n`r`n")
        $cs.Write($head, 0, $head.Length)
        $cs.Write($body, 0, $body.Length)
        $client.Close()
        if (-not (Wait-Serial "web done" 20000 $m)) { throw "browser fetch missing" }
        if (-not (Wait-Serial "Hello rendered browser" 6000 $m)) { throw "browser text missing" }
        $m = Mark
        Send-Raw "q"
        if (-not (Wait-Serial "web close" 6000 $m)) { throw "browser close missing" }
        $m = Mark
        Send-Raw "q"
        if (-not (Wait-Serial "val-os#" 8000 $m)) { throw "browser did not return to shell" }
    } finally {
        $listener.Stop()
    }
    $m = Mark
    Send-Serial "desktop"
    Drain 1600
    Send-Raw "f"
    if (-not (Wait-Serial "desk search" 4000 $m)) { throw "desktop file search missing" }
    Send-Serial "hello.wave"
    if (-not (Wait-Serial "/hello.wave" 4000 $m)) { throw "desktop file search found no entries" }
    Send-Raw "n"
    Send-Serial "desk-note"
    if (-not (Wait-Serial "desk note" 4000 $m)) { throw "desktop notepad did not save" }
    Send-Raw "q"
    if (-not (Wait-Serial "val-os#" 8000 $m)) { throw "desktop did not return to shell" }
    $m = Mark
    Send-Serial "cat /home/val/note.txt"
    if (-not (Wait-Serial "desk-note" 4000 $m)) { throw "notepad text missing from home" }
    $m = Mark
    Send-Serial "uname"
    if (-not (Wait-Serial "Val-OS Wave" 4000 $m)) { throw "shell dead after desktop" }
    if (-not (Wait-Serial "val-os#" 4000 $m)) { throw "shell prompt missing after desktop" }
    $m = Mark
    Send-Serial "send 1 hello"
    if (-not (Wait-Serial "val-os#" 6000 $m)) { throw "send prompt missing" }
    $m = Mark
    Send-Serial "recv"
    if (-not (Wait-Serial "(?m)^hello\r?$" 4000 $m)) { throw "recv failed" }
    $m = Mark
    Send-Serial "compile /gates/hello.wave /hello2.wave"
    if (-not (Wait-Serial "val-os#" 8000 $m)) { throw "compile failed" }
    $m = Mark
    Send-Serial "run /hello2.wave"
    if (-not (Wait-Serial "Hello from Wave!" 6000 $m)) { throw "compiled run failed" }
    $m = Mark
    Send-Serial "compile /gates/rule.wave /rule.wave"
    if (-not (Wait-Serial "val-os#" 8000 $m)) { throw "rule compile failed" }
    $m = Mark
    Send-Serial "run /rule.wave"
    if (-not (Wait-Serial "rule ok" 6000 $m)) { throw "rule run failed" }
    $m = Mark
    Send-Serial "echo persist-ok > /persist.txt"
    if (-not (Wait-Serial "val-os#" 4000 $m)) { throw "redirect failed" }
    $m = Mark
    Send-Serial "cat /persist.txt"
    if (-not (Wait-Serial "persist-ok" 4000 $m)) { throw "persist write failed" }
    $m = Mark
    Send-Serial "cat /aux/www.txt"
    if (-not (Wait-Serial "Val-OS HTTP" 4000 $m)) { throw "second volume lost after persist write" }
    $m = Mark
    Send-Serial "cat < /persist.txt"
    if (-not (Wait-Serial "persist-ok" 4000 $m)) { throw "input redirect failed" }
    $m = Mark
    Send-Serial "echo hello | cat"
    if (-not (Wait-Serial "(?m)^hello\r?$" 4000 $m)) { throw "pipe failed" }
    $m = Mark
    Send-Serial "runbg /spin.wave"
    if (-not (Wait-Serial "runbg /spin\.wave\r?\n\d+\r?\nval-os#" 4000 $m)) { throw "runbg did not return" }
    $bg = $m
    $bgTail = $script:acc.Substring($m)
    if ($bgTail -notmatch "runbg /spin\.wave\r?\n(\d+)") { throw "runbg pid missing" }
    $job = $Matches[1]
    $m = Mark
    Send-Serial "stop $job"
    if (-not (Wait-Serial "val-os#" 4000 $m)) { throw "stop did not return" }
    $m = Mark
    Send-Serial "jobs"
    if (-not (Wait-Serial "(?m)^$job 4 " 4000 $m)) { throw "stopped job missing" }
    $m = Mark
    Send-Serial "bg $job"
    if (-not (Wait-Serial "val-os#" 4000 $m)) { throw "bg did not return" }
    $m = Mark
    Send-Serial "ps"
    if (-not (Wait-Serial "(?m)^\d+ [1234] " 4000 $m)) { throw "background process missing" }
    $m = Mark
    Send-Serial "wait"
    if (-not (Wait-Serial "spin done" 6000 $bg)) { throw "wait failed" }
    $m = Mark
    Send-Serial "why"
    if (-not (Wait-Serial "why i e r" 4000 $m)) { throw "why failed" }
    $m = Mark
    Send-Serial "exit"
    if (-not (Wait-Serial "Username:" 6000 $m)) { throw "exit did not return to login" }
    $m = Mark
    Send-Serial "val"
    if (-not (Wait-Serial "Password:" 4000 $m)) { throw "relogin password prompt missing" }
    $m = Mark
    Send-Serial "val"
    if (-not (Wait-Serial "val-os#" 5000 $m)) { throw "relogin shell prompt missing" }
    $m = Mark
    Send-Serial "uname"
    if (-not (Wait-Serial "Val-OS Wave" 4000 $m)) { throw "shell missing after relogin" }
    $m = Mark
    Send-Serial "cat /var/auth"
    if (-not (Wait-Serial "login ok" 4000 $m)) { throw "auth log missing after relogin" }
    $authTail = $script:acc.Substring($m)
    $okCount = ([regex]::Matches($authTail, "login ok")).Count
    if ($okCount -lt 2) { throw "auth log did not keep earlier login" }
    if ($script:acc -match "EXC ") { throw "kernel exception during session" }
    Write-Output $script:acc
    Write-Output "CHECK login shell ok"
} finally {
    $c.Close()
    Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue
}

$p = Start-Process -FilePath $qemu -ArgumentList @(
    "-drive", "file=out/valos.img,format=raw,if=ide",
    "-boot", "c", "-m", "128", "-vga", "std",
    "-chardev", "socket,id=serial0,host=127.0.0.1,port=4458,server=on,wait=on",
    "-serial", "chardev:serial0",
    "-display", "none",
    "-netdev", "user,id=n0",
    "-device", "e1000,netdev=n0",
    "-no-reboot"
) -PassThru -WindowStyle Hidden
Start-Sleep -Milliseconds 400
$c = New-Object System.Net.Sockets.TcpClient
for ($i = 0; $i -lt 40; $i++) {
    try { $c.Connect("127.0.0.1", 4458); break } catch { Start-Sleep -Milliseconds 150 }
}
$s = $c.GetStream()
$s.ReadTimeout = 250
$script:acc = ""
try {
    if (-not (Wait-Serial "Username:" 45000)) { throw "persist login prompt missing" }
    $m = Mark
    Send-Serial "val"
    if (-not (Wait-Serial "Password:" 4000 $m)) { throw "persist password prompt missing" }
    $m = Mark
    Send-Serial "val"
    if (-not (Wait-Serial "val-os#" 5000 $m)) { throw "persist shell prompt missing" }
    $m = Mark
    Send-Serial "cat /persist.txt"
    if (-not (Wait-Serial "persist-ok" 4000 $m)) { throw "persist file missing after reboot" }
    $m = Mark
    Send-Serial "cat /grow/h"
    if (-not (Wait-Serial "grow" 4000 $m)) { throw "grown container missing after reboot" }
    $m = Mark
    $long = "/" + ("p" * 108)
    Send-Serial ("cat " + $long)
    if (-not (Wait-Serial "long-ok" 4000 $m)) { throw "long path missing after reboot" }
    $m = Mark
    Send-Serial "cat /gates/span.txt"
    if (-not (Wait-Serial "span-end" 6000 $m)) { throw "windowed file missing after reboot" }
    $m = Mark
    Send-Serial "fsck"
    if (-not (Wait-Serial "fsck clean" 8000 $m)) { throw "fsck after reboot failed" }
    Write-Output $script:acc
    Write-Output "CHECK persist ok"
} finally {
    $c.Close()
    Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue
}

$p = Start-Process -FilePath $qemu -ArgumentList @(
    "-drive", "file=out/valos.img,format=raw,if=ide",
    "-boot", "c", "-m", "128", "-vga", "std",
    "-chardev", "socket,id=serial0,host=127.0.0.1,port=4459,server=on,wait=on",
    "-serial", "chardev:serial0",
    "-display", "none",
    "-netdev", "user,id=n0",
    "-device", "e1000,netdev=n0",
    "-no-reboot"
) -PassThru -WindowStyle Hidden
Start-Sleep -Milliseconds 400
$c = New-Object System.Net.Sockets.TcpClient
for ($i = 0; $i -lt 40; $i++) {
    try { $c.Connect("127.0.0.1", 4459); break } catch { Start-Sleep -Milliseconds 150 }
}
$s = $c.GetStream()
$s.ReadTimeout = 250
$script:acc = ""
try {
    if (-not (Wait-Serial "Username:" 45000)) { throw "root login prompt missing" }
    $m = Mark
    Send-Serial "root"
    if (-not (Wait-Serial "Password:" 4000 $m)) { throw "root password prompt missing" }
    $m = Mark
    Send-Serial "root"
    if (-not (Wait-Serial "val-os#" 5000 $m)) { throw "root shell prompt missing" }
    $m = Mark
    Send-Serial "whoami"
    if (-not (Wait-Serial "(?m)^root\r?$" 4000 $m)) { throw "root whoami failed" }
    $m = Mark
    Send-Serial "pwd"
    if (-not (Wait-Serial "/home/root" 4000 $m)) { throw "root home missing" }
    $m = Mark
    Send-Serial "useradd demo"
    if (-not (Wait-Serial "account added" 4000 $m)) { throw "useradd failed" }
    $m = Mark
    Send-Serial "userdel demo"
    if (-not (Wait-Serial "account removed" 4000 $m)) { throw "userdel failed" }
    $m = Mark
    Send-Serial "passwd"
    if (-not (Wait-Serial "Account:" 4000 $m)) { throw "root passwd prompt missing" }
    $m = Mark
    Send-Serial "guest"
    if (-not (Wait-Serial "New password:" 4000 $m)) { throw "root new password prompt missing" }
    $m = Mark
    Send-Serial "guest"
    if (-not (Wait-Serial "password updated" 4000 $m)) { throw "root passwd failed" }
    if (-not (Wait-Serial "val-os#" 4000 $m)) { throw "root passwd prompt missing" }
    $passwdTail = $script:acc.Substring($m)
    if ($passwdTail -match "(?m)^0\r?$") { throw "root passwd printed status code" }
    Write-Output $script:acc
    Write-Output "CHECK root ok"
} finally {
    $c.Close()
    Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue
}

$p = Start-Process -FilePath $qemu -ArgumentList @(
    "-drive", "file=out/valos.img,format=raw,if=ide",
    "-boot", "c", "-m", "128", "-vga", "std",
    "-chardev", "socket,id=serial0,host=127.0.0.1,port=4457,server=on,wait=on",
    "-serial", "chardev:serial0",
    "-display", "none",
    "-netdev", "user,id=n0",
    "-device", "e1000,netdev=n0",
    "-no-reboot"
) -PassThru -WindowStyle Hidden
Start-Sleep -Milliseconds 400
$c = New-Object System.Net.Sockets.TcpClient
for ($i = 0; $i -lt 40; $i++) {
    try { $c.Connect("127.0.0.1", 4457); break } catch { Start-Sleep -Milliseconds 150 }
}
$s = $c.GetStream()
$s.ReadTimeout = 250
$script:acc = ""
try {
    if (-not (Wait-Serial "Username:" 45000)) { throw "guest login prompt missing" }
    $m = Mark
    Send-Serial "guest"
    if (-not (Wait-Serial "Password:" 4000 $m)) { throw "guest password prompt missing" }
    $m = Mark
    Send-Serial "wrong"
    if (-not (Wait-Serial "Invalid credentials" 8000 $m)) { throw "bad password text missing" }
    if (-not (Wait-Serial "Username:" 8000 $m)) { throw "login reprompt missing" }
    $m = Mark
    Send-Serial "guest"
    if (-not (Wait-Serial "Password:" 4000 $m)) { throw "guest password prompt missing" }
    $m = Mark
    Send-Serial "guest"
    if (-not (Wait-Serial "val-os#" 5000 $m)) { throw "guest shell prompt missing" }
    $loginTail = $script:acc.Substring($m)
    if ($loginTail -match "Password: guest") { throw "guest password echoed on serial" }
    $m = Mark
    Send-Serial "pwd"
    if (-not (Wait-Serial "/home/guest" 4000 $m)) { throw "guest home missing" }
    $m = Mark
    Send-Serial "whoami"
    if (-not (Wait-Serial "(?m)^guest\r?$" 4000 $m)) { throw "guest whoami failed" }
    $m = Mark
    Send-Serial "useradd demo"
    if (-not (Wait-Serial "useradd needs root" 4000 $m)) { throw "guest useradd text missing" }
    $m = Mark
    Send-Serial "ps"
    if (-not (Wait-Serial "(?m)^1 1 2 " 4000 $m)) { throw "guest ps uid missing" }
    $m = Mark
    Send-Serial "passwd"
    if (-not (Wait-Serial "passwd needs root" 4000 $m)) { throw "guest passwd text missing" }
    if (-not (Wait-Serial "val-os#" 4000 $m)) { throw "guest passwd prompt missing" }
    $passwdTail = $script:acc.Substring($m)
    if ($passwdTail -match "(?m)^1\r?$") { throw "guest passwd printed status code" }
    $m = Mark
    Send-Serial "halt"
    if (-not (Wait-Serial "halt needs root" 4000 $m)) { throw "guest halt text missing" }
    $m = Mark
    Send-Serial "reboot"
    if (-not (Wait-Serial "reboot needs root" 4000 $m)) { throw "guest reboot text missing" }
    $m = Mark
    Send-Serial "chmod 644 /www.txt"
    if (-not (Wait-Serial "chmod failed" 4000 $m)) { throw "guest chmod text missing" }
    $m = Mark
    Send-Serial "rm /www.txt"
    if (-not (Wait-Serial "rm failed" 4000 $m)) { throw "guest rm text missing" }
    $m = Mark
    Send-Serial "cat /www.txt"
    if (-not (Wait-Serial "Val-OS HTTP" 4000 $m)) { throw "guest cat failed" }
    $m = Mark
    Send-Serial "echo hello guest"
    if (-not (Wait-Serial "(?m)^hello guest\r?$" 4000 $m)) { throw "guest echo failed" }
    $m = Mark
    Send-Serial "cat /var/auth"
    if (-not (Wait-Serial "login fail" 4000 $m)) { throw "auth log lost failed login" }
    if (-not (Wait-Serial "login ok" 4000 $m)) { throw "auth log lost successful login" }
    $m = Mark
    Send-Serial "uname"
    if (-not (Wait-Serial "Val-OS Wave" 4000 $m)) { throw "guest shell died after halt" }
    if ($script:acc -match "EXC ") { throw "kernel exception during guest session" }
    Write-Output $script:acc
    Write-Output "CHECK guest text ok"
} finally {
    $c.Close()
    Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue
}

function Check-RootDisk([string]$label, [string[]]$driveArgs, [int]$port, [string]$diskLine) {
    $script:p = Start-Process -FilePath $qemu -ArgumentList ($driveArgs + @(
        "-boot", "c", "-m", "128", "-vga", "std",
        "-chardev", "socket,id=serial0,host=127.0.0.1,port=$port,server=on,wait=on",
        "-serial", "chardev:serial0",
        "-display", "none",
        "-netdev", "user,id=n0",
        "-device", "e1000,netdev=n0",
        "-no-reboot"
    )) -PassThru -WindowStyle Hidden
    Start-Sleep -Milliseconds 400
    $script:c = New-Object System.Net.Sockets.TcpClient
    for ($i = 0; $i -lt 40; $i++) {
        try { $script:c.Connect("127.0.0.1", $port); break } catch { Start-Sleep -Milliseconds 150 }
    }
    $script:s = $script:c.GetStream()
    $script:s.ReadTimeout = 250
    $script:acc = ""
    try {
        if (-not (Wait-Serial $diskLine 25000)) { throw "$label disk backend missing" }
        if (-not (Wait-Serial "Username:" 25000)) { throw "$label login prompt missing" }
        $m = Mark
        Send-Serial "val"
        if (-not (Wait-Serial "Password:" 4000 $m)) { throw "$label password prompt missing" }
        $m = Mark
        Send-Serial "val"
        if (-not (Wait-Serial "val-os#" 8000 $m)) { throw "$label shell prompt missing" }
        $m = Mark
        Send-Serial "cat /persist.txt"
        if (-not (Wait-Serial "persist-ok" 4000 $m)) { throw "$label persist file missing" }
        $m = Mark
        Send-Serial "fsck"
        if (-not (Wait-Serial "fsck clean" 8000 $m)) { throw "$label fsck failed" }
        $m = Mark
        Send-Serial "uname"
        if (-not (Wait-Serial "Val-OS Wave" 4000 $m)) { throw "$label uname failed" }
        if ($script:acc -match "EXC ") { throw "$label kernel exception" }
        Write-Output $script:acc
        Write-Output "CHECK $label root disk ok"
    } finally {
        $script:c.Close()
        Stop-Process -Id $script:p.Id -Force -ErrorAction SilentlyContinue
    }
}

Check-RootDisk "ahci" @(
    "-drive", "file=out/valos.img,format=raw,if=none,id=disk0",
    "-device", "ich9-ahci,id=ahci",
    "-device", "ide-hd,drive=disk0,bus=ahci.0"
) 4460 "Disk ahci"
Check-RootDisk "nvme" @(
    "-drive", "file=out/valos.img,format=raw,if=none,id=disk0",
    "-device", "nvme,drive=disk0,serial=valos"
) 4461 "Disk nvme"

$p = Start-Process -FilePath $qemu -ArgumentList @(
    "-smp", "4",
    "-drive", "file=out/valos.img,format=raw,if=ide",
    "-boot", "c", "-m", "128", "-vga", "std",
    "-chardev", "socket,id=serial0,host=127.0.0.1,port=4462,server=on,wait=on",
    "-serial", "chardev:serial0",
    "-display", "none",
    "-netdev", "user,id=n0",
    "-device", "e1000,netdev=n0",
    "-netdev", "user,id=n1",
    "-device", "e1000,netdev=n1",
    "-no-reboot"
) -PassThru -WindowStyle Hidden
Start-Sleep -Milliseconds 400
$c = New-Object System.Net.Sockets.TcpClient
for ($i = 0; $i -lt 40; $i++) {
    try { $c.Connect("127.0.0.1", 4462); break } catch { Start-Sleep -Milliseconds 150 }
}
$s = $c.GetStream()
$s.ReadTimeout = 250
$script:acc = ""
try {
    if (-not (Wait-Serial "CPU 4" 20000)) { throw "fourth processor did not come online" }
    if (-not (Wait-Serial "Username:" 45000)) { throw "smp login prompt missing" }
    $m = Mark
    Send-Serial "val"
    if (-not (Wait-Serial "Password:" 4000 $m)) { throw "smp password prompt missing" }
    $m = Mark
    Send-Serial "val"
    if (-not (Wait-Serial "val-os#" 8000 $m)) { throw "smp shell prompt missing" }
    $m = Mark
    Send-Serial "cpus"
    if (-not (Wait-Serial "(?m)^4\r?$" 4000 $m)) { throw "cpus did not report four processors" }
    $m = Mark
    Send-Serial "nics"
    if (-not (Wait-Serial "(?m)^2\r?$" 4000 $m)) { throw "nics did not report two adapters" }
    $m = Mark
    Send-Serial "cards"
    if (-not (Wait-Serial "(?m)^1\r?$" 4000 $m)) { throw "cards did not report the display adapter" }
    $m = Mark
    Send-Serial "net"
    if (-not (Wait-Serial "167772687" 8000 $m)) { throw "smp network failed" }
    $m = Mark
    Send-Serial "run /hello.wave"
    if (-not (Wait-Serial "Hello from Wave!" 6000 $m)) { throw "smp run failed" }
    $m = Mark
    Send-Serial "runbg /spin.wave"
    if (-not (Wait-Serial "val-os#" 4000 $m)) { throw "smp runbg did not return" }
    $m = Mark
    Send-Serial "jobs"
    if (-not (Wait-Serial "PID STATE UID POOL CORE" 4000 $m)) { throw "jobs core column missing" }
    if (-not (Wait-Serial "(?m)^\d+ [1234] \d+ [0-3] [0-3]\r?$" 4000 $m)) { throw "jobs did not print the job core" }
    $m = Mark
    Send-Serial "net"
    if (-not (Wait-Serial "167772687" 8000 $m)) { throw "primary nic address missing" }
    if (-not (Wait-Serial "val-os#" 4000 $m)) { throw "net prompt missing" }
    $netTail = $script:acc.Substring($m)
    $netSeen = [regex]::Matches($netTail, "(?m)^167772687\r?$").Count
    if ($netSeen -lt 2) { throw "second nic address missing" }
    $m = Mark
    Send-Serial "wait"
    if (-not (Wait-Serial "spin done" 6000 $m)) { throw "smp wait failed" }
    if ($script:acc -match "EXC ") { throw "kernel exception during smp session" }
    Write-Output $script:acc
    Write-Output "CHECK smp cards ok"
} finally {
    $c.Close()
    Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue
}

$p = Start-Process -FilePath $qemu -ArgumentList @(
    "-drive", "file=out/valos.img,format=raw,if=ide",
    "-boot", "c", "-m", "128", "-vga", "std",
    "-chardev", "socket,id=serial0,host=127.0.0.1,port=4463,server=on,wait=on",
    "-serial", "chardev:serial0",
    "-display", "none",
    "-netdev", "user,id=n0",
    "-device", "rtl8139,netdev=n0",
    "-no-reboot"
) -PassThru -WindowStyle Hidden
Start-Sleep -Milliseconds 400
$c = New-Object System.Net.Sockets.TcpClient
for ($i = 0; $i -lt 40; $i++) {
    try { $c.Connect("127.0.0.1", 4463); break } catch { Start-Sleep -Milliseconds 150 }
}
$s = $c.GetStream()
$s.ReadTimeout = 250
$script:acc = ""
try {
    if (-not (Wait-Serial "Username:" 45000)) { throw "rtl8139 login prompt missing" }
    $m = Mark
    Send-Serial "val"
    if (-not (Wait-Serial "Password:" 4000 $m)) { throw "rtl8139 password prompt missing" }
    $m = Mark
    Send-Serial "val"
    if (-not (Wait-Serial "val-os#" 8000 $m)) { throw "rtl8139 shell prompt missing" }
    $m = Mark
    Send-Serial "hw"
    if (-not (Wait-Serial "10ec:8139" 4000 $m)) { throw "rtl8139 missing from inventory" }
    if (-not (Wait-Serial "drv 5 bind 3" 4000 $m)) { throw "rtl8139 generic driver was not live" }
    $m = Mark
    Send-Serial "net"
    if (-not (Wait-Serial "167772687" 8000 $m)) { throw "rtl8139 network failed" }
    $m = Mark
    Send-Serial "ping 167772674"
    if (-not (Wait-Serial "(?m)^0\r?$" 4000 $m)) { throw "rtl8139 ping failed" }
    $m = Mark
    Send-Serial "wifi"
    if (-not (Wait-Serial "wifi no radio" 4000 $m)) { throw "rtl8139 wifi scan missing" }
    $m = Mark
    Send-Serial "wifi connect"
    if (-not (Wait-Serial "wifi no radio" 4000 $m)) { throw "wifi connect did not report the missing radio" }
    if ($script:acc -match "EXC ") { throw "kernel exception during rtl8139 session" }
    Write-Output $script:acc
    Write-Output "CHECK rtl8139 generic nic ok"
} finally {
    $c.Close()
    Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue
}
