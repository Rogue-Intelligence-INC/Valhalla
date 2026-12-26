# Val-OS 统一 Fate 架构与里程碑记录（P0–P5 + Phase A–C）

本文记录 Val-OS 从统一 Fate 架构改造（P0–P5）到 Phase A、B、C 的设计、物理内存布局、内核/用户层分工、GPU 传输实测、韧性与自优化结果，以及 `fatebus` 命令。系统总览见 [`../README.md`](../README.md)，默认验证路线见 [`ROUTE.md`](ROUTE.md)，功能清单见 [`FEATURES.md`](FEATURES.md)。

记录日期：2026-12-26。下文的实测数字来自 joulywin（宿主 RTX 4090）上的 QEMU 验收；本次文档整理没有重新跑构建或门禁，体积取自当前 `out/` 产物。

## 1. 设计原则

- **统一 Fate** 指统一的代数、契约和可验证性，不是中央调度瓶颈；执行、状态和资源所有权可以分散。
- **Fate-0** 保证系统始终能安全运行（Ring 0 物理真相、边界、安全回退）；**Fate-1** 决定怎样运行得更好（隔离的系统服务层）。Fate-0 不承担复杂的动态驱动生成、复杂观测处理或在线优化。
- **每一层都能闭环自优化**：Fate-0、Fate-1、Fate-2 和 Math/GPU 各自走「观测 → 评估 → 调参/专门化 → 验证 → 退化则回滚」，层间通过 FateBus 协调，而不是只靠自上而下的控制。
- **GPU 是加速手段，不是前提**：CPU 与 GPU 后端共享算子语义，结果、精度和失败处理都可验证；没有 GPU 时 Fate 仍保持完整求解语义。
- **Space、Fate、Voyager、Mathematics 是不可分割的一组模块**，整体原生支持 GPU 加速。
- 四元素（BlackHole、MeshBrain、MultiNova、BaseForce）是能力等价的元系统/场，可以同时组合作用在不同关系域上；局部 Fate 求解它们之间的组织关系，而不是在其中选一个互斥模式。

## 2. 系统架构

### 2.1 分层

| 层 | 职责 | 主要文件 |
|---|---|---|
| Fate-0 | Ring 0 物理真相、边界检查、安全回退 | `bare/*`、`val/proc_core.wave`、`val/tile_core.wave`、`val/fate_core.wave` |
| FateBus | 去中心化总线：Directory、H-Block、每核 O-Ring、P-DoubleBuf、Cert-Block | `val/fate_bus.wave` |
| Fate-1 | Space、可组合四元素、Mathematics、Voyager、W^X Wave Collapse、全局常驻调度 | `val/space.wave`、`val/math.wave`、`val/math_gpu.wave`、`val/voyager.wave`、`val/collapse.wave`、`val/fate_global.wave` |
| Fate-2 | 应用层统一门面：rend、wm、desk、shell、web、office | `val/fate_app.wave` |
| 上层代数 | 原生 Wave 方程库与成本/所有权/重放代数 | `val/eq_lib.wave`、`val/fate_algebra.wave` |
| 持久化与韧性 | 多扇区 Task WAL、自适应记忆、崩溃自愈、硬件重绑定、UI 冻结/解冻、离线重放 | `val/task_wal.wave` |

### 2.2 FateBus

- **Directory Page**：魔数 `0x46425553`（"FBUS"），保存各区域指针，以及 APIC id → O-Ring 槽位查找表（`+0x100`，256 × u32）。
- **H-Block**：不可变的硬件真相快照。`bare/stage2.wave` 在 BIOS 阶段把 E820 收集到 `0x5000..0x5FFF`（魔数 `0x45383230`），H-Block 把它规范化为最多 64 个互不相交、已排序的可用区间；E820 不可用时回退 CMOS。Phase B 的硬件重绑定以 H-Block 的硬件指纹为依据。
- **每核 O-Ring**：64 × 4 KiB 无锁环形页，严格按真实 APIC id 经 Directory 查找表索引，各核写入互不争用同一页。
- **P-DoubleBuf**：双缓冲策略区，采用显式四步原子发布协议 **prepare → validate → publish → retire**。
- **Cert-Block**：每个域一份独立的 64 字节证书（`+0` domain_id、`+4` flags、`+8` used …）。P0–P5 完成后共 8 个 Cert-Block 域，验收要求全部 `viol=0`。

