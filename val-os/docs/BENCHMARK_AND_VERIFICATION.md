# Val-OS 基准测试与验收手册

> 代码基线：`Valhalla/val-os` 提交 `ad33770`（`val-os: end-to-end unknown-hw adaptive + wavec + domain isolation closed-loop bench [32]`）。
>
> 实测记录来源：
> - `RENDBENCH`、`APPBENCH`、`IMEBENCH`、`MODBENCH`、`ALGBENCH [1]`–`[26]`：2026-12-28 13:56（UTC+8）保存的串口记录 `wao61/run_flat.txt`，该次运行结束时 `EXCEPTIONS=0`、`LEFTOVER_PROCS=0`。
> - `ALGBENCH [31]`：`wave-stage0/docs/WAVE_0_1_ALPHA_1_SPEC.md` 记录的端内自举结果。
> - `ALGBENCH [27]`–`[30]`：编写本文时没有找到保存下来的串口记录，因此只列出代码中的通过条件，不填写实测数字。
> - `ALGBENCH [32]` 与 `ad33770` 的构建产物大小、全量 5 组基准结果：提交 `ad33770` 的 QEMU 全量验证记录。
>
> 注意：`[21]` 的保存记录早于把 `lf_buf_inv()` 接入通过条件的提交，记录行中没有 `buf_inv=`；当前代码要求 `buf_inv = 0`。

---

## 1. 运行方式

登录 `val-os#` 后依次执行：

```text
rendbench
appbench
imebench
modbench
algbench
```

| 命令 | 入口函数 | 源文件 |
|---|---|---|
| `rendbench` | `comp_rend_bench` | `val/compositor.wave` |
| `appbench` | `app_runtime_bench` | `val/app_runtime.wave` |
| `imebench` | `ime_bench` | `val/app_runtime.wave` |
| `modbench` | `mod_bench` | `val/mod_bench.wave` |
| `algbench` | `alg_bench` | `val/app_runtime.wave` |

建议的 QEMU 配置（此前阶段使用）：`-m 256M -vga std -smp 4`，AC97，`virtio-gpu-pci`，`qemu-xhci`，e1000 用户网络，串口经 TCP 收集。宿主 RTX 4090 由 `wave_gpud.exe` 在 5577 监听，客户机经 `10.0.2.2:5577` 访问。`[26]` 的在线更新依赖宿主更新服务。

通用判定：

- 每项输出以 `PASS` 或 `FAIL` 结尾；`ALGBENCH` 失败时记录首个失败编号（`ALGBENCH FAIL code=`）。
- 多数后期项附带 `ro` / `used` / `clean`：`ro=1` 表示应用桥页只读检查通过，`used=0` 表示基准占用的资源已释放，`clean=1` 表示后台应用、窗口与 Surface 已清理。
- 全量验收还要求串口无 `EXC`，结束时 `EXCEPTIONS=0`、`LEFTOVER_PROCS=0`。
- 构建与 `check.ps1` 回归见 [`USER_AND_DEV_MANUAL.md`](USER_AND_DEV_MANUAL.md) §2 与 §4。

```mermaid
flowchart LR
    B["build.ps1"] --> C["check.ps1 模块化回归"]
    C --> Q["QEMU 启动并登录"]
    Q --> R["rendbench"] --> A["appbench"] --> I["imebench"] --> M["modbench"] --> G["algbench [1]..[33]"]
    G --> E{"EXCEPTIONS=0 且 LEFTOVER_PROCS=0 且无 EXC"}
    E -- 是 --> P["验收通过"]
    E -- 否 --> F["定位失败项"]
```

---

## 2. RENDBENCH

验证目标：合成器混合、模糊与特效是否真正改变像素，脏矩形是否显著减少重绘像素，Fate 是否按帧预算自动切换画质档，手动锁定是否生效，结束后窗口与 Surface 是否清零。

代码中的失败条件：

| 失败标记 | 条件 |
|---|---|
| `blend1` | 第一次混合结果不是 RGB(128, 0, 0) |
| `blend2` | 第二次混合结果不是 RGB(128, 112, 64) |
| `blur_noop` | `hash_noblur == hash_ultra` |
| `fx_noop` | `hash_fast == hash_noblur` |
| `dirty_ratio` | `pixels_dirty <= 0` 或 `pixels_dirty * 2 >= pixels_full` |
| `fate_adapt` | 画质档序列不是 2 → 1 → 2 → 3，或节流标志不符合预期 |
| `manual_lock` | 手动档不是 2 |
| `alg_inv` | 会话结束后窗口数或活动 Surface 数不为 0 |

实测：

```text
RENDBENCH pixels_full=7200 pixels_dirty=832 dirty_pct=11 % us_ultra=148000 us_bal=75000 us_fast=40000 us_dirty=47000
RENDBENCH hash_ultra=1269139899 hash_noblur=1504786897 hash_fast=351077632 hash_dirty=1707124420 fate=2 ->1 ->2 ->3 manual=2 PASS
```

---

## 3. APPBENCH

| 项 | 验证目标 | 实测 |
|---|---|---|
| `[1] pkg_validate` | 合法包通过；错误 ABI 返回 -2；普通用户加载特权包返回 -104；root 可加载；依赖错误返回 -4296 | `v1=1 v2=1 bad_abi=-2 priv_user=-104 priv_root=1 bad_dep=-4296` |
| `[2] launch` | 启动两个应用，分配不同窗口与槽，活动数为 2 | `a1=1 (w=0,s=0) a2=2 (w=1,s=1) active=2` |
| `[3] input_ipc` | 指针命中目标窗口，焦点、指针、按键、IME 事件送达；后台应用收不到事件（-1） | `hit_w=1 f1=1 ptr=1 key=1 ime=1 bg_empty=-1` |
| `[4] fate_budget` | 压力下应用预算逐级下降并在恢复后回升；记录呈现耗时与哈希 | `a1: 3 -> 2 -> 1 ->rec: 2 -> 3 a2: 2 -> 2 present_us=204000 / 26000` |
| `[5] lifecycle` | 挂起、恢复、结束、槽复用，最终应用 / 窗口 / Surface 为 0 | `susp=5 / 0 res=2 / 1 after_kill=0 / 0 / 0 bump=0 reuse=3 final=0 / 0 / 0` |

结果：`APPBENCH PASS`。

---

## 4. IMEBENCH

| 项 | 验证目标 | 实测 |
|---|---|---|
| `[1] unicode` | ASCII 与 UTF-8 解码、码点数、CJK 判定与显示宽度 | `a=1 / 65 zh=3 + 3 / 20320 , 22909 cps=2 cjk=0 / 1 w=1 / 2 pkg_dep39=1` |
| `[2] pinyin` | 拼音候选、选字前后文本、事件送达；后台泄漏为 -1 | `cands=5 before=26159 , 19990 after=19990 ipc_shi=1 nihao=1 , 1 bg=-1` |
| `[3] font` | 中文字宽、字形存在性、帧缓冲哈希、候选浮层像素 | `w_zh=18 has_ni=1 has_unmap=0 ov_cands=3 ov_px=9856` |
| `[4] clip_utf8` | UTF-8 剪贴板复制与粘贴一致，清空后为 0 | `copy=6 paste=6 eq=1 after_clear=0` |
| `[5] cleanup` | 应用 / 窗口 / Surface 清零，IME 模式复位 | `apps/wins/surfs=0 / 0 / 0 ime_mode=0` |

结果：`IMEBENCH PASS`。

---

## 5. MODBENCH

