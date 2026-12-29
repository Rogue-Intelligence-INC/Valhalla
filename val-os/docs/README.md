# Val-OS 技术文档套件

当前 A 测发布版本：**Val-OS v0.1.0-alpha.8**（标准 SemVer，Alpha 测试版），对应 Wave 语言 **v0.1.0-alpha.1**。

> 代码基线：Val-OS v0.1.0-alpha.8（在 `8100613` 的 `v0.1.0-alpha.7` `Fate Probe`/`Fate Mesh` 之上，新增模块化桌面总装壳 `val/desk_shell.wave` 与 6 个可组合空壳桌面模组 `desk_wm`/`desk_bar`/`desk_launcher`/`desk_input`/`desk_panel`/`desk_theme` `[42]`，全部基于动态 `sp_alloc_sid(32)`/`sp_release_sid` 无上限组合表与新框架全面兼容，并补齐 `surface`/`compositor`/`disp_governor`/`fate_registry` 兼容访问器；全量 5 组 QEMU + RTX 4090 验证 `ALGBENCH [1]`–`[42]` 全部 PASS，`EXCEPTIONS=0`，`LEFTOVER_PROCS=0`）；此前基线：Val-OS v0.1.0-alpha.7（在 `b7de76c` 的 `v0.1.0-alpha.6` `Space Mind`/`Fate AI Fabric` 与六项动态去硬编码之上，新增未知硬件被动探测与安全试探引擎 `val/fate_probe.wave` `[40]`、跨机异构算力织网 `val/fate_mesh.wave` `[41]` 及 G4 布局策略去悬崖修复；两模块全程使用 `sp_alloc_sid(32)`/`sp_release_sid` 零硬编码 `sid`；全量 5 组 QEMU + RTX 4090 验证 `ALGBENCH [1]`–`[41]` 全部 PASS，`EXCEPTIONS=0`，`LEFTOVER_PROCS=0`）；此前基线：Val-OS v0.1.0-alpha.6（在 `33d74f2` 的 `v0.1.0-alpha.5` `ValPkg`/`Fate Chronicle` 与 `[36]`–`[37]` 之上，新增系统级高维语义底座 `val/space_mind.wave` `[38]`、原生模型与显存热调度底座 `val/ai_fabric.wave` `[39]`，并完成 `boot_core`/`space`/`surface`/`fate_registry`/`fate_domain`/`opgraph_fate` 六项旧模块动态去硬编码升级），Wave 语言文档基线：`wave-stage0` 提交 `8aba3c8`（Wave v0.1.0-alpha.1）。
>
> 架构基线：内核、Space、Fate、四元与 Wave 工具链保持 100% 纯 Wave，不引入额外“胶囊”抽象；外部语言与指令兼容统一收口为默认未加载的可插拔系统模块 `val/compat.wave`。第 3 层动态代码热特化继续**默认关闭**（`l3_off=1`）。
>
> 本套件中的地址、ABI 偏移、模块名、函数名与基准描述均对照上述提交的源码整理。`[32]` 已在 `ad33770` 合入并通过 QEMU 全量验证，实测结果见 [`BENCHMARK_AND_VERIFICATION.md`](BENCHMARK_AND_VERIFICATION.md) §6.4。

---

## 1. 文档目录

