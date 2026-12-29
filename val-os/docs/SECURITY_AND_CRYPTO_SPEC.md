# Val-OS 安全、域隔离与双轨加密技术规范

> **v0.1.0-alpha.8 模块化桌面隔离域与零泄漏生命周期更新**：`val/desk_shell.wave` 运行在独立 `fate_domain`（`uid=2021`）与动态 `Space`（`sp_alloc_sid(32)`）内，按需挂载不阻塞启动；单个子模组可独立热禁用/热重载而不影响其余 5 个模组，卸载时严格按 LIFO 逆序销毁全部动态 Surface/窗口、恢复 `disp_governor` 状态、清零动态 `Space` 页与 `0x2F09A00..0x2F09AFF` 头并释放 `FateDomain` 与 `FateRegistry` 表项。

> **v0.1.0-alpha.7 硬件安全试探沙箱与跨机双轨加密织网更新**：`val/fate_probe.wave` 在 `fate_domain`（`uid=2019`）隔离域内强制读优先与寄存器白名单/边界护栏，绝不扰动已绑定官方驱动，主动拦截越界/只读/非对齐/DMA 破坏性写入（`rej=4`、`EXCEPTIONS=0`），且驱动合成保持第 3 层动态热特化默认关闭（`l3_off=1`）；`val/fate_mesh.wave` 使用 `val/crypto_fate.wave` 轨 1 TLS 兼容 AEAD/HMAC 封包认证所有跨机算力调度报文，主动校验单比特篡改拦截（`enc_ok=1 tamper_rej=1`），卸载时清零全部动态 `Space` 页并释放域槽与注册表项。

> **v0.1.0-alpha.6 隔离域、动态边界与模型热迁移完整性更新**：`val/fate_domain.wave` 修复 `fd_dom(d)` 溢出页缺失时的 0 号域回退隐患（安全返回 `0` 且全调用点判空），`val/surface.wave` 改为 `sp_alloc_sid(32)` 动态隔离 `Space` 彻底消除桌面 Surface 与系统核心 `Space` 越界撞号；`val/space_mind.wave` 以只读零拷贝页视图向本地 LLM / `inf-vein` 暴露语义检索结果；`val/ai_fabric.wave` 在 VRAM/RAM/`ValFS` 三层权重热迁移与 `inf-vein` 故障恢复全程校验逐比特摘要（`hash_ok=1 recov=1`）。

> **v0.1.0-alpha.5 语义坍缩与因果回滚完整性更新**：`val/valpkg.wave` 的语义包就地坍缩严格执行 `P-DoubleBuf` 四步验证与 W^X 封存（先验逐比特等价再封只读发布、旧代退役，`wx=1`），且全程保持第 3 层热特化默认关闭（`l3_off=1`）；`val/chronicle.wave` 为每个因果帧计算覆盖 `ValFS` 元数据/载荷、`FateBus`/`fate_bidir` 策略与 `Space` 维度的 `Cert-Block` 摘要（`cert_ok=1`），拒绝向被篡改帧回滚，保证复合故障下全系统原子恢复。

> **v0.1.0-alpha.4 存储完整性与介质隔离更新**：`val/valfs.wave` 在 `ValPool` 层强制隔离 `POOL_FIXED` 与 `POOL_REMOVABLE`（任何跨固定盘/可移动盘条带请求直接拒绝，`rem_iso=1`）；内层 `Q-Unit` 对象头携带 `Cert-Block` 签名与双轨加密标志槽，元数据提交严格执行 `P-DoubleBuf` 风格四步 CoW 校验，超级块被篡改时原子回滚至上一有效代（`cow_rb=1`）。

> **v0.1.0-alpha.3 隔离基线更新**：取消独立的“四元胶囊”冗余概念。原生 Wave 模块继续运行在轻量 `Space` + `fate_domain` + `rights` + W^X 隔离下；外来指令与 ABI 统一收口到默认未加载的可插拔模块 `val/compat.wave`（`mod_id=13`），通过 `Space` 有界页窗口（`sid=15`）、`fate_domain`（`uid=2013`）和 `rights` 能力掩码拦截越界读写（`fault_oob`）、越权调用（`fault_cap`）与非法指令（`fault_op`），卸载后零残留。

