function Invoke-CheckSmp {
    param([hashtable]$Context)

    Invoke-CheckSession -Context $Context -Body {
        param($s)
        if (-not (Wait-CheckSerial $s "CPU 4" 20000 0)) { throw "fourth processor did not come online" }
        Invoke-CheckLogin -Session $s -Label "smp"
        Invoke-CheckCommand $s "cpus" '(?m)^4\r?$' 4000 "cpus did not report four processors" | Out-Null
        Invoke-CheckCommand $s "nics" '(?m)^2\r?$' 4000 "nics did not report two adapters" | Out-Null
        Invoke-CheckCommand $s "cards" '(?m)^1\r?$' 4000 "cards did not report the display adapter" | Out-Null
        Invoke-CheckCommand $s "net" "167772687" 8000 "smp network failed" | Out-Null
        Invoke-CheckCommand $s "run /hello.wave" "Hello from Wave!" 6000 "smp run failed" | Out-Null

        $runMark = Start-CheckCommand $s "runbg /spin.wave"
        if (-not (Wait-CheckSerial $s "val-os#" 4000 $runMark)) { throw "smp runbg did not return" }
        $runTail = $s.Acc.Substring($runMark)
        $pidMatch = [regex]::Match($runTail, "runbg /spin\.wave\r?\n(\d+)")
        if (-not $pidMatch.Success) { throw "smp runbg pid missing" }
        $job = $pidMatch.Groups[1].Value
        $jobsMark = Start-CheckCommand $s "jobs"
        if (-not (Wait-CheckSerial $s "PID STATE UID POOL CORE" 4000 $jobsMark)) { throw "jobs core column missing" }
        if (-not (Wait-CheckSerial $s "(?m)^$job [1234] \d+ [0-3] [0-3]\r?$" 4000 $jobsMark)) { throw "jobs did not print the job core" }
        $jobsRow = [regex]::Match($s.Acc.Substring($jobsMark), "(?m)^$job [1234] \d+ ([0-3]) ([0-3])\r?$")
        if (-not $jobsRow.Success) { throw "smp jobs row missing" }
        $psMark = Start-CheckCommand $s "ps"
        if (-not (Wait-CheckSerial $s "(?m)^$job [1234] " 4000 $psMark)) { throw "smp background process missing" }
        $psRow = [regex]::Match($s.Acc.Substring($psMark), "(?m)^$job [1234] \d+ [0-3]\r?$")
        if (-not $psRow.Success) { throw "smp ps row missing" }

        $netMark = Start-CheckCommand $s "net"
        if (-not (Wait-CheckSerial $s "167772687" 8000 $netMark)) { throw "primary nic address missing" }
        if (-not (Wait-CheckSerial $s "val-os#" 4000 $netMark)) { throw "net prompt missing" }
        $netTail = $s.Acc.Substring($netMark)
        $netSeen = [regex]::Matches($netTail, '(?m)^167772687\r?$').Count
        if ($netSeen -lt 2) { throw "second nic address missing" }

        $waitMark = Start-CheckCommand $s "wait"
        if (-not (Wait-CheckSerial $s "val-os#" 4000 $waitMark)) { throw "smp wait did not return" }
        # spin done may arrive while jobs/net are inspected; runMark predates this job only.
        if (-not (Wait-CheckSerial $s "spin done" 6000 $runMark)) { throw "smp wait failed" }
        Assert-CheckNoExceptions $s "smp dual-NIC"
    }
}
