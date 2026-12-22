function Invoke-CheckProcess {
    param([hashtable]$Context)

    Invoke-CheckSession -Context $Context -Body {
        param($s)
        Invoke-CheckLogin -Session $s -Label "process"

        $m = Invoke-CheckCommand $s "run /hello.wave" "Hello from Wave!" 6000 "run failed"
        if (-not (Wait-CheckSerial $s "val-os#" 4000 $m)) { throw "shell prompt after run missing" }
        Invoke-CheckCommand $s "whoami" '(?m)^val\r?$' 4000 "whoami failed" | Out-Null
        $m = Invoke-CheckCommand $s "id" "uid 1" 4000 "id uid missing"
        if (-not (Wait-CheckSerial $s "gid 1" 4000 $m)) { throw "id gid missing" }
        Invoke-CheckCommand $s "groups" "val:1:val" 4000 "group file missing" | Out-Null
        Invoke-CheckCommand $s "fsck" "fsck clean" 8000 "fsck failed" | Out-Null

        Invoke-CheckCommand $s "mkdir /grow" "val-os#" 4000 "grow dir failed" | Out-Null
        foreach ($name in @("a", "b", "c", "d", "e", "f", "g", "h")) {
            Invoke-CheckCommand $s ("echo grow > /grow/" + $name) "val-os#" 4000 "grow file failed" | Out-Null
        }
        Invoke-CheckCommand $s "cat /grow/h" '(?m)^grow\r?$' 4000 "grown container missing" | Out-Null
        Invoke-CheckCommand $s "fsck" "fsck clean" 8000 "fsck after container growth failed" | Out-Null
        Invoke-CheckCommand $s "store" "val-os#" 6000 "store after growth failed" | Out-Null
        $m = Invoke-CheckCommand $s "stat /hello.wave" "size " 4000 "stat size missing"
        if (-not (Wait-CheckSerial $s "time " 4000 $m)) { throw "stat time missing" }
        Invoke-CheckCommand $s "compile /gates/netid.wave /netid.wave" "val-os#" 8000 "netid compile failed" | Out-Null
        Invoke-CheckCommand $s "run /netid.wave" "167772687" 6000 "user network interface failed" | Out-Null
        $m = Invoke-CheckCommand $s "ps" "PID STATE" 4000 "ps failed"
        if (-not (Wait-CheckSerial $s '(?m)^1 1 \d+ [0-3]' 4000 $m)) { throw "ps fields missing" }
        if (-not (Wait-CheckSerial $s "val-os#" 4000 $m)) { throw "ps prompt missing" }
        Invoke-CheckCommand $s "fate" '(?m)^[0-3]\r?$' 4000 "fate pool missing" | Out-Null

        # These files are intentional persist fixtures for the later reboot and
        # AHCI/NVMe phases; do not move them into an isolated module.
        $long = "/" + ("p" * 108)
        Invoke-CheckCommand $s ("echo long-ok > " + $long) "val-os#" 4000 "long path write failed" | Out-Null
        Invoke-CheckCommand $s ("cat " + $long) "long-ok" 4000 "long path cat failed" | Out-Null
        Invoke-CheckCommand $s "cat /gates/span.txt" "span-end" 6000 "windowed cat missed the file tail" | Out-Null
        Assert-CheckNoExceptions $s "process"
    }
}
