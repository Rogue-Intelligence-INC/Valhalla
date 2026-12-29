# Val-OS 完整架构图与系统总览

> 代码基线：`Valhalla` 仓库 `val-os/`，提交 `ad33770`（`val-os: end-to-end unknown-hw adaptive + wavec + domain isolation closed-loop bench [32]`）；Wave 语言侧参考 `wave-stage0` 提交 `8aba3c8` 的 `docs/WAVE_0_1_ALPHA_1_SPEC.md`。
> 本文所有物理地址、ABI 偏移、模块名和函数名均直接取自 `bare/layout.wave`、`bare/image.wave`、`bare/stage2.wave` 与 `val/*.wave` 的源码或文件头注释。
> 配套文档：逐层实现见 [`KERNEL_TO_ARCHITECTURE.md`](KERNEL_TO_ARCHITECTURE.md)，模块清单见 [`MODULE_INVENTORY.md`](MODULE_INVENTORY.md)。既有文档 [`FATE_ARCHITECTURE.md`](FATE_ARCHITECTURE.md)（P0–P5 + Phase A–C 里程碑）与 [`VALOS_ARCHITECTURE_SPEC.md`](VALOS_ARCHITECTURE_SPEC.md)（规范性契约）仍然有效；本文在其基础上补齐 Stage 1–11B 与 Wave v0.1.0-alpha.1 之后的现状。

---

## 1. 一句话定义

Val-OS 是用 Wave 语言写成的独立操作系统（不是 Linux）。它以 Ring-0 的物理真相为根，用去中心化的 **FateBus** 作为协调面，用 **Fate-0 / Fate-1 / Fate-2** 三层闭环自优化统一治理 CPU、SMP、内存、DMA、设备、GPU/RTX 4090、显示、应用与加密；GPU 是可选加速器，没有 GPU 时语义完整保留。

---

## 2. 完整分层架构图

```mermaid
flowchart TB
    subgraph HW["硬件 / 固件"]
        BIOS["BIOS：INT 13h 读盘、INT 15h E820 → 0x5000..0x5FFF"]
        PCI["PCI 设备：e1000 / rtl8139 / xHCI / AHCI / NVMe / AC97 / VirtIO-GPU / edu"]
        HOST["宿主 RTX 4090：wave_gpud.exe TCP 5577（经 10.0.2.2）"]
    end

    subgraph BARE["bare/ 机器层"]
        BOOT["boot.wave 启动扇区"]
        S2["stage2.wave 读盘、E820、页表 0x90000、进长模式"]
        START["start.wave / irq.wave / sys_entry.wave / proc.wave"]
        AP["smp_tramp.wave / ap.wave / dynamic_frames.wave"]
        WN["wave_native.wave / runtime_abi.wave 调用约定与服务表"]
        LAY["layout.wave 物理分区与 Wave ABI 常量"]
    end

    subgraph F0["Fate-0：Ring-0 静态原生模块（21 个，编入 valkern.bin）"]
        BC["boot_core / kernel_native / hw_native"]
        MMU["mmu_core 每核页表与 CR3"]
        SMP["smp_core + smp_ws 每核表、work-stealing"]
        IRQ["cpu_core / irq_core IDT、GDT/TSS、PIC"]
        PC["proc_core / fd_core / sys_core / ksvc_abi"]
        TILE["tile_core / table_arena / fate_core"]
        BLK["ata_core / blk_core / ps2_core"]
        GN["gpu_native / gpu_cpu / gpu_transport / vfs_native"]
    end

    subgraph BUS["FateBus 共享物理契约窗口 0x2F00000..0x2FFFFFF"]
        DIR["Directory 0x2F00000"]
        HB["H-Block 0x2F01000 硬件真相"]
        ORING["每核 O-Ring 0x2F10000"]
        PDB["P-DoubleBuf 0x2F04000 四步发布"]
        CERT["Cert-Block 0x2F08000 每域 64 B"]
        DOM["fate_domain 0x2F03800 用户域表"]
        REG["fate_registry 0x2F54800 模块注册表"]
    end

    subgraph F1["Fate-1：系统服务层（out/val.wave）"]
        FG["fate_global fg_step 全局编排"]
        SPACE["space 逻辑空间 / 物理实现 / d_eff"]
        FOUR["四元：BlackHole / MeshBrain / MultiNova / BaseForce"]
        VOY["voyager 有界探索与回滚"]
        MATH["math / math_gpu / eq_lib / fate_algebra"]
        COL["collapse 五阶段 W^X Wave Collapse"]
        ALG["alg_group G0..G4 代数组"]
        LF["layout_fate 动态 Space 缓冲与 ABI 布局"]
        WAL["task_wal 持久化与自愈"]
    end

    subgraph COMP["计算图与加速后端"]
        OPG["opgraph_fate 算子图 IR、融合、tile 调优"]
        BE1["CPU 标量"]
        BE2["SMP AP tile 内核"]
        BE3["gpu_hw VirtIO-GPU"]
        BE4["gpu_rtx 宿主 RTX 4090"]
        BE5["llm_iface inf-vein 槽"]
    end

    subgraph DRV["自适应驱动 / DMA / 串行化"]
        DEV["dev / iface / driver 类匹配与通用兜底"]
        ADP["adapt 未知 PCI → 生成 Wave 驱动 → 端内编译 → 试运行"]
        DMA["hw.wave 统一 DMA 池 0x1400000..0x1600000"]
        FIFO["G3 SERIAL + FIFO 队列 sf_push / sf_drain"]
        DD["usb / disk / net / wifi / audio / audio_hal / gpu"]
    end

    subgraph SEC["安全与双轨加密"]
        RIGHTS["rights / cred / ksvc 权限"]
        CRY["crypto_fate 双轨 + crypto_std RFC 实现"]
        UPD["update VPKG v1 签名热更新"]
    end

    subgraph F2["Fate-2 与上层管线"]
        FAPP["fate_app 门面"]
        VFS["vfs / vol / store / fs VALVOL2"]
        REND["surface / gfx2d / compositor / display_hal / disp_governor / rend3d / particle"]
        IME["unicode / font / ime / clipboard"]
        APP["app_runtime / app_pipeline 应用运行时"]
        SH["shell / desk / wm / panel / web / office"]
        WC["端内 /wavec.wave 自举编译器"]
        LLM["llm_api / llm_ctrl D2 控制面"]
    end

    BIOS --> BOOT --> S2 --> START
    S2 --> AP
    LAY -.-> BARE
    START --> F0
    WN --> F0
    PCI --> DEV
    F0 --> BUS
    BUS --> F1
    SPACE --> FOUR
    FG --> SPACE
    FG --> VOY
    FG --> COL
    FG --> ALG
    FG --> REG
    MATH --> ALG
    LF --> SPACE
    OPG --> BE1
    OPG --> BE2
    OPG --> BE3
    OPG --> BE4
    OPG --> BE5
    BE4 --> HOST
    BE5 --> HOST
    ALG --> OPG
    DEV --> ADP
    ADP --> COL
    ADP --> WC
    DD --> DMA --> FIFO
    FIFO --> ALG
    CRY --> UPD
    UPD --> APP
    F1 --> F2
    FAPP --> REND
    VFS --> APP
    IME --> APP
    APP --> OPG
    SH --> APP
    SH --> WC
    LLM --> REG
    RIGHTS --> APP
```

