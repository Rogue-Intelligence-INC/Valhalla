# 纯 Wave 系统整体设计（先设计、再整体转）

Val-OS 的目标是系统内零 C 文件：系统逻辑全部用 Wave 写，机器原语只留汇编和编译器 `bare.*` 原语。本文件是整体设计，定稿后再按迁移顺序逐块替换 `bare/*.c`，每一步都以 `build.ps1` + `check.ps1`（`docs/ROUTE.md` 的通过标准不变）验收。

## 现状盘点

已经是 Wave 的部分（沿用其模式，不再改动接口）：

| 部分 | 文件 | 接口 |
|---|---|---|
| 页表/每核地址空间 | `val/mmu_core.wave` | `mmu_core(op,state,a,b,c,d,e)`，`--static --native-entry` |
| IDT/GDT/PIC 描述符 | `val/irq_core.wave` | `irq_core(op,a,b,c,d,e,f)` |
| ATA 主盘 | `val/ata_core.wave` | `ata_core(mode,state,lba,write,addr,mapper)` |
| PS/2 与键盘队列 | `val/ps2_core.wave` | `ps2_core(mode,state,...)` |
| AHCI/NVMe 块设备 | `val/blk_core.wave` | `blk_core(mode,state,...)` |
| GPU CPU 回退/传输 | `val/gpu_cpu.wave`、`val/gpu_transport.wave` | `gpu_core`/`gpu_transport` |
| 系统调用参数检查 | `val/ksvc_abi.wave` | `ksvc_abi(mode,state,...)` |
| 其余系统服务 | `val/vfs.wave`、`val/ksvc.wave`、`val/nsvc.wave`、`val/psvc.wave` 等 | 服务包（SVCP）装入后按寄存器约定调用，逻辑已在 Wave |

还剩的系统内 C 文件：

| 文件 | 行数 | 职责 |
|---|---|---|
| `bare/kernel.c` | 3337 | 系统调用分发、进程表/调度、fd 表与管道、Tile/Fate/GPU 分发胶水、服务包装载与进入/离开约定、用户程序装载与执行、`os_boot`/`kmain`、硬件探测、看门狗与崩溃记录 |
| `bare/cpu.c` | 211 | IRQ 分发（已转调 `irq_core`）、故障打印、AP 的 TSS 描述符（已转调 `irq_core`）、`lgdt/lidt/ltr` 与 SSE 初始化、`cpu_init` |
| `bare/smp.c` | 496 | LAPIC 读写、内核自旋锁、核占用表、INIT/SIPI 启动序列、AP 主循环、AP 系统调用入口与进出用户态的寄存器切换（裸汇编部分） |

不在系统内的宿主文件保持不变：`bare/mkimg.c`（宿主打包工具）、`bare/boot.S`、`bare/stage2.S`、`bare/start.S`、`bare/irq.S`、`bare/smp_tramp.S`、`bare/wave_native.S`，以及 wave-stage0 编译器本身。

## 设计原则

1. **沿用已验证的原生模块模式。** 每个新模块写成 `fn xxx_core op state a b c d e f`（参数超过 6 个时最后一个为 mapper 回调，照 `blk_core`），用 `--static --native-entry xxx_core` 编译，字节以 `.inc` 形式由 `bare/wave_native.S` 的 `wave_entry` 宏挂接。`build.ps1` 的原生模块列表统一追加。
2. **状态表按探测结果增长，不设写死上限。** 卷容器表已经是这个模式（起始表装满后从 extent 堆划新段并记进容器图）。处理器表、进程表、fd 表照此办理：起始段在模块状态块里，装满后从页池划新页并链接，计数与上限都来自运行时探测，不出现 `CPU_MAX` 式的常数。
3. **只在汇编层留机器原语。** 寄存器切换、入口跳板、`lretq` 返回用户态、INIT/SIPI 的跳板代码留在 `.S`；其余逻辑（判断、循环、表管理、打印）全部进 Wave。编译器已提供的 `bare.load_gdt`、`bare.load_idt`、`bare.load_tr`、`bare.load_cr0/cr3/cr4`、`bare.cr0/cr2/cr3/cr4`、`bare.sti/cli/hlt`、`bare.segments`、`bare.in8/out8/in16/out16/in32/out32`、`bare.cas32`、`bare.rdmsr/wrmsr`、`bare.tsc`、`bare.invlpg` 足够表达 `cpu.c`/`smp.c` 的非裸汇编部分，不需要先改编译器。
4. **对外行为不变。** 串口横幅（`Val boot 16` … `Val jump Wave`）、shell 命令、syscall 编号、`syscall.hw` 50–63、桌面行为全部保持，`check.ps1` 的 216 条断言就是回归门禁。

