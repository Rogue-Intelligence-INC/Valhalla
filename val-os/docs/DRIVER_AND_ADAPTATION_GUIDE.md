# Fate 自动识别与未知硬件自适应驱动技术指南

> 代码基线：`Valhalla/val-os` 提交 `ad33770`。本文说明设备清单、类匹配、未知设备自适应、各类设备驱动，以及统一 DMA 池与串行化 FIFO 队列的实现。

---

## 1. 设计定位

Val-OS 的驱动路径不是“每个设备一套手写驱动”，而是由框架分层接管：

1. **清单**：`val/dev.wave` 扫描 PCI 与平台设备，形成设备记录。
2. **类匹配与兜底**：`val/driver.wave` 按 PCI 类码给每个设备分配驱动号与路由；无法匹配的设备标记为未知（驱动号 14），启动继续。
3. **未知设备自适应**：`val/adapt.wave` 对未知设备读取 BAR 与实时 ID，生成 Wave 驱动源码，调用端内编译器编译，试运行并核对设备本地回执，再经 Wave Collapse 试验槽发布。
4. **资源接管**：`val/hw.wave` 统一管理 DMA 区域与队列，驱动不携带自己的 DMA 地址；队列提交 / 完成被动喂给 G3 SERIAL。
5. **纳入 Fate**：`val/fate_registry.wave` 被动发现已声明模块，纳入 Cert-Block 与四元预算调度。

规范性约束（`docs/VALOS_ARCHITECTURE_SPEC.md` §1 公理 5）：探测结果只产出参数与绑定事实，未知硬件只能映射到已验证的协议骨架。

---

## 2. 总体流程

```mermaid
flowchart TD
    A["dev_scan：PCI / 平台设备清单"] --> B["val_driver_adapt：drv_class 分类"]
    B --> C{"驱动号 == 14？"}
    C -- 否 --> D["route 1 通用 / route 2 官方；if_probe 绑定；drv_score 评分"]
    C -- 是 --> E["route 0，drv_unknown + 1"]
    D --> S["val_driver_save → /out/val_drv.mem；dev_publish"]
    E --> F["val_adapt_build（boot.wave / kernel.wave val_large）"]
    F --> G["val_adapt_scan：启用设备，遍历 6 个 BAR，读取实时 id，统计能力链"]
    G --> H["wc_adapt_bind：Collapse 试验槽生成骨架、校验翻转为 RX、执行核对"]
    H --> I["生成 /adapt/d… 驱动源码"]
    I --> J["ad_test_driver：vps_compile 端内编译 → 检查 WAVE 魔数 → vps_run 试运行 → 读取 8 B 回执"]
    J --> K{"回执与实时采样一致？"}
    K -- 是 --> L["ad_commit：保留旧版本为 previous，安装 trial，wc_publish"]
    K -- 否 --> M["wc_zero_slot；若有先前成功记录则 adapt retained，否则 adapt unbound"]
    L --> N["rec+16 = 15，rec+20 = 3，route 3（本地驱动）"]
```

---

## 3. 设备清单与类匹配（`val/driver.wave`）

### 3.1 `drv_class(rec)`

设备记录字段：`rec+0` 位置 `loc`（bus/slot/func 编码），`rec+4` 为 `device*65536 + vendor`，`rec+8` 为类码，`rec+12` BAR，`rec+16` 驱动号，`rec+20` 绑定，`rec+24` 评分，`rec+28` 实时 id。

| 条件 | 驱动号 |
|---|---|
| vendor == 6900（0x1AF4，VirtIO） | 9 |
| class 1，subclass 1 / 6 / 8 | 1 / 2 / 3 |
| class 12，subclass 3 / 5 | 4 / 7 |
| class 2，subclass 128 | 16 |
| class 2，其他 | 5 |
| class 13，subclass 17 | 17 |
| class 13，其他 | 16 |
| vendor == 4318（0x10DE） | 10 |
| class 3 / 4 / 6 / 7 / 8 / 9 | 6 / 12 / 11 / 8 / 13 / 7 |
| 以上都不匹配 | **14（未知）** |

