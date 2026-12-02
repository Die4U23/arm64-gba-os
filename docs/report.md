# kernboy：在自制 ARM64 内核上运行 GBA 游戏与独立音乐

| 课程 | 项目 | 学号 | 姓名 |
| --- | --- | --- | --- |
| 上海交通大学 CS3601-02 操作系统 | 个人项目 | [待填学号] | [待填姓名] |

## 一、目标与完成范围

玩家在同一个 QEMU 窗口中游玩《Javreak-Out》，用挡板接球、消砖，同时由自制内核中的另一个线程播放背景音乐。游戏模拟、画面提交和音频补充共享一颗虚拟 CPU。三个扩展分别提供跨重启存档（E1）、可观测的 CPU 争用（E2）和独立音乐控制（E3）。自动验收的观察量包括屏幕上球和挡板的位置、砖墙变化、声卡实际输出的 PCM，以及内核调度和缓冲计数。[项目需求与验收口径](PRD.md)

## 二、构建、启动与操作

在 Linux 项目根目录执行以下命令。本机开发环境为 WSL 2 Ubuntu 24.04.5 LTS，`aarch64-linux-gnu-gcc` 为 Ubuntu `13.3.0-6ubuntu2~24.04.1`，QEMU 为 `8.2.2`（软件包 `1:8.2.2+ds-0ubuntu1.18`）。QEMU 枚举到了四个目标 MMIO 设备和 `pa`、`pipewire`、`sdl`、`wav` 音频后端，WSLg 的 `/mnt/wslg/PulseServer` 可连接。[环境原始输出](ENV.md)

```bash
sudo apt update
sudo apt install -y qemu-system-arm qemu-system-gui gcc-aarch64-linux-gnu \
  binutils-aarch64-linux-gnu build-essential cmake git python3 curl device-tree-compiler

# 工作区缺少 ROM 时，从课程固定版本获取
test -f assets/roms/Javreak-Out.gba || curl -fL \
  https://raw.githubusercontent.com/Sherlono/Javreak-Out/3b168d7f20eb950c1c74d3bbb9b4ffa6e5bcebc8/Javreak-Out.gba \
  -o assets/roms/Javreak-Out.gba

make -j"$(nproc)" build/kernel.elf build/disk.img
./scripts/run.sh
```

`build/kernel.elf` 是 AArch64 裸机可执行文件。构建规则生成两首音乐 `assets/music/bgm1.wav`、`assets/music/bgm2.wav`，与 ROM 一起写入 `build/disk.img`。跨重启读档使用同一个磁盘文件。重新生成镜像会重新初始化槽位。[镜像生成器](../tools/mkdisk.py) · [构建规则](../Makefile)

交互脚本依次用 `pa`、`pipewire`、`sdl` 试开声卡输出，优先使用 GTK 图形窗口，也支持 SDL 窗口。可用 `AUDIO_BACKEND=pa ./scripts/run.sh` 指定播放后端。本机通过伪终端启动后选中 GTK 与 PulseAudio，进入 `[READY] LIVE`；5,008 ms 时已显示 300 帧，缓冲最低 960 个 PCM 帧，欠载 0。下方展开这次试玩启动的完整设备参数。自动化测试改用 `-display none` 和 QMP Unix socket，通过 `input-send-event` 发送按下与松开，使用 `screendump` 取图。录音用例将声卡接到 `wav` 后端。[试玩脚本](../scripts/run.sh) · [现场后端启动记录](../build/day6-demo.log) · [测试驱动](../tools/run_qemu_tests.py)

```bash
qemu-system-aarch64 -M virt,gic-version=2 -cpu cortex-a57 -smp 1 -m 256M -display gtk \
  -global virtio-mmio.force-legacy=false \
  -kernel build/kernel.elf -append "mode=play" \
  -monitor none -serial stdio \
  -drive if=none,file=build/disk.img,format=raw,id=hd0 \
  -device virtio-blk-device,drive=hd0 \
  -device virtio-gpu-device,xres=480,yres=320 -device virtio-keyboard-device \
  -audiodev pa,id=snd,out.frequency=48000,out.channels=2,out.format=s16 \
  -device virtio-sound-device,audiodev=snd
```

