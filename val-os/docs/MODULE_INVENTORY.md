# Val-OS 完整模块清单

> 代码基线：`Valhalla/val-os` 提交 `ad33770`。行数为该提交下文件的行数。"直接依赖" 列出文件中的 `use` 声明。物理窗口与依赖列只填写源码或文件头注释中明确给出的内容。

## A. `bare/` 机器层与镜像工具

| 文件 | 行数 | 核心职责 | 关键物理窗口 / 标识 | 直接依赖（use） |
|---|---:|---|---|---|
| `bare/boot.wave` | 77 | BIOS 启动扇区 | 加载地址 0x7C00 | — |
| `bare/stage2.wave` | 533 | 读盘、E820 收集、页表建立、进入长模式、装载内核 | E820 0x5000..0x5FFF；页表根 0x90000；内核 0x200000 | — |
| `bare/start.wave` | 19 | BSS 清零与启动入口 | — | — |
| `bare/irq.wave` | 79 | 中断入口 | — | — |
| `bare/sys_entry.wave` | 280 | 系统调用与服务入口，按 g_ring3 区分路径 | — | — |
| `bare/proc.wave` | 116 | 进程现场切换 | — | — |
| `bare/dynamic_frames.wave` | 83 | 系统调用帧、中断帧与 AP GS 存储共用的寄存器顺序 | — | — |
| `bare/smp_tramp.wave` | 53 | 应用处理器启动跳板 | — | — |
| `bare/ap.wave` | 160 | 每核寄存器与应用处理器入口 | — | — |
| `bare/wave_native.wave` | 471 | 静态 Wave 模块与 CPU 调用约定 | — | — |
| `bare/runtime_abi.wave` | 1186 | 回调表、服务状态与静态存储；保存 /wavec.wave 路径 | PROCESS_AREA_BASE / STRIDE | — |
| `bare/layout.wave` | 76 | 物理内存分区与 Wave ABI 常量 | 见 ARCHITECTURE §5 | — |
| `bare/image.wave` | 52 | 生成 boot.bin / stage2.bin / valkern.bin 与符号表 | 内核映像基址 0x200000 | `out/x86`, `out/elf_object`, `layout`, `boot`, `stage2`, `start`, `irq`, `smp_tramp`, `ap`, `dynamic_frames`, `proc`, `sys_entry`, `wave_native`, `runtime_abi` |
| `bare/mkimg.wave` | 306 | 宿主镜像打包：BIOS 镜像、SVCP 服务包、VALVOL02 卷与种子文件 | 写入 /wavec.wave 等种子 | `layout` |
| `bare/mkimg.c` | 269 | 宿主镜像打包工具的 C 版本（现行构建使用 mkimg.wave） | — | — |

## B. Fate-0 内核静态原生模块（`--static --native-entry`）