### 2.3 Space：逻辑空间、物理实现与有效维度

`val/space.wave` 严格区分三个概念：

1. **Logical Space**：区域 ID、`logical_span`、`logical_used`、`neighbor_mask`、`gen`、`readers`。
2. **Physical Realization**：互不相交的 4 KiB 物理块（extent 链表），逻辑空间可以非连续地独立增长，不与相邻空间冲突。后备池为 `0x2F60000..0x2FFFFFF`（640 KiB = 160 × 4 KiB），并经 H-Block 的 `low_ram_end` 认证。
3. **Effective Dimension `d_eff_x1000`**：连续定点值（1000 = 1.000），由多尺度占用、离散度、连通性和均衡度计算，连续地参与四元素求解，不用硬编码模式阈值。

四元素以 `active_q` 位掩码（`0x1..0xF`）加总和为 1000 的连续权重共同作用。`val/place.wave` 与 `val/tile_core.wave` 已改为由 Space 支撑的放置：逻辑空间 0..3 通过互不相交的物理块独立增长，`readers == 0` 时按代回收。

### 2.4 Voyager、Mathematics 与 MathGPU

- **Mathematics**（`val/math.wave`）：纯确定性定点算子（1000 缩放），纯 CPU 算子放在这里，使 Ring-0 静态模块（如 `tile_core`）保持很小，且早期启动不调用 Wave GPU 内建。
- **MathGPU**（`val/math_gpu.wave`）：真实 GPU 计算派发与自优化循环，运行在 `out/val.wave`。模式 0 = 仅 CPU 回退，1 = Val-OS `0xE0000` GPU 计算槽（QEMU `backend=4`），2 = 宿主 CUDA worker（`backend=2`）。
- **Voyager**（`val/voyager.wave`）：由 O-Ring 观测引导的有界探索、参数专门化与安全回滚。已验证参数组在 `0x2F0C080`，候选试验组在 `0x2F0C0C0`。P3 验收中得分从 1318 提升到 1942，回滚 2 次，violations=0。Gate 0 会读取 Phase B 的候选黑名单，拒绝复用曾导致故障的候选签名。

### 2.5 五阶段 W^X Wave Collapse

`val/collapse.wave` 实现动态专门化流水线：

1. 已验证的协议骨架（未知/探测到的硬件只映射到已验证骨架，探测结果不能直接变成内核代码）；
2. Voyager / Fate 参数专门化（读取 `0x2F0C080` 的已验证记录）；
3. 在 RW+NX 的非活动暂存槽中生成 Wave 代码（`perm_w=1, perm_x=0`）；
4. 结构操作码 / ABI / 边界 / W^X 校验，然后原子地把 RW+NX 翻转为 RX（`perm_w=0, perm_x=1`）；
5. 原子发布，等 `inflight == 0` 后退休旧代，支持回滚到已验证的 RX 代，并同步 FateBus。

P4 验收：`hw_native` op 90 执行，`last_exec=333`、`rejected=1`、`rollbacks=1`、`violations=0`。

### 2.6 Fate-1 全局调度与 Fate-2 门面

- `val/fate_global.wave`：常驻全局 Fate-1 编排器。排空所有每核 O-Ring，求解连续的 Space `d_eff` 与四元素权重，运行有界 Voyager 探索与回滚，只在确有改进时触发 W^X Wave Collapse 重新专门化，并经四步 P-DoubleBuf 原子发布。
- `val/fate_app.wave`：Fate-2 统一应用层门面，子系统位掩码：`0x01` rend、`0x02` wm、`0x04` desk、`0x08` shell、`0x10` web、`0x20` office；六个全部绑定时 `bound_mask=0x3F`。shell 由此获得 `fatebus` 命令。

### 2.7 原生 Wave 方程库与上层代数（Phase A）

- `val/eq_lib.wave`：纯确定性定点、零堆分配的方程库，把 Voyager 已知方程库中的分类、异常和盈亏平衡规则改写为运行时调度与卸载决策。序列类别：0 未知、1 常量、2 线性、3 二次、4 周期、5 单调上升、6 单调下降。
- `val/fate_algebra.wave`：上层成本、所有权与独立重放代数。`FateAlgebraMeta` 保存 CPU/GPU/桥接耗时 EMA、盈亏平衡点 `n*`、`unified_min_batch`、序列类别、异常分数、弃权与重放计数等。小规模运算（`logical_n < unified_min_batch`）明确弃权并留在 CPU；带 `i64` 溢出守卫；宿主延迟尖峰会被 `eq_variance_anomaly` 识别并触发保护性弃权。