| 操作位置 | 按键 | 效果 |
| --- | --- | --- |
| 游戏窗口 | 四个方向键 | 映射 GBA 十字键。球局中按住左、右移动挡板，松开解除方向输入。 |
| 游戏窗口 | Z / X | 分别映射 GBA A / B。出现 `Ready?` 后按 Z 发球。 |
| 游戏窗口 | Enter | 映射 GBA Start，在标题画面进入游戏，在球局中暂停或恢复游戏。 |
| 游戏窗口 | F5 / F9 | 写入或恢复当前资源盘中的唯一存档。屏幕与串口给出结果。 |
| 游戏窗口 | P / N | 暂停或恢复 BGM / 循环切换两首曲目。切歌从新曲开头播放。 |
| 游戏窗口 | `-` / `=` | 音量每次改变 10 个百分点，端点为 0% 和 100%。 |
| 游戏窗口 | F2 | 开关普通优先级 CPU 压测任务，查看串口统计。 |
| 串口终端 | `?` | 输出帧数、线程统计、音频最低水位和欠载计数。 |

## 三、内核架构与并发路径

| 路径 | 实现与取舍 |
| --- | --- |
| 启动、异常与内存 | ELF 入口位于 `0x40200000`。汇编设置栈、清零 BSS，C 代码读取设备树；本机 QEMU 以 ELF 协议启动时 `x0=0`，内核验证 RAM 首地址 `0x40000000` 的 FDT。EL1 页表将 RAM 映射为可缓存内存，将 MMIO 映射为设备内存。GICv2 分派中断，PL011 提供串口。物理页分配器支撑内核堆，48 MiB 堆可容纳非二次幂 homebrew ROM 的 32 MiB 模拟卡带缓冲。 |
| 调度与同步 | ARM Generic Timer 的目标 tick 为 1 ms。同等优先级的就绪线程每 5 tick 轮转，IRQ 返回时可以抢占。异常帧保存通用寄存器、FP/SIMD 寄存器和控制状态。信号量与等待队列让线程在没有可处理的数据时阻塞；短临界区借助关 IRQ 的自旋锁保护共享状态。 |
| 设备传输 | GPU、键盘、声卡和块设备共享 Modern VirtIO MMIO 协商及 split virtqueue。每队列有独立的描述符表、可用环和已用环。驱动在发布索引、通知设备和回收完成项之间使用内存屏障。设备 ID 依次为 GPU 16、键盘 18、声音 25、块 2，四者 MMIO 版本均为 2。 |
| 一帧游戏 | 从 packfs 读取 ROM，mGBA 通过内存 VFile、内置 HLE BIOS 和软件渲染器运行。游戏线程消费键盘 IRQ 产生的事件，处理系统热键，将剩余按键状态交给模拟器，再模拟一帧。把 240×160 的 32 位像素按最近邻复制为 2×2。驱动实际创建 `B8G8R8X8` 资源，适配层交换红蓝通道，T05 以截图取样核对。完成真实显示提交后才累计帧数。 |
| 一个音频周期 | 独立高优先级线程用 dr_wav 读取内存中的 PCM，预填六个 10 ms 周期。每周期 480 个双声道采样帧，即 1,920 字节；TX 链由 4 字节流号、PCM 和 8 字节返回状态组成。设备归还周期后，IRQ 唤醒线程以回收并补充。音乐继续播放期间，普通游戏线程可操作；游戏自身音效静音。 |

显存提交、音频完成通知和存档 I/O 都经客体驱动与 QEMU 设备交换数据。宿主机 mGBA 探针用于隔离游戏兼容性和重放问题，最终游戏用例通过客体 GPU、键盘、块设备与声卡验收。[架构入口](../kernel/core/main.c) · [共用队列实现](../kernel/drivers/virtio/virtqueue.c) · [游戏适配](../app/gba/mgba_port.c) · [BGM 线程](../app/audio/bgm_player.c)

## 四、三项扩展

**E1 · 帧边界存读档。** F5 调用核心的 `stateSize` 和 `saveState`，把 32 字节头与 397,312 字节未压缩状态写入专用槽。头部记录魔数、版本、头长、ROM 的长度与 CRC32、状态的长度与 CRC32。保存前先检查写入预算；包含头部的首扇区最后写入。F9 先检查头、ROM 身份、长度和实际载荷校验，再交给 `loadState`。音乐拥有独立的解码器与游标，读档只作用于游戏。默认槽为 1,024 个 512 字节扇区，可容纳完整记录所需的 397,344 字节。[存档实现](../app/gba/save.c) · [packfs](../kernel/fs/packfs.c)

