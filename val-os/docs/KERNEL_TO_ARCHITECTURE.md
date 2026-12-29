# Val-OS 内核到架构深度技术文档

> **v0.1.0-alpha.8 增补**：新增模块化桌面总装壳 `val/desk_shell.wave`（`0x2F09A00..0x2F09AFF`，`mod_id=21`，动态 `sp_alloc_sid(32)` 无固定上限组合表，`uid=2021`，`fbd_slot=13`）与 6 个可组合空壳桌面模组（`desk_wm`/`desk_bar`/`desk_launcher`/`desk_input`/`desk_panel`/`desk_theme`），接入动态 `Space`/`FateDomain`/`FateRegistry`/`fate_bidir`/`disp_governor` 全栈并支持单模组热重载与 LIFO 零泄漏卸载（`[42]`）；同步补齐 `surface`/`compositor`/`disp_governor`/`fate_registry` 兼容访问器。

> **v0.1.0-alpha.7 增补**：新增 `val/fate_probe.wave`（`0x2F09800..0x2F098FF`，`mod_id=19`，动态 `sp_alloc_sid(32)`，`uid=2019`，`fbd_slot=11`）与 `val/fate_mesh.wave`（`0x2F09900..0x2F099FF`，`mod_id=20`，动态 `sp_alloc_sid(32)`，`uid=2020`，`fbd_slot=12`），分别落地未知硬件被动探测/安全状态机沙箱/驱动合成闭环（`[40]`）与跨机双轨加密异构算力织网/断连无损回退（`[41]`）；同步修复 `val/alg_group.wave` G4 `LAYOUT_OPT` 的 60% 头寸硬编码悬崖。

> **v0.1.0-alpha.6 增补**：新增 `val/space_mind.wave`（`0x2F0A000..0x2F0AFFF`，`mod_id=17`，`Space sid=19`，`uid=2017`，`fbd_slot=9`）与 `val/ai_fabric.wave`（`0x2F0B000..0x2F0BFFF`，`mod_id=18`，`Space sid=20`，`uid=2018`，`fbd_slot=10`），落地系统级高维语义底座（`[38] fate_space_mind`）与原生模型三层显存热调度（`[39] fate_ai_fabric`）；并完成 `boot_core`（12 MiB 动态服务暂存）、`space`（动态溢出页与 `sp_alloc_sid`）、`surface`（动态 `sid >= 32` 去撞号）、`fate_registry`（动态模块/事件/资源表）、`fate_domain`（无上限动态域表 + 0 号域别名修复）和 `opgraph_fate`/`smp_core`（`sw_wait_aps` 公平派发）六项底层升级。

> **v0.1.0-alpha.5 增补**：新增 `val/valpkg.wave`（`0x2F5F000..0x2F5F7FF`，`mod_id=15`，`Space sid=17`，`uid=2015`，`fbd_slot=7`）与 `val/chronicle.wave`（`0x2F5F800..0x2F5FEFF`，`mod_id=16`，`Space sid=18`，`uid=2016`，`fbd_slot=8`），并将 `fate_bidir` 在原 4 KiB 页内扩展至 16 槽，落地 Wave 语义包按硬件/Fate 画像就地坍缩缓存（`[36] fate_valpkg_collapse`）与跨 `ValFS`/`FateBus`/`Space` 的全局因果快照与时间旅行（`[37] fate_chronicle_timetravel`）。

> **v0.1.0-alpha.4 增补**：新增 `val/valfs.wave`（`0x2F5E000..0x2F5EFFF`，`mod_id=14`，`Space sid=16`，`fate_domain uid=2014`）与 `m_log2_x1000`，将无硬编码自适应维度 `Space`（动态升维/降维）、两层四元原生文件系统 `ValFS`（`ValPool` 多盘条带 + 可移动盘自包含/FAT32 + `Q-Unit` 双缓冲 CoW）及 Fate 纯代数 CPU SMP + RTX 4090 融合检索纳入统一闭环，由 `[35] fate_space_valfs` 端到端验证。