### 2.8 Task WAL（Phase B/C）

`val/task_wal.wave` 编译进 `out/val.wave`，负责多扇区任务日志、自适应记忆持久化、崩溃自愈、硬件重绑定，以及 Phase C 的 UI 冻结/解冻和 Voyager 离线重放。磁盘上使用 `/var/fate/` 下的 A/B 双槽文件，每个槽 1024 B 并带 Adler32 校验：`wal_a.bin`/`wal_b.bin`、`adapt_a.bin`/`adapt_b.bin`、`ui_a.bin`/`ui_b.bin`。

## 3. 已核对的物理内存图 `[0x2F00000, 0x3000000)`

该窗口位于 `MMU_POOL_END = 0x2F00000` 与 `KSVC_CODE = 0x3000000` 之间；按需页分配区 `[0x2C00000, 0x2F00000)` 与之不相交。所有 64 位字段均 8 字节对齐。

| 物理范围 | 内容 | 文件 |
|---|---|---|
| `0x2F00000..0x2F00FFF` | Directory Page（"FBUS"，APIC id → O-Ring 查找表） | `val/fate_bus.wave` |
| `0x2F01000..0x2F02FFF` | H-Block（8 KiB，硬件真相 + E820 区间） | `val/fate_bus.wave` |
| `0x2F03000..0x2F033FF` | FateGlobal 头部与 64 个 O-Ring 游标（`+0x100..+0x2FF`） | `val/fate_global.wave` |
| `0x2F03400..0x2F035FF` | Task WAL 状态（"TWAL"） | `val/task_wal.wave` |
| `0x2F03600..0x2F037FF` | 自适应/自愈/重绑定状态（"FADP"），`+256..+383` 为 16 项候选黑名单 | `val/task_wal.wave` |
| `0x2F04000..0x2F07FFF` | P-DoubleBuf（16 KiB，四步发布） | `val/fate_bus.wave` |
| `0x2F08000..0x2F0BFFF` | Cert-Block（16 KiB，每域 64 B 证书） | `val/fate_bus.wave` |
| `0x2F0C000..0x2F0DFFF` | Voyager（8 KiB）；`0x2F0C080` 已验证参数组，`0x2F0C0C0` 候选组 | `val/voyager.wave` |
| `0x2F0C100..0x2F0C13F` | Voyager 离线重放元数据 | `val/task_wal.wave` |
| `0x2F0E000..0x2F0E0FF` | Mathematics 状态头 | `val/math.wave`、`val/math_gpu.wave` |
| `0x2F0E400..0x2F0E5FF` | FateAlgebraMeta（512 B，"FALG"） | `val/fate_algebra.wave` |
| `0x2F0E600..0x2F0E6FF` | 最近 GPU 延迟环（16 × i64） | `val/fate_algebra.wave` |
| `0x2F0F000..0x2F0F0FF` | Wave Collapse 目录头（"WCOL"） | `val/collapse.wave` |
| `0x2F0F100..0x2F0F1FF` | Wave Collapse 槽 0/1 描述符（各 128 B） | `val/collapse.wave` |
| `0x2F0F400..0x2F0FBFF` | Wave Collapse 槽 0/1 代码缓冲（各 1 KiB，双缓冲） | `val/collapse.wave` |
| `0x2F0FC00..0x2F0FFFF` | Fate-2 门面（"FAPP"）、子系统槽与自优化状态 | `val/fate_app.wave` |
| `0x2F0FD80..0x2F0FDFF` | Fate-2 UI 冻结/解冻元数据 | `val/task_wal.wave` |
| `0x2F10000..0x2F4FFFF` | 每核 O-Ring 表（64 × 4 KiB = 256 KiB） | `val/fate_bus.wave` |
| `0x2F50000..0x2F500FF` | Space 根头部（128 B，"SPAC"） | `val/space.wave` |
| `0x2F50100..0x2F510FF` | 32 个逻辑空间描述符（`+0x100` 起，各 128 B） | `val/space.wave` |
| `0x2F52000..0x2F53FFF` | 256 个物理 extent 描述符（`+0x2000` 起，各 32 B） | `val/space.wave` |
| `0x2F54000..0x2F547FF` | Space 卸载元数据表（32 × 64 B） | `val/space.wave` |
| `0x2F56000..0x2F58FFF` | Virtio-Serial RX virtqueue（Q0） | `val/gpu_transport.wave` |
| `0x2F59000..0x2F5BFFF` | Virtio-Serial TX virtqueue（Q1） | `val/gpu_transport.wave` |
| `0x2F5FF00..0x2F5FF3F` | vring 元数据（rx/tx 队列大小、used 偏移、avail、used） | `val/gpu_transport.wave` |
| `0x2F60000..0x2FFFFFF` | Space 物理块后备池（640 KiB = 160 × 4 KiB） | `val/space.wave` |