| 项 | 验证目标 | 实测 |
|---|---|---|
| `[1] modules` | 模块目录全部 live | `total=12 live=12` |
| `[2] rights/cred/update` | 普通用户与 root 的权限差异；凭据拒绝、读回一致、删除后清零；更新权限拒绝、坏包拒绝、应用与回滚 | `r_u=0 r_r=1 c_deny=-3 c_eq=1 c_zero=1 u_deny=-3 u_bad=-2 u_app=2 u_rb=1` |
| `[3] compat/fat/remote` | ABI 4 兼容、ABI 3 不兼容；FAT BPB 非法返回 -2，合法时扇区数 32、LBA 2080；远程模块状态 | `abi4=1 abi3=0 fat_bad=-2 fat_ok=32 lba=2080 rem=0 /1 /1 /0` |
| `[4] vfs_font` | 从 VFS 写入并加载外部字体 | `wr=26 loaded=1 has=1` |
| `[5] vfs_ime` | IME 词典加载、候选、选择、权重保存与重载 | `loaded=1 cands=1 cp=20320 sel=2 wt=60 saved=1 reloaded=1 wt_pers=60` |

结果：`MODBENCH PASS`。

---

## 6. ALGBENCH `[1]`–`[33]`

### 6.1 `[1]`–`[26]`

| 项 | 验证目标 | 通过要点（代码） | 实测记录 |
|---|---|---|---|
| `[1] alg_opt` | G0 COMP_FX 在压力下降低参数并恢复 | 高压时 i、e 下降，r 归 0；恢复后 `i=64`、`e=2`、`r=1`；`g0_gen >= 4`；评分 > 0；模块已登记 | `G0 i=64 -> 16 -> 64 e=2 -> 0 -> 2 gen=5 vscore=1545 fate_idx=0` |
| `[2] alg_inv` | 会话不变量 | 窗口、Surface、不变量深度均为 0 | `wins=0 surfs=0 inv_depth=0` |
| `[3] space_surf` | Space 动态 Surface | `sid >= 0`、`mode=1`、页数 32 → 0、像素符合预期 | `sid=0 mode=1 pages=32 -> 0 hash=1140280 g1_gen=2` |
| `[4] vfs_pkg` | 从 VFS 加载 `.mf` 并启动 | `ok=501`，坏包 `bad=-2`，启动 id > 0 | `ok=501 bad=-2 aid=6` |
| `[5] bridge` | 桥接事件序号与命中，结束后清理 | `seq=3`、`hits=3`、事件数 > 0、`g2_gen > 0`、残留为 0 | `slot=0 seq=3 last=3 / 20320 hits=3 ipc_n=8 g2_gen=2 clean=0 / 0 / 0 / 0` |
| `[6] fate_serial` | G3 SERIAL 自检 | `alg_serial_selftest()` 返回成功 | `trace=105102 g3_gen=10 vscore=1457 PASS` |
| `[7] vfs_app_loop` | VFS 应用闭环、回显、桥页只读 | 回显 66 / 40640，像素与强调色符合预期，`ro=1`，`clean=1` | `pid=2 ack=1448232016 echo=66 / 40640 ro=1 pages=3 clean=1 PASS` |
| `[8] mp_zero_copy` | 两个进程零拷贝，控制页不同 | 两个 ack 均为 1448232016，回显分别为 66 / 40640 与 67 / 45818，像素与哈希不同，`ro=1 / 1` | `pid=3 / 4 ro=1 / 1 clean=1 / 1 PASS` |
| `[9] fate_smp_mp` | 多核派发与用户域 | uid 1000 / 2000，回显 uid 与核一致，同域可合并、跨域不可合并，资源释放 | `cpus=4 uid=1000 / 2000 dom=1 / 2 core=1 / 3 merge=1 / 0 ro=1 / 1 used=0 / 0 clean=1 PASS` |
| `[10] fate_topo` | 拓扑拆分、中继与合并 | `split_k=2`，中继与合并哈希一致，跨域拒绝 `deny=-1 / -1` | `split_k=2 core=2 / 1 hash_relay=226941 hash_merge=226941 deny=-1 / -1 PASS` |
| `[11] fate_autonomy` | 自主模式选择与阈值、预算调整 | 小任务模式 2、大任务模式 1，哈希一致，阈值下降，预算下降且不低于 64 | `m_small=2 m_big=1 thresh=6000 -> 5500 budget=1760 / 497 PASS` |
| `[12] vfs_img_mod` | 原始图像与 PPM 模块 | 格式 1 与 2，像素符合预期，画质 3 → 2 → 3，低档操作数更少 | `1 / 4280161290 / 4280489485 / 1024 ppm=2 / 4284888332 / 256 q=3 -> 2 -> 3 PASS` |
| `[13] vfs_img_comp` | PNG 与 JPEG | PNG 格式 4，JPEG 格式 5，像素非空且不同，画质 3 → 2 → 3 | `png=4 / 4279511100 / 4280103489 / 1808 jpeg=5 / 4288839573 / 4288774291 PASS` |
| `[14] vfs_aud_wav` | WAV 与 AC97 DMA | 格式 6，DMA 为 1，帧数 1024，画质自适应 | `ac97=1 dma=1 fmt=6 / 6 q=3 -> 2 -> 3 PASS` |
| `[15] vfs_vid_mjpeg` | MJPEG | 格式 7，两帧像素非空且不同 | `fmt=7 / 7 px=4290281134 / 4290019241 PASS` |
| `[16] vfs_util_suite` | ZIP、文本、十六进制、监视器 | ZIP 格式 8，固定校验值 16650、9004002、11048058、12086065 | `zip=8 / 8 text=9004002 hex=11048058 mon=12086065 PASS` |
| `[17] fate_gpu_equiv` | CPU 与 GPU 结果等价 | GPU 存在，两侧哈希相同且非 0，阈值变化，格式 13，发生淘汰 | `gpu=1 h=989679783 / 989679783 th=512 -> 448 gen=1 fmt=13 / 13 evict=3 PASS` |
| `[18] fate_llm_iface` | LLM 接口与 inf-vein | 引擎 2，魔数 1229866582，档位 8，tier 与预算先降后恢复，检查点增加，哈希一致，格式 14 | `eng=2 caps=1111 vein=1229866582 / 8 tier=3 -> 1 -> 3 budget=1536 -> 512 -> 1536 ckpt=0 / 1 PASS` |
| `[19] fate_gpu_hw` | VirtIO-GPU 硬件路径 | 设备存在且成功，响应 4353，命令数 ≥ 1，tier 2，哈希一致，格式 15 | `vgpu=1 dev=273685236 resp=4353 cmds=2 h=1595364752 / 1595364752 tier=2 PASS` |
| `[20] fate_rtx_offload` | 宿主 RTX 4090 卸载 | RTX 存在且成功，命令数 ≥ 1，tier 3，代 ≥ 1，哈希一致，格式 16 | `rtx=1 ok=1 cmds=2 h=1410361572 / 1410361572 tier=3 gen=1 lat=21 PASS` |
| `[21] fate_abi_layout` | 扩展 ABI 与 G4 LAYOUT_OPT | `room >= 8388608`，`abi_data` 按区域对齐，`pdes >= 5`，`hr >= 50`，`gen >= 2`，`inv=0`，`buf_inv=0`，高低质量参数不同，布局记录与 `abi_code` / `abi_data` / 代码空间一致 | `room=10481664 align2m=1 pdes=6 hr=67 % gen=3 vscore=1539 inv=0 PASS`（该记录无 `buf_inv`） |
| `[22] fate_dma_queue` | 统一 DMA 池与队列 | `mask=15`，音频 / 磁盘 / USB / GPU 队列均 ≥ 1，队列数 ≥ 4，`0 < used <= cap`，`cap=2097152`，串行模式 0 → 1 → 0，遥测一致 | `mask=15 q=7 ops=3 used=1875968 cap=2097152 ser=0 -> 1 -> 0 trips=2 holds=0 inv=0 linv=0 PASS` |
| `[23] fate_serial_dyn_dma` | 串行化 FIFO 与动态 DMA | 串行 1 → 0，入队 ≥ 3 且全部排出，FIFO 与顺序正确，`dyn=15`、`reloc=15`，各设备动态分配成功 | `ser=1 -> 0 enq=3 drained=3 queued=3 fifo=1 order_ok=1 dyn=15 reloc=15 ac97=1 disk=1 usb=1 gpu=1 kn=1 PASS` |
| `[24] fate_ai_rtx_batch` | RTX 多算子批处理与 LLM 宿主 | 批处理成功，格式 17 / 18，低档 tier 与预算下降、恢复后回到原值，遥测一致 | `batch_ops=4 batch_ok=1 mask=15 match=4 n=16 -> 8 -> 16 tier=3 llm_host_ok=1 llm_steps=3 vein_rec=1 fmt=17 / 18 PASS` |
| `[25] fate_crypto_tls` | RFC 自检与双轨加密 | Track 1 回环、重钥、Track 2 回环均还原明文；篡改被拒绝；遥测 `providers=2`、`rfc_mask=31`、`rfc_ok=1`、结束轨道 1、`inv=0` | `rfc=31 / 31 prov=2 track=1 -> 2 -> 1 ext=1 t1=1 rk=1 t2=1 tamper=3 chunk=1024 -> 512 -> 1024 peer=0 reconn=0 PASS` |
| `[26] fate_hot_update` | 签名热更新 | v1、v2 安装成功；篡改 -2、签名 -3、降级 -4 被拒绝且活动版本不变；回滚到 v1；再升级到 v2；代际递增；遥测一致 | `v1=1 / 2 cat=3 / 3 live=1 rej_t=-2 rej_s=-3 rej_d=-4 tamper_rej=3 rb=1 up2=2 track=2 ver=2 gen=1 -> 2 -> 3 -> 4 PASS` |

