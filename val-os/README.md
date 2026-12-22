# Val-OS

Val-OS 是自己的独立操作系统，用 Wave 编写。它不是 Linux。系统源码里的条件返回写成 `? cond -> expr`。默认产物是 QEMU 镜像：BIOS 引导后由 Wave 完成 init、登录和 shell。`exit` 回到登录，系统继续运行。默认实施路线见 [`docs/ROUTE.md`](docs/ROUTE.md)：改 Wave 系统，编译镜像，再在 QEMU 里跑 `check.ps1`。当前已经具备的功能见 [`docs/FEATURES.md`](docs/FEATURES.md)。

Wave 语言与编译器在 [wave-stage0](https://github.com/Rogue-Intelligence-INC/wave-stage0)；两个仓库的角色、本地相邻仓库和原生模块引用约定见 [`docs/WAVE_PROJECT.md`](docs/WAVE_PROJECT.md)。本目录保存当前可运行的 Val OS。更早的 v5 说明留在 [`docs/README_legacy_v5.md`](docs/README_legacy_v5.md)。

## 结构

```
val-os/
├── val/                 Wave 写的系统与桌面
│   ├── val.wave         入口
│   ├── init.wave        登录与 shell 的常驻循环
│   ├── boot.wave        Fate 引导
│   ├── kernel.wave      决策与适应
│   ├── store.wave       Fate 存储调度
│   ├── vol.wave         宿主 VALVOL2
│   ├── fs.wave          目录与文件
│   ├── vfs.wave         裸机 VALVOL2、日志和检查
│   ├── ksvc.wave        文件权限
│   ├── nsvc.wave        网络服务
│   ├── psvc.wave        调度时间片、信号和处理器选择
│   ├── proc.wave        进程、等待、IPC
│   ├── user.wave        账号、家目录、组和口令
│   ├── login.wave       Linux 风格登录器
│   ├── why.wave         Fate 决定记录
│   ├── sess.wave        用户会话记忆
│   ├── sha256.wave      口令哈希
│   ├── http.wave        HTTP 客户端与服务
│   ├── hw.wave          PCI、MMIO、端口、物理内存
│   ├── cpu.wave         ACPI、本地 APIC 和处理器启动
│   ├── net.wave         e1000、rtl8139、DHCP、ICMP、TCP
│   ├── wifi.wave        RTL8180 扫描和开放网络连接
│   ├── bt.wave          蓝牙和无线接口
│   ├── usb.wave         xHCI、HID、大容量存储
│   ├── audio.wave       AC97 提示音
│   ├── disk.wave        AHCI、NVMe 扇区读写
│   ├── adapt.wave       未知设备自检测、本地驱动生成与编译
│   ├── desk.wave        Wave 桌面
│   ├── panel.wave       菜单、搜索、任务图标和启动器
│   ├── rend.wave        三维渲染和特效
│   ├── wm.wave          两个悬浮框
│   ├── dset.wave        桌面设置
│   └── shell.wave       命令行
├── bare/                BIOS 引导、stage2、机器内核、镜像打包
│   ├── ap_asm.S         AP 系统调用和用户态寄存器切换
│   ├── proc_asm.S       进程现场切换（迁移接口）
│   ├── sys_asm.S        系统调用/服务包入口（迁移接口）
│   ├── irq.S            中断入口
│   ├── wave_native.S   静态 Wave 与 CPU 调用约定的接口
│   ├── smp_tramp.S      应用处理器启动跳板
│   ├── kernel.c         过渡期机器胶水；纯 Wave 目标见 docs/PURE_WAVE.md
│   └── mkimg.c          宿主镜像打包工具
├── gates/hello.wave     卷上的示例程序
├── wavec.wave           卷上的自举编译器
├── gpu.h / gpu_drv.h
├── docs/
└── archive/legacy/      更早的实验镜像与源码
```

BIOS 引导和 stage2 提供初始机器状态。进入内核后，`val/mmu_core.wave` 管理运行时页表、每核地址空间和高位 MMIO，`val/irq_core.wave` 管理 IDT、GDT/TSS 描述符、传统中断控制器、中断分派和系统调用寄存器初始化。寄存器进出、部分设备和底层进程操作仍由裸机层实现。ACPI、本地 APIC 和处理器启动顺序由 `val/cpu.wave` 完成。启动后 VALVOL2 由 `val/vfs.wave` 管理，网络会话由 `val/nsvc.wave` 管理，时间片、信号、处理器选择和 GPU 分块策略由 `val/psvc.wave` 管理。

## 构建

先按其 README 构建支持 `--native-entry` 的 [Wave Stage 0 编译器](https://github.com/Rogue-Intelligence-INC/wave-stage0#构建)（当前种子源码的全局/局部/函数等表为动态增长，无写死上限）。如编译器不在默认的相邻仓库，可给 `build.ps1` 传入 `-WaveCompiler`。在本目录运行：

```
powershell -NoProfile -ExecutionPolicy Bypass -File .\build.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File .\check.ps1
```

也可以手工编译；完整步骤以 `build.ps1` 为准：

```
mkdir out
..\..\wave-stage0\wave0.exe val/val.wave -o out/val.wave
..\..\wave-stage0\wave0.exe gates/hello.wave -o out/hello_run.wave
..\..\wave-stage0\wave0.exe wavec.wave -o out/wavec_bare.wave
foreach ($module in @("gpu_cpu", "gpu_transport", "ksvc_abi", "mmu_core", "cpu_core", "smp_core", "irq_core", "ata_core", "ps2_core", "blk_core")) {
    ..\..\wave-stage0\wave0.exe "val/$module.wave" --static --native-entry $module -o "out/$module.wave"
    $bytes = [IO.File]::ReadAllBytes((Resolve-Path "out/$module.wave"))
    ".byte 0x$([BitConverter]::ToString($bytes).Replace('-', ',0x'))" |
        Set-Content -Encoding ascii "out/$module.inc"
}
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
zig cc -target x86_64-freestanding-none -ffreestanding -fno-stack-protector -fno-builtin -fno-sanitize=undefined -fno-pic -mno-red-zone -mgeneral-regs-only -nostdlib -static -no-pie "-Wl,-T,bare/kernel.ld" -o out/valkern.elf bare/start.S bare/irq.S bare/smp_tramp.S bare/ap_asm.S bare/proc_asm.S bare/sys_asm.S bare/wave_native.S bare/kernel.c
zig objcopy -O binary out/valkern.elf out/valkern.bin
zig cc -std=c11 -O2 -o out/mkimg.exe bare/mkimg.c
out/mkimg.exe out/boot.bin out/stage2.bin out/valkern.bin out/val.wave out/valos.img
qemu-system-x86_64 -drive file=out/valos.img,format=raw,if=ide -boot c -m 128 -vga std -serial stdio -netdev user,id=n0 -device e1000,netdev=n0 -device qemu-xhci -device usb-kbd -device usb-mouse
```

登录用户是 `val` / `val`、`root` / `root`、`guest` / `guest`。成功登录后出现 `val-os#`。

## 系统调用

`val/ksvc_abi.wave` 负责调用入口选择、用户地址转换和缓冲区范围检查。需要文件权限判断时，由现有 `val/ksvc.wave` 审核。机器层提供处理函数和寄存器入口。GPU 调用使用同一套地址检查，经现有 Fate 调度交给 Wave GPU 传输层。

## Wave 程序的 GPU 计算

系统服务和普通 Wave 程序使用同一组原生 GPU 算子，包括已有的 `gpu.rule`。Fate 在 `val/psvc.wave` 中生成设备选择和分块参数，`val/gpu_cpu.wave` 实现 CPU 回退、规则组合和数值运算。`val/gpu_transport.wave` 处理设备探测、串口收发和故障状态，沿用现有 `wave_gpud` 的二进制协议。静态 Wave 函数通过 `bare/wave_native.S` 与机器调用约定衔接。

普通程序用更新后的 Stage 0 编译器生成 Wave 二进制，放入 Val-OS 卷后用 `run /program.wave` 执行。默认走 CPU。程序可用 `gpu on` 允许 Fate 把达到批量粒度的向量运算提交给 GPU。小批量、设备不可用和通信中断时自动回退到 CPU。下例用点积计算一组样本的信号能量。

```wave
buf samples 2048
gpu off
gpu.fill(samples, 256, 1, 1)
gpu on
out gpu.dot(samples, samples, 256)
out gpu.used()
```

Windows 上先在独立目录启动 Wave 已有的 `wave_gpud.exe`。它使用 NVIDIA 驱动，在本机回环地址监听 5577。给原来的 QEMU 启动命令加上以下参数，把第二串口接到该进程。

```text
-fw_cfg name=opt/val-os/wave-gpu,string=1 -serial tcp:127.0.0.1:5577,nodelay=on
```

保留原来的第一串口作为控制台。每次只让一台受信任的虚拟机使用该 CUDA 进程。登录后运行 `gpu` 可检查数值和实际执行状态。Wave 中可以调用 `gpu.ready()` 检查后端就绪，调用 `gpu.used()` 确认上一次运算是否由 GPU 完成。

已验证 QEMU 中的普通 Wave 程序可调用宿主 NVIDIA GPU。裸机直连 GPU 和桌面 GPU 渲染尚未接入。串口桥的传输开销使短向量任务更适合留在 CPU 上。

## 卷与存储

主启动盘的 ATA PIO 由 `val/ata_core.wave` 实现，AHCI 和 NVMe 的探测、队列及扇区读写由 `val/blk_core.wave` 实现。PS/2 控制器、键盘队列和鼠标报告由 `val/ps2_core.wave` 实现。

文件按数据库记录保存。取用是按名字查询，结果由 Fate 重组；点名的文档和格式按原文返回。存储走 BlackHole、MeshBrain、MultiNova、BaseForce 四池，放置由 Fate 决定。卷落在启动盘后部。写入先记日志。`fsck` 检查容器，`stat` 给出大小、时间和 gid。`organize`、`preserve`、`gc` 管理放置、保留和回收。宿主卷文件是 `out/val.vol`。裸机优先用 ATA；没有 ATA 时改走 AHCI 或 NVMe。登录后进入家目录，shell 提示符是 `val-os#`。

口令保存在 `/etc/passwd`，格式为 `name:uid:salt:sha256`。内核启动时是 root，登录成功后降到该用户并锁住会话。`root` 可以改口令、关机和重启。`run` 把 Wave 文件放进独立地址空间，用户程序在 ring 3 运行。

## 命令

`help` `search` `cd` `pwd` `cat` `mkdir` `rm` `cp` `mv` `echo` `touch` `head` `tail` `wc` `grep` `find` `date` `sleep` `df` `du` `sort` `uniq` `cut` `tr` `tee` `more` `diff` `basename` `dirname` `hexdump` `uname` `ps` `top` `free` `fate` `mode` `gpu` `store` `preserve` `gc` `organize` `net` `ping` `audio` `usb` `disk` `hw` `drivers` `boot` `probe` `time` `pid` `run` `compile` `clear` `exit`

`whoami` `passwd` `chmod` `kill` `send` `recv` `halt` `reboot`

`net` 打印地址，`ping` 探测网关，`dns` 解析名字，`udp` / `tcp` 走传输层，`http` 取回页面，`httpd` 在 80 端口送出文件，`usb` 列出已枚举设备，`disk` 读取 NVMe 与 USB 扇区，`audio` 播放提示音，`hw` 列出设备的驱动号、绑定和 `gen`/`off`/`opt`/`loc`，`cpus`、`cards`、`nics` 报告处理器、显示适配器和网卡数量，`core` 打印当前进程记下的核，`drivers` 重新扫端口并识别：已知设备走通用或官方驱动再优化，未知设备产出本地驱动，`web [host] [path] [port]` 打开桌面浏览器（见 `docs/WEB.md`），`desktop` 进入模块化桌面，含壁纸、三维渲染和特效、窗口管理、文件搜索和可见设置面板，鼠标和键盘都能操作。`gpu` 自检显示层时打印 `layer ok`，渲染自检通过时打印 `rend ok`。