说明：`val/space.wave` 文件头注释把 `0x2F50000..0x2F5FFFF` 整体写作 Space 区域，但按描述符数量计算，Space 实际只占用到 `0x2F547FF`，因此与 `0x2F56000` 起的 Virtio-Serial DMA 队列没有重叠。后续若扩展 Space 元数据，应避开 `0x2F56000..0x2F5FFFF`。

## 4. 内核与用户层分工

| 产物 | 大小 | 说明 |
|---|---|---|
| `out/valkern.bin` | `451,872` B（`441.28` KiB） | Ring-0 机器内核 + 21 个静态原生 Wave 模块 |
| `out/val.wave` | `1,621,853` B | 系统服务与上层逻辑，从卷装载 |

BIOS 把内核装在 `0x20000`，页表在 `0x90000`，因此 `bare/image.wave` 要求内核不超过 `0x70000` = `458,752` B（448 KiB）。当前余量 `6,880` B。

`build.ps1` 以 `--static --native-entry` 编入内核的模块：`kernel_native`、`hw_native`、`gpu_native`、`vfs_native`、`gpu_cpu`、`gpu_transport`、`ksvc_abi`、`mmu_core`、`cpu_core`、`smp_core`、`irq_core`、`ata_core`、`ps2_core`、`blk_core`、`tile_core`、`table_arena`、`fate_core`、`fd_core`、`boot_core`、`proc_core`、`sys_core`。

按 `out/valkern.map` 估算的内核内嵌镜像大小（相邻符号间距）：

| 内嵌镜像 | 约字节 |
|---|---|
| `proc_core` | 100,976 |
| `tile_core` | 69,808 |
| `smp_core` | 28,432 |
| `hw_native` | 23,424 |
| `sys_core` | 23,184 |
| `kernel_native` | 19,920 |
| `gpu_native` | 19,776 |
| `boot_core` | 18,640 |
| `fd_core` | 18,624 |
| `vfs_native` | 16,832 |
| `cpu_core` | 16,160 |
| `gpu_transport` | 15,120 |
| 机器层入口与表（`_start` 之前段） | 约 17,500 |

P0–P5 与 Phase A–C 新增的上层模块（`space`、`voyager`、`collapse`、`fate_app`、`fate_global`、`math`、`math_gpu`、`eq_lib`、`fate_algebra`、`task_wal`）都在 `out/val.wave`，不占内核体积；内核增长主要来自 `gpu_transport`（Virtio-Serial DMA）、`gpu_native`、`proc_core`、`tile_core` 等静态模块的改动。

## 5. GPU 传输与 RTX 4090 实测

### 5.1 通道

- **COM2 16550 PIO**（`tr=com2`）：原有通道，Phase A 加入 RX 排空、有界自动 resync 和约 500 ms 超时收敛。
- **Virtio-Serial DMA 环**（`virtio-serial-pci`，`1af4:1003`，`tr=vring`）：Phase C 引入。Windows 版 QEMU 11.2.0 没有编入依赖 POSIX `shm_open` 的 `ivshmem-plain`，因此改用 QEMU 原生支持的 virtio-serial，以 virtqueue DMA 整包传输，零字节 PIO。设备不存在时自动无感回退到 COM2。
- 宿主侧桥接：`gpu-bridge/gpu_vring_bridge.py`（virtio-serial 通道）与 `gpu-bridge/gpu_log_proxy.py`（COM2 通道），都把 `WAVEGPUJ`/`WAVEGPUR` 协议转发到本机 `wave_gpud`（端口 5577）并记录每个作业的耗时。
- `wave_gpu_dispatch` 使用独立的 `g_gpu_lock`，不再占用全局 `kern_lock`。
- `gpu_min_batch` 经 `0xE0000` 槽位与上层 `unified_min_batch` 统一为 64。

