# Val-OS 架构解释文档（Explainer）

> 状态：草案（用于多模型评审/收敛思路）  
> 日期：2026-12-27  
> 配套规范：`docs/VALOS_ARCHITECTURE_SPEC.md`（定义“必须是什么”）；本文解释“为什么这样设计、怎么理解、怎么落地”。

---

## 1. 这套架构要解决什么问题

Val-OS 不是“传统内核 + 一层 AI 功能”。它要解决的是：**在真实硬件不确定、资源竞争、并发、GPU 可有可无、UI 复杂度持续上升的前提下，系统仍能保持确定、安全、可恢复，并且越跑越合适当前机器。**

所以核心不是“调度器有多聪明”，而是：

- 事实层要小而硬（Fate-0）；
- 策略层可进化但可回滚（Fate-1/2）；
- 所有资源都能被同一套代数描述和审计；
- 任何加速（GPU/专门化/3D/LLM）都不能绕过安全契约。

---

## 2. 一张心智模型

把系统看成四个环：

```text
                 +---------------------------+
                 |      LLM / Operator       |  (建议/解释/控制面，默认 safe)
                 +-------------+-------------+
                               |
                               v
+-----------+    observe    +-----------+    publish     +------------------+
| Workloads | ----------->  |  Fate-1   | -------------> | P-DoubleBuf/Cert |
| desktop   |               | observe-> |                | (atomic truth of |
| services  | <-----------  | evaluate  | <------------  | policy)          |
| math/gpu  |    budget     | verify    |    read        +------------------+
+-----------+   /degrade    | commit/   |                        ^
      |                     | rollback  |                        |
      | syscalls / HAL      +-----+-----+                        |
      v                           |                              |
+-----------+   physical truth    | W^X specialized path         |
|  Fate-0   | --------------------+------------------------------+
| kernel    |  H-Block / bounds / ownership / isolation
+-----------+
```

关键点：**LLM 不直接控制硬件；Fate-1 不伪造硬件真相；Fate-0 不做复杂策略。**

---

## 3. 为什么要分 Fate-0 / Fate-1 / Fate-2

### Fate-0（地基）

Fate-0 负责“不能错”的事：内存边界、页表/栈隔离、进程/FD 生命周期、Tile 提交点、中断/syscall 入口、硬件探测真相。它像宪法：小、硬、可验证。

为什么不把优化也放进 Fate-0？因为优化会引入复杂状态和错误面；一旦在 Ring-0 出错，系统失去可信根。正确做法是：Fate-0 提供证书化事实与安全原语，优化在上层做。

### Fate-1（大脑）

Fate-1 负责“怎样更好”：根据观测选择 batch、预算、专门化参数、GPU 路径、卸载/重载策略。它可以犯错，但必须被验证与回滚：错了就退回 last_good，不允许把错误提交成系统真相。

### Fate-2（协作门面）

Fate-2 把应用/服务/桌面的能力暴露成统一契约（注册、能力、预算、状态、冻结/解冻）。它解决“每个子系统各说各话”的问题，让 shell/LLM/desktop 能用同一种方式看系统。

---

## 4. FateBus 为什么不是“总调度器”

FateBus 是共享黑板/契约面，不是单点执行队列：

- **H-Block**：只读硬件事实（给所有层同一份真相）。
- **O-Ring**：每核写自己的观测页（去争用）。
- **P-DoubleBuf**：策略发布（原子切换，读者看到一致快照）。
- **Cert-Block**：每域证书（可审计、可验收）。

这样做的好处：生产者分散，发布点集中但很小；系统可并行运行，但“什么算已生效”是确定的。

---

## 5. 统一资源代数（人话版）

Spec 里的 `P_k=(D,I,K,F,W,R,T,C_k)` 可以翻译成一句话：

> 每类资源都要回答：对象是谁（D）、硬件/身份是什么（I）、在哪个点算数（K）、失败怎么算（F）、谁先谁后（W）、读到哪一代（R）、什么时候能回收（T）、证书怎么证明（C）。

例子（进程/FD）：

- 读者拿一个“代际视图”读（R），期间对象不能被回收（pin）。
- 写者改完后在提交点发布新代（K/W）。
- 旧对象不立刻 free，等没有读者了再回收（T）。
- `fate_cert` 记录 gen/epochs/reclaim/violations/views/readers_max（C）。

这也是当前并发 bug 的语义背景：并发崩溃不是“偶发玄学”，而是某个资源类的 `I/K/W/R/T` 没闭合（共享 syscall 保存区/栈导致视图与写序撕裂）。

---

## 6. 启动链路（从上电到可交互）

```text
BIOS -> Stage2(E820/页表/加载) -> kernel entry -> Fate-0 init
     -> SMP/AP online(APIC identity) -> FateBus/H-Block
     -> FateGlobal(观测/策略环) -> services(svc_mgr/ipc/syslog/...)
     -> shell / desktop / web / llm
```

验收锚点：串口出现 `IDT ready`、`Val jump Wave`、`Username:`、`val-os#` 且无 `EXC`。

---

## 7. GPU：加速器，不是依赖

```text
op request
  -> eq_lib/fate_algebra 判断规模/异常/收益
     -> 小批量或异常: CPU path
     -> 可获益: GPU path (vring 优先, com2 回退)
  -> 结果等价校验(equiv) + 延迟采样
  -> 更新预算/黑名单/降级状态
```

