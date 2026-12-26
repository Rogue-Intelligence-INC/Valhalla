# Shared, session-scoped support for the Val-OS regression phases.
# This file is dot-sourced by check.ps1; it never starts or stops a process by name.

$ErrorActionPreference = "Stop"

function Get-CheckFreePort {
    # Port zero asks the OS for an unused loopback port. The listener is released
    # immediately before QEMU is started; callers retry startup if this races.
    $listener = [System.Net.Sockets.TcpListener]::new([System.Net.IPAddress]::Loopback, 0)
    try {
        $listener.Start()
        return ([System.Net.IPEndPoint]$listener.LocalEndpoint).Port
    } finally {
        $listener.Stop()
    }
}

function Connect-CheckTcp {
    param(
        [string]$Address = "127.0.0.1",
        [int]$Port,
        [int]$TimeoutMs = 15000
    )

    $deadline = [DateTime]::UtcNow.AddMilliseconds($TimeoutMs)
    $lastError = $null
    do {
        $client = $null
        try {
            $client = [System.Net.Sockets.TcpClient]::new()
            $connect = $client.ConnectAsync($Address, $Port)
            $remaining = [int]([Math]::Max(1, [Math]::Min(1000, ($deadline - [DateTime]::UtcNow).TotalMilliseconds)))
            if (-not $connect.Wait($remaining)) { throw "connection attempt timed out" }
            if ($connect.IsFaulted) { throw $connect.Exception.InnerException.Message }
            return $client
        } catch {
            $lastError = $_.Exception.Message
            if ($null -ne $client) { $client.Close() }
            if ([DateTime]::UtcNow -ge $deadline) { break }
            Start-Sleep -Milliseconds 100
        }
    } while ($true)
    throw "Could not connect to ${Address}:${Port} within ${TimeoutMs} ms: $lastError"
}

function Stop-CheckSession {
    param([hashtable]$Session)

    if ($null -eq $Session) { return }
    if ($null -ne $Session.Client) {
        try { $Session.Client.Close() } catch { }
        $Session.Client = $null
    }
    $Session.Stream = $null
    if (-not $Session.Stopped -and $null -ne $Session.Process) {
        # This is the only process-stop operation in the harness. The PID came
        # from this session's Start-Process call; never enumerate/kill QEMU by name.
        $process = $Session.Process
        $processId = $process.Id
        try {
            if (-not $process.HasExited) { Stop-Process -Id $processId -Force -ErrorAction Stop }
            [void]$process.WaitForExit(5000)
        } catch {
            # A process that exited between HasExited and Stop-Process is already
            # cleaned up. Any other failure must remain visible to the caller.
            if (-not $process.HasExited) { throw }
        }
        if (-not $process.HasExited) { throw "QEMU PID $processId did not exit during $($Session.Name) cleanup" }
        $Session.Stopped = $true
    }
    $Session.Process = $null
}