> **v0.1.0-alpha.3 增补**：核心底座（引导、`Space`、`Fate`、四元）保持纯 Wave，不增加“胶囊”容器层；外来指令与 ABI 兼容收口为默认未加载的可插拔系统模块 `val/compat.wave`（`0x2F5D000..0x2F5DFFF`，`Space sid=15`，`fate_domain uid=2013`），由 `[34] fate_compat_module` 端到端验证。

> 代码基线：`Valhalla/val-os` 提交 `ad33770`。本文按“上电 → 机器层 → Fate-0 → FateBus → Fate-1 → 计算与设备 → Fate-2 与应用”的顺序逐层说明实现机制，并标出源码文件与关键函数。地址均以 `bare/layout.wave` 与各模块文件头注释为准，总表见 [`ARCHITECTURE.md`](ARCHITECTURE.md) §5。

---

## 1. 引导链

```mermaid
sequenceDiagram
    participant B as BIOS
    participant BS as boot.wave（0x7C00）
    participant S2 as stage2.wave（0x8000）
    participant K as valkern.bin（0x200000）
    participant V as val.wave（卷装载）
    B->>BS: 加载启动扇区
    BS->>S2: 读入 stage2
    S2->>S2: e820_setup：INT 15h E820 → 0x5000，魔数 0x45383230
    S2->>K: 分块读盘到 0x200000，检查不超过 abi_origin()-0x200000
    S2->>S2: 建立页表（根 0x90000），切换到 64 位长模式
    S2->>K: Val jump kernel
    K->>K: start.wave 清 BSS，安装 IDT / GDT / TSS，启动服务镜像
    K->>V: Val jump Wave
    V->>V: val_boot → 登录 → shell
```

| 阶段 | 文件 | 关键点 |
|---|---|---|
| 启动扇区 | `bare/boot.wave` | 由 `bare/image.wave` 以 `image(0x7C00, 16)` 生成，固定 512 B |
| stage2 | `bare/stage2.wave` | `e820_setup` 收集 E820；内核装载目标 `0x200000`；`kernel_fits` 防止内核覆盖 `abi_origin()`；页表根 `0x90000`；串口输出 `Val stage2`、`VBE ready`、`Val jump kernel` |
| 内核入口 | `bare/start.wave` | BSS 清零与启动入口 |
| 服务装载 | `bare/runtime_abi.wave` | 回调表、服务状态与静态存储；保存 `/wavec.wave` 路径字符串；记录 `PROCESS_AREA_BASE` 与 `PROCESS_REGION_STRIDE` |
| 镜像生成 | `bare/image.wave` | 生成 `boot.bin`、`stage2.bin`、`valkern.bin`、`valkern.o`、`valkern.map`；声明 `tile_page = abi_data()+0xD9000`、`fate_page = abi_data()+0xD8000` |
| 磁盘组装 | `bare/mkimg.wave` | 组装 BIOS 镜像、SVCP 服务包与 VALVOL02 卷，并把 `wavec_bare.wave`、应用、工具等作为种子文件写入卷 |
| 系统入口 | `val/val.wave` | 引入全部上层模块；无参数时进入 `val_init()` |
| 监督循环 | `val/init.wave` | `val_boot()` 一次，然后循环 `val_login()` → `val_shell()` → `val_logout()` |

启动串口序列（`docs/ROUTE.md` 通过标准）：`Val boot 16` → `stage2` → `VBE ready` → `IDT ready` → `Disk ata` → `SVC wave` → `Val jump Wave` → `Val-OS Login`。

---

## 2. `bare/` 硬件抽象

