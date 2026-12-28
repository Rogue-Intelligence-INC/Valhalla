# Val-OS 系统使用与开发说明书

> 代码基线：`Valhalla/val-os` 提交 `ad33770`。命令、路径与输出均以该提交的 `build.ps1`、`check.ps1`、`val/shell.wave`、`val/proc.wave`、`val/proc_core.wave` 与 `bare/mkimg.wave` 为准。Windows 侧脚本运行在 PowerShell 5.1 上，命令之间用 `;` 分隔，不要使用 `&&`。

---

## 1. 环境要求

| 项目 | 要求 | 出处 |
|---|---|---|
| 操作系统 | Windows + PowerShell | `README.md` |
| 编译器 | 相邻目录 `wave-stage0`，需包含 `wave0.exe` 与 `system/` 下的 `machine.wave`、`x86.wave`、`elf_object.wave` | `README.md`、`build.ps1` |
| 宿主自举编译器 | `wave-stage0/out/host-bootstrap/frozen-candidate-v1/candidate-final.exe`，用于编译 `bare/image.wave` 与 `bare/mkimg.wave` | `build.ps1` |
| WSL | x86-64，需能在项目目录执行生成的 ELF（宿主运行 `out/val.wave` 时使用） | `README.md` |
| QEMU | `C:\Program Files\qemu\qemu-system-x86_64.exe`（`check.ps1` 默认路径，可用 `-QemuPath` 修改） | `check.ps1` |
| 宿主 GPU（可选） | `wave_gpud.exe` 在回环地址监听 5577；RTX 4090 相关基准需要它在运行 | `README.md`、`val/gpu_rtx.wave` |

目录约定：`val-os` 位于 `C:\Users\jouly\Ai\rogue-products\Valhalla\val-os`，`wave-stage0` 位于 `C:\Users\jouly\Ai\rogue-products\wave-stage0`。

---

## 2. 构建

```powershell
cd C:\Users\jouly\Ai\rogue-products\Valhalla\val-os
.\build.ps1
```

指定其他编译器：

```powershell
.\build.ps1 -WaveCompiler C:\path\to\wave0.exe
```

`build.ps1` 的步骤：

1. `scripts/Generate-Modules.ps1` 由 `val/module_specs/*.json` 生成 `val/mods_generated.wave`。
2. `wave0 val/val.wave -o out/val.wave` 编译上层系统。
3. 编译 `gates/hello.wave`、`apps/*.wave`（demo 与 14 个模块化应用）、`gates/rule.wave`、`gates/spin.wave`。
4. `wave0 wavec.wave -o out/wavec_bare.wave` 编译端内自举编译器。
5. 编译服务镜像 `ksvc`、`vfs`、`nsvc`、`psvc`。
6. 以 `--static --native-entry <name>` 编译 21 个内核静态模块。
7. 编译 `tools/` 下 20 个工具。
8. 复制 `system/` 的 `machine.wave`、`x86.wave`、`elf_object.wave` 到 `out/`。
9. `wave0 val/val.wave --elf -o out/val.elf` 生成 ABI 交叉检查用 ELF。
10. 宿主自举编译器编译 `bare/image.wave` 与 `bare/mkimg.wave`，运行 `out/image.exe` 生成 `boot.bin`、`stage2.bin`、`valkern.bin`，再运行 `out/mkimg.exe` 组装 `out/valos.img`。
11. 打印 `val.wave`、`valkern.bin`、`valos.img` 的大小。

任何一步失败都会抛出异常并停止。

---

## 3. 运行

### 3.1 交互运行

```powershell
qemu-system-x86_64 -drive file=out/valos.img,format=raw,if=ide -boot c -m 128 -vga std -serial stdio -netdev user,id=n0 -device e1000,netdev=n0 -device qemu-xhci -device usb-kbd -device usb-mouse
```

登录用户：`val` / `val`、`root` / `root`、`guest` / `guest`。登录成功后出现提示符 `val-os#`；`exit` 回到登录界面。

### 3.2 接入宿主 RTX 4090

