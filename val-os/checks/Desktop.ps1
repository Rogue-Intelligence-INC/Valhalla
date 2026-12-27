function Invoke-CheckDesktop {
    param([hashtable]$Context)

    Invoke-CheckSession -Context $Context -Body {
        param($s)
        Invoke-CheckLogin -Session $s -Label "desktop"

        $m = Start-CheckCommand $s "desktop"
        Drain-CheckSerial $s 1600
        $m = Start-CheckRaw $s "f"
        if (-not (Wait-CheckSerial $s "desk search" 4000 $m)) { throw "desktop file search missing" }
        $m = Start-CheckCommand $s "hello.wave"
        if (-not (Wait-CheckSerial $s "/hello.wave" 15000 $m)) { throw "desktop file search found no entries" }
        $m = Start-CheckRaw $s "n"
        Drain-CheckSerial $s 200
        $m = Start-CheckCommand $s "desk-note"
        if (-not (Wait-CheckSerial $s "desk note" 15000 $m)) { throw "desktop notepad did not save" }
        $m = Start-CheckRaw $s "q"
        if (-not (Wait-CheckSerial $s "val-os#" 8000 $m)) { throw "desktop did not return to shell" }

        Invoke-CheckCommand $s "cat /home/val/note.txt" "desk-note" 4000 "notepad text missing from home" | Out-Null
        $m = Invoke-CheckCommand $s "uname" "Val-OS Wave" 4000 "shell dead after desktop"
        if (-not (Wait-CheckSerial $s "val-os#" 4000 $m)) { throw "shell prompt missing after desktop" }
        Assert-CheckNoExceptions $s "desktop"
    }
}
