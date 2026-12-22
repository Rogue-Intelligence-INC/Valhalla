function Invoke-CheckFs {
    param([hashtable]$Context)

    Invoke-CheckSession -Context $Context -Body {
        param($s)
        Invoke-CheckLogin -Session $s -Label "fs"

        Invoke-CheckCommand $s "search hello.wave" "/hello.wave" 4000 "search failed" | Out-Null
        Invoke-CheckCommand $s "search /www.txt" "/www.txt" 4000 "document search failed" | Out-Null
        Invoke-CheckCommand $s "cat /www.txt" "Val-OS HTTP" 4000 "document cat failed" | Out-Null
        Invoke-CheckCommand $s "search gates" "/gates" 4000 "search missing gates" | Out-Null
        Invoke-CheckCommand $s "cd /gates" "val-os#" 4000 "cd gates failed" | Out-Null
        Invoke-CheckCommand $s "cd .." "val-os#" 4000 "cd parent failed" | Out-Null
        Invoke-CheckCommand $s "pwd" '(?m)^/\r?$' 4000 "cd .. did not return to root" | Out-Null
        Invoke-CheckCommand $s "rm /gates" "rm failed" 4000 "non-empty directory was removed" | Out-Null
        Invoke-CheckCommand $s "search /gates/hello.wave" '(?m)^/gates/hello\.wave\r?$' 4000 "gates search missing after refused rm" | Out-Null
        Invoke-CheckCommand $s "cat /var/auth" "login ok" 4000 "auth log missing" | Out-Null
        Invoke-CheckCommand $s "cat /var/crash" "no crash" 4000 "crash log missing" | Out-Null
        Invoke-CheckCommand $s "organize" "val-os#" 8000 "organize prompt missing" | Out-Null

        Invoke-CheckCommand $s "head /www.txt" "Val-OS HTTP" 4000 "head failed" | Out-Null
        Invoke-CheckCommand $s "grep HTTP /www.txt" "Val-OS HTTP" 4000 "grep failed" | Out-Null
        Invoke-CheckCommand $s "find hello.wave" "/hello.wave" 4000 "find failed" | Out-Null
        Invoke-CheckCommand $s "wc /www.txt" "val-os#" 4000 "wc failed" | Out-Null
        Invoke-CheckCommand $s "du /www.txt" "val-os#" 4000 "du failed" | Out-Null
        Invoke-CheckCommand $s "basename /gates/hello.wave" '(?m)^hello\.wave\r?$' 4000 "basename failed" | Out-Null
        Invoke-CheckCommand $s "dirname /gates/hello.wave" '(?m)^/gates\r?$' 4000 "dirname failed" | Out-Null
        Invoke-CheckCommand $s "cut 1 6 /www.txt" "Val-OS" 4000 "cut failed" | Out-Null
        Invoke-CheckCommand $s "tr V X /www.txt" "Xal-OS HTTP" 4000 "tr failed" | Out-Null
        Invoke-CheckCommand $s "sort /www.txt" "Val-OS HTTP" 4000 "sort failed" | Out-Null
        Invoke-CheckCommand $s "uniq /www.txt" "Val-OS HTTP" 4000 "uniq failed" | Out-Null
        Invoke-CheckCommand $s "more /www.txt" "Val-OS HTTP" 4000 "more failed" | Out-Null
        Invoke-CheckCommand $s "hexdump /www.txt" "56 61 6c" 4000 "hexdump failed" | Out-Null
        Invoke-CheckCommand $s "diff /www.txt /www.txt" "same" 4000 "diff failed" | Out-Null
        Invoke-CheckCommand $s "echo tee-ok | tee /tee.txt" '(?m)^tee-ok\r?$' 4000 "tee failed" | Out-Null
        Invoke-CheckCommand $s "cat /tee.txt" "tee-ok" 4000 "tee file missing" | Out-Null
        Invoke-CheckCommand $s "mkdir /emptyd" "val-os#" 4000 "mkdir empty dir failed" | Out-Null
        $m = Invoke-CheckCommand $s "rm /emptyd" "val-os#" 4000 "empty dir rm failed"
        $rmTail = $s.Acc.Substring($m)
        if ($rmTail -match "rm failed") { throw "empty directory was not removed" }
        Invoke-CheckCommand $s "echo reclaim > /reclaim.txt" "val-os#" 4000 "reclaim write failed" | Out-Null
        Invoke-CheckCommand $s "rm /reclaim.txt" "val-os#" 4000 "reclaim rm failed" | Out-Null
        Invoke-CheckCommand $s "gc" '(?m)^[1-9]\d*\r?$' 6000 "gc did not reclaim tombstones" | Out-Null
        Invoke-CheckCommand $s "jobs" "no jobs" 4000 "jobs listing missing" | Out-Null
        Assert-CheckNoExceptions $s "fs"
    }
}
