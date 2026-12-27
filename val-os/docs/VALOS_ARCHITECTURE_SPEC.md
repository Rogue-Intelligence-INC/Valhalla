# Val-OS 架构说明书（Spec）

> 状态：草案（用于多模型评审/收敛思路）  
> 日期：2026-12-27  
> 适用代码基线：`C:\Users\jouly\Ai\rogue-products\Valhalla\val-os`，分支 `checkpoint/val-os-wave-native`（HEAD=`027747b`，clean checkpoint=`f3b598d`；当前工作树存在未提交的 Fate/服务/显示扩展变更，见 §13）。  
> 本文是**规范性说明**：定义层次、边界、不变量、内存契约与扩展规则。配套解读见 `docs/VALOS_ARCHITECTURE_EXPLAINER.md`。

---

## 0. 一句话定义

Val-OS 是一个 **Fate 驱动的确定性操作系统**：以 Ring-0 物理真相为根，以 FateBus 作为去中心化协调面，以“观测 → 评估 → 专门化/调参 → 验证 → 提交/回滚”的闭环代数统一 CPU/GPU/内存/显示/服务/LLM 等资源的治理；GPU 是可选加速器而非前提，UI 是语义场景的确定性合成而非固定皮肤。

---

## 1. 设计公理（Normative）

1. **统一 Fate = 统一代数/契约/可验证性，不是中央调度瓶颈。** 执行、状态、资源所有权可分散；协调通过共享契约与证书完成。
2. **Fate-0 是安全根。** Ring 0 只持有物理真相、边界检查与安全回退；不承担复杂动态代码生成、复杂观测处理或在线优化。
3. **每层可闭环自优化。** Fate-0/1/2/Math-GPU/Display 各自 `observe -> evaluate -> specialize/tune -> verify -> commit|rollback`；跨层只经 FateBus 协调。
4. **GPU 可选且语义等价。** CPU/GPU 共享算子语义；结果、精度、失败路径可验证；无 GPU 时保持完整求解语义（降级不失正确性）。
5. **探测不得直接变代码。** 未知/新硬件只能映射到已验证协议骨架；探测结果只产出参数/绑定事实，不产出内核执行体。
6. **W^X 与原子发布。** 动态专门化代码：非活动槽 RW+NX 生成 → 结构/ABI/边界/W^X 校验 → 翻转为 RX → 原子发布 → inflight==0 再退休旧代 → 失败回滚。
7. **确定性代数闭合。** 资源类 `P_k=(D,I,K,F,W,R,T,C_k)`：硬件身份索引 `I`、单提交点 `K`、写序 `W`、代际视图 `R`、静默回收 `T`、证书 `C_k(used,cap,max,gen,violations,reclaims,...)`。界 `B` 由硬件探测 `H` 导出（`Feasible(H)->B`），Fate 只在 `B` 内求序 `θ/Π`。
8. **降级不破坏不变量。** 任何节流/卸载/冻结/离线/无 GPU/坏候选，只影响性能或效果，不破坏安全、正确性、可恢复性。

---

## 2. 分层模型

| 层 | 权限/位置 | 职责 | 禁止事项 | 代表模块 |
|---|---|---|---|---|
| 机器/引导层 | BIOS/Ring0 汇编入口 | 启动、A20/E820/页表/模式切换、AP 引导、最小设备可达 | 业务策略、动态优化 | `bare/boot.wave`, `bare/stage2.wave`, `bare/ap.wave`, `bare/entry.wave` |
| Fate-0 | Ring 0 内核静态原生 | 物理真相、内存/任务/FD/Tile/中断/CPU/SMP/系统调用、边界检查、安全回退 | 复杂在线优化、动态代码生成、复杂观测语义 | `bare/sys_entry.wave`, `bare/proc.wave`, `val/proc_core.wave`, `val/tile_core.wave`, `val/mmu_core.wave`, `val/smp_core.wave`, `val/irq_core.wave`, `val/fd_core.wave`, `val/sys_core.wave`, `val/hw_native.wave`, `val/kernel_native.wave` |
| FateBus | 共享物理契约页 | 去中心化协调面：Directory/H-Block/O-Ring/P-DoubleBuf/Cert | 成为执行瓶颈；持有业务状态机 | `val/fate_bus.wave` |
| Fate-1 | 系统服务层（Wave） | Space/四元素/Mathematics/Voyager/Collapse/全局编排/持久化/硬件重绑定/离线重放 | 绕过 Fate-0 边界直接宣称真相；直接把探测变代码 | `val/space.wave`, `val/fate_algebra.wave`, `val/math.wave`, `val/math_gpu.wave`, `val/voyager.wave`, `val/collapse.wave`, `val/fate_global.wave`, `val/task_wal.wave`, `val/eq_lib.wave` |
| Fate-2 | 应用/会话门面 | 统一应用契约、预算门面、UI/桌面语义状态、工作区冻结/解冻 | 直接篡改 Ring-0 真相；绕过证书发布 | `val/fate_app.wave`, `val/fate_registry.wave`, `val/svc_mgr.wave`, `val/ipc_bus.wave`, `val/syslog.wave`, `val/timer_svc.wave` |
| 表现/交互层 | 用户态 Wave 会话 | 语义场景、surface 合成、输入路由、shell/web/office/llm 控制面 | 直接硬件 MMIO（经 HAL/内核契约） | `val/compositor.wave`, `val/surface.wave`, `val/display_hal.wave`, `val/disp_governor.wave`, `val/gfx2d.wave`, `val/rend3d.wave`, `val/desk.wave`, `val/shell.wave`, `val/llm_api.wave`, `val/llm_ctrl.wave` |

