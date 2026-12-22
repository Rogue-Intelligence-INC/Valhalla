param([string]$WaveCompiler = (Join-Path $PSScriptRoot "..\..\wave-stage0\wave0.exe"))

$ErrorActionPreference = "Stop"
$wave0 = (Resolve-Path -LiteralPath $WaveCompiler).Path
Set-Location $PSScriptRoot
New-Item -ItemType Directory -Force -Path out | Out-Null
& $wave0 val/val.wave -o out/val.wave
if ($LASTEXITCODE -ne 0) { throw "val.wave compile failed" }
& $wave0 gates/hello.wave -o out/hello_run.wave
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
foreach ($module in @("gpu_cpu", "gpu_transport", "ksvc_abi", "mmu_core", "cpu_core", "smp_core", "irq_core", "ata_core", "ps2_core", "blk_core", "tile_core", "fate_core", "fd_core", "boot_core", "proc_core", "sys_core")) {
    & $wave0 "val/$module.wave" --static --native-entry $module -o "out/$module.wave"
    if ($LASTEXITCODE -ne 0) { throw "$module.wave native compilation failed" }
    $bytes = [IO.File]::ReadAllBytes((Join-Path $PSScriptRoot "out/$module.wave"))
    ".byte 0x$([BitConverter]::ToString($bytes).Replace('-', ',0x'))" |
        Set-Content -Encoding ascii "out/$module.inc"
}
foreach ($tool in @("touch", "head", "tail", "wc", "grep", "find", "date", "sleep", "df", "du", "sort", "uniq", "cut", "tr", "tee", "more", "diff", "basename", "dirname", "hexdump")) {
    & $wave0 "tools/$tool.wave" -o "out/$tool.wave"
    if ($LASTEXITCODE -ne 0) { throw "$tool.wave compile failed" }
}
zig cc -target x86_64-freestanding-none -nostdlib -static -no-pie "-Wl,-T,bare/boot.ld" -o out/boot.elf bare/boot.S
if ($LASTEXITCODE -ne 0) { throw "boot compile failed" }
zig objcopy -O binary out/boot.elf out/boot.bin
zig cc -target x86_64-freestanding-none -nostdlib -static -no-pie "-Wl,-T,bare/stage2.ld" -o out/stage2.elf bare/stage2.S
if ($LASTEXITCODE -ne 0) { throw "stage2 compile failed" }
zig objcopy -O binary out/stage2.elf out/stage2.bin
zig cc -target x86_64-freestanding-none -ffreestanding -fno-stack-protector -fno-builtin -fno-sanitize=undefined -fno-pic -mno-red-zone -mgeneral-regs-only -nostdlib -static -no-pie "-Wl,-T,bare/kernel.ld" -o out/valkern.elf bare/start.S bare/irq.S bare/smp_tramp.S bare/ap_asm.S bare/proc_asm.S bare/sys_asm.S bare/wave_native.S bare/kernel.c
if ($LASTEXITCODE -ne 0) { throw "kernel compile failed" }
zig objcopy -O binary out/valkern.elf out/valkern.bin
zig cc -std=c11 -O2 -o out/mkimg.exe bare/mkimg.c
if ($LASTEXITCODE -ne 0) { throw "mkimg compile failed" }
& out/mkimg.exe out/boot.bin out/stage2.bin out/valkern.bin out/val.wave out/valos.img
if ($LASTEXITCODE -ne 0) { throw "mkimg failed" }
Write-Output ("val.wave " + (Get-Item out/val.wave).Length)
Write-Output ("valkern.bin " + (Get-Item out/valkern.bin).Length)
Write-Output ("valos.img " + (Get-Item out/valos.img).Length)