> 代码基线：`Valhalla/val-os` 提交 `ad33770`。本文描述 `ad33770` 中已经实现的安全机制；尚未落地的目标（例如面向任意执行域自动派发独立 CR3 的域投影）会明确标注为“未完成”。

---

## 1. 安全机制总览

```mermaid
flowchart TB
    subgraph R0["Ring-0 边界"]
        KABI["ksvc_abi：入口选择、用户地址转换、缓冲区范围检查"]
        KSVC["ksvc：文件权限与路径策略"]
        MMU["mmu_core：每核页表根与 CR3 切换"]
        SLOT["应用进程槽 0x4000000 + (s-1)*0x400000，桥页只读检查 app_bridge_ro"]
    end
    subgraph FB["FateBus 证书与发布"]
        CERT["Cert-Block 0x2F08000：每域 64 B"]
        PDB["P-DoubleBuf 0x2F04000：四步原子发布"]
        DOM["fate_domain 0x2F03800：按 uid 的域表，跨 uid 禁止合并"]
    end
    subgraph WX["动态代码安全"]
        COL["collapse：五阶段 W^X Wave Collapse"]
        ADP["adapt：试验槽 + 实时回执 + 发布前复核"]
    end
    subgraph USR["用户与服务权限"]
        LOGIN["login / user：/etc/passwd name:uid:salt:sha256"]
        RIGHTS["rights（id 41）：能力检查"]
        CRED["cred（id 36）：凭据库，rights_can(4)"]
    end
    subgraph CR["双轨加密与更新"]
        STD["crypto_std：RFC 标准实现"]
        CF["crypto_fate：Track 1 TLS 1.3 / Track 2 自定义槽"]
        HU["update：VPKG v1 SHA-256 + HMAC-SHA256，防降级，回滚"]
    end
    KABI --> KSVC
    MMU --> SLOT
    CERT --> DOM
    PDB --> COL
    COL --> ADP
    LOGIN --> RIGHTS
    RIGHTS --> CRED
    RIGHTS --> HU
    STD --> CF --> HU
```

---

## 2. 五阶段 W^X Wave Collapse（`val/collapse.wave`）

物理窗口：目录 `0x2F0F000`（“WCOL”），槽描述符 `wc_slot_desc(idx) = 0x2F0F100 + idx*128`，槽代码 `wc_slot_code(idx) = 0x2F0F400 + idx*1024`（两个 1 KiB 双缓冲槽）。

| 阶段 | 内容 | 关键函数 |
|---|---|---|
| 1 | 已验证协议骨架：未知或探测到的硬件只映射到已验证骨架 | `wc_skel_for_class`、`wc_skel_check` |
| 2 | Voyager / Fate 参数专门化，读取已验证记录 | `wc_spec_valid`、`wc_pick_staging` |
| 3 | 在 RW+NX 的非活动暂存槽中生成代码（`perm_w=1, perm_x=0`） | `wc_stage_generate`、`wc_zero_slot` |
| 4 | 结构操作码 / ABI / 边界 / W^X 校验，然后先清 W 再置 X，原子翻转为 RO+RX（`perm_w=0, perm_x=1`） | `wc_is_forbidden_byte`、`wc_verify_and_flip_rx` |
| 5 | 原子发布；`inflight == 0` 后退休旧代；支持回滚到已验证 RX 代；同步 Cert-Block | `wc_publish`、`wc_enter` / `wc_exit`、`wc_retire`、`wc_rollback`、`wc_sync_cert` |

`wc_collapse(skel_id, apic_id)` 串联阶段 3–5。设备自适应使用 `wc_adapt_bind` 与 `wc_adapt_ready`，后者要求试验槽不是活动槽、代为下一代、inflight 为 0、状态为已验证 RX 且满足 W^X。

```mermaid
stateDiagram-v2
    [*] --> Skeleton: 阶段 1 选择已验证骨架
    Skeleton --> Specialized: 阶段 2 Voyager 参数
    Specialized --> StagingRW: 阶段 3 写入非活动槽（RW+NX）
    StagingRW --> VerifiedRX: 阶段 4 校验通过，清 W 后置 X
    StagingRW --> Rejected: 校验失败
    VerifiedRX --> Active: 阶段 5 wc_publish
    Active --> Retired: inflight == 0 后退休旧代
    Active --> PreviousRX: wc_rollback
    Rejected --> [*]
```

---

## 3. Cert-Block 与 P-DoubleBuf

