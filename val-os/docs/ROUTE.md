# Val-OS 默认实施路线

Val OS 用 Wave 编写，在空白 QEMU 虚拟机里验证。它不是 Linux。

## 分工

- `val/*.wave` 写系统：引导、登录、shell、桌面、文件、网络、USB、音频、附属磁盘。
- C/汇编只留机器层：BIOS 引导、stage2、IDT/IRQ、端口与 MMIO、启动盘 VALVOL2。
- 不把 Python、Linux 用户态或宿主进程模型写进 Val OS。

## 每次改动

1. 先判断问题属于 Wave 策略还是机器接口。策略改 `val/`，端口/IRQ/DMA 改 `bare/`。
2. 在 `val-os` 目录执行 `.\build.ps1`，生成 `out/valos.img`。
3. 执行 `.\check.ps1`。它会在 QEMU 里走完启动、登录、shell、网络、运行 Wave 文件和桌面返回。
4. 串口必须出现 `IDT ready`、`Val jump Wave`、`Username:`、`val-os#`，且全程没有 `EXC`。
5. 登录用户 `val` / `val`。密码不回显。
6. 需要交互时，用 README 里的 QEMU 命令打开同一张镜像。

## 通过标准

- 启动链：`Val boot 16` → `stage2` → `VBE ready` → `IDT ready` → `Disk ata` → `SVC wave` → `Val jump Wave` → `Val-OS Login`
- shell：`uname`、`ls`、`dns`、`run /hello.wave`
- 网络：`net` 得到 DHCP 地址，`ping` 网关
- 桌面：`desktop` 后 `q` 回到 `val-os#`

## 不做的事

- 不把 Val OS 改回 Linux 发行版或旧 v5 实验镜像。
- 不在未要求时提交或推送。
- 不把 `archive/legacy/` 当现行系统。