**E2 · 单核争用。** F2 唤醒持续可运行的普通优先级计算线程，与游戏线程竞争时间片。它每批完成 64 轮依赖前一轮结果的移位与异或运算，不主动让出 CPU；再次按 F2 会挂起该线程。音频线程通常阻塞，PCM 完成 IRQ 到来后优先运行。以已显示帧的增长度量游戏进度，以迭代数度量真实计算进展，同时用输出波形和最低缓冲水位检查音频。[压测线程与窗口统计](../app/stress/cpu_stress.c) · [调度器](../kernel/sched/sched.c)

**E3 · 独立音乐控制。** P 暂停时继续提交静音 PCM，同时保持解码游标；解除暂停后从该位置取新样本。N 切到另一首并从样本 0 开始。`-` / `=` 限制音量于 0%–100%，静音时曲目游标仍向前推进。按键消息同时送往 HUD 与串口。两首曲目分别长 3.84 s、3.20 s，由项目脚本生成，便于逐样本重建参考录音。[控制与解码](../app/audio/bgm_player.c) · [曲目生成器](../tools/gen_bgm.py)

## 五、测试记录与性能比较

**冻结回归结果为 15/15 PASS，0 FAIL，0 BLOCKED，进程退出码为 0。** 在 Linux 项目根目录执行全量命令，或把表中“单项参数”接在 `./scripts/test.sh` 之后。客体断言、QEMU 退出码和各用例的宿主观测都参与判定。测试产物生成在 `build/tests/<编号>/`，全量摘要给出每项耗时。[统一入口](../scripts/test.sh) · [全量摘要](../build/test_summary.log) · [本轮完整输出](../build/day6-all.log)

```bash
./scripts/test.sh --all
./scripts/test.sh --case T09
./scripts/test.sh --case T13
```

| 用例与目的 | 单项参数 | 预期 | 实测与证据 |
| --- | --- | --- | --- |
| T01 · 启动与页表 | `--case T01` | 映射页读写成功，未映射访问进入预期异常并恢复 | `FAR=0x80000000`，`ESR=0x96000005`，随后输出 PASS。[串口](../build/tests/T01/serial.log) |
| T02 · 内存边界 | `--case T02` | 测试池可耗尽、释放、再用，其他堆内存可用 | 4,096 字节池分配 16 个 224 字节块后返回空指针，全局堆与重用检查通过。[串口](../build/tests/T02/serial.log) |
| T03 · 抢占 | `--case T03` | 两个忙线程同时取得进展，高优先级线程及时兑现唤醒，FP/SIMD 上下文正确 | 两个普通线程计数均增长，即时唤醒、定时唤醒、SIMD 检查均为 1。[串口与计数](../build/tests/T03/serial.log) |
| T04 · 同步 | `--case T04` | 生产/消费跨过队尾，阻塞与唤醒正常，无覆盖或丢失 | 37 字节环传输 1,024 条四字节记录，读写各回绕 110 次，顺序、结束条件和 2,048 次加锁操作通过。[串口](../build/tests/T04/serial.log) |
| T05 · 显示刷新 | `--case T05` | 两张图中的已知色块、背景与刷新区域正确 | 在两张 480×320 图中验证红、绿、蓝和背景；第二张中间色块转黄。[第一帧](../build/tests/T05/frame1.ppm) · [第二帧](../build/tests/T05/frame2.ppm) |
| T06 · 磁盘边界 | `--case T06` | 资源跨扇区可读，盘末扇区可写可读，拒绝越界且相邻内容不变 | 700 字节文件、末扇区回读、越界请求和邻居检查均通过。[串口](../build/tests/T06/serial.log) |
| T07 · 声卡启停 | `--case T07` | 设备真实输出左右声道测试音，经 STOP 后可再次 PREPARE/START | 两个有声段各 1.000 s；左 439.99 Hz、右 879.99 Hz，双方 RMS 约 6,361。[频率与时长](../build/tests/T07/audio-check.txt) · [WAV](../build/tests/T07/output.wav) |
| T08 · 游戏输入 | `--case T08` | 从相同球局分别验证左右移动、释放后的停留及球场变化 | 挡板中心从 120 左移到 106、右移到 134；在两个分支松开后分别稳定在 104 与 136。[初始画面和左右分支截图](../build/tests/T08/) |
| T09 · 游玩与音乐 | `--case T09` | 120 s 连续操作有接球、消砖，音乐循环与参考曲一致，欠载增量 0 | 120.003 s 内显示 7,058 帧。确认左移 467 次、右移 462 次、接球 48 次、25 个开局砖位被清除；前 120.008 s 的 BGM 与参考循环匹配，最低相关系数 1.000，欠载 0。[输入轨迹](../build/tests/T09/live-input.txt) · [首个接球画面](../build/tests/T09/first-catch.ppm) · [音轨分析](../build/tests/T09/audio-check.txt) |
| T10 · 跨重启恢复 | `--case T10` | 同一磁盘重启后 F9 恢复同一球局，输入重放画面相同，音乐持续 | 两个 QEMU 进程重放相同输入，+48、+56、+64、+80 帧的完整 RGB 图逐字节一致，穿过 F9 的音轨与同一曲目相位连续匹配。[保存基准](../build/tests/T10/seed/) · [恢复实测](../build/tests/T10/restore/) |
| T11 · 拒绝坏档 | `--case T11` | 空槽、载荷损坏的提示不同，均保留当前球局 | 分别观察到 `Save slot empty`、`Save checksum mismatch`，错误后均可继续操作，四个后续画面检查点保持一致。[空槽](../build/tests/T11/empty/) · [坏档](../build/tests/T11/corrupt/) |
| T12 · 缺资源与空间不足 | `--case T12` | 报具体缺失文件，预算少 1 字节时拒绝写入、保留旧档 | ROM 和两首曲目逐一缺失时均指出文件名；预算 397,343，写入计数增量 0；整槽及整盘字节保持相同，同盘重启可读旧档。[预算与写计数](../build/tests/T12/budget/serial.log) · [重启截图](../build/tests/T12/restart/) |
| T13 · 满载调度 | `--case T13` | 持续 120 s 的计算负载取得进展，输入有效，音轨连续，欠载增量 0 | F2 开启 120.892 s，计算 36,357,452,544 轮，游戏显示 7,015 帧；左/右响应 358/354 次，接球 38 次，全窗欠载 0。关停后计算增量为 0。[窗口比较](../build/tests/T13/comparison.txt) · [屏幕轨迹](../build/tests/T13/live-input.txt) · [录音](../build/tests/T13/out.wav) |
| T14 · 音乐热键 | `--case T14` | 暂停/续播、切歌、两端音量与参考 PCM 一致，游戏仍接受输入 | 11.035 s 录音逐样本匹配 41 次控制。暂停与 0% 音量均为静音，恢复点相同，切歌从 0 开始；三组挡板实测为 120→106、104→118、120→106。两曲常驻后堆占用前后同为 35,816,736 字节。[波形与幅度](../build/tests/T14/controls/audio-check.txt) · [输入观测](../build/tests/T14/controls/input-check.txt) |
| KBD · 键盘 IRQ 独立检查 | `--case KBD` | 同一物理键的按下/抬起均送达，事件队列与状态位图相符 | 左键 `code=105` 的 `down`、`up` 两个事件依次出现，IRQ 77。[串口](../build/tests/KBD/serial.log) |