## 自适应多核设计（本系统的核心特色，不设核数上限）

现在的实现本质上已经是自适应的（`cpu.wave` 扫描 ACPI MADT 得到 APIC id 列表，逐个发 INIT/SIPI；`place_core(n)` 按运行时 `n` 评分选核），但有几处写死的 8：`smp.c` 的 `CPU_MAX 8`、`cpu.c` 的 `ap_tss[8]` 与 `cpu>=8` 检查、`kernel.c` 的 `ap_sys_regs[8][16]` 与选核循环的 `c<8`、`mmu_core.wave` 的 `cpu>=8` 拒绝与根页表公式 `0x1600000+cpu*0x8000`、`cpu.wave` 的 `cpu_ids` 32 字节缓冲与单字打印。整体转之后这些全部消失，改为：

1. **扫描。** `cpu.wave` 从 RSDP→RSDT→MADT 逐项读启用的 LAPIC 条目，数量、APIC id（读满 32 位字段，不只低字节，>255 核的 id 也正确）都来自固件，没有条目数上限。结果写进处理器表：起始段放模块的处理器表页，打头是已发现数、已上线数，随后是每核一行（APIC id、根页表物理址、栈物理址、TSS 描述符序号、忙闲标志）。
2. **按数分配。** 每核的根页表、栈、AP 中断栈从 `mmu_core` 的页池按需取页（取页动作发生时计数才增长），物理址写进处理器表行里，不再用 `基址+核号*步长` 公式——顺带消除现有公式在核号变大时与 IRQ 栈固定地址的潜在重叠。GDT 按 `9+2*(核数-1)` 项在页池中划出整表，BSP 的 TSS 占第 8 项，每个 AP 的 TSS 描述符占一对项，序号写进处理器表行。
3. **驱动选择。** `place_core(核数)`、`psvc` 的目标核、内核的忙闲标志位图（现在写在 12508 起的一排槽位）全部改读处理器表：行数即核数，`jobs` 的 CORE 列、`cpus` 的返回值与之同源。`cpus` 打印走多位小数输出（已有），启动串口的 `CPU n` 打印改多位数。
4. **退化规则。** 池子取不到页时停在上一个可用核数并继续启动（与设备清单 96 项上限、容器表增长的现有退化方式一致），串口照常打印实际上线的核数。QEMU 侧的验证阶梯：`-smp 2`（现有）→ `-smp 4` → `-smp 8` → `-smp 16` 逐级确认，APIC id 的分布以 QEMU 实际给出的为准，不预设。

## 模块映射（C 函数分组 → Wave 模块）

### `cpu_core.wave`（替代 `bare/cpu.c`）

| op | 内容 | 来源 |
|---|---|---|
| 0 | 建 BSP 的 GDT/TSS/IDT（转调现有 `irq_core` 的建表逻辑不变，`lgdt/lidt/ltr` 用 `bare.*`） | `cpu_init` |
| 1 | PIC 重映射与 PIT（同上，转调） | `cpu_init` |
| 2 | 给某个 AP 建 TSS 描述符并按处理器表返回描述符序号 | `cpu_ap_tss` |
| 3 | AP 装表：`bare.load_gdt/load_idt` + 切码段（`bare.segments`） | `cpu_ap_load` |
| 4 | IRQ 分发：故障时打印 `EXC` 行并走回调表，时钟/键盘/看门狗/桌面泵的回调指针由 `start.S` 所在汇编层传入 | `irq_dispatch`、`irq_fault` |
| 5 | `cpu_ticks`、`cpu_halt`（`bare.hlt` 循环）、`cpu_reboot`（`bare.out8(0x64,0xFE)`） | 同名函数 |