先在宿主启动 `wave_gpud.exe`（监听 5577）。`gpu_rtx.wave` 通过客户机 TCP 连接 `10.0.2.2:5577`，因此需要用户模式网络（`-netdev user`）与 e1000。README 中另一种方式是把第二串口接到该进程：

```text
-fw_cfg name=opt/val-os/wave-gpu,string=1 -serial tcp:127.0.0.1:5577,nodelay=on
```

### 3.3 宿主运行

```text
wsl -e sh -c 'cd /mnt/host/c/Users/jouly/Ai/rogue-products/Valhalla/val-os && ../../wave-stage0/wave out/val.wave'
```

---

## 4. 验收与基准

### 4.1 `check.ps1` 模块化回归

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\check.ps1 -ListModules
powershell -NoProfile -ExecutionPolicy Bypass -File .\check.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File .\check.ps1 -Module smp -SkipBuild
```

模块：`boot`、`fs`、`network`、`process`、`http`、`desktop`、`process-session`、`persist`、`root`、`guest`、`modules`、`ahci`、`nvme`、`smp`、`rtl8139`、`concurrency`。状态链 `boot → fs → network → process → http → desktop → process-session → persist`；`ahci` / `nvme` 使用 persist 之后的镜像。`-NoDependencies` 只运行自包含模块，`-KeepWork` 保留失败时的临时产物。

### 4.2 五组 shell 基准

登录后在 `val-os#` 依次输入：

| 命令 | 输出标识 | 实现 |
|---|---|---|
| `rendbench` | `RENDBENCH ... PASS` | `val/compositor.wave` `comp_rend_bench` |
| `appbench` | `APPBENCH PASS` | `val/app_runtime.wave` `app_runtime_bench` |
| `imebench` | `IMEBENCH PASS` | `val/app_runtime.wave` `ime_bench` |
| `modbench` | `MODBENCH PASS` | `val/mod_bench.wave` `mod_bench` |
| `algbench` | `ALGBENCH PASS` | `val/app_runtime.wave` `alg_bench` |

基准运行配置（此前阶段使用的脚本）：`-m 256M -vga std -smp 4`、AC97、`virtio-gpu-pci`、`qemu-xhci`、e1000 用户网络，串口经 TCP socket 收集；结束后检查 `EXCEPTIONS=0` 与 `LEFTOVER_PROCS=0`。RTX 4090 相关项要求宿主 `wave_gpud.exe` 在 5577 监听；`[26]` 的在线更新与 `[25]` 的实时对端需要宿主测试服务。逐项说明见 [`BENCHMARK_AND_VERIFICATION.md`](BENCHMARK_AND_VERIFICATION.md)。

---

## 5. 在 Val-OS 内部编译与运行 Wave 程序

### 5.1 运行已编译程序

```text
val-os# run /hello.wave
val-os# run /apps/demo.wave
```

`run` 在裸机上执行 `syscall.exec2("wave", path)` 并等待结束。

### 5.2 用 `compile` 编译

```text
val-os# compile /gates/rule.wave /tmp/rule_out.wave
```

`compile <src> <dst>` 调用 `vps_compile(src, dst)`，裸机上执行 `syscall.exec4("wave0", src, "-o", dst)`。`val/proc_core.wave` 发现执行名中含 `wave0` 时，把实际加载文件改为 `/wavec.wave`，并把名字改写为 `wavec`；若第三参数是 `-o`，输出路径取第四参数。因此 `compile` 实际由卷上的 `/wavec.wave` 完成。

### 5.3 端内 `/wavec.wave`

`wavec.wave` 的用法是 `wavec in.wave out.wave`。`[31]` 在系统内部的调用方式为：

```
syscall.exec4("/wavec.wave", "/tmp/sh_src.wave", "/tmp/sh_out.wave", "")
syscall.wait(pid)
syscall.exec2("wave", "/tmp/sh_out.wave")
```

测试源码（79 B）：

```wave
const A = 12
const B = 10
out A & B
out A | B
out A ^ B
out 1 << 3
out 32 >> 2
```

运行输出为 `8 14 6 8 8`。

