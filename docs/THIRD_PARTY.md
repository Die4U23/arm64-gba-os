# 第三方组件

Day 1 使用 mGBA 0.10.5 与 dr_wav。以下记录与本仓库实际复用的版本、文件和构建选项对应。

## dr_wav 0.14.7

从 `mackron/dr_libs` 的提交 `dfbebc36e7a17a0f9511798c1bd77d96f0e74413` 原样取用 `dr_wav.h`，存于 `third_party/dr_libs/dr_wav.h`。版本号取自头文件的三个 `DRWAV_VERSION_*` 宏。许可证选择及全文保留在文件内（public domain 或 MIT-0）。Day 1 仅锁定源码。[上游固定版本](https://github.com/mackron/dr_libs/blob/dfbebc36e7a17a0f9511798c1bd77d96f0e74413/dr_wav.h)

## mGBA 0.10.5

来源为 `https://github.com/mgba-emu/mgba.git`，tag `0.10.5` 对应提交 `26b7884bc25a5933960f3cdcd98bac1ae14d42e2`。[固定版本源码树](https://github.com/mgba-emu/mgba/tree/26b7884bc25a5933960f3cdcd98bac1ae14d42e2)

复用文件保存在 `third_party/mgba/`，保留上游相对路径。共 159 个文件，含 63 个 C 翻译单元、它们所需的头文件、上游 LICENSE 和随附的 blip_buf、inih 许可。复用范围涵盖 ARM 解释器、GBA 核心与渲染、状态序列化、内部 BIOS、共用的 GB 声音模块、内存文件和工具函数。下述 `src/gba/bios.c` 有一处本地修正，其余文件原样保留。完整清单可用下列命令从本目录树读取。

```bash
(cd third_party/mgba && find . -type f | LC_ALL=C sort)
```

本项目的裁剪与编译选项在 `tools/mgba.mk`。原生和交叉构建使用同一组翻译单元以及 `M_CORE_GBA`、`MINIMAL_CORE=2`、`DISABLE_THREADING` 和 32 位像素格式。可选前端 Qt/SDL 以及 zlib、PNG、SQLite、ELF、调试器均关闭。宿主探针和构建脚本由本项目编写。

## Day 3–4 裸机接入

- mGBA 的 63 个翻译单元使用 `-ffreestanding -O3 -nostdinc`，头文件来自 mGBA、本项目 `kernel/lib/include/` 和 GCC 内建声明。整个归档静态链接进内核，链接器保留 `.init_array`，内核启动时运行其中的日志类别注册函数。宿主探针仍使用原生工具链。
- `app/gba/mgba_port.c` 用 `VFileFromConstMemory` 把 packfs 中的 ROM 交给 mGBA，选用内置 HLE BIOS，关闭游戏音效，按帧把软件渲染缓冲转为 GPU 的 RGB 通道顺序并复制为 2×2 像素。未压缩状态接口沿用上游 `stateSize`、`saveState` 和 `loadState`。本版本状态结构为 397,312 字节，资源盘预留 524,288 字节。
- `app/audio/bgm_player.c` 单独编译 `DR_WAV_IMPLEMENTATION`，设置 `DR_WAV_NO_STDIO` 和 `DR_WAV_NO_CONVERSION_API`。播放器从内存读取 48 kHz、16 位双声道 PCM，在曲末回到首帧。两首曲目由项目的 `tools/gen_bgm.py` 合成。

本次接口和构建适配均在项目侧完成，沿用上面记录的两个上游提交。

## Javreak-Out 游戏结束后的 BIOS 软复位

在 0.10.5 的 `third_party/mgba/src/gba/bios.c` 中，`_SoftReset` 切换到系统模式后将模拟的 ARM 通用寄存器 r0–r12 清零，随后按原逻辑选择 ROM 或 EWRAM 入口。这项修改复现上游 HLE BIOS 在 SWI 0x00 返回前的寄存器状态。课程 ROM 在 Game Over 时按 A 或 B 调用软复位，原版本会在游戏重新初始化后持续白屏。[mGBA 上游 SoftReset 汇编实现](https://github.com/mgba-emu/mgba/blob/f9851e6b752f1f792b98eb8c427bae070dee42ac/src/gba/hle-bios.s) · [游戏的 gameover 实现](https://github.com/Sherlono/Javreak-Out/blob/3b168d7f20eb950c1c74d3bbb9b4ffa6e5bcebc8/include/jv_game.h)