---

## 3. 分层职责表

| 层 | 位置 / 产物 | 职责 | 代表文件 |
|---|---|---|---|
| 引导与机器层 | `boot.bin`、`stage2.bin`、`valkern.bin` 前段 | BIOS 启动、E820、页表、模式切换、AP 跳板、寄存器帧、系统调用入口 | `bare/boot.wave`、`bare/stage2.wave`、`bare/start.wave`、`bare/irq.wave`、`bare/sys_entry.wave`、`bare/proc.wave`、`bare/smp_tramp.wave`、`bare/ap.wave`、`bare/dynamic_frames.wave`、`bare/wave_native.wave`、`bare/runtime_abi.wave`、`bare/layout.wave` |
| Fate-0 | `valkern.bin`（21 个 `--static --native-entry` 模块） | 物理真相、页表、SMP、中断、进程、FD、Tile、块设备、GPU 槽协议、边界检查与安全回退 | `val/kernel_native.wave`、`val/mmu_core.wave`、`val/smp_core.wave`、`val/proc_core.wave` 等 |
| FateBus | 物理窗口 `0x2F00000..0x2FFFFFF` | Directory、H-Block、O-Ring、P-DoubleBuf、Cert-Block，以及后续阶段追加的域表、遥测与注册表 | `val/fate_bus.wave` |
| Fate-1 | `out/val.wave` | Space、四元、Mathematics、Voyager、Wave Collapse、全局编排、代数组、布局、持久化 | `val/fate_global.wave`、`val/space.wave`、`val/voyager.wave`、`val/collapse.wave`、`val/alg_group.wave`、`val/layout_fate.wave`、`val/task_wal.wave` |
| Fate-2 | `out/val.wave` | 应用层门面、模块注册、服务监督、显示与桌面、shell | `val/fate_app.wave`、`val/svc_mgr.wave`、`val/mods.wave`、`val/compositor.wave`、`val/shell.wave` |
| 服务镜像 | 卷上 `/vfs.wave`、`/ksvc.wave`、`/nsvc.wave`、`psvc` | VALVOL2、文件权限、网络会话、时间片与处理器选择 | `val/vfs.wave`、`val/ksvc.wave`、`val/nsvc.wave`、`val/psvc.wave` |
| 端内编译器 | 卷上 `/wavec.wave` | Wave 自举编译器（Wave v0.1.0-alpha.1 的位运算、`const`、`mem.*`/`io.*`） | `wavec.wave` |

`build.ps1` 以 `--static --native-entry` 编入内核的 21 个模块：`kernel_native`、`hw_native`、`gpu_native`、`vfs_native`、`gpu_cpu`、`gpu_transport`、`ksvc_abi`、`mmu_core`、`cpu_core`、`smp_core`、`irq_core`、`ata_core`、`ps2_core`、`blk_core`、`tile_core`、`table_arena`、`fate_core`、`fd_core`、`boot_core`、`proc_core`、`sys_core`。

---

## 4. Fate 闭环自优化与 P-DoubleBuf 四步发布

### 4.1 全局闭环 `fg_step`

`val/fate_global.wave` 的 `fg_step(reason)` 是 Fate-1 常驻编排的一步，按源码顺序执行：

```mermaid
flowchart TD
    A["fg_step(reason)"] --> B["f0_self_optimize：Fate-0 局部安全调优"]
    B --> C["fg_drain_all_orings：排空所有每核 O-Ring 观测"]
    C --> D["m_self_optimize / gpu_fate_self_opt / llm_fate_step"]
    D --> E["gpu_hw_route_step / gpu_rtx_route_step：后端路由"]
    E --> F["fg_topo_self_opt：域拓扑阈值自优化"]
    F --> G["由 gb+136/140/144 求 live_i / live_e / live_r（夹在 100..1000）"]
    G --> H["sp_solve_four_elements(0, i, e, r) + sp_sync_cert"]
    H --> I["vg_explore(0)：Voyager 有界探索"]
    I --> J{"Voyager 代际变化？"}
    J -- 是 --> K["wc_collapse(1, 0)：W^X 重新专门化"]
    J -- 否 --> L
    K --> L["fg_publish_global_policy(deff, alive)：P-DoubleBuf 四步发布"]
    L --> M["fa_self_optimize：Fate-2 自优化"]
    M --> N["fr_discover_and_enroll + fr_fate_loop_tick"]
    N --> FB["fbd_step：全局软件 ↔ 硬件双向优化（v0.1.0-alpha.2）"]
    FB --> O["net_fate_adapt_tick / fr_harvest_all / disp_gov_sync / lf_step(3)"]
    O --> P["空闲时 sp_offload_idle(2) / sp_ensure_resident(1)"]
    P --> Q["fg_sync_cert"]
```

### 4.3 全局双向 Fate 优化桥 `val/fate_bidir.wave`（Val-OS v0.1.0-alpha.2）

`fg_step` 在 `fr_fate_loop_tick` 之后调用 `fbd_step()`，把上层软件意图与底层硬件实测放进同一个闭环：

