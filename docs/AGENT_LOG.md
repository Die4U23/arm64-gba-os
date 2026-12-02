# Agent 工作记录

## 2026-12-02 · Day 1 环境探针

已阅读 `AGENTS.md` 和 `docs/PRD.md`。在 WSL 2 Ubuntu 24.04.5 LTS 中执行 GCC/QEMU 版本、`-M virt -device help`、`-audiodev help` 探针，并用 `dpkg-query -W` 和 `apt-cache policy` 核对软件包状态。ARM QEMU 和 AArch64 交叉编译器均未安装，任务 1 硬门禁未通过。原始输出及修复命令见 [环境记录](ENV.md)。

执行停在环境探针。仓库脚手架、门禁 A 的 QEMU 启动和门禁 B 的 mGBA 验证均未执行。门禁 A 没有串口记录或 QEMU 退出码，门禁 B 没有存档一致性结果或符号统计。

## 2026-12-02 · 授权安装后重跑 Day 1

1. 在 WSL 管理员上下文完成指定的 `apt update` 和 `apt install`，再以 `oslab` 运行全部环境探针。GCC 13.3.0、QEMU 8.2.2、四个目标设备及 `pa`、`pipewire`、`sdl`、`wav` 均已枚举。WSLg 的 PulseServer 存在，Unix socket 连接成功。详见 [安装后的原始输出](ENV.md)。
2. 建立了 kernel、app、third_party、tools、scripts、docs 和素材目录。检查时 `assets/roms/` 没有 GBA 文件。按约定进入无 ROM 分支。
3. 实现 AArch64 启动入口、链接脚本、PL011、轻量格式化输出、Modern VirtIO MMIO 枚举与 PSCI 关机，运行 `scripts/probe_boot.sh`，门禁 A 通过。ELF 入口为 `0x40200000`，使用题定 ELF 启动方式时入口寄存器 `x0=0`。串口原文如下。

```text
kernboy Day 1 | AArch64 virt MMIO probe
dtb_addr=0x0 (entry x0)
slot=28 base=0xa003800 Version=2 DeviceID=25 (sound) VendorID=0x554d4551
slot=29 base=0xa003a00 Version=2 DeviceID=18 (keyboard) VendorID=0x554d4551
slot=30 base=0xa003c00 Version=2 DeviceID=16 (gpu) VendorID=0x554d4551
slot=31 base=0xa003e00 Version=2 DeviceID=2 (blk) VendorID=0x554d4551
probe_complete devices=4; PSCI SYSTEM_OFF
```

QEMU 退出码为 0。包含 QEMU stderr 的完整输出在 `build/probe_boot.log`。WAV 输出后端对录音输入通道 `virtio-sound.in` 打印提示，此次只核验设备枚举。

## 2026-12-02 · mGBA 构建与门禁 B

执行 `JOBS=10 scripts/build_mgba.sh`，原生 x86-64 宿主探针编译、链接成功。动态依赖仅有 `libc.so.6` 和 `libm.so.6`。指定 ROM 的位置为 `assets/roms/Javreak-Out.gba`。运行 `./build/host_mgba_probe assets/roms/Javreak-Out.gba` 得到文件不存在的诊断，退出码 1。已完成无 ROM 分支；第 300 帧 PPM、按键响应、内置 BIOS 实际运行与 60 帧存档重放本次均未执行。探针源码使用可见 RGB 像素差异和完整帧字节相等作比较，不产生帧哈希。

AArch64 编译器使用 `-ffreestanding -O3` 生成了包含 63 个成员的 `build/libmgba_gba.a`。先用 `aarch64-linux-gnu-ld -r --whole-archive` 合并成员，再用 `aarch64-linux-gnu-nm -u -P` 枚举、排序和去重。合并后的目标由 `file` 识别为 ARM aarch64 relocatable。完整符号清单为 `build/mgba_undefined_syms.txt`，共 **55** 个。下表覆盖整个归档，包括可选文件 I/O 和配置路径；最终保留的调用路径决定哪些接口要由内核实现，哪些可在移植层裁剪。