- **Cert-Block**（`0x2F08000..0x2F0BFFF`）：`fb_cert_entry(idx) = 0x2F08000 + 64 + idx*64`。`fb_cert_register(domain_id, cap, max_v)` 登记域；`fb_cert_update(domain_id, used, cap, max_v, viol, reclaims, d_eff, active_q)` 更新用量、容量、违例、回收、有效维度与四元掩码。启动自检 `fb_boot_selftest` 登记域 1（RAM 上限）与域 2。验收要求各域 `viol = 0`。
- **P-DoubleBuf**（`0x2F04000..0x2F07FFF`）：`prepare → validate → publish → retire`，详见 [`ARCHITECTURE.md`](ARCHITECTURE.md) §4.2。校验包含 `i/e/r ∈ [0,1000]`、`mode ∈ [0,7]`、`lim > 0`、`lim ≤ H-Block+48`、校验和一致；退休要求读者计数为 0。

---

## 4. 地址空间与域边界

### 4.1 `mmu_core`

- `vm_prepare(state, cpu)` 为每个核分配记录、页表根与 PDPT，并映射代码、数据与栈 PDE；记录链挂在 `state+16`。
- `mmu_core` op 5 返回该核的页表根，op 7 调用 `bare.load_cr3(root)` 切换。
- op 9..14 在映射后按 1 / 4 / 8 字节访问物理地址。

### 4.2 用户进程与应用槽

- README：`run` 把 Wave 文件放进独立地址空间，用户程序在 ring 3 运行。`bare/sys_entry.wave` 通过 `g_ring3` 区分 Ring-0 与 Ring-3 前台子进程的系统调用路径。
- 应用运行时进程槽：`app_slot_area(s) = 0x4000000 + (s-1)*0x400000`；`app_slot_dt(s) = +0x300000`；`app_slot_ut(s) = +0x341000`；控制页 `app_slot_ctrl_gen(s, g) = +0x301000 + (g%64)*4096`。
- `app_bridge_ro(s)`：读取用户页表中桥页（`abi_user_bridge()`）对应 PTE，要求存在、不可写且为用户页，才返回 1。基准输出中的 `ro=1` 表示该检查通过。
- `app_unmap_surf(s, n)` 清除用户 Surface 窗口（`abi_user_surf()` 起，最多 30 页）的映射。
- 用户地址检查由 `val/ksvc_abi.wave` 负责，文件权限由 `val/ksvc.wave` 审核。

### 4.3 `fate_domain` 用户域

- 域表 `0x2F03800`（“FDOM”），最多 8 个域，描述符 `0x2F03820 + d*64`，`+0` uid、`+4` 占用标记、`+20` 预算（`256 * online_cpus`）、`+24` 已用页、`+32` 派发次数。
- `fg_domain_can_merge(a, b)`：只有 `a == b` 才允许合并，跨用户域的中继 / 合并计划被拒绝（基准 `[10]` 的 `deny=-1/-1`）。
- `fg_pick_core(uid)` 只在 AP 核中按 O-Ring 积压选择目标核。

### 4.4 当前边界

- 现有隔离由每核页表根、每应用进程槽映射、桥页只读检查、用户地址检查与按 uid 的域表共同构成。
- “Space 域投影”作为框架能力，为任意执行域自动派发独立 CR3、W^X 与最小权限 Capability 边界，属于后续目标；`ad33770` 中没有以此命名的完整实现。

---

## 5. 账号、登录与能力

- 口令保存在 `/etc/passwd`，格式 `name:uid:salt:sha256`（`val/user.wave`、`val/sha256.wave`）。
- 内核启动时为 root，登录成功后降到该用户并锁住会话；`root` 可改口令、关机和重启（README）。
- `val/rights.wave`（live 模块 id 41）：root（uid 0）拥有全部能力；非 root 的 `rights_can_uid` 允许 1 spawn/proc、2 net、3 fs-write、7 input、8 display，拒绝 4 secrets、5 power、6 update。能力位掩码：1 proc、2 net、4 fs_write、8 secrets、16 power、32 update、64 input、128 display。
- 受能力门控的模块：`cred`（id 36，`rights_can(4)`）、`remote`（id 39，`rights_can(2)`）、`update`（id 37，`rights_can(6)`）、`power`（id 30，halt / reboot 需 right 5）。

---