| 文件 | 行数 | 核心职责 | 关键物理窗口 / 标识 | 直接依赖（use） |
|---|---:|---|---|---|
| `val/boot_core.wave` | 329 | 原生启动序列 | — | `layout` |
| `val/kernel_native.wave` | 381 | 原生控制台、输入轮询、平台槽；读取 USB 实时 DMA 地址 | 0x2F03800+856..+864 | `layout` |
| `val/hw_native.wave` | 372 | 硬件系统调用 ABI 的原生实现 | — | `layout` |
| `val/mmu_core.wave` | 409 | 运行时页表、每核地址空间、CR3 切换、高位 MMIO 映射与物理读写 | 引导页表 0x90000 / 0x91000 | `layout` |
| `val/cpu_core.wave` | 414 | CPU 表、IRQ 分派、故障报告、停机与重启 | — | `layout` |
| `val/irq_core.wave` | 126 | IDT、传统中断控制器、向量分派、TSS/GDT | — | `layout` |
| `val/smp_core.wave` | 895 | LAPIC、内核锁、每核表、INIT/SIPI、AP 循环、AP 系统调用；Stage 9C work-stealing 队列 | 0x2F03C00..0x2F03FFF | `layout` |
| `val/proc_core.wave` | 1583 | 进程管理；wave0 → wavec 名字改写 | 进程槽 0x4000000，步长 0x400000 | `layout`, `fate_bus` |
| `val/fd_core.wave` | 397 | 描述符表与管道 | TABLE_ARENA | `layout` |
| `val/sys_core.wave` | 302 | 系统调用路由，保留 KSVC 授权 | — | `layout` |
| `val/ksvc_abi.wave` | 59 | 系统调用入口选择、用户地址转换、缓冲区范围检查 | — | `layout` |
| `val/vfs_native.wave` | 347 | 内核侧服务镜像邮箱 | 邮箱 abi_mbox_off = 0xE8000 | `layout` |
| `val/tile_core.wave` | 417 | Tile 四池分配分派，Space 支撑放置 | tile_page = abi_data()+0xD9000 | `layout`, `space` |
| `val/table_arena.wave` | 172 | 共享物理表分配器 | 0x2400000..0x2800000 | `layout` |
| `val/fate_core.wave` | 187 | 内核 Fate 场分派 | fate_page = abi_data()+0xD8000 | `layout` |
| `val/ata_core.wave` | 73 | 启动卷主 ATA PIO | — | `layout` |
| `val/blk_core.wave` | 262 | 启动卷 AHCI / NVMe 扇区传输 | — | `layout` |
| `val/ps2_core.wave` | 168 | 键盘队列、桌面邮箱与 PS/2 输入 | — | `layout` |
| `val/gpu_native.wave` | 380 | GPU 槽协议、原生 CPU 内核与 CUDA 桥 | GPU 状态块 0xE0000 | `layout` |
| `val/gpu_cpu.wave` | 103 | Wave GPU 数值 ABI 的 CPU 实现 | — | `layout` |
| `val/gpu_transport.wave` | 349 | CUDA worker 传输：Virtio-Serial DMA 环与 COM2 回退 | 0x2F56000..0x2F5BFFF，0x2F5FF00 | `layout` |

## C. FateBus、Space 与 Fate-1

| 文件 | 行数 | 核心职责 | 关键物理窗口 / 标识 | 直接依赖（use） |
|---|---:|---|---|---|
| `val/fate_bus.wave` | 649 | Directory、H-Block、O-Ring、P-DoubleBuf、Cert-Block | 0x2F00000 起 | `layout` |
| `val/fate_global.wave` | 428 | 常驻全局 Fate-1 编排器 fg_step | 0x2F03000 | `fate_app`, `fate_registry`, `fate_domain`, `gpu_equiv`, `llm_iface`, `gpu_hw`, `gpu_rtx` |
| `val/space.wave` | 743 | Space 三元分离与四元求解、卸载 / 重载 | 0x2F50000..0x2F547FF；池 0x2F60000..0x2FFFFFF | `math` |
| `val/voyager.wave` | 393 | 有界探索、参数专门化与安全回滚 | 0x2F0C000..0x2F0DFFF | `space`, `math_gpu` |
| `val/collapse.wave` | 571 | 五阶段 W^X Wave Collapse；adapt 试验槽 | 0x2F0F000..0x2F0FBFF | `layout`, `voyager` |
| `val/math.wave` | 133 | 纯确定性定点算子 | 0x2F0E000 | `fate_bus` |
| `val/math_gpu.wave` | 343 | 真实 GPU 计算派发与自优化 | 0x2F0E000 | `fate_algebra` |
| `val/eq_lib.wave` | 316 | 原生方程库（定点、零堆） | — | `math` |
| `val/fate_algebra.wave` | 219 | 成本、所有权与独立重放代数 | 0x2F0E400、0x2F0E600 | `eq_lib` |
| `val/alg_group.wave` | 553 | 代数组 G0..G4 与 G3 SERIAL | fr_declare(12) | `math`, `eq_lib`, `space`, `voyager`, `fate_registry`, `fate_app` |
| `val/layout_fate.wave` | 271 | G4 布局优化与 Space sid 8 动态大缓冲 | 0x2F03800+756..+796 | `layout`, `fate_bus`, `math`, `alg_group` |
| `val/fate_domain.wave` | 353 | 用户域表、选核、拓扑决策与域预算 | 0x2F03800，域描述符 +0x20 起 | `fate_bus`, `alg_group` |
| `val/task_wal.wave` | 1161 | 多扇区 Task WAL、持久化、自愈、重绑定、UI 冻结、离线重放 | 0x2F03400、0x2F03600 | `fate_global`, `fs`, `cpu`, `dev` |
| `val/place.wave` | 156 | Fate 放置，四池同一评分 | — | `space` |
| `val/fate_registry.wave` | 1278 | 被动模块发现与主动纳入、闭环自优化、发现事件、`fr_deregister` 零残留注销 | 0x2F54800..0x2F55FFF | `layout`, `fate_bus`, `eq_lib`, `fate_app`, `space`, `ipc_bus`, `syslog` |
| `val/smp_ws.wave` | 206 | BSP 侧 work-stealing 调度与 e1000/wifi DMA 遥测 | 0x2F03800+976..+1008 | `layout`, `fate_bus`, `fate_domain`, `hw`, `net` |

