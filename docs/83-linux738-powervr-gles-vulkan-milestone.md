# Linux 7.3.8 on Redmi 9A: native display, touch, PowerVR GLES and verified hardware Vulkan

**Milestone date:** 2026-12-26  
**Device:** Xiaomi Redmi 9A (`dandelion`, MediaTek MT6762G/MT6765-class SoC, PowerVR GE8320, ARM64, 6 GB RAM)  
**Status:** experimentally usable Redroid 13 desktop with hardware acceleration; not a production firmware, custom ROM or flashable release.

This report supersedes the display, GPU and input boundaries in the T195 and T169 reports. Those earlier stages remain valid history: the physical LCD was black and rendering used software paths. The Linux 7.3.8 bring-up described here has a working physical display path, a working Novatek touch path and vendor PowerVR acceleration.

## Result summary

| Area | What was observed on the device | Scope / limitation |
|---|---|---|
| Display | Real Android frames, including a full Launcher app drawer, appeared on the physical LCD. | Verified with `/dev/fb0` framebuffer captures and user observation; the committed PNG is a framebuffer readback, not a camera photograph. |
| Touch | Novatek NT36525B SPI probe, firmware load and input events worked; touching the real panel produced Android interaction. | Requires rearming after the panel driver resets the shared TDDI; Linux 7.3.8 driver hooks handle that handoff. |
| CPU | Eight Cortex-A53 cores exposed through schedutil DVFS clusters up to 2.3/1.8 GHz. | Mid-range workload evidence, not a prolonged thermal certification. |
| GPU rendering | Vendor Imagination PowerVR Rogue GLES 3.2, Rogue DDK 1.13@5776728, actually rendered SurfaceFlinger/application frames. | No ANGLE/SwiftShader for the evaluated GLES path. |
| Physical-display rate | Sustained swipe/scroll scene reached **59.996 and 59.017 fps** in two consecutive 120-frame windows. | No VNC viewer attached; approximately a four-second steady active window inside a 720×1600@60 configuration. |
| VNC-attached rate | A loopback TCP client on port 5900 restored the full RFB pixel copy; steady windows measured **54.95–55.27 fps**. | Connection-state and copy-path validation, not a full remote-viewer handshake or picture-quality test. |
| Vulkan | Stock `PowerVR Rogue Vulkan Driver 1.13@5776728` was loaded by the public loader in **both 64-bit and 32-bit** processes. Each executed a real 1 MiB GPU buffer copy and returned a bit-exact pattern to the CPU. | Vulkan API 1.1.131. Transfer submission verified; swapchain presentation, DEQP, games and heavy shaders are not claimed. |
| Recovery | Guarded experiments used a one-shot kernel timer that uploaded kernel text and rebooted to stock recovery without physical key presses. | The shipped daily configuration deliberately does not arm the timer. Manual UART `RECOVER` remains available. |

## How the system was assembled

### Linux 7.3.8 and the safe boot environment

The earlier Linux 6.12 line established a working hardware baseline. The accelerated stack moved to the `meowchik69/linux-dandelion-mainline` / MT6765 Linux 7.3.8 tree and a 6 GB DTB capable of booting Redroid. The mobile kernel uses a bring-up FDT override so that the same RAM-loaded FDT rules are present on every boot.

Milestones in the public kernel configuration include:

- a `syscon-reboot-mode` node mapping recovery to boot mode 2; without it, kernel restarts were ordinary Android restarts;
- framebuffer console disabled while keeping DRM fbdev emulation, so kernel printk does not cover the Android image on the shared framebuffer;
- Novatek touch driver based on the working 6.12 SPI implementation, with weak panel prepare/unprepare hooks so the touch firmware is redownloaded after DRM resets the shared TDDI;
- MediaTek CPU DVFS and a corrected SoC identity binding. Runtime reports Helio G25 / MT6765G while the vendor-facing board properties retain the MT6762 family naming. `/proc/cpuinfo` reports `Hardware: MT6765G` and the model is `Xiaomi Redmi 9A`;
- a one-shot `/dev/t133_return` lab watchdog retained from the earlier tree only for guarded boots. Writing 120000 arms one reboot; there is no cancel path, so the final daily loader deliberately does not arm it.