### 3.2 路由与评分

`val_driver_adapt()` 对每个设备：

- 写入驱动号；驱动号 14 时 `route = 0` 并累计未知数。
- 特定 vendor/device 组合置 `route = 2`（官方）：vendor 32902（0x8086）的 device 4110、9237；vendor 6966 的 device 13；vendor 4660（0x1234）的 device 4369。驱动号 2 或 3 也置 `route = 2`。
- `if_probe(i)` 绑定，绑定值 ≥ 2 计入 `drv_bound`。
- `drv_score(bind, driver) = bind*100 + (driver != 0 ? 20 : 0) + (bind >= 2 ? 40 : 0)`。
- 对显示（6）、驱动号 3、网络（5）分别调整 Fate 场参数。
- 最后写入 `poke32(12808, drv_bound)`，保存 `/out/val_drv.mem` 并 `dev_publish()`。

路由含义（`val_driver_pipe`）：0 未知、1 通用、2 官方、3 本地（自适应生成）、4 官方且已优化。`drivers` 命令打印 `PORT`、`ID known/official/generic/unknown`、`OPT`、`LOC`。

---

## 4. 未知设备自适应（`val/adapt.wave`）

### 4.1 `val_adapt_scan(verbose)`

- 仅在 `platform.probe() == 3`（裸机）时工作。
- 遍历清单中 `rec+16 == 14` 的设备，`hw_pci_enable` 启用后遍历 6 个 BAR：I/O BAR 用 `hw_inl` 读，MMIO BAR 用 `hw_bar` + `hw_r32` 读，并写全 1 再恢复原值以探测大小。
- 若状态寄存器能力位（bit 4）置位，沿能力链（偏移 52 起）计数，最多 16 跳。
- 记录 BAR 与 id；verbose 时打印 `UNK bus:slot.func vendor:device bar … id … caps …`，最后打印 `UNK <数量>`。

### 4.2 `val_adapt_build()`

1. 扫描未知设备；数量为 0 时打印 `adapt bound 0` 并返回。
2. 创建 `/adapt` 目录。
3. 为每个未知设备生成路径：PCI ID 唯一时用 vendor/device 命名，同一 PCI ID 出现在多个位置时改用 loc/ids 命名，保证相同 ID 的不同设备拥有独立源文件。路径族包括源文件、活动文件（`b`）、试验文件（`t`）、上一版本（`p`）与回执（`r`），均位于 `/adapt/d…`。
4. `trial = wc_adapt_bind(class, ids, loc)`，`gen = wc_base()+16 的代 + 1`。
5. 生成 Wave 驱动源码（见 4.3），调用 `ad_test_driver`。
6. `passed = ad_commit(trial, gen, rec, view, live)`。
7. 失败时清零试验槽；若 `ad_prior(view, rec)` 表明此前有成功记录则打印 `adapt retained <gen>` 并保留，否则打印 `adapt unbound`。
8. 成功时设置 `rec+16 = 15`、`rec+20 = 3`、`route = 3`。
9. 结束打印 `adapt compiled <n>` 与 `adapt bound <n>`。

### 4.3 生成的驱动源码结构

生成内容依次为：`buf ok 8`；写入 `loc`、`vendor`、`device`、`bar`、`base`；`seen = syscall.hw(0, loc, 0)`，若与记录的 ids 不符则 `syscall.exit(1)`；`syscall.hw(1, loc, 1792)` 启用设备；读取命令 / 状态；按 BAR 类型用 `syscall.hw(12, bar, 0)`（端口）或 `syscall.hw(4, bar, 0)`（MMIO）读取 id，class 1、2、12 有各自的读取偏移；id 为 0 或 `0xFFFFFFFF` 时改用状态值；打印 `adapt driver <vendor> <device> <id>`；id 有效时把 `LIVE` 加 4 字节小端 id 写入回执文件，`syscall.exit(0)`；否则 `syscall.exit(1)`。

### 4.4 `ad_test_driver(src, n)`