| 接口类别 | 数量 | 符号 |
| --- | ---: | --- |
| 堆与字节内存 | 8 | `calloc`、`free`、`malloc`、`realloc`、`memcmp`、`memcpy`、`memmove`、`memset` |
| 字符串、数值解析与字符分类 | 13 | `__ctype_b_loc`、`strcasecmp`、`strchr`、`strcmp`、`strcpy`、`strdup`、`strlen`、`strncmp`、`strncpy`、`strrchr`、`strtof`、`strtol`、`strtoul` |
| 格式化与标准流 | 10 | `__isoc99_sscanf`、`fclose`、`fgets`、`fopen`、`printf`、`snprintf`、`sprintf`、`stdout`、`vfprintf`、`vsnprintf` |
| 文件描述符与内存映射 | 11 | `close`、`fstat`、`fsync`、`ftruncate`、`lseek`、`mmap`、`msync`、`munmap`、`open`、`read`、`write` |
| 时间与区域设置 | 6 | `freelocale`、`localtime_r`、`mktime`、`newlocale`、`time`、`uselocale` |
| 整数与浮点数学 | 5 | `abs`、`cosf`、`div`、`exp2f`、`sinf` |
| 终止与错误状态 | 2 | `__errno_location`、`abort` |

Gate A 的四设备枚举已通过，Gate B 的宿主构建与裸机符号检查已通过。完整的游戏运行与重放验收待放入 ROM。

## 2026-12-02 · Day 2（计划日期 12 月 3 日）

**门禁 B 的 ROM 检查。** 本次检查 `assets/roms/Javreak-Out.gba` 仍缺失。依指令继续 Day 2，ROM 摘要、300 帧图像、按键响应和 60 帧存档重放均待实测。

**实现。** 内核从 FDT 获取 bootargs、VirtIO MMIO 基址与 SPI 中断号。以 ELF 启动时，本次全部测试的 `x0=0`，通过 `0x40000000` 的有效 FDT 启动。EL1 异常向量、GICv2、单调时钟、恒等映射、物理页与堆分配器支撑内核测试。显示、输入、块、声音四个驱动共用 Modern MMIO 特性协商和 split virtqueue。内核与宿主镜像生成工具读写同一扁平目录格式，保存区独立于只读资源区。

**运行方法。** 在 WSL 的项目根目录执行 `./scripts/test.sh --all`，或用 `./scripts/test.sh --case T05` 单跑（键盘编号为 `KBD`）。每项启动独立的 ARM QEMU，传入 `-append "mode=test case=…"`；客体断言、QEMU 退出码和对应宿主观测均须通过。串口及设备输出位于 `build/tests/<编号>/`。最终全量运行退出码为 0，[汇总文件](../build/test_summary.log) 内容如下。

```text
CASE  STATUS  ELAPSED
T01   PASS    0.29s
T02   PASS    0.23s
T05   PASS    0.78s
T06   PASS    0.24s
T07   PASS    2.69s
KBD   PASS    0.23s
6/6 PASS
```

| 编号 | 实测结果 |
| --- | --- |
| T01 | 已映射内存写入并读回成功。在 `0x80000000` 触发预期的 EL1 翻译异常，`ESR=0x96000005`，跳至恢复指令后完成测试。 |
| T02 | 独立的 4096 字节测试池分配 16 块 224 字节后返回 NULL。此时全局堆仍可分配、写入，释放池内分配后可重新申请 2048 字节。覆盖数据独立、扩容保值与溢出边界。 |
| T05 | QMP 两次抓取 480×320 PPM。宿主校验矩形内外的 RGB：第一帧红、绿、蓝，第二帧中间矩形变黄。可在 `build/tests/T05/frame{1,2}.ppm` 复查。 |
| T06 | 从资源目录按名读取跨扇区的 700 字节文件并核对每个字节。最后一扇区写入/读回成功，超界读写被拒绝。关机后宿主独立检查资源、末扇区及其邻居的内容。 |
| T07 | 客体两次成功执行 PREPARE、START、STOP。真实 WAV 输出为 48 kHz、双声道 S16，两个有效片段各 1.000 s，间隔 0.150 s。两段均测得左 439.99 Hz、右 879.99 Hz，左右 RMS 均为 6361。录音和分析见 `build/tests/T07/output.wav` 与 `audio-check.txt`。 |
| KBD | QMP 分开发送左键按下和松开，GIC IRQ 77 分发到输入驱动；串口依次记录 `key=105 down`、`key=105 up`，位图与事件队列一致。 |