| 文件 | 职责 |
|---|---|
| `bare/layout.wave` | 物理分区常量与 Wave ABI 常量（`abi_code`、`abi_data`、`abi_mbox_off`、`abi_io_off` 等），以及低半区页目录查询 `abi_page` / `abi_leaf` |
| `bare/irq.wave` | 中断入口 |
| `bare/sys_entry.wave` | 系统调用与服务入口；按 `g_ring3` 区分 Ring-0 shell/内核与 Ring-3 前台子进程路径 |
| `bare/proc.wave` | 进程现场切换（`restore_child_now` 恢复 `cur_regs` 帧） |
| `bare/dynamic_frames.wave` | 系统调用帧、中断帧与 AP GS 存储共用的寄存器顺序 |
| `bare/smp_tramp.wave` | 应用处理器启动跳板 |
| `bare/ap.wave` | 每核寄存器与应用处理器入口 |
| `bare/wave_native.wave` | 静态 Wave 模块与 CPU 调用约定；导出 `mmu_ap_cr3` 等入口 |
| `bare/runtime_abi.wave` | 回调表、服务状态、静态存储、`g_ring3` 标志 |

原则（`docs/ROUTE.md`）：策略改 `val/`，端口 / IRQ / DMA 的机器动作留在 `bare/`；进程去哪一核由 `psvc.wave` 决定，机器包装只执行记录。

---

## 3. Fate-0：内核静态原生模块

### 3.1 启动与平台

- `val/boot_core.wave`：原生启动序列，替代原 `kmain` / `os_boot` / `hw_probe` / `svc_boot` / `tsc_calibrate`。
- `val/kernel_native.wave`：原生控制台、输入轮询与面向语言的平台槽；Stage 8A 读取 `val/hw.wave` 发布在 `0x2F03800+856/+860/+864` 的 USB 实时 DMA 地址（事件环、键盘报告、端点环区）。
- `val/hw_native.wave`：既有硬件系统调用 ABI 的原生实现。
- `val/boot.wave`：Fate 引导（内存、检测、布局、池），调用 `val_adapt_build()` 处理未知设备。
- `val/kernel.wave`：Fate 决策与适应；`val_large()` 保存设备清单并调用 `val_adapt_build()`；小循环在每条命令后观测、提出存储放置并只经门禁释放。

### 3.2 中断与 CPU 表

- `val/cpu_core.wave`：CPU 表、IRQ 分派、故障报告、停机与重启；`cpu_idt`、`cpu_legacy_controller`、`cpu_syscall_setup`、`cpu_tss`、`cpu_gdt_build`、`cpu_dispatch`、`cpu_prepare_processors`，统一入口 `cpu_core(op, ...)`。
- `val/irq_core.wave`：`irq_idt`、`irq_legacy_controller`、`irq_syscall`、`irq_event`、`irq_tss`、`irq_gdt`，统一入口 `irq_core`。
- `val/cpu.wave`：ACPI、本地 APIC 与处理器启动顺序。

### 3.3 SMP 与 work-stealing

`val/smp_core.wave` 负责 LAPIC、内核锁、每核表、INIT/SIPI 启动、AP 循环与 AP 系统调用（`sm_start`、`sm_ap_entry`、`sm_ap_loop`、`sm_lock` / `sm_unlock`）。

Stage 9C 在同一文件中加入每核 work-stealing 双端队列，共享块位于 `0x2F03C00..0x2F03FFF`：

| 偏移 | 字段 |
|---|---|
| `+0` | 魔数 `0x57535339` |
| `+4` / `+8` / `+12` / `+16` / `+20` | `active` / `epoch` / `ntasks` / `done` / `grain` |
| `+24` / `+28` / `+32` | `lock`（`bare.cas32`）/ `steals` / `ap_exec` |
| `+36` / `+40` / `+44` / `+48` / `+52` | `hash` / `dup` / `pops` / `spins` / `thresh` |
| `+64` / `+80` / `+96` / `+112` | `exec[4]` / `heart[4]` / `top[4]` / `bot[4]` |
| `+128` / `+256` / `+384` | `state[32]` / `result[32]` / `deque[4][32]` |