- 源文件不存在时写入并设置权限；`ad_matches` 确认磁盘上的源与生成内容逐字节一致，不一致打印 `adapt source mismatch`。
- `vps_compile(src, ad_trial)` 编译（裸机上经 `wave0` 名字改写由 `/wavec.wave` 完成）。
- 读取输出前 16 B，要求前 4 字节为 `0x45564157`（小端 “WAVE”）；编译计数 `ad_mem+4256` 加 1。
- 先把回执文件清零，再 `vps_run(ad_trial)` 试运行。
- 读取回执 8 B，要求前 4 字节为 `0x4556494C`（小端 “LIVE”），返回后 4 字节的实时 id。

### 4.5 `ad_commit(slot, gen, rec, view, id)`

拒绝条件与输出：

| 条件 | 输出 |
|---|---|
| `id == 0` 或 `id == 0xFFFFFFFF` | `adapt missing live receipt` |
| `ad_sample(rec) != id` | `adapt probe mismatch` |
| 先前记录的 PCI 元组相同但实时 id 改变 | `adapt identity changed` |
| `wc_adapt_ready(...) == 0` | 直接返回 0 |

通过后：若已有活动文件且与试验文件逐字节相同则复用；否则把活动文件改名为 previous 保留，再把 trial 安装为活动文件。安装后再次核对试验槽、代与实时采样，`wc_publish(slot, 0) == gen` 时更新实时视图（PCI 元组、id、gen）并打印 `adapt published <gen>`；否则打印 `adapt publication refused` 并恢复 previous。

### 4.6 与 Wave Collapse 的衔接

`val/collapse.wave`：

- `wc_adapt_bind(dev_class, ids, loc)`：选取暂存槽，按 `wc_skel_for_class` 生成已验证骨架，`wc_verify_and_flip_rx` 校验并翻转为 RX，把 ids 与 loc 写入槽描述符 `+80` / `+84`，执行 `wc_exec_slot(slot, ids)` 并与期望值比较，不符则清零并返回 -1。注释明确：已验证的 RX 槽只是试验，不是设备证书；在探测、驱动与回执一致之前，活动槽与代保持不变。
- `wc_adapt_ready(slot, gen, dev_class, ids, loc)`：要求槽不是当前活动槽、`gen` 为下一代、inflight 为 0、骨架匹配、ids / loc 匹配、Voyager 参数代一致、槽状态为 2（已验证 RX）、`perm_w = 0`、`perm_x = 1`。

---

## 5. FateRegistry 被动发现（`val/fate_registry.wave`）

| 项目 | 内容 |
|---|---|
| 窗口 | `0x2F54800..0x2F557FF`：头 128 B（“FREG”），30 个描述符，每个 128 B，起点 `0x2F54880` |
| 事件环 | `0x2F55800..0x2F55FFF`：“FEVT”，32 B 头 + 24 × 80 B |
| 声明 | `fr_declare(mod_id, kind, caps, init_budget, health_init)`；已存在则返回索引；预算下限 64，健康值夹在 1..1000，缺省 1000 |
| 证书域 | 描述符 `+84` 写入 `16 + cnt` |
| 发现 | `fr_discover_and_enroll()` 由 `fg_step` 每个 Fate 周期调用，启动串口可见 `[FateDiscover] linked mod=<id> kind=<KIND> budget=<n>` |
| 闭环 | `fr_fate_loop_tick(epoch)`：预算伸缩、空闲回收、故障自愈 |
| 上报 | `fr_report_usage(mod_id, delta_used, latency_us, err_code)`、`fr_mark_fault` |
| 能力描述 | `fr_set_caps(mod_id, topic_id, perm_level, verbs_ptr)` |

新模块接入方式见 [`USER_AND_DEV_MANUAL.md`](USER_AND_DEV_MANUAL.md) §7。

---

## 6. 各类设备驱动