### T09 与 T13 的计量口径

对每个场景分别取连续测量窗口的首末样本。平均 FPS 为显示帧增量除以实测秒数；切换次数采用首末计数之差。缓冲水位按尚在设备队列的双声道 PCM 帧计，除以 48 可换算成毫秒。每线程 tick 占比为该线程的 tick 增量除以全体线程 tick 增量，是定时器采样得到的归属比例。线程切换次数和 tick 占比分别反映被调度的频度与采样到的占用时间。

| 用例与窗口 | 时长（s） | 显示帧 | 平均 FPS | 切换增量 | 切换/s | 最低 PCM 帧 / ms | 欠载增量 | 计算迭代增量 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| T09 · 独立普通场景 | 120.003 | 7,058 | 58.82 | 34,723 | 289.35 | 1,440 / 30 | 0 | 0 |
| T13 · 同一次启动，F2 开启前 | 30.577 | 1,811 | 59.23 | 9,060 | 296.30 | 1,440 / 30 | 0 | 0 |
| T13 · F2 持续开启 | 120.892 | 7,015 | 58.03 | 35,263 | 291.69 | 1,440 / 30 | 0 | 36,357,452,544 |
| T13 · F2 关闭后 | 3.305 | 198 | 59.91 | 1,002 | 303.18 | 1,920 / 40 | 0 | 0 |

T09 的 120.003 s 取自 `GAMESTAT`；紧随其后的 `E2STAT` 独立窗口为 120.009 s，两者都记录到 7,058 帧和 34,723 次切换。T13 三个阶段共录得 154.773 s 可验证的双声道 bgm1 循环，最低相关系数 1.000。末窗 `iterations=0`，累计 `stress_iters` 保持 36,357,452,544。[T09 串口](../build/tests/T09/serial.log) · [T13 三阶段原始统计](../build/tests/T13/serial.log) · [T13 音轨核对](../build/tests/T13/audio-check.txt)