| 文档 | 内容 |
|---|---|
| [`ARCHITECTURE.md`](ARCHITECTURE.md) | 完整分层架构图、分层职责、Fate 闭环 `fg_step`、P-DoubleBuf 四步发布、物理内存与扩展 ABI（`0x401000` / `0xE00000`）、FateBus / FateGlobal / FateRegistry 物理窗口、Wave v0.1.0-alpha.1 编译与端内自举流程 |
| [`KERNEL_TO_ARCHITECTURE.md`](KERNEL_TO_ARCHITECTURE.md) | 从引导链、`bare/`、Fate-0 内核模块、中断与 SMP work-stealing、动态 Space 与 `layout_fate`、`mmu_core` / `fate_domain`、FateBus、四元与代数组、`opgraph_fate` 与 RTX 4090 / inf-vein，到 VFS、渲染、IME、应用管线与热更新的逐层实现 |
| [`USER_AND_DEV_MANUAL.md`](USER_AND_DEV_MANUAL.md) | 环境要求、`build.ps1`、QEMU 运行、`check.ps1` 与五组基准、系统内 `/wavec.wave` 编译运行、shell 命令、`fr_declare` 零胶水接入、应用清单与热更新、故障排错 |
| [`MODULE_INVENTORY.md`](MODULE_INVENTORY.md) | `bare/` 与 `val/` 下全部 `.wave` 模块清单，按分层分组，列出职责、物理窗口或依赖，以及模块规格与登记 id |
| [`DRIVER_AND_ADAPTATION_GUIDE.md`](DRIVER_AND_ADAPTATION_GUIDE.md) | Fate 自动识别、`driver.wave` 类匹配与通用兜底、`adapt.wave` 未知 PCI 设备驱动生成与端内编译、`fate_registry.wave` 被动发现、USB / 磁盘 / GPU / 网络驱动、统一 DMA 池与串行化 FIFO |
| [`SECURITY_AND_CRYPTO_SPEC.md`](SECURITY_AND_CRYPTO_SPEC.md) | 五阶段 W^X Wave Collapse、Cert-Block、地址空间与域边界、账号与能力、双轨加密（Track 1 TLS 1.3、Track 2 自定义密码槽）、VPKG v1 签名与热更新 |
| [`BENCHMARK_AND_VERIFICATION.md`](BENCHMARK_AND_VERIFICATION.md) | `RENDBENCH`、`APPBENCH`、`IMEBENCH`、`MODBENCH`、`ALGBENCH [1]`–`[33]` 的验证目标、通过条件与已保存的实测记录，含 `[32]` 未知硬件自适应端到端闭环的实测结果 |

---

## 2. 按角色的阅读路线

```mermaid
flowchart LR
    subgraph AR["架构师"]
        A1["ARCHITECTURE"] --> A2["KERNEL_TO_ARCHITECTURE"] --> A3["SECURITY_AND_CRYPTO_SPEC"]
    end
    subgraph KD["内核与驱动开发者"]
        K1["KERNEL_TO_ARCHITECTURE"] --> K2["MODULE_INVENTORY"] --> K3["DRIVER_AND_ADAPTATION_GUIDE"] --> K4["SECURITY_AND_CRYPTO_SPEC"]
    end
    subgraph AD["应用与语言开发者"]
        D1["USER_AND_DEV_MANUAL"] --> D2["MODULE_INVENTORY"] --> D3["ARCHITECTURE §6 Wave v0.1.0-alpha.1 自举"]
    end
    subgraph VO["验证与运维"]
        V1["USER_AND_DEV_MANUAL §2–§4"] --> V2["BENCHMARK_AND_VERIFICATION"] --> V3["USER_AND_DEV_MANUAL §9 排错"]
    end
```

### 2.1 架构师

1. [`ARCHITECTURE.md`](ARCHITECTURE.md)：先看 §2 分层架构图与 §3 职责表，再看 §5 物理内存与 Fate 窗口。
2. [`KERNEL_TO_ARCHITECTURE.md`](KERNEL_TO_ARCHITECTURE.md)：了解每层由哪些文件和函数实现。
3. [`SECURITY_AND_CRYPTO_SPEC.md`](SECURITY_AND_CRYPTO_SPEC.md)：了解隔离、证书与加密边界，以及尚未完成的域投影目标。

### 2.2 内核与驱动开发者

1. [`KERNEL_TO_ARCHITECTURE.md`](KERNEL_TO_ARCHITECTURE.md) §1–§5：引导、`bare/`、内核模块、Space、页表。
2. [`MODULE_INVENTORY.md`](MODULE_INVENTORY.md)：查找模块位置与依赖。
3. [`DRIVER_AND_ADAPTATION_GUIDE.md`](DRIVER_AND_ADAPTATION_GUIDE.md)：设备发现、自适应驱动、DMA 与串行化。
4. [`ARCHITECTURE.md`](ARCHITECTURE.md) §5.5：新增共享物理窗口前核对地址。