## D. 引导、内核策略与系统入口

| 文件 | 行数 | 核心职责 | 关键物理窗口 / 标识 | 直接依赖（use） |
|---|---:|---|---|---|
| `val/val.wave` | 64 | 系统入口，引入全部上层模块 | — | `fate_bus`, `math`, `eq_lib`, `fate_algebra`, `math_gpu`, `space`, `voyager`, `fate_registry`, `fate_global`, `store`, `fs`, `dev`, `task_wal`, `json`, `syslog`, `timer_svc`, `ipc_bus`, `http`, `svc_mgr`, `llm_api`, `llm_ctrl`, `iface`, `driver`, `adapt`, `proc`, `gpu`, `display_hal`, `alg_group`, `layout_fate`, `crypto_fate`, `surface`, `vec_proj`, `gfx2d`, `disp_governor`, `compositor`, `rend3d`, `particle`, `hw`, `svc`, `boot`, `kernel`, `user`, `login`, `why`, `sess`, `wm`, `wall`, `panel`, `dfile`, `dset`, `rend`, `desk`, `web`, `shell`, `init` |
| `val/init.wave` | 24 | 监督循环：引导、登录、shell | — | `boot`, `login`, `shell`, `sess` |
| `val/boot.wave` | 350 | Fate 引导：内存、检测、布局、池 | 调用 val_adapt_build | `layout`, `store`, `fs`, `driver`, `adapt`, `svc`, `cpu`, `dev`, `kernel` |
| `val/kernel.wave` | 378 | Fate 决策与适应、大小循环与门禁 | 调用 val_adapt_build | `store`, `place`, `voyager`, `collapse`, `fate_app`, `fate_global`, `why`, `sess`, `driver`, `adapt`, `svc`, `dev`, `fs`, `task_wal`, `svc_mgr`, `mods` |
| `val/why.wave` | 90 | Fate 决定记录 | — | `fs` |
| `val/sess.wave` | 56 | 每用户 Fate 会话记忆 | — | `fs`, `why` |
| `val/proc.wave` | 108 | 进程封装：vps_run、vps_compile、IPC | — | — |
| `val/psvc.wave` | 64 | 时间片、信号、处理器选择与 GPU 分块策略 | — | `place` |

## E. 设备、驱动与 DMA

