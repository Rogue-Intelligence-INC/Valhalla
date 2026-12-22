function Invoke-CheckBoot {
    param([hashtable]$Context)

    Invoke-CheckSession -Context $Context -Body {
        param($s)

        if (-not (Wait-CheckSerial $s "Username:" 45000 0)) { throw "login prompt missing" }
        if ($s.Acc -match "EXC ") { throw "kernel exception during boot" }
        if ($s.Acc -notmatch "1234:11e8") { throw "unknown edu device missing from boot scan" }
        if ($s.Acc -notmatch "UNK ") { throw "unknown device self-detect missing" }
        if ($s.Acc -notmatch "PORT ") { throw "port scan missing" }
        if ($s.Acc -notmatch "ID known ") { throw "device identify missing" }
        if ($s.Acc -notmatch "OPT [1-9]") { throw "official driver optimize missing" }
        if ($s.Acc -notmatch "LOC [1-9]") { throw "local driver missing" }
        if ($s.Acc -notmatch "adapt bound [1-9]") { throw "boot did not bind a generated driver" }
        if ($s.Acc -notmatch "drv 15 bind 3 loc") { throw "boot inventory missing generated driver bind" }
        if ($s.Acc -notmatch "drv 5 bind 3 opt") { throw "official network driver was not optimized" }
        if ($s.Acc -notmatch "\[Fate\] disk ") { throw "fate boot medium missing" }
        if ($s.Acc -notmatch "\[Fate\] (first boot|memory restore|hardware changed)") { throw "fate boot decision missing" }
        if ($s.Acc -notmatch "\[Fate\] gate pass") { throw "boot optimization gate did not pass" }
        if ($s.Acc -notmatch "\[Fate\] tile pools 4") { throw "tile pool count was overwritten" }
        if ($s.Acc -notmatch "IDT ready") { throw "IDT not ready" }
        if ($s.Acc -notmatch "Val jump Wave") { throw "Wave payload did not start" }

        Invoke-CheckLogin -Session $s -Label "boot" -PromptVisible
        $m = Invoke-CheckCommand $s "gpu" "layer ok" 20000 "fate display layer self-test failed"
        if (-not (Wait-CheckSerial $s "rend ok" 8000 $m)) { throw "renderer self-test failed" }
        if (-not (Wait-CheckSerial $s "val-os#" 8000 $m)) { throw "shell prompt missing after gpu" }
        Invoke-CheckCommand $s "pwd" "/home/val" 4000 "home directory missing" | Out-Null
        Invoke-CheckCommand $s "uname" "Val-OS Wave" 4000 "uname failed" | Out-Null
    }
}