- **向下（软件意图 → 硬件与驱动形态）**：VFS、渲染、网络、应用运行时通过 `fbd_publish_intent(slot, ...)` 写入下行意图槽（`0=VFS 1=RENDER 2=NET 3=APP 4=INF_VEIN` 预留 `5..7=DYNAMIC`），包括延迟敏感 / 吞吐优先、突发大小、帧压力与强有序需求。`fbd_step` 据此选择第 1 层参数（`hw_batch`、`hw_poll_mode`、`hw_coalesce_us`、`hw_qdepth`、Space 密度）和第 2 层驱动 `opgroup` 变体（`fbd_drv_variant`）。`val/hw.wave` 的 `hw_bidir_sync()` 同步这些参数，并回写 DMA 队列水位、顺序错误与操作计数。
- **向上（硬件实测 → 软件与全局调度）**：`fbd_report_hw(slot, ...)` 写入上行遥测槽（`0=HW_DMA 1=ADAPT_DRV 2=BLK 3=NET 4=GPU 5..7=DYNAMIC`），包括平均 / 尾延迟、队列水位、错误率与吞吐。`fbd_step` 据此调整软件侧 `opgroup` 变体（`fbd_sw_variant`）、渲染档位（`fbd_sw_render_tier`）、I/O 合并粒度（`fbd_sw_io_merge`）与计算路由（`fbd_sw_compute_route`）；`val/alg_group.wave` 新增 G5 `ALG_BIDIR_HW` 组投影硬件批量、轮询模式与驱动变体。`inf-vein` 只保留接入槽位，不在此实现其自身能力。
- **第 3 层：动态代码热特化槽位协议（默认关闭）**：`fbd_step` 只统计画像稳定轮次（`fbd_l3_stable` / `fbd_l3_sig`）。热特化开关 `fbd_l3_enabled`、`wc_l3_enabled`、`fr_l3_enabled` 默认均为 0，关闭时 `fbd_l3_ready()` 为 0，`wc_l3_begin` 与 `fr_l3_request` 不接受请求，不会现场重写代码。显式打开后，协议依次为：`fr_l3_request` 登记 → `ad_gen_l3_spec_v2` 生成特化源码并由端内 `/wavec.wave` 编译 → `wc_l3_begin` / `wc_l3_stage_compiled` 放入 Wave Collapse 槽并做 W^X 校验 → `wc_l3_swap` 经 P-DoubleBuf 原子切换 → `wc_l3_rollback` 回滚到上一代，`fr_l3_rollback_note` 记录回滚。

| 物理范围 | 内容 | 所有者 |
|---|---|---|
| `0x2F5C000..0x2F5C07F` | 双向桥头部与实时决策（魔数 `0x46424431` “FBD1”）：第 1 层参数、驱动 / 软件变体、上下行切换计数、第 3 层稳定度与开关（`+84`，默认 0） | `val/fate_bidir.wave`（`fbd_base`） |
| `0x2F5C100..0x2F5C2FF` | 8 个下行软件意图槽，各 64 B | `val/fate_bidir.wave`（`fbd_intent_slot`） |
| `0x2F5C300..0x2F5C4FF` | 8 个上行硬件遥测槽，各 64 B | `val/fate_bidir.wave`（`fbd_hw_slot`） |
| `0x2F5C500..0x2F5C8BF` | 第 3 层按模块热特化跟踪，30 × 32 B | `val/fate_bidir.wave`（`fr_l3_slot`） |
| `0x2F0F200..0x2F0F2FF` | Wave Collapse 内的第 3 层控制块（魔数 `0x4C334853` “L3HS”，开关 `+40`，默认 0） | `val/collapse.wave`（`wc_l3_base`） |

### 4.2 P-DoubleBuf 四步发布协议

`val/fate_bus.wave` 在 `fb_p_base() = 0x2F04000` 实现 `prepare → validate → publish → retire`。策略槽地址为 `fb_p_slot_addr(idx) = 0x2F04000 + 256 + idx * 4096`，每个槽保存 `gen, i_m, e_m, r_m, mode, lim, flags, checksum`。

```mermaid
sequenceDiagram
    participant F as Fate-1 策略生产者
    participant P as P-DoubleBuf 0x2F04000
    participant H as H-Block 0x2F01000
    participant R as 读者（fb_policy_read_begin/end）
    F->>P: fb_policy_prepare(i,e,r,mode,lim,flags)
    Note over P: 若 pb+32（待退休旧代）非 0 则拒绝并计失败 pb+44
    Note over P: 写入非活动槽 1-act，next_gen = pb+8 + 1，状态 pb+24 = 1
    F->>P: fb_policy_validate()
    P->>H: 读取 h_lim = H-Block+48
    Note over P: 校验 gen、i/e/r ∈ [0,1000]、mode ∈ [0,7]、lim > 0、lim ≤ h_lim、校验和
    alt 校验失败
        P-->>F: 返回 0，状态清 0，不翻转活动槽
    else 校验通过
        Note over P: 状态 pb+24 = 2
        F->>P: fb_policy_publish(expected_gen)
        Note over P: 要求状态为 2 且 expected_gen = old_gen + 1
        Note over P: 记录旧代 pb+32 与当时读者数 pb+40，翻转活动槽 pb+4，pb+8 = 新代
        R->>P: fb_policy_read_begin() 读者计数 pb+28 + 1
        R->>P: fb_policy_read_end() 读者计数 - 1
        F->>P: fb_policy_retire(old_gen)
        Note over P: 仅当 pb+40 == 0 且 pb+28 == 0（无读者）才清零旧槽
    end
```

同一四步模式在其他层复用：`opgraph_fate.wave` 的 tile 调优与 Stage 11A 后端选择使用本地 P-DoubleBuf 计划；`update.wave` 的热更新流程为 `fetch/stage → prepare → validate（摘要 + 签名 + 防降级）→ publish(gen+1) → 保留上一代供回滚`。

---


### 4.4 可插拔外来指令与 ABI 兼容模块（`val/compat.wave`，v0.1.0-alpha.3）

为保持 Val-OS 内核（`Space`、`Fate`、四元、Wave 工具链）100% 纯 Wave 且避免引入冗余“胶囊”抽象，外来语言/指令/ABI 兼容统一收口为一个**默认未加载的可插拔 Wave 系统模块** `val/compat.wave`（`mod_id=13`）：