---

## 3. 启动与运行时流（Boot/Runtime Flow）

1. **BIOS/Stage2**（`bare/stage2.wave`）：收集 E820 到 `0x5000..0x5FFF`（`E820` 魔数），建立页表，加载内核，进入长模式。
2. **内核入口**（`bare/entry.wave` + `bare/kernel.wave`）：初始化核心子系统；`val_boot` 输出引导标识，安装 syscall/中断路径，准备 SMP。
3. **SMP bring-up**（`bare/ap.wave`, `val/smp_core.wave`）：AP 按 APIC id 上线；每核拥有独立内核栈/用户栈映射/GS 基址；AP 进入用户态或 idle。
4. **Fate-0 就绪**：H-Block 规范化硬件真相；进程/FD/Tile/VM/IRQ 契约生效。
5. **FateBus 就绪**（`val/fate_bus.wave`）：Directory/H-Block/O-Ring/P-DoubleBuf/Cert 初始化。
6. **Fate-1 常驻**（`val/fate_global.wave`）：排空 O-Ring 观测、更新 Space/d_eff/四元素、运行 Voyager/Collapse/持久化自愈/重绑定，按四步协议发布策略。
7. **Fate-2/服务/会话**：`svcmgr_boot_all()` 被动声明模块；`shell`/`desktop`/`web`/`llm` 通过门面与控制面交互。
8. **运行时闭环**：各域上报 usage/latency/err/fault → 评估 → 调参/专门化 → 验证 → 提交或回滚；证书与日志可审计。

---

## 4. 物理内存与契约区（Authoritative Map）

### 4.1 低址固定区

| 地址 | 用途 |
|---|---|
| `0x5000..0x5FFF` | BIOS E820 原始采集（Stage2） |
| `0x90000` | 页表根/页表区（引导期） |
| `0x20000` | 内核加载基址（`valkern.bin`） |
| `0xE0000` | GPU/MathGPU 共享槽（内核/用户态桥接约定） |

内核体积约束：`valkern.bin <= 0x70000 (458,752 B)`（BIOS 加载窗 `0x20000..0x8FFFF`）。

### 4.2 Fate/服务共享窗口 `[0x2F00000, 0x3000000)`

该窗口位于 `MMU_POOL_END=0x2F00000` 之上、`KSVC_CODE=0x3000000` 之下；按需页池 `[0x2C00000,0x2F00000)` 不相交。所有 64-bit 字段 8 字节对齐。