The production init binary from the 6.12 baseline was left untouched. The accelerated boot's ramdisk uses a copy with the Redroid frame-rate default changed from 15 to 60; a 60 Hz mode change was independently visible in `dumpsys display`, and the frame statistics below were collected at `ro.boot.redroid_fps=60`.

### Vendor PowerVR kernel DDK

The mainline `drm/imagination` driver is not the interface expected by the Redmi 9A's vendor GLES/Vulkan user-mode libraries. The working path instead uses the vendor Rogue DDK kernel module supplied in the Silex release for MT6765 (`pvrsrvkm.ko`, DDK 1.13@5776728) with the stock `rgx.fw`/`rgx.sh` firmware embedded in the kernel image.

Four compatibility problems were isolated and fixed for this experimental kernel:

1. **Module layout.** Silex's module was built against 7.1.0 with a non-lockdep `struct module`. The 7.3.8 lockdep kernel requires a 0x540-byte `.gnu.linkonce.this_module`; the common prefix was compared with pahole and the original 0x500-byte section padded. `pvr7_compat.ko`, rebuilt against the target kernel, supplies two missing symbols: `dma_fence_enable_sw_signaling` and `warn_bogus_irq_restore`.
2. **Forced SWIOTLB.** LK passes `swiotlb=force`. Large gralloc DMA-BUF imports exhausted the bounce buffer and returned `PVRSRV_ERROR_INVALID_PARAMS`. The module patch clears only the GPU device's `dma_io_tlb_mem` after setting its DMA masks. The clean vendor module then stopped producing GPU command timeouts.
3. **Lockdep-only dma-buf assertions.** Four `dma_resv_assert_held` checks in 7.3 fired because the older DDK imports already-locked buffers. They were removed in the lab kernel; no new locking was introduced by that patch.
4. **Uncached readback throughput.** The display snapshot engineering had to read roughly 100 MB/s per core from write-combined DMA-BUF mappings. A narrow kernel/ION change maps only the read-only 4,710,400-byte vncserver alias write-back and invalidates cache lines on the explicit DMA-BUF sync-read boundary. Writable and other mappings retain their previous attributes.

The vendor module and firmware are not redistributed in this repository. The exact patching aids are in [tools/t203-powervr/gpu](../tools/t203-powervr/gpu) and [tools/t203-powervr/kernel](../tools/t203-powervr/kernel), with provenance and warnings in the [T203 tools README](../tools/t203-powervr/README.md).

### Vendor EGL, GLES, gralloc and Vulkan user space

The Redroid guest originally selected ANGLE over SwiftShader for EGL and `pastel` for Vulkan. Mixing that software stack with vendor gralloc handles caused faults and did not provide hardware acceleration.

- Stock 64-bit and 32-bit PowerVR EGL/GLES/gralloc libraries were added from the device's Android 13 vendor payload, together with the 32-bit closure required by the secondary zygote. A missing `/system/vendor` path component was restored as a symlink to `/vendor`; without it, libIMGegl silently failed to find its GLES libraries while building EGL configs and later crashed in `IMGeglChooseConfig`.
- The stock PowerVR GED bridge expects `/proc/ged`, provided by a vendor kernel driver that is not running here. gralloc.rogue stored the failed `-1` from `ge_alloc` in a field later treated as a file descriptor. The small interposer in [tools/t203-powervr/gpu/gedfdx.c](../tools/t203-powervr/gpu/gedfdx.c) duplicates the real DMA-BUF descriptor already in the vendor handle. This fixed invalid-fd binder errors and allowed vendor gralloc buffers to be allocated.
- `ro.hardware.egl=mtk`, `ro.hardware.gralloc=rogue`, and finally `ro.hardware.vulkan=mt6765`. The GPU is brought up early with `pvr_apm=0 pvr_rate_mhz=390`; fixed 390 MHz is an experimental setting, not a claim that higher DVFS states were tested.

### Making the real GPU output visible

The stock vendor GLES driver rendered correctly, but the existing Redroid VNC bridge expected a different gralloc layout. There were three distinct obstacles, each addressed separately:

- Redroid HWC/RfbServer treats offset +12 of the vendor private handle as the dma-buf fd. With the GED interposer above, that slot becomes a valid duplicated descriptor. The shim recognizes the vendor handle's raw width/stride signature and resolves the actual display geometry as 720×1600, 736-pixel stride.
- Reading the uncached display dma-buf from the CPU cost about 48 ms for 4.6 MB. The final shim uses a cached read-only mapping with explicit sync, a persistent pthread copy pool, a fused NEON channel-reorder/opaque-alpha path, direct copy into RfbServer's pixel buffer after `glReadPixels`, and a separate low-priority asynchronous mirror thread for `/dev/fb0`.
- The benchmark harness and debugging probes were themselves heavy. Device Info and hardware-audit applications were force-stopped for measurements, verbose per-frame disk logging was gated off, and the benchmark service was disabled in the final daily configuration. Rendering improved from initial GPU-enabled ~15 fps, to mid-40s after a clean capture path, to a few percent below 60 with asynchronous mirroring.

The VNC server still materializes pixels for remote clients. When its client iterator reports zero connections, the final shim skips only that unused RFB pixel-buffer copy; it still mirrors every frame to the physical framebuffer. If any client is present, or the iterator API is unavailable, it performs the full copy. The loopback-client experiment confirmed both branches at runtime.

The underlying readback path remains an LD_PRELOAD interposer tailored to Redroid's vncserver/libvncserver. It is not a generic Android GPU driver for arbitrary configurations. Source is [vnc_ahb_shim.c](../tools/t203-powervr/display/vnc_ahb_shim.c); the final environment is recorded below.

## Performance evidence

Measured resolution was 720×1600 at a 60 Hz display configuration on the real GPU. The benchmark issued repeated vertical swipe gestures through Android input and collected `gfxinfo`, `/dev/fb0` and counter snapshots every captured frame. The 60 fps result is a sustained active-scene measurement, not a claim about idle frames, boot animation, every launcher animation or every game.

| Capture path near final stack | Result |
|---|---|
| Initial vendor GPU path, uncached mono-thread CPU readback | ~15 fps; 56 ms frame, ~48 ms DMA-BUF copy |
| 8 threads per frame, still uncached | ~26 fps |
| Cached alias + syscall/sync, threads created per frame | ~31–33 fps |
| Persistent 8-thread pool + parallel copy/color conversion | ~43–51 fps depending on diagnostics |
| Deferred zero-intermediate copy, async NEON mirror, priority tuning, quiet logging | ~55–58 fps with full RFB pixel copy |
| Final zero-client RFB skip enabled; no viewer connected | **59.996 and 59.017 fps** in the measured steady windows |

Final clean no-client run (`mod40` in lab records):

- frame statistics service: `frames=600 elapsed_ms=2000 fps_milli=59996 avg_copy_us=131`; then `frames=720 elapsed_ms=2033 fps_milli=59017 avg_copy_us=44`.
- `gfxinfo`: total frames 401, janky frames 6 (**1.50%**), missed Vsync **0**, GPU 50th/90th percentile **6/8 ms**. These counters cover the instrumented benchmark window, not the entire boot.
- target CPU scheduler was schedutil, high cluster reported 2300 MHz, low cluster 1179 MHz at snapshot.

With a loopback TCP connection to the device's port 5900 held open during the measurement, the full materialization branch resumed: steady windows measured `fps_milli=54948 avg_copy_us=2580` and `fps_milli=55270 avg_copy_us=2514`; `gfxinfo` showed 381 frames with 38 janky (9.97%) and missed Vsync 3. This is slower than the physical-only path and is not described as stable 60. The connection was a raw TCP client used to exercise client counting, not a completed RFB authentication/encoding/viewer session.

A representative physical framebuffer capture from the final path is committed at [docs/assets/t203/framebuffer-app-drawer.png](assets/t203/framebuffer-app-drawer.png). It was decoded from a 4,608,000-byte `/dev/fb0` dump during the live run and shows the Launcher app drawer, status bar and navigation bar. Its SHA-256 is `adbd87d4ee5492a1d5fe2ac6cda190751152d1d4e31d18b2fa748277b51cd7c3`; [the checksum list](assets/t203/SHA256SUMS) records it. It is software framebuffer readback, not a physical-panel photograph.

## Hardware Vulkan result

The stock vendor image already contained a real PowerVR Vulkan HAL. Earlier reports saying “Vulkan is SwiftShader” described the Redroid-selected configuration at that time. The final daily configuration selects the vendor HAL and retains `pastel` only as a rollback.

