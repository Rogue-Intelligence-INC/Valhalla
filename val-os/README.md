# Val-OS

Val-OS 是自己的操作系统，用 Wave 编写。它不是 Linux。宿主使用 VALVOL2 卷；裸机由 BIOS 引导到空白虚拟机。当前入口是命令行登录和 shell。GUI 桌面仍后置。

Wave 语言与编译器在 [wave-stage0](https://github.com/Rogue-Intelligence-INC/wave-stage0)。本目录保存当前可运行的 Val OS。更早的 v5 说明留在 [`docs/README_legacy_v5.md`](docs/README_legacy_v5.md)。

## 结构

```
val-os/
├── val/                 Wave 写的系统
│   ├── val.wave         入口
│   ├── boot.wave        Fate 引导
│   ├── kernel.wave      决策与适应
│   ├── store.wave       Fate 存储调度
│   ├── vol.wave         宿主 VALVOL2
│   ├── fs.wave          目录与文件
│   ├── hw.wave          PCI、MMIO、端口、物理内存
│   ├── net.wave         e1000、DHCP、ICMP
│   ├── usb.wave         xHCI、HID、大容量存储
│   ├── audio.wave       AC97 提示音
│   ├── disk.wave        AHCI、NVMe 扇区读写
│   └── shell.wave       命令行
├── bare/                BIOS 引导、stage2、机器内核、镜像打包
├── gates/hello.wave     卷上的示例程序
├── wavec.wave           卷上的自举编译器
├── gpu.h / gpu_drv.h / gpu_rule.h
└── docs/
```

C 只保留 BIOS 引导、启动盘 VALVOL2 读写，以及 `syscall.hw` 的 PCI、MMIO、端口和物理字节搬运。网络、USB、提示音和附属磁盘由 Wave 驱动完成。

## 构建

先准备 wave-stage0 的 `wave0.exe`。在本目录：

```
mkdir out
..\..\wave-stage0\wave0.exe val/val.wave -o out/val.wave
..\..\wave-stage0\wave0.exe gates/hello.wave -o out/hello_run.wave
..\..\wave-stage0\wave0.exe wavec.wave -o out/wavec_bare.wave
```

宿主运行：

```
wsl -e sh -c 'cd /mnt/host/c/Users/jouly/Ai/rogue-products/Valhalla/val-os && ../../wave-stage0/wave out/val.wave'
```

裸机镜像：

```
zig cc -target x86_64-freestanding-none -nostdlib -static -no-pie "-Wl,-T,bare/boot.ld" -o out/boot.elf bare/boot.S
zig objcopy -O binary out/boot.elf out/boot.bin
zig cc -target x86_64-freestanding-none -nostdlib -static -no-pie "-Wl,-T,bare/stage2.ld" -o out/stage2.elf bare/stage2.S
zig objcopy -O binary out/stage2.elf out/stage2.bin
zig cc -target x86_64-freestanding-none -ffreestanding -fno-stack-protector -fno-builtin -fno-sanitize=undefined -fno-pic -mno-red-zone -mgeneral-regs-only -nostdlib -static -no-pie "-Wl,-T,bare/kernel.ld" -o out/valkern.elf bare/start.S bare/kernel.c bare/dev.c bare/gpu_drv.c bare/blk.c
zig objcopy -O binary out/valkern.elf out/valkern.bin
zig cc -std=c11 -O2 -o out/mkimg.exe bare/mkimg.c
out/mkimg.exe out/boot.bin out/stage2.bin out/valkern.bin out/val.wave out/valos.img
qemu-system-x86_64 -drive file=out/valos.img,format=raw,if=ide -boot c -m 128 -vga std -serial stdio
```

登录用户是 `val` / `val`、`root` / `root`、`guest` / `guest`。

## 卷与存储

文件格式是 **VALVOL2**：超级块 `VALVOL02`，128 个 Fate 容器，数据放在 extent 堆。宿主卷文件是 `out/val.vol`。裸机内核优先用 ATA 读写启动盘后部的同一格式；没有 ATA 时改走 AHCI 或 NVMe。放置和冷热介质由 Fate 调度，并经多轮优化改进。

## 命令

`help` `ls` `cd` `pwd` `cat` `mkdir` `rm` `cp` `mv` `echo` `uname` `ps` `top` `free` `fate` `mode` `gpu` `store` `preserve` `gc` `organize` `net` `ping` `audio` `usb` `disk` `hw` `drivers` `boot` `probe` `time` `pid` `run` `compile` `clear` `exit`

`net` 打印地址，`ping` 探测网关，`usb` 列出已枚举设备，`disk` 读取 NVMe 与 USB 扇区，`audio` 播放提示音。
