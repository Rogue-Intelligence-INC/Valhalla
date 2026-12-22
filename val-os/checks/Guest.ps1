function Invoke-CheckGuest {
    param([hashtable]$Context)

    Invoke-CheckSession -Context $Context -Body {
        param($s)
        if (-not (Wait-CheckSerial $s "Username:" 45000 0)) { throw "guest login prompt missing" }
        $m = Start-CheckCommand $s "guest"
        if (-not (Wait-CheckSerial $s "Password:" 4000 $m)) { throw "guest password prompt missing" }
        $m = Start-CheckCommand $s "wrong"
        if (-not (Wait-CheckSerial $s "Invalid credentials" 8000 $m)) { throw "bad password text missing" }
        if (-not (Wait-CheckSerial $s "Username:" 8000 $m)) { throw "login reprompt missing" }
        $failedTail = $s.Acc.Substring($m)
        if ($failedTail -match "val-os#") { throw "wrong guest password reached a shell" }
        if ($failedTail -match "Password:\s*wrong") { throw "guest password echoed on serial" }

        $m = Start-CheckCommand $s "guest"
        if (-not (Wait-CheckSerial $s "Password:" 4000 $m)) { throw "guest password prompt missing" }
        $m = Start-CheckCommand $s "guest"
        if (-not (Wait-CheckSerial $s "val-os#" 5000 $m)) { throw "guest shell prompt missing" }
        $loginTail = $s.Acc.Substring($m)
        if ($loginTail -match "Password:\s*guest") { throw "guest password echoed on serial" }
        if ($loginTail -match "Invalid credentials") { throw "guest valid password was rejected" }

        Invoke-CheckCommand $s "pwd" "/home/guest" 4000 "guest home missing" | Out-Null
        Invoke-CheckCommand $s "whoami" '(?m)^guest\r?$' 4000 "guest whoami failed" | Out-Null
        $m = Start-CheckCommand $s "useradd demo"
        if (-not (Wait-CheckSerial $s "useradd needs root" 4000 $m)) { throw "guest useradd text missing" }
        if ($s.Acc.Substring($m) -match "account added") { throw "guest useradd unexpectedly succeeded" }
        Invoke-CheckCommand $s "ps" '(?m)^1 1 2 ' 4000 "guest ps uid missing" | Out-Null
        $m = Invoke-CheckCommand $s "passwd" "passwd needs root" 4000 "guest passwd text missing"
        if (-not (Wait-CheckSerial $s "val-os#" 4000 $m)) { throw "guest passwd prompt missing" }
        $passwdTail = $s.Acc.Substring($m)
        if ($passwdTail -match '(?m)^1\r?$') { throw "guest passwd printed status code" }
        if ($passwdTail -match "password updated|Account:") { throw "guest passwd unexpectedly succeeded" }
        $m = Start-CheckCommand $s "halt"
        if (-not (Wait-CheckSerial $s "halt needs root" 4000 $m)) { throw "guest halt text missing" }
        $m = Start-CheckCommand $s "reboot"
        if (-not (Wait-CheckSerial $s "reboot needs root" 4000 $m)) { throw "guest reboot text missing" }
        Invoke-CheckCommand $s "chmod 644 /www.txt" "chmod failed" 4000 "guest chmod text missing" | Out-Null
        Invoke-CheckCommand $s "rm /www.txt" "rm failed" 4000 "guest rm text missing" | Out-Null
        Invoke-CheckCommand $s "cat /www.txt" "Val-OS HTTP" 4000 "guest cat failed" | Out-Null
        Invoke-CheckCommand $s "echo hello guest" '(?m)^hello guest\r?$' 4000 "guest echo failed" | Out-Null
        $m = Invoke-CheckCommand $s "cat /var/auth" "login fail" 4000 "auth log lost failed login"
        if (-not (Wait-CheckSerial $s "login ok" 4000 $m)) { throw "auth log lost successful login" }
        Invoke-CheckCommand $s "uname" "Val-OS Wave" 4000 "guest shell died after halt" | Out-Null
        Assert-CheckNoExceptions $s "guest"
    }
}