- `ws_steal_batch(core)`：持锁遍历其他核，当受害队列 `bot - top > thresh` 时按 `grain`（夹在 1..8）批量窃取。
- `ws_ap_poll(core)`：空闲 AP 轮询并执行任务；`ws_task_work` 是 AP 与 BSP 参考完全一致的确定性任务内核。
- `val/smp_ws.wave` 是 BSP 侧调度：`sw_run_round`、`sw_wait_aps`、`sw_check_round`；`sw_fate_tune(qtier)` 按质量档设置 `grain`（档 1 → 2，档 2 → 4，档 ≥3 → 8），若 `spins > steals*64` 则减半，并把 `grain` 与 `thresh` 写回共享块。遥测发布在 `0x2F03800+976..+1008`。

### 3.4 进程、FD 与系统调用

- `val/proc_core.wave`：进程管理；执行路径中 `pr_has_wave0` 识别 `wave0` 名字并改写为 `wavec`，把端内编译请求导向 `/wavec.wave`；登记 Cert-Block 域 1。
- `val/fd_core.wave`：描述符表与管道，记录存储来自独立表区。
- `val/sys_core.wave`：系统调用路由，保留 KSVC 授权与处理函数表。
- `val/ksvc_abi.wave`：调用入口选择、用户地址转换与缓冲区范围检查。
- `val/vfs_native.wave`：内核侧服务镜像邮箱。
- `val/proc.wave`：上层进程封装；`vps_run` 在裸机上执行 `syscall.exec2("wave", path)`；`vps_compile` 在裸机上执行 `syscall.exec4("wave0", src, "-o", dst)`。

### 3.5 Tile 与表内存

- `val/tile_core.wave`：Tile 四池分配分派，读写 `abi_data()+0xD9000` 的 TILE 槽块，放置由 Space 支撑。
- `val/table_arena.wave`：共享物理表分配器（CAS 锁、bump 游标、按地址排序的空闲链表）。
- `val/fate_core.wave`：内核 Fate 场分派，读写 `abi_data()+0xD8000` 的 FATE 槽块。
- `val/place.wave`：Fate 放置，四池共用同一评分，没有固定回退池。

---

## 4. 动态 Space 与 `layout_fate` 布局

### 4.1 Space 三元分离（`val/space.wave`）

1. **Logical Space**：区域 ID、`logical_span`、`logical_used`、`neighbor_mask`、`gen`、`readers`。
2. **Physical Realization**：互不相交的 4 KiB 物理块（extent），逻辑空间可非连续独立增长。
3. **有效维度 `d_eff_x1000`**：由 `sp_compute_deff` 计算的连续定点值。

关键函数：`sp_create`、`sp_grow`、`sp_alloc_chunk`、`sp_reclaim_gen`、`sp_solve_four_elements`、`sp_publish_policy`、`sp_sync_cert`、`sp_offload_idle`、`sp_ensure_resident`、`sp_boot_selftest`。

已使用的 Space id：

| sid | 用途 | 出处 |
|---|---|---|
| 0..3 | Tile 四池对应的逻辑空间 | `sp_ensure_tile_spaces` |
| 8 | `layout_fate` 动态大缓冲连续段 | `lf_dyn_sid()` |
| 12 | 算子图张量与暂存 | `opg_sid()` |
| 13 | 应用管线状态页 | `pipe_state_sid()` |
| 16 + slot | Space 支撑的动态 Surface | `surface.wave` `surf_create_dynamic` |

### 4.2 `layout_fate.wave`（G4 LAYOUT_OPT）

- 代数组 G4 参数：`i = tlb_huge_stride`、`e = locality_mode`、`r = quality_headroom_guard`。
- 遥测 `0x2F03800+756..+796`：`code_base`、`data_base`、`code_room`、`pde_span`、`headroom_pct`、`param_i/e/r`、`gen`、`vscore`、`inv`。
- 动态缓冲：`lf_dyn_ensure` 首次使用时申领连续段，`lf_space_claim_contig` 从池顶向下搜索连续空闲 extent；`lf_buf_comp_fb` 等 7 个访问器返回与静态 `buf` 相同的 `abi_data` 相对偏移；`lf_buf_invariants` 检查切片互不重叠。