| 物理范围 | 内容 | 所有者 |
|---|---|---|
| `0x2F00000..0x2F00FFF` | FateBus Directory（`FBUS`，APIC->O-Ring 查找表） | `fate_bus` |
| `0x2F01000..0x2F02FFF` | H-Block（8 KiB，硬件真相 + 规范化 E820） | `fate_bus` |
| `0x2F03000..0x2F033FF` | FateGlobal 头 + 64 O-Ring 游标 | `fate_global` |
| `0x2F03400..0x2F035FF` | Task WAL 状态（`TWAL`） | `task_wal` |
| `0x2F03600..0x2F037FF` | 自适应/自愈/重绑定/候选黑名单（`FADP`） | `task_wal` |
| `0x2F04000..0x2F07FFF` | P-DoubleBuf（16 KiB，四步发布） | `fate_bus` |
| `0x2F08000..0x2F0BFFF` | Cert-Block（16 KiB，64B/域） | `fate_bus` |
| `0x2F0C000..0x2F0DFFF` | Voyager（验证组/候选组） | `voyager` |
| `0x2F0C100..0x2F0C13F` | Voyager 离线重放元数据 | `task_wal` |
| `0x2F0E000..0x2F0E0FF` | Mathematics 状态 | `math`/`math_gpu` |
| `0x2F0E400..0x2F0E5FF` | FateAlgebraMeta（`FALG`） | `fate_algebra` |
| `0x2F0E600..0x2F0E6FF` | GPU 延迟环（16×i64） | `fate_algebra` |
| `0x2F0F000..0x2F0F0FF` | Wave Collapse 目录（`WCOL`） | `collapse` |
| `0x2F0F100..0x2F0F1FF` | Collapse 槽 0/1 描述符 | `collapse` |
| `0x2F0F400..0x2F0FBFF` | Collapse 槽 0/1 代码缓冲（各 1 KiB） | `collapse` |
| `0x2F0FC00..0x2F0FFFF` | Fate-2 门面（`FAPP`）/子系统槽/自优化状态 | `fate_app` |
| `0x2F0FD80..0x2F0FDFF` | Fate-2 UI 冻结/解冻元数据 | `task_wal` |
| `0x2F10000..0x2F4FFFF` | 每核 O-Ring（64×4 KiB=256 KiB） | `fate_bus` |
| `0x2F50000..0x2F500FF` | Space 根（`SPAC`） | `space` |
| `0x2F50100..0x2F510FF` | 32 个逻辑空间描述符（128B） | `space` |
| `0x2F52000..0x2F53FFF` | 256 个物理 extent 描述符（32B） | `space` |
| `0x2F54000..0x2F547FF` | Space 卸载元数据（32×64B） | `space` |
| `0x2F56000..0x2F58FFF` | Virtio-Serial RX virtqueue | `gpu_transport` |
| `0x2F59000..0x2F5BFFF` | Virtio-Serial TX virtqueue | `gpu_transport` |
| `0x2F5FF00..0x2F5FF3F` | vring 元数据 | `gpu_transport` |
| `0x2F60000..0x2FFFFFF` | Space 物理块后备池（640 KiB=160×4 KiB） | `space` |

> 注：`space.wave` 头注释历史上写作 `0x2F50000..0x2F5FFFF`，但按描述符容量实际占用到 `0x2F547FF`；`0x2F56000..0x2F5FFFF` 已分配给 virtio-serial DMA，后续 Space 扩展必须避开。

---

## 5. 内核/用户态边界与产物

| 产物 | 角色 | 约束 |
|---|---|---:|
| `out/valkern.bin` | Ring-0 机器内核 + 静态原生模块 | <= 458,752 B；当前基线 ~451,872 B（余量紧张） |
| `out/val.wave` | 用户态/系统服务/上层逻辑（卷加载） | 可承载 Fate-1/2/桌面/LLM/应用逻辑 |
| `out/stage2.bin`/`out/boot.bin` | 引导链 | BIOS 启动契约 |
| `out/valos.img` | 启动镜像 | 由 `bare/mkimg.c`（host-only）生成 |

**静态编入内核的原生模块**（`build.ps1`，`--static --native-entry`）：`kernel_native, hw_native, gpu_native, vfs_native, gpu_cpu, gpu_transport, ksvc_abi, mmu_core, cpu_core, smp_core, irq_core, ata_core, ps2_core, blk_core, tile_core, table_arena, fate_core, fd_core, boot_core, proc_core, sys_core`（21 个）。

**放在 val.wave 的上层模块**（不占内核预算）：`space, voyager, collapse, fate_app, fate_global, math, math_gpu, eq_lib, fate_algebra, task_wal` 及桌面/服务/LLM/应用模块。

---

## 6. FateBus 契约

### 6.1 对象

- **Directory (`FBUS`)**：区域指针 + APIC id -> O-Ring 槽映射（256×u32）。
- **H-Block**：硬件真相快照（RAM/CPU/设备/指纹/E820 规范化）；不可变发布视图。
- **O-Ring**：每核 4 KiB 环页，按真实 APIC id 写入，生产者无跨核页争用；消费者（FateGlobal）排空。
- **P-DoubleBuf**：策略发布，四步协议 `prepare -> validate -> publish -> retire`。
- **Cert-Block**：每域 64B 证书（`domain_id, flags, used, cap, max, gen, violations, reclaims/...`）。