| 文件 | 行数 | 核心职责 | 关键物理窗口 / 标识 | 直接依赖（use） |
|---|---:|---|---|---|
| `val/hw.wave` | 935 | PCI、MMIO、端口、物理内存访问；统一 DMA 池与队列串行化 | DMA 0x1400000..0x1600000；0x2F03800+800..+864 | `alg_group`, `fate_bus` |
| `val/dev.wave` | 240 | 设备清单：PCI 与平台设备扫描 | — | `hw` |
| `val/iface.wave` | 187 | 通用设备接口与探测绑定 | — | `hw`, `dev` |
| `val/driver.wave` | 223 | 类匹配、路由、绑定评分、驱动记忆保存 / 装载 | /out/val_drv.mem | `dev`, `iface`, `hw` |
| `val/adapt.wave` | 549 | 未知 PCI 设备自检测、Wave 驱动生成、端内编译、试运行与发布 | /adapt 目录 | `hw`, `dev`, `fs`, `proc`, `collapse` |
| `val/usb.wave` | 736 | xHCI 枚举、HID、USB 大容量存储 | DMA 区域 6..15 | `hw`, `dev` |
| `val/disk.wave` | 622 | AHCI、NVMe 扇区读写与附属盘 | DMA 区域 1..3 | `hw`, `dev` |
| `val/audio.wave` | 84 | AC97 播放 | DMA 区域 4..5；aud_pcm 动态缓冲 | `hw`, `dev` |
| `val/audio_hal.wave` | 128 | PCI AC97 音频 HAL | 0x2F03800+604..+620 | `hw`, `dev`, `surface`, `space`, `fate_domain` |
| `val/net.wave` | 1914 | e1000、以太网、ARP、IPv4、ICMP、DHCP、UDP、TCP、DNS；NetAdapt | DMA 区域 16；0x2F03C00+900..+916 | `layout`, `hw`, `eq_lib`, `dev`, `wifi` |
| `val/nsvc.wave` | 117 | 网络服务，拥有 NIC 会话 | — | `net`, `hw` |
| `val/wifi.wave` | 884 | RTL8180 扫描与开放网络连接 | DMA 区域 17 | `hw`, `dev` |
| `val/bt.wave` | 48 | 蓝牙与无线接口探测 | — | `dev`, `usb` |
| `val/gpu.wave` | 679 | GPU 驱动接口、计算后端、显示层与 Fate 适应 | — | `hw`, `dev` |
| `val/gpu_equiv.wave` | 107 | PCI GPU 被动发现与 CPU/GPU 语义等价 | 0x2F03800+624..+652 | `hw`, `math`, `dev`, `surface`, `fate_domain`, `fate_bus` |
| `val/gpu_hw.wave` | 167 | VirtIO-GPU 被动发现与 controlq 桥 | 0x2F03800+696..+724 | `hw`, `dev`, `math`, `gpu_equiv`, `fate_domain` |
| `val/gpu_rtx.wave` | 540 | 宿主 RTX 4090 卸载桥 | 0x2F03800+728..+752 | `fate_domain`, `gpu_hw`, `gpu_equiv` |
| `val/cpu.wave` | 265 | ACPI、本地 APIC 与处理器启动顺序 | — | `hw`, `dev`, `fate_bus` |
| `val/svc.wave` | 68 | 启动后由 Wave 接管网络、USB、音频与附属盘 | — | `hw`, `usb`, `audio`, `audio_hal`, `gpu_equiv`, `llm_iface`, `gpu_hw`, `gpu_rtx`, `disk`, `iface`, `dev` |

## F. 存储、账号与权限

| 文件 | 行数 | 核心职责 | 关键物理窗口 / 标识 | 直接依赖（use） |
|---|---:|---|---|---|
| `val/vfs.wave` | 1747 | 裸机 VALVOL2、日志与检查 | — | `place`, `disk` |
| `val/vol.wave` | 952 | 宿主 VALVOL2 | — | — |
| `val/store.wave` | 671 | Fate 存储调度与容器元数据；热更新存储槽 | — | `vol`, `place` |
| `val/fs.wave` | 373 | 文件系统客户端 | — | `store`, `vol` |
| `val/ksvc.wave` | 197 | 文件权限与路径策略 | — | `hw`, `ksvc_abi` |
| `val/user.wave` | 755 | 账号、家目录、组与口令 | /etc/passwd | `vol`, `fs`, `sha256`, `hw` |
| `val/login.wave` | 283 | 登录管理器 | — | `user`, `fs`, `sess`, `why`, `clipboard`, `ime` |
| `val/sha256.wave` | 262 | 登录口令哈希 | — | `hw` |
| `val/rights.wave` | 110 | 用户态服务能力检查（id 41） | — | `user`, `fate_registry` |
| `val/cred.wave` | 191 | 有界内存凭据库（id 36） | — | `module_contract`, `rights` |
| `val/fat.wave` | 81 | FAT16/FAT32 BPB 校验（id 35） | — | `module_contract`, `syslog` |

## G. 安全、加密与更新

| 文件 | 行数 | 核心职责 | 关键物理窗口 / 标识 | 直接依赖（use） |
|---|---:|---|---|---|
| `val/crypto_std.wave` | 1149 | 纯 Wave RFC 标准密码：SHA-256、HMAC、HKDF、ChaCha20-Poly1305、X25519、TLS 1.3 | — | — |
| `val/crypto_fate.wave` | 505 | 双轨加密协议适配与 RFC 自检 | 0x2F03800+904..+936 | `crypto_std`, `fate_domain` |
| `val/update.wave` | 579 | 分阶段更新状态机（id 37）与 VPKG 热更新管线 | 0x2F03800+940..+972 | `module_contract`, `rights`, `crypto_fate`, `fs` |