SSE 初始化（CR0/CR4 位）用 `bare.cr0/bare.load_cr0`、`bare.cr4/bare.load_cr4` 表达。`isr0`–`isr49` 仍由 `bare/irq.S` 提供。

### `smp_core.wave`（替代 `bare/smp.c` 的非裸汇编部分）

| op | 内容 | 来源 |
|---|---|---|
| 0 | LAPIC 寄存器读写（MMIO 经 `mmu_map` 映射后 peek/poke）、等待定时器、延时循环 | `lapic_read/write/wait`、`delay_loops` |
| 1 | 内核自旋锁获取/释放/全释放/深度（`bare.cas32` 实现无交换语义的 test-and-set 需要配合 `bare.pause` 自旋，这是现有 `kern_lock` 的等价写法） | `kern_lock/unlock/release_all/depth` |
| 2 | 处理器表初始化：安装跳板（把 `smp_tramp` 字节写入 0x7000 区并patch GDT 地址）、记录 BSP | `smp_prepare`、`write_tramp_gdt` |
| 3 | 启动一个核：INIT、延时、SIPI×2、等待上线标志（超时按现状 1000000 次自旋） | `smp_start` |
| 4 | AP 落地后的主循环逻辑：角度程（执行已派作业走 `bare.call` 调到约定入口、空闲时 `bare.hlt` 等中断）、记录每核系统调用寄存器列（表行随核数增长） | `ap_loop`、`ap_entry`、`ap_sys_regs` 管理 |
| 5 | 核占用表：`core_free/assign/release`、`proc_ap_slot/state`（直读处理器表行） | 同名函数 |

留在汇编里的部分：`ap_enter_user`、`ap_resume_user` 的寄存器装载与跳转、`ap_syscall_entry` 的入栈约定、`ap_park_land` 的落点，收进 `bare/smp_tramp.S`；Wave 侧用 `bare.call` 或约定的函数指针进入。

### `boot_core.wave`（替代 `kernel.c` 的 `kmain`/`os_boot`/`hw_probe`/`svc_boot`/`tsc_calibrate`）

启动入口由 `bare/start.S` 直接跳到 `boot_wave_abi`（新挂接的原生入口），参数带入镜像布局常量（内核加载址、Wave 系统二进制入口、卷位置，由 `mkimg` 的链接布局决定，不在 Wave 里写死）。内部顺序与现状一致：校准 TSC（`bare.tsc` + PIT 端口计时）→ `cpu_core` 建表开中断 → 打印 `IDT ready` → GPU 探测（照 `gpu_transport` 约定）→ 磁盘后端探测（ATA 优先，无则 AHCI/NVMe，打印 `Disk ata/ahci/nvme`）→ 装各服务包并打印 `SVC/VFS/KSVC/NSVC/PSVC wave` → 跳转 Wave 系统入口（打印 `Val jump Wave`）。

### `tile_core.wave` / `fate_core.wave`（替代分发胶水）

`wave_tile_dispatch`、`wave_fate_dispatch` 及 `tile_pool_score/select/alloc`、`clamp1000` 搬进两个原生模块，状态为各自服务的 Tile/Fate 内存列（槽位基址由调用方参数给入，与现在 `tile_slot/fate_slot` 的列布局一致），行为不变。

### `fd_core.wave`（替代 fd 表与管道）

fd 表、每 fd 的节点/偏移、管道缓冲与读写、`stdio_restore` 搬入；表按打开数从页池增长（同容器表模式）。文件开关本身仍经 `vfs_ask` 走 Wave 服务包。

### `proc_core.wave`（替代进程管理全部分）

