function Invoke-CheckHttp {
    param([hashtable]$Context)

    Invoke-CheckSession -Context $Context -Body {
        param($s)
        Invoke-CheckLogin -Session $s -Label "http"

        $http = New-CheckHttpListener
        $client = $null
        try {
            $m = Start-CheckCommand $s "http 10.0.2.2 / $($http.Port)"
            $client = Accept-CheckHttpClient $http 20000
            $request = Read-CheckHttpRequest $client
            Write-CheckHttpResponse $client "Val HTTP host`n"
            $client.Close()
            $client = $null
            if (-not (Wait-CheckSerial $s "Val HTTP host" 6000 $m)) { throw "http client failed" }
            if (-not (Wait-CheckSerial $s "val-os#" 4000 $m)) { throw "http prompt missing" }
        } finally {
            if ($null -ne $client) { $client.Close() }
            $http.Listener.Stop()
        }

        $m = Invoke-CheckCommand $s "httpd" "httpd listen" 4000 "httpd listen failed"
        $body = Invoke-CheckHttpGet -Uri "http://127.0.0.1:$($s.HostHttpPort)/" -TimeoutSec 6
        if ($body -notmatch "Val-OS HTTP") { throw "httpd body mismatch: $body" }
        if (-not (Wait-CheckSerial $s "httpd done" 4000 $m)) { throw "httpd did not finish" }
        if (-not (Wait-CheckSerial $s "val-os#" 4000 $m)) { throw "httpd prompt missing" }

        $http = New-CheckHttpListener
        $client = $null
        try {
            $m = Start-CheckCommand $s "web 10.0.2.2 / $($http.Port)"
            $client = Accept-CheckHttpClient $http 20000
            $request = Read-CheckHttpRequest $client
            Write-CheckHttpResponse $client "<html><body><h1>Val Web</h1><p>Hello rendered browser</p></body></html>`n" "text/html"
            $client.Close()
            $client = $null
            if (-not (Wait-CheckSerial $s "web done" 20000 $m)) { throw "browser fetch missing" }
            if (-not (Wait-CheckSerial $s "Hello rendered browser" 6000 $m)) { throw "browser text missing" }
            Invoke-CheckRaw $s "q" "web close" 6000 "browser close missing" | Out-Null
            Invoke-CheckRaw $s "q" "val-os#" 8000 "browser did not return to shell" | Out-Null
        } finally {
            if ($null -ne $client) { $client.Close() }
            $http.Listener.Stop()
        }
        Assert-CheckNoExceptions $s "http"
    }
}
