function Invoke-CheckPersist {
    param([hashtable]$Context)

    Invoke-CheckSession -Context $Context -Body {
        param($s)
        Invoke-CheckLogin -Session $s -Label "persist"
        Invoke-CheckCommand $s "cat /persist.txt" "persist-ok" 4000 "persist file missing after reboot" | Out-Null
        Invoke-CheckCommand $s "cat /grow/h" '(?m)^grow\r?$' 4000 "grown container missing after reboot" | Out-Null
        $long = "/" + ("p" * 108)
        Invoke-CheckCommand $s ("cat " + $long) "long-ok" 4000 "long path missing after reboot" | Out-Null
        Invoke-CheckCommand $s "cat /gates/span.txt" "span-end" 6000 "windowed file missing after reboot" | Out-Null
        Invoke-CheckCommand $s "fsck" "fsck clean" 8000 "fsck after reboot failed" | Out-Null
        Assert-CheckNoExceptions $s "persist"
    }
}
