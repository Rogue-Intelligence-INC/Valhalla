$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot
& .\build.ps1
$qemu = "C:\Program Files\qemu\qemu-system-x86_64.exe"
if (-not (Test-Path $qemu)) { throw "qemu-system-x86_64 not found" }
Get-Process qemu-system-x86_64 -ErrorAction SilentlyContinue | Stop-Process -Force
$p = Start-Process -FilePath $qemu -ArgumentList @(
    "-drive", "file=out/valos.img,format=raw,if=ide",
    "-boot", "c", "-m", "128", "-vga", "std",
    "-chardev", "socket,id=serial0,host=127.0.0.1,port=4456,server=on,wait=on",
    "-serial", "chardev:serial0",
    "-display", "none",
    "-netdev", "user,id=n0",
    "-device", "e1000,netdev=n0",
    "-device", "qemu-xhci",
    "-device", "usb-kbd",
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
function Mark() { return $script:acc.Length }
try {
    if (-not (Wait-Serial "Username:" 20000)) { throw "login prompt missing" }
    if ($script:acc -match "EXC ") { throw "kernel exception during boot" }
    if ($script:acc -notmatch "IDT ready") { throw "IDT not ready" }
    if ($script:acc -notmatch "Val jump Wave") { throw "Wave payload did not start" }
    Send-Serial "val"
    if (-not (Wait-Serial "Password:" 4000 (Mark))) { throw "password prompt missing" }
    $afterUser = $script:acc
    Send-Serial "val"
    if (-not (Wait-Serial "val-os#" 5000 (Mark))) { throw "shell prompt missing" }
    if ($afterUser -match "Password: val") { throw "password echoed on serial" }
    $m = Mark
    Send-Serial "uname"
    if (-not (Wait-Serial "Val-OS Wave" 4000 $m)) { throw "uname failed" }
    $m = Mark
    Send-Serial "ls"
    if (-not (Wait-Serial "hello.wave" 4000 $m)) { throw "ls failed" }
    $m = Mark
    Send-Serial "dns example.com"
    if (-not (Wait-Serial "val-os#" 5000 $m)) { throw "dns failed" }
    $m = Mark
    Send-Serial "net"
    if (-not (Wait-Serial "167772687" 5000 $m)) { throw "net failed" }
    $m = Mark
    Send-Serial "ping 167772674"
    if (-not (Wait-Serial "(?m)^0\r?$" 4000 $m)) { throw "ping failed" }
    if (-not (Wait-Serial "val-os#" 4000 $m)) { throw "ping prompt missing" }
    $m = Mark
    Send-Serial "usb"
    if (-not (Wait-Serial "val-os#" 4000 $m)) { throw "usb failed" }
    $m = Mark
    Send-Serial "run /hello.wave"
    if (-not (Wait-Serial "Hello from Wave!" 6000 $m)) { throw "run failed" }
    if (-not (Wait-Serial "val-os#" 4000 $m)) { throw "shell prompt after run missing" }
    $m = Mark
    Send-Serial "desktop"
    Drain 800
    Send-Serial "q"
    if (-not (Wait-Serial "val-os#" 5000 $m)) { throw "desktop did not return to shell" }
    $m = Mark
    Send-Serial "uname"
    if (-not (Wait-Serial "Val-OS Wave" 4000 $m)) { throw "shell dead after desktop" }
    if ($script:acc -match "EXC ") { throw "kernel exception during session" }
    Write-Output $script:acc
    Write-Output "CHECK login shell ok"
} finally {
    $c.Close()
    Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue
}