---

## 5. `mmu_core` 与 `fate_domain`

### 5.1 `val/mmu_core.wave`

统一入口 `mmu_core(op, state, a, b, bridge, ...)`：

| op | 行为 |
|---|---|
| 0 | 初始化状态；读取 `0x90000` 根与 `0x91000` PDPT，必要时补上用户位 |
| 1 / 2 | `vm_view` 建立内核视图 / 用户视图 |
| 3 | 读取状态 |
| 4 | 返回该核记录的栈（`rec+24 + 0x10000`），无记录时返回 `abi_stack_mid()` |
| 5 | 返回该核记录的页表根（`rec+16`），无记录时返回 `0x90000` |
| 6 | `vm_prepare(state, cpu)`：为该核分配记录、页表根与 PDPT，映射代码 PDE、数据 PDE 与栈 PDE |
| 7 | `bare.load_cr3(root)`：切换到该核的页表根 |
| 8 | `vm_map` 映射物理区间 |
| 9..14 | 映射后按 1 / 4 / 8 字节读（9、11、13）或写（10、12、14）物理地址 |
| 15 | `vm_realize` |

每核记录由 `vm_rec(state, cpu)` 查找，因此地址空间按核区分。应用运行时为每个应用实例分配进程槽：`app_slot_area(s) = 0x4000000 + (s-1) * 0x400000`，槽内 `+0x300000` 为数据页表、`+0x341000` 为用户页表、`+0x301000 + (g%64)*4096` 为控制页代槽；`app_bridge_ro(s)` 检查用户桥页 PTE 是否存在、只读且为用户页，基准中的 `ro=1` 即来自此检查。

> 边界说明：当前代码实现的是每核页表根与每应用进程槽的独立映射，以及桥页只读检查；面向任意执行域自动派发独立 CR3 与 Capability 边界的“域投影”仍是后续框架目标，本文不把它描述为已完成。

### 5.2 `val/fate_domain.wave`

- 域表基址 `fd_base() = 0x2F03800`，魔数 `0x46444F4D`；域描述符 `fd_dom(d) = 0x2F03820 + d*64`，最多 8 个域。
- `fg_domain_ensure(uid)` 按 uid 查找或新建域；新建时 `+16 = online_cpus`，`+20 = 256 * online_cpus`（预算）。
- `fg_domain_can_merge(a, b)` 只允许同一 uid 的域合并，跨 uid 返回 0（基准 `[9]`、`[10]` 验证 `merge=1/0`、`deny=-1/-1`）。
- `fg_pick_core(uid)` 在 AP 核 1..online-1 中选择 O-Ring 积压最少且 `syscall.hw(70, core, 0)` 可用的核。
- `fg_decide_topology(uid, pages, est_work_us, ipc_cost_us)`：在线核 ≥2、页数 ≥2、估计工作量 ≥ 阈值（`+560`，初始 6000）且大于 `ipc_cost_us*2` 时返回 1（拆分 / 中继）；否则在有 IPC 成本或工作量低于阈值时返回 2（合并路径）。
- `fg_topo_self_opt`、`fg_rebalance_domains`、`fg_mod_hint_quality`、`fg_mod_bidir_feedback` 提供拓扑阈值自优化、域预算再平衡与模块双向反馈。

---

## 6. FateBus 协议

`val/fate_bus.wave`：

