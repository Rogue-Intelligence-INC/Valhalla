# Val-OS 手册

Val OS 是独立系统，用 Wave 写在 `val/`。C 只保留 BIOS 引导、中断、端口和扇区读写。启动后的 VALVOL2 由 `val/vfs.wave` 管理。网络、USB、提示音和附属磁盘由 Wave 驱动完成。编译器来自 wave-stage0。系统函数里的条件返回写成 `? cond -> expr`。函数头可以写成 `fn name(params) ? cond -> expr`。`when cond { -> expr }` 仍然可用。卷上的 `compile` 由 `wavec.wave` 完成。默认实施路线是改 Wave、`build.ps1` 出镜像、`check.ps1` 在 QEMU 虚拟机验证，全文在 [`ROUTE.md`](ROUTE.md)。当前功能清单在 [`FEATURES.md`](FEATURES.md)。

交互启动走 Fate 引导：唤醒、读记忆、探测硬件、初始化四池、探测 GPU，再跳到内核。宿主 Val 把文件和 Fate 记忆放进自己的卷 `out/val.vol`。硬件未变时走快速引导。登录用户是 `val` / `val`、`root` / `root`、`guest` / `guest`。登录成功后进入各自的 `/home` 目录，shell 提示符是 `val-os#`。账号在 `/etc/passwd`，组在 `/etc/group`。`id`、`groups`、`useradd`、`userdel` 管理这些记录。文件带 gid 和时间戳，组权限按 gid 匹配。

裸机不经过 Linux。BIOS 引导扇区装入 stage2，stage2 设置 VBE、打开 A20、进入保护模式和长模式，内核提供 Wave 所需的 syscall 与桥接。时间戳是毫秒，频率是 1000。

串口会依次出现 `Val boot 16`、`Val stage2`、`VBE ready`、`Val boot 32`、`Val boot 64`，`IDT ready`，校准后的 TSC、PCI GPU 和 `cards`，`HW sata/nvme/usb/net`，`CPU` 数量，磁盘后端，以及 `SVC wave`。`val/cpu.wave` 读取 ACPI 的 MADT、打开本地 APIC，并启动应用处理器。机器包装只提供跳板、页表装入和 INIT/SIPI。每块同类网卡、磁盘控制器和显示适配器都进入清单并各自绑定。`psvc` 给新进程记下目标核。机器包装按这段记录切换该核的页表和系统调用栈，并在该核上执行作业。Wave 起来后先扫端口并识别设备。已知设备进入预设通用驱动，或经官方驱动接口接入已有驱动，自适应绑定后再优化。未知设备从零适应，直接产出本地驱动。然后打印 `DEV` 清单并进入登录。`hw` 列出每个设备。`drivers` 重新走这条路径，并保留已经跑起来的网卡和 USB 绑定。机器包装优先用 ATA 读写启动盘扇区；没有 ATA 时改用 AHCI 或 NVMe。VALVOL2 的容器、路径和日志由 `val/vfs.wave` 完成。文件和 Fate 记忆在重启后保留。卷写入先记日志再落盘，启动时重放未完成的日志。`fsck` 检查超级块、路径、extent 和父节点。网络、USB、提示音和附属磁盘由 Wave 驱动完成。网络协议跑在 `nsvc`，用户程序用 `syscall.hw` 50–63 取地址、发包和保持多条 TCP 连接。裸机入口是命令行登录和 shell，提示符 `val-os#`，`desktop` 进入桌面：一个菜单、一个搜索、两个悬浮透明框，任务以方圆角图标出现，应用启动器带渐变。鼠标和键盘直接操作。`bt` 扫描蓝牙控制器，没有控制器时打印 `bt no radio`。`gpu` 自检通过时打印 `layer ok` 和 `rend ok`。启动时 Fate 识别启动盘之外的卷，`vol` 列出它们，`cat` 直接读 `/aux`。内核提供 IDT、时钟与键鼠 IRQ、USB HID 续传、页分配，并映射 4 GiB 以上的 PCI BAR。PS/2 字节只由 IRQ1/IRQ12 读取。登录密码不回显。口令以加盐 SHA-256 写入 `/etc/passwd`。文件是 Fate 容器，存储走四池，放置由当场决定。容器表装满后继续从卷上增长，存储槽放在 MeshBrain。`run` 为子进程映射独立的代码页和内存页，用户 Wave 在 ring 3 执行。进程由框架观察 Fate 后放入 Tile 池。`psvc` 按 Fate 给出时间片和目标核，并处理停止、继续和结束信号。`runbg` 把进程放到后台。`stop` 暂停作业，`bg` 继续，`fg` 收回前台。shell 等待输入时，后台进程继续跑，`ps` 能看到仍在运行、等待或停止的进程，`wait` 再收回。`>`、`<` 和 `|` 组合 Wave 命令。文件打开、删除、改名的权限由 Wave 的 `ksvc` 检查。登录空闲超时会回到用户名，成功和失败写入 `/var/auth`。内核在故障时写 `/var/crash`，长时间没有系统调用时串口给出 `WATCHDOG`。TCP 连接、发送和接入会重试。`why` 打印当时的 Fate i/e/r。登录后恢复该用户上次的 Fate 场。每条命令后 Fate 继续学习。存储放置和驱动重配先过门禁，证据不成立就回到上一状态。`gate` 打印这次放行或扣住。`ps` 列出 pid、状态、uid 和 Fate 池。`send` / `recv` 走进程邮箱。`halt` 与 `reboot` 只给 root。