## H. Fate-2 服务与模块框架

| 文件 | 行数 | 核心职责 | 关键物理窗口 / 标识 | 直接依赖（use） |
|---|---:|---|---|---|
| `val/fate_app.wave` | 304 | Fate-2 统一应用层门面 | 0x2F0FC00..0x2F0FFFF | `collapse` |
| `val/svc_mgr.wave` | 235 | 服务监督：netd、httpd、timerd、syslogd、ipcd、fated（id 3） | — | `fate_registry`, `fate_global`, `syslog`, `timer_svc`, `ipc_bus`, `http` |
| `val/ipc_bus.wave` | 253 | 统一 IPC 消息总线，16 主题、32 条队列（id 6） | — | `fate_registry`, `syslog` |
| `val/syslog.wave` | 229 | 系统事件日志环 64×64 B，落盘 /var/log/val.log（id 5） | — | `fate_registry`, `fs` |
| `val/timer_svc.wave` | 125 | 定时 / cron 调度，最多 16 个（id 4） | — | `fate_registry`, `syslog` |
| `val/module_contract.wave` | 127 | Fate-2 服务契约 mc_declare | — | `fate_registry`, `rights` |
| `val/mods.wave` | 205 | 有界 Fate-2 模块门面 | — | `fate_registry`, `module_contract`, `mods_generated`, `dev` |
| `val/mods_generated.wave` | 207 | 由 module_specs 生成的模块目录 | — | `module_contract`, `app_compat`, `clipboard`, `cred`, `fat`, `font`, `ime`, `power`, `remote`, `rights`, `time`, `unicode`, `update` |
| `val/mod_bench.wave` | 274 | MODBENCH：12 个 live 模块与字体 / IME 资产装载自检 | — | `mods`, `user`, `rights`, `app_compat`, `cred`, `fat`, `remote`, `update`, `font`, `ime`, `fs`, `surface`, `gfx2d`, `module_contract` |
| `val/clipboard.wave` | 62 | 剪贴板服务（id 33） | — | `syslog`, `module_contract` |
| `val/power.wave` | 48 | 电源管理服务（id 30） | — | `hw`, `proc`, `syslog`, `module_contract` |
| `val/remote.wave` | 106 | 远程会话 / RPC 端点管理（id 39） | — | `module_contract`, `rights`, `syslog` |
| `val/time.wave` | 64 | 时间服务（id 31） | — | `syslog`, `module_contract`, `net` |
| `val/app_compat.wave` | 28 | VCI / ABI v4 包探测（id 38） | — | `module_contract`, `rights`, `syslog` |
| `val/http.wave` | 614 | HTTP/1.1 客户端与服务（id 1、2） | http_rsp 动态缓冲 | `fs`, `json`, `fate_registry`, `syslog` |
| `val/json.wave` | 196 | JSON 构造与解析 | — | — |

## I. 计算图、LLM 与应用运行时

| 文件 | 行数 | 核心职责 | 关键物理窗口 / 标识 | 直接依赖（use） |
|---|---:|---|---|---|
| `val/opgraph_fate.wave` | 1264 | Fate 直接控制的算子图、融合、tile 调优、多后端派发与卸载 | 0x2F03300+0..+68；Space sid 12 | `space`, `fate_domain`, `fate_bus`, `smp_ws`, `gpu_rtx`, `gpu_hw`, `llm_iface` |
| `val/llm_iface.wave` | 331 | Fate ↔ LLM 通用接口与 inf-vein 保留端口 | 0x2F03800+656..+692、+868..+900 | `fate_domain`, `fate_registry`, `math`, `gpu_rtx` |
| `val/llm_api.wave` | 401 | D2 原生 LLM API，双后端（id 7、8） | — | `http`, `json`, `fate_registry`, `ipc_bus`, `syslog`, `space`, `task_wal`, `fs` |
| `val/llm_ctrl.wave` | 589 | D2 三原语 LLM 控制框架：introspect 等 | — | `llm_api`, `fate_registry`, `ipc_bus`, `syslog`, `svc_mgr`, `fs`, `proc`, `cpu`, `voyager`, `fate_global` |
| `val/app_runtime.wave` | 3933 | 应用运行时、包校验、后台多进程、桥接，以及 APPBENCH / IMEBENCH / ALGBENCH `[1]`–`[32]` | 应用槽 0x4000000 起 | `rights`, `mods`, `ipc_bus`, `surface`, `gfx2d`, `compositor`, `disp_governor`, `fate_registry`, `fate_app`, `syslog`, `clipboard`, `unicode`, `font`, `ime`, `alg_group`, `proc`, `fate_domain`, `audio_hal`, `gpu_equiv`, `llm_iface`, `gpu_hw`, `gpu_rtx`, `crypto_fate`, `hw`, `smp_ws`, `opgraph_fate`, `app_pipeline`, `driver`, `adapt` |
| `val/app_pipeline.wave` | 578 | Stage 11B 端到端应用管线 | 0x2F03300+72..+104；Space sid 13 | `update`, `store`, `crypto_std`, `ime`, `font`, `unicode`, `surface`, `gfx2d`, `compositor`, `disp_governor`, `opgraph_fate`, `space`, `fate_domain`, `fate_registry` |

