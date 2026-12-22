function Invoke-CheckProcessSession {
    param([hashtable]$Context)

    Invoke-CheckSession -Context $Context -Body {
        param($s)
        Invoke-CheckLogin -Session $s -Label "process-session"

        Invoke-CheckCommand $s "send 1 hello" "val-os#" 6000 "send prompt missing" | Out-Null
        Invoke-CheckCommand $s "recv" '(?m)^hello\r?$' 4000 "recv failed" | Out-Null
        Invoke-CheckCommand $s "compile /gates/hello.wave /hello2.wave" "val-os#" 8000 "compile failed" | Out-Null
        Invoke-CheckCommand $s "run /hello2.wave" "Hello from Wave!" 6000 "compiled run failed" | Out-Null
        Invoke-CheckCommand $s "compile /gates/rule.wave /rule.wave" "val-os#" 8000 "rule compile failed" | Out-Null
        Invoke-CheckCommand $s "run /rule.wave" "rule ok" 6000 "rule run failed" | Out-Null

        Invoke-CheckCommand $s "echo persist-ok > /persist.txt" "val-os#" 4000 "redirect failed" | Out-Null
        Invoke-CheckCommand $s "cat /persist.txt" "persist-ok" 4000 "persist write failed" | Out-Null
        Invoke-CheckCommand $s "cat /aux/www.txt" "Val-OS HTTP" 4000 "second volume lost after persist write" | Out-Null
        Invoke-CheckCommand $s "cat < /persist.txt" "persist-ok" 4000 "input redirect failed" | Out-Null
        Invoke-CheckCommand $s "echo hello | cat" '(?m)^hello\r?$' 4000 "pipe failed" | Out-Null

        # Save the mark before runbg: spin done may legitimately arrive while
        # the later stop/jobs/bg/ps commands are being checked.
        $bg = Start-CheckCommand $s "runbg /spin.wave"
        if (-not (Wait-CheckSerial $s "runbg /spin\.wave\r?\n\d+\r?\nval-os#" 4000 $bg)) { throw "runbg did not return" }
        $bgTail = $s.Acc.Substring($bg)
        $pidMatch = [regex]::Match($bgTail, "runbg /spin\.wave\r?\n(\d+)")
        if (-not $pidMatch.Success) { throw "runbg pid missing" }
        $job = $pidMatch.Groups[1].Value
        Invoke-CheckCommand $s "stop $job" "val-os#" 4000 "stop did not return" | Out-Null
        Invoke-CheckCommand $s "jobs" "(?m)^$job 4 " 4000 "stopped job missing" | Out-Null
        $bgMark = Start-CheckCommand $s "bg $job"
        if (-not (Wait-CheckSerial $s "val-os#" 4000 $bgMark)) { throw "bg did not return" }
        Invoke-CheckCommand $s "ps" "(?m)^$job [1234] " 4000 "background process missing" | Out-Null
        $waitMark = Start-CheckCommand $s "wait"
        if (-not (Wait-CheckSerial $s "val-os#" 4000 $waitMark)) { throw "wait did not return" }
        # The job may finish before wait; only output after bg is valid completion evidence.
        if (-not (Wait-CheckSerial $s "spin done" 6000 $bgMark)) { throw "wait failed" }

        Invoke-CheckCommand $s "why" "why i e r" 4000 "why failed" | Out-Null
        $exitMark = Start-CheckCommand $s "exit"
        if (-not (Wait-CheckSerial $s "Username:" 6000 $exitMark)) { throw "exit did not return to login" }
        Invoke-CheckLogin -Session $s -User "val" -Password "val" -Label "relogin" -From $exitMark -PromptVisible
        Invoke-CheckCommand $s "uname" "Val-OS Wave" 4000 "shell missing after relogin" | Out-Null
        $m = Invoke-CheckCommand $s "cat /var/auth" "login ok" 4000 "auth log missing after relogin"
        $authTail = $s.Acc.Substring($m)
        $okCount = ([regex]::Matches($authTail, "login ok")).Count
        if ($okCount -lt 2) { throw "auth log did not keep earlier login" }
        Assert-CheckNoExceptions $s "process-session"
    }
}