function Start-CheckSessionOnce {
    param([hashtable]$Context)

    $options = $Context.Options
    $sessionDir = Join-Path $Context.WorkDir "session"
    New-Item -ItemType Directory -Force -Path $sessionDir | Out-Null
    $session = @{
        Name = $Context.Name
        Dir = $sessionDir
        Image = Join-Path $sessionDir "main.img"
        AuxImage = $null
        Process = $null
        Client = $null
        Stream = $null
        Acc = ""
        SerialPort = $null
        HostHttpPort = $null
        Stopped = $false
    }
    $Context.Session = $session

    # Both the input and the immutable base image are read-only inputs to this
    # copy. QEMU can never write out/valos.img or a dependency's saved image.
    Copy-Item -LiteralPath $Context.InputImage -Destination $session.Image -Force
    if ($options.IncludeAux) {
        if ([string]::IsNullOrEmpty($Context.InputAuxImage)) {
            throw "phase $($Context.Name) requires an auxiliary image"
        }
        $session.AuxImage = Join-Path $sessionDir "auxiliary.img"
        Copy-Item -LiteralPath $Context.InputAuxImage -Destination $session.AuxImage -Force
    }

    try {
        $session.SerialPort = Get-CheckFreePort
        if ($options.HttpForward) {
            do { $session.HostHttpPort = Get-CheckFreePort } while ($session.HostHttpPort -eq $session.SerialPort)
        }

        $arguments = @()
        if ($options.Disk -eq "ahci") {
            $arguments += @(
                "-drive", "file=$($session.Image),format=raw,if=none,id=disk0",
                "-device", "ich9-ahci,id=ahci",
                "-device", "ide-hd,drive=disk0,bus=ahci.0"
            )
        } elseif ($options.Disk -eq "nvme") {
            $arguments += @(
                "-drive", "file=$($session.Image),format=raw,if=none,id=disk0",
                "-device", "nvme,drive=disk0,serial=valos"
            )
        } else {
            $arguments += @(
                "-drive", "file=$($session.Image),format=raw,if=ide,index=0"
            )
            if ($options.IncludeAux) {
                $arguments += @(
                    "-drive", "file=$($session.AuxImage),format=raw,if=ide,index=1"
                )
            }
        }

        $mem = if ($options.Memory) { [string]$options.Memory } else { "128" }
        $arguments += @("-boot", "c", "-m", $mem, "-vga", "std")
        if ($options.Smp) { $arguments += @("-smp", [string]$options.Smp) }
        $arguments += @(
            "-chardev", "socket,id=serial0,host=127.0.0.1,port=$($session.SerialPort),server=on,wait=on",
            "-serial", "chardev:serial0",
            "-display", "none"
        )

        $netdev = "user,id=n0"
        if ($options.HttpForward) {
            $netdev += ",hostfwd=tcp:127.0.0.1:$($session.HostHttpPort)-:80"
        }
        $arguments += @("-netdev", $netdev)
        $nic = if ($options.Nic) { $options.Nic } else { "e1000" }
        $arguments += @("-device", "$nic,netdev=n0")
        if ($options.DualNic) {
            $arguments += @("-netdev", "user,id=n1", "-device", "e1000,netdev=n1")
        }
        if ($options.DetailedDevices) {
            $arguments += @(
                "-device", "qemu-xhci",
                "-device", "usb-kbd",
                "-device", "usb-mouse",
                "-device", "edu"
            )
        }
        $arguments += "-no-reboot"

        $session.Process = Start-Process -FilePath $Context.QemuPath `
            -ArgumentList $arguments -PassThru -WindowStyle Hidden -ErrorAction Stop
        $session.Client = Connect-CheckTcp -Address "127.0.0.1" `
            -Port $session.SerialPort -TimeoutMs 15000
        $session.Stream = $session.Client.GetStream()
        $session.Stream.ReadTimeout = 250
        $session.Stream.WriteTimeout = 5000
        return $session
    } catch {
        Stop-CheckSession $session
        throw
    }
}

function Start-CheckSession {
    param([hashtable]$Context)

    $lastError = $null
    for ($attempt = 1; $attempt -le 3; $attempt++) {
        try {
            return Start-CheckSessionOnce $Context
        } catch {
            $lastError = $_.Exception.Message
            if ($null -ne $Context.Session -and $null -ne $Context.Session.Process) {
                throw "Check session $($Context.Name) cleanup failed; refusing to retry: $lastError"
            }
            if ($attempt -lt 3) { Start-Sleep -Milliseconds 200 }
        }
    }
    throw "Could not start check session $($Context.Name) after 3 attempts: $lastError"
}

function Mark-CheckSession {
    param([hashtable]$Session)
    return $Session.Acc.Length
}

function Assert-CheckNoExceptions {
    param([hashtable]$Session, [string]$Label)
    if ($Session.Acc -match "EXC ") {
        throw "kernel exception during $Label"
    }
}

function Drain-CheckSerial {
    param([hashtable]$Session, [int]$Ms)

    if ($null -eq $Session.Stream) { throw "serial stream is not connected" }
    $buffer = New-Object byte[] 8192
    $end = [DateTime]::UtcNow.AddMilliseconds($Ms)
    do {
        try {
            $count = $Session.Stream.Read($buffer, 0, $buffer.Length)
            if ($count -eq 0) { throw "serial connection closed" }
            if ($count -gt 0) {
                $Session.Acc += [Text.Encoding]::ASCII.GetString($buffer, 0, $count)
            }
        } catch [System.IO.IOException] {
            # NetworkStream.ReadTimeout uses IOException for a normal poll timeout.
            Start-Sleep -Milliseconds 20
        }
        if ([DateTime]::UtcNow -ge $end) { break }
    } while ($true)
}