## J. 渲染、输入法与桌面

| 文件 | 行数 | 核心职责 | 关键物理窗口 / 标识 | 直接依赖（use） |
|---|---:|---|---|---|
| `val/surface.wave` | 515 | Surface、像素辅助、Z 缓冲、动态 Surface、脏矩形 | Space sid 16+slot | `space`, `alg_group` |
| `val/gfx2d.wave` | 327 | 裁剪 2D 图元、特效与文字 | — | `surface` |
| `val/compositor.wave` | 878 | Z 序分块脏矩形合成器；RENDBENCH | comp_fb 动态缓冲 | `surface`, `vec_proj`, `gfx2d`, `display_hal`, `disp_governor`, `fate_app`, `ipc_bus`, `alg_group` |
| `val/display_hal.wave` | 180 | 显示 HAL 槽 | — | `gpu` |
| `val/disp_governor.wave` | 230 | 显示资源调度（id 9、10） | — | `eq_lib`, `fate_registry`, `display_hal` |
| `val/compat.wave` | 629 | 可插拔外来指令/ABI 兼容模块（id 13，默认未加载；Mode 0/1 Fate 双向加速与沙箱隔离） | `0x2F5D000..0x2F5DFFF` + Space `sid=15` | `fate_bus`, `space`, `fate_registry`, `fate_bidir`, `fate_domain`, `rights`, `alg_group` |
| `val/valfs.wave` | 685 | 自适应维度 Space 引擎 + 两层四元原生文件系统 ValFS + Fate 纯代数 CPU+GPU 融合检索（id 14） | `0x2F5E000..0x2F5EFFF` + Space `sid=16` | `fate_bus`, `math`, `space`, `fate_registry`, `fate_bidir`, `fate_domain`, `gpu_rtx`, `smp_ws` |
| `val/valpkg.wave` | 516 | Wave 语义包与按硬件/Fate 画像就地坍缩存储 ValPkg（id 15，4 步 P-DoubleBuf + W^X + ValFS 缓存） | `0x2F5F000..0x2F5F7FF` + Space `sid=17` | `fate_bus`, `math`, `space`, `fate_registry`, `fate_bidir`, `fate_domain`, `valfs` |
| `val/chronicle.wave` | 384 | 全局因果快照与按世代时间旅行引擎 Fate Chronicle（id 16，ValFS+FateBus+Space+Cert-Block 原子回滚） | `0x2F5F800..0x2F5FEFF` + Space `sid=18` | `fate_bus`, `math`, `space`, `fate_registry`, `fate_bidir`, `fate_domain`, `valfs` |
| `val/space_mind.wave` | 570 | 系统级高维语义底座 Space Mind（id 17，多源被动入维 + CPU/GPU 融合检索 + 零拷贝 LLM 视图） | `0x2F0A000..0x2F0AFFF` + Space `sid=19` | `fate_bus`, `math`, `space`, `fate_registry`, `fate_bidir`, `fate_domain`, `valfs`, `clipboard`, `smp_ws`, `gpu_rtx` |
| `val/ai_fabric.wave` | 646 | 原生模型与显存热调度底座 Fate AI Fabric（id 18，共享模型底座 + VRAM/RAM/ValFS 三层热迁移 + inf-vein 恢复） | `0x2F0B000..0x2F0BFFF` + Space `sid=20` | `fate_bus`, `math`, `space`, `fate_registry`, `fate_bidir`, `fate_domain`, `valfs`, `disp_governor`, `llm_iface` |
| `val/fate_probe.wave` | 416 | 未知硬件被动探测、`fate_domain` 安全试探沙箱与驱动合成闭环 Fate Probe（id 19） | `0x2F09800..0x2F098FF` + 动态 Space `sp_alloc_sid(32)` | `fate_bus`, `math`, `space`, `fate_registry`, `fate_bidir`, `fate_domain`, `dev`, `driver`, `adapt` |
| `val/fate_mesh.wave` | 501 | 跨机异构算力织网与双轨加密融合分派 Fate Mesh（id 20，含断连无损回退） | `0x2F09900..0x2F099FF` + 动态 Space `sp_alloc_sid(32)` | `fate_bus`, `math`, `space`, `fate_registry`, `fate_bidir`, `fate_domain`, `crypto_fate`, `smp_ws`, `gpu_rtx` |
| `val/desk_wm.wave` | 109 | 模块化桌面窗口管理与动态 Surface/Compositor 桩模组 | 动态 Space Surface (`sp_alloc_sid(32)`) | `surface`, `compositor`, `disp_governor`, `fate_bidir` |
| `val/desk_bar.wave` | 81 | 模块化桌面顶栏/Dock/系统状态快照桩模组 | — | `disp_governor`, `fate_registry`, `fate_mesh`, `ai_fabric` |
| `val/desk_launcher.wave` | 76 | 模块化桌面启动器与 Space Mind/ValPkg 语义入口桩模组 | — | `space_mind`, `valpkg`, `fate_registry` |
| `val/desk_input.wave` | 81 | 模块化桌面输入路由与 IME/剪贴板/IPC 桩模组 | — | `ime`, `clipboard`, `ipc_bus` |
| `val/desk_panel.wave` | 94 | 模块化桌面控制中心与 Chronicle/画质/AI/Probe 桩模组 | — | `disp_governor`, `chronicle`, `ai_fabric`, `fate_probe` |
| `val/desk_theme.wave` | 81 | 模块化桌面主题与 2D/3D/粒子画质档位令牌桩模组 | — | `disp_governor`, `gfx2d`, `rend3d`, `particle` |
| `val/desk_shell.wave` | 453 | 模块化桌面总装调度与热重载组合总线 desk_shell（id 21） | `0x2F09A00..0x2F09AFF` + 动态 Space `sp_alloc_sid(32)` | `fate_bus`, `space`, `fate_registry`, `fate_bidir`, `fate_domain`, `disp_governor`, `desk_*` |
| `val/vec_proj.wave` | 7 | Space 向量到视口投影 | — | — |
| `val/rend3d.wave` | 249 | 三维管线 | — | `surface`, `disp_governor`, `math_gpu` |
| `val/particle.wave` | 196 | 三维粒子系统 | part_pool 动态缓冲 | `surface`, `rend3d`, `disp_governor` |
| `val/rend.wave` | 363 | 渲染器 | — | `gpu`, `hw`, `fate_app` |
| `val/unicode.wave` | 99 | UTF-8 服务（id 40） | — | `module_contract` |
| `val/font.wave` | 272 | 字体服务（id 32） | — | `gfx2d`, `surface`, `unicode`, `module_contract`, `fs` |
| `val/ime.wave` | 578 | 拼音输入法（id 34） | — | `clipboard`, `syslog`, `module_contract`, `unicode`, `font`, `gfx2d`, `surface`, `compositor`, `fs` |
| `val/wm.wave` | 229 | 窗口管理 | — | `fate_app` |
| `val/wall.wave` | 36 | 壁纸 | — | `gpu` |
| `val/panel.wave` | 251 | 菜单、搜索、任务图标与启动器 | — | `gpu`, `user` |
| `val/dfile.wave` | 88 | 桌面文件名搜索 | — | `fs`, `gpu` |
| `val/dset.wave` | 392 | 桌面设置 | — | `fs`, `user`, `gpu` |
| `val/desk.wave` | 807 | 桌面会话 | — | `fs`, `user`, `gpu`, `wm`, `wall`, `panel`, `dfile`, `dset`, `rend`, `usb`, `bt`, `office`, `fate_app`, `web`, `proc` |
| `val/web.wave` | 470 | 桌面浏览器 | web_raw 动态缓冲 | `gpu`, `http`, `fate_app` |
| `val/office.wave` | 240 | 桌面办公应用 | — | `fs`, `gpu`, `user`, `fate_app` |
| `val/shell.wave` | 2138 | Fate shell 与全部命令分派 | — | `why`, `proc`, `adapt`, `cpu`, `kernel`, `bt`, `fate_app`, `fate_global`, `task_wal`, `fate_registry`, `json`, `syslog`, `timer_svc`, `ipc_bus`, `svc_mgr`, `llm_ctrl`, `mods`, `app_runtime`, `mod_bench` |