`[25]` 记录中 `peer=0 reconn=0`，表示该次运行没有完成宿主 5579 实时对端互通；该项不在 `[25]` 的通过条件中。

### 6.2 `[27]`–`[30]`（通过条件来自代码，实测记录未找到）

| 项 | 验证目标 | 通过条件（代码） |
|---|---|---|
| `[27] fate_smp_net_dma` | Stage 9C 多核 work-stealing，以及 e1000 / wifi DMA 纳入受管 DMA 区间 | `cpus=4` 且心跳 ≥ 3；AP 执行数 > 0、窃取数 > 0、`hash_ok=1`；两轮 `lost` 与 `dup` 为 0；两轮 `done=24`；grain 在质量档之间变化；`net_dyn >= 2`、`wifi_dyn=1`、`live=1`、`qreg >= 2`；DMA 用量不超过容量，`dinv=0`、`linv=0`；`ro=1`、`used=0`、`clean=1`；遥测 `0x2F03800+976..+1008` 与上述结果一致 |
| `[28] fate_opgraph_dispatch` | Stage 10 算子图：代数融合、自适应分块、多后端派发 | 暂存分配成功，图校验通过；融合次数 ≥ 1 且融合后节点数减少；各后端哈希与基准一致（`opg_equiv=1`）；`gen >= 3`、`tile >= 32`、退休次数 ≥ 3；SMP 分块成功，`lost=0`、`dup=0`、参与核 ≥ 2；CUDA 与 vein 后端成功；暂存释放且清理完成；SMP 块魔数与计数在运行前后保持一致 |
| `[29] fate_opgraph_offload` | Stage 11A 宿主 RTX 4090 整图融合 CUDA 批处理（1 次 RPC）与 inf-vein 子图卸载，Fate 代价模型选择 | 基准哈希 `base=1978093118`；融合执行成功、`cuda_fused_rpcs=1`、融合哈希等于基准；`sum=27166`、`dot=16920`；vein 卸载成功、哈希等于基准、恢复校验成功；代价模型选出非 0 后端；暂存分配与释放成功；11A 遥测 `0x2F03300+36..+68` 符合预期；SMP 块保持完整 |
| `[30] fate_app_pipeline` | Stage 11B 端到端应用管线：加密 VPKG 安装与启动、实时 IME → 应用文本 → 渲染、应用 → Fate 算子图、热更新 / 篡改拒绝 / 回滚且 IME 文本状态保持 | v1 包有效、VFS 挂载、启动、状态分配、登记均成功；`v1=1`、`gen1=1`、状态 ≥ 2；IME 提交与事件 ≥ 1、文本长度 > 0；渲染与算子图成功；篡改被拒绝且原包未改动，升级成功，v2 渲染成功；回滚与再升级成功，状态保持；结束版本为 2，管线清理完成；遥测 `0x2F03300+72..+104` 符合预期，且 `+0..+68` 的前 18 个遥测字未被改写；SMP 块保持完整 |

### 6.3 `[31] fate_wavec_selfhost`

验证目标：在 Val-OS 内部把 Wave v0.1.0-alpha.1 源码写入 VFS，调用 `/wavec.wave` 编译，再执行产物。

通过条件：源码写入成功（`wr=0`），编译返回 0（`cc=0`），产物大于 16 B，前 5 字节为 `W A V E` 且第 5 字节为 4（`magic=1`），运行返回 0（`run=0`），`inv=0`、`ro=1`、`used=0`、`clean=1`。结束后删除源码、产物与临时文件。

记录结果（Wave v0.1.0-alpha.1 全语法自举：含 `struct`、`const`、`opgroup`、作用域 `fate { ... }`、原生位运算与 `io.out`）：

```text
8 4 2 8 14 6 8 8 [31] fate_wavec_selfhost src= 302 wr= 0 cc= 0 out= 1410 magic= 1 run= 0 mkdir= 0 inv= 0 ro= 1 used= 0 clean= 1 PASS
```

宿主机自举不动点：`B1 == B2`，两代镜像均为 90,442 B，SHA256 `833b365e0aab5e49e6762f2137d7a57686ca43b18b624f660f0faaff50cbc68e`。

### 6.4 `[32] fate_unknown_hw_closed_loop`

提交：`ad33770`。改动文件：`val/fate_registry.wave`（+50 行，新增 `fr_deregister(mod_id)`，按模块 id 移除登记项，把后续描述符与观测记录前移并清零末尾槽位，登记计数减 1，若该项已纳入调度则同步减少链接计数，实现零残留注销）；`val/app_runtime.wave`（+264 行，新增 `use val/driver` 与 `use val/adapt`，新增 `hw32_gen_v2_src` 与 `alg_bench_unknown_hw_closed_loop`，并在 `alg_bench` 末尾、`[31]` 之后调用）。

验证目标：把已有的未知硬件自适应框架串成端到端闭环，分三个阶段：

