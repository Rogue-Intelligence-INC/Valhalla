# Val-OS 当前功能

Val OS 是用 Wave 编写的独立操作系统，在空白 QEMU 虚拟机里从 BIOS 引导到登录和 shell。它不是 Linux，也不依赖宿主用户态。系统源码里的条件返回写成 `? cond -> expr`。函数也可以写成 `fn name(params) ? cond -> expr`。原来的 `when cond { -> expr }` 仍然表示同一个返回。

默认验证路线见 [`ROUTE.md`](ROUTE.md)。在 `val-os` 目录执行 `.\build.ps1` 生成 `out/valos.img`，再执行 `.\check.ps1`。

## 分工

系统逻辑写在 `val/*.wave`。C 和汇编只保留机器包装：BIOS 引导、stage2、IDT 与 IRQ、端口和 MMIO、启动盘扇区、进程页表切换、应用处理器跳板、页表装入和 INIT/SIPI。

| 部分 | 文件 | 作用 |
|---|---|---|
| 入口与会话 | `val.wave` `init.wave` `login.wave` `shell.wave` | 引导后进入登录，注销后回到登录 |
| Fate 引导 | `boot.wave` `kernel.wave` `store.wave` `sess.wave` `why.wave` | 探测、四池、持久记忆、按用户恢复场，优化经门禁放行 |
| 处理器 | `cpu.wave` | 读 ACPI MADT，打开本地 APIC，启动应用处理器 |
| 设备 | `dev.wave` `iface.wave` `driver.wave` `adapt.wave` `hw.wave` | 扫端口、识别、绑定、未知设备生成本地驱动 |
| 框架 | `kernel.wave` `store.wave` `proc.wave` `psvc.wave` | Fate 决定池、放置、时间片和进程去向 |
| 服务 | `vfs.wave` `ksvc.wave` `nsvc.wave` `svc.wave` | 容器读写、权限、网络会话 |
| 驱动 | `net.wave` `wifi.wave` `bt.wave` `usb.wave` `disk.wave` `audio.wave` `http.wave` `gpu.wave` | e1000、rtl8139、RTL8180、蓝牙与无线接口、xHCI、AHCI、NVMe、AC97、HTTP、显示层 |
| 账号 | `user.wave` `sha256.wave` | 账号、家目录、组、加盐口令 |

## 启动

串口依次出现 `Val boot 16`、`Val stage2`、`VBE ready`、`Val boot 32`、`Val boot 64`、`IDT ready`、GPU、`HW sata/nvme/usb/net`、磁盘后端、`SVC wave`、`Val jump Wave`。

Wave 起来后，`cpu.wave` 启动处理器并打印 `CPU` 数量。随后扫端口并识别设备，打印 `PORT`、`ID known`、`OPT`、`LOC` 和 `DEV` 清单，然后进入 `Username:`。

内核优先用 ATA 读写启动盘后部的 VALVOL2。没有 ATA 时改用 AHCI 或 NVMe。三种根盘都能登录并跑通 `fsck`。

## 登录与账号

| 用户 | 口令 | 家目录 |
|---|---|---|
| `val` | `val` | `/home/val` |
| `root` | `root` | `/home/root` |
| `guest` | `guest` | `/home/guest` |

密码不回显。错误口令打印 `Invalid credentials`。登录空闲超时打印 `login timeout`。成功和失败写入 `/var/auth`。

账号在 `/etc/passwd`，格式为 `name:uid:salt:sha256`。每个账号使用自己的盐，改口令时换新盐。组在 `/etc/group`。`id` 打印 uid 和 gid，`groups` 打印组记录。`root` 可以用 `useradd` 和 `userdel`。登录成功后进入该用户的家目录，shell 提示符是 `val-os#`。`exit` 保存会话并回到登录。

`guest` 可以登录和查看。`useradd`、`passwd`、`halt`、`reboot`、`kill` 和非本人文件的删除会给出拒绝文字。

## 文件与存储

文件系统按数据库使用。容器记录带路径、数据、时间、属主、权限、重要性、访问、Tile 池和冷热介质。取用按名字查询这些记录，查询结果由 Fate 按当场和记录上的访问重组排序。点名的文档按原文返回，点名的格式按该格式的记录返回，这两类不改写内容。原设计写在 `archive/legacy/fs/fate_fs.wave`：文件由 Fate 管理，打开时学习访问，写入后可以迁到更合适的池。存储框架是四池：BlackHole、MeshBrain、MultiNova、BaseForce。池的大小和放置由 Fate 按当场决定。