function Wait-CheckSerial {
    param(
        [hashtable]$Session,
        [string]$Pattern,
        [int]$TimeoutMs = 4000,
        [int]$From = 0
    )

    if ($From -lt 0 -or $From -gt $Session.Acc.Length) {
        throw "invalid serial mark $From (buffer length $($Session.Acc.Length))"
    }
    $end = [DateTime]::UtcNow.AddMilliseconds($TimeoutMs)
    while ($true) {
        Drain-CheckSerial $Session 120
        Assert-CheckNoExceptions $Session $Session.Name
        if ($From -gt $Session.Acc.Length) {
            throw "serial buffer shrank after mark $From"
        }
        # Only the suffix beginning at the mark is eligible to match. In
        # particular, an old prompt can never satisfy a newly sent command.
        $tail = $Session.Acc.Substring($From)
        if ($tail -match $Pattern) { return $true }
        if ([DateTime]::UtcNow -ge $end) { return $false }
    }
}

function Start-CheckCommand {
    param([hashtable]$Session, [string]$Line)

    # Take the mark immediately before writing, never after the command echo.
    $mark = Mark-CheckSession $Session
    $bytes = [Text.Encoding]::ASCII.GetBytes($Line + "`n")
    $Session.Stream.Write($bytes, 0, $bytes.Length)
    return $mark
}

function Start-CheckRaw {
    param([hashtable]$Session, [string]$Text)

    $mark = Mark-CheckSession $Session
    $bytes = [Text.Encoding]::ASCII.GetBytes($Text)
    $Session.Stream.Write($bytes, 0, $bytes.Length)
    return $mark
}

function Invoke-CheckCommand {
    param(
        [hashtable]$Session,
        [string]$Line,
        [string]$Pattern,
        [int]$TimeoutMs = 4000,
        [string]$Failure = ""
    )

    $mark = Start-CheckCommand $Session $Line
    if (-not (Wait-CheckSerial $Session $Pattern $TimeoutMs $mark)) {
        if ([string]::IsNullOrEmpty($Failure)) { $Failure = "command failed: $Line" }
        throw $Failure
    }
    return $mark
}

function Invoke-CheckRaw {
    param(
        [hashtable]$Session,
        [string]$Text,
        [string]$Pattern,
        [int]$TimeoutMs = 4000,
        [string]$Failure = ""
    )

    $mark = Start-CheckRaw $Session $Text
    if (-not (Wait-CheckSerial $Session $Pattern $TimeoutMs $mark)) {
        if ([string]::IsNullOrEmpty($Failure)) { $Failure = "raw serial input failed" }
        throw $Failure
    }
    return $mark
}

function Invoke-CheckLogin {
    param(
        [hashtable]$Session,
        [string]$User = "val",
        [string]$Password = $User,
        [string]$Label = "login",
        [int]$From = 0,
        [int]$UsernameTimeout = 45000,
        [switch]$PromptVisible
    )

    if (-not $PromptVisible) {
        if (-not (Wait-CheckSerial $Session "Username:" $UsernameTimeout $From)) {
            throw "$Label login prompt missing"
        }
    }
    $mark = Start-CheckCommand $Session $User
    if (-not (Wait-CheckSerial $Session "Password:" 4000 $mark)) {
        throw "$Label password prompt missing"
    }
    $mark = Start-CheckCommand $Session $Password
    if (-not (Wait-CheckSerial $Session "val-os#" 8000 $mark)) {
        $tail = $Session.Acc.Substring($mark)
        if ($tail -match "Invalid credentials") { throw "$Label invalid credentials" }
        throw "$Label shell prompt missing"
    }
    $loginTail = $Session.Acc.Substring($mark)
    $passwordEcho = "Password:\s*" + [regex]::Escape($Password)
    if ($loginTail -match $passwordEcho) { throw "$Label password echoed on serial" }
    if ($loginTail -match "Invalid credentials") { throw "$Label invalid credentials after login" }
    Assert-CheckNoExceptions $Session $Label
}

function New-CheckHttpListener {
    # Port zero avoids fixed host listeners and works for QEMU's
    # user-network connection to the host as well as local clients.
    $listener = [System.Net.Sockets.TcpListener]::new([System.Net.IPAddress]::Any, 0)
    try {
        $listener.Start()
        $port = ([System.Net.IPEndPoint]$listener.LocalEndpoint).Port
        return @{ Listener = $listener; Port = $port }
    } catch {
        $listener.Stop()
        throw
    }
}