1. **未知 PCI 发现 → Wave v0.1.0-alpha.1 驱动自动生成 → 端内 `/wavec.wave` 编译 → Ring-3 运行**：`dev_pull()` 后在设备表中查找 `drv_class(rec) == 14` 的未知设备（QEMU `edu`，`1234:11e8`），临时把记录标为类 14 后调用 `val_adapt_scan(0)`，再恢复原驱动号。若启动时没有 `edu`，则用合成记录 `0x11e81234` 校验 `drv_class()` 作为回退。`hw32_gen_v2_src` 生成 Wave v0.1.0-alpha.1 驱动源码，使用 `const`、原生位运算（`&`、`>>`、`^`、`|`、`<<`）以及 `mem.w32` / `mem.r32`，写入 `/tmp/hw32_drv.wave`，以 `syscall.exec4("/wavec.wave", src, out, "")` 编译到 `/tmp/hw32_out.wave`，检查产物以 `WAVE` + 版本 4 开头，再用 `wave` 在 Ring-3 执行。驱动把 12 B 回执写入 `/tmp/hw32_rcpt`：魔数 `LIVE`（`0x4556494C`）、设备 id、签名 `(vid ^ did) | (mode << 16)`。
2. **`fate_registry` 被动发现、纳入、闭环调优、故障自愈与零残留注销**：记录登记数与链接数，`fr_declare(932, 4, 3, 256, 1000)` 后状态应为 1；`fr_discover_and_enroll()` 后状态应为 2；上报用量并推进一轮 `fr_fate_loop_tick`，预算应增大；`fr_mark_fault(932, 7)` 后再推进一轮，状态应为 4（自愈），健康值恢复 1000，错误码清 0；`fr_deregister(932)` 返回 1，登记数与链接数回到初始值，`fr_find(932)` 为负。
3. **`mmu_core` + `space.wave` + `fate_domain` / `rights` 隔离与权限边界**：
   - `mmu_core`：内核代码 PDE 为仅内核（P=1、U=0）；用户槽 1 桥接 PTE 为用户只读（`app_bridge_ro(1)`）；保护页 PTE 未映射（P=0）。
   - `space.wave`：`sid 14` 创建、分配并解析成功；越界页 `sp_page_at(14, 999)` 返回 0；非法 `sid 99` 创建被拒绝；回收后 `sp_page_at(14, 0)` 为 0。
   - `fate_domain` / `rights`：同域 `1000/1000` 合并与意图提交通过；跨域 `1000/2000` 合并、计划合并与中继被拒绝；超出域预算的意图返回 -2；root 的能力掩码 8 通过，uid 1000 返回 -4。

通过条件：`cls_ok=1`、`wr=0`、`cc=0`、产物魔数正确、`run=0`，回执 12 B 且魔数为 `LIVE`，设备 id 非 0 且非 `0xFFFFFFFF`，签名低 16 位等于 `vid ^ did`，`mode` 为 1 或 2；阶段 2、阶段 3 的上述检查全部成立；`inv=0`、`ro=1`、`used=0`、`clean=1`。结束后删除 `/tmp/hw32_drv.wave`、`/tmp/hw32_out.wave`、`/tmp/hw32_rcpt` 与临时目录。

实测结果：

```text
[32] fate_unknown_hw_closed_loop unk= 1 scan= 1 src= 1019 cc= 0 run= 0 live= 1 fr_b= 390 -> 454 heal= 4 dereg= 1 mode= 1 mmu= 1 sp= 1 dom= 1 inv= 0 ro= 1 used= 0 clean= 1 PASS
```

| 字段 | 实测 | 含义 |
|---|---|---|
| `unk` | 1 | 在设备表中找到真实的未知 PCI 设备（`edu` `1234:11e8`），未走合成回退 |
| `scan` | 1 | `val_adapt_scan(0)` 处理了该未知设备 |
| `src` | 1019 | 自动生成的 Wave v0.1.0-alpha.1 驱动源码为 1,019 B |
| `cc` | 0 | 端内 `/wavec.wave` 编译成功 |
| `run` | 0 | 生成的驱动在 Ring-3 运行并正常退出 |
| `live` | 1 | 12 B 回执魔数为 `LIVE` |
| `mode` | 1 | 驱动读到的 PCI 配置访问返回 -1，走探测 id 路径；这与 `ksvc` 对 Ring-3 调用 `syscall.hw` 的权限门一致，说明该权限门在生效 |
| `fr_b` | 390 → 454 | 纳入调度后预算由闭环调优上调 |
| `heal` | 4 | 注入故障后状态进入自愈并恢复 |
| `dereg` | 1 | `fr_deregister(932)` 成功，登记数与链接数恢复，零残留 |
| `mmu` / `sp` / `dom` | 1 / 1 / 1 | `mmu_core` 页表边界、`space.wave` 隔离、`fate_domain` / `rights` 权限边界全部通过 |
| `inv` / `ro` / `used` / `clean` | 0 / 1 / 0 / 1 | 无失败项，桥页只读，资源释放，后台清理完成 |

`ad33770` 全量验证：`build.ps1` 零报错，产物 `out/val.wave` 为 3,668,982 B，`out/valkern.bin` 为 588,272 B，`out/valos.img` 为 41,016,320 B；`RENDBENCH`（`pixels_full=7200`、`hash_ultra=1269139899`，与基线一致）、`APPBENCH`、`IMEBENCH`、`MODBENCH`、`ALGBENCH [1]`–`[32]` 全部 PASS，`EXCEPTIONS=0`，`LEFTOVER_PROCS=0`。


### 6.5 `[33] fate_bidir_driver_opt`（Val-OS v0.1.0-alpha.2）

验证目标：功能级多变体自适应驱动合成、全局软件 ↔ 硬件双向 Fate 优化相对静态基线的同场对照，以及默认关闭的第 3 层热特化槽位协议。

1. **功能级多变体驱动合成**：定位真实 QEMU `edu`（`1234:11e8`），`ad_gen_func_drv_v2` 按 `fbd_drv_variant()`、`fbd_hw_batch()`、`fbd_hw_poll_mode()` 生成驱动源码，端内 `/wavec.wave` 编译并在 Ring-3 运行，校验 24 B `FDRV` 回执（`fact=120`、变体操作数 3、`struct` 大小 20）。
2. **静态基线 vs Fate 双向自适应**：在低延迟小突发、高吞吐流式、注入故障与背压及恢复三种阶段下，分别测量固定参数静态路径与自适应路径的耗时和尾延迟，并统计下行 / 上行切换次数。
3. **第 3 层槽位协议**：确认 `fbd` / `wc` / `fr` 三处第 3 层开关默认关闭且稳定轮次后仍空闲；临时显式打开，`ad_gen_l3_spec_v2` 生成特化源码，端内编译运行，经 `wc_l3_*` 入槽、切换、执行与回滚，`fr_l3_*` 跟踪状态；结束时恢复默认关闭并清理临时文件与登记。

实测结果（Val-OS v0.1.0-alpha.2 全量 5 组基准复跑）：

```text
[33] fate_bidir_driver_opt edu= 1 fdrv= 1 fact= 120 st_t= 97 ad_t= 28 gain%= 71 tail= 2 -> 2 dsw= 3 usw= 3 l3_off= 1 l3_g= 4 l3_v= 89 rb= 1 inv= 0 ro= 1 used= 0 clean= 1 PASS
```

| 字段 | 实测 | 含义 |
|---|---|---|
| `edu` | 1 | 找到真实的 QEMU `edu` 设备 |
| `fdrv` / `fact` | 1 / 120 | 功能级多变体驱动端内编译、Ring-3 运行并写出正确 `FDRV` 回执 |
| `st_t` / `ad_t` | 97 / 28 | 静态基线路径与 Fate 双向自适应路径的总耗时（tick） |
| `gain%` | 71 | 自适应路径相对静态基线的耗时降幅 |
| `tail` | 2 → 2 | 静态路径与自适应路径的尾延迟，自适应路径未变差 |
| `dsw` / `usw` | 3 / 3 | 下行（软件 → 硬件）与上行（硬件 → 软件）各发生 3 次切换 |
| `l3_off` | 1 | 第 3 层热特化默认关闭 |
| `l3_g` / `l3_v` | 4 / 89 | 显式打开后热特化槽切换到的代际与执行结果 |
| `rb` | 1 | 回滚到上一代成功 |
| `inv` / `ro` / `used` / `clean` | 0 / 1 / 0 / 1 | 无失败项，桥页只读，资源释放，后台清理完成 |

