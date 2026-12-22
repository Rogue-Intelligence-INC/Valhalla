function Invoke-CheckAhci {
    param([hashtable]$Context)

    Invoke-CheckSession -Context $Context -Body {
        param($s)
        if (-not (Wait-CheckSerial $s "Disk ahci" 25000 0)) { throw "ahci disk backend missing" }
        if (-not (Wait-CheckSerial $s "Username:" 25000 0)) { throw "ahci login prompt missing" }
        Invoke-CheckLogin -Session $s -Label "ahci" -PromptVisible
        Invoke-CheckCommand $s "cat /persist.txt" "persist-ok" 4000 "ahci persist file missing" | Out-Null
        Invoke-CheckCommand $s "fsck" "fsck clean" 8000 "ahci fsck failed" | Out-Null
        Invoke-CheckCommand $s "uname" "Val-OS Wave" 4000 "ahci uname failed" | Out-Null
        Assert-CheckNoExceptions $s "ahci"
    }
}