function Accept-CheckHttpClient {
    param([hashtable]$Http, [int]$TimeoutMs = 20000)

    $listener = $Http.Listener
    $accept = $listener.AcceptTcpClientAsync()
    try {
        if (-not $accept.Wait($TimeoutMs)) { throw "HTTP connection timed out after ${TimeoutMs} ms" }
    } catch {
        throw "HTTP accept failed: $($_.Exception.Message)"
    }
    if ($accept.IsFaulted) { throw "HTTP accept failed: $($accept.Exception.InnerException.Message)" }
    $client = $accept.Result
    $stream = $client.GetStream()
    $stream.ReadTimeout = 5000
    $stream.WriteTimeout = 5000
    return $client
}

function Read-CheckHttpRequest {
    param([System.Net.Sockets.TcpClient]$Client, [int]$TimeoutMs = 10000)

    $stream = $Client.GetStream()
    $stream.ReadTimeout = 1000
    $buffer = New-Object byte[] 4096
    $text = ""
    $end = [DateTime]::UtcNow.AddMilliseconds($TimeoutMs)
    do {
        try {
            $count = $stream.Read($buffer, 0, $buffer.Length)
            if ($count -eq 0) { break }
            $text += [Text.Encoding]::ASCII.GetString($buffer, 0, $count)
            if ($text -match "\r?\n\r?\n") { return $text }
        } catch [System.IO.IOException] {
            if ([DateTime]::UtcNow -ge $end) { break }
        }
        if ([DateTime]::UtcNow -ge $end) { break }
    } while ($true)
    throw "incomplete or timed out HTTP request"
}

function Write-CheckHttpResponse {
    param(
        [System.Net.Sockets.TcpClient]$Client,
        [string]$Body,
        [string]$ContentType = "text/plain"
    )

    $bodyBytes = [Text.Encoding]::ASCII.GetBytes($Body)
    $head = [Text.Encoding]::ASCII.GetBytes(
        "HTTP/1.0 200 OK`r`nContent-Type: $ContentType`r`nContent-Length: $($bodyBytes.Length)`r`nConnection: close`r`n`r`n"
    )
    $stream = $Client.GetStream()
    $stream.WriteTimeout = 5000
    $stream.Write($head, 0, $head.Length)
    $stream.Write($bodyBytes, 0, $bodyBytes.Length)
}

function Invoke-CheckHttpGet {
    param([string]$Uri, [int]$TimeoutSec = 6)

    try {
        $page = Invoke-WebRequest -Uri $Uri -UseBasicParsing -TimeoutSec $TimeoutSec -ErrorAction Stop
        $body = $page.Content
        if ($body -is [byte[]]) { $body = [Text.Encoding]::ASCII.GetString($body) }
        return [string]$body
    } catch {
        throw "HTTP GET $Uri failed: $($_.Exception.Message)"
    }
}

function Invoke-CheckSession {
    param(
        [hashtable]$Context,
        [scriptblock]$Body
    )

    $session = $null
    try {
        $session = Start-CheckSession $Context
        & $Body $session
        Assert-CheckNoExceptions $session $Context.Name

        # Stop only this session's PID before publishing its mutable copy. The
        # input image and all earlier dependency images remain untouched.
        Stop-CheckSession $session
        if (-not [string]::IsNullOrEmpty($Context.OutputImage)) {
            Copy-Item -LiteralPath $session.Image -Destination $Context.OutputImage -Force
        }
        if (-not [string]::IsNullOrEmpty($Context.OutputAuxImage) -and -not [string]::IsNullOrEmpty($session.AuxImage)) {
            Copy-Item -LiteralPath $session.AuxImage -Destination $Context.OutputAuxImage -Force
        }
        Write-Output "CHECK $($Context.Name) ok"
    } catch {
        $logSession = $session
        if ($null -eq $logSession) { $logSession = $Context.Session }
        Write-Host ""
        Write-Host "--- serial log: $($Context.Name) ---"
        if ($null -ne $logSession -and $logSession.Acc.Length -gt 0) {
            Write-Output $logSession.Acc
        } else {
            Write-Host "(no serial output captured)"
        }
        throw
    } finally {
        $cleanupSession = $session
        if ($null -eq $cleanupSession) { $cleanupSession = $Context.Session }
        if ($null -ne $cleanupSession) { Stop-CheckSession $cleanupSession }
        $Context.Session = $null
    }
}