### 2.3 应用与语言开发者

1. [`USER_AND_DEV_MANUAL.md`](USER_AND_DEV_MANUAL.md) §5–§8：系统内编译、命令、模块接入、应用打包。
2. [`MODULE_INVENTORY.md`](MODULE_INVENTORY.md)：应用运行时、IME、渲染相关模块。
3. Wave v0.1.0-alpha.1 语言细节以 `wave-stage0/docs/WAVE_0_1_ALPHA_1_SPEC.md` 为准。端内 `/wavec.wave` 已完整自举 `struct`、作用域 `fate { ... }` 与 `opgroup` 等全部 Wave v0.1.0-alpha.1 语法（见 `[31] fate_wavec_selfhost`）。

### 2.4 验证与运维

1. [`USER_AND_DEV_MANUAL.md`](USER_AND_DEV_MANUAL.md) §2–§4：构建、运行与回归命令。
2. [`BENCHMARK_AND_VERIFICATION.md`](BENCHMARK_AND_VERIFICATION.md)：逐项通过条件与实测记录。
3. [`USER_AND_DEV_MANUAL.md`](USER_AND_DEV_MANUAL.md) §9：常见故障。

---

## 3. 与 `val-os/docs/` 既有文档的关系

本套件补充而不替代既有文档：

| 既有文档 | 关系 |
|---|---|
| `FATE_ARCHITECTURE.md` | 记录 P0–P5 与 Phase A–C 的设计与 `fatebus` 命令。其中内核装载地址 `0x20000`、上限 448 KiB 属于 ABI 扩展之前的记录；当前代码以 `bare/image.wave` 的 `image(0x200000, 64)` 与 `abi_origin()` 为准，见 [`ARCHITECTURE.md`](ARCHITECTURE.md) §5.3 |
| `VALOS_ARCHITECTURE_SPEC.md`、`VALOS_ARCHITECTURE_EXPLAINER.md` | 2026-12-27 的规范性草案与解读。其中同样保留了 `0x20000` 内核加载基址；当前物理布局以本套件 [`ARCHITECTURE.md`](ARCHITECTURE.md) §5 为准 |
| `FEATURES.md`、`HANDBOOK.md`、`ROUTE.md` | 功能清单、使用手册与默认实施路线。本套件的说明书在其基础上补充 Wave v0.1.0-alpha.1、端内编译与五组基准 |
| `PURE_WAVE.md` | 原生 Wave 运行时与构建边界 |
| `VALOS_SYSTEM_GUIDE.md`、`INTRODUCTION.md`、`README_legacy_v5.md` | 系统介绍与历史版本说明 |
| `WEB.md` | 桌面浏览器模块 |
| `WAVE_PROJECT.md` | Val-OS 与 wave-stage0 的仓库关系 |

建议放入仓库时使用原文件名，放在 `val-os/docs/` 下，不覆盖上述既有文件，并在 `val-os/README.md` 或 `docs/ROUTE.md` 中增加指向本套件 `README.md` 的链接。

---

## 4. 阅读时需要注意的边界

- 桌面 `val/desk.wave` 按既有约定放在最后完善，本套件只在模块清单中列出它。
- “Space 域投影”自动为执行域派发独立 CR3 与 Capability 边界，是后续框架目标；当前隔离机制见 [`SECURITY_AND_CRYPTO_SPEC.md`](SECURITY_AND_CRYPTO_SPEC.md) §4。
- Track 2 当前实现是内部的 `VAL-CUSTOM-AEAD-V1`，`val-crypt` / `yaksha-cipher` 仍是预留槽位。
- `[32]` 已在 `ad33770` 合入：未知 PCI `edu` 发现、1,019 B Wave v0.1.0-alpha.1 驱动自动生成、端内 `/wavec.wave` 编译与 Ring-3 运行、`fate_registry` 纳入 / 调优 / 自愈 / `fr_deregister` 零残留注销，以及 `mmu_core`、`space.wave`、`fate_domain` / `rights` 隔离验证，结果为 PASS。
