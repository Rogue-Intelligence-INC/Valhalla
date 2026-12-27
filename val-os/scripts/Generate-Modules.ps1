param([string]$Root = (Split-Path -Parent $PSScriptRoot))

$ErrorActionPreference = "Stop"
$specs = @(Get-ChildItem -LiteralPath (Join-Path $Root "val/module_specs") -Filter "*.json" |
    Sort-Object Name | ForEach-Object { Get-Content -LiteralPath $_.FullName -Raw | ConvertFrom-Json })
$ids = @{}
$names = @{}
$lines = [System.Collections.Generic.List[string]]::new()
$lines.Add("# Generated from val/module_specs/*.json. Do not edit by hand.")
$lines.Add("use val/module_contract")
foreach ($s in $specs) {
    if ($s.name -notmatch '^[a-z][a-z0-9_]{0,22}$' -or $s.source -notmatch '^[a-z][a-z0-9_]*$' -or
        [int]$s.id -lt 12 -or [int]$s.id -gt 100000 -or
        [int]$s.kind -lt 1 -or [int]$s.kind -gt 9 -or [int]$s.caps -lt 0 -or
        [int]$s.available -notin @(0,1) -or
        (([int]$s.available -eq 0) -ne ([int]$s.caps -eq 0)) -or
        $ids.ContainsKey([int]$s.id) -or $names.ContainsKey([string]$s.name)) {
        throw "Invalid or duplicate module identity: $($s.name) id=$($s.id)"
    }
    $ids[[int]$s.id] = $true
    $names[[string]$s.name] = $true
    $src = Join-Path $Root "val/$($s.source).wave"
    if (-not (Test-Path -LiteralPath $src)) { throw "Module source missing: $src" }
    if ([int]$s.available -eq 1 -and ($s.entry -notmatch '^[a-z][a-z0-9_]*$' -or
        (Get-Content -LiteralPath $src -Raw) -notmatch "fn $([regex]::Escape($s.entry)) ")) {
        throw "Module entry missing: $($s.entry) in $src"
    }
    if ($s.register -and ((Get-Content -LiteralPath $src -Raw) -notmatch "fn $([regex]::Escape($s.register)) ")) {
        throw "Module registration function missing: $($s.register) in $src"
    }
    $ops = @($s.ops)
    $opNames = @{}
    $opNums = @{}
    foreach ($op in $ops) {
        if ($op.name -notmatch '^[a-z][a-z0-9_]{0,22}$' -or [int]$op.code -lt 0 -or
            [int]$op.code -gt 255 -or [int]$op.right -lt 0 -or [int]$op.right -gt 9 -or
            $opNames.ContainsKey([string]$op.name) -or $opNums.ContainsKey([int]$op.code)) {
            throw "Invalid or duplicate operation in module $($s.name)"
        }
        $opNames[[string]$op.name] = $true
        $opNums[[int]$op.code] = $true
    }
    if ([int]$s.available -eq 1) { $lines.Add("use val/$($s.source)") }
}
if ($specs.Count -gt 32) { throw "Module catalog exceeds bounded resident catalog" }
$lines.Add("")
$lines.Add("fn mods_gen_init {")
foreach ($s in $specs) {
    $lines.Add("    mods_reg(`"$($s.name)`", $($s.id), $($s.kind), $($s.caps))")
    if ([int]$s.available -eq 1 -and $s.register) { $lines.Add("    $($s.register)()") }
}
$lines.Add("    -> 1")
$lines.Add("}")
$lines.Add("")
$lines.Add("fn mods_gen_dispatch name op a b dst cap {")
foreach ($s in $specs) {
    $lines.Add("    when mods_match(name, `"$($s.name)`") == 1 {")
    foreach ($op in @($s.ops)) {
        $lines.Add("        when mods_match(op, `"$($op.name)`") == 1 {")
        if ([int]$s.available -eq 0) { $lines.Add("            -> 0 - 2") }
        else {
            if ([int]$op.right -gt 0) {
                $lines.Add("            ? mc_allow($($op.right)) == 0 -> 0 - 3")
            }
            $lines.Add("            -> $($s.entry)($($op.code), a, b, dst, cap)")
        }
        $lines.Add("        }")
    }
    $lines.Add("        -> 0 - 4")
    $lines.Add("    }")
}
$lines.Add("    -> 0 - 1")
$lines.Add("}")
$target = Join-Path $Root "val/mods_generated.wave"
[System.IO.File]::WriteAllText($target, (($lines -join "`n") + "`n"), [System.Text.UTF8Encoding]::new($false))
Write-Output "Generated $target ($($specs.Count) modules)"