**实现时的校正。** 首轮 T02 耗尽了全局堆，最终版本改用独立测试池并额外检查全局堆仍可分配。音频 TX 按本机协议头 `/usr/include/linux/virtio_snd.h` 和 PRD 使用 4 字节请求头、PCM 数据、8 字节完成状态；QEMU WAV 后端显式指定 48 kHz。Day 2 显示驱动使用任务指定的 `B8G8R8X8`，各颜色通道由截图实测。另已复验 Day 1 的 `scripts/probe_boot.sh`，四个 Version 2 设备及 PSCI 退出码 0 均符合原门禁。

## 2026-12-02 · Day 3–4（计划日期 12 月 4–5 日）

**本次验收**　用包含完整 mGBA 和 BGM 模块的最终内核运行 `./scripts/test.sh --all`。八项通过。指定 ROM 路径 `assets/roms/Javreak-Out.gba` 为空，宿主 ROM 探针、T08、T09 均待补测。汇总中的 BLOCKED 表示未启动对应游戏客体，测试入口在仅有阻塞项时返回 2。

```text
CASE  STATUS   ELAPSED
T01   PASS     0.29s
T02   PASS     0.24s
T03   PASS     0.36s
T04   PASS     0.24s
T05   PASS     0.87s
T06   PASS     0.24s
T07   PASS     2.69s
T08   BLOCKED  0.01s
T09   BLOCKED  0.01s
KBD   PASS     0.25s
8/10 PASS, 0 FAIL, 2 BLOCKED
```

**调度和同步**　ARM Generic Timer 以 1 ms 为 tick，普通优先级的就绪线程每 5 个 tick 轮转。就绪的高优先级线程可以在信号量唤醒或 IRQ 返回时接管 CPU。异常帧同时保存通用寄存器、ELR/SPSR、完整 SIMD 寄存器及 FPCR/FPSR。为避免 mGBA 分配大 ROM 缓冲时阻塞音频，48 MiB 内核堆仅在修改分配元数据时屏蔽 IRQ，大块复制和清零保持可抢占。

```text
T03 normal-A=13119493 normal-B=11887017 timer_ticks=115 switches=33 high_wake_us=135 immediate=1 timer_wake=1 simd=1
T04 records=1024 bytes=4096 read_wait=8 write_wait=7 read_wrap=110 write_wrap=110 eof=1 ordered=1 locked_transfers=2048
```

T03 的两个普通线程均在不主动让出 CPU 时取得进展；即时唤醒和定时 IRQ 唤醒均通过。T04 的 37 字节缓冲传输了 1,024 条四字节记录，序号、EOF、空满阻塞及互斥计数均通过。串口原迹分别在 [T03](../build/tests/T03/serial.log) 和 [T04](../build/tests/T04/serial.log)。

**裸机依赖**　执行 `make -j12 build/kernel.elf` 以及 `make -f tools/mgba.mk -j12 build/host_mgba_probe build/mgba_undefined_syms.txt`。核对了 Day 1 的全部 55 个外部符号及本次归档实际引用的 54 个外部符号，内核均有定义。差异来自自有头文件下的字符分类、扫描和标准输出调用。编译依赖未引用目标 glibc 头文件。`aarch64-linux-gnu-nm -u build/kernel.elf` 输出为空，`aarch64-linux-gnu-readelf -d build/kernel.elf` 显示没有动态段。集成细节见 [第三方台账](THIRD_PARTY.md)。

**游戏和音乐**　`tools/gen_bgm.py` 生成两首不同的 48 kHz 双声道 S16 曲目，时长分别为 3.84 s 和 3.20 s。镜像目标 `make build/disk.img` 收录 ROM、两首 WAV 和 1,024 扇区存档槽。GBA 线程逐帧采样键盘并显示 480×320 画面。独立高优先级 BGM 线程预填六个 480 帧周期，阻塞等待 TX 完成 IRQ，再回收并补充。最低水位以设备仍持有的 PCM 帧数计。运行游戏时串口输入 `?` 可读取当前帧数、切换、最低水位、欠载及每线程计数。扩展接口见 `app/gba/gba.h` 和 `app/audio/bgm.h`。

**运行入口与剩余证据**　ROM 就位后，`./scripts/test.sh --case T08` 或 `--case T09` 先运行宿主探针并生成资源盘，随后在 QEMU 中分别进行同一球局的分支输入测试和 120 s 游戏加 BGM 测试。截图、串口、T09 的 `out.wav` 与分析位于 `build/tests/<编号>/`。交互试玩入口为 `make run`。本次没有游戏截图、T09 录音、帧率、水位或欠载实测值。T07 单独验证了声卡的两段 1 s 测试音，不能据此判定游戏与音乐并发通过。