| 文件 | 设备 | 要点 |
|---|---|---|
| `val/usb.wave` | xHCI、HID 键盘 / 鼠标、USB 大容量存储、蓝牙槽 | `val_usb_init`、`usb_port_reset`、`usb_address`、`usb_control`、`usb_setup_ep`、`usb_bulk`、`usb_parse`、`val_usb_mouse_poll`；DMA 区域由 `dma_region` 提供 |
| `val/disk.wave` | AHCI、NVMe、附属盘 | `dsk_ahci_find`、`dsk_ahci_rw`、`dsk_nvme_find`、`dsk_nvme_admin`、`dsk_nvme_rw`、`val_disk_init`、`val_disk_scan`、`dsk_aux_find`；启动 VALVOL2 仍在内核 |
| `val/blk_core.wave` | 启动卷 AHCI / NVMe 传输 | 内核静态模块 |
| `val/ata_core.wave` | 启动卷 ATA PIO | 内核静态模块 |
| `val/gpu_hw.wave` | VirtIO-GPU | 被动发现与 controlq（GET_DISPLAY_INFO）；DMA 页与分离 virtqueue 来自 `val/hw.wave` 架构辅助函数 |
| `val/gpu.wave` | 显示层与 GPU 计算后端 | 驱动接口、OpenGL 显示、Fate 适应 |
| `val/display_hal.wave` | 显示 HAL | 槽 0 `vbe_lfb`、1 `virtio_gpu_slot`、2 `headless_fb` |
| `val/net.wave` | e1000、rtl8139 | 以太网、ARP、IPv4、ICMP、DHCP、UDP、TCP、DNS；NetAdapt 闭环（`nsvc` 系统调用 66，由 `fg_step` 触发）；Stage 9C 把主 e1000 DMA 块迁入托管 DMA 区，支持在线重定位（静默 RX/TX、在新基址重建描述符、重写 RDBAL/TDBAL） |
| `val/wifi.wave` | RTL8180 | 仅开放网络；DMA 环与缓冲来自托管 DMA 区 |
| `val/audio.wave` / `val/audio_hal.wave` | AC97 | PCM / BDL 来自托管 DMA 区 |
| `val/bt.wave` | 蓝牙 | 无控制器时打印 `bt no radio` |

---

## 7. 统一架构级 DMA 池（`val/hw.wave`，Stage 7A / 8A / 9C）

- 托管区：`dma_span_base() = 20971520`（`0x1400000`），`dma_span_end() = 23068672`（`0x1600000`），容量 2 MiB = 2,097,152 B。
- Stage 8A 起，bump 分配器拥有整个托管区并**自顶向下**增长；所有命名旧区域、VirtIO-GPU 环与 `audio.wave` 都获得新分配、按硬件对齐的基址，而不再使用旧固定槽。旧固定槽只保留在 `dma_rg_legacy(id)` 中，用于证明实时区域已迁离。
- VirtIO-GPU 另有动态 bump 池 `0x1436000..0x1440000`（文件头注释）。

| 区域 id | 长度（B） | 对齐 | 所有者位 | 旧固定基址（十进制） |
|---|---:|---|---|---|
| 1..3 | 16384 / 20480 / 16384 | 4096 | 2（disk） | 20971520 / 21037056 / 21102592 |
| 4..5 | 20480 / 4096 | 4096 | 1（AC97） | 21168128 / 21188608 |
| 6..12、14 | 4096 | 4096 | 4（USB） | 21233664 起 |
| 13 | 65536 | 65536 | 4（USB） | 21364736 |
| 15 | 1,572,864 | 65536（xHCI 传输环段不得跨越 64 KiB 边界） | 4（USB） | — |
| 16 | 32768（e1000：RX 描述符 +0、TX 描述符 +0x1000、RX 缓冲 +0x2000、TX 缓冲 +0x4000） | 4096 | 16 | 19005440（`0x1220000`） |
| 17 | 20480（wifi：RX 环 +0、TX 环 +0x200、RX 缓冲 +0x1000、TX 缓冲 +0x4400） | 4096 | 32 | 19333120（`0x1270000`） |