### 5.2 延迟对比（同一内核、同一 RTX 4090，Guest 侧 `MathGPU us`）

| 传输通道 | `fatebus` 标识 | Guest 实测延迟 | 正确性 | 相对速度 |
|---|---|---|---|---|
| COM2 16550 PIO（回退） | `tr=com2` | `15,871 us`（`15.87 ms`） | `equiv=1 mism=0 err=0` | 1.0× |
| Virtio-Serial DMA 环 | `tr=vring` | `794–991 us`（`0.79–0.99 ms`） | `equiv=1 mism=0 err=0` | 约 16×–20× |

宿主桥接本身的传输开销约 `36–71 us`，`gpu_vring_bridge.py` 记录 `20/20` 作业 `errors=0`。

### 5.3 容量感知批量派发（Phase A）

移除了 `n=4 → 64` 的补零做法和 `mul+sum` 两次 RPC 的拆分，改为 16 个候选 × 4 维的真实 64-lane 批量 `gpu.dot`。每个 epoch 的 RPC 从 7 次降到 **1.0 次**，总作业 101 → 14，`errors=0`、`equiv=1 mism=0`、`fallback_test=1`。一次宿主尖峰（`us=321310`）被 `eq_variance_anomaly` 报为 `anom=1000` 并自动保护性弃权。

## 6. 里程碑记录

### 6.1 P0–P5：统一 Fate 架构

| 阶段 | 内容 | 验收 |
|---|---|---|
| P0 | 修复 `pr_h_certify` 64 位重叠、`pr_ram_limit` 差一错误、CMOS 注释 | 通过 |
| P1 | BIOS E820 收集 + 去中心化 FateBus（Directory、H-Block、每核 O-Ring、P-DoubleBuf、Cert-Block）；修复 `bare/sys_entry.wave` 启动 `EXC 0e` | 128 MiB / 512 MiB / 4 GiB QEMU 通过 |
| P2 | Space（逻辑/物理/`d_eff`）+ 可组合四元素 + Tile 集成，`readers == 0` 按代回收 | 128 MiB / 512 MiB 通过，零违规 |
| P3 | 局部 Fate + Mathematics（`equiv_ok=1`）+ Voyager 有界探索与回滚 | 128 MiB / 512 MiB 通过 |
| P4 | adapt + 五阶段 W^X 校验 Wave Collapse | 128 MiB / 512 MiB 通过 |
| P5 | WM / Render / Desk / Shell / Web / Office 全面接入，新增 `fatebus` 命令 | `bound_mask=0x3F`，通过 |

P0–P5 之后又完成：修复 fs 与 4 核并发门禁（BSP 每槽用户栈隔离、AP `svc_syscall_entry` 拆分、syscall/tick 锁与 `cur_regs` 约束）；加入常驻全局 Fate-1 与各层闭环自优化；经 COM2 接通宿主 RTX 4090 CUDA 桥（`mode=2 backend=2 vendor=4318`，101/101 作业 `ok=1`，`mism=0`）。

### 6.2 Phase A（Step 1–3）

- **Step 1 桥接拆锁与重同步**：`wave_gpu_dispatch` 从全局 `kern_lock` 拆到独立 `g_gpu_lock`；`gpu_min_batch=64` 经 `0xE0000` 槽位与上层统一；COM2 加入 RX 排空、有界自动 resync 与 500 ms 超时收敛。
- **Step 2 原生 Wave 方程库与上层代数**：新增 `val/eq_lib.wave`、`val/fate_algebra.wave`。
- **Step 3 容量感知批量 GPU 派发**：真实 64-lane 批量 `gpu.dot`，每 epoch 1.0 次 RPC。
- 结果：`out/valkern.bin = 437,312` B；`boot`/`fs`/`process`/`concurrency` 四门禁通过；8 个 Cert-Block 域 `viol=0`。

### 6.3 Phase B（Step 4–6）