## 2026-12-02 · Day 3–4 ROM 补验

接续验收时，约定目录中只有说明文件。从该说明锁定的课程提交取回 337,268 字节的 `Javreak-Out.gba`。宿主探针使用内置 HLE BIOS，第 300 帧导出了非单色 PPM。以同一帧的空输入为对照，Start、Left、Right 分别使 30,032、528、528 个 RGB 像素发生变化。未压缩状态大小为 397,312 字节。重放相同 60 帧输入后，最终帧缓冲的 153,600 字节完全一致。[宿主原始输出](../build/host_probe.log)

真实 ROM 的铺砖动画仍会在开始后 120 帧接管输入。宿主与客体改为按 Start 两帧、松开 420 帧，等待球局就绪后发球。单跑 `./scripts/test.sh --case T08` 通过。同一初始存档中挡板中心为 120，左/右按住后分别为 106/134，松键边沿显示 104/136，此后两段各八帧位置相同。截图同时验证了上方球场继续变化。[T08 截图与日志](../build/tests/T08/)

最初的 T09 定时盲按在真实球局耗尽生命，屏幕停在白色，测试按预期报错。随后改为根据 QMP 截图追踪球和挡板，并检查球的反弹和开局砖块消失。为减小宿主定时唤醒抖动造成的帧率损失，游戏时钟在短延迟后沿用原定的下一帧期限。白屏和最终并发成绩以下面的完整 120 秒复测为准。

宿主独立重现了 Game Over 后的 HLE 软复位故障。修正 SWI 00 对 ARM 寄存器的初始化后，ROM 可自行返回标题并再次发球。画面冻结检查也改为考察整个连续区间，避免隔五秒各取一帧时恰好都错过移动的球。[宿主复位实测](../build/host-loss/replay_loss.log) · [mGBA 修改记录](THIRD_PARTY.md)

进入 Day 5 前，单跑 `./scripts/test.sh --case T09` 通过。单核客体运行 120.010 s，显示 7,032 帧（58.60 FPS），上下文切换增加 34,235 次，最低水位 1,440 个双声道 PCM 帧，欠载 0 次。QMP 从实际画面观测到 49 次接球、28 块开局砖消失。录音中连续 120.006 s 与首曲的双声道参考循环匹配，最低相关系数 1.000。[阶段一原始门禁日志](../build/stage1-live.log)

## 2026-12-02 · Day 5（计划日期 12 月 6 日）

**存档与输入。** 游戏线程在帧边界消费 F5/F9。packfs 固定可写槽独立于只读的 ROM 和 WAV。32 字节存档头记录 magic、版本、头长、真实 ROM 长度及 CRC32、状态长度与状态 CRC32。保存前核验完整空间；读取时先验证头部、长度、ROM 与载荷校验，再恢复游戏。当前 mGBA 状态为 397,312 字节。存读档的屏幕和串口提示由同一条消息产生。

**音乐。** P 暂停时继续向设备提交静音，不推进解码位置。N 使新曲目从首样本开始播放，音量通过定点乘法按 10 个百分点调节。录音校验器按 QMP 控制序列重建两声道的预期样本，检查各控制边界、波形与幅度。命令示例为 `python3 tools/verify_audio.py build/tests/T14/controls/out.wav --controls build/tests/T14/controls/qmp-keys.txt`。

**全量实测。** WSL Ubuntu 单核 AArch64 QEMU。运行 `./scripts/test.sh --all`，进程退出码 0。[汇总](../build/test_summary.log) · [完整运行输出](../build/day5-all.log)

```text
CASE  STATUS   ELAPSED
T01   PASS     0.21s
T02   PASS     0.23s
T03   PASS     0.38s
T04   PASS     0.21s
T05   PASS     0.92s
T06   PASS     0.26s
T07   PASS     2.72s
T08   PASS     14.70s
T09   PASS     125.15s
T10   PASS     19.49s
T11   PASS     26.68s
T12   PASS     30.48s
T14   PASS     15.80s
KBD   PASS     0.26s
14/14 PASS, 0 FAIL, 0 BLOCKED
```