## K. 卷上的端内编译器

| 文件 | 行数 | 核心职责 | 关键物理窗口 / 标识 | 直接依赖（use） |
|---|---:|---|---|---|
| `wavec.wave` | 3043 | Wave 自举编译器，用法 wavec in.wave out.wave；构建产物 out/wavec_bare.wave 以 /wavec.wave 写入卷 | 线性基址 0xE00000 | `layout` |

## L. 覆盖核对

- 已列入：137 个文件。
- `bare/` 与 `val/` 下 `.wave` 文件加 `bare/mkimg.c`、根目录 `wavec.wave` 共 137 个。
- 未列入：无。
- `val/module_specs/*.json` 是 12 个 live 模块的声明（见下表），由 `scripts/Generate-Modules.ps1` 生成 `val/mods_generated.wave`。

| 规格文件 | name | id | kind | 源文件 |
|---|---|---:|---:|---|
| `val/module_specs/app_compat.json` | compat | 38 | 8 | `val/app_compat.wave` |
| `val/module_specs/clipboard.json` | clip | 33 | 3 | `val/clipboard.wave` |
| `val/module_specs/cred.json` | cred | 36 | 3 | `val/cred.wave` |
| `val/module_specs/fat.json` | fat | 35 | 7 | `val/fat.wave` |
| `val/module_specs/font.json` | font | 32 | 9 | `val/font.wave` |
| `val/module_specs/ime.json` | ime | 34 | 3 | `val/ime.wave` |
| `val/module_specs/power.json` | power | 30 | 3 | `val/power.wave` |
| `val/module_specs/remote.json` | remote | 39 | 3 | `val/remote.wave` |
| `val/module_specs/rights.json` | rights | 41 | 3 | `val/rights.wave` |
| `val/module_specs/time.json` | time | 31 | 4 | `val/time.wave` |
| `val/module_specs/unicode.json` | unicode | 40 | 9 | `val/unicode.wave` |
| `val/module_specs/update.json` | update | 37 | 3 | `val/update.wave` |

