# AGENTS.md — kernboy 项目开发规范

## 项目目标与唯一事实源

- 项目为 ARM64 自制操作系统内核 `kernboy`，运行于 Linux 上的 `qemu-system-aarch64`（≥ 8.2.0），基线参数：`-M virt -cpu cortex-a57 -smp 1 -global virtio-mmio.force-legacy=false`。
- 所有需求、验收口径、热键与测试用例（T01–T14）以 `docs/PRD.md` 为唯一事实源，不得擅自缩减范围或伪造测试结果。

## 架构与代码边界

- 严格分层：`kernel/`（架构、内存、调度、VirtIO 驱动、packfs、freestanding libc shim）、`app/`（mGBA 适配、音频线程、热键、压测、内核自检）、`third_party/`（仅限 `mGBA 0.10.5` 与 `dr_wav.h`）、`tools/`、`scripts/`、`docs/`。
- 驱动必须共享统一 Modern VirtIO MMIO + virtqueue 实现，禁止为单个设备复制粘贴独立的队列代码。
- 内核与驱动代码禁止使用宿主机 glibc 头文件；MMIO 访存必须带正确内存屏障（`dsb`/`dmb`）。
- mGBA 存档使用固定大小未压缩状态接口（`stateSize` / `saveState` / `loadState`），不引入 zlib。
- 显示分辨率固定 `480x320`（240x160 的 2× 整数倍缩放），音频固定 `48 kHz / 16-bit / stereo PCM`。

## 工程纪律与留痕要求

- 禁止用 mock、硬编码假数据或跳过断言的方式让测试通过；所有系统与设备功能必须在自制内核的 QEMU 环境中实测验证。
- 每次引入或修改 `third_party/` 内容，必须同步更新 `docs/THIRD_PARTY.md`（来源 URL、版本/commit、复用文件、修改说明）。
- 每完成一个里程碑，必须向 `docs/AGENT_LOG.md` 追加记录：改动模块、关键命令、实测结果与遗留问题。
- 一次只推进当前指令指定的里程碑，通过验收门禁后停下汇报，不擅自跨阶段堆叠未验证代码。
