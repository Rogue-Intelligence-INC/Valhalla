# Val-OS

当前 A 测发布版本：**Val-OS v0.1.0-alpha.8**（标准 SemVer，Alpha 测试版），对应 Wave 语言 **v0.1.0-alpha.1**。

Val-OS v0.1.0-alpha.8 落地模块化桌面骨架与新框架全面兼容升级：新增总装调度壳 `val/desk_shell.wave`（`mod_id=21`、动态 `sp_alloc_sid(32)` 分配无固定上限 `Space` 模组组合表、`uid=2021`、`fbd_slot=13`、`0x2F09A00..0x2F09AFF`）与 6 个可组合空壳/桩子桌面模组（`val/desk_wm.wave`、`val/desk_bar.wave`、`val/desk_launcher.wave`、`val/desk_input.wave`、`val/desk_panel.wave`、`val/desk_theme.wave`），全部接入动态 `Space`、`FateDomain`、`FateRegistry` 被动发现、`fate_bidir` 双向意图遥测、`disp_governor`、`compositor`/`surface`、`ime`/`clipboard` 及 `space_mind`/`chronicle`/`ai_fabric`/`valpkg`/`fate_probe`/`fate_mesh`；支持单模组热启停/热重载与 LIFO 零泄漏卸载（`[42] fate_desk_modules`），同步为 `val/surface.wave`、`val/compositor.wave`、`val/disp_governor.wave`、`val/fate_registry.wave` 补齐新框架只读访问器与注册表项（保留旧 `val/desk.wave` 原样不动）。此前 Val-OS v0.1.0-alpha.7 新增两大原生系统组件并消除 G4 布局头寸 60% 硬编码悬崖：`val/fate_probe.wave`（`mod_id=19`、动态 `sp_alloc_sid(32)` 分配 `Space`、`uid=2019`、`fbd_slot=11`、`0x2F09800..0x2F098FF`）实现未知硬件被动探测与安全状态机沙箱（`Fate Probe`，无扰动被动采集 PCIe/MMIO 与真实 QEMU `edu` `1234:11e8` + 合成未知外设描述符，在 `fate_domain` 内强制读优先与寄存器窗口护栏并拦截越界/只读/破坏性写入 `rej=4`，拟合状态机后闭环交接 `fate_bidir` / `ad_gen_func_drv_v2` 合成实测可用驱动 `fact=120`、`l3_off=1`，`[40] fate_probe_hw`）；`val/fate_mesh.wave`（`mod_id=20`、动态 `sp_alloc_sid(32)` 分配 `Space`、`uid=2020`、`fbd_slot=12`、`0x2F09900..0x2F099FF`）实现跨机异构算力织网（`Fate Mesh`，无预设角色被动发现本机 SMP 与宿主 RTX 4090 远端算力节点，基于 `val/crypto_fate.wave` 轨 1 TLS 兼容 AEAD/HMAC 封包认证与篡改拒绝 `tamper_rej=1`，纯代数分派自收敛 `alpha=38->6`、耗时 `232->84` ticks 且远端断连无缝零丢片回退 `fb_ok=1`，`[41] fate_mesh_fabric`）；同步将 `val/alg_group.wave` G4 `LAYOUT_OPT` 的 `metric >= 60` 悬崖平滑为 `50%/25%` 分级策略。此前 Val-OS v0.1.0-alpha.6 新增两大原生系统组件并完成 6 项核心基础设施动态去硬编码：`val/space_mind.wave`（`mod_id=17`、`Space sid=19`、`0x2F0A000..0x2F0AFFF`）实现系统级高维语义底座（`Space Mind`，被动捕获 `ValFS`/剪贴板/应用上下文进入无上限自适应维度 `Space`，通过 Fate 纯代数 CPU+RTX 4090 GPU 融合检索并以零拷贝只读视图直连本地 LLM / `inf-vein`，`[38] fate_space_mind`）；`val/ai_fabric.wave`（`mod_id=18`、`Space sid=20`、`0x2F0B000..0x2F0BFFF`）实现原生模型与显存热调度底座（`Fate AI Fabric`，多应用零重复加载共享模型底座、VRAM/RAM/`ValFS` 三层热度迁移与 `inf-vein` 故障热恢复，`[39] fate_ai_fabric`）；同步升级 `boot_core`（解除 1 MiB 服务暂存上限，改为 `0x1800000..0x2400000` 12 MiB 顺序页对齐暂存）、`space`（`sid >= 32` 溢出页动态扩缩 + `sp_alloc_sid`）、`surface`（动态 `sid >= 32` 彻底消除与系统 Space 撞号）、`fate_registry`（模块/事件/资源表动态溢出页扩容）、`fate_domain`（无硬编码上限动态扩容并修复 0 号域回退别名）及 `opgraph_fate`/`smp_core`（`sw_wait_aps()` + 公平 tile 派发）。此前 Val-OS v0.1.0-alpha.5 新增两大原生系统组件：`val/valpkg.wave`（`mod_id=15`、`Space sid=17`、`0x2F5F000..0x2F5F7FF`）实现 Wave 语义包与按硬件/Fate 画像就地坍缩存储（`ValPkg`，基于 `ValFS Q-Unit` 持久化、4 步 `P-DoubleBuf` 与 W^X 封存，支持缓存命中直达与画像演进自动重坍缩，`[36] fate_valpkg_collapse`）；`val/chronicle.wave`（`mod_id=16`、`Space sid=18`、`0x2F5F800..0x2F5FEFF`）实现全局因果快照与按世代时间旅行（`Fate Chronicle`，将 `ValFS` CoW 超级块/Q-Unit、`FateBus`/`fate_bidir` 策略与 `Space` 自适应维度绑定为带 `Cert-Block` 摘要的因果帧，支持多域复合故障原子回滚与前向重放，`[37] fate_chronicle_timetravel`）；同步将 `fate_bidir` 双向意图/硬件遥测槽位零重叠扩展至 16 槽。此前 Val-OS v0.1.0-alpha.4 新增 `val/valfs.wave`（`mod_id=14`、`Space sid=16`、`0x2F5E000..0x2F5EFFF`）与无界 `m_log2_x1000` 固定点对数算子：落地零硬编码自适应维度 `Space` 引擎（`sp_analyze_dim`，按无标签观测轨迹自动推导无上限有效维度 `d_eff` 并动态升维/降维折叠坐标基）、两层四元原生文件系统 `ValFS`（外层 `ValPool` 支持本地多盘无单盘上限条带 `POOL_FIXED` 与可移动盘强制自包含隔离 `POOL_REMOVABLE` + FAT32 兼容适配器；内层 `Q-Unit` 提供双缓冲 CoW 超级块回滚与 O(1) 64 位路径哈希直达索引），以及 Fate 纯代数异构融合双加速检索（CPU 4 核 SMP + 宿主 RTX 4090 CUDA 无预设分工自适应收敛分派比 `alpha`，`[35] fate_space_valfs`）。`val/compat.wave` 保持默认未加载（`pre_off=1`），第 3 层动态代码热特化保持**默认关闭**（`l3_off=1`）。