`store.wave` 为容器记下命中、写入、关系、重要性、池和介质。四个池用同一套分数：空闲空间、当场 i/e/r、Fate 计数和已记录的访问。没有默认池。`organize` 按这套计算更新池和介质。`preserve` 保护容器。`rm` 先标记，`gc` 再回收。`store` 打印容器数、优化轮次、迁移和当前池。

小循环在每条命令后观察 Fate，提出存储放置，再经内核门禁核对。场值、卷上的 `/www.txt` 都成立才放行，并写下 `/out` 里的记忆。证据不足时回到上一轮存储和 Fate 场。大循环在启动和 `drivers`、`adapt` 时重配驱动。已经工作的绑定要保住，未知设备要落到本地驱动，网络要保持接通，才放行。门禁不成立时恢复上一份清单。`gate` 打印小循环和大循环是放行还是扣住。

路径缓冲按 192 字节工作。`search` 按窗口返回匹配记录。`cat` 按 4096 字节窗口读完整个文档。

启动只读容器元数据，打开时再装入字节。卷落在启动盘后部，ATA、AHCI、NVMe 都能作为根盘。容器、路径、extent 和日志由 `val/vfs.wave` 管理，机器包装只读写扇区。写入先记日志，启动时重放未完成的日志。`fsck` 检查容器、路径和数据位置，正常时打印 `fsck clean`。`stat` 打印大小、时间和 gid。

文件按名字搜索，`search` 和 `find` 打印匹配路径。`search /www.txt` 取回这一份文档的路径，`search .wave` 取回这一格式的记录。`ls` 说明文件由搜索取得。`cd`、`pwd`、`cat`、`mkdir`、`rm`、`cp`、`mv`、`echo` 走这些容器。`cd ..` 回到上一级。非空目录不能删除，`rm` 打印 `rm failed`。`>`、`<` 和 `|` 组合命令。重启后 `/persist.txt` 仍在。组权限按 gid 匹配，打开、删除、改名由 `ksvc.wave` 检查。

基本工具在 `/tools`，由 Wave 写成：`touch`、`head`、`tail`、`wc`、`grep`、`find`、`date`、`sleep`、`df`、`du`、`sort`、`uniq`、`cut`、`tr`、`tee`、`more`、`diff`、`basename`、`dirname`、`hexdump`。shell 按命令名运行对应的 Wave 文件。`cut` 取每行的起止列，`tr` 按两个字符集合替换。

容器数量跟卷一起长。起始表装满后，`vfs.wave` 从 extent 堆再划一段容器记录，并把这段记进容器图。存储表放在 MeshBrain，槽位随容器增加。

## 进程

进程由框架管。`proc.wave` 在运行前观察 Fate，按 i/e/r 把进程放进 Tile 池。`psvc.wave` 按当场给出时间片、目标核，并处理停止、继续和结束信号。机器包装只切换页表和保存寄存器。原设计里进程表进 MeshBrain，页表进 BlackHole，调度由 Fate 决定。

`run` 装入 Wave 文件，用户程序在 ring 3 执行。`runbg` 放到后台。`stop` 暂停，`bg` 继续，`fg` 收回前台，`wait` 收回结束的作业，`jobs` 列出 pid、状态、uid、池和核。shell 等待输入时，后台进程继续跑。`ps` 列出 pid、状态、uid 和 Fate 池。`send` 和 `recv` 走进程邮箱。`compile` 在系统内编译 Wave 文件。`core` 打印该进程记下的核。

进程记录随可用内存增长。`psvc.wave` 按 Fate 决定池、时间片和目标核。机器包装按这段记录切换该核的页表、系统调用栈和保存寄存器。单核或目标核不可用时，作业留在启动核。

## 网络

协议栈在 `nsvc.wave`。有 Intel e1000 时走这块官方网卡；没有 e1000 时自适应绑定通用网卡 rtl8139。启动后 DHCP，QEMU 用户网络下 `net` 打印地址、网关和掩码，地址为 `167772687`。DHCP 超时不再填入固定地址。`wifi` 扫描无线控制器。没有无线控制器时打印 `wifi no radio`。`wifi connect` 在 RTL8180 上扫描开放网络，完成认证和关联，再走 DHCP，成功后打印 `wifi connected` 和地址。`wifi connect 名称` 只连接这个网络。