Val-OS v0.1.0-alpha.2 全量验证：`build.ps1` 零报错，产物 `out/val.wave` 为 3,744,288 B，`out/valkern.bin` 为 588,272 B，`out/valos.img` 为 41,120,256 B。QEMU 配置为 `-m 256M -vga std -smp 4`、AC97、`virtio-gpu-pci`、`qemu-xhci`、`edu`、e1000 用户网络，宿主 `wave_gpud.exe` 在 5577 监听供客户机经 `10.0.2.2:5577` 访问，宿主更新服务在 5580 监听。结果：`RENDBENCH PASS`（`hash_ultra=1269139899`，与基线一致）、`APPBENCH PASS`、`IMEBENCH PASS`、`MODBENCH PASS`、`ALGBENCH PASS`，`[1]`–`[33]` 全部 PASS，其中 `[28]`、`[31]`、`[32]`、`[33]` 均为 PASS；串口无异常输出，结束后 `LEFTOVER_PROCS=0`。

```text
[31] fate_wavec_selfhost src= 302 wr= 0 cc= 0 out= 1410 magic= 1 run= 0 mkdir= 0 inv= 0 ro= 1 used= 0 clean= 1 PASS
[32] fate_unknown_hw_closed_loop unk= 1 scan= 1 src= 1019 cc= 0 run= 0 live= 1 fr_b= 415 -> 479 heal= 4 dereg= 1 mode= 1 mmu= 1 sp= 1 dom= 1 inv= 0 ro= 1 used= 0 clean= 1 PASS
[33] fate_bidir_driver_opt edu= 1 fdrv= 1 fact= 120 st_t= 97 ad_t= 28 gain%= 71 tail= 2 -> 2 dsw= 3 usw= 3 l3_off= 1 l3_g= 4 l3_v= 89 rb= 1 inv= 0 ro= 1 used= 0 clean= 1 PASS
```

---


### 6.6 `[34] fate_compat_module`（Val-OS v0.1.0-alpha.3）

验证目标：默认未加载的可插拔外来指令/ABI 兼容模块（`val/compat.wave`）全生命周期、Fate 双向 Mode 0/Mode 1 等价加速与回退、三类故障严格拦截，以及零残留卸载。

1. **默认零开销与按需加载**：启动时确认 `compat_loaded()==0`、`fr_find(13)<0`、`Space` 页数为 0；调用 `compat_load(193)` 后确认被动注册入 `fate_registry`、分配 `Space sid=15`（2 页 = 8 KiB）并绑定 `fate_domain uid=2013`。
2. **Mode 0 基线 vs Mode 1 Fate 双向快路径**：同一份外来字节码（含 `SYS_ALLOC`、`SYS_VEC_ACCEL`、`SYS_WRITE_OUT`、`LD32/ADD/ST32`、`SYS_CLOCK`）在 Mode 0 解释基线与 Mode 1 批量原生快路径下运行，输出哈希逐比特一致（`match=1`），耗时由 244 ticks 降至 40 ticks（降幅 83%）；注入背压后 Fate 自动回退 Mode 0（`sw=2`）。
3. **故障拦截与零残留卸载**：越界写入（`addr=8192`）、越权系统调用（`SYS_FORBIDDEN_TEST` 请求 `secrets` 能力位）与非法操作码（`99`）全部干净拦截（`rej=3`、哨兵字节完好、`EXCEPTIONS=0`）；`compat_unload()` 后 `post_off=1`、`dereg=1`、`Space` 与域页零泄漏。

实测结果（Val-OS v0.1.0-alpha.3 全量 5 组基准复跑）：

```text
[33] fate_bidir_driver_opt edu= 1  fdrv= 1  fact= 120  st_t= 102  ad_t= 30  gain%= 70  tail= 3 -> 2  dsw= 3  usw= 3  l3_off= 1  l3_g= 4  l3_v= 89  rb= 1  inv= 0  ro= 1  used= 0  clean= 1  PASS
[34] fate_compat_module pre_off= 1  ld= 1  reg= 1  dom= 1  base_t= 244  opt_t= 40  gain%= 83  hash= 2124096319  match= 1  sw= 2  rej= 3  post_off= 1  dereg= 1  inv= 0  ro= 1  used= 0  clean= 1  PASS
```

Val-OS v0.1.0-alpha.3 全量验证：`build.ps1` 零报错，产物 `out/val.wave` 为 3,800,585 B，`out/valkern.bin` 为 588,272 B，`out/valos.img` 为 41,177,600 B。QEMU 配置为 `-m 256M -vga std -smp 4`、AC97、`virtio-gpu-pci`、`qemu-xhci`、`edu`、e1000 用户网络，宿主 `wave_gpud.exe` 在 5577 监听供客户机经 `10.0.2.2:5577` 访问，宿主更新服务在 5580 监听。结果：`RENDBENCH`（`pixels_full=7200`、`hash_ultra=1269139899`，与基线一致）、`APPBENCH PASS`、`IMEBENCH PASS`、`MODBENCH PASS`、`ALGBENCH PASS`，`[1]`–`[34]` 全部 PASS；`EXCEPTIONS=0`，`LEFTOVER_PROCS=0`。

---


### 6.7 `[35] fate_space_valfs`（Val-OS v0.1.0-alpha.4）

验证目标：零硬编码自适应维度 `Space` 引擎、两层 `ValFS`（外层 `ValPool` 多盘无上限条带 + 可移动盘强制隔离/自包含 + FAT32 适配；内层 `Q-Unit` 双缓冲 CoW 回滚与 O(1) 直达索引）、Fate 纯代数异构 CPU SMP + RTX 4090 CUDA 融合双加速检索，以及零残留卸载。

1. **无标签盲测自适应维度 `Space`**：依次输入 1D 顺序流、3D 聚簇树、6D 多轴向量集与回归 1D 流四组无标签轨迹，验证 Fate 代数推导出单调上升的无界有效维度 `d_eff=808->1022->3426`，并动态触发升维（`rank=1->3->6`，`up=5`）与降维折叠（`6->1`，`dn=5`）。
2. **外层 `ValPool` 与 FAT32 互通**：两块 16 块固定盘构成 `POOL_FIXED`，写入 20 块 `Q-Unit` 自动跨 2 盘条带（`span=2`）且读回哈希逐比特一致；固定盘与可移动盘跨池条带被强制拒绝（`rem_iso=1`）；可移动盘自包含微卷热拔插后校验完好（`rem_ok=1`）；FAT32 BPB/8.3 目录读写闭环通过（`fat32=1`）。
3. **内层 `Q-Unit` CoW 回滚与 O(1) 直达索引**：提交新代超级块并注入篡改后，`valfs_cow_verify_or_rollback` 原子回滚至上一代（`cow_rb=1`）；64 位路径哈希直达表 O(1) 命中（`idx=1`）。
4. **Fate 纯代数 CPU SMP + RTX 4090 融合检索**：16 个 `MeshBrain` 定长柱状分片由 4 核 SMP 与宿主 RTX 4090 CUDA（真实 `gpu_rtx_run(6, 16)`）并行协同执行（`fused=1`、`gpu=1`），Fate 按实测耗时闭环收敛分派比 `alpha=38->6`，耗时由单核基线 `253` ticks 降至 `87` ticks（降幅 65.6%），`BlackHole` 归约哈希与单核基线逐比特一致（`match=1`）；卸载后 `ro=1`、`used=0`、`clean=1`。

实测结果（Val-OS v0.1.0-alpha.4 全量 5 组基准复跑）：