下表每格依次列出 **切换次数 / 占窗口总切换百分比 / 占窗口总 tick 百分比**。各列分母独立；四舍五入可能使占比和与 100% 相差 0.01 个百分点。

| 线程 | T09 普通 | T13 开启前 | T13 压测 | T13 关闭后 |
| --- | ---: | ---: | ---: | ---: |
| boot | 0 / 0 / 0 | 0 / 0 / 0 | 0 / 0 / 0 | 0 / 0 / 0 |
| idle | 11,147 / 32.10 / 49.81 | 2,997 / 33.08 / 51.96 | 0 / 0 / 0 | 350 / 34.93 / 59.37 |
| gba | 12,788 / 36.83 / 49.93 | 3,281 / 36.21 / 47.88 | 10,651 / 30.20 / 34.75 | 348 / 34.73 / 40.35 |
| bgm | 10,788 / 31.07 / 0.27 | 2,782 / 30.71 / 0.16 | 11,084 / 31.43 / 0.12 | 304 / 30.34 / 0.28 |
| stress | 0 / 0 / 0 | 0 / 0 / 0 | 13,528 / 38.36 / 65.13 | 0 / 0 / 0 |

同一 T13 会话中，打开 F2 后 idle 的 tick 占比由 51.96% 降到 0，计算线程获得 65.13%。游戏平均帧率下降 1.20 FPS，仍观察到左右响应和接球。BGM 占 31.43% 的切换、0.12% 的 tick，符合完成 IRQ 后短时补充再阻塞的执行路径；30 ms 最低水位和实际录音进一步支持播放连续。关掉 F2 后 idle 重新取得 tick，游戏恢复到 59.91 FPS。[T13 比较与对应截图数](../build/tests/T13/comparison.txt)