- 64-bit HAL: `hw/vulkan.mt6765.so`, 670,576 bytes, SHA-256 `8f60d06a54cf01465049cf59df078bd2f19b8d1ce81b13880cd7e55c1f255dfa`.
- 32-bit HAL: `hw/vulkan.mt6765.so`, 519,932 bytes, SHA-256 `32e43b2cb3f01777efe12f608a375d20a8a7b9f23c3e5befb63ba31ee44517fe`.
- Both identify as `PowerVR Rogue Vulkan Driver`, `IMG Rogue Vulkan HAL`, Imagination Technologies, SONAME `vulkan.mtk.so`.
- The missing 32-bit `libufwriter.so` was installed with its closure; the 64-bit copy was already present. These vendor binaries are not included in the repository.

The native probe [tools/t203-powervr/vulkan/t206-vk-probe.c](../tools/t203-powervr/vulkan/t206-vk-probe.c) uses the public NDK Vulkan loader and does the following:

1. creates an instance and enumerates physical devices;
2. selects the PowerVR device and creates a logical device plus a graphics/compute/transfer queue;
3. allocates two 1 MiB buffers in host-visible, host-coherent, device-local memory (type flags `0x7`);
4. writes `0xA5000000 ^ word_index` to buffer A from the CPU, flushes it, records `vkCmdCopyBuffer(A → B, 1048576)` into a primary command buffer and submits it to the queue;
5. waits up to two seconds on a fence, invalidates B and compares all 262,144 output words.

Observed output:

| Measurement | 64-bit process | 32-bit process |
|---|---|---|
| Loader | `/system/lib64/libvulkan.so`, version 1.3.0 | `/system/lib/libvulkan.so` |
| `vkCreateInstance`, `vkCreateDevice` | success | success |
| Device name / API | `PowerVR Rogue GE8320`, 1.1.131 | identical |
| driverVersion / vendorID / deviceID | `0x00582558` / `0x1010` / `0x22104018` | identical |
| Queue families / device extensions | 2 queues in family 0, flags 0x7; 51 extensions | identical |
| Buffer and memory allocation, bind, map, flush | all success | all success |
| `vkQueueSubmit` and `vkWaitForFences(2 s)` | success; fence signalled after **1,585 µs** | success; after **1,314 µs** |
| CPU readback of B after GPU copy | **0 mismatches**, first `0xa5000000`, last `0xa503ffff` | **0 mismatches**, same values |
| Result | `T206_VK_PROBE done pass=1 gpu_copy_errors=0`, rc 0 | identical, rc 0 |

`cmd gpu vkjson` also returned success and produced valid 38 KB JSON. `VK_KHR_driver_properties` reports driver name `PowerVR Rogue Vulkan Driver`, driverInfo `1.13@5776728`, driverID 7, conformance version 1.1.1.3. Reported extensions include `VK_KHR_swapchain`, `VK_KHR_push_descriptor`, `VK_KHR_sampler_ycbcr_conversion`, `VK_KHR_maintenance1/2`, 16-bit storage, float16/int8 shader features and variable pointers. The driver's maximum Vulkan API version is 1.1.131.

The same boot still initialized RenderEngine with vendor `Imagination Technologies / PowerVR Rogue GE8320 / OpenGL ES 3.2 build 1.13@5776728`; GLES loading succeeded twice with zero failures and ANGLE loading remained zero. Logcat counts for Fatal signal, SIGSEGV, SIGABRT, stack corruption and GPU timeout were zero in the dual-ABI acceptance run. Six allocations of the vendor gralloc self-test format `(4×4, format 54, usage 932)` returned error 7, the same benign probe-format noise seen in earlier GLES runs; no application-sized allocation failed.

Limits: this is a hardware transfer-command verification and driver capability enumeration. It does not prove a Vulkan swapchain-backed game runs correctly, nor DEQP compliance. `dumpsys gpu` reported no HWUI processes using Vulkan because the evaluated UI uses vendor GLES. The performance table above was measured before changing only `ro.hardware.vulkan` from `pastel` to `mt6765`; the final Vulkan-enabled boot was separately checked for stable startup and hardware GLES, but 120-frame statistics were not rerun in that final state. Vulkan API 1.2/1.3 device features are not claimed.

## Final software configuration

Final experimental daily state, as observed after deployment:

| Layer | Final setting / identity |
|---|---|
| Boot image | Linux 7.3.8 `#212 SMP PREEMPT`, lockdep-enabled lab kernel, 67,108,864-byte boot partition image, SHA-256 `98c7570722dc6d82f28fad80e915b905f4d55b0536576b10e6b276f29bbb73d4` |
| Display/touch | DRM mediatek fbdev + vendor fb0 mirror; Novatek touch driver with panel prepare/unprepare hooks |
| GPU kernel | Silex DDK 1.13@5776728 module with size/ABI compatibility and GPU-only SWIOTLB bypass, plus `pvr7_compat`; firmware from vendor DDK |
| EGL / GLES | Vendor `libEGL_mtk`, `libGLESv1_CM_mtk`, `libGLESv2_mtk`, `libIMGegl` and dependency closure copied into `/vendor/lib64` and `/vendor/lib`; `/system/vendor -> /vendor`; `ro.hardware.egl=mtk` |
| gralloc / GED | Vendor `gralloc.rogue`, `libgralloc_extra`, `libged`, `libgpud`; GED interposer SHA-256 `f3dda8464ba9178e22766f9595e81b2982a165c33c624af2ca4ddc3953afddee`; `ro.hardware.gralloc=rogue` |
| Vulkan | Vendor `vulkan.mt6765.so` 64/32-bit and `libufwriter.so`; `ro.hardware.vulkan=mt6765`; historical rollback `pastel` |
| Frame rate | `ro.boot.redroid_fps=60`, patched ramdisk init; original production init hash preserved in lab records |
| Display shim | final library SHA-256 `83ab3c0ae1a457eb6be28886358d4ab9f228b302245730e78dc07ac83fd445e8`, 32,824 bytes; source in `tools/t203-powervr/display` |
| Loader | final daily script SHA-256 `4294bc30e8fd1dc0252135f7e1b655a3c73c510768aa01c6b69fe708a0b7318e`; loads compatibility/GPU modules, logs, chmods device nodes, does **not** arm the automatic reboot timer |

Final vncserver environment (owned by root, loaded into the vendor VNC service):

```text
LD_PRELOAD=/vendor/lib64/libt202_gedstub.so:/vendor/lib64/libvnc_ahb_shim.so
VNC_SHIM_MODE=direct
T203_DEFER_RFB=1
T203_ASYNC_MIRROR=1
T203_MIRROR_NICE=10
T203_NICE=-15
T203_TIMING=0
T203_SKIP_NO_CLIENT=1
```

`T203_STATS=1` exists only for bounded counter collection and is absent from the final daily rc. The optional `T205` performance service and the Vulkan probe service are disabled. After final deployment the UART monitor showed module load success and `end daily (no reboot timer armed)`; the device stayed in Android with a live heartbeat for more than 150 seconds of observation, with no kernel timeout, reboot marker or serial error. It was not rebooted between that observation and the close of this work. This is a short liveness check, not a long-duration or thermal soak result.

## What is verified, and what is not

**Verified on hardware:**

- physical LCD displays real Android UI frames driven by the vendor GPU stack;
- touchscreen input works with the shared panel/TDDI reset handoff;
- vendor GLES initializes SurfaceFlinger/RenderEngine and application rendering;
- vendor gralloc allocates buffers through a valid DMA-BUF descriptor path;
- physical-display path reached ~60 fps in the scoped sustained-scroll benchmark without a VNC viewer;
- 32-bit and 64-bit vendor Vulkan HALs initialize a logical device and execute a GPU→GPU transfer whose result is read back exactly;
- guarded lab boots return to stock recovery without physical keys; final daily mode is designed not to arm that timer.

**Not established:**

- long-duration stability, thermal throttling behavior, repeated cold-boot stress, battery/charger behavior or camera/audio/GPS readiness;
- Vulkan games, DEQP, swapchain presentation, heavy shader workloads or stable 60 fps under Vulkan rendering;
- 60 fps in every app/game or throughout the whole boot. Idle windows naturally produce no new frames;
- stable 60 fps with a real remote VNC viewer attached; the full-copy path measured ~55 fps with a loopback client;
- complete RFB authentication/encoding/viewer or remote input acceptance under the final shim;
- production security or redistribution rights for vendor firmware/libraries. The published sources are an engineering record; vendor binaries remain subject to their original terms;
- a one-command rollback to the original t195 userdata. The working partition was extensively modified in place. The raw guarded rootfs, individual vendor backups and clean prior milestones remain separate lab artifacts; full rollback means restoring a clean rootfs and previous boot, whereas reverting only the display shim or Vulkan selection is straightforward.