`ping` 探测网关，`dns` 解析名字，`udp` 和 `tcp` 走传输层。`http` 取回页面，`httpd` 在 80 端口送出 `/www.txt`。TCP 可以同时保留多条连接。入站等待期间会回答 ARP。

用户程序用 `syscall.hw` 50–63 使用同一套协议：初始化、取地址、ping、DNS、UDP、TCP 连接、发送、接收、关闭、监听和接入。卷上的 `/gates/netid.wave` 是这条接口的示例。

多块 e1000 都进入清单。每块网卡各自完成 DHCP 并保留地址会话。`nics` 打印网卡数量。`net` 打印 Fate 选定的地址，并带上其余网卡已经取得的地址。

## 设备

启动时先扫端口，再识别设备。已知设备进入通用驱动或官方驱动接口，绑定后优化。未知设备自检测，生成、编译并运行本地 Wave 驱动。

`hw` 列出每个设备的位置、标识、类别、`drv`、`bind` 和 `gen`、`off`、`opt`、`loc`。已经工作的 e1000 保持 `bind 3 opt`。生成驱动在设备应答后显示 `drv 15 bind 3 loc`。`/adapt` 里的驱动源可以改。`drivers` 按当前源重新编译。新驱动只有设备应答后才替换旧二进制；编译失败或设备不应答时，旧驱动和 `bind 3 loc` 留着，门禁打印 `gate hold`。`adapt` 处理未知设备。

USB 走 xHCI，可枚举键盘、鼠标和大容量存储。`usb` 列出设备。`disk` 读取 NVMe 与 USB 扇区。AHCI 会统计就绪端口，NVMe 会统计控制器。启动时 Fate 识别启动盘之外的 ATA 从盘或第二块 AHCI 端口。`vol` 列出已识别的卷，其余卷以 `aux` 进入容器路径。`search` 和 `cat` 直接读 `/aux`。读完后 ATA 回到启动盘，`/persist.txt` 仍可读取。`audio` 播放 AC97 提示音。

`cards` 打印清单里厂商号不为 0 的显示适配器数量。默认 `-vga std` 时为 `1`。

## 处理器

`cpu.wave` 在 BIOS 区查找 RSDP，沿 RSDT 找到 MADT，记录已启用的处理器。本地 APIC 打开后，启动核的 LINT0 保持 ExtINT，时钟和键盘继续走 PIC。每个应用处理器经跳板进入长模式，装入自己的页表后等待作业。作业到来时，该核按进程记录执行。

`cpus` 打印在线处理器数量。单核为 `1`，QEMU `-smp 4` 为 `4`，串口同时出现 `CPU 4`。

## 桌面与其他命令

`desktop` 进入桌面会话。显示层从设备清单绑定显示适配器，读出帧缓冲、分辨率、行距、像素格式和 BAR。每帧先观察 Fate。显示层用当场的 i/e/r、图像的宽高和显示器的宽高算出这一帧的铺：列数跟屏幕宽高比走，行数跟图像形状走，格子宽高等于屏幕尺寸除以这些数目，最后一列和最后一行吃掉余数，整屏被铺满。光标移动时，重画范围对齐到这一帧的铺。两个悬浮框和启动器按透明度叠在壁纸上。

桌面只保留一个菜单、一个搜索和两个悬浮透明框。`panel.wave` 画 MENU、搜索条、APPS，以及打开后自动出现的方圆角任务图标。点 MENU 列出 SEARCH、NOTE、SET、WIFI、BT、APPS。点搜索条即可输入，回车后结果出现在左边框。右边框是记事本，设置和无线状态也画在这一框。`wm.wave` 管这两个框的位置和拖动。`dfile.wave` 按名字搜索，点一条结果就在左边框打开。`dset.wave` 改壁纸、玻璃、渲染、特效和对齐，并写到家目录的 `desk.cfg`。APPS 打开半透明启动器，底色是渐变，格子打开搜索、写作、画图、表格、记事、设置、无线、蓝牙和状态。写作打开文本并保存，没有写权限时打印 `desk deny`。画图在左边框记录笔迹。表格是 4 乘 4 格，回车保存到家目录的 `sheet.txt`。状态框显示运行秒数和无线数量。点中 `.wave` 结果后按 `r` 运行该文件。`desk.wave` 负责会话和键鼠。