| 对象 | 基址函数 | 关键函数 |
|---|---|---|
| Directory | `fb_dir_base() = 0x2F00000` | `fb_ensure_init`、`fb_oring_slot(apic_id)` |
| H-Block | `fb_h_base() = 0x2F01000` | `fb_h_refresh_cpus`、`fb_h_publish_cpus`、`fb_h_online_cpus`、`fb_h_fw_cpus`、`fb_h_core_apic`、`fb_h_certify`、`fb_h_set_ram_limit`、`fb_h_record_violation` |
| O-Ring | `fb_oring_base() = 0x2F10000` | `fb_oring_push(apic_id, kind, a, b, c)` |
| P-DoubleBuf | `fb_p_base() = 0x2F04000` | `fb_policy_prepare`、`fb_policy_validate`、`fb_policy_publish`、`fb_policy_retire`、`fb_policy_read_begin`、`fb_policy_read_end` |
| Cert-Block | `fb_cert_base() = 0x2F08000` | `fb_cert_register`、`fb_cert_find`、`fb_cert_update(domain_id, used, cap, max_v, viol, reclaims, d_eff, active_q)` |

所有物理访问通过 `fb_r32/fb_w32/fb_r64/fb_w64`，以 `phys - abi_data()` 转换为线性偏移。

---

## 7. 四元调度与代数组优化

- **四元**：`sp_solve_four_elements(sid, i, e, r)` 以 `active_q` 位掩码和总和为 1000 的连续权重，让 BlackHole、MeshBrain、MultiNova、BaseForce 共同作用于 Space。
- **Voyager**（`val/voyager.wave`）：有界探索、参数专门化与安全回滚；`vg_explore`。
- **Mathematics**（`val/math.wave`、`val/math_gpu.wave`、`val/eq_lib.wave`、`val/fate_algebra.wave`）：定点算子、GPU 派发自优化、方程库与成本 / 所有权代数。
- **代数组**（`val/alg_group.wave`）：

| 组 | 名称 | 参数含义 |
|---|---|---|
| G0 | `ALG_COMP_FX` | `i=tile_h`、`e=blur_radius`、`r=alpha_mode` |
| G1 | `ALG_SPACE_PAGE` | `i=grow_pages`、`e=reuse_bias`、`r=compact_threshold` |
| G2 | `ALG_IPC_ROUTE` | `i=batch_limit`、`e=bridge_mode`、`r=priority_weight` |
| G3 | `ALG_SERIAL` | 被动发现软硬件串行化需求 |
| G4 | `LAYOUT_OPT` | `i=tlb_huge_stride`、`e=locality_mode`、`r=quality_headroom_guard` |

  关键函数：`alg_register_group`、`alg_optimize_group(gid, metric, aux)`、`alg_session_begin/end`（代数逆会话不变量）、`alg_serial_observe/enter/leave`、`alg_serial_selftest`。代数组以 `fr_declare(12, 8, 32, 4096, 1000)` 被动登记。shell 命令 `alg` 打印各组状态。

---

## 8. `opgraph_fate` 算子图与 RTX 4090 / inf-vein 协同

`val/opgraph_fate.wave`：

1. **代数算子图 IR**：固定 32 槽节点表、最多 8 个张量，张量绑定到 Space `sid 12` 的物理段；做依赖、拓扑、边界与对齐校验，运行后释放暂存。
2. **Fate 代数融合**：把可融合的逐元素链（ADD → MUL → SUB …）合并为一个 `OPG_FUSED_CHAIN` 节点，并证明 `fused_hash == unfused_hash`。
3. **tile 循环调优**：经本地 P-DoubleBuf 计划 `prepare → validate → publish(gen+1) → retire(old_gen)`。
4. **多后端派发**：1 CPU 标量；2 SMP AP tile 内核（Stage 10 修正后 16 个 tile 分布到 3 个 AP 核，grain 1）；3 本地 VirtIO-GPU / `gpu_native` 档；4 宿主 RTX 4090 CUDA；5 inf-vein 桥接槽。各后端要求整数结果完全等价，失败时回退。
5. **Stage 11A**：宿主 RTX 4090 整图融合 CUDA 批处理（`wave_gpud` op 10，一次 TCP 往返，位打包张量控制在 512 B 邮箱内）；真实 inf-vein 子图卸载（host op 11），含输出清零检查、卸载 / 重启恢复后的重新卸载；Fate 成本模型经 P-DoubleBuf 计划选择后端。