- **Step 4 VFS 加固 + 多扇区 Task WAL**：`val/vfs.wave` 的 `vfs_journal_commit` 与 `vfs_journal_replay` 现在检查 `vfs_vol_wr` 的返回值；新增 `val/task_wal.wave`，A/B 双槽、Adler32、`io_idempotency_key` 幂等去重、撕裂写容错。
- **Step 5 动态卸载 + 断电自动续跑 + 自适应记忆持久化**：`readers == 0` 空闲卸载（`generation++`）、单页快速路径、按需无损重载校验（`sp_off=3 sp_rel=1 sp_ver=1 fp_hits=1`、`wc_off=1 wc_rel=1`）。
  - 断电强杀实测：`fatebus task start` 运行到 `task=101 step=8/20 acc=25864` 时强制结束 QEMU；重启后自动输出 `[FatePersist] restored adapt_seq=1`、`[FateWAL] resumed task=101`、`[FateWAL] completed task=101`，最终 `step=20/20 acc=66926`，`resumed=12 dedup=1 torn=0`。
- **Step 6 崩溃自愈回滚 + 热换硬件重绑定**：
  - `fatebus crashsim` 后重启，自动 `[FateHeal] rolled back gen=13`，回到 `last_good=12`，故障候选签名写入持久黑名单（`Heal rb=1 bl=1`），Voyager Gate 0 拦截复用。
  - 同一张盘去掉 RTX 4090 COM2 桥接并把 `-smp 4` 改为 `-smp 2`，自动检出 `[FateRebind] hw_fp changed` 并切换 `mode=1`（`Rebind=1`），逻辑 Space（`d_eff=1624`）与 Task WAL（`task=101 step=20/20 acc=66926`）完整保留。
- 结果：`out/valkern.bin = 442,960` B；四门禁通过，全域 `viol=0`。

### 6.4 Phase C

- **C1 Virtio-Serial DMA 环**：见第 5 节，Guest 侧延迟 `794–991 us`。
- **C2 Fate-2 工作区冻结/解冻**：`fatebus ui focus`（`focus=5 mask=63 lgen=1`）→ `fatebus ui freeze`（`ui_seq=1 lgen=2`，写入 `/var/fate/ui_a.bin` 与 `ui_b.bin`）→ 强制结束 QEMU → 重启自动输出 `[FateUI] thawed ui_seq=1`，恢复 `mask=63 focus=5 lgen=2`。
- **C3 Voyager 离线 WAL 重放 + COM2 自动回退**：`fatebus replay` 输出 `[VoyagerReplay] runs=1 wins=0 cls=6 anom=1000 score=1942 -> 1942`，遵守 Gate 0 黑名单与 P-DoubleBuf，`viol=0`；去掉 `virtio-serial-pci` 启动后自动切回 `tr=com2`（`equiv=1 mism=0`）并正常解冻 FateUI。
- 结果：`out/valkern.bin = 451,872` B（`441.28` KiB），`out/val.wave = 1,621,853` B；四门禁通过，全域 `viol=0`。

## 7. `fatebus` 命令参考

| 命令 | 作用 |
|---|---|
| `fatebus` | 绑定 shell 到 Fate-2，同步证书并输出 FateBus / MathGPU 状态 |
| `fatebus fallback` | 运行 MathGPU 回退测试，输出 `MathGPU fallback_test=` |
| `fatebus wal` | 输出 Task WAL 状态 |
| `fatebus task start` | 启动演示任务并逐步写入 WAL |
| `fatebus task step` | 手动推进演示任务一步 |
| `fatebus task status` | 输出演示任务状态 |
| `fatebus offload` | 演练 Space / Wave Collapse 动态卸载、单页快速路径与无损重载 |
| `fatebus crashsim` | 布置一次模拟崩溃，重启后触发自愈回滚与黑名单 |
| `fatebus ui focus` | 设置 Fate-2 工作区焦点（`focus=5`） |
| `fatebus ui freeze` | 把 Fate-2 工作区快照写入 A/B 双槽 |
| `fatebus ui thaw` | 从 A/B 双槽恢复 Fate-2 工作区（启动时也会自动解冻） |
| `fatebus replay` | Voyager 离线 WAL 确定性重放 |

子命令按前几个字符匹配：`fallback` 以 `fal` 开头，`wal` 以 `wal` 开头，`offload` 以 `off` 开头，`crashsim` 以 `cra` 开头，`replay` 以 `rep` 开头；`ui` 的子命令 `freeze`/`thaw`/`focus` 分别按 `fr`/`th`/`fo` 匹配；`task` 的 `start`/`step`/`status` 按字符位置区分。

## 8. 下一步：Phase D

最终规格优化、在代码层加入 LLM API 接口与控制面、桌面与代码层打通。现状盘点见本次审计记录；实现前需要先为 `valkern.bin` 腾出余量（当前仅剩 `6,880` B）。