- **默认零开销**：引导与常规运行时 `compat_loaded() == 0`，不占 `Space` 物理页，不占 `fate_registry` 槽位。
- **按需接入现有底座**：`compat_load(rights_mask)` 动态向 `Space`（`sid=15`）申请 2 页（8 KiB）有界线性内存沙箱，绑定 `fate_domain`（`uid=2013`）与 `rights` 能力位掩码，经 `fr_declare(13, ...)` 被动发现纳入 Fate；`compat_unload()` 完整清零并归还页、域配额与注册表槽位。
- **双向 Fate 加速与故障隔离**：支持 Mode 0（逐指令边界检查解释基线）与 Mode 1（Fate 驱动的批量原生快路径，输出哈希逐比特等价），经 `fate_bidir` 动态槽 5 自动切换并在背压/故障时回退 Mode 0；越界读写（`-1`）、越权系统调用（`-2`）与非法指令（`-3`）均在沙箱内干净拦截（`exc=0`）。


### 4.5 自适应维度 Space、两层 ValFS 与 Fate 纯代数异构融合检索（`val/valfs.wave`，v0.1.0-alpha.4）

- **零硬编码自适应维度 `Space` 引擎（`sp_analyze_dim`）**：基于 `val/math.wave` 的无界 `m_log2_x1000`，直接从无标签观测轨迹的成对距离分布推导连续有效维度 `d_eff`（无硬编码上限与分桶阈值），并按代数方差与自适应 EMA 噪声底动态扩展（升维）或折叠（降维）坐标基，写入 `sp_desc(sid)+80` 并接入 `fate_bidir`（槽 6）。
- **两层 `ValFS` 四元原生文件系统**：外层 `ValPool` 区分 `POOL_FIXED`（本地多盘无单盘上限条带）与 `POOL_REMOVABLE`（物理强制禁止与本地盘跨池条带，每块可移动盘为自包含微卷，并配 FAT32 BPB/8.3 目录兼容适配器）；内层 `Q-Unit` 提供自描述四元对象头 + `Cert-Block`、`P-DoubleBuf` 风格四步双缓冲 CoW 超级块（支持篡改检测与原子回滚）及 O(1) 64 位路径哈希直达索引。
- **Fate 纯代数异构双加速检索**：将 CPU 多核 SMP 与宿主 RTX 4090 CUDA（`gpu_rtx_run(6, 16)`）视为统一代数算力节点（零预设角色分工），按 `alpha` 动态切分 `Space` 内 `MeshBrain` 定长柱状连续分片并行执行，依实测耗时闭环收敛 `alpha`，经 `BlackHole` 归约输出逐比特等价哈希。
- **FateBus 物理窗口**：`0x2F5E000..0x2F5EFFF`（4 KiB，零重叠），`mod_id=14`，`Space sid=16`（6 页 = 24 KiB，卸载时零残留回收），`fate_domain uid=2014`。


### 4.6 Wave 语义包就地坍缩存储（`val/valpkg.wave`）与全局因果时间旅行（`val/chronicle.wave`，v0.1.0-alpha.5）

- **`ValPkg`（`val/valpkg.wave`）**：以 Wave 语义 IR / 代数算子图形式在 `ValFS Q-Unit` 中持久化软件包（内容寻址哈希 + 依赖掩码 + 重写规则），按实时硬件与 Fate 计算画像 `(hw_sig, fate_gen)` 执行代数算子融合与就地坍缩（Variant 1 标量基线 -> Variant 2 4-op 融合 -> Variant 3 全链闭式坍缩）。严格遵循 `P-DoubleBuf` 四步提交（`prepare -> validate(逐比特等价) -> publish(gen+1) -> retire(old_gen)`）与 W^X 封存，命中 `(pkg_hash, hw_sig, fate_gen)` 直接从 `ValFS` 缓存加载，画像变化自动触发重坍缩并退役旧代；保持 `l3_off=1`。
- **`Fate Chronicle`（`val/chronicle.wave`）**：以原子因果帧统一绑定 `ValFS` CoW 超级块/Q-Unit 元数据与载荷、`FateBus` `P-DoubleBuf` + `fate_bidir` 调度策略变体及 `Space` 自适应维度 `d_eff`/坐标基秩，并附加 `Cert-Block` 完整性摘要；当出现跨存储/策略/空间的复合故障回归时，一步原子回滚至目标因果世代，并支持经验证的前向重放。
- **物理窗口与资源分配**：`val/fate_bidir.wave` 槽位在既有 `0x2F5C000..0x2F5CFFF` 页内向后兼容扩展为 16 槽（槽 8..15 位于 `0x2F5C900..0x2F5CCFF`）；`ValPkg` 占用 `0x2F5F000..0x2F5F7FF`（2 KiB，`mod_id=15`、`Space sid=17` 3 页、`uid=2015`、`fbd_slot=7`）；`Fate Chronicle` 占用 `0x2F5F800..0x2F5FEFF`（1792 B，严格位于 Virtio-Serial `0x2F5FF00` 之前，`mod_id=16`、`Space sid=18` 4 页、`uid=2016`、`fbd_slot=8`），两者均在卸载时零残留回收。

### 4.7 系统级高维语义底座（`val/space_mind.wave`）、原生模型热调度底座（`val/ai_fabric.wave`）与核心基础设施动态去硬编码（v0.1.0-alpha.6）