端内编译器支持范围：原生位运算 `& | ^ << >>`、`const`、`mem.*` / `io.*` 别名；`struct`、作用域 `fate { ... }`、`opgroup` 目前只由宿主 `wave0` 支持，使用这些语法的源码应先在宿主编译，再放入卷中运行。

### 5.4 Wave v0.1.0-alpha.1 语法速览

- 位运算优先级（紧到松）：一元 `+ -` → `* / %` → `+ -` → `<< >>` → 比较 → `&` → `^` → `|` → `&&` → `||`。`>>` 为逻辑右移，移位计数对 64 取模。
- `const NAME = <常量表达式>` 可用于任意表达式与 `buf` 大小；重复定义或与其他符号冲突是硬错误。
- 编译期符号：`Name.size`、`Name.field`、`Name.count`。

---

## 6. 常用 shell 命令

`help` `search` `cd` `pwd` `cat` `mkdir` `rm` `cp` `mv` `echo` `touch` `head` `tail` `wc` `grep` `find` `date` `sleep` `df` `du` `sort` `uniq` `cut` `tr` `tee` `more` `diff` `basename` `dirname` `hexdump` `uname` `ps` `top` `free` `fate` `mode` `gpu` `fatebus` `store` `preserve` `gc` `organize` `net` `ping` `audio` `usb` `disk` `hw` `drivers` `boot` `probe` `time` `pid` `run` `compile` `clear` `exit`，以及 `whoami` `passwd` `chmod` `kill` `send` `recv` `halt` `reboot`。

- `drivers`：调用 `val_large()`、`val_driver_pipe()`、`val_driver_status()`；`val_large()` 会触发 `val_adapt_build()` 处理未知设备。
- `hw`：列出设备驱动号、绑定与 `gen` / `off` / `opt` / `loc`。
- `alg`：打印代数组 G0..G3 状态。
- `fatebus` 子命令见 `docs/FATE_ARCHITECTURE.md` §7。
- `desktop`：进入桌面；`web [host] [path] [port]`：打开浏览器。

---

## 7. 新模块零胶水接入 Fate

### 7.1 直接声明

```wave
use val/fate_registry

fn my_module_init {
    idx = fr_declare(42, 3, 2, 1024, 1000)
    ? idx < 0 -> 0 - 1
    fr_set_caps(42, 0, 1, "status")
    -> idx
}
```

- 参数：`fr_declare(mod_id, kind, caps, init_budget, health_init)`。注册表最多 30 个模块；预算低于 64 时提升到 64；健康值缺省 1000。
- kind：1 NET、2 HTTP、3 SVC、4 TIMER、5 LOG、6 IPC、7 FS、8 APP（显示类使用 9）。
- 选择未占用的 `mod_id`，可对照 [`MODULE_INVENTORY.md`](MODULE_INVENTORY.md) 的模块 id 表。
- 运行期用 `fr_report_usage(mod_id, delta_used, latency_us, err_code)` 上报，故障用 `fr_mark_fault(mod_id, err_code)`。
- `fg_step` 会自动调用 `fr_discover_and_enroll()` 把 DECLARED 模块链接进 Cert-Block 与预算调度，无需手工接线；串口会出现 `[FateDiscover] linked mod=<id>`。

### 7.2 通过模块规格接入（live 模块）

1. 在 `val/module_specs/` 新增 `<name>.json`，字段包括 `name`、`id`（12..100000，且不重复）、`kind`（1..9）、`caps`、`available`、`source`、`entry`、`register`、`ops`（每项含 `name`、`code`、`right`）。
2. 在 `val/<source>.wave` 实现 `entry` 函数。
3. 重新执行 `.\build.ps1`，`Generate-Modules.ps1` 会重新生成 `val/mods_generated.wave`。
4. 运行 `modbench` 检查模块是否 live。

契约辅助函数 `mc_declare(id, kind, caps, budget, topic, perm, verbs)` 会在重复声明时核对 kind、caps、topic、perm 是否一致，不一致返回 -1。

---

## 8. 应用打包与热更新

### 8.1 应用清单 `.mf`

`apps/demo.mf`：

```text
id=600
name=demo
entry=/apps/demo.wave
abi=4
caps=193
deps=39
fx=3
mem=256
frame=16000
```

