# Wave 项目参考

Val OS 与 Wave Stage 0 是两个相互引用的仓库，但源码角色不同：

| 仓库 | 作用 | 参考入口 |
|---|---|---|
| `Rogue-Intelligence-INC/Valhalla/val-os` | Val OS 系统源码、镜像构建和 QEMU 回归 | 本目录 `val/`、`bare/`、`build.ps1` |
| `Rogue-Intelligence-INC/wave-stage0` | Wave 语言、编译器、运行时和语言侧门禁 | https://github.com/Rogue-Intelligence-INC/wave-stage0 |

本地默认编译器是相邻仓库 `../../wave-stage0/wave0.exe`。也可以显式指定：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\build.ps1 -WaveCompiler ..\..\wave-stage0\wave0.exe
```

## 不要混淆的目录

- `val-os/val/` 是 Val OS 的系统实现，是本次修改的主源码。
- `wave-stage0/val/` 是 Wave 语言侧的示例、对照和门禁，不是 Val OS 的主源码；不要整目录覆盖或当作操作系统入口。
- `wave-stage0` 的 README 中的“原始参考实现” (`Wave`、`wave-c`、`wave-bin`、`wave-asm`) 是语言历史参考，不属于本次 Val OS 镜像的运行时依赖。

## 原生模块约定

Val OS 的机器原生模块使用 Wave 的静态入口：

```text
wave0.exe val/<module>.wave --static --native-entry <module> -o out/<module>.wave
```

每个新增模块必须同时完成三处 registration：

1. `build.ps1` 的原生模块列表；
2. `bare/wave_native.wave` 的 `native_entry`、模块标记和 `embed_wave`；
3. 机器层需要的调用包装与状态/回调表。

仅在 Wave 中写 `use val/<module>` 不会把模块链接进裸机镜像。目标机器入口同样用 Wave 编写。构建需配套使用 wave-stage0 的 `system/machine.wave`、`system/x86.wave` 和 `system/elf_object.wave`。

## 验证边界

编译器提交号不能代表本地未提交修改。构建前应确认 `-WaveCompiler` 指向的实际可执行文件，并记录构建结果；QEMU 验证另行执行，不能由文档中的“当前验收点”替代真实测试。