进程表（起始段 + 按需增长，后台作业数决定增长）、`proc_alloc`、`proc_pick_core`（读处理器表行数与忙闲列，Fate 字段经 `psvc` 服务包）、时间片与信号（经 `psvc`）、子进程寄存器列的保存/恢复逻辑、缺页与故障的处置决策、`nest_restore` 的状态清理。寄存器现场的切换（`enter_user`、`restore_child_now`、`idle_save/back`、`resume_parent_now`、AP 进出用户态）是纯寄存器搬运，收进 `bare/wave_native.S` 的汇编段；Wave 侧维护每槽位的寄存器列（列长 16 不变）并以约定指针参数交出。

### `sys_core.wave`（替代系统调用分发与服务包胶水）

`syscall_dispatch` 表与全部 `syscall_*` 处理函数、用户地址校验（转调已有 `ksvc_abi`）、`sys_exec`/`load_wave_file`（WAVE 头校验、独立地址空间装入）、各服务包进入/离开的寄存器约定（`ksvc_enter/leave`、`vfs_enter/leave`、`nsvc_enter/leave`、`psvc_enter/leave` 的裸汇编收进 `.S`，决策逻辑如 `ksvc_decide`、`vfs_ask` 的参数组装、`nsvc_ask`/`psvc_ask` 的重试搬进 Wave）。硬件类系统调用 50–79 的分组（网络经 `nsvc`、GPU 经 `gpu_transport`、探测经 `hw` 服务）保持编号不变。

## 迁移顺序与验收

每个步骤完成后必须 `build.ps1` 通过且 `check.ps1` 八阶段全绿、全程无 `EXC`，才进行下一步；`docs/ROUTE.md` 的通过标准（启动链、shell、root/guest、磁盘三后端、桌面、持久化）在每一步原样适用。

1. `cpu_core.wave`：替换 `cpu.c`。`irq.S` 的入口调用对象从 C 的 `irq_dispatch` 换成 Wave 入口。
2. `smp_core.wave` + 处理器表：替换 `smp.c` 的非裸汇编部分，`CPU_MAX`、固定公式址、`ap_tss[8]` 一并消失。本步把 `check.ps1` 的多核阶段从 `-smp 2` 升到 `-smp 4`。
3. `boot_core.wave`：替换启动尾巴，`start.S` 直跳 Wave。
4. `tile_core.wave`、`fate_core.wave`、`fd_core.wave`：替换三段分发胶水。
5. `proc_core.wave`：替换进程管理，裸汇编切换收进 `.S`。
6. `sys_core.wave`：替换分发主体，`kernel.c` 删除。最后全仓搜索确认 `bare/` 下无 `.c`（`mkimg.c` 是宿主工具，按上表保留并在此注明）。

## 风险与对策

- **AP 启动时序敏感**：INIT/SIPI 的延时与重试次数、跳板 GDT 的自修改都保留现有数值搬进 Wave，不在迁移时调参。
- **入口寄存器约定**：原生模块的入参顺序（op、state、a、b、c、d、e、mapper）与 `wave_native.S` 现有宏对齐，每加一个模块在同一文件里加对应宏，不改既有挂接。
- **服务包调用约定**：`ksvc/vfs/nsvc/psvc` 的进入/离开是寄存器级约定，迁移时只搬决策逻辑，裸汇编原样收进 `.S`。
- **页表地址变更**：每核根页表改分配制后，`mmu_ap_cr3` 返回处理器表行里的地址；切换 CR3 的裸汇编（`bare.load_cr3`）用 `module` 侧给出的物理址。
- **核数超过 255 的 APIC id**：MADT 的 LAPIC 条目按 32 位读，矩阵按处理器表行索引，不用 APIC id 作数组下标。

## 非目标

- 不改 Wave 语言与编译器（`bare.*` 原语已齐）；宿主侧 `wave0.exe`、运行时不在本次范围。
- 不改卷格式、syscall 编号、桌面与 shell 的对外行为。
- `mkimg.c` 是宿主打包工具，不属于系统内代码，保留 C（若将来要宿主侧也纯 Wave，另行设计）。