| 用例 | 最终全量运行的观测 |
| --- | --- |
| T09 | 连续 120.005 s 显示 6,941 帧，平均 57.84 FPS，切换增量 33,079。最低水位 1,440 个双声道 PCM 帧（30 ms），欠载 0。截图跟踪到 44 次接球、28 个开局砖位被清除。双声道录音连续 120.002 s 与 3.840 s 的 bgm1 循环匹配，最低相关系数 1.000。[串口](../build/tests/T09/serial.log) · [音频验证](../build/tests/T09/audio-check.txt) |
| T10 | 两个独立 QEMU 进程使用同一块盘。重启按 F9 后重放左右和松键输入，+48、+56、+64、+80 帧的完整 480×320 RGB 画面与第一轮逐字节相同。跨 F9 的 7.160 s 录音连续匹配同一曲目相位，最低相关系数 1.000。[恢复与检查点](../build/tests/T10/restore/) |
| T11 | 空槽与损坏载荷分别显示 `Save slot empty` 和 `Save checksum mismatch`。串口与截图都检查了提示；两种失败后继续操作的四个检查点均与未受干扰的游戏一致。[用例证据](../build/tests/T11/) |
| T12 | 在可读的有效旧档上，按 PRD 把本次 F5 写入预算从 524,288 降到 397,343 字节，比完整记录少一字节。内核报告空间不足，块写入增量为 0。全槽 524,288 字节及整盘字节均与操作前相同，同一盘重启后 F9 的四个检查点重现旧球局。分别省略 ROM、第一首或第二首音乐时，屏幕和串口明确显示对应文件名。[预算与写入计数](../build/tests/T12/budget/serial.log) · [重启画面](../build/tests/T12/restart/) |
| T14 | 41 次 QMP 控制，11.004 s 双声道录音与按键序列重建的参考 PCM 逐样本相同。首曲暂停和恢复时读取位置都是 24,480；在暂停中切换后第二首从样本 0 开始。暂停及 0% 音量区间均为静音，100% 恢复原幅度。两曲常驻后的堆占用前后均为 35,816,736 字节，最低水位 1,440，欠载 0。暂停、静音和连续操作后的截图分别观察到左移、右移、左移。[样本与幅度](../build/tests/T14/controls/audio-check.txt) · [屏幕反馈与挡板位置](../build/tests/T14/controls/input-check.txt) |

**额外摘要留证。** 用户已在授权表单中同意记录 ROM 及 T12 存档的 SHA-256，但终端 Hook 复试仍报告 `HASH_NOT_AUTHORIZED`。本次已完成磁盘原始字节比较；ROM 摘要和 T12 前后摘要未生成。资源目录记录了 ROM 的固定来源和实测长度。

## Day 6 · F2 压测与功能冻结（计划 12 月 7 日，实际验证 2026-12-02）

**调度与统计。** 游戏启动时登记普通优先级的 `cpu_stress` 并立即挂起。F2 在游戏帧边界处理物理按下事件。启用后线程每批执行 64 轮相互依赖的整数移位和异或，持续就绪，靠定时器抢占和其他普通线程轮转。再次按 F2 将它从可运行集合移出。`?` 串口查询、周期采样及两次模式转换都输出 `E2STAT`、`E2THREAD`。窗口覆盖实际提交的游戏帧、调度次数、各线程 tick、设备队列最低待播 PCM 帧和欠载增量。单调累计的 `stress_iters` 在关闭后保持峰值，窗口 `iterations` 回到零。[计算和统计](../app/stress/cpu_stress.c) · [按键入口](../app/input/hotkey.c)

**回归中发现的终局输入。** `./scripts/test.sh --case T13` 的首轮单项通过。首次全量为 14/15，退出码 1。T09 在 96.9 秒报告球场连续 10 秒无变化。同期内核持续显示新帧，音频欠载 0；留存截图显示生命为 0，停在 `GAME OVER`。宿主对同一 ROM 验证，等待 850 帧仍留在终局，按 A 三帧触发软复位后可用 Start 重开。修正 QMP 自动玩家识别终局、按 A，再于标题按 Start；原有连续画面、挡板方向、接球、消砖和音轨断言均保留。[首次失败汇总](../build/day6-first-all/test_summary.log) · [终局截图](../build/day6-first-all/T09/live-19-before.ppm) · [现场串口](../build/day6-first-all/T09/serial.log)

**交互与构建。** `./scripts/run.sh` 用真实 VirtIO 声卡打开候选输出后端，按 pa、pipewire、sdl 的顺序选择。在本机 WSLg 终端实际启动 GTK 窗口并选择 pa，来自内置 BIOS 的 337,268 字节 ROM 进入实时循环，首次采样为 5.008 秒显示 300 帧、欠载 0。WAV 检查和图形启动已分别完成，实体扬声器听感留待现场确认。最终构建的 `aarch64-linux-gnu-nm -u build/kernel.elf` 无输出。[演示入口](../scripts/run.sh) · [GTK 与 PA 启动日志](../build/day6-demo.log)


