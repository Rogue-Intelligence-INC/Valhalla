param(
    [Alias("Modules")]
    [string[]]$Module = @(),
    [switch]$ListModules,
    [switch]$SkipBuild,
    [switch]$NoDependencies,
    [switch]$KeepWork,
    [string]$BaseImage = (Join-Path $PSScriptRoot "out/valos.img"),
    [string]$QemuPath = "C:\Program Files\qemu\qemu-system-x86_64.exe"
)

$ErrorActionPreference = "Stop"
$Root = $PSScriptRoot
$ChecksDir = Join-Path $Root "checks"
. (Join-Path $ChecksDir "Harness.ps1")

# Registry order is also the default full-suite order. StateFrom identifies the
# image that a phase must receive; independent phases deliberately use BaseImage.
$registry = @(
    @{
        Name = "boot"; File = "Boot.ps1"; Function = "Invoke-CheckBoot"
        DependsOn = @(); StateFrom = $null; Publish = $true; PublishAux = $true
        Options = @{ IncludeAux = $true; DetailedDevices = $true }
    },
    @{
        Name = "fs"; File = "Fs.ps1"; Function = "Invoke-CheckFs"
        DependsOn = @("boot"); StateFrom = "boot"; Publish = $true; PublishAux = $true
        Options = @{ IncludeAux = $true; DetailedDevices = $true }
    },
    @{
        Name = "network"; File = "Network.ps1"; Function = "Invoke-CheckNetwork"
        DependsOn = @("fs"); StateFrom = "fs"; Publish = $true; PublishAux = $true
        Options = @{ IncludeAux = $true; DetailedDevices = $true }
    },
    @{
        Name = "process"; File = "Process.ps1"; Function = "Invoke-CheckProcess"
        DependsOn = @("network"); StateFrom = "network"; Publish = $true; PublishAux = $true
        Options = @{ IncludeAux = $true; DetailedDevices = $true }
    },
    @{
        Name = "http"; File = "Http.ps1"; Function = "Invoke-CheckHttp"
        DependsOn = @("process"); StateFrom = "process"; Publish = $true; PublishAux = $true
        Options = @{ IncludeAux = $true; DetailedDevices = $true; HttpForward = $true }
    },
    @{
        Name = "desktop"; File = "Desktop.ps1"; Function = "Invoke-CheckDesktop"
        DependsOn = @("http"); StateFrom = "http"; Publish = $true; PublishAux = $true
        Options = @{ IncludeAux = $true; DetailedDevices = $true }
    },
    @{
        Name = "process-session"; File = "ProcessSession.ps1"; Function = "Invoke-CheckProcessSession"
        DependsOn = @("desktop"); StateFrom = "desktop"; Publish = $true; PublishAux = $false
        Options = @{ IncludeAux = $true; DetailedDevices = $true }
    },
    @{
        Name = "persist"; File = "Persist.ps1"; Function = "Invoke-CheckPersist"
        DependsOn = @("process-session"); StateFrom = "process-session"; Publish = $true; PublishAux = $false
        Options = @{}
    },
    @{
        Name = "root"; File = "Root.ps1"; Function = "Invoke-CheckRoot"
        DependsOn = @(); StateFrom = $null; Publish = $false; PublishAux = $false
        Options = @{}
    },
    @{
        Name = "guest"; File = "Guest.ps1"; Function = "Invoke-CheckGuest"
        DependsOn = @(); StateFrom = $null; Publish = $false; PublishAux = $false
        Options = @{}
    },
    @{
        Name = "modules"; File = "Modules.ps1"; Function = "Invoke-CheckModules"
        DependsOn = @(); StateFrom = $null; Publish = $false; PublishAux = $false
        Options = @{ DetailedDevices = $true }
    },
    @{
        Name = "ahci"; File = "Ahci.ps1"; Function = "Invoke-CheckAhci"
        DependsOn = @("persist"); StateFrom = "persist"; Publish = $false; PublishAux = $false
        Options = @{ Disk = "ahci" }
    },
    @{
        Name = "nvme"; File = "Nvme.ps1"; Function = "Invoke-CheckNvme"
        DependsOn = @("persist"); StateFrom = "persist"; Publish = $false; PublishAux = $false
        Options = @{ Disk = "nvme" }
    },
    @{
        Name = "smp"; File = "Smp.ps1"; Function = "Invoke-CheckSmp"
        DependsOn = @(); StateFrom = $null; Publish = $false; PublishAux = $false
        Options = @{ Smp = 4; DualNic = $true }
    },
    @{
        Name = "rtl8139"; File = "Rtl8139.ps1"; Function = "Invoke-CheckRtl8139"
        DependsOn = @(); StateFrom = $null; Publish = $false; PublishAux = $false
        Options = @{ Nic = "rtl8139" }
    },
    @{
        Name = "concurrency"; File = "Concurrency.ps1"; Function = "Invoke-CheckConcurrency"
        DependsOn = @(); StateFrom = $null; Publish = $false; PublishAux = $false
        Options = @{ Smp = 4; Memory = 512 }
    }
)

foreach ($entry in $registry) {
    . (Join-Path $ChecksDir $entry.File)
}

