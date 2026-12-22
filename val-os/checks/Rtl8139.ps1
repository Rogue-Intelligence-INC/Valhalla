function Invoke-CheckRtl8139 {
    param([hashtable]$Context)

    Invoke-CheckSession -Context $Context -Body {
        param($s)
        Invoke-CheckLogin -Session $s -Label "rtl8139"
        $m = Invoke-CheckCommand $s "hw" "10ec:8139" 4000 "rtl8139 missing from inventory"
        if (-not (Wait-CheckSerial $s "drv 5 bind 3" 4000 $m)) { throw "rtl8139 generic driver was not live" }
        Invoke-CheckCommand $s "net" "167772687" 8000 "rtl8139 network failed" | Out-Null
        Invoke-CheckCommand $s "ping 167772674" '(?m)^0\r?$' 4000 "rtl8139 ping failed" | Out-Null
        Invoke-CheckCommand $s "wifi" "wifi no radio" 4000 "rtl8139 wifi scan missing" | Out-Null
        Invoke-CheckCommand $s "wifi connect" "wifi no radio" 4000 "wifi connect did not report the missing radio" | Out-Null
        Assert-CheckNoExceptions $s "rtl8139"
    }
}