**最终全量回归。** 修正后从头执行 `./scripts/test.sh --all`，进程退出码为 0。下列为同一轮的汇总、游戏输入观测及录音分析。[全量摘要](../build/test_summary.log) · [宿主输出](../build/day6-all.log)

```text
CASE  STATUS   ELAPSED
T01   PASS     0.29s
T02   PASS     0.27s
T03   PASS     0.40s
T04   PASS     0.25s
T05   PASS     0.89s
T06   PASS     0.28s
T07   PASS     2.84s
T08   PASS     12.15s
T09   PASS     125.15s
T10   PASS     17.32s
T11   PASS     27.64s
T12   PASS     31.01s
T13   PASS     159.25s
T14   PASS     14.77s
KBD   PASS     0.23s
15/15 PASS, 0 FAIL, 0 BLOCKED
```

```text
T09 observed paddle responses: {'left': 467, 'right': 462}; catches=48, opening bricks removed=25, board transitions=2
T09 120.003s, mean 58.82 FPS, switches=34723, min_audio_frames=1440, underrun delta=0
BGM S16 stereo 48000 Hz, verified 120.008s, reference loop=3.840s, minimum correlation=1.000
```

**T13 压测对比。** 客体同一次启动按真实 F2 开启、关闭压测，分别统计普通、压测、恢复三个窗口。每线程的 switches 占比按调度次数计算，tick 占比按定时器归属计算。水位以双声道 PCM 帧计，每 48 帧折合 1 ms。[对比原件](../build/tests/T13/comparison.txt) · [客体串口](../build/tests/T13/serial.log) · [完整 WAV](../build/tests/T13/out.wav)

```text
phase seconds frames FPS switches switches/s minimum_frames minimum_ms underruns iterations
baseline 30.577 1811 59.23 9060 296.30 1440 30.00 0 0
stress 120.892 7015 58.03 35263 291.69 1440 30.00 0 36357452544
recovery 3.305 198 59.91 1002 303.18 1920 40.00 0 0
phase thread switches switch_share_pct ticks tick_share_pct
baseline boot 0 0.00 0 0.00
baseline idle 2997 33.08 11763 51.96
baseline gba 3281 36.21 10840 47.88
baseline bgm 2782 30.71 37 0.16
baseline stress 0 0.00 0 0.00
stress boot 0 0.00 0 0.00
stress idle 0 0.00 0 0.00
stress gba 10651 30.20 32469 34.75
stress bgm 11084 31.43 112 0.12
stress stress 13528 38.36 60854 65.13
recovery boot 0 0.00 0 0.00
recovery idle 350 34.93 1483 59.37
recovery gba 348 34.73 1008 40.35
recovery bgm 304 30.34 7 0.28
recovery stress 0 0.00 0 0.00
baseline screenshots=7 left_responses=113 right_responses=105 catches=15
stress screenshots=25 left_responses=358 right_responses=354 catches=38
recovery screenshots=1 left_responses=15 right_responses=18 catches=1
BGM S16 stereo 48000 Hz, verified 154.773s, reference loop=3.840s, minimum correlation=1.000
```

最终 T13 的真实球局也进入了终局。QMP 在第 69.838 秒按 A，在第 78.186 秒回到标题后按 Start，随后继续记录到挡板输入和接球。关闭 F2 后累计计算次数停在 36,357,452,544，恢复窗口内压测线程调度 0 次。[逐次输入与截图索引](../build/tests/T13/live-input.txt)

**冻结版本。** 本地 Git 标签 `day6-freeze` 标识本次 15 项回归通过的内核、玩法和测试源码。[项目报告](report.md) 汇总架构、运行方法、组件改动、性能与逐项证据。学号、姓名、现场实听和最终交付记录待本人补充。

## 冻结后验证 · 宿主验收修订（2026-12-02）

**审计基线。** 对原标签 `day6-freeze`（`ddf17a3`）重查了真实 QEMU 的 T09 与 T13 录音。两份原录音共比对 11,520,814 和 14,858,226 个声道样本，与参考曲目逐样本一致。原检查器却会放过抽样点之间 0.600 秒的强噪声和末尾 1 秒静音。原显示检查也放过宽度错误的色块、错误的文件名字形和不自洽的线程统计。