- **`Space Mind`（`val/space_mind.wave`）**：在 `Space` 边界被动捕获 `ValFS Q-Unit`、剪贴板与应用/窗口上下文三源语义对象（`src=7`），由 `sp_analyze_dim` 驱动无上限自适应维度演化（`d_eff=808->3426`，坐标基秩动态升维/折叠 `1->6->1`），复用 Fate 纯代数异构融合引擎将 4 核 SMP 与宿主 RTX 4090 CUDA 融合检索（`alpha=38->6`），并在 `Space` 第 3 页暴露零拷贝只读语义内存视图（`"SMZC"`）直接服务本地 LLM / `inf-vein`。
- **`Fate AI Fabric`（`val/ai_fabric.wave`）**：打通 `val/llm_iface.wave`（`inf-vein`）、`val/disp_governor.wave`（显示/显存自适应调度）与 `val/valfs.wave`：多应用通过引用计数共享同一逻辑模型底座（`shared=1 dup=0`）；Fate 按显示显存压力与分片热度在 `VRAM <-> RAM <-> ValFS Q-Unit` 三层之间执行逐比特校验热迁移（`dem=3 pro=1 mig_ok=1 hash_ok=1`），并支持 `inf-vein` 动态卸载后的 `ValFS` 检查点热恢复（`recov=1`）。
- **六项核心基础设施动态去硬编码**：
  1. `val/boot_core.wave`：移除旧 `bytes > 0x100000`（1 MiB）服务暂存硬限与 1 MiB 固定步长，改为在 `0x1800000..0x2400000`（12 MiB）内按 4 KiB 顺序对齐动态暂存并按 `abi_region() - abi_prefix()`（~2 MiB）校验；同步将 `build.ps1` 中 `machine.wave` 内核缓冲升至 1 MiB。
  2. `val/space.wave`：保留 `0..31` 内联描述符零开销兼容，为 `sid >= 32` 与 `eid >= 256` 引入基于 `Space` 物理页链表的动态溢出页扩缩（每页 20 个 Space 描述符 + Offload Meta），新增 `sp_alloc_sid(min_sid)` 与 `sp_release_sid(sid)`（尾页全空自动回收）。
  3. `val/surface.wave`：移除旧硬编码 `ssid = 16 + slot`（彻底消除与 `valfs=16`、`valpkg=17`、`chronicle=18`、`space_mind=19`、`ai_fabric=20`、`fate_domain` 溢出页 `21` 的撞号），改为调用 `sp_alloc_sid(32)` 动态分配并在 `surf_free` 按存储的 `sid` 精准回收。
  4. `val/fate_registry.wave`：模块槽（`fr_cap_mods()`）、发现事件环（`fr_cap_evts()`）与被动资源表（`fr_res_cap()`）全部支持基于 `Space` 溢出页的动态扩容与空闲回收，消除固定 `30`/`24`/`32` 上限。
  5. `val/fate_domain.wave`：基于 `Space sid=21` 每页 64 域动态扩缩并修复 `fd_dom(d)` 缺失溢出页时误回退 `0x2F03820`（0 号域）的隐患，改为安全返回 `0` 且全部调用点显式判空。
  6. `val/opgraph_fate.wave` & `val/smp_core.wave`：`opg_smp_dispatch` 派发前调用 `sw_wait_aps()` 等待全部 AP 核就绪，`ws_ap_poll` 在算子图模式下每完成一轮窃取后礼让回轮询环，保证多核公平负载均衡（`cores=3`）且结果哈希逐比特等价。
- **物理窗口与资源分配**：`Space Mind` 占用 `0x2F0A000..0x2F0AFFF`（4 KiB，`mod_id=17`、`Space sid=19` 4 页、`uid=2017`、`fbd_slot=9`）；`Fate AI Fabric` 占用 `0x2F0B000..0x2F0BFFF`（4 KiB，`mod_id=18`、`Space sid=20` 4 页、`uid=2018`、`fbd_slot=10`），两者严格位于 `Cert-Block`（`0x2F08000`）与 `Voyager`（`0x2F0C000`）之间的零重叠窗口，卸载零残留。

### 4.8 未知硬件被动探测引擎（`val/fate_probe.wave`）与跨机异构算力织网（`val/fate_mesh.wave`）（v0.1.0-alpha.7）

- **`Fate Probe`（`val/fate_probe.wave`）**：不扰动既有官方绑定驱动，被动扫描 PCIe/MMIO 清单（含真实 QEMU `edu` `1234:11e8`）与合成未知外设描述符；在 `fate_domain`（`uid=2019`）隔离域内实施读优先与严格寄存器边界护栏，拦截越界/只读/DMA 破坏性写入（`rej=4`、`EXCEPTIONS=0`）；拟合寄存器状态机（身份/存活取反/就绪位/阶乘计算/DMA 能力）后直接交接 `fate_bidir`（`fbd_slot=11`）与 `ad_gen_func_drv_v2` 闭环合成并实测功能驱动（`fact=120`、`match=1`、`opt_t=1 < base_t=31`、`l3_off=1`）。
- **`Fate Mesh`（`val/fate_mesh.wave`）**：将本机 4 核 SMP 与纯 Wave 网络栈上的宿主 RTX 4090 远端节点被动纳入无预设角色的统一 Fate 代数算力节点表；所有远端任务封包经 `val/crypto_fate.wave` 轨 1 TLS 兼容 AEAD/HMAC 认证加密并校验篡改拦截（`enc_ok=1`、`tamper_rej=1`）；多轮纯代数融合分派按实测耗时自适应收敛分派比（`alpha=38->6`、`base_t=232 -> opt_t=84`、逐比特等价 `match=1`），远端节点断连时无缝回退本机计算（`fb_ok=1`、零丢片）。
- **动态 `Space` 与物理窗口分配**：`Fate Probe` 与 `Fate Mesh` 均彻底零硬编码 `sid`，运行时通过 `sp_alloc_sid(32)` 动态获取并在卸载时经 `sp_release_sid` + `fg_domain_release` + `fr_deregister` 零泄漏回收；仅保留经校验无重叠的 256 B FateBus 遥测头：`Fate Probe` 位于 `0x2F09800..0x2F098FF`（`mod_id=19`、`uid=2019`、`fbd_slot=11`），`Fate Mesh` 位于 `0x2F09900..0x2F099FF`（`mod_id=20`、`uid=2020`、`fbd_slot=12`），均严格位于 Cert-Block（`<= 0x2F0903F`）与 Space Mind（`0x2F0A000`）之间。
- **G4 `LAYOUT_OPT` 去悬崖修复（`val/alg_group.wave`）**：解除旧 `metric >= 60` 硬编码阈值（`val.wave` 跨过 40% 代码窗口时导致 `target_i` 坍塌），改为 `50%/25%` 分级策略。

### 4.9 模块化桌面骨架与新框架组合总线（`val/desk_shell.wave` + 6 个 `desk_*` 模组）（v0.1.0-alpha.8）

