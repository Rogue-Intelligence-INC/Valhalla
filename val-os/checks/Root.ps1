function Invoke-CheckRoot {
    param([hashtable]$Context)

    Invoke-CheckSession -Context $Context -Body {
        param($s)
        Invoke-CheckLogin -Session $s -User "root" -Password "root" -Label "root"
        Invoke-CheckCommand $s "whoami" '(?m)^root\r?$' 4000 "root whoami failed" | Out-Null
        Invoke-CheckCommand $s "pwd" "/home/root" 4000 "root home missing" | Out-Null
        Invoke-CheckCommand $s "useradd demo" "account added" 4000 "useradd failed" | Out-Null
        Invoke-CheckCommand $s "userdel demo" "account removed" 4000 "userdel failed" | Out-Null

        Invoke-CheckCommand $s "passwd" "Account:" 4000 "root passwd prompt missing" | Out-Null
        $m = Start-CheckCommand $s "guest"
        if (-not (Wait-CheckSerial $s "New password:" 4000 $m)) { throw "root new password prompt missing" }
        $m = Start-CheckCommand $s "guest"
        if (-not (Wait-CheckSerial $s "password updated" 4000 $m)) { throw "root passwd failed" }
        if (-not (Wait-CheckSerial $s "val-os#" 4000 $m)) { throw "root passwd prompt missing" }
        $passwdTail = $s.Acc.Substring($m)
        if ($passwdTail -match '(?m)^0\r?$') { throw "root passwd printed status code" }
        if ($passwdTail -match "New password:\s*guest") { throw "root new password echoed on serial" }
        if ($passwdTail -match "Invalid credentials|needs root") { throw "root passwd was rejected" }
        Assert-CheckNoExceptions $s "root"
    }
}