遥测：`0x2F03300+0..+32`（`opg_ready`、`opg_nodes_total`、`opg_fused_merges`、`opg_tile_sz`、`opg_active_backend`、`opg_backends_ok`、`opg_equiv_ok`、`opg_gen`、`opg_inv`），`+36..+68` 为 Stage 11A。

后端桥接模块：

| 模块 | 作用 | 遥测 |
|---|---|---|
| `val/gpu_equiv.wave` | PCI 显示 / GPU（class 3）被动发现，CPU/GPU 算子语义等价 | `0x2F03800+624..+652` |
| `val/gpu_hw.wave` | VirtIO-GPU 被动发现与 controlq 桥 | `+696..+724` |
| `val/gpu_rtx.wave` | 经 nsvc TCP 邮箱系统调用（56 连接、57 发送、58 接收、59 关闭、63 获取）连接 `10.0.2.2:5577` 的 `wave_gpud.exe`，保持一条持久连接 | `+728..+752`，`rtx_tier`：0 CPU、1 tile-equiv、2 VirtIO-GPU、3 宿主 RTX 4090 |
| `val/llm_iface.wave` | Fate ↔ LLM 通用接口，保留 inf-vein 端口 | `+656..+692`，Stage 8B `+868..+900` |
| `val/gpu_transport.wave` | Virtio-Serial PCI DMA 环与 COM2 回退 | `0x2F56000` 起 |

---

## 9. 自适应驱动、DMA 与串行化

详见 [`DRIVER_AND_ADAPTATION_GUIDE.md`](DRIVER_AND_ADAPTATION_GUIDE.md)。要点：

- `val/dev.wave` 扫描 PCI 与平台设备；`val/driver.wave` 的 `drv_class` 按类码匹配驱动号，未匹配者为 14（未知），`val_driver_adapt` 绑定并评分。
- `val/adapt.wave` 对驱动号 14 的设备生成 Wave 驱动源码，经 `vps_compile` 端内编译、试运行并核对实时回执，再经 Wave Collapse 试验槽 `wc_adapt_bind` / `wc_adapt_ready` / `wc_publish` 发布。
- `val/hw.wave` 统一管理 DMA 池 `0x1400000..0x1600000`，`dma_region(id)` 按需分配对齐区域；队列提交 / 完成经过 `dma_q_enter` / `dma_q_leave`，被动喂给 G3 SERIAL；`sf_push` / `sf_drain` 实现 FIFO 串行队列。

---

## 10. VFS、渲染、IME、应用管线与热更新

### 10.1 存储

- `val/vfs.wave`：裸机 VALVOL2，容器、路径、文件字节与预写日志分阶段提交。
- `val/vol.wave`：宿主 VALVOL2。
- `val/store.wave`：文件作为 Fate 容器，记录重要性、访问模式、池与介质。
- `val/fs.wave`：文件系统客户端。
- `val/ata_core.wave`、`val/blk_core.wave`：ATA PIO 与 AHCI / NVMe 启动卷扇区接口。

### 10.2 渲染

- `val/surface.wave`：Surface、ARGB32 像素辅助、16 位 Z 缓冲、Space 支撑的动态 Surface 与脏矩形管理。
- `val/gfx2d.wave`：裁剪 2D 图元、Alpha / 特效与 8x8 等宽文字。
- `val/compositor.wave`：Z 序分块脏矩形特效合成器与语义场景层；16,384 像素（64 KB）分块合成后台缓冲；`comp_rend_bench` 实现 `rendbench`。
- `val/display_hal.wave`：显示 HAL 槽（0 `vbe_lfb`、1 `virtio_gpu_slot`、2 `headless_fb`）。
- `val/disp_governor.wave`：全局显示资源调度，按 `dg_fx_level` 控制特效位掩码。
- `val/rend3d.wave`、`val/particle.wave`、`val/rend.wave`、`val/wm.wave`、`val/desk.wave`：三维管线、粒子、渲染器、窗口管理与桌面会话。