### 6.2 证书域（基线）

P0–P5 后至少 8 域全部 `viol=0`（验收硬条件）。新增域必须：固定 domain id、单提交点更新、可打印、可被 `fatebus`/诊断读取、失败计数单调可解释。

### 6.3 发布规则

- 任何策略/代码/映射可见性切换必须经过原子发布点。
- 发布前验证失败：不发布、不翻转活动指针、不退休旧代。
- 旧代退休前提：`readers/inflight == 0` 或已过安全栅栏；退休只回收，不复活旧语义。

---

## 7. 资源代数与并发契约

### 7.1 统一资源类

对任意资源类 `k`（CPU、RAM、FD、Tile、Space extent、GPU lane、display budget、service slot 等）：

`P_k = (D, I, K, F, W, R, T, C_k)`

- `D`：域对象；`I`：硬件/对象身份索引；`K`：可行提交点；`F`：失败代数；
- `W`：写序；`R`：代际读视图；`T`：静默回收；`C_k`：证书。

### 7.2 界与序

- `H = Probe(hw)`（只读事实）；`B = Feasible(H)`（界证书化）。
- Fate 在 `B` 内选择序：`θ=(i,e,r), Π`；Fate 不得扩大 `B`。
- 不变量：`used <= cap <= max <= B_k`；越界 => 计数/拒绝/安全失败，不可静默成功。

### 7.3 并发生命周期（进程/FD/块）

- reader：`pin -> read(view, gen) -> unpin`；view 按 APIC 身份隔离。
- writer：claim writer gate -> mutate -> commit(gen++) -> publish。
- reclaim：仅在 quiescent（readers==0/退休代安全）执行；禁止立即 free 正在被读对象。
- syscall 路径必须满足：每核栈隔离、保存区不跨核撕裂、锁与 iretq 帧一致性可证。

### 7.4 当前并发状态（必须如实暴露）

- 基线 checkpoint `f3b598d` 修复了 RAM 探测饱和（CMOS 64MB 扩展）与 Fate 代际视图/写者门/延迟回收的关键部分。
- **当前已知阻塞**：并发压力下 syscall/AP 路径曾出现 `EXC ... rip=0x246`（`check.ps1 -Module concurrency` 未绿）。根因方向：AP syscall 共享 `child_sys_regs`/单 `proc_sys_stack` 的并发撕裂；需 per-core syscall 栈 + 序列化保存/恢复（见 §13）。
- 旧假设“`pr_exec` AP 用户栈 `0x8E0000` 导致并发踩踏”已否决：该地址在每核 CR3 下映射到各自物理栈。

---

## 8. Space / Voyager / Collapse / MathGPU

### 8.1 Space

- 三元分离：Logical Space（id/span/used/neighbor/gen/readers）/ Physical Realization（互不相交 4KiB extent）/ Effective Dimension `d_eff_x1000`。
- 四元素（BlackHole/MeshBrain/MultiNova/BaseForce）为连续权重并存（`active_q` 掩码 + 权重和 1000），不是互斥模式。

### 8.2 Voyager

- 有界探索、参数专门化、安全回滚；验证组/候选组分离；候选黑名单（crash/rebind 产生）在 Gate 0 拦截。
- 所有接受必须满足：非回归/边界/证书/可回滚。

### 8.3 Wave Collapse

五阶段：已验证骨架 → 参数专门化 → RW+NX 暂存生成 → W^X/ABI/边界校验 → 原子发布/退休/回滚。未知硬件只做“选择骨架+参数绑定”，不做原始代码落地。

### 8.4 MathGPU

- 模式：`0=CPU`，`1=Val-OS GPU slot(0xE0000,QEMU backend=4)`，`2=宿主 CUDA(worker)`。
- 传输：`com2`（PIO 回退）/`vring`（virtio-serial DMA，优先）；自动回退。
- 代数门控：小批量弃权给 CPU；异常/超时/尖峰触发 `eq_variance_anomaly` 保护性弃权；结果需 `equiv` 校验。

---

## 9. 显示/桌面子系统（新架构方向，抛弃旧 UI 设计）

> 本节定义**显示与交互架构**，不定义最终视觉皮肤。旧“两悬浮框演示壳”不作为终态；其行为不变量仅作回归底线（§9.5）。

