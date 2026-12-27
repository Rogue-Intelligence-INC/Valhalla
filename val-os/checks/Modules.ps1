function Invoke-CheckModules {
    param([hashtable]$Context)

    Invoke-CheckSession -Context $Context -Body {
        param($s)
        Invoke-CheckLogin -Session $s -Label "modules"
        Invoke-CheckCommand $s "mods" "power id=30 kind=3" 8000 "Power descriptor missing" | Out-Null
        Invoke-CheckCommand $s "mods" "update id=37 kind=3 state=" 8000 "Update live descriptor missing" | Out-Null
        Invoke-CheckCommand $s "mod power status" '(?m)^1\r?$' 8000 "Power status failed" | Out-Null
        Invoke-CheckCommand $s "time" '(?m)^[0-9]+\r?$' 8000 "Time alias failed" | Out-Null
        Invoke-CheckCommand $s "mod font status" '(?m)^0\r?$' 8000 "Font status failed" | Out-Null
        Invoke-CheckCommand $s "mod clip set sample" '(?m)^6\r?$' 8000 "Clipboard set failed" | Out-Null
        Invoke-CheckCommand $s "mod clip get" '(?m)^sample\r?$' 8000 "Clipboard get failed" | Out-Null
        Invoke-CheckCommand $s "mod ime put a" '(?m)^1\r?$' 8000 "IME composition failed" | Out-Null
        Invoke-CheckCommand $s "mod ime commit" '(?m)^a\r?$' 8000 "IME commit failed" | Out-Null
        Invoke-CheckCommand $s "mod power halt" "module permission denied" 8000 "Power was not denied to non-root" | Out-Null
        Invoke-CheckCommand $s "mod time set 1700000000" "module permission denied" 8000 "Time setting was not denied to non-root" | Out-Null
        Invoke-CheckCommand $s "mod update apply" "module permission denied" 8000 "Update apply was not denied to non-root" | Out-Null
        Invoke-CheckCommand $s "mod cred put foo" "module permission denied" 8000 "Credential put was not denied to non-root" | Out-Null
        Invoke-CheckCommand $s "whoami" '(?m)^val\r?$' 4000 "Shell did not survive denied module calls" | Out-Null
        $m = Start-CheckCommand $s "exit"
        if (-not (Wait-CheckSerial $s "Username:" 10000 $m)) { throw "logout did not return to login" }
        Invoke-CheckLogin -Session $s -Label "modules re-login" -PromptVisible
        Invoke-CheckCommand $s "mod clip status" '(?m)^0\r?$' 8000 "Clipboard leaked across sessions" | Out-Null
        Assert-CheckNoExceptions $s "modules"
    }
}