This is an experimental bring-up result assembled without requiring physical key presses during automated GPU tests: guarded runs rebooted themselves through the one-shot kernel timer, and logs were collected through recovery ADB. The final daily configuration removes the timer to keep the desktop running. To return to recovery from daily mode, the serial monitor can issue the existing authenticated `RECOVER` command while USB ACM is alive, or the user can use normal hardware recovery controls.

## Reproducibility and publication boundary

Committed here: this authored report, the final framebuffer capture and its hash, final display shim source, benchmark helper, GED interposer, probe source and exact patch scripts with their hashes. See [tools/t203-powervr/README.md](../tools/t203-powervr/README.md) for compile hints and warnings.

Deliberately excluded: boot images, DTB blobs, compressed kernel images, firmware (`rgx.fw`, `rgx.sh`), vendor PowerVR/MTK libraries, signed or binary-patched kernel modules, raw `dmesg`/logcat/kmsg, UART logs, recovery bootstrap nonces, device serial/COM identifiers, provisioning/crypto identifiers, local deployment configuration and account data. Their hashes/sizes above allow a reader with a lawful matching vendor payload to identify the exact inputs used. The repository's historical docs and tools remain unchanged; [README-t195.md](../README-t195.md) is the previous homepage preserved verbatim for history.

## 中文摘要

2026-12-26 的这次里程碑在真实 Redmi 9A 上完成了软件栈到硬件 GPU 的切换。此前 Linux 6.12 阶段的触摸、储存和软件显示成果保留为历史；当前实验系统使用 Linux 7.3.8、MediaTek 调频、原厂 PowerVR Rogue DDK 1.13、64/32 位原厂 EGL/GLES/gralloc/Vulkan 用户态库，以及修正后的帧缓冲镜像路径。

- 实体屏已经显示真实 Android 界面，触摸屏也能操作真实面板；本仓库提交的是从 `/dev/fb0` 实时读回的图像，明确不是相机照片，也不是早期软件 VNC 截图。
- 在无 VNC 客户端的持续滚动测量中，两个连续 120 帧窗口分别达到 **59.996fps** 和 **59.017fps**；`gfxinfo` 为 401 帧中 6 帧卡顿（1.50%），Missed Vsync 为 0。该结论限于所测持续滚动场景，不外推为所有游戏或整段开机过程恒为 60fps。
- VNC 有客户端时仍须生成远程编码所需的像素数据，回环客户端测试显示约 **55fps**，并非稳定 60；零客户端优化只在没有人观看 VNC 时跳过无用的远程缓冲拷贝，实体屏镜像始终继续。
- 原厂 `vulkan.mt6765.so` 是真正的 `PowerVR Rogue Vulkan Driver 1.13@5776728`。将其从软件 `pastel` 切换到 `mt6765` 并补齐 32 位依赖后，64 位和 32 位程序都成功创建 `PowerVR Rogue GE8320` 逻辑设备、提交一次 1MiB 的 `vkCmdCopyBuffer`，并在 1.6ms 内完成；全部 262,144 个字读回无误。**这证明真实硬件 Vulkan 命令执行，不等同于 Vulkan 游戏、swapchain、DEQP 或长热稳定已经验收。**
- 最终 daily 状态关闭了自动回退计时器和全部测试探针，串口实测加载成功并持续在线，未自行重启。实验阶段的自动回 recovery 依赖一次性内核定时器，这项能力仍然保留，但最终日更配置故意不启用；需要回到 recovery 时可通过串口 `RECOVER` 或正常硬件按键。
- 当前仍是实验性 bring-up，不是量产固件或可刷 ROM。原始 t195 userdata 已被大量修改，不存在单命令彻底回滚；可回退的里程碑是本机实验镜像。Vulkan 回退只需把配置改回 `pastel`。原厂固件与厂商闭源库不在本仓库分发；本仓库新增的是可公开审查的报告、实测证据与作者自行编写的源码/补丁脚本。本次没有进行长期热测、游戏兼容性、相机/音频/GPS 或生产安全性认证。