- **总装调度壳（`val/desk_shell.wave`）**：`mod_id=21`（`desk_shell`）、`uid=2021`、`fbd_slot=13`、经校验无重叠的 256 B FateBus 遥测头 `0x2F09A00..0x2F09AFF`（严格位于 `Fate Mesh` `0x2F09900..0x2F099FF` 与 `Space Mind` `0x2F0A000..0x2F0AFFF` 之间）；模组组合表直接存放在 `sp_alloc_sid(32)` 动态分配的 `Space` 页中（每页 64 项 × 64 B，按需 `sp_grow` 扩容，零固定上限、零硬编码 `sid`），提供按需挂载（不阻塞启动）、跨模组事件路由、单模组热启停/热重载（`desk_shell_toggle_mod`）以及 LIFO 零泄漏卸载。
- **6 个可组合空壳/桩子模组**：`val/desk_wm.wave`（窗口与动态 `Space` surface 合成桩）、`val/desk_bar.wave`（顶栏/Dock/状态快照桩）、`val/desk_launcher.wave`（启动器与 `Space Mind`/`ValPkg` 语义检索桩）、`val/desk_input.wave`（输入路由 + Wave 原生 IME/剪贴板/IPC 桩）、`val/desk_panel.wave`（控制中心 + `disp_governor`/`Chronicle`/`AI Fabric`/`Fate Probe` 钩子桩）、`val/desk_theme.wave`（主题与 2D/3D/粒子画质档位令牌桩）。
- **关联老模块新框架兼容升级**：`val/surface.wave` 清理过时 `16..23` 注释并新增 `surf_space_sid`；`val/compositor.wave` 新增 `comp_win_valid`/`comp_win_sid`/`comp_win_role`/`comp_focused_win`；`val/disp_governor.wave` 新增 6 个只读状态访问器；`val/fate_registry.wave` 注册 `mod_id=21`；旧 `val/desk.wave` 保持原样未触碰。

## 5. 物理内存、扩展 ABI 与 Fate 物理窗口

### 5.1 物理分区（`bare/layout.wave`）

| 常量 | 值 | 含义 |
|---|---|---|
| `TABLE_ARENA_BASE` / `TABLE_ARENA_END` | `0x2400000` / `0x2800000` | 动态表内存区（`table_arena.wave`） |
| `SMP_ARENA_BASE` / `SMP_ARENA_END` | `0x2800000` / `0x2C00000` | SMP 每核区 |
| `MMU_POOL_BASE` / `MMU_POOL_END` | `0x2C00000` / `0x2F00000` | 按需页分配池 |
| `PROCESS_AREA_BASE` | `0x4000000` | 进程区起点 |
| `PROCESS_REGION_STRIDE` | `0x400000` | 每进程槽步长（= `abi_region() * 2`） |

### 5.2 Wave ABI 常量（`bare/layout.wave`）

| 函数 | 值 | 含义 |
|---|---|---|
| `abi_code()` | `0x401000` | Wave 代码段虚拟基址 |
| `abi_data()` | `0xE00000` | Wave 线性数据窗口基址（扩展后的 ABI；`wavec.wave` 同样以 `0xE00000` 为线性内存基址） |
| `abi_linear()` | `0x100000` | 线性窗口大小（1 MiB） |
| `abi_region()` | `4096 * 512 = 0x200000` | 一个页目录项覆盖的 2 MiB |
| `abi_origin()` | `0x400000` | 代码区所在 2 MiB 区域起点 |
| `abi_stack_region()` | `0x1000000` | 栈区域 |
| `abi_stack_base/mid/top()` | `0x10D0000` / `0x10E0000` / `0x10F0000` | 栈基址、中点、栈顶 |
| `abi_park_base()` | `0x5000000` | 停放区 |
| `abi_version()` | `4` | Wave ABI 版本 |
| `abi_ticks()` / `abi_hz()` / `abi_refresh()` | `0x3000` / `+4` / `+32` | 时钟槽 |
| `abi_lang()` / `abi_dispatch()` | `0xDA000` / `+8` | 语言桥 |
| `abi_user_bridge()` | `abi_data() - 4096` | 用户桥页 |
| `abi_user_ctrl()` | `abi_user_bridge() - 4096` | 每进程私有 RW 控制页 |
| `abi_user_surf()` | `abi_user_ctrl() - 30 * 4096` | 零拷贝用户 Surface 窗口（30 页） |
| `abi_mbox_off()` / `abi_mbox_bytes()` | `0xE8000` / `448` | 服务邮箱（由旧 `0x3E000` 迁来） |
| `abi_io_off()` / `abi_io_bytes()` | `0xEA000` / `4096` | `abi_io` 弹跳缓冲（由旧 `0x40000` 迁来） |
| `abi_argv_off()` | `0xF0000` | 进程参数页 |
| `abi_gpu_state_end()` | `0xE1000` | GPU 状态块 `0xE0000..0xE0120` 之后的边界 |
| `abi_heap_limit()` | `0xCF000` | Tile 堆上限 |
| `abi_bridge_mb()` | `0x204800 - abi_data()` | 桥接邮箱相对偏移 |

### 5.3 引导装载地址（`bare/image.wave`、`bare/stage2.wave`）

- `boot.bin` 以 `image(0x7C00, 16)` 生成，长度必须为 512 B。
- `stage2.bin` 以 `image(0x8000, 16)` 生成，入口 `stage2_entry` 必须位于 `0x8040`。
- 内核映像以 `image(0x200000, 64)` 生成；`stage2.wave` 把内核装到 `0x200000`，并用 `(abi_origin() - 0x200000) / 512` 限制内核扇区数，即内核必须在 `abi_origin() = 0x400000` 之前结束（上限 2 MiB）。`image.wave` 末尾同样检查 `position() > abi_origin()` 时报 `kernel overlaps Wave payload`。
- 引导期页表根在 `0x90000`（`stage2.wave` 写入 `0x91003`）。
- E820 原始表位于 `0x5000..0x5FFF`，魔数 `0x45383230`。

> 与既有文档的差异：`docs/FATE_ARCHITECTURE.md` 与 `docs/VALOS_ARCHITECTURE_SPEC.md` 记录的是 ABI 扩展（提交 `93d63ba` “Expand Wave ABI to 10 MiB 2 MiB-aligned window”）之前的内核装载地址 `0x20000` 与 448 KiB 上限。当前代码已改为 `0x200000` 装载、上限 2 MiB，本文以当前代码为准。

### 5.4 物理内存总览图