function Resolve-CheckPlan {
    param([array]$Registry, [string[]]$Requested, [switch]$NoDependencies)

    $byName = @{}
    foreach ($entry in $Registry) { $byName[$entry.Name] = $entry }
    if ($Requested.Count -eq 0) {
        if ($NoDependencies) { throw "-NoDependencies requires at least one -Module." }
        return $Registry
    }

    $aliases = @{
        "dual-nic" = "smp"
        "smp-dual-nic" = "smp"
        "login" = "boot"
        "filesystem" = "fs"
    }
    $selected = @{}
    $queue = [System.Collections.Generic.Queue[string]]::new()
    foreach ($requestedName in $Requested) {
        $name = $requestedName.Trim().ToLowerInvariant()
        if ($aliases.ContainsKey($name)) { $name = $aliases[$name] }
        if (-not $byName.ContainsKey($name)) {
            throw "Unknown check module '$requestedName'. Available: $($byName.Keys -join ', ')"
        }
        $queue.Enqueue($name)
    }
    while ($queue.Count -gt 0) {
        $name = $queue.Dequeue()
        if ($selected.ContainsKey($name)) { continue }
        $selected[$name] = $true
        if (-not $NoDependencies) {
            foreach ($dependency in $byName[$name].DependsOn) { $queue.Enqueue($dependency) }
        }
    }
    return @($Registry | Where-Object { $selected.ContainsKey($_.Name) })
}

if ($ListModules) {
    foreach ($entry in $registry) {
        $dependencies = if ($entry.DependsOn.Count -gt 0) { $entry.DependsOn -join ", " } else { "none" }
        $state = if ($entry.StateFrom) { $entry.StateFrom } else { "immutable base" }
        Write-Output ("{0,-16} dependencies: {1}; input: {2}" -f $entry.Name, $dependencies, $state)
    }
    Write-Output "The smp module includes the dual-NIC checks. Selected stateful modules include their dependencies."
    return
}

if (-not [System.IO.Path]::IsPathRooted($BaseImage)) { $BaseImage = Join-Path $Root $BaseImage }
$plan = @(Resolve-CheckPlan $registry $Module -NoDependencies:$NoDependencies)
if (-not (Test-Path -LiteralPath $QemuPath -PathType Leaf)) {
    throw "qemu-system-x86_64 not found: $QemuPath"
}

if (-not $SkipBuild) {
    Push-Location $Root
    try {
        & (Join-Path $Root "build.ps1")
    } finally {
        Pop-Location
    }
}
if (-not (Test-Path -LiteralPath $BaseImage -PathType Leaf)) {
    throw "Base image not found after build: $BaseImage (pass -SkipBuild with an existing image or -BaseImage)"
}

$workRoot = Join-Path ([System.IO.Path]::GetTempPath()) ("valos-check-" + [guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Force -Path $workRoot | Out-Null
$state = @{}
try {
    foreach ($entry in $plan) {
        $moduleDir = Join-Path $workRoot $entry.Name
        New-Item -ItemType Directory -Force -Path $moduleDir | Out-Null
        $inputImage = $BaseImage
        $inputAuxImage = $null
        if ($NoDependencies) {
            # Fast mode is intentionally independent: every selected module starts
            # from the immutable base image and does not run its dependency chain.
            $inputImage = $BaseImage
            if ($entry.Options.IncludeAux) { $inputAuxImage = $BaseImage }
        } elseif ($entry.StateFrom) {
            if (-not $state.ContainsKey($entry.StateFrom)) {
                throw "Module $($entry.Name) requires state from $($entry.StateFrom), but that module did not run"
            }
            $inputImage = $state[$entry.StateFrom].Main
            if ($entry.Options.IncludeAux) {
                if ([string]::IsNullOrEmpty($state[$entry.StateFrom].Aux)) {
                    throw "Module $($entry.Name) requires the auxiliary image from $($entry.StateFrom)"
                }
                $inputAuxImage = $state[$entry.StateFrom].Aux
            }
        } elseif ($entry.Options.IncludeAux) {
            # The auxiliary volume starts as another copy of the immutable base image.
            $inputAuxImage = $BaseImage
        }

        $outputImage = $null
        $outputAuxImage = $null
        if ($entry.Publish) { $outputImage = Join-Path $moduleDir "published-main.img" }
        if ($entry.PublishAux) { $outputAuxImage = Join-Path $moduleDir "published-aux.img" }
        $context = @{
            Name = $entry.Name
            WorkDir = $moduleDir
            QemuPath = $QemuPath
            InputImage = $inputImage
            InputAuxImage = $inputAuxImage
            OutputImage = $outputImage
            OutputAuxImage = $outputAuxImage
            Options = $entry.Options
            Session = $null
        }
        & $entry.Function $context
        if ($entry.Publish) {
            if (-not (Test-Path -LiteralPath $outputImage -PathType Leaf)) {
                throw "Module $($entry.Name) did not publish its image"
            }
            $state[$entry.Name] = @{ Main = $outputImage; Aux = $outputAuxImage }
        }
    }
} finally {
    if ($KeepWork) {
        Write-Host "Check work directory: $workRoot"
    } else {
        Remove-Item -LiteralPath $workRoot -Recurse -Force -ErrorAction SilentlyContinue
    }
}
