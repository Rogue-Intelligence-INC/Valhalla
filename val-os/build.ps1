param([string]$WaveCompiler = (Join-Path $PSScriptRoot "..\..\wave-stage0\wave0.exe"))

$ErrorActionPreference = "Stop"
$wave0 = (Resolve-Path -LiteralPath $WaveCompiler).Path
Set-Location $PSScriptRoot
New-Item -ItemType Directory -Force -Path out | Out-Null
& "$PSScriptRoot/scripts/Generate-Modules.ps1"
& $wave0 val/val.wave -o out/val.wave
if ($LASTEXITCODE -ne 0) { throw "val.wave compile failed" }
& $wave0 gates/hello.wave -o out/hello_run.wave
& $wave0 apps/demo.wave -o out/demo_run.wave
if ($LASTEXITCODE -ne 0) { throw "demo.wave compile failed" }
foreach ($imgmod in @("img_raw", "img_ops", "img_png", "img_jpeg", "aud_wav", "vid_mjpeg", "zip_tool", "text_view", "hex_view", "sys_mon", "gpu_op", "llm_bridge", "gpu_hw", "gpu_4090")) {
    & $wave0 "apps/$imgmod.wave" -o "out/$($imgmod)_run.wave"
    if ($LASTEXITCODE -ne 0) { throw "$imgmod.wave compile failed" }
}
if ($LASTEXITCODE -ne 0) { throw "hello.wave compile failed" }
& $wave0 gates/rule.wave -o out/rule_run.wave
if ($LASTEXITCODE -ne 0) { throw "rule.wave compile failed" }
& $wave0 gates/spin.wave -o out/spin_run.wave
if ($LASTEXITCODE -ne 0) { throw "spin.wave compile failed" }
& $wave0 wavec.wave -o out/wavec_bare.wave
if ($LASTEXITCODE -ne 0) { throw "wavec.wave compile failed" }
& $wave0 val/ksvc.wave -o out/ksvc.wave
if ($LASTEXITCODE -ne 0) { throw "ksvc.wave compile failed" }
& $wave0 val/vfs.wave -o out/vfs.wave
if ($LASTEXITCODE -ne 0) { throw "vfs.wave compile failed" }
& $wave0 val/nsvc.wave -o out/nsvc.wave
if ($LASTEXITCODE -ne 0) { throw "nsvc.wave compile failed" }
& $wave0 val/psvc.wave -o out/psvc.wave
if ($LASTEXITCODE -ne 0) { throw "psvc.wave compile failed" }
foreach ($module in @("kernel_native", "hw_native", "gpu_native", "vfs_native", "gpu_cpu", "gpu_transport", "ksvc_abi", "mmu_core", "cpu_core", "smp_core", "irq_core", "ata_core", "ps2_core", "blk_core", "tile_core", "table_arena", "fate_core", "fd_core", "boot_core", "proc_core", "sys_core")) {
    & $wave0 "val/$module.wave" --static --native-entry $module -o "out/$module.wave"
    if ($LASTEXITCODE -ne 0) { throw "$module.wave native compilation failed" }
}
foreach ($tool in @("touch", "head", "tail", "wc", "grep", "find", "date", "sleep", "df", "du", "sort", "uniq", "cut", "tr", "tee", "more", "diff", "basename", "dirname", "hexdump")) {
    & $wave0 "tools/$tool.wave" -o "out/$tool.wave"
    if ($LASTEXITCODE -ne 0) { throw "$tool.wave compile failed" }
}
# The Wave compiler emits a host-side image writer. Only its output bytes
# enter the guest. The machine library lives alongside the selected seed.
$system = Join-Path (Split-Path -Parent $wave0) "system"
foreach ($unit in "machine.wave","x86.wave","elf_object.wave") {
    Copy-Item -LiteralPath (Join-Path $system $unit) -Destination "out/$unit" -Force -ErrorAction Stop
}
# Allow valkern.bin to grow up to 1 MiB (stage2 supports up to abi_origin - 0x200000 = 2 MiB).
$mwPath = Join-Path $PSScriptRoot "out/machine.wave"
$mwText = [System.IO.File]::ReadAllText($mwPath) -replace '589824','1048576'
[System.IO.File]::WriteAllText($mwPath, $mwText, (New-Object System.Text.UTF8Encoding($false)))
if ($false) {
}
# The existing Wave-in-Wave host emits both packers. The ELF from the
# selected guest compiler supplies an independent address/size cross-check.
$hostCompiler = Join-Path (Split-Path -Parent $wave0) "out/host-bootstrap/frozen-candidate-v1/candidate-final.exe"
& $wave0 val/val.wave --elf -o out/val.elf
if ($LASTEXITCODE -ne 0) { throw "Wave ABI emission failed" }
foreach ($writer in "image","mkimg") {
    & $hostCompiler "bare/$writer.wave" "out/$writer.exe"
    if ($LASTEXITCODE -ne 0) { throw "Wave $writer compilation failed" }
}
& ./out/image.exe
if ($LASTEXITCODE -ne 0) { throw "Wave machine image generation failed" }
& ./out/mkimg.exe out/boot.bin out/stage2.bin out/valkern.bin out/val.wave out/valos.img
if ($LASTEXITCODE -ne 0) { throw "Wave mkimg failed ($LASTEXITCODE)" }
Write-Output ("val.wave " + (Get-Item out/val.wave).Length)
Write-Output ("valkern.bin " + (Get-Item out/valkern.bin).Length)
Write-Output ("valos.img " + (Get-Item out/valos.img).Length)
