# Val-OS 默认实施路线

Val OS 用 Wave 编写，作为独立系统在空白 QEMU 虚拟机里运行。它不是 Linux，也不依赖宿主用户态。当前功能清单见 [`FEATURES.md`](FEATURES.md)。

这是操作系统研发。对话、文档和实现都用正常的系统工程表述，不要用敏感 prompts。

## 分工

- `val/*.wave` 写系统：引导、init、登录器、shell、桌面、文件、网络、USB、音频、附属磁盘。
- C/汇编只留机器包装：BIOS 引导、stage2、IDT/IRQ、端口与 MMIO、启动盘扇区、进程页表切换、每核页表和系统调用栈、应用处理器跳板、页表装入和 INIT/SIPI。ACPI 表、本地 APIC 使能和处理器启动顺序在 `val/cpu.wave`。设备扫描、通用接口和驱动匹配在 `val/dev.wave`、`val/iface.wave`、`val/driver.wave`。未知设备自检测和本地驱动生成在 `val/adapt.wave`。文件权限和路径策略在 `val/ksvc.wave`。VALVOL2 在 `val/vfs.wave`。网络会话在 `val/nsvc.wave`。时间片、信号和处理器选择在 `val/psvc.wave`，由 Fate 的 i/e 适配。启动时装载走镜像里的 Wave 服务包。
- 不把 Python、Linux 用户态或宿主进程模型写进 Val OS。

## 每次改动

1. 先判断问题属于 Wave 策略还是机器接口。策略改 `val/`，端口/IRQ/DMA 改 `bare/`。
2. 在 `val-os` 目录执行 `.\build.ps1`，生成 `out/valos.img`。
3. 执行 `.\check.ps1`。它会在 QEMU 里走完启动、登录、shell、网络、运行 Wave 文件和桌面返回。
4. 串口必须出现 `IDT ready`、`Val jump Wave`、`Username:`、`val-os#`，且全程没有 `EXC`。
5. 登录用户 `val` / `val`。密码不回显。
6. 需要交互时，用 README 里的 QEMU 命令打开同一张镜像。

### 模块化回归

`check.ps1` 默认仍按依赖顺序完整执行。可先列出模块，再单独运行：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\check.ps1 -ListModules
powershell -NoProfile -ExecutionPolicy Bypass -File .\check.ps1 -Module boot
powershell -NoProfile -ExecutionPolicy Bypass -File .\check.ps1 -Module smp
powershell -NoProfile -ExecutionPolicy Bypass -File .\check.ps1 -Module ahci
```

有状态链会自动包含依赖：`boot → fs → network → process → http → desktop → process-session → persist`；AHCI/NVMe 会继续使用 persist 后的镜像。root、guest、smp 和 rtl8139 从不可变基础镜像独立运行。每个会话使用独立镜像副本、动态端口和自己拥有的 QEMU PID；不要手动按进程名杀 QEMU。`-SkipBuild` 可复用刚构建的镜像，`-KeepWork` 可保留失败时的临时产物。

迁移过程中的快速验证可加 `-NoDependencies`：只运行指定的自包含模块，每个模块直接从不可变 base image 启动，不执行前置阶段。例如：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\check.ps1 -Module fs -NoDependencies -SkipBuild
powershell -NoProfile -ExecutionPolicy Bypass -File .\check.ps1 -Module process-session -NoDependencies -SkipBuild
```

它不替代需要前置状态的 persist/AHCI/NVMe 测试；这些测试以及最终完整回归仍使用默认依赖模式。

## 通过标准

- 启动链：`Val boot 16` → `stage2` → `VBE ready` → `IDT ready` → `Disk ata` → `SVC wave` → `Val jump Wave` → `Val-OS Login`
- shell：`uname`、`search`、点名文档 `/www.txt`、`cd ..`、非空目录 `rm` 拒绝、空目录 `rm`、`head`、`grep`、`find`、`basename`、`cut`、`diff`、`dns`、`run /hello.wave`、`whoami`、`pwd` 进入家目录、`id`、`groups`、`fsck`、`stat`、`ps`、`send`/`recv`、`compile`（含条件规则 `/gates/rule.wave`）、`>`、`<`、管道、`runbg`/`stop`/`jobs`/`bg`/`wait`、`why`、`organize`、`gc`、`jobs`、`exit` 后重新出现 `Username:`，`/var/auth` 保留历次登录
- 重启后 `/persist.txt` 仍在
- root：`whoami` 为 `root`，家目录 `/home/root`，`useradd`/`userdel` 可用，`passwd` 打印 `password updated`
- guest：错误口令出现 `Invalid credentials`，登录后 `whoami` 为 `guest`，家目录 `/home/guest`，`useradd` / `passwd` / `halt` / `reboot` / `rm` 给出拒绝文字
- 网络：`net` 得到 DHCP 地址，用户程序经 `syscall.hw` 50–63 使用同一套协议，TCP 可保留多个连接。`ping` 网关，`http` 取回宿主页面，`httpd` 送出 `/www.txt`。没有 e1000 时 rtl8139 同样得到这个地址。`wifi` 在没有无线控制器时打印 `wifi no radio`，`wifi connect` 同样报告没有无线控制器。`bt` 在没有蓝牙控制器时打印 `bt no radio`
- 磁盘：ATA、AHCI、NVMe 作为根盘都能登录，并跑通 `fsck`
- 多核与多卡：`-smp 4` 时串口出现 `CPU 4`，`cpus` 为 `4`。两块 e1000 时 `nics` 为 `2`。`net` 打印 Fate 选定的地址，并带上其余网卡地址。`jobs` 打印作业所在核。`cards` 报告显示适配器数量。`psvc` 选中的核执行作业，`runbg` 之后 `wait` 能收到 `spin done`
- 设备：先扫端口并识别。已知设备进入预设通用驱动或官方驱动接口，再做自适应优化。未知设备从零适应并产出本地驱动。`hw` 列出 `drv`、`bind` 和 `gen`/`off`/`opt`/`loc`
- 循环与门禁：每条命令后的小循环，以及启动和 `drivers` 的大循环，都要经过门禁。启动打印 `[Fate] gate pass`。改坏的本地驱动源不能替换已经工作的绑定，`hw` 仍是 `drv 15 bind 3 loc`
- 桌面：`gpu` 在裸机上打印 `layer ok` 和 `rend ok`。`desktop` 进入桌面：一个菜单、一个搜索、两个悬浮透明框、自动出现的方圆角任务图标，以及带渐变的应用启动器。鼠标和键盘直接操作，文件按名字搜索，记事本保存的文字可由 `cat` 读出，空闲时 `q` 回到 `val-os#`；shell 的 `web 10.0.2.2 / 18080` 打开浏览器并取回宿主测试页（串口出现页面正文），`q` 关浏览器、再 `q` 回到 `val-os#`
- 第二块盘：启动时 Fate 识别其余卷。`vol` 打出 `aux`，`cat /aux/www.txt` 读到 `Val-OS HTTP`，`echo` 可以写入 `/aux`，启动盘上的 `/www.txt` 仍可读取。启动记录出现 `[Fate] disk` 和本次引导决定
- 长路径与长文件：超过 96 字节的路径可以写入并读回，超过 4096 字节的文件 `cat` 能读到末尾，重启后 `fsck` 仍为干净

## 不做的事

- 不把 Val OS 改回 Linux 发行版或旧 v5 实验镜像。
- 不在未要求时提交或推送。
- 不把 `archive/legacy/` 当现行系统。
- 不把进程该去哪一核的决定写进机器包装。目标核由 `psvc.wave` 按当场给出，包装只执行这段记录。
