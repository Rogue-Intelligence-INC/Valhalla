function Get-CheckFateCertificate {
    param([hashtable]$Session)

    $mark = Start-CheckCommand $Session "fate_cert"
    if (-not (Wait-CheckSerial $Session "views=" 8000 $mark)) { throw "fate certificate missing" }
    if (-not (Wait-CheckSerial $Session "val-os#" 4000 $mark)) { throw "fate prompt missing" }
    $tail = $Session.Acc.Substring($mark)
    $pattern = 'FATE\s+gen=\s*(\d+)\s+epochs=\s*(\d+)\s+pub=\s*(\d+)\s+switch=\s*(\d+)\s+violations=\s*(\d+)\s+reclaim=\s*(\d+)\s+stale=\s*(\d+)\s+readers_max=\s*(\d+)\s+views=\s*(\d+)'
    $match = [regex]::Match($tail, $pattern)
    if (-not $match.Success) { throw "fate certificate parse failed: $tail" }
    return @{
        Gen         = [int]$match.Groups[1].Value
        Epochs      = [int]$match.Groups[2].Value
        Publishes   = [int]$match.Groups[3].Value
        Switches    = [int]$match.Groups[4].Value
        Violations  = [int]$match.Groups[5].Value
        Reclaims    = [int]$match.Groups[6].Value
        Stale       = [int]$match.Groups[7].Value
        ReadersMax  = [int]$match.Groups[8].Value
        Views       = [int]$match.Groups[9].Value
    }
}

function Wait-CheckPromptCount {
    param([hashtable]$Session, [int]$Count, [int]$TimeoutMs, [int]$From = 0)

    $end = [DateTime]::UtcNow.AddMilliseconds($TimeoutMs)
    while ($true) {
        Drain-CheckSerial $Session 120
        Assert-CheckNoExceptions $Session $Session.Name
        if ($From -gt $Session.Acc.Length) { throw "serial buffer shrank after mark $From" }
        $tail = $Session.Acc.Substring($From)
        # A batched input is not complete when its first command prints a
        # prompt. Count one prompt per command so a later batch cannot race
        # the remaining commands already queued on the serial line.
        if ([regex]::Matches($tail, 'val-os# ').Count -ge $Count) { return $true }
        if ([DateTime]::UtcNow -ge $end) { return $false }
    }
}

function Invoke-CheckConcurrency {
    param([hashtable]$Context)

    Invoke-CheckSession -Context $Context -Body {
        param($s)
        if (-not (Wait-CheckSerial $s "CPU 4" 20000 0)) { throw "fourth processor did not come online for concurrency check" }
        Invoke-CheckLogin -Session $s -Label "concurrency"

        $before = Get-CheckFateCertificate $s
        if ($before.Violations -ne 0) { throw "Fate violation at boot: $($before.Violations)" }

        # Drive proc-block growth (32 -> 64 slots) while AP readers execute proc ops.
        $launch = ($(1..36 | ForEach-Object { "runbg /spin.wave" }) -join "`n") + "`n"
        $mark = Start-CheckRaw $s $launch
        if (-not (Wait-CheckPromptCount $s 36 60000 $mark)) { throw "concurrency batch launch did not return" }

        # Interleave readers (jobs/ps/file ops) with the running AP children.
        $readers = @("jobs", "ps", "cat /gates/hello.wave", "grep Hello /gates/hello.wave", "fate_cert", "jobs", "ps") -join "`n"
        $readers += "`n"
        $mark = Start-CheckRaw $s $readers
        if (-not (Wait-CheckPromptCount $s 7 30000 $mark)) { throw "concurrency reader batch did not return" }
        if (-not (Wait-CheckSerial $s "Hello from Wave!" 4000 $mark)) { throw "concurrency reader batch file output missing" }

        $waitMark = Start-CheckCommand $s "wait"
        if (-not (Wait-CheckSerial $s "val-os#" 60000 $waitMark)) { throw "concurrency wait did not return" }

        $after = Get-CheckFateCertificate $s
        if ($after.Violations -ne 0) { throw "Fate view invariant violation: $($after.Violations)" }
        if ($after.Publishes -lt 2) { throw "writer publish did not occur (pub=$($after.Publishes))" }
        if ($after.Switches -lt 2) { throw "writer explicit view-switch did not occur (switch=$($after.Switches))" }
        if ($after.Stale -lt 1) { throw "no publish occurred with active readers (stale=$($after.Stale))" }
        if ($after.ReadersMax -lt 2) { throw "no overlapping reader epochs observed (readers_max=$($after.ReadersMax))" }
        if ($after.Views -lt 2) { throw "readers did not bind distinct identity views (views=$($after.Views))" }
        if ($after.Reclaims -lt 1) { throw "quiescent reclaim did not occur (reclaim=$($after.Reclaims))" }
        if ($after.Gen -le $before.Gen) { throw "generation did not advance" }
        if ($after.Epochs -le $before.Epochs) { throw "reader epochs did not advance" }

        Assert-CheckNoExceptions $s "concurrency fate algebra"
    }
}