点搜索条或按 `f` 开始查询，串口打印 `desk search`。点右边框或按 `n` 写记事，回车保存到家目录的 `note.txt`，串口打印 `desk note`。点 SET 或按 `s` 打开设置。退格删除，输入时 `q` 是文字，Esc 先收起菜单、启动器或输入。空闲时按 `q` 或 Esc 回到 `val-os#`。指针同时接收 PS/2 和 USB 鼠标。USB 鼠标报告由 `usb.wave` 读取并移动指针。`gpu` 打印计算后端和显示层记下的适配器数量，并在裸机上自检矢量映射和三角填充，通过时打印 `layer ok` 和 `rend ok`。

浏览器在 `val/web.wave`，住在桌面右窗模式 9：shell 的 `web [主机] [路径] [端口]`、桌面里的 `b` 键或 APPS 的 WEB 格都能打开；取页走现有 TCP 栈，去掉响应头和标签后按行渲染，`j`/`k` 滚动、空格翻页、`r` 重取、`q` 关闭。详细行为和缺失组件（DOM、CSS、图片、链接跟踪、TLS 等）见 [`WEB.md`](WEB.md)。

`bt` 扫描 PCI 蓝牙控制器和 USB 无线类。没有蓝牙控制器时打印 `bt no radio`。有 USB 蓝牙控制器时发送 HCI 复位，并读取本地地址。`wifi` 扫描无线控制器。没有无线控制器时打印 `wifi no radio`。桌面的 WIFI 和 BT 把这两个数量画在右边框。

`uname` 打印 `Val-OS Wave x86_64`。`whoami`、`pid`、`time`、`free`、`top`、`fate`、`mode`、`gpu`、`store`、`boot`、`probe`、`why`、`gate`、`clear` 查看当前状态。`why` 打印当时的 Fate i/e/r。`halt` 和 `reboot` 只给 root。

故障时内核写 `/var/crash`。还没有故障时，`cat /var/crash` 读到 `no crash`。长时间没有系统调用时，串口给出 `WATCHDOG`。

## 检查覆盖

`check.ps1` 覆盖这些路径：

- `val` 会话：家目录、文件、权限、编译、运行、网络、HTTP、作业、重定向、管道、桌面返回、注销后再登录
- 容器表超过起始长度后，`/grow` 下的文件仍可读写，`fsck` 保持干净
- 重启后的持久文件，包括增长后的容器
- `root` 的家目录、`useradd`、`userdel`、`passwd`
- `guest` 的拒绝文字
- AHCI 和 NVMe 根盘上的登录与 `fsck`
- `-smp 4` 与两块 e1000：`CPU 4`、`cpus` 为 `4`、`nics` 为 `2`、`cards` 为 `1`，`net` 得到 DHCP 地址，`net` 读到第二块网卡地址，`jobs` 打印作业核，并且后台作业能跑完 `spin done`
- 启动后 `vol` 与 `cat /aux/www.txt`，长路径和超过 4096 字节的文件，桌面文件窗与记事本

## 当前边界

- 多核时，`psvc` 记下的目标核执行该作业。目标核正忙时，作业留在启动核。
- `/aux` 接入第二块卷，可以读取和写入。写入后 `fsck` 检查该卷，启动盘上的文件保持原样。
- 桌面层绑定已经应答的显示适配器。有 VBE 时走软件 GL 呈现；没有 VBE 而 BAR 可写时，由这一层直接写帧缓冲。窗口按透明度叠在底色上。串口同时回显搜索结果和保存结果，检查走串口。
- 默认 QEMU 没有无线控制器，`wifi` 和 `wifi connect` 打印 `wifi no radio`。RTL8180 接入后走开放网络关联。没有蓝牙控制器时 `bt` 打印 `bt no radio`。
- 容器表和存储槽随卷与 MeshBrain 增长。空闲 extent 超过超级块里的 48 项后写入溢出扇区。进程页从可用内存划出，页表切换仍由机器包装完成。
- 设备清单最多 96 项，PCI 扫描覆盖总线 0 到 255。网络服务从这份清单的物理副本取网卡。