```mermaid
flowchart LR
    subgraph LOW["低址区"]
        E820["0x5000..0x5FFF E820"]
        PT["0x90000 引导页表根"]
    end
    subgraph KERN["内核映像"]
        K["0x200000..  valkern.bin（上限到 0x400000）"]
    end
    subgraph WAVEABI["Wave ABI 窗口"]
        CODE["0x401000 abi_code"]
        DATA["0xE00000 abi_data 线性窗口 1 MiB"]
        SLOT["数据窗口内：0xD8000 fate_page，0xD9000 tile_page，0xE8000 邮箱，0xEA000 abi_io，0xF0000 argv"]
    end
    subgraph DMA["架构统一 DMA 池"]
        D["0x1400000..0x1600000（2 MiB），自顶向下 bump"]
    end
    subgraph ARENA["表 / SMP / MMU"]
        T["0x2400000..0x2800000 TABLE_ARENA"]
        S["0x2800000..0x2C00000 SMP_ARENA"]
        M["0x2C00000..0x2F00000 MMU_POOL"]
    end
    subgraph FW["Fate 共享窗口"]
        F["0x2F00000..0x2FFFFFF"]
    end
    subgraph PROC["进程区"]
        P["0x4000000 起，每槽 0x400000"]
    end
    LOW --> KERN --> WAVEABI --> DMA --> ARENA --> FW --> PROC
```

### 5.5 FateBus / FateGlobal / FateRegistry 物理窗口分布

| 物理范围 | 内容 | 所有者 |
|---|---|---|
| `0x2F00000..0x2F00FFF` | Directory Page（魔数 `0x46425553` “FBUS”，`+0x100` 起 APIC id → O-Ring 查找表） | `val/fate_bus.wave`（`fb_dir_base`） |
| `0x2F01000..0x2F02FFF` | H-Block（8 KiB，硬件真相与规范化 E820） | `val/fate_bus.wave`（`fb_h_base`） |
| `0x2F03000..0x2F03FFF` | FateGlobal 头与 64 个 O-Ring 游标（`0x2F03100..0x2F032FF`） | `val/fate_global.wave`（`fg_base`） |
| `0x2F03300..0x2F033FF` | 算子图 / 应用管线遥测扩展：`+0..+32` Stage 10，`+36..+68` Stage 11A，`+72..+104` Stage 11B | `val/opgraph_fate.wave`（`opg_fb_base`）、`val/app_pipeline.wave` |
| `0x2F03400..0x2F035FF` | Task WAL 状态（“TWAL”） | `val/task_wal.wave` |
| `0x2F03600..0x2F037FF` | 自适应 / 自愈 / 重绑定状态（“FADP”） | `val/task_wal.wave` |
| `0x2F03800..0x2F03BFF` | 用户域表：魔数 `0x46444F4D` “FDOM”，域描述符 `0x2F03820 + d*64`（最多 8 个），其后为拓扑计数与阈值（`+560` 初始 6000）；`+604..+620` audio_hal，`+624..+652` gpu_equiv，`+656..+692` llm_iface，`+696..+724` gpu_hw，`+728..+752` gpu_rtx，`+756..+796` layout_fate，`+800..+828` DMA 池，`+832..+864` Stage 8A，`+868..+900` Stage 8B，`+904..+936` crypto_fate，`+940..+972` update，`+976..+1008` smp_ws | `val/fate_domain.wave`（`fd_base`）及各阶段模块 |
| `0x2F03C00..0x2F03FFF` | SMP work-stealing 共享块（魔数 `0x57535339`）与 nsvc 实时 DMA 发布（`+900..+916`） | `val/smp_core.wave`、`val/smp_ws.wave`、`val/net.wave` |
| `0x2F04000..0x2F07FFF` | P-DoubleBuf（16 KiB） | `val/fate_bus.wave`（`fb_p_base`） |
| `0x2F08000..0x2F0BFFF` | Cert-Block（16 KiB，每域 64 B，`fb_cert_entry(idx) = 0x2F08000 + 64 + idx*64`） | `val/fate_bus.wave`（`fb_cert_base`） |
| `0x2F0C000..0x2F0DFFF` | Voyager（`0x2F0C080` 已验证参数组，`0x2F0C0C0` 候选组，`0x2F0C100..0x2F0C13F` 离线重放元数据） | `val/voyager.wave`、`val/task_wal.wave` |
| `0x2F0E000..0x2F0EFFF` | Mathematics 状态、`0x2F0E400` FateAlgebraMeta（“FALG”）、`0x2F0E600` GPU 延迟环 | `val/math.wave`、`val/math_gpu.wave`、`val/fate_algebra.wave` |
| `0x2F0F000..0x2F0FBFF` | Wave Collapse：目录 `0x2F0F000`（“WCOL”）、槽描述符 `0x2F0F100 + idx*128`、槽代码 `0x2F0F400 + idx*1024` | `val/collapse.wave` |
| `0x2F0FC00..0x2F0FFFF` | Fate-2 门面（“FAPP”），`0x2F0FD80..0x2F0FDFF` UI 冻结元数据 | `val/fate_app.wave`、`val/task_wal.wave` |
| `0x2F10000..0x2F4FFFF` | 每核 O-Ring（64 × 4 KiB） | `val/fate_bus.wave`（`fb_oring_base`） |
| `0x2F50000..0x2F547FF` | Space 根（“SPAC”）、32 个逻辑空间描述符（`+0x100` 起，各 128 B）、256 个 extent（`+0x2000` 起，各 32 B）、卸载元数据 `0x2F54000..0x2F547FF` | `val/space.wave` |
| `0x2F54800..0x2F557FF` | FateRegistry：头 `0x2F54800..0x2F5487F`（魔数 `0x46524547` “FREG”），30 个模块描述符 `0x2F54880 + idx*128` | `val/fate_registry.wave` |
| `0x2F55800..0x2F55FFF` | 发现事件历史环（“FEVT”，32 B 头 + 24 × 80 B 记录） | `val/fate_registry.wave` |
| `0x2F5C000..0x2F5CFFF` | 全局双向 Fate 优化桥（“FBD1”）：头部与决策、8 个下行意图槽、8 个上行遥测槽、第 3 层模块跟踪（默认关闭），见 §4.3 | `val/fate_bidir.wave` |
| `0x2F5D000..0x2F5DFFF` | 可插拔外来兼容模块遥测头（“CMP1”）、VM 寄存器与字节码暂存区（默认未加载） | `val/compat.wave` |
| `0x2F56000..0x2F5BFFF` | Virtio-Serial RX / TX virtqueue | `val/gpu_transport.wave` |
| `0x2F5FF00..0x2F5FF3F` | vring 元数据 | `val/gpu_transport.wave` |
| `0x2F60000..0x2FFFFFF` | Space 物理块后备池（640 KiB = 160 × 4 KiB） | `val/space.wave` |