```text
[33] fate_bidir_driver_opt edu=1 fdrv=1 fact=120 st_t=101 ad_t=25 gain%=75 tail=3->2 dsw=3 usw=3 l3_off=1 l3_g=4 l3_v=89 rb=1 inv=0 ro=1 used=0 clean=1 PASS
[34] fate_compat_module pre_off=1 ld=1 reg=1 dom=1 base_t=263 opt_t=37 gain%=85 hash=2124096319 match=1 sw=2 rej=3 post_off=1 dereg=1 inv=0 ro=1 used=0 clean=1 PASS
[35] fate_space_valfs d_eff=808->1022->3426 rank=1->3->6->1 up=5 dn=5 span=2 rem_iso=1 rem_ok=1 fat32=1 cow_rb=1 idx=1 fused=1 gpu=1 alpha=38->6 base_t=253 opt_t=87 match=1 inv=0 ro=1 used=0 clean=1 PASS
```

Val-OS v0.1.0-alpha.4 全量验证：`build.ps1` 零报错，产物 `out/val.wave` 为 3,912,718 B，`out/valkern.bin` 为 588,896 B，`out/valos.img` 为 41,300,480 B。QEMU 配置为 `-accel tcg,thread=multi -m 256M -vga std -smp 4`、AC97、`virtio-gpu-pci`、`qemu-xhci`、`edu`、e1000 用户网络，宿主 `wave_gpud.exe` 在 5577 监听供客户机经 `10.0.2.2:5577` 访问，宿主更新服务在 5580 监听。结果：`RENDBENCH`（`pixels_full=7200`、`hash_ultra=1269139899`）、`APPBENCH PASS`、`IMEBENCH PASS`、`MODBENCH PASS`、`ALGBENCH PASS`，`[1]`–`[35]` 全部 PASS；`EXCEPTIONS=0`，`LEFTOVER_PROCS=0`。

---


### 6.8 `[36] fate_valpkg_collapse` 与 `[37] fate_chronicle_timetravel`（Val-OS v0.1.0-alpha.5）

1. **`[36] fate_valpkg_collapse`**：将 32-op Wave 语义 IR 软件包写入 `ValFS Q-Unit`，首次按基线画像（`var=1`）坍缩执行耗时 `446` ticks；同画像二次调用直接命中 `ValFS` 与产物缓存（`hit=1`）；当硬件/Fate 画像演进至高阶融合档位（`var=3`）时自动触发重坍缩（`recol=1`）、通过 4 步 `P-DoubleBuf` 与 W^X 封存（`wx=1`），耗时降至 `16` ticks（**降幅 96.4%**），输出哈希与未坍缩语义 IR 逐比特一致（`match=1`），全程保持 `l3_off=1`，卸载零残留（`inv=0 ro=1 used=0 clean=1`）。
2. **`[37] fate_chronicle_timetravel`**：跨 `ValFS`（CoW 超级块 + `Q-Unit`）、`FateBus`/`fate_bidir` 策略与 `Space` 自适应维度建立 `f0`/`f1` 两个因果检查点（`frames=2`），随后注入存储载荷与超级块篡改 + 退化策略 + `Space` 维度漂移三域复合故障；执行 `chronicle_rollback(f0)` 通过 `Cert-Block` 摘要校验（`cert_ok=1`）一次性原子恢复三域状态（`fs_ok=1 policy_ok=1 space_ok=1 rb=1`），并验证 `chronicle_forward_replay(f1)` 前向重放（`replay=1`）与零残留卸载（`inv=0 ro=1 used=0 clean=1`）。

实测结果（Val-OS v0.1.0-alpha.5 全量 5 组基准复跑）：

```text
[33] fate_bidir_driver_opt edu=1 fdrv=1 fact=120 st_t=99 ad_t=27 gain%=72 tail=2->2 dsw=3 usw=3 l3_off=1 l3_g=4 l3_v=89 rb=1 inv=0 ro=1 used=0 clean=1 PASS
[34] fate_compat_module pre_off=1 ld=1 reg=1 dom=1 base_t=256 opt_t=29 gain%=88 hash=2124096319 match=1 sw=2 rej=3 post_off=1 dereg=1 inv=0 ro=1 used=0 clean=1 PASS
[35] fate_space_valfs d_eff=808->1022->3426 rank=1->3->6->1 up=5 dn=5 span=2 rem_iso=1 rem_ok=1 fat32=1 cow_rb=1 idx=1 fused=1 gpu=1 alpha=38->6 base_t=241 opt_t=71 match=1 inv=0 ro=1 used=0 clean=1 PASS
[36] fate_valpkg_collapse var=1->3 hit=1 recol=1 wx=1 l3_off=1 base_t=446 opt_t=16 match=1 inv=0 ro=1 used=0 clean=1 PASS
[37] fate_chronicle_timetravel frames=2 rb=1 replay=1 fs_ok=1 policy_ok=1 space_ok=1 cert_ok=1 inv=0 ro=1 used=0 clean=1 PASS
```

Val-OS v0.1.0-alpha.5 全量验证：`build.ps1` 零报错，产物 `out/val.wave` 为 3,993,660 B，`out/valkern.bin` 为 588,896 B，`out/valos.img` 为 41,383,424 B。QEMU 配置为 `-accel tcg,thread=multi -m 256M -vga std -smp 4`、AC97、`virtio-gpu-pci`、`qemu-xhci`、`edu`、e1000 用户网络，宿主 `wave_gpud.exe` 在 5577 监听供客户机经 `10.0.2.2:5577` 访问，宿主更新服务在 5580 监听。结果：`RENDBENCH`（`pixels_full=7200`、`hash_ultra=1269139899`）、`APPBENCH PASS`、`IMEBENCH PASS`、`MODBENCH PASS`、`ALGBENCH PASS`，`[1]`–`[37]` 全部 PASS；`EXCEPTIONS=0`，`LEFTOVER_PROCS=0`。

---

### 6.9 `[38] fate_space_mind`、`[39] fate_ai_fabric` 与六项基础设施动态去硬编码（Val-OS v0.1.0-alpha.6）

1. **`[38] fate_space_mind`**：被动捕获 `ValFS`/剪贴板/应用上下文三源语义对象（`src=7`），自适应维度引擎连续演化 `d_eff=808->3426`、坐标基秩 `1->6->1`；4 核 SMP 与宿主 RTX 4090 CUDA 融合检索自适应收敛（`alpha=38->6`），耗时从 `243` ticks 降至 `74` ticks（**降幅 69.5%**），结果哈希逐比特一致（`match=1`），零拷贝只读视图验证通过（`zcopy=1`），卸载零残留（`inv=0 ro=1 used=0 clean=1`）。
2. **`[39] fate_ai_fabric`**：多应用零重复加载共享模型底座（`shared=1 dup=0`），在显存压力与分片热度驱动下完成 `VRAM <-> RAM <-> ValFS` 三层迁移（`dem=3 pro=1 mig_ok=1 hash_ok=1`），完成 `inf-vein` 动态卸载与 `ValFS` 检查点热恢复（`recov=1`），热点分片分派耗时 `10 -> 1` ticks（**降幅 90.0%**），卸载零残留（`inv=0 ro=1 used=0 clean=1`）。
3. **启动服务与多核公平性验证**：串口确认 `VFS wave`、`KSVC wave`、`NSVC wave`（`1,086,435 B > 1 MiB`）、`PSVC wave` 全部加载且无 `SVC pack missing`；`[28] fate_opgraph_dispatch` 稳定跑满 3 个 AP 核（`cores=3`、`smp_intact=1`、`lost=0`、`dup=0`）；`[32]` 同步验证非法负 `sid` 拒绝与动态高 `sid=99` 创建/回收闭环。

实测结果（Val-OS v0.1.0-alpha.6 全量 5 组基准复跑）：

