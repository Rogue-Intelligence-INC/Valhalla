# Standalone QEMU check. No registration in the full suite. Never rebuilds
# the developer image. Both arms use identical fixtures and stock permission gates.
param(
    [string]$QemuPath = 'C:\Program Files\qemu\qemu-system-x86_64.exe',
    [string]$WaveCompiler = (Join-Path $PSScriptRoot '..\..\..\wave-stage0\wave0.exe')
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'Harness.ps1')
$root = (Resolve-Path "$PSScriptRoot/..").Path
$compiler = (Resolve-Path $WaveCompiler).Path
$dest = Join-Path $root ('out/module-signals-' + (Get-Date -Format yyyyMMdd-HHmmss))
$null = New-Item -ItemType Directory -Path $dest
$utf = [Text.UTF8Encoding]::new($false)
$fixture = [IO.File]::ReadAllText("$PSScriptRoot/ModuleSignals.wave")
$failures = @()
Write-Output $dest
foreach ($arm in 'Fate','Control') {
    $work = Join-Path $dest $arm
    $null = New-Item -ItemType Directory -Path $work
    Push-Location $work
    try {
        foreach ($item in 'bare','val','gates','tools','scripts','build.ps1','wavec.wave') {
            Copy-Item -LiteralPath "$root/$item" -Destination $work -Recurse
        }
        $shell = "$work/val/shell.wave"
        $src = [IO.File]::ReadAllText($shell)
        $needle = '    when cmd_is("mods") {'
        if ($src.Split([string[]]@($needle),[StringSplitOptions]::None).Count -ne 2) {throw 'Unexpected shell entry'}
        $src = $src.Replace('fn dispatch {',$fixture + [Environment]::NewLine + 'fn dispatch {')
        $src = $src.Replace($needle,'    when cmd_is("probe_signals") { probe_run()' + [Environment]::NewLine + '        took = 1 }' + [Environment]::NewLine + $needle)
        [IO.File]::WriteAllText($shell,$src,$utf)
        if ($arm -eq 'Control') {
            # Ablate just the equation. Both histories, times, checks, counters
            # and ordinary demand/idle updates remain active. Zero = EQ_UNKNOWN.
            $registry = "$work/val/fate_registry.wave"
            $src = [IO.File]::ReadAllText($registry)
            $call = 'eq_classify_seq(abi_data() + axis, count)'
            if ($src.Split([string[]]@($call),[StringSplitOptions]::None).Count -ne 2) {throw 'Unexpected classifier entry'}
            [IO.File]::WriteAllText($registry,$src.Replace($call,'0'),$utf)
        }
        & ./build.ps1 -WaveCompiler $compiler
        $ctx = @{Name="signals-$arm"; WorkDir=$work; InputImage="$work/out/valos.img";
            InputAuxImage=$null; OutputImage=$null; OutputAuxImage=$null; Session=$null;
            QemuPath=$QemuPath; Options=@{}}
        Invoke-CheckSession -Context $ctx -Body {
            param($s)
            try {
                Invoke-CheckLogin -Session $s -Label $arm
                $mark = Start-CheckCommand $s 'probe_signals'
                if (!(Wait-CheckSerial $s 'val-os#' 120000 $mark)) {throw 'Probe timed out'}
                $log = $s.Acc.Substring($mark)
                if ($log -notmatch '(?m)^PROBE_END 0\r?$') {throw 'Guest probe failed'}
                Assert-CheckNoExceptions $s $arm
            } finally {
                [IO.File]::WriteAllText("$dest/$arm.txt",$s.Acc,$utf)
            }
        } | ForEach-Object { if ($_.Length -lt 120) {Write-Output $_} }
        $rows = @(Get-Content "$dest/$arm.txt" | Where-Object {$_ -match '^OBS '} |
            ForEach-Object {$_ -replace '^OBS ',''} |
            ConvertFrom-Csv -Delimiter ' ' -Header Phase,Step,Bytes,Epoch,Calls,Incoming,Outgoing,Shape,TimeSamples,TimeShape,Budget,RefShape,RefBudget,Deff)
        $batches = @(Get-Content "$dest/$arm.txt" | Where-Object {$_ -match '^BATCH '} |
            ForEach-Object {$_ -replace '^BATCH ',''} |
            ConvertFrom-Csv -Delimiter ' ' -Header Batch,Calls,Bytes,Ticks,Hz)
        $rows | Export-Csv "$dest/$arm-trace.csv" -NoTypeInformation
        $batches | Export-Csv "$dest/$arm-time.csv" -NoTypeInformation
        if ($rows.Count -ne 73 -or $batches.Count -ne 9) {throw 'Incomplete serial capture'}
        for ($i=1;$i -lt $rows.Count;$i++) {
            $x=$rows[$i]; $prev=$rows[$i-1]; $n=[int]$x.Bytes
            $outputs = if ($n) { $x.Bytes.Length } else {0}
            if (([int]$x.Epoch - [int]$prev.Epoch) -ne 1 -or
                ([int]$x.Calls - [int]$prev.Calls) -ne [int]($n -gt 0) -or
                ([int]$x.Incoming - [int]$prev.Incoming) -ne $n -or
                ([int]$x.Outgoing - [int]$prev.Outgoing) -ne $outputs) {throw "Accounting mismatch at row $i"}
        }
        $rows | Where-Object Step -in '0','12' | Format-Table Phase,Calls,Shape,Budget,TimeSamples,TimeShape,RefBudget
        Write-Output "$arm ticks including warmup: $($batches.Ticks -join ',')"
    } catch {
        $failures += "$arm $($_.Exception.Message)"
        if (Test-Path "$dest/$arm.txt") {Get-Content "$dest/$arm.txt" -Tail 6}
    } finally {
        Pop-Location
    }
}
if ($failures.Count) {throw ($failures -join ' / ')}