### 9.1 目标

将桌面从 `desk.wave` 单体即时绘制，收敛为 **语义场景合成管线**：`session/state -> surface(role) -> compositor(z/dirty/occlusion/deff) -> display HAL -> present`，并受 Fate/DispGov 预算治理。

### 9.2 对象模型

| 对象 | 定义 | 关键字段/契约 |
|---|---|---|
| Surface (`val/surface.wave`) | 可合成像素面（color，可选 zbuf） | id,w,h,x,y,z,clip,dirty rect,color pool,z16 pool |
| Scene Node/Window (`val/compositor.wave`) | 语义窗口节点 | sid,role,z,visible,occluded,focused,deficit,frozen,title |
| Display HAL (`val/display_hal.wave`) | 后端出帧抽象 | `vbe_lfb / virtio_gpu / headless_fb`；`present_rect` |
| Display Governor (`val/disp_governor.wave`) | 全局显示预算/降级 | mode,preset,scale,fx,zbuf,particle cap,backend,throttle,degrade |
| Renderers | 内容生产者 | `gfx2d`（2D/文本）、`rend3d`（3D/zbuf）、`particle`（粒子）、`vec_proj` |
| Session (`val/desk.wave` 目标形态) | 状态机/应用编排 | 管 app 生命周期/输入语义，不直接拥有全部像素绘制 |

### 9.3 帧管线（规范）

1. **Input**：HAL/内核事件 -> 规范化事件（key/mouse/focus）。
2. **Dispatch**：`comp_route_input()` 按 z 命中 -> focused surface/app。
3. **Update**：app 更新自身状态；产生 surface dirty rect。
4. **Govern**：`disp_gov_tick(frame_us)` 根据预算/压力决定 preset/scale/fx/particles/throttle。
5. **Rebalance**：`comp_rebalance()` 计算遮挡/deficit/frozen（Fate deff 驱动）。
6. **Compose**：按 z 合成 dirty 区域（跳过 occluded/frozen 的无效工作）。
7. **Present**：`dhal_present_rect()` 提交；记录 frame_us/px。
8. **Report**：向 Fate/Cert/日志上报帧代价与降级事件。

### 9.4 角色（Roles）

`bg, panel, dock, workspace/app, scene3d, overlay(cursor/modal), service`。角色决定默认 z 类、输入策略、可冻结性、降级优先级；视觉样式不在角色契约内。

### 9.5 行为不变量（回归底线）

- `desktop` 可进入；鼠标/键盘可操作；空闲 `q` 可回 `val-os#`。
- 全局入口可达：启动/搜索/状态。
- 文件按名搜索可用；note 保存内容可被 `cat` 读出。
- 窗口可聚焦/移动/关闭或收起；运行态可见。
- `web` 可打开并取回页面。
- Fate/预算降级可发生，但不得造成输入丢失、文本不可读、系统不可退出。

---

## 10. 服务、IPC、LLM 控制面

### 10.1 服务与 IPC

- `svc_mgr`：监督 `netd/httpd/timerd/syslogd/ipcd/fated`，健康检查与重启。
- `syslog`：环形事件日志 + 落盘。
- `ipc_bus`：命名 topic（含 `sys.net/sys.svc/sys.llm/sys.desk/sys.infvein`）+ 定长消息队列，发布/订阅/发现事件。
- `fate_registry`：模块被动声明（id/kind/caps/state/usage）；introspect 的唯一事实源之一。

### 10.2 LLM 三原语（D2）

`val/llm_ctrl.wave` 定义通用控制面（非硬编码模块清单）：

- **introspect**：从 FateRegistry/H-Block/ipcbus/`/code` 生成能力清单。
- **invoke**：按 mode（`safe/auto`）+ 能力路由 + 证书/审计门控执行。
- **observe**：消费 `NEW_MOD/NEW_HW/NEW_FILE` 等发现事件。

`val/llm_api.wave`：双后端（`openai` chat completions / `inf-vein` 推理，携带 Fate/Space/H-Block 上下文）；配置 `/etc/llm.conf`。

安全要求：默认 `safe`；`auto` 仅允许白名单能力；所有 invoke 审计入 syslog/ipc；模型输出不得直接成为特权执行体（代码生成仍须走 W^X/验证链）。

---

## 11. 持久化、恢复与韧性