```text
[28] fate_opgraph_dispatch nodes=5->3 fused_merges=2 saved_b=4096 valid=1/1 fused_hash=1978093118/1978093118 equiv_fused=1 tile=32 gen=4 retired=3 cost=12/12/13 smp_tile=16 tiles=16 smp_done=16 ap_exec=16 steals=16 cores=3 smp_intact=1 lost=0 dup=0 smp_hash=1978093118 local_tier=2 local_cmd=1 local_hash=1978093118 live_gpu=1 cuda_jobs=80 cuda_hash=1978093118 fallback=0 vein_eng=2 vein_host=1 vein_unload=1 vein_rec=1 vein_hash=1978093118 backend=4 backends_ok=31 equiv_ok=1 sum=27166 dot=16920 scratch=1/1 inv=0 ro=1 used=0 clean=1 PASS
[33] fate_bidir_driver_opt edu=1 fdrv=1 fact=120 st_t=100 ad_t=26 gain%=74 tail=3->2 dsw=3 usw=3 l3_off=1 l3_g=4 l3_v=89 rb=1 inv=0 ro=1 used=0 clean=1 PASS
[34] fate_compat_module pre_off=1 ld=1 reg=1 dom=1 base_t=262 opt_t=31 gain%=88 hash=2124096319 match=1 sw=2 rej=3 post_off=1 dereg=1 inv=0 ro=1 used=0 clean=1 PASS
[35] fate_space_valfs d_eff=808->1022->3426 rank=1->3->6->1 up=5 dn=5 span=2 rem_iso=1 rem_ok=1 fat32=1 cow_rb=1 idx=1 fused=1 gpu=1 alpha=38->6 base_t=216 opt_t=87 match=1 inv=0 ro=1 used=0 clean=1 PASS
[36] fate_valpkg_collapse var=1->3 hit=1 recol=1 wx=1 l3_off=1 base_t=491 opt_t=16 match=1 inv=0 ro=1 used=0 clean=1 PASS
[37] fate_chronicle_timetravel frames=2 rb=1 replay=1 fs_ok=1 policy_ok=1 space_ok=1 cert_ok=1 inv=0 ro=1 used=0 clean=1 PASS
[38] fate_space_mind src=7 d_eff=808->3426 rank=1->6->1 fused=1 gpu=1 alpha=38->6 base_t=243 opt_t=74 match=1 zcopy=1 inv=0 ro=1 used=0 clean=1 PASS
[39] fate_ai_fabric shared=1 dup=0 dem=3 pro=1 mig_ok=1 hash_ok=1 recov=1 base_t=10 opt_t=1 inv=0 ro=1 used=0 clean=1 PASS
```

Val-OS v0.1.0-alpha.6 全量验证：`build.ps1` 零报错，产物 `out/val.wave` 为 4,152,549 B，`out/valkern.bin` 为 598,096 B，`out/valos.img` 为 41,688,576 B，`out/nsvc.wave` 为 1,086,435 B。QEMU 配置为 `-accel tcg,thread=multi -boot c -m 256M -vga std -smp 4`、AC97、`virtio-gpu-pci`、`qemu-xhci`、`usb-kbd`、`usb-mouse`、`edu`、e1000 用户网络，宿主 `wave_gpud.exe` 在 5577 监听，宿主更新服务在 5580 监听。结果：`RENDBENCH`（`hash_ultra=1269139899`）、`APPBENCH PASS`、`IMEBENCH PASS`、`MODBENCH PASS`、`ALGBENCH PASS`，`[1]`–`[39]` 全部 PASS；`EXCEPTIONS=0`，`LEFTOVER_PROCS=0`。

---

### 6.10 `[40] fate_probe_hw` 与 `[41] fate_mesh_fabric`（Val-OS v0.1.0-alpha.7）

1. **`[40] fate_probe_hw`**：`Fate Probe` 经 `sp_alloc_sid(32)` 动态申请 `Space`（`sid=32`），被动发现 16 个设备与 2 个未绑定/未知描述符（含真实 QEMU `edu` `1234:11e8`），在 `fate_domain` 沙箱内拦截 4 次越界/只读/非对齐/DMA 破坏性试探（`rej=4`、`EXCEPTIONS=0`），拟合寄存器状态机（`fsm_ok=1`）并闭环交接 `fate_bidir` / `ad_gen_func_drv_v2` 合成实测可用驱动（`fact=120`、`base_t=31 -> opt_t=1`、`match=1`、`l3_off=1`），卸载零泄漏释放 `sid=32`。
2. **`[41] fate_mesh_fabric`**：`Fate Mesh` 复用刚回收的动态 `Space`（`sid=32`），被动发现本机 SMP 与宿主 RTX 4090 远端节点（`nodes=2 mesh_gpu=1`），验证 `crypto_fate` 轨 1 认证封包与篡改拒绝（`enc_ok=1 tamper_rej=1`），多轮纯代数融合分派自收敛（`alpha=38->6`、`base_t=232 -> opt_t=84`、`match=1`），模拟远端断连无缝零丢片回退本机计算（`fb_ok=1 match=1`），卸载零泄漏。

实测结果（Val-OS v0.1.0-alpha.7 全量 5 组基准）：

```text
[28] fate_opgraph_dispatch nodes=5->3 fused_merges=2 saved_b=4096 valid=1/1 fused_hash=1978093118/1978093118 equiv_fused=1 tile=64 gen=4 retired=3 cost=13/12/13 smp_tile=16 tiles=16 smp_done=16 ap_exec=16 steals=16 cores=3 smp_intact=1 lost=0 dup=0 smp_hash=1978093118 local_tier=2 local_cmd=1 local_hash=1978093118 live_gpu=1 cuda_jobs=80 cuda_hash=1978093118 fallback=0 vein_eng=2 vein_host=1 vein_unload=1 vein_rec=1 vein_hash=1978093118 backend=4 backends_ok=31 equiv_ok=1 sum=27166 dot=16920 scratch=1/1 inv=0 ro=1 used=0 clean=1 PASS
[33] fate_bidir_driver_opt edu=1 fdrv=1 fact=120 st_t=99 ad_t=26 gain%=73 tail=3->2 dsw=3 usw=3 l3_off=1 l3_g=4 l3_v=89 rb=1 inv=0 ro=1 used=0 clean=1 PASS
[34] fate_compat_module pre_off=1 ld=1 reg=1 dom=1 base_t=260 opt_t=30 gain%=88 hash=2124096319 match=1 sw=2 rej=3 post_off=1 dereg=1 inv=0 ro=1 used=0 clean=1 PASS
[35] fate_space_valfs d_eff=808->1022->3426 rank=1->3->6->1 up=5 dn=5 span=2 rem_iso=1 rem_ok=1 fat32=1 cow_rb=1 idx=1 fused=1 gpu=1 alpha=38->6 base_t=213 opt_t=75 match=1 inv=0 ro=1 used=0 clean=1 PASS
[36] fate_valpkg_collapse var=1->3 hit=1 recol=1 wx=1 l3_off=1 base_t=468 opt_t=16 match=1 inv=0 ro=1 used=0 clean=1 PASS
[37] fate_chronicle_timetravel frames=2 rb=1 replay=1 fs_ok=1 policy_ok=1 space_ok=1 cert_ok=1 inv=0 ro=1 used=0 clean=1 PASS
[38] fate_space_mind src=7 d_eff=808->3426 rank=1->6->1 fused=1 gpu=1 alpha=38->6 base_t=240 opt_t=75 match=1 zcopy=1 inv=0 ro=1 used=0 clean=1 PASS
[39] fate_ai_fabric shared=1 dup=0 dem=3 pro=1 mig_ok=1 hash_ok=1 recov=1 base_t=10 opt_t=1 inv=0 ro=1 used=0 clean=1 PASS
[40] fate_probe_hw sid=32 devs=16 unk=2 rej=4 fsm_ok=1 fact=120 base_t=31 opt_t=1 match=1 l3_off=1 inv=0 ro=1 used=0 clean=1 PASS
[41] fate_mesh_fabric sid=32 nodes=2 mesh_gpu=1 enc_ok=1 tamper_rej=1 alpha=38->6 base_t=232 opt_t=84 fb_ok=1 match=1 inv=0 ro=1 used=0 clean=1 PASS
```