## 6. 双轨加密

### 6.1 Track 1：标准实现（`val/crypto_std.wave`）

| 算法 | 标准 | 关键函数 |
|---|---|---|
| SHA-256 | FIPS 180-4 | `cs_sha256` |
| HMAC-SHA256 | RFC 4231 | `cs_hmac_sha256` |
| HKDF-SHA256、HKDF-Expand-Label | RFC 5869、RFC 8446 §7.1 | `cs_hkdf_extract`、`cs_hkdf_expand`、`cs_tls13_expand_label` |
| ChaCha20-Poly1305 AEAD | RFC 8439 | `cs_chacha_block`、`cs_poly1305`、`cs_aead_seal`、`cs_aead_unseal` |
| X25519 | RFC 7748（16 肢 Montgomery 阶梯） | `cs_x25519` |
| TLS 1.3 密钥计划与记录 | RFC 8446 | `cs_tls13_derive`、`cs_tls13_rekey_sec`、`cs_tls13_nonce`、`cs_tls13_seal`、`cs_tls13_unseal` |

比较使用常量时间 `cs_ct_eq`。

### 6.2 适配层（`val/crypto_fate.wave`）

- **Track 1** `CRYPTO_STD_TLS13 = 1`：X25519 + HKDF-SHA256 + ChaCha20-Poly1305 + TLS 1.3 记录。注册参数 `caps = 31`、`chunk_sz = 1024`。
- **Track 2** `CRYPTO_CUSTOM_SLOT = 2`：可插拔自定义密码槽，为将来的 `val-crypt` / `yaksha-cipher` 预留；当前由 `VAL-CUSTOM-AEAD-V1` 提供。注册参数 `caps = 15`、`chunk_sz = 512`。
- 提供者表最多 4 个 track（`crypto_register_provider` 要求 `1 ≤ track_id ≤ 4`）。
- `crypto_select_track(track_id, is_external)`：外部 / 标准对端（`is_external == 1`）强制 Track 1；否则请求 Track 2 且该提供者已注册时选 Track 2；其余情况回到 Track 1。
- 会话表：4 槽 × 256 B，字段 `+0` track、`+4` tx_seq、`+8` rx_seq、`+12` rekeys、`+16` c_key(32)、`+48` c_iv(12)、`+64` s_key(32)、`+96` s_iv(12)、`+112` c_sec(32)、`+144` s_sec(32)。
- 统一接口：`crypto_open`、`crypto_seal`、`crypto_unseal`、`crypto_unseal_peer`、`crypto_rekey`、`crypto_fate_tune(q_hint)`。
- 重钥阈值 `cf_rekey_lim = 64`。

**Track 2 当前实现**（`cf_custom_stream` / `cf_custom_seal` / `cf_custom_unseal`）：

- 密钥流：对 `key(32) || iv(12) || seq(4 BE) || blk(4 BE)` 计算 SHA-256，逐块与数据异或。
- 记录格式：`"VC01"`（8 B 头：魔数 4 B、plen 2 B、seq 2 B）‖ 密文 ‖ HMAC-SHA256 截断 16 B。
- 解封时先校验魔数、长度与 seq，再常量时间比较 MAC；失败时清零输出并返回 -1。

> 说明：Track 2 目前是基于 SHA-256 密钥流与 HMAC 的内部通道实现，并非 `val-crypt` / `yaksha-cipher` 本身；接入这两种自定义密码仍是预留槽位的后续工作。

### 6.3 RFC 自检

`crypto_rfc_selftest()` 返回位掩码，全部通过时为 31：

| 位 | 值 | 测试 |
|---|---:|---|
| 0 | 1 | FIPS 180-4 SHA-256("abc") |
| 1 | 2 | RFC 4231 HMAC-SHA256 测试用例 1 与 2 |
| 2 | 4 | RFC 5869 HKDF-SHA256 测试用例 1 |
| 3 | 8 | RFC 8439 §2.8.2 ChaCha20-Poly1305（含篡改拒绝） |
| 4 | 16 | RFC 7748 §6.1 X25519（基点公钥与共享秘密） |

基准 `[25]` 输出 `rfc= 31 / 31`。

### 6.4 实时对端

`crypto_live_peer_once` 通过 `syscall.hw(56, 167772674, 5579)` 连接宿主 `10.0.2.2:5579`，发送 `"VT13" || c_pub(32)` 作为 ClientHello，进行标准对端加密 TCP 互通与顺序重连测试。