### 10.3 IME

`val/unicode.wave`（UTF-8）、`val/font.wave`（8x8 ASCII、内置 32 个 8x8 CJK 字形、16 槽外部字形表）、`val/ime.wave`（中英拼音输入法、自适应词频、候选栏、VFS 用户词库持久化）、`val/clipboard.wave`。

### 10.4 应用运行时

`val/app_runtime.wave`：

- 包清单 `.mf`（如 `apps/demo.mf`：`id`、`name`、`entry`、`abi=4`、`caps`、`deps`、`fx`、`mem`、`frame`），`app_load_vfs_pkg` 从 VFS 装载并校验。
- `app_launch_uid`、`app_run_vfs_pkg_uid`、`app_launch_vfs_pkg_bg` / `app_wait_vfs_pkg`（后台多进程）、`app_bridge_forward` / `app_poll_event`（输入桥）、`app_swap_dynamic_surf`（切换到 Space 支撑的动态 Surface）。
- `fate_exec` 按 `fg_decide_topology` 自动选择拆分中继或合并路径执行应用。
- 五组基准的实现入口：`app_runtime_bench`（APPBENCH）、`ime_bench`（IMEBENCH）、`alg_bench`（ALGBENCH）。

### 10.5 应用管线（Stage 11B，`val/app_pipeline.wave`）

1. 经 Stage 9B 双轨热更新校验器（`hu_validate` / `hu_install`）构建并验证签名 VPKG v1，挂载到 `/apps/note_v1.vpkg`，以 `app_launch_uid` 启动，分配 Space `sid 13` 状态页。
2. 真实拼音按键经 `ime_feed_key` / `ime_select`，提交码点由合成器路由到焦点应用事件主题，以 UTF-8 追加到 Space 中的应用文本缓冲；经 `gfx2d` / `font` / `compositor` 绘制，显示质量由 auto 切到 manual。
3. 运行中的应用经 `opgraph_fate` 提交参考图，使用 Stage 11A 成本模型选出的后端并以哈希校验。
4. 不重启热更新 v1 → v2：篡改的 v2 被拒绝，签名 v2 原子发布（gen+1），重载 v2 逻辑时保留实时 IME 文本；回滚与再次升级均保持文本逐字节一致。
5. 清理应用实例、状态 Space、算子图暂存与 VFS 临时文件。

遥测：`0x2F03300+72..+104`。

### 10.6 热更新

`val/update.wave`：模块状态机（id 37，`rights_can(6)` 门控；状态 0 IDLE、1 STAGED、2 VERIFIED、3 APPLIED、4 ROLLED_BACK）与 Stage 9B VPKG 管线（`hu_build_pkg`、`hu_validate`、`hu_install`、`hu_rollback`、`hu_live_fetch`、`hu_live_catalog`、`hu_live_update`）。详见 [`SECURITY_AND_CRYPTO_SPEC.md`](SECURITY_AND_CRYPTO_SPEC.md)。

---

## 11. FateRegistry 被动发现

`val/fate_registry.wave`：模块用一行 `fr_declare(mod_id, kind, caps, init_budget, health_init)` 声明自己；`fg_step` 调用 `fr_discover_and_enroll()` 发现 DECLARED 模块并链接进 Cert-Block 与四元预算调度，`fr_fate_loop_tick(epoch)` 执行预算伸缩、空闲回收与故障自愈。状态码：0 EMPTY、1 DECLARED、2 LINKED、3 DEGRADED、4 RECOVERED。`fr_set_caps` 写入主题、权限级别（1 READ、2 CODE、3 OPS、4 SYS）与能力动词；`fr_emit_discovery` 记录 NEW_MOD / NEW_HW / NEW_FILE 事件。
