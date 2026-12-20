$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot
New-Item -ItemType Directory -Force -Path out | Out-Null
$wave0 = Join-Path $PSScriptRoot "..\..\wave-stage0\wave0.exe"
if (-not (Test-Path $wave0)) { throw "wave0.exe not found at $wave0" }
& $wave0 val/val.wave -o out/val.wave
if ($LASTEXITCODE -ne 0) { throw "val.wave compile failed" }
& $wave0 gates/hello.wave -o out/hello_run.wave
if ($LASTEXITCODE -ne 0) { throw "hello.wave compile failed" }
& $wave0 wavec.wave -o out/wavec_bare.wave
if ($LASTEXITCODE -ne 0) { throw "wavec.wave compile failed" }
zig cc -target x86_64-freestanding-none -nostdlib -static -no-pie "-Wl,-T,bare/boot.ld" -o out/boot.elf bare/boot.S
if ($LASTEXITCODE -ne 0) { throw "boot compile failed" }
zig objcopy -O binary out/boot.elf out/boot.bin
zig cc -target x86_64-freestanding-none -nostdlib -static -no-pie "-Wl,-T,bare/stage2.ld" -o out/stage2.elf bare/stage2.S
if ($LASTEXITCODE -ne 0) { throw "stage2 compile failed" }
zig objcopy -O binary out/stage2.elf out/stage2.bin
zig cc -target x86_64-freestanding-none -ffreestanding -fno-stack-protector -fno-builtin -fno-sanitize=undefined -fno-pic -mno-red-zone -mgeneral-regs-only -nostdlib -static -no-pie "-Wl,-T,bare/kernel.ld" -o out/valkern.elf bare/start.S bare/irq.S bare/kernel.c bare/cpu.c bare/mmu.c bare/dev.c bare/gpu_drv.c bare/blk.c
if ($LASTEXITCODE -ne 0) { throw "kernel compile failed" }
zig objcopy -O binary out/valkern.elf out/valkern.bin
zig cc -std=c11 -O2 -o out/mkimg.exe bare/mkimg.c
if ($LASTEXITCODE -ne 0) { throw "mkimg compile failed" }
& out/mkimg.exe out/boot.bin out/stage2.bin out/valkern.bin out/val.wave out/valos.img
if ($LASTEXITCODE -ne 0) { throw "mkimg failed" }
Write-Output ("val.wave " + (Get-Item out/val.wave).Length)
Write-Output ("valkern.bin " + (Get-Item out/valkern.bin).Length)
Write-Output ("valos.img " + (Get-Item out/valos.img).Length)