`app_load_vfs_pkg(path)` 从 VFS 读取清单并登记；启动时若 ABI 不是 4，返回 -2（APPBENCH `[1]` 的 `bad_abi=-2`）。

### 8.2 签名包 VPKG v1

热更新与应用管线使用签名包：`"VPKG"` + `pkg_id` + `version` + `payload_len` + SHA-256(payload) + HMAC-SHA256(trusted key, 头部 48 B) + payload。格式与返回码见 [`SECURITY_AND_CRYPTO_SPEC.md`](SECURITY_AND_CRYPTO_SPEC.md) §7。

### 8.3 热更新流程

```mermaid
flowchart LR
    F["获取：hu_live_fetch（Track 1 TLS 1.3）或本地通道（Track 2）"] --> S["暂存：store_hu_prepare，写 /pkg_stage.vpkg"]
    S --> V{"hu_validate：摘要 + 签名 + 防降级 + pkg_id"}
    V -- 失败 --> R["拒绝：-1..-5，tamper_rej + 1，活动版本不变"]
    V -- 通过 --> P["store_hu_publish，gen + 1，保留上一代"]
    P --> B["hu_rollback：回到上一代，gen 继续递增"]
```

模块级状态机（id 37）：`stage → verify → apply`，可 `rollback`；操作受 `rights_can(6)` 门控，普通用户执行会被拒绝（MODBENCH `[2]` 的 `u_deny=-3`）。

---

## 9. 常见故障排错

| 现象 | 可能原因 | 处理 |
|---|---|---|
| `build.ps1` 报 `val.wave compile failed` 或某模块编译失败 | `wave0` 版本不匹配，或 Wave v0.1.0-alpha.1 硬错误（重复函数、符号冲突） | 确认 `wave-stage0` 为包含 Wave v0.1.0-alpha.1 的版本；按报错中的 `file:line` 修改 |
| `Wave machine image generation failed` / `Wave mkimg failed` | 宿主自举编译器缺失，或 `system/` 文件未复制 | 检查 `candidate-final.exe` 与 `out/machine.wave` 等文件 |
| `kernel overlaps Wave payload` | 内核超过 `abi_origin()`（0x400000） | 缩减内核静态模块，或把新能力放到 `out/val.wave` |
| `check.ps1` 找不到 QEMU | 默认路径不存在 | 传入 `-QemuPath` |
| 串口没有 `Username:` | 启动链中断 | 查看串口是否依次出现 `Val boot 16`、`Val stage2`、`VBE ready`、`Val boot 32`、`Val boot 64`、`Val jump kernel`、`IDT ready`、`Val jump Wave` |
| 串口出现 `EXC` | 异常 | 记录异常寄存器，定位到对应模块；全量回归要求无 `EXC` |
| `[19]` / `[20]` / `[24]` / `[29]` 失败 | 缺少 `virtio-gpu-pci`，或宿主 `wave_gpud.exe` 未运行 | 加上 `-device virtio-gpu-pci`，启动 `wave_gpud.exe` 并确认 5577 监听 |
| `[9]` / `[10]` / `[27]` / `[28]` 多核项失败 | 未使用 `-smp 4` | 以 4 核启动 |
| `compile needs source and output` | 参数不足 | 提供源路径与输出路径 |
| `adapt source mismatch` / `adapt publication refused` | 磁盘上的驱动源与生成内容不一致，或发布前复核失败 | 查看 `/adapt` 下文件；系统会保留先前可用版本（`adapt retained`） |
| 登录后 `Invalid credentials` | 口令错误 | 使用 `val` / `val` 等默认账号 |

---

## 10. 开发约定

- 策略改 `val/`，机器动作留在 `bare/`（`docs/ROUTE.md`）。
- 新增 Ring-0 能力优先放到 `out/val.wave`，避免增大内核。
- 新增共享物理窗口前，先对照 [`ARCHITECTURE.md`](ARCHITECTURE.md) §5.5 确认无重叠。
- 每次改动后执行 `build.ps1`、`check.ps1` 与五组基准。