Val-OS 是自己的独立操作系统，用 Wave 编写。它不是 Linux。系统源码里的条件返回写成 `? cond -> expr`。默认产物是 QEMU 镜像：BIOS 引导后由 Wave 完成 init、登录和 shell。`exit` 回到登录，系统继续运行。默认实施路线见 [`docs/ROUTE.md`](docs/ROUTE.md)：改 Wave 系统，编译镜像，再在 QEMU 里跑 `check.ps1`。当前已经具备的功能见 [`docs/FEATURES.md`](docs/FEATURES.md)。

Wave 语言与编译器在 [wave-stage0](https://github.com/Rogue-Intelligence-INC/wave-stage0)；两个仓库的角色、本地相邻仓库和原生模块引用约定见 [`docs/WAVE_PROJECT.md`](docs/WAVE_PROJECT.md)。本目录保存当前可运行的 Val OS。更早的 v5 说明留在 [`docs/README_legacy_v5.md`](docs/README_legacy_v5.md)。

架构图、内核到架构技术文档、使用与开发说明书、模块清单、驱动自适应、安全与加密规范以及基准验收手册，见技术文档套件 [`docs/README.md`](docs/README.md)。

## 结构

```
val-os/
├── val/                 Wave 写的系统与桌面
│   ├── val.wave         入口
│   ├── init.wave        登录与 shell 的常驻循环
│   ├── boot.wave        Fate 引导
│   ├── kernel.wave      决策与适应
│   ├── kernel_native.wave  内核服务、系统状态和后台执行
│   ├── hw_native.wave   硬件调用与进程控制
│   ├── gpu_native.wave  GPU 服务与设备接口
│   ├── vfs_native.wave  服务调用、路径和文件描述符
│   ├── table_arena.wave 动态表内存分配与回收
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
│   ├── image.wave       BIOS、stage2 和内核映像布局
│   ├── boot.wave        BIOS 启动扇区
│   ├── stage2.wave      读盘、内存复制与 CPU 模式切换
│   ├── start.wave       BSS 清零和启动入口
│   ├── smp_tramp.wave   应用处理器启动跳板
│   ├── ap.wave          每核寄存器和应用处理器入口
│   ├── proc.wave        进程现场切换
│   ├── dynamic_frames.wave  寄存器帧读写
│   ├── sys_entry.wave   系统调用和服务入口
│   ├── irq.wave         中断入口
│   ├── wave_native.wave 静态 Wave 模块与 CPU 调用约定
│   ├── runtime_abi.wave 回调表、服务状态和静态存储
│   ├── layout.wave      物理内存分区
│   └── mkimg.c          宿主镜像打包工具
├── gates/hello.wave     卷上的示例程序
├── wavec.wave           卷上的自举编译器
├── gpu.h / gpu_drv.h
├── docs/
└── archive/legacy/      更早的实验镜像与源码
```

BIOS 引导和 stage2 提供初始机器状态。进入内核后，`val/mmu_core.wave` 管理运行时页表、每核地址空间和高位 MMIO，`val/irq_core.wave` 管理 IDT、GDT/TSS 描述符、传统中断控制器、中断分派和系统调用寄存器初始化。寄存器进出、部分设备和底层进程操作仍由裸机层实现。ACPI、本地 APIC 和处理器启动顺序由 `val/cpu.wave` 完成。启动后 VALVOL2 由 `val/vfs.wave` 管理，网络会话由 `val/nsvc.wave` 管理，时间片、信号、处理器选择和 GPU 分块策略由 `val/psvc.wave` 管理。

## 统一 Fate 架构（P0–P5 + Phase A–C）

Val-OS 以 Fate 作为从最底层到桌面的统一架构：Fate-0 负责 Ring 0 的物理真相、边界和安全回退，去中心化 FateBus（Directory、不可变 H-Block、按 APIC id 索引的每核 O-Ring、四步 P-DoubleBuf、按域 Cert-Block）连接各层，Fate-1 承载 Space（逻辑空间 / 物理实现 / 有效维度 `d_eff`）、可组合四元素、Mathematics 与 MathGPU、Voyager 和五阶段 W^X Wave Collapse，Fate-2 统一 rend、wm、desk、shell、web、office。每一层都有自己的闭环自优化，退化时回滚。

在此之上，Phase A 加入原生 Wave 方程库 `val/eq_lib.wave`、上层成本/所有权代数 `val/fate_algebra.wave` 和容量感知的批量 GPU 派发；Phase B 加入多扇区 Task WAL `val/task_wal.wave`、断电自动续跑、动态卸载、自适应记忆持久化、崩溃自愈回滚和硬件重绑定；Phase C 加入 `virtio-serial-pci` DMA GPU 环（Guest 实测 `794–991 us`，无设备时自动回退 COM2）、Fate-2 工作区冻结/解冻和 Voyager 离线重放。上层模块都在 `out/val.wave`，当前 `out/valkern.bin` 为 `451,872` B（`441.28` KiB，上限 448 KiB）。

完整的架构说明、物理内存图、实测记录、里程碑和 `fatebus` 命令参考见 [`docs/FATE_ARCHITECTURE.md`](docs/FATE_ARCHITECTURE.md)。宿主侧 GPU 桥接脚本在 `gpu-bridge/`。

## 构建

在 Windows 上准备 PowerShell、WSL x86-64、Zig 和相邻的 [wave-stage0](https://github.com/Rogue-Intelligence-INC/wave-stage0)。编译器目录需同时包含 `wave0.exe` 和 `system/` 下的 `machine.wave`、`x86.wave`、`elf_object.wave`。可用 `-WaveCompiler` 指定另一份配套编译器。WSL 需要能在项目目录执行生成的 ELF。QEMU 只在启动或验收时使用。

宿主运行：

```
wsl -e sh -c 'cd /mnt/host/c/Users/jouly/Ai/rogue-products/Valhalla/val-os && ../../wave-stage0/wave out/val.wave'
```

裸机镜像由 [build.ps1](build.ps1) 调用相邻 wave-stage0 的原生编译器生成。Wave 直接生成 `boot.bin`、`stage2.bin` 和 `valkern.bin`，同时输出 `out/valkern.map` 符号表和可重定位的 `out/valkern.o`。宿主工具 `mkimg.exe` 负责组装磁盘镜像。具体边界见 [纯 Wave 运行时](docs/PURE_WAVE.md)。

```powershell
.\build.ps1
qemu-system-x86_64 -drive file=out/valos.img,format=raw,if=ide -boot c -m 128 -vga std -serial stdio -netdev user,id=n0 -device e1000,netdev=n0 -device qemu-xhci -device usb-kbd -device usb-mouse
```

登录用户是 `val` / `val`、`root` / `root`、`guest` / `guest`。成功登录后出现 `val-os#`。

## 系统调用

`val/ksvc_abi.wave` 负责调用入口选择、用户地址转换和缓冲区范围检查。需要文件权限判断时，由现有 `val/ksvc.wave` 审核。机器层提供处理函数和寄存器入口。GPU 调用使用同一套地址检查，经现有 Fate 调度交给 Wave GPU 传输层。

## Wave 程序的 GPU 计算

系统服务和普通 Wave 程序使用同一组原生 GPU 算子，包括已有的 `gpu.rule`。Fate 在 `val/psvc.wave` 中生成设备选择和分块参数，`val/gpu_cpu.wave` 实现 CPU 回退、规则组合和数值运算。`val/gpu_transport.wave` 处理设备探测、串口收发和故障状态，沿用现有 `wave_gpud` 的二进制协议。静态 Wave 函数通过 `bare/wave_native.wave` 与机器调用约定衔接。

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

`help` `search` `cd` `pwd` `cat` `mkdir` `rm` `cp` `mv` `echo` `touch` `head` `tail` `wc` `grep` `find` `date` `sleep` `df` `du` `sort` `uniq` `cut` `tr` `tee` `more` `diff` `basename` `dirname` `hexdump` `uname` `ps` `top` `free` `fate` `mode` `gpu` `fatebus` `store` `preserve` `gc` `organize` `net` `ping` `audio` `usb` `disk` `hw` `drivers` `boot` `probe` `time` `pid` `run` `compile` `clear` `exit`

`whoami` `passwd` `chmod` `kill` `send` `recv` `halt` `reboot`

`net` 打印地址，`ping` 探测网关，`dns` 解析名字，`udp` / `tcp` 走传输层，`http` 取回页面，`httpd` 在 80 端口送出文件，`usb` 列出已枚举设备，`disk` 读取 NVMe 与 USB 扇区，`audio` 播放提示音，`hw` 列出设备的驱动号、绑定和 `gen`/`off`/`opt`/`loc`，`cpus`、`cards`、`nics` 报告处理器、显示适配器和网卡数量，`core` 打印当前进程记下的核，`drivers` 重新扫端口并识别：已知设备走通用或官方驱动再优化，未知设备产出本地驱动，`web [host] [path] [port]` 打开桌面浏览器（见 `docs/WEB.md`），`desktop` 进入模块化桌面，含壁纸、三维渲染和特效、窗口管理、文件搜索和可见设置面板，鼠标和键盘都能操作。`gpu` 自检显示层时打印 `layer ok`，渲染自检通过时打印 `rend ok`。
