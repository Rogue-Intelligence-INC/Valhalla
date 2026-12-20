$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot
& .\build.ps1
$qemu = "C:\Program Files\qemu\qemu-system-x86_64.exe"
if (-not (Test-Path $qemu)) { throw "qemu-system-x86_64 not found" }
$log = Join-Path $PSScriptRoot "out\serial.log"
if (Test-Path $log) { Remove-Item $log }
$args = @(
    "-drive", "file=out/valos.img,format=raw,if=ide",
    "-boot", "c", "-m", "128", "-vga", "std",
    "-serial", "file:out/serial.log",
    "-display", "none",
    "-netdev", "user,id=n0",
    "-device", "e1000,netdev=n0",
    "-device", "qemu-xhci",
    "-device", "usb-kbd",
    "-device", "usb-storage,drive=usb0",
    "-drive", "if=none,id=usb0,file=out/valos.img,format=raw,readonly=on",
    "-monitor", "none"
)
$p = Start-Process -FilePath $qemu -ArgumentList $args -PassThru -WindowStyle Hidden
$deadline = (Get-Date).AddSeconds(25)
$gotLogin = $false
while ((Get-Date) -lt $deadline) {
    Start-Sleep -Milliseconds 400
    if (Test-Path $log) {
        $txt = Get-Content $log -Raw -ErrorAction SilentlyContinue
        if ($txt -match "Username:") { $gotLogin = $true; break }
        if ($txt -match "EXC ") { break }
    }
}
Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue
Start-Sleep -Milliseconds 300
$txt = ""
if (Test-Path $log) { $txt = Get-Content $log -Raw }
Write-Output $txt
if ($txt -match "EXC ") { throw "kernel exception during boot" }
if (-not $gotLogin) { throw "login prompt missing" }
if ($txt -notmatch "IDT ready") { throw "IDT not ready" }
if ($txt -notmatch "Val jump Wave") { throw "Wave payload did not start" }
Write-Output "CHECK boot ok"
