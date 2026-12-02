# kernboy

上海交通大学 CS3601-02 操作系统个人项目。在 QEMU 的一颗 Cortex-A57 上，自制 ARM64 内核运行 GBA 打砖块游戏《Javreak-Out》，同时调度独立的背景音乐线程。游戏、键盘、显示、声音和存档均通过客体内核运行。设计、模块分工与 T01–T14 实测结果见[项目报告](docs/report.md)。[需求与验收标准](docs/PRD.md)

## 从提交包启动

实测环境为 WSL 2 Ubuntu 24.04.5 LTS、`aarch64-linux-gnu-gcc` 13.3.0（Ubuntu `13.3.0-6ubuntu2~24.04.1`）、QEMU 8.2.2（`1:8.2.2+ds-0ubuntu1.18`）。需要 QEMU ≥ 8.2.0，带 Modern VirtIO MMIO 声卡和 WAV 后端。交互试玩还需要图形会话与可用的音频输出。本机使用 WSLg、GTK 和 PulseAudio。[环境探针原始输出](docs/ENV.md)

在 Ubuntu 终端中，先进入 ZIP 所在目录，再执行下列命令。将第一行的文件名替换为收到的 ZIP 名称。包内根目录直接包含 `Makefile`。

```bash
archive="$(realpath '学号_姓名_Project.zip')"
sudo apt update
sudo apt install -y qemu-system-arm qemu-system-gui gcc-aarch64-linux-gnu \
  binutils-aarch64-linux-gnu build-essential cmake git python3 curl device-tree-compiler
mkdir kernboy-repro
cd kernboy-repro
cmake -E tar xf "$archive"
```

源码仓库用户可直接在项目根目录从这里开始。准备包不附 ROM。验收固定使用 `assets/roms/Javreak-Out.gba`（337,268 字节）。可先把已获授权的固定版本复制到该路径，或执行下列命令从课程指定提交获取。mGBA 0.10.5 和 dr_wav 头文件已随源码提供。两首音乐由构建规则调用 `tools/gen_bgm.py` 生成到 `assets/music/bgm1.wav` 和 `assets/music/bgm2.wav`。[ROM 来源](assets/roms/README.md) · [第三方版本与改动](docs/THIRD_PARTY.md)

```bash
test -f assets/roms/Javreak-Out.gba || curl -fL \
  https://raw.githubusercontent.com/Sherlono/Javreak-Out/3b168d7f20eb950c1c74d3bbb9b4ffa6e5bcebc8/Javreak-Out.gba \
  -o assets/roms/Javreak-Out.gba
make -j"$(nproc)" build/kernel.elf build/disk.img
bash scripts/run.sh
```

标题画面按 **Enter**，等铺砖完成、出现 `Ready?` 后按 **Z** 发球，再用 **← / →** 接球。BGM 在游戏之外独立播放。生命耗尽时按 **Z** 返回标题。关闭 QEMU 窗口结束试玩。

| 输入位置 | 按键 | 行为 |
| --- | --- | --- |
| QEMU 窗口 | 方向键、Z、X、Enter | GBA 十字键、A、B、Start。球局中 Enter 暂停或继续游戏。 |
| QEMU 窗口 | F5 / F9 | 保存 / 恢复当前球局。成功时显示 `Saved` / `Loaded`。 |
| QEMU 窗口 | P / N | 暂停或继续 BGM / 切换到下一首并从头播放。 |
| QEMU 窗口 | `-` / `=` | 音量减 / 加 10 个百分点，范围 0%–100%。 |
| QEMU 窗口 | F2 | 开关 CPU 压测线程，串口输出各线程统计。 |
| 启动脚本所在终端 | `?` | 查询帧数、调度切换、音频最低水位及欠载。 |

**跨重启存档**　看到 `Saved` 后关闭窗口，在同一目录再次运行 `bash scripts/run.sh` 并按 F9。唯一存档槽位于 `build/disk.img`，保留这份镜像即可保留进度。删除或重建镜像会清空槽位。F9 只恢复游戏状态，音乐游标独立。

**设备参数**　启动脚本使用 `-M virt,gic-version=2 -cpu cortex-a57 -smp 1 -m 256M -global virtio-mmio.force-legacy=false`。块设备为 `virtio-blk-device`，输入为 `virtio-keyboard-device`，显示为 `virtio-gpu-device,xres=480,yres=320`（原始画面的 2× 整数缩放）。声音通过 `virtio-sound-device,audiodev=snd` 输出为 48 kHz、16 位、双声道 PCM。脚本依次尝试 `pa`、`pipewire`、`sdl`，也可用 `AUDIO_BACKEND=pa bash scripts/run.sh` 指定。自动测试选用无窗口显示、QMP 输入与截图，录音使用 `wav` 后端。[交互启动脚本](scripts/run.sh)

## 复验与打包

```bash
bash scripts/test.sh --case T07    # 声卡两次启停，分析左右声道的真实录音
bash scripts/test.sh --all        # T01–T14 与独立键盘 IRQ，一共 15 项
cat build/test_summary.log
bash scripts/package.sh           # 默认输出 dist/学号_姓名_Project.zip
```

正式全量运行得到 **15/15 PASS，退出码 0**。单项还可选 `T09`（连续游玩与音乐）、`T10`（同盘重启读档）、`T13`（压测）或 `KBD`（键盘中断）。准备包省略原有的 `build/` 日志。上述测试会生成新的结果，到 `build/tests/<编号>/` 查看对应串口、截图、WAV 或统计。打包时可传入实际学号和姓名，例如 `bash scripts/package.sh '学号' '姓名'`。[验收入口](scripts/test.sh) · [各项预期与实测](docs/report.md)

**演示与提交状态**　已通过 WSLg 图形窗口与 PulseAudio 启动游戏，并从 QEMU 的 WAV 后端采集真实双声道样本。学号、姓名及实体键盘试玩和扬声器或耳机实听记录待本人填写。正式 MP4 待录制，当前准备包不含视频。课程要求视频长 3–5 分钟，其中至少 120 秒连续展示接球、消砖与真实音轨。[演示要求](docs/PRD.md)