Val-OS v0.1.0-alpha.7 全量验证：`build.ps1` 零报错，产物 `out/val.wave` 为 4,239,648 B，`out/valkern.bin` 为 598,096 B，`out/valos.img` 为 41,778,176 B，`out/nsvc.wave` 为 1,087,304 B。QEMU 配置为 `-accel tcg,thread=multi -boot c -m 256M -vga std -smp 4`、AC97、`virtio-gpu-pci`、`qemu-xhci`、`usb-kbd`、`usb-mouse`、`edu`、e1000 用户网络，宿主 `wave_gpud.exe` 在 5577 监听，宿主更新服务在 5580 监听。结果：`RENDBENCH`（`hash_ultra=1269139899`）、`APPBENCH PASS`、`IMEBENCH PASS`、`MODBENCH PASS`、`ALGBENCH PASS`，`[1]`–`[41]` 全部 PASS；`EXCEPTIONS=0`，`LEFTOVER_PROCS=0`。

---

### 6.11 `[42] fate_desk_modules`（Val-OS v0.1.0-alpha.8）

1. **`[42] fate_desk_modules`**：挂载 `desk_shell` 验证 `FateRegistry` 被动入册（`mod_id=21`）、动态 `Space`（`sid=32`）、独立 `FateDomain`（`uid=2021`）与 `fate_bidir` 意图注册（`fbd_slot=13`）；组合 6 个桌面空壳模组（`mods=6`，`desk_wm` 动态 Surface `wm_sid=33`）；验证跨模组事件链路（输入/IME/剪贴板 → WM → 启动器 → 控制中心画质档位 → 主题同步 → 顶栏状态，`evt_ok=1 qual_ok=1`）；验证热禁用并热重载 `desk_panel` 期间其余 5 个模组持续存活运行（`hot_ok=1`）；最终 LIFO 卸载验证零泄漏（`inv=0 ro=1 used=0 clean=1`）。

实测结果（Val-OS v0.1.0-alpha.8 全量 5 组基准）：

```text
[28] fate_opgraph_dispatch ... cores=3 ... equiv_ok=1 lost=0 dup=0 ... inv=0 ro=1 used=0 clean=1 PASS
[33] fate_bidir_driver_opt edu=1 fdrv=1 fact=120 st_t=99 ad_t=25 gain%=74 tail=3->2 dsw=3 usw=3 l3_off=1 l3_g=4 l3_v=89 rb=1 inv=0 ro=1 used=0 clean=1 PASS
[34] fate_compat_module pre_off=1 ld=1 reg=1 dom=1 base_t=277 opt_t=29 gain%=89 hash=2124096319 match=1 sw=2 rej=3 post_off=1 dereg=1 inv=0 ro=1 used=0 clean=1 PASS
[35] fate_space_valfs d_eff=808->1022->3426 rank=1->3->6->1 up=5 dn=5 span=2 rem_iso=1 rem_ok=1 fat32=1 cow_rb=1 idx=1 fused=1 gpu=1 alpha=38->6 base_t=214 opt_t=70 match=1 inv=0 ro=1 used=0 clean=1 PASS
[36] fate_valpkg_collapse var=1->3 hit=1 recol=1 wx=1 l3_off=1 base_t=464 opt_t=16 match=1 inv=0 ro=1 used=0 clean=1 PASS
[37] fate_chronicle_timetravel frames=2 rb=1 replay=1 fs_ok=1 policy_ok=1 space_ok=1 cert_ok=1 inv=0 ro=1 used=0 clean=1 PASS
[38] fate_space_mind src=7 d_eff=808->3426 rank=1->6->1 fused=1 gpu=1 alpha=38->6 base_t=260 opt_t=74 match=1 zcopy=1 inv=0 ro=1 used=0 clean=1 PASS
[39] fate_ai_fabric shared=1 dup=0 dem=3 pro=1 mig_ok=1 hash_ok=1 recov=1 base_t=17 opt_t=1 inv=0 ro=1 used=0 clean=1 PASS
[40] fate_probe_hw sid=32 devs=16 unk=2 rej=4 fsm_ok=1 fact=120 base_t=27 opt_t=2 match=1 l3_off=1 inv=0 ro=1 used=0 clean=1 PASS
[41] fate_mesh_fabric sid=32 nodes=2 mesh_gpu=1 enc_ok=1 tamper_rej=1 alpha=38->6 base_t=218 opt_t=74 fb_ok=1 match=1 inv=0 ro=1 used=0 clean=1 PASS
[42] fate_desk_modules sid=32 wm_sid=33 mods=6 evt_ok=1 qual_ok=1 hot_ok=1 inv=0 ro=1 used=0 clean=1 PASS
```

Val-OS v0.1.0-alpha.8 全量验证：`build.ps1` 零报错，产物 `out/val.wave` 为 4,294,988 B，`out/valkern.bin` 为 598,096 B，`out/valos.img` 为 41,835,008 B，`out/nsvc.wave` 为 1,087,611 B。QEMU 配置为 `-accel tcg,thread=multi -boot c -m 256M -vga std -smp 4`、AC97、`virtio-gpu-pci`、`qemu-xhci`、`usb-kbd`、`usb-mouse`、`edu`、e1000 用户网络，宿主 `wave_gpud.exe` 在 5577 监听，宿主更新服务在 5580 监听。启动服务日志确认 `VFS wave`、`KSVC wave`、`NSVC wave`、`PSVC wave`（0 条 `SVC pack missing`）。结果：`RENDBENCH`（`hash_ultra=1269139899`）、`APPBENCH PASS`、`IMEBENCH PASS`、`MODBENCH PASS`、`ALGBENCH PASS`，`[1]`–`[42]` 全部 PASS；`EXCEPTIONS=0`，`LEFTOVER_PROCS=0`。

---

## 7. 结束汇总

`algbench` 在 `[26]` 之后打印代数组状态。保存记录中的内容：

```text
AlgGroup fate_mod=12 flim=338 groups=4
G0 COMP_FX i=16 e=0 r=0 gen=16 vscore=1324 res=366 inv=0
G1 SPACE_PG i=4 e=1 r=8 gen=2 vscore=1350 res=0 inv=0
G2 IPC_RTE i=32 e=2 r=200 gen=2 vscore=1190 res=10000 inv=0
G3 SERIAL i=1 e=3 r=2 gen=125 vscore=1513 res=1250 inv=0
ALGBENCH PASS
```

该记录产生于 `[27]`–`[31]` 加入之前，因此只覆盖到 `[26]`。当前代码的 `algbench` 会继续执行到 `[33]`。

---

## 8. 失败时的检查顺序

1. 确认 `build.ps1` 无异常，镜像来自当前源码。
2. 确认 QEMU 参数包含对应设备：`[19]`、`[20]`、`[24]`、`[29]` 需要 `virtio-gpu-pci` 与宿主 `wave_gpud.exe`；`[9]`、`[10]`、`[27]`、`[28]` 需要 `-smp 4`；`[26]` 需要宿主更新服务。
3. 查看失败项的 `inv`、`ro`、`used`、`clean`，区分功能错误与资源泄漏。
4. 查看串口是否出现 `EXC`，以及结束时的 `EXCEPTIONS` 与 `LEFTOVER_PROCS`。