关键函数：`dma_alloc_aligned`、`dma_alloc_pages`、`dma_region(id)`（首次访问时分配并 `dma_mark(owner)`）、`dma_rg_live`、`dma_used_bytes`、`dma_cap_bytes`、`dma_in_span`、`dma_overlap`、`dma_inv`（重叠 / 越界不变量）、`dma_dyn_regions`、`dma_dyn_relocated`、`dma_bind_ac97`、`dma_bind_disk`、`dma_bind_usb`、`dma_bind_net`、`dma_publish`、`dma_publish_8a`、`dma_publish_usb`。

遥测：

| 位置 | 字段 |
|---|---|
| `0x2F03800+800..+828` | `dma_used`、`dma_cap`、`q_count`、`q_ops`、`ser_trips`、`ser_active`、`migrated_mask`（1 AC97、2 disk、4 USB、8 VirtIO-GPU）、`inv` |
| `0x2F03800+832..+852` | `dyn_regions`、`dyn_relocated`、`fifo_enqueued`、`fifo_drained`、`fifo_order_ok`、`kn_usb_dyn` |
| `0x2F03800+856/+860/+864` | USB 事件环、键盘报告、端点环区的实时地址 |
| `0x2F03C00+900..+916` | nsvc 发布的 `qbase`、`kind`、`net_ok`、wifi DMA 基址、`ip` |

---

## 8. 自动串行化与 FIFO 队列

```mermaid
sequenceDiagram
    participant D as 驱动
    participant Q as dma_q_enter / dma_q_leave
    participant S as FIFO 票据环 sf_*
    participant G as G3 SERIAL（alg_group，端点 700）
    D->>Q: dma_q_enter(owner)
    Q->>G: alg_serial_enter(1, 700)
    Q->>S: sf_push(seq, owner)
    alt 串行模式且门空闲
        Q->>S: 取得门，状态 2（执行），sf_log_exec
    else 串行模式且门被占用
        Q->>S: 状态 1（排队），enqueued / waits / holds + 1
    else 非串行模式
        Q->>S: 状态 2（直接执行）
    end
    D->>Q: dma_q_leave(owner, seq, wait, order_err)
    Note over S: 排队中的票据提前完成 → sf_order_err + 1
    Q->>S: 状态 3（完成）
    alt 完成者持有门
        Q->>S: 释放门，sf_drain 把最小 seq 的排队票据交给门
    end
    Q->>G: alg_serial_leave(1, 700, wait, order_err)
    Q->>Q: dma_publish()
```

- 票据状态：0 新建、1 排队、2 执行、3 完成。
- `sf_drain()` 严格 FIFO：在排队票据中选择 seq 最小者授予门。
- `sf_log_exec(seq)` 记录执行顺序哈希，若 seq 小于上次执行 seq 则记顺序错误。
- `dma_q_step()` 在门空闲时推进下一个票据；`dma_q_drain()` 按 FIFO 顺序排空所有排队票据（用于基准或被动重放）。
- `sf_order_ok()` 在 `sf_order_err == 0` 时为 1。

---

## 9. 相关基准

| 基准 | 验证内容 |
|---|---|
| `[22] fate_dma_queue` | 统一 DMA 池、迁移掩码 15、队列注册、G3 串行模式 0 → 1 → 0、不变量为 0 |
| `[23] fate_serial_dyn_dma` | FIFO 入队 / 出队、顺序正确、15 个动态区域全部迁离旧槽、AC97 / disk / USB / kernel_native USB 均使用动态地址 |
| `[27] fate_smp_net_dma` | SMP work-stealing 与 e1000 / wifi DMA 统一，nsvc 实时 DMA 发布 |
| `[32] fate_unknown_hw_closed_loop` | 未知 PCI 发现、Wave v0.1.0-alpha.1 驱动自动生成、端内 `/wavec.wave` 编译运行、`fate_registry` 纳入 / 调优 / 自愈 / `fr_deregister` 注销与域隔离边界 |
| `[33] fate_bidir_driver_opt` | 功能级多变体驱动合成、静态基线与 Fate 双向自适应路径的同场混合负载对照、第 3 层热特化槽位协议（默认关闭）与回滚 |