**客体破坏与边界。** 原始审计在录音中插入 200 ms 静音、令 F9 仅显示成功、冻结 F2 的迭代计数，三次命令均以 1 退出。随即还原源码，重建内核与原来 1,428,992 字节完全相同。另用独立磁盘做了四组真实 QEMU 验证：F2 下交错存读档及音乐操作时欠载为零；读档后挡板在 +2／+10／+18／+26 帧均为 x=104，球仍移动；收到 Saved 后 SIGKILL 并重启，同一磁盘的四个整帧与参考相同；暂停时 F9 恢复游戏，录音持续静音 2.400 秒，随后由 PCM 游标 34,560 续播。

**宿主改动。** T05 按每行预期 RGB 覆盖全部 153,600 个像素。存档和音乐用例从客体字库读取 3×5 字形，对 HUD 每个放大后的前景及背景像素作比较，同时核对串口。T13 用客体时钟精度复算 FPS，核对五个线程每窗切换与 tick 增量及跨窗累计值。T09 持续读取输入、截图和来宾最终统计，直至客体完成 120 秒窗口。QEMU 退出、串口读取线程结束后再检查完整日志；实测在 PASS 后追加 `[FAIL]`、`ERROR` 或 `PANIC` 均被拒绝。运行前在独占测试锁下让旧汇总失效并清理本次用例的证据目录。在隔离目录中让真实构建因缺少目标而失败，确认旧 PASS 汇总已经不可见。T06 为相邻扇区预置非零图案，T12 另在成功 F5 前后校准写入计数，实测由 0 增至 777。

**五项反例复验。** 正式音频命令对原审计留下的两份完整 T09 WAV 副本执行逐样本核对，另外三项调用宿主用例实际使用的检查函数。五个子进程的真实退出码均为 1。相同的原始媒体和统计记录分别通过对应正例检查。

| 反例 | 首个可定位的失败 | 退出码 |
| --- | --- | ---: |
| 中段 0.6 秒内 26,400 个双声道帧被强噪声替换 | WAV 帧索引 2,880,001，声道 1，预期 2，实际 26,000 | 1 |
| 最后 1 秒静音 | WAV 帧索引 5,713,921，声道 1，预期 2，实际 0 | 1 |
| T05 中部色块由 112 px 缩为 60 px | (244,48) 预期绿色 (0,255,0)，实际为背景 (16,24,32) | 1 |
| 用缺失 bgm1 的原截图校验 bgm2 | 字形在 (92,4) 首次不同 | 1 |
| 删除 T13 的 FPS 字段并清零压测线程的窗口 tick | 第一条 E2STAT 缺失 `fps_milli`。单独保留 FPS、仅清零 tick 的副本也在 4,455 ms 因与累计值不符而退出 1 | 1 |

**整段 PCM 的独立观测。** 正式 T09 和 T13 在 QEMU 的 TCG 翻译块进入客体 PCM 启动、统计分窗与 PSCI 关机函数时，以只读方式采集客体 RAM 中的已提交帧数、发送队列可用/已用索引、压测开关，并同时记录本次 WAV 后端已接受的双声道帧数。关闭 WAV 后再次核对实际总帧数及文件长度。客体一个周期为 480 帧，队列完成计数以整周期变动，后端还可写出部分周期。宿主用实际边界核对时间跨度，从播放起点到文件末尾逐块比对全部样本，覆盖谱面休止和最终不完整周期。[观测器](../tools/pcm_observer.c) · [符号和布局解析](../tools/pcm_trace.py) · [音频校验](../tools/verify_audio.py)

**回归发现与修正。** 首次严格全量在 T13 恢复阶段因未看到双向位移而返回 1。原先的恢复控制器会在 12 秒后自行结束，现须实际观察到来自同一恢复阶段的双向位移才结束，并继续受用例总超时约束。随后为 T09 增加终态后独立 QMP 截屏，复测发现最后一次键事件可能恰好落在客体 PSCI 停机之后。宿主只在 QEMU 确认已关机且客体已报告 120 秒最终统计时处理这个尾端竞态；终点截图、PSCI 停机、最终串口标记和退出码仍须分别通过。