### 5.6 Wave 数据窗口内的动态布局

`bare/layout.wave` 把服务邮箱和 `abi_io` 固定在 GPU 状态块之上、参数页之下，使从 `0x4000` 增长的静态 `buf` 与字符串池、以及到 `0xCF000` 为止的 Tile 堆都无法碰到它们：

```
数据窗口偏移（相对 abi_data = 0xE00000）
0x04000  静态 buf + 字符串池起点
   ...
0xCF000  abi_heap_limit（Tile 堆上限）
0xD8000  fate_page（fate_core 槽块）
0xD9000  tile_page（tile_core 槽块）
0xDA000  abi_lang
0xE0000..0xE0120  GPU 状态块
0xE1000  abi_gpu_state_end
0xE8000  abi_mbox_off（448 B 服务邮箱）
0xEA000  abi_io_off（4096 B 弹跳缓冲）
0xF0000  abi_argv_off（进程参数页）
```

大块缓冲 `comp_fb`（65536 B）、`surf_color_pool`（65536 B）、`surf_z_pool`（16384 B）、`aud_pcm`（20480 B）、`http_rsp`（16384 B）、`part_pool`（12288 B）、`web_raw`（8192 B）由 `layout_fate.wave` 在首次使用时实现为 Space `sid 8` 的一段连续池块切片（合计 204800 B），从池顶向下申领，保证动态 Surface 仍能从低端取得连续页。

---

## 6. Wave v0.1.0-alpha.1 编译与端内自举流程

```mermaid
flowchart LR
    SRC["Wave v0.1.0-alpha.1 源码：位运算、const、struct、mem.*/io.*、作用域 fate、opgroup"]
    W0["wave0（wave-stage0 宿主编译器）"]
    WC0["wavec.wave 源码"]
    B1["B1 = wave0 编译 wavec.wave"]
    B2["B2 = B1 编译 wavec.wave"]
    FP{"B1 == B2 ?"}
    IMG["build.ps1：wave0 wavec.wave → out/wavec_bare.wave"]
    SEED["mkimg.wave 种子 /wavec.wave（权限 420）"]
    GUEST["Val-OS 内：/wavec.wave src out"]
    RUN["wave 运行输出镜像"]

    SRC --> W0
    WC0 --> W0 --> B1 --> B2 --> FP
    FP -- "是：90,442 B，SHA256 833b365e…cbc68e" --> IMG
    IMG --> SEED --> GUEST --> RUN
```

- **宿主自举不动点**：`wave-stage0` 的 `wavec.wave` 已完成 Wave v0.1.0-alpha.1 全语法自举（`0xE00000` 线性基址，支持 `& | ^ << >>`、`const`、紧凑 `struct`、`mem.*`/`io.*`、作用域 `fate { ... }` 与一等 `opgroup`；移除 `tname` 缓冲后容量为 256 个函数、131,072 B 源码、32,768 个 token、131,072 B 代码、2,048 个调用点）。`B1` 与 `B2` 逐字节一致：90,442 B，SHA256 `833b365e0aab5e49e6762f2137d7a57686ca43b18b624f660f0faaff50cbc68e`。
- **自举覆盖**：Wave v0.1.0-alpha.1 全部语法特性（含 `struct`、作用域 `fate { ... }` 与 `opgroup`）均已在 `wavec.wave` 中自举实现，端内 `/wavec.wave` 与宿主 `wave0` 语义一致。
- **Val-OS 端内编译**：`bare/mkimg.wave` 把 `out/wavec_bare.wave` 作为 `/wavec.wave` 放入卷。`val/proc_core.wave` 在执行名为 `wave0` 的程序时，把加载目标改为 `pr_read(state, 81)` 并把名字改写为 `wavec`，因此 shell 的 `compile src dst`（经 `vps_compile` → `syscall.exec4("wave0", src, "-o", dst)`）在裸机上实际由 `/wavec.wave` 完成；若第三参数为 `-o`，输出路径取第四参数。
- **`[31] fate_wavec_selfhost`**：在 VFS 写入 302 B 的 Wave v0.1.0-alpha.1 源码 `/tmp/sh_src.wave`（含 `struct`、`const`、`opgroup`、作用域 `fate { ... }`、原生位运算与 `io.out`），以 `syscall.exec4("/wavec.wave", src, out, "")` 编译到 `/tmp/sh_out.wave`，检查 1,410 B 输出以 `WAVE` + 版本 4 开头，再用 `wave` 运行，输出 `8 4 2 8 14 6 8 8`，最后删除临时文件。记录结果：`[31] fate_wavec_selfhost src= 302 wr= 0 cc= 0 out= 1410 magic= 1 run= 0 mkdir= 0 inv= 0 ro= 1 used= 0 clean= 1 PASS`。

---

## 7. 与既有文档的关系

| 既有文档 | 关系 |
|---|---|
| `docs/FATE_ARCHITECTURE.md` | P0–P5 + Phase A–C 的设计与里程碑记录；其 `[0x2F00000, 0x3000000)` 表未包含之后追加的 `0x2F03300` 遥测、`0x2F03800` 域表、`0x2F03C00` SMP 块与 `0x2F54800` 注册表，本文 §5.5 补齐 |
| `docs/VALOS_ARCHITECTURE_SPEC.md` | 规范性公理与契约；其 §13 的“未提交扩展”所列模块现已入库 |
| `docs/VALOS_ARCHITECTURE_EXPLAINER.md` | 面向评审的解读 |
| `docs/ROUTE.md`、`docs/FEATURES.md` | 默认验证路线与功能清单 |
| `docs/PURE_WAVE.md` | 原生 Wave 运行时与 C → Wave 模块映射 |
