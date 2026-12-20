# Val-OS 手册

Val OS 用 Wave 写在 `val/`。C 只保留 BIOS 引导、启动盘 VALVOL2 读写，以及 `syscall.hw` 的 PCI、MMIO、端口和物理字节搬运。网络、USB、提示音和附属磁盘由 Wave 驱动完成。编译器来自 wave-stage0。默认实施路线是改 Wave、`build.ps1` 出镜像、`check.ps1` 在 QEMU 虚拟机验证，全文在 [`ROUTE.md`](ROUTE.md)。

交互启动走 Fate 引导：唤醒、读记忆、探测硬件、初始化四池、探测 GPU，再跳到内核。宿主 Val 把文件和 Fate 记忆放进自己的卷 `out/val.vol`。硬件未变时走快速引导。登录用户是 `val` / `val`、`root` / `root`、`guest` / `guest`。登录成功后 shell 提示符是 `val-os#`。

裸机不经过 Linux。BIOS 引导扇区装入 stage2，stage2 设置 VBE、打开 A20、进入保护模式和长模式，内核提供 Wave 所需的 syscall 与桥接。时间戳是毫秒，频率是 1000。

串口会依次出现 `Val boot 16`、`Val stage2`、`VBE ready`、`Val boot 32`、`Val boot 64`，`IDT ready`，校准后的 TSC、PCI GPU、`HW sata/nvme/usb/net`，磁盘后端，设备清单 `DEV`，以及 `SVC wave`，然后进入 Val 登录。`hw` 列出每个设备。`drivers` 让 Fate 按这次清单再适应一次。内核优先用 ATA 读写启动盘后部的 VALVOL2 卷；没有 ATA 时改用 AHCI 或 NVMe。文件和 Fate 记忆在重启后保留。网络、USB、提示音和附属磁盘由 Wave 驱动完成。裸机入口是命令行登录和 shell，提示符 `val-os#`，`desktop` 进入 Wave 桌面。内核提供 IDT、时钟与键鼠 IRQ、USB HID 续传、页分配，并映射 4 GiB 以上的 PCI BAR。PS/2 字节只由 IRQ1/IRQ12 读取。登录密码不回显。VALVOL2 超级块记录 128 或 256 个容器。

| 文件 | 作用 |
|---|---|
| `val/val.wave` | 入口 |
| `val/boot.wave` | Fate 引导与持久记忆 |
| `val/kernel.wave` | 决策、适应、模式 |
| `val/gpu.wave` | GPU 探测 |
| `val/dev.wave` | 设备清单 |
| `val/driver.wave` | Fate 自适应通用驱动 |
| `val/store.wave` | Fate 存储调度与多轮优化 |
| `val/fs.wave` | 目录与文件。宿主走 VALVOL2，裸机走内核 syscall |
| `val/vol.wave` | 宿主 VALVOL2 卷 |
| `val/proc.wave` | 宿主 `fork` / `exec`，裸机嵌套运行 Wave 文件 |
| `val/user.wave` | 登录与 uid |
| `val/hw.wave` | 裸机 PCI、MMIO、端口和物理内存 |
| `val/net.wave` | Wave 写的 e1000、DHCP、ICMP |
| `val/usb.wave` | Wave 写的 xHCI、HID、大容量存储 |
| `val/audio.wave` | Wave 写的 AC97 提示音 |
| `val/disk.wave` | Wave 写的 AHCI、NVMe 扇区读写 |
| `val/svc.wave` | 启动后拉起 Wave 网络、USB、音频和附属磁盘 |
| `val/desk.wave` | Wave 桌面 |
| `val/shell.wave` | 命令行 |
| `bare/cpu.c` | IDT、PIC、PIT、PS/2 |
| `bare/irq.S` | 中断入口 |
| `bare/mmu.c` | 页分配与 4 GiB 以上 MMIO |
