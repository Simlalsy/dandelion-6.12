# dandelion-6.12

**Linux 7.3.8 on the Redmi 9A — vendor PowerVR GLES, hardware Vulkan, physical display and touch in Redroid 13.**

![Linux 7.3.8 · #212 experimental](https://img.shields.io/badge/Linux-7.3.8-212%20experimental-0f766e?style=flat-square&logo=linux&logoColor=white)
![Android 13 · Redroid ARM64](https://img.shields.io/badge/Android%2013-Redroid%20ARM64-166534?style=flat-square&logo=android&logoColor=white)
![GPU · PowerVR Rogue GE8320](https://img.shields.io/badge/GPU-PowerVR%20Rogue%20GE8320-2563eb?style=flat-square)
![Status · experimental bring-up](https://img.shields.io/badge/status-experimental%20bring--up-eab308?style=flat-square)

> [!WARNING]
> **Current status, 2026-12-26: experimental hardware-accelerated lab system — not a production firmware, custom ROM or flashable release.** Vendor PowerVR GLES now drives real Android frames to the physical display, touch works, and the stock PowerVR Vulkan HAL passed hardware copy/readback checks on 64-bit and 32-bit processes. The previous “black physical LCD / software-only rendering” status in the T195 report is superseded for this Linux 7.3.8 stack. Long-duration thermal stability, Vulkan games/DEQP and every daily-use subsystem remain unverified.

| Final physical framebuffer readback, 720×1600 | What it demonstrates |
|:---:|---|
| <img src="docs/assets/t203/framebuffer-app-drawer.png" width="280" alt="Final Redroid Launcher app drawer read back from /dev/fb0, rendered by the vendor PowerVR stack"> | **Launcher app drawer read from `/dev/fb0` during the final vendor-GPU run.** This is a framebuffer capture, not a camera photograph or an archived software-VNC screenshot. The final hardware display path sustained approximately **59–60 fps** in the measured scroll workload with no VNC client attached. |

[English](#english) · [简体中文](#中文) · [Full T203 report](docs/83-linux738-powervr-gles-vulkan-milestone.md) · [Curated sources and patches](tools/t203-powervr/README.md) · [Previous homepage preserved: T195](README-t195.md) · [Contributing](CONTRIBUTING.md)

## English

**dandelion-6.12** is an evidence-first bring-up record for Linux on the Xiaomi Redmi 9A (`dandelion`, MediaTek MT6762G/MT6765-class platform, PowerVR GE8320, ARM64). The repository name follows its Linux 6.12 origins; the current experimental milestone is a Linux 7.3.8 Redroid 13 desktop. Earlier T169, overnight T195/T196 and earlier reports remain available as history.

### Latest milestone — 2026-12-26, T203

**Vendor GPU rendering reached the physical screen; hardware Vulkan was verified.** The experiment replaced SwiftShader/ANGLE with the vendor PowerVR userspace and Silex's clean Rogue DDK 1.13@5776728 kernel module, adapted to the lockdep Linux 7.3.8 kernel. Key verified outcomes:

- **Physical display:** Android UI frames rendered through vendor EGL/GLES and vendor gralloc reach `/dev/fb0` and the phone's physical LCD. A live framebuffer dump decoded to the complete Launcher app drawer shown above (SHA-256 `adbd87d4…51cd7c3`). The earlier “physical LCD black” boundary belongs to the prior stack.
- **PowerVR GLES:** SurfaceFlinger/RenderEngine reported `Imagination Technologies`, `PowerVR Rogue GE8320`, `OpenGL ES 3.2 build 1.13@5776728`. GLES load count was 2 with zero failures; ANGLE load count was zero in the final acceptance boot.
- **Measured frame rate:** In the clean no-VNC-client run, two consecutive 120-frame steady windows measured **59.996 fps over 2.000 s** and **59.017 fps over 2.033 s**. `gfxinfo` covered 401 frames with 6 janky (**1.50%**) and **0 missed Vsync**; GPU 50th/90th percentile was **6/8 ms**. This is a scoped sustained swipe/scroll benchmark, not a guarantee for every animation or game.
- **VNC-connected behavior:** With a loopback TCP client held on port 5900, the full RFB pixel materialization path resumed and steady windows measured **54.95–55.27 fps**. That path is not claimed as stable 60. The connection test exercised client counting, not a complete remote-viewer handshake or video quality.
- **Touch and CPU:** The Novatek NT36525B SPI touch driver reloads firmware after the shared panel/TDDI reset and real panel touches work. CPU schedutil DVFS exposes eight Cortex-A53 cores at up to 2.3/1.8 GHz. Runtime identity reports Helio G25 / MT6765G.
- **Hardware Vulkan, 64-bit and 32-bit:** Stock `vulkan.mt6765.so` identifies as `PowerVR Rogue Vulkan Driver 1.13@5776728`, API 1.1.131. A native probe created a `PowerVR Rogue GE8320` logical device and queue, allocated two 1 MiB buffers, submitted a real `vkCmdCopyBuffer`, waited on a fence, and read back all 262,144 output words with **zero errors**. Fence completion took **1.585 ms** in the 64-bit process and **1.314 ms** in the 32-bit process. `cmd gpu vkjson` also succeeded and enumerated 51 device extensions. This verifies hardware transfer execution; it does **not** establish Vulkan games, swapchain presentation, DEQP compliance or heavy-shader stability.

The final daily configuration is Linux 7.3.8 `#212` (67,108,864-byte boot image, SHA-256 `98c757…bbb73d4`) with vendor Rogue GLES, rogue gralloc and `ro.hardware.vulkan=mt6765`. The previous software Vulkan selection `pastel` is kept as a one-file rollback. Guarded experiments auto-recovered with a one-shot kernel timer; the final daily loader deliberately **does not arm it**, and the UART monitor showed the device staying alive with a heartbeat for over 150 seconds after deployment.

**Read more:** [T203 technical report, measurements, limits and rollback](docs/83-linux738-powervr-gles-vulkan-milestone.md) · [framebuffer capture checksum](docs/assets/t203/SHA256SUMS) · [T203 authored sources and patch scripts](tools/t203-powervr/README.md)

### What is not claimed yet

| Area | Status on the Linux 7.3.8 experimental stack |
|---|---|
| Physical LCD and touch | Working in scoped real-device runs; final publisher image is fb0 readback, not a photograph. |
| Vendor GLES rendering | Working with vendor EGL/GLES/gralloc and a fixed 390 MHz experimental GPU setting. |
| Approx. 60 fps physical display | Verified in sustained scroll windows without VNC clients; not every workload, not a long thermal soak. |
| VNC viewer attached | Full-copy fallback restores automatically; measured ~55 fps. Remote RFB handshake/visual/input acceptance is future work. |
| Hardware Vulkan | Driver loads for 64-bit and 32-bit; GPU buffer copy/readback is bit-exact. Vulkan API ceiling 1.1.131; games/DEQP/swapchain not validated. |
| Daily readiness | Experimental only. Network/telephony/camera/audio/GPS, long uptime, suspend and production security are not certified. |
| Rollback | Source/rc/patch rollback for individual layers is documented. Original t195 userdata was heavily modified in place; a full revert requires restoring a clean rootfs and older boot, not one command. |

### What changed

1. **Firmware/DTB and input.** Built the Linux 7.3.8 MT6765 tree for 6 GB RAM, added the reboot-mode node needed for real recovery restarts, disabled framebuffer console so logs no longer cover the UI, restored the reboot-mode syscall path, and ported the Novatek SPI touch driver so it re-downloads firmware after the display driver resets the shared touch IC.
2. **Vendor PowerVR kernel DDK.** Loaded the clean Silex Rogue DDK kernel module with `.gnu.linkonce.this_module` size adapted to the lockdep kernel, added a small compatibility module for two missing symbols, cleared `dma_io_tlb_mem` only for the GPU device to bypass LK's forced SWIOTLB bottleneck, removed four 7.3-only dma-buf lock assertions that reject the older DDK, and added a narrowly scoped write-back alias with explicit cache invalidation for read-only display capture.
3. **Vendor userspace and Android.** Installed the missing 64/32-bit PowerVR EGL/GLES/gralloc closure and early GPU loader, fixed `/system/vendor`, and interposed GED allocation so gralloc places a valid DMA-BUF descriptor where Redroid's HWC/VNC bridge expects one.
4. **Display capture optimization.** Replaced the slow path with cached DMA-BUF mappings, a persistent copy pool, fused NEON conversion, direct-to-RfbServer copies, an asynchronous `/dev/fb0` mirror thread and connection-aware skipping of the unused RFB pixel copy when no viewer exists.
5. **Hardware Vulkan.** Selected the already-present vendor Vulkan HAL instead of SwiftShader, installed the missing 32-bit `libufwriter.so` and HAL, and verified real GPU command execution in both ABIs with a native probe.

Exact code, input hashes, measured values and caveats are in [docs/83](docs/83-linux738-powervr-gles-vulkan-milestone.md). Vendor firmware/libraries and boot images are not redistributed here.

### Repository map

| Path | Contents |
|---|---|
| [docs/83-linux738-powervr-gles-vulkan-milestone.md](docs/83-linux738-powervr-gles-vulkan-milestone.md) | Current T203 report: display, GLES, Vulkan, fps measurements, configuration, limits and rollback. |
| [tools/t203-powervr/](tools/t203-powervr/README.md) | Final display shim C source, benchmark helper, GED interposer, Vulkan hardware-copy probe, and version-specific kernel/module patch scripts. |
| [docs/assets/t203/](docs/assets/t203/SHA256SUMS) | Final live fb0 capture used as evidence and its SHA-256. |
| [docs/82-t195-overnight-daily-candidate.md](docs/82-t195-overnight-daily-candidate.md) · [tools/overnight/](tools/overnight/README.md) · [docs/assets/t195/](docs/assets/t195/SHA256SUMS) | Archived Linux 6.12 T195/T196 stage: software VNC, guarded input, key crash/storage findings and HOLD limits. |
| [README-t195.md](README-t195.md) | The previous bilingual homepage preserved verbatim. Its black-LCD/software-only statements describe the earlier stack. |
| [docs/81-t169-android13-redroid-desktop.md](docs/81-t169-android13-redroid-desktop.md) · [tools/t169/](tools/t169/README.md) · [kernel/t169/](kernel/t169/README.md) | Retained T169 Linux 6.12.97 #150 Android 13 software-framebuffer milestone. |
| [HISTORY.md](HISTORY.md) · [docs/](docs/) · [patches/](patches/) · [scripts/](scripts/) · [refs/](refs/) | Earlier investigations, rejected approaches, offline checks and safety records. |

### Safety and offline checks

These are hardware experiments on one device and do not imply the patch scripts are portable to other kernels, DDK builds or phones. In particular, the binary module patch checks exact AArch64 instruction words, the ION cache exception is specific and experimental, and vendor licenses still govern the firmware and libraries. Only authored source, reports and a 90 KB fb0 PNG are committed here; raw logs, boot/firmware images, vendor `.so` files and device identifiers are excluded.

The T169 offline smoke tests remain available, and the T203 authored Python/shell sources can be syntax-checked without hardware:

```sh
python3 -m py_compile tools/t203-powervr/gpu/*.py tools/t203-powervr/kernel/*.py
bash -n tools/t203-powervr/display/t205-perf.sh
# Existing T169 POSIX-pty host bridge test
python3 tools/t169/host/test_posix_bridge.py
```

Cross-compiling the T203 C files needs an Android NDK; instructions are in [tools/t203-powervr/README.md](tools/t203-powervr/README.md). Offline checks establish syntax or mock behavior only, not a hardware result. Read [CONTRIBUTING.md](CONTRIBUTING.md) before contributing and never commit private logs, tokens, device serials or vendor binaries.

---

## 中文

**dandelion-6.12** 是 Redmi 9A（`dandelion`，MediaTek MT6762G/MT6765 系列平台、PowerVR GE8320、ARM64）Linux 实机 bring-up 证据记录。仓库名沿用 Linux 6.12 起点；当前最新实验里程碑是 **Linux 7.3.8 + Redroid 13**。早期 T169、隔夜 T195/T196 等报告都保留为历史。

### 最新里程碑 — 2026-12-26，T203

**原厂 GPU 渲染已经真正到达实体屏，硬件 Vulkan 也完成了实机命令验证。**

- **实体显示与触摸：** Linux 7.3.8 上恢复了 Novatek NT36525B SPI 触摸、真实面板复位后的固件重载、schedutil 八核调频和可工作的 DRM/fb0 显示路径。原厂 PowerVR GLES 渲染 Android 界面并镜像到实体屏；上方截图是最终运行态从 `/dev/fb0` 直接读回并解码的 Launcher 应用抽屉，**是帧缓冲证据，不是相机照片，也不是旧软件 VNC 截图**。旧报告“实体 LCD 仍黑”的描述仅属于之前的软件栈。
- **厂商 GLES 与实测帧率：** SurfaceFlinger/RenderEngine 实际报告 `Imagination Technologies / PowerVR Rogue GE8320 / OpenGL ES 3.2 build 1.13@5776728`。在没有 VNC 客户端观看的干净持续滚动测试中，两个连续 120 帧窗口分别达到 **59.996fps（2.000 秒）** 和 **59.017fps（2.033 秒）**；`gfxinfo` 记录 401 帧、6 帧卡顿（**1.50%**）、**Missed Vsync 0**，GPU 耗时中位/90 分位 **6/8ms**。它证明该持续滚动场景接近 60fps，不代表所有游戏、全部开机动画或长时间高负载都恒定 60。
- **VNC 连接态：** 用回环 TCP 客户端连接 5900 端口后，远程像素物化分支恢复，稳定窗口约 **54.95–55.27fps**，不把它称为稳定 60。该测试只验证连接计数与拷贝路径，没有进行完整远程 RFB 握手、画面编码或输入验收。
- **真实硬件 Vulkan：** 原厂 `vulkan.mt6765.so` 是 `PowerVR Rogue Vulkan Driver 1.13@5776728`，API 上限 1.1.131。补齐 32 位依赖并把 `ro.hardware.vulkan` 从软件 `pastel` 改为 `mt6765` 后，**64 位和 32 位进程都成功创建逻辑设备与队列，实际提交一次 1MiB 的 GPU `vkCmdCopyBuffer`，等待 fence 完成并读回全部 262,144 个输出字，错误为 0**；64/32 位分别约 **1.585ms/1.314ms** 完成。`cmd gpu vkjson` 也成功返回完整能力 JSON。**验证的是硬件传输命令执行，不等于 Vulkan 游戏、swapchain 呈现、DEQP 认证或长热稳定已经验收。**
- **最终状态与回退：** 最终 daily 配置为 Linux 7.3.8 `#212`（boot 镜像哈希 `98c757…bbb73d4`）、原厂 Rogue GLES/gralloc、`ro.hardware.vulkan=mt6765` 和 `redroid_fps=60`。最终启用每日配置后通过 UART 观察到 `compat_rc=0`、`silex_rc=0`、加载脚本明确不布防自动重启计时器，持续在线超过 150 秒无重启、无超时、无崩溃，未再进行会清除现场的重启。实验阶段的一次性内核定时器仍可让故障机自动回原厂 recovery，但 daily 故意不启用；回 recovery 可用串口 `RECOVER` 或正常硬件按键。软件 Vulkan `pastel` 是一行配置回退；原始 t195 userdata 已被大量修改，彻底回退必须恢复干净 rootfs 和旧启动镜像，没有单命令一键还原。

**详细资料：** [T203 技术报告（配置、数据、边界）](docs/83-linux738-powervr-gles-vulkan-milestone.md) · [新增源码与补丁说明](tools/t203-powervr/README.md) · [实拍式说明：本仓库发布的实体屏证据是 fb0 读回](docs/assets/t203/SHA256SUMS)

### 尚未证明 / 不属于本次成果

- 长期热稳定性、连续数百次冷启动、电池/充电、相机、音频、GPS、移动网络等完整日常子系统未认证；本项目仍是实验性 bring-up，不是量产固件、可刷 ZIP 或完整定制 ROM。
- 游戏兼容性、Vulkan swapchain 游戏帧率、DEQP 合规、120fps 等未验证；GPU 固定在实验性的 390MHz。
- VNC 有真正远程客户端时回退至约 55fps，且本次只用回环 TCP 验证连接状态，没有完整 RFB 查看器/输入验收。
- 性能数据采集于启用 `mt6765` 前的同一最终 kernel/GLES/shim；最终启用硬件 Vulkan 的启动另行确认了 RenderEngine 硬件 GLES、无 Fatal signal/SIGSEGV/SIGABRT/GPU timeout，但未重新执行 120 帧性能统计。
- 仓库不发布原厂固件、厂商 `.so`、boot 镜像、二进制内核模块、原始设备日志或私有标识。只公开自行编写的代码、补丁脚本、脱敏报告和一张 90KB 的 `/dev/fb0` 读回 PNG。早期 T195 首页原文保存在 [README-t195.md](README-t195.md)，其“LCD 黑屏/纯软件 VNC”只描述当时状态。