严格全量的 T09 在客体第 120,005 ms 记录终态，QMP 于宿主观察窗口第 120.346 s 新取得终点截图。本轮 WAV 有 5,760,114 个双声道帧，完整波形通过。对该新录音再注入相同的两种破坏并携带本次 PCM 边界复验，二者仍在表中的对应帧以 1 退出。额外只截掉最后一个正确帧，检查器也以 1 退出：文件为 5,760,113 帧，而后端接受了 5,760,114 帧。[T09 PCM 边界](../build/tests/T09/pcm-boundaries.tsv) · [终点截图](../build/tests/T09/live-final.ppm)


**正式回归与合入。** 上述修复实际由 `./scripts/test.sh --all` 验证，退出码 0。T13 压测窗口 120.854 s、平均 59.39 FPS、最低水位 1,920 帧（40 ms）、欠载 0、计算进度增加 39,157,702,976。三窗及关机收尾的整份 WAV 共 7,428,440 个双声道帧，样本差异为 0。本地验收标签为 `day6-verified`，从 `day6-freeze` 至该标签的源码改动仅在宿主工具与测试入口。[全量摘要](../build/test_summary.log) · [运行日志](../build/verified-all.log) · [T13 窗口对比](../build/tests/T13/comparison.txt) · [T13 PCM 边界](../build/tests/T13/pcm-boundaries.tsv)

```text
CASE  STATUS   ELAPSED
T01   PASS     0.41s
T02   PASS     0.32s
T03   PASS     0.48s
T04   PASS     0.33s
T05   PASS     1.33s
T06   PASS     0.37s
T07   PASS     2.92s
T08   PASS     9.99s
T09   PASS     124.93s
T10   PASS     15.72s
T11   PASS     18.58s
T12   PASS     20.64s
T13   PASS     159.29s
T14   PASS     14.55s
KBD   PASS     0.23s
15/15 PASS, 0 FAIL, 0 BLOCKED
```

## Day 7 · 交付准备与干净解包复现

冻结基线为 `day6-verified`（`cdee5c9`）。新增 `scripts/package.sh`，更新根目录 `README.md` 和 `docs/report.md`。默认生成 `dist/学号_姓名_Project.zip`。归档共 270 个文件，包含源码、项目文档、第三方许可证和两首自制 WAV。ROM 按 README 单独补入。学号、姓名、实体设备实听和正式 MP4 留待最终交付。

在 WSL 2 Ubuntu 24.04.5 中从准备包复现。解包前目标目录为空，解包后检查其中没有 `.git/`、`build/`、`dist/` 和 ROM。单独复制开发工作区已有的课程 ROM，使用 `cmp` 逐字节核对，`wc -c` 为 337,268。实际执行的主要命令如下，`archive` 和 `project` 分别为准备包和开发工作区的绝对路径。

```bash
mkdir /tmp/kernboy_clean_verify
cd /tmp/kernboy_clean_verify
cmake -E tar xf "$archive"
cp "$project/assets/roms/Javreak-Out.gba" assets/roms/Javreak-Out.gba
cmp "$project/assets/roms/Javreak-Out.gba" assets/roms/Javreak-Out.gba
make -j"$(nproc)" build/kernel.elf build/disk.img
./scripts/test.sh --case T07
./scripts/test.sh --all
```

干净构建生成 1,429,016 字节的内核 ELF 和 2,214,912 字节的资源盘。T07 单跑两次播放各 1 秒的测试音，左右声道分别测得 439.99 Hz 和 879.99 Hz。全量退出码为 0，逐项输出如下。

```text
CASE  STATUS   ELAPSED
T01   PASS     0.07s
T02   PASS     0.08s
T03   PASS     0.23s
T04   PASS     0.09s
T05   PASS     0.11s
T06   PASS     0.16s
T07   PASS     2.68s
T08   PASS     23.10s
T09   PASS     124.82s
T10   PASS     13.62s
T11   PASS     10.27s
T12   PASS     17.88s
T13   PASS     157.56s
T14   PASS     11.61s
KBD   PASS     0.11s
15/15 PASS, 0 FAIL, 0 BLOCKED
```

T09 的 120.010 秒窗口平均 58.43 FPS，最低水位 1,920 帧，欠载增量为 0。录音校验覆盖全部 5,760,736 个双声道 PCM 帧。T13 普通窗口平均 58.99 FPS，压测窗口持续 120.850 秒，平均 58.45 FPS，最低水位 1,440 帧，欠载增量为 0。恢复窗口平均 59.99 FPS。本地运行记录保存在 `build/day7-clean/` 下的 `build.log`、`T07.log`、`all.log`、`summary.log` 和 `exit-code.txt`。