| 文件 | 作用 |
|---|---|
| `val/val.wave` | 入口 |
| `val/init.wave` | 登录、shell、注销后回到登录 |
| `val/boot.wave` | Fate 引导与持久记忆 |
| `val/kernel.wave` | 决策、适应、模式 |
| `val/gpu.wave` | GPU 探测与 Fate 矢量显示层 |
| `val/wm.wave` | 两个悬浮框的位置和拖动 |
| `val/wall.wave` | 桌面壁纸 |
| `val/rend.wave` | 三维投影、三角填充和特效 |
| `val/panel.wave` | 菜单、搜索、任务图标和启动器 |
| `val/bt.wave` | 蓝牙和无线接口 |
| `val/dfile.wave` | 桌面文件搜索 |
| `val/dset.wave` | 桌面设置与 `desk.cfg` |
| `val/desk.wave` | 桌面会话 |
| `val/dev.wave` | 设备清单 |
| `val/driver.wave` | Fate 自适应通用驱动 |
| `val/adapt.wave` | 未知设备自检测，生成并编译 Wave 驱动 |
| `val/store.wave` | Fate 存储调度与多轮优化 |
| `val/kernel.wave` | 决策、适应、模式，以及优化门禁 |
| `val/fs.wave` | 目录与文件。宿主走 VALVOL2，裸机走内核 syscall |
| `val/vfs.wave` | 裸机 VALVOL2：路径、日志、检查、时间戳 |
| `val/ksvc.wave` | 文件权限和路径策略 |
| `val/nsvc.wave` | 网络服务，多连接 TCP |
| `val/cpu.wave` | ACPI、本地 APIC 和处理器启动 |
| `val/psvc.wave` | Fate 时间片、信号和处理器选择 |
| `val/vol.wave` | 宿主 VALVOL2 卷 |
| `val/proc.wave` | 宿主 `fork` / `exec`，裸机隔离运行 Wave 文件 |
| `val/user.wave` | 账号库、会话身份和口令 |
| `val/login.wave` | 登录器：横幅、隐藏口令、失败延时、会话 |
| `val/why.wave` | Fate 决定的 i/e/r 记录 |
| `val/sess.wave` | 按用户保存和恢复 Fate 场 |
| `val/sha256.wave` | SHA-256 |
| `val/http.wave` | HTTP 客户端与服务 |
| `val/hw.wave` | 裸机 PCI、MMIO、端口和物理内存 |
| `val/net.wave` | Wave 写的 e1000、rtl8139、DHCP、ICMP、TCP |
| `val/wifi.wave` | RTL8180 无线控制器、扫描和开放网络关联 |
| `val/bt.wave` | PCI 与 USB 蓝牙扫描 |
| `val/usb.wave` | Wave 写的 xHCI、HID、大容量存储 |
| `val/audio.wave` | Wave 写的 AC97 提示音 |
| `val/disk.wave` | Wave 写的 AHCI、NVMe 扇区读写 |
| `val/svc.wave` | 启动后拉起 Wave 网络、USB、音频和附属磁盘 |
| `val/desk.wave` | Wave 桌面 |
| `val/shell.wave` | 命令行 |
| `bare/cpu.c` | IDT、PIC、PIT、PS/2 |
| `bare/irq.S` | 中断入口 |
| `bare/mmu.c` | 页分配与 4 GiB 以上 MMIO |
| `bare/smp.c` | 跳板安装和 INIT/SIPI |
| `bare/smp_tramp.S` | 应用处理器启动跳板 |