实测（Phase C 记录）：vring 比 COM2 guest 侧延迟低一个数量级（~0.8-1.0ms vs ~15.9ms），但两者都必须 `equiv=1`。无 GPU/桥接缺失时回退 CPU，不影响正确性。

---

## 8. 显示/桌面：从“画框”到“语义场景合成”

旧方向（要抛弃的设计形态）：`desk.wave` 里直接画壁纸/框/菜单/内容，状态与像素耦合，难做 dirty-rect、冻结、预算和 3D 扩展。

新方向（架构目标）：

```text
app/session state
   -> surface (role: bg/panel/dock/app/scene3d/overlay)
   -> compositor (z-order, focus, occlusion, dirty-rect, deff/frozen)
   -> display HAL (vbe_lfb / virtio_gpu / headless_fb)
   -> present
           ^
           |
      disp_governor (frame budget, scale/fx/particles/zbuf, throttle/degrade)
```

### 为什么这更适合 Val-OS

- **和 Fate 同构**：帧预算、遮挡冻结、质量降级都是可证策略，不是硬编码动画。
- **可扩展**：新增 app 只需产出 surface + role，不必改全局画函数。
- **可测**：可以观测 dirty px、frame_us、occluded/frozen、throttle/degrade。
- **保留不变量**：菜单/搜索/文件/笔记/浏览器/退出等行为不变，变的是组织方式。

### 角色建议（非视觉稿）

| Role | 典型 z | 可冻结 | 说明 |
|---|---:|---:|---|
| bg | 0 | 否（低频） | 壁纸/背景场景 |
| workspace/app | 10-40 | 可 | 文件/终端/笔记/浏览器等 |
| scene3d | 可变 | 可 | 3D/粒子/Fate 可视化 |
| panel | 90 | 否 | 状态/搜索/全局入口 |
| dock | 90 | 否 | 启动与运行态 |
| overlay | 100 | 否 | 光标/模态/提示 |

视觉皮肤（颜色、圆角、字体、动效）应放在 theme/token 层，后续单独评审；本架构不锁死。

---

## 9. LLM 在系统里的位置（D2）

LLM 是控制面助手，不是特权内核：

- `introspect`：看得到什么（注册模块/能力/HW/代码目录/事件）。
- `invoke`：能做什么（按 safe/auto 白名单，审计）。
- `observe`：发生了什么（NEW_MOD/NEW_HW/NEW_FILE 等）。

默认 `safe`。任何模型输出若要变成可执行能力，必须经过现有验证/发布链（W^X、证书、审计、回滚），不能“模型说了算”。

---

## 10. 韧性：坏了也要可解释地活着

Val-OS 的韧性不是 try-catch，而是状态契约：

- 写盘用 A/B + 校验（抗撕裂）。
- 任务/WAL 幂等（抗重复恢复）。
- 崩溃回滚 last_good + 黑名单（抗坏候选复发）。
- 硬件指纹变化触发重绑定（抗换机/拔 GPU/改 SMP）。
- UI 冻结/解冻恢复工作区（抗重启）。
- 离线重放用于复盘（抗“只在线发生”）。

---

## 11. 当前真实状态（评审必须知道）

- **有稳定基线**：`f3b598d`（RAM 探测/Fate 视图代数）已推送；`027747b` 记录 P0-P5+A-C。
- **有未提交扩展**：9 个修改模块 + 16 个新增模块（含 compositor/display/llm/ipc/syslog/timer 等），尚缺本轮全量验收。
- **有明确阻塞**：并发 `EXC rip=0x246`（AP syscall 共享保存区/栈撕裂方向）；代数闭合（H->B->提交点、Tile/APIC/软约束）未完全收口。
- **内核预算紧张**：`valkern.bin` 余量 < 7KiB，策略/显示/LLM 应优先留在 `val.wave`。

这意味着：现在最该评审的是“架构边界与收口顺序”，不是视觉细节。

---

## 12. 建议的收口顺序（给多模型讨论）

1. **先闭合正确性**：并发 syscall per-core 栈/保存区、H->B 提交点硬约束、证书统一。
2. **再闭合显示管线**：desk 状态机化，接管到 compositor/HAL/gov，保留行为不变量。
3. **再闭合服务/LLM 控制面**：safe 默认、审计完备、能力白名单。
4. **最后做视觉系统**：主题/token/动效，只在预算与验收通过后加。

评审问题建议（可直接问其他模型）：

- 这套 FateBus 是否足够支撑“去中心化但可证”的发布？是否存在隐式单点？
- `P_k` 代数对 fd/tile/space/gpu/display 六类资源是否都能落到单提交点？
- compositor 的 dirty-rect + occlusion + frozen 策略是否应由 Fate-1 统一评分，还是 display 域局部自治？
- LLM invoke 的能力边界怎么定义才不阻塞自进化又不越权？
- 在 <7KiB 内核余量下，哪些模块必须下沉/上移？

---

## 13. 术语速查

- **H-Block**：硬件真相快照。
- **B**：由硬件真相导出的可行界。
- **O-Ring**：每核观测环。
- **P-DoubleBuf**：策略双缓冲原子发布。
- **Cert-Block**：域证书（used/cap/max/gen/violations/...）。
- **d_eff_x1000**：Space 有效维度定点值。
- **W^X**：同一时刻不同时可写可执行。
- **Quiescent reclaim**：确认无读者后回收。
- **deff/frozen**：显示面缺陷/冻结状态（预算治理信号）。