- **VFS 日志**：`vfs_journal_commit/replay` 检查写返回值。
- **Task WAL**（`task_wal.wave`）：A/B 槽 + Adler32，幂等 key，撕裂写容错；`/var/fate/{wal,adapt,ui}_{a,b}.bin`。
- **自适应记忆持久化**：关键调度/策略状态落盘并可恢复。
- **崩溃自愈**：检测坏代/崩溃标记 -> 回滚 last_good -> 黑名单故障候选。
- **硬件重绑定**：H-Block 指纹变化时降级/重选后端（如 GPU->CPU），保留逻辑状态/WAL。
- **UI 冻结/解冻**：工作区元数据可快照恢复（focus/mask/layout gen）。
- **离线重放**：Voyager/WAL 重放遵守 Gate 0 黑名单与 P-DoubleBuf。

---

## 12. 可观测性与验收门禁

### 12.1 必须可观测

- 启动：`IDT ready / Val jump Wave / Username: / val-os#`，无 `EXC`。
- Fate：`fatebus` 输出 H/P/Space/Voyager/Collapse/Fate-2/MathGPU/Cert 状态。
- 证书：所有活跃 Cert 域 `viol=0`（或显式解释的非零域）。
- 并发：`FATE gen/epochs/pub/switch/violations/reclaim/stale/readers_max/views` 满足并发检查。
- 显示：frame_us/budget/throttled/degraded/dirty_px/occluded/frozen 可读。

### 12.2 标准检查

```powershell
.\build.ps1
.\check.ps1 -Module concurrency -NoDependencies -SkipBuild
.\check.ps1
```

`checks/Concurrency.ps1` 在 4 核 SMP、36 job 压力下断言：无 `EXC`、`pub>=2,switch>=2,stale>=1,readers_max>=2,views>=2,reclaim>=1`、violations=0、gen/epochs 推进（允许有限 `runbg failed`）。

---

## 13. 当前状态与已知缺口（2026-12-27）

### 13.1 已确认基线

- `f3b598d`：Fate reader-view 代数、writer gate、认证 RAM 探测（CMOS 0x48/0x49 饱和走 0x52/0x53）已落地并推送。
- `027747b`：P0-P5 + Phase A-C 记录在案；`valkern.bin` 基线约 451,872 B，镜像约 36 MB（历史记录）。

### 13.2 未提交扩展（工作树）

修改：`val/eq_lib.wave, val/fate_global.wave, val/http.wave, val/kernel.wave, val/net.wave, val/nsvc.wave, val/shell.wave, val/space.wave, val/val.wave`。  
新增：`val/{compositor,disp_governor,display_hal,fate_registry,gfx2d,ipc_bus,json,llm_api,llm_ctrl,particle,rend3d,surface,svc_mgr,syslog,timer_svc,vec_proj}.wave`。  
风险：功能推进快，但缺最新全量验收记录。

### 13.3 阻塞/缺口

- **并发阻塞**：AP syscall 共享保存区/栈导致撕裂（`EXC rip=0x246`）——需 per-core syscall stack + 串行化/原子化 `child_sys_regs` 保存与 iretq 恢复；不得再引入诊断串口输出破坏 `CPU 4` 判定。
- **代数闭合未收口**：H/Feasible(H) 认证需统一推到所有 `n_k^max` 提交点；Tile 预算/增长/释放/回收需自适应闭合；CPU/APIC 身份表与 `12504/0x30D4/0x30DC` 重叠清理待完成；`proc_core` 中“块/FD 无效时记 violations 后继续”仍是软约束（与闭合目标冲突）。
- **桌面未接管**：compositor/surface/HAL/gov 已有代码，但 live `desk.wave` 仍单体直绘。
- **内核余量紧张**：< 7 KiB，新增 Ring-0 能力必须优先上移到 `val.wave`。

---

## 14. 扩展规则（给后续模型/实现者）

1. 新模块先定：层级、所有者、资源类 `P_k`、证书域、失败语义、回滚路径。
2. 涉及硬件事实：先入 H-Block/证书，再入策略。
3. 涉及动态代码：必须走 W^X+验证+原子发布，不接受探测直编译执行。
4. 涉及 UI：先定义 surface/role/z/input/预算，再画视觉。
5. 涉及 LLM：模型建议可解释、可审计、可拒绝；默认 safe。
6. 任何“优化”不得删除安全栅栏；宁可降级，不可越界。
7. 一次性改动后做单次最终验收（build + concurrency + full check），避免中途串口噪声污染判据。