### 6.5 遥测

`0x2F03800+904..+936`：`+904 providers`、`+908 rfc_mask`、`+912 rfc_ok`、`+916 active_track`、`+920 std_sessions`、`+924 custom_sessions`、`+928 tamper_rej`、`+932 live_peer_ok`、`+936 inv`。

```mermaid
flowchart LR
    APP["调用方：update / app_pipeline / 基准"] --> SEL{"crypto_select_track(track, is_external)"}
    SEL -- "is_external = 1" --> T1["Track 1：TLS 1.3 记录 cs_tls13_seal / unseal"]
    SEL -- "track = 2 且已注册" --> T2["Track 2：VC01 记录 cf_custom_seal / unseal"]
    SEL -- 其他 --> T1
    T1 --> S["会话表 4 × 256 B，tx/rx seq，rekey"]
    T2 --> S
    S --> P["crypto_publish → 0x2F03800+904..+936"]
```

---

## 7. VPKG v1 签名包与热更新（`val/update.wave`）

### 7.1 包格式

| 偏移 | 长度 | 字段 |
|---|---:|---|
| +0 | 4 | `"VPKG"` |
| +4 | 4 | `pkg_id`（u32 大端） |
| +8 | 4 | `version`（u32 大端） |
| +12 | 4 | `payload_len`（u32 大端） |
| +16 | 32 | SHA-256(payload) |
| +48 | 32 | HMAC-SHA256(trusted key, +0..+47) |
| +80 | payload_len | payload |

### 7.2 校验返回码（`hu_validate`）

| 返回值 | 含义 |
|---:|---|
| 1 | 通过 |
| -1 | 格式错误（长度不足 80、魔数错误、长度不符） |
| -2 | payload 摘要不匹配 |
| -3 | 清单签名错误 |
| -4 | 降级或相同版本（`allow_rollback == 0` 且 `ver <= active_ver`） |
| -5 | pkg_id 不匹配 |

### 7.3 安装与回滚

- `hu_install(img, n, allow_rollback)`：`store_hu_prepare` → 写入 `/pkg_stage.vpkg` → `hu_validate` → `store_hu_publish` → 记录上一代版本与 gen → `gen + 1` → `hu_refresh_active`。校验失败时拒绝计数加 1 并清空暂存长度。
- `hu_rollback()`：显式回滚到保留的上一代，代际保持单调递增。
- 传输：外部在线更新走 Track 1（TLS 1.3）；受信任的本地 / 内部包通道走 Track 2；两者共用 `crypto_fate` 会话 API。`hu_live_fetch`、`hu_live_catalog`、`hu_live_update` 实现在线获取。
- 模块状态机：0 IDLE、1 STAGED、2 VERIFIED、3 APPLIED、4 ROLLED_BACK，受 `rights_can(6)` 门控。
- 遥测 `0x2F03800+940..+972`：`hot_upd_ready`、`active_ver`、`active_gen`、`verified_installs`、`tamper_rej`、`rollbacks`、`live_srv_ok`、`active_track`、`inv`。

应用管线（`val/app_pipeline.wave`）复用同一校验器安装签名 VPKG，并在热更新、篡改拒绝与回滚过程中保持应用内 IME 文本逐字节一致（基准 `[30]`）。

---

## 8. 相关基准

| 基准 | 安全相关验证 |
|---|---|
| APPBENCH `[1]` | 包校验：错误 ABI 返回 -2，普通用户加载特权包返回 -104，root 可加载，依赖错误返回 -4296 |
| MODBENCH `[2]` | 普通用户无更新权限（`u_deny=-3`）、坏包拒绝（`u_bad=-2`）、凭据删除后清零 |
| `[25] fate_crypto_tls` | RFC 31/31、双轨切换 1 → 2 → 1、外部强制 Track 1、篡改拒绝、分块自适应 |
| `[26] fate_hot_update` | 在线获取、篡改 / 签名 / 降级拒绝（-2 / -3 / -4）、回滚与再升级、代际单调 |
| `[30] fate_app_pipeline` | 签名应用包、篡改 v2 拒绝且活动版本不变、热更新与回滚保持状态 |
| `[31] fate_wavec_selfhost` | 端内编译产物魔数校验与清理后零残留 |
