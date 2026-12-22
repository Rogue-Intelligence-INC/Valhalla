function Invoke-CheckNvme {
    param([hashtable]$Context)

    Invoke-CheckSession -Context $Context -Body {
        param($s)
        if (-not (Wait-CheckSerial $s "Disk nvme" 25000 0)) { throw "nvme disk backend missing" }
        if (-not (Wait-CheckSerial $s "Username:" 25000 0)) { throw "nvme login prompt missing" }
        Invoke-CheckLogin -Session $s -Label "nvme" -PromptVisible
        Invoke-CheckCommand $s "cat /persist.txt" "persist-ok" 4000 "nvme persist file missing" | Out-Null
        Invoke-CheckCommand $s "fsck" "fsck clean" 8000 "nvme fsck failed" | Out-Null
        Invoke-CheckCommand $s "uname" "Val-OS Wave" 4000 "nvme uname failed" | Out-Null
        Assert-CheckNoExceptions $s "nvme"
    }
}