实测值与通过标准见 [`BENCHMARK_AND_VERIFICATION.md`](BENCHMARK_AND_VERIFICATION.md)。

---

## 10. 当前边界

- 自适应生成的驱动是“读取并回报实时 id”的探测型驱动，用于证明设备可达并建立绑定；它不是完整的设备功能驱动。
- 端内编译依赖卷上的 `/wavec.wave`，其 Wave v0.1.0-alpha.1 支持范围见 `wave-stage0/docs/WAVE_0_1_ALPHA_1_SPEC.md`（端内 `/wavec.wave` 已完整覆盖 `struct`、作用域 `fate { ... }` 与 `opgroup`）。
- 未知设备的端到端闭环已由 `[32] fate_unknown_hw_closed_loop`（`ad33770`）实测通过：未知 PCI `edu` 发现 → 自动生成 1,019 B Wave v0.1.0-alpha.1 驱动 → 端内 `/wavec.wave` 编译并在 Ring-3 运行 → `fate_registry` 纳入、预算调优（390 → 454）、故障自愈与 `fr_deregister` 零残留注销 → `mmu_core`、`space.wave`、`fate_domain` / `rights` 隔离验证。实测行见 [`BENCHMARK_AND_VERIFICATION.md`](BENCHMARK_AND_VERIFICATION.md) §6.4。
- `ad33770` 在 `val/fate_registry.wave` 新增 `fr_deregister(mod_id)`：找到登记项后，若其已纳入调度则链接计数减 1，把其后的描述符（128 B）与观测记录（256 B）依次前移，清零末尾槽位并把登记计数减 1；成功返回 1，未找到返回 0。

## 11. 功能级多变体驱动与全局双向优化（Val-OS v0.1.0-alpha.2）

### 11.1 功能级多变体驱动合成 `ad_gen_func_drv_v2`

`ad_gen_func_drv_v2(loc, ids, bar, drv_var, batch_sz, poll_mode)` 针对未知 PCI 设备（QEMU `edu`，`1234:11e8`）生成 Wave v0.1.0-alpha.1 功能驱动源码：用 `struct EduDev` 描述设备位置、id、BAR、批量与模式，用 `const` 固化探测到的 `DEV_LOC` / `DEV_IDS` / `DEV_BAR`，并按 `fate_bidir` 当前决策写入 `DRV_VAR`、`DRV_BATCH`、`DRV_POLL`。生成的驱动内含多个等价实现变体（低延迟小批与高吞吐大批等），由端内 `/wavec.wave` 编译后在 Ring-3 运行，写出 24 B 回执：魔数 `FDRV`（`0x46445256`）、实时设备 id、存活标志、因子 `fact=120`、变体操作数 3 与 `struct` 大小 20。

### 11.2 与静态基线的同场对照

`[33] fate_bidir_driver_opt` 在同一设备、同一组突变混合负载下比较两条路径：固定默认参数的静态基线路径，与 Fate 双向闭环在线调整参数和变体的自适应路径。负载依次为低延迟小突发、高吞吐流式、注入故障与背压后的恢复。判定要求自适应路径总耗时小于静态路径、尾延迟不劣于静态路径，且下行与上行切换各不少于 3 次。

### 11.3 第 3 层热特化槽位协议（默认关闭）

`ad_gen_l3_spec_v2(bar, spec_k, spec_b)` 生成按当前设备与画像特化的热路径源码（`struct L3Spec`）。槽位协议由 `wc_l3_begin`、`wc_l3_stage_compiled`、`wc_l3_swap`、`wc_l3_rollback`、`wc_l3_status` 与 `fr_l3_request`、`fr_l3_stage`、`fr_l3_activate`、`fr_l3_rollback_note` 组成。三个开关 `fbd_l3_set_enabled`、`wc_l3_set_enabled`、`fr_l3_set_enabled` **默认关闭**；`[33]` 先确认默认关闭且连续稳定轮次后仍保持空闲，再临时显式打开以验证编译、W^X 入槽、原子切换与回滚，结束时恢复为关闭。
