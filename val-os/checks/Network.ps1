function Invoke-CheckNetwork {
    param([hashtable]$Context)

    Invoke-CheckSession -Context $Context -Body {
        param($s)
        Invoke-CheckLogin -Session $s -Label "network"

        Invoke-CheckCommand $s "dns example.com" "val-os#" 5000 "dns failed" | Out-Null
        $m = Invoke-CheckCommand $s "net" "167772687" 5000 "net failed"
        if (-not (Wait-CheckSerial $s '(?m)^1\r?$' 4000 $m)) { throw "net link flag missing" }
        Invoke-CheckCommand $s "vol" '(?m)^aux\r?$' 4000 "second volume missing" | Out-Null
        Invoke-CheckCommand $s "cat /aux/www.txt" "Val-OS HTTP" 4000 "second volume cat failed" | Out-Null
        Invoke-CheckCommand $s "echo aux-ok > /aux/w.txt" "val-os#" 4000 "second volume write failed" | Out-Null
        Invoke-CheckCommand $s "cat /aux/w.txt" "aux-ok" 4000 "second volume write did not stick" | Out-Null
        Invoke-CheckCommand $s "cat /www.txt" "Val-OS HTTP" 4000 "boot volume cat failed after volume read" | Out-Null
        $m = Invoke-CheckCommand $s "ping 167772674" '(?m)^0\r?$' 4000 "ping failed"
        if (-not (Wait-CheckSerial $s "val-os#" 4000 $m)) { throw "ping prompt missing" }
        Invoke-CheckCommand $s "usb" "val-os#" 4000 "usb failed" | Out-Null
        $m = Invoke-CheckCommand $s "hw" "00:03.00" 4000 "hw inventory missing e1000"
        if (-not (Wait-CheckSerial $s "drv " 4000 $m)) { throw "hw inventory missing driver bind" }

        $m = Invoke-CheckCommand $s "drivers" "adapt bound" 25000 "unknown device driver compile missing"
        if (-not (Wait-CheckSerial $s "val-os#" 8000 $m)) { throw "drivers adapt failed" }
        $drvTail = $s.Acc.Substring($m)
        if ($drvTail -notmatch "adapt compiled [1-9]") { throw "adapted driver was not compiled" }
        if ($drvTail -notmatch "adapt bound [1-9]") { throw "adapted driver did not bind" }
        if ($drvTail -notmatch "gate pass") { throw "driver rematch gate did not pass" }
        if ($drvTail -notmatch '(?m)^0\r?$') { throw "drivers still reported an unbound unknown device" }
        if ($drvTail -notmatch '(?m)^[1-9]\d*\r?$') { throw "drivers reported no devices" }

        $m = Invoke-CheckCommand $s "hw" "0200 drv 5 bind 3 opt" 4000 "drivers dropped the live network bind"
        if (-not (Wait-CheckSerial $s "0c03 drv 4 bind 3 opt" 4000 $m)) { throw "drivers dropped the live usb bind" }
        if (-not (Wait-CheckSerial $s "1234:11e8" 4000 $m)) { throw "adapted edu device missing" }
        if (-not (Wait-CheckSerial $s "drv 15 bind 3 loc" 4000 $m)) { throw "compiled driver did not stay live" }
        $m = Invoke-CheckCommand $s "gate" "small pass" 4000 "small loop gate did not pass"
        if (-not (Wait-CheckSerial $s "large pass" 4000 $m)) { throw "large loop gate did not pass" }

        $m = Invoke-CheckCommand $s "settings" "mode " 4000 "settings missing mode"
        if (-not (Wait-CheckSerial $s "limit " 4000 $m)) { throw "settings missing limit" }
        if (-not (Wait-CheckSerial $s "wifi " 4000 $m)) { throw "settings missing wifi" }
        $m = Invoke-CheckCommand $s "settings min" "mode 1" 6000 "settings min mode failed"
        if (-not (Wait-CheckSerial $s "limit 55" 4000 $m)) { throw "settings min limit failed" }
        $m = Invoke-CheckCommand $s "settings full" "mode 3" 6000 "settings full mode failed"
        if (-not (Wait-CheckSerial $s "limit 90" 4000 $m)) { throw "settings full limit failed" }
        Invoke-CheckCommand $s "settings limit 72" '(?m)^limit 72[ \t]*\r?$' 6000 "settings limit failed" | Out-Null
        $m = Invoke-CheckCommand $s "settings bal" "mode 2" 6000 "settings balance mode failed"
        if (-not (Wait-CheckSerial $s "limit 70" 4000 $m)) { throw "settings balance limit failed" }
        $m = Invoke-CheckCommand $s "wifi" "wifi no radio" 4000 "wifi scan missing"
        if (-not (Wait-CheckSerial $s '(?m)^0\r?$' 4000 $m)) { throw "wifi radio count missing" }
        Invoke-CheckCommand $s "wifi connect" "wifi no radio" 4000 "wifi connect did not report the missing radio" | Out-Null
        $m = Start-CheckCommand $s "bt"
        if (-not (Wait-CheckSerial $s "bt no radio" 4000 $m)) { throw "bluetooth scan missing" }
        if (-not (Wait-CheckSerial $s "val-os#" 4000 $m)) { throw "bluetooth prompt missing" }
        $btTail = $s.Acc.Substring($m)
        if ($btTail -match "unknown command") { throw "bluetooth command was not accepted" }

        Invoke-CheckCommand $s "cp /adapt/d4660_4584.wave /adapt/keep.wave" "val-os#" 4000 "driver source copy failed" | Out-Null
        Invoke-CheckCommand $s "echo broken > /adapt/d4660_4584.wave" "val-os#" 4000 "bad driver write failed" | Out-Null
        $m = Invoke-CheckCommand $s "drivers" "gate hold" 25000 "bad driver optimization was released"
        if (-not (Wait-CheckSerial $s "val-os#" 8000 $m)) { throw "drivers after bad driver failed" }
        Invoke-CheckCommand $s "hw" "drv 15 bind 3 loc" 4000 "bad driver dropped the previous live bind" | Out-Null
        Invoke-CheckCommand $s "cp /adapt/keep.wave /adapt/d4660_4584.wave" "val-os#" 4000 "driver source restore failed" | Out-Null
        $m = Invoke-CheckCommand $s "drivers" "gate pass" 25000 "restored driver gate did not pass"
        if (-not (Wait-CheckSerial $s "val-os#" 8000 $m)) { throw "drivers after restore failed" }
        Assert-CheckNoExceptions $s "network"
    }
}