其他被动登记的模块 id（源码中的 `fr_declare` 调用）：1 NET 与 2 HTTP（`http.wave`）、3 SVC（`svc_mgr.wave`）、4 TIMER（`timer_svc.wave`）、5 LOG（`syslog.wave`）、6 IPC（`ipc_bus.wave`）、7 与 8（`llm_api.wave`）、9 与 10 DISP（`disp_governor.wave`）、11 APP（`app_runtime.wave`）、12（`alg_group.wave`）、13（`compat.wave`，默认未加载按需注册）、14（`valfs.wave`，自适应维度 Space 与 ValFS）、15（`valpkg.wave`，Wave 语义包就地坍缩）、16（`chronicle.wave`，全局因果快照与时间旅行）、41（`rights.wave`）。kind 代码：1 NET、2 HTTP、3 SVC、4 TIMER、5 LOG、6 IPC、7 FS、8 APP；显示类模块使用 kind 9。

其他目录：`apps/`（14 个应用 `.wave` 及对应 `.mf` 清单）、`tools/`（19 个 shell 工具）、`gates/`（示例程序与测试文件）、`checks/`（`check.ps1` 的分模块检查脚本）、`gpu-bridge/`（宿主 GPU 桥接脚本）、`archive/legacy/`（更早的实验镜像与源码，不属于现行系统）。