首次全量回归中，T09 在第 96.9 s 检出球场画面已连续 10 s 未变化。当时客体仍提交画面，音频欠载为 0，截图却显示生命耗尽并停在 `GAME OVER`。用真实 ROM 复验，终局无输入 850 帧仍停留，按 A 三帧触发游戏自身的 SWI 01/00 复位，返回标题后 Start 和左右输入恢复响应。自动玩家现从 QMP 截图识别终局。最终 T13 的轨迹记录了第 69.838 s 在终局按 A、第 78.186 s 在标题按 Start，随后仍完成有效接球和整段压测。[首次失败的截图与输入轨迹](../build/day6-first-all/T09/) · [最终 QMP 轨迹](../build/tests/T13/live-input.txt) · [游戏终局处理](https://github.com/Sherlono/Javreak-Out/blob/3b168d7f20eb950c1c74d3bbb9b4ffa6e5bcebc8/include/jv_game.h)

## 六、第三方与项目自写部分

| 来源 | 实际使用 | 本地改动与边界 |
| --- | --- | --- |
| mGBA `0.10.5`，提交 `26b7884bc25a5933960f3cdcd98bac1ae14d42e2` | 159 个复用文件，其中 63 个 C 翻译单元。使用 ARM 解释器、GBA 核心、软件渲染、HLE BIOS、序列化和内存 VFile。`MINIMAL_CORE=2`、`DISABLE_THREADING`；宿主与裸机分别编译。 | `src/gba/bios.c` 有一处修正：SWI 00 软复位在返回前清零 r0–r12。未修正的 ROM 在 Game Over 后持续白屏，修正后能回标题再开局。裸机编译仅使用项目与 GCC 内建头，链接全部归档后 `nm -u` 无输出。其余复用文件原样保留。[上游固定版本](https://github.com/mgba-emu/mgba/tree/26b7884bc25a5933960f3cdcd98bac1ae14d42e2) · [SoftReset 对照](https://github.com/mgba-emu/mgba/blob/f9851e6b752f1f792b98eb8c427bae070dee42ac/src/gba/hle-bios.s) |
| dr_wav `0.14.7`，dr_libs 提交 `dfbebc36e7a17a0f9511798c1bd77d96f0e74413` | 单头文件 `dr_wav.h`，从内存中的 WAV 解码 PCM，关闭 stdio 及格式转换。 | 头文件原样保留；缓冲、音量、切歌、驱动接口与唤醒由项目实现。[固定文件](https://github.com/mackron/dr_libs/blob/dfbebc36e7a17a0f9511798c1bd77d96f0e74413/dr_wav.h) |
| 《Javreak-Out》，课程指定提交 `3b168d7f20eb950c1c74d3bbb9b4ffa6e5bcebc8` | 本地 ROM 为 337,268 字节，文件名 `assets/roms/Javreak-Out.gba`。 | 原 ROM 作为游戏数据读取。已用内置 BIOS 真实运行 300 帧得到非单色画面；从快照重放 60 帧，最终 153,600 字节帧缓冲相同。[游戏作者](https://javisherry.itch.io/javreak-out) · [固定 ROM 说明](../assets/roms/README.md) · [宿主结果](../build/host_probe.log) |

本项目编写 AArch64 启动及异常处理、内存管理、调度与同步、四类设备驱动及共用队列、packfs、libc 适配、游戏/BGM 桥接、热键、压测和宿主测试工具。课堂相关机制包括异常入口、页表、定时抢占与同步；当前工程台账只登记了上表的软件组件和游戏素材。参考范围与许可沿用第三方台账。[组件与修改清单](THIRD_PARTY.md) · [开发记录](AGENT_LOG.md)

**裸机链接的 55 → 54 → 0。** Day 1 用 `ld -r --whole-archive` 先消解归档成员间的调用，再对外部符号去重，得到 55 项基线。改用自有 freestanding 头后，同一组核心源码实际引用 54 项：`__ctype_b_loc` 改为直接调用 `isspace`，`__isoc99_sscanf` 改为 `sscanf`，原先引用 `stdout` 与 `vfprintf` 的路径改为 `vprintf`。工程提供两组名字所需的入口。冻结版本上重新运行 `aarch64-linux-gnu-nm -u build/kernel.elf`，输出为空，整个内核外部未定义符号为 0；`readelf -d` 确认没有动态段。[归档实际外部符号](../build/mgba_undefined_syms.txt) · [Day 1 原始分类](AGENT_LOG.md)

| 归档对外依赖类别 | Day 1 基线 | 当前归档 | 内核提供的行为 |
| --- | ---: | ---: | --- |
| 堆与字节内存 | 8 | 8 | 分配、扩缩、释放、复制与比较 |
| 字符串、解析与字符分类 | 13 | 13 | 字符串操作、ASCII 判定与 C 区域数字解析 |
| 格式化与标准流 | 10 | 9 | 格式化、扫描、只读资源流与串口输出 |
| 文件描述符与内存映射 | 11 | 11 | 只读 packfs 访问、定位、文件映射，拒绝资源写入 |
| 时间与区域设置 | 6 | 6 | 单调时间、UTC 日历及 C 区域设置 |
| 整数与浮点数学 | 5 | 5 | `abs`、`div`、`sinf`、`cosf`、`exp2f` |
| 终止与错误状态 | 2 | 2 | `errno` 与内核 panic 路径 |

## 七、Agent 参与、本人验证与已知限制

Agent 参与了需求落实、编码、构建、QEMU/QMP 自动化、录音和截图分析，并记录了首次失败后的定位与复测。典型例子是先在宿主核心中重现 Game Over 白屏，再观察同一次软复位后的显示和输入；存档则通过两个独立的 QEMU 进程、同盘重启和原始像素比较验证。报告中的自动观测来自这些运行。学生姓名、学号及亲自试玩和实听结果仍待本人填写。[开发台账](AGENT_LOG.md)

学生可在图形窗口按 Enter 进入游戏，等待铺砖与 `Ready?`，按 Z 发球，再亲自左右接球。通过扬声器或耳机独立确认背景音乐，依次试 P、N、音量端点和 F2，观察 HUD 和串口反馈。按 F5 后退出 QEMU，保留 `build/disk.img`，原命令重启并按 F9 继续。记录实听后端、体验与日期；单项及全量入口可复查相应自动证据。

运行范围限于单核 AArch64 QEMU `virt`、指定 ROM、一个固定未压缩存档槽和两首 48 kHz/16 位/双声道 PCM 曲目。游戏自身音效关闭。存档校验可识别损坏，正写入时断电可能使该槽无法恢复；“空间不足保留旧档”已通过写入前容量检查和同盘重启复验。QEMU 的 WAV 录音可以检验内容、声道和时间连续性；最终演示端的实体键盘、扬声器和主观听感需现场确认。下一阶段的正式录像、提交包和干净解包复现由最终交付记录补充。
