# Dandelion display handoff and Android graphics: T156–T162

**Redmi 9A · MT6762G / MT6765 family · Linux 6.12.97 · Android 13 (Bliss 16.9.6, SDK/VNDK 33)**

The physical panel showed the running kernel release through a single framebuffer inherited from the bootloader. **Android Settings has not been displayed on this kernel.** The separate Android init experiments, recovery GLES run and QEMU tests below are not one continuous boot. The original 4.19 system is the Android control.

[Selected results](../scripts/display/results.json) · [Linear gralloc](../scripts/display/linear.c) · [fb0 output](../scripts/display/panel.c) · [Cross-ABI test](../scripts/display/test.c) · [HWC2 client, link only](../scripts/display/client.cpp)

> [!WARNING]
> These are research results, not a ROM, a tested Android HAL replacement, or instructions to boot the phone. Multiple native-display trials required manual recovery. A Linux workqueue cannot protect a hang before the kernel or before PID 1 arms the timer. No watchdog-to-recovery guarantee has been established. Please do not flash a phone to investigate these questions.

## What would help

1. **Display handoff:** on MT6765, what ordering actually worked for quiescing LK's OVL/RDMA, assigning M4U/IOMMU ownership and enabling the first DRM commit? Is there a known-good example that distinguishes a bootloader handoff from a cold DSI panel reset? This device reports NT36525B BOE **Xinli**; Dijing and FT8006S commands are not interchangeable.
2. **Android userspace:** is there a demonstrated Android 13 ARM64/ARM32 CPU rendering path for a linear client target with no DRM render node and no JIT in SurfaceFlinger? We need native-buffer import, producer/consumer synchronization and a final frame, not only `eglInitialize` or a pbuffer.
3. **Buffer contract:** where should the first real AHB/mapper round trip be checked when using a gralloc0 backend with HIDL allocator 2.0, mapper 2.1 and composer 2.1? In particular, which stride/usage/lock assumptions do EGL and the composer make about a shared target? An example commit or a trace with sensitive data removed would help.

## Separate evidence streams

| Environment | Observation | Limit |
|---|---|---|
| Phone, [T139](68-t139-hardware-fresh-data-and-sigabrt-blockers.md) | Real Android init reached `init_user0` exit 0 with temporary RAM COW data. | Partial log; not a persistent storage fix. |
| Phone, [T144](70-t144-hardware-hwc-tombstone-and-constructor-root.md) | Vendor `hwcomposer.mt6765.so` aborts during static construction in `DispDevice::DispDevice()+872`; logs mention `/dev/mtk_disp_mgr`. Init then terminates SF and zygote. | Exact failed syscall/errno not captured. OMX and `vold` failures also need separate investigation. |
| Phone, recovery | ANGLE Vulkan-null + CPU SwiftShader drew eight 720 × 1600 offscreen frames, 37 draws/frame. Final RGBA and converted XRGB each matched 4,608,000 reference bytes. | No framebuffer access, AHardwareBuffer, system EGL, native fence or SurfaceFlinger. |
| Phone, T160 | A diskless PID 1 sampled `uname` at 555 ms and rendered the value on the physical panel. The observed build, time and version matched the journal and kernel banner. | No Android init or native DSI modeset. |
| ARM QEMU, T161 | NDK-built clients shared a DMA-BUF between ABI widths and exercised the HAL entry points. The final QMP snapshot matched every pixel. | Static clients, Unix sockets, virtual board. No HIDL service, Binder transaction or EGL. |
| T162 | A separate AArch64 client linked against the matching Bliss `libhwc2onfbadapter.so`. | No runtime result: the first harness exited before the QMP response; a subsequent isolation preflight rejected an inherited sysfs view. Testing stopped before a corrected run. Neither failure implicates the adapter. |

## Boot and display evidence

The stock boot-header DTB consumed by LK is different from the board blob Linux uses for unflattening. On the working path the header DTB is 126,985 bytes; the bootloader-provided early tree was 284,225 bytes, while the built-in Linux tree was 32,678 bytes. The override includes a generated `bringup_fdt_blob.h`. Rebuilding only the DTS does not refresh that header. Check the linked blob, not just a standalone DTB. See the [FDT handoff](18-runtime-fdt-t47.md) and [LK framebuffer patch](../patches/t96-dandelion-lkfb.patch).

| Trial | What changed | What was actually observed |
|---|---|---|
| T156 / v5 | A new 33,194-byte outer DTB, but a stale 32,678-byte built-in tree with DSI disabled. | No diagnostic handshake; BootROM VCOM later appeared around manual recovery. This was not a valid native panel test. |
| T157 / v6 | Restored the stock outer DTB and regenerated the inner tree. Verified 33,194 bytes at raw image offset 18,723,520. | No target serial or GO; no evidence of timer arming. Manual recovery. The new inner tree lacked USB peripheral role and reboot-mode bindings. |
| T158 / v8 | Restored `dr_mode = "peripheral"` plus the syscon reboot-mode child. Built-in tree 33,372 bytes. Diskless PID 1 was designed to arm before USB. | Still no handshake. Manual recovery. The accessible persistent console was an older build, not this trial. Reaching PID 1 on hardware is unproven. |
| T159 | Isolated changes in synthetic board trees and tested the control guest in QEMU. | No phone run. The virtual tests do not reproduce LK, DSI or the real USB controller. |
| T160 / build 145 | Kept native display consumers inactive and reused LK scanout. | One `simplefb` at `29:0`; no `/dev/dri` at sampling time. A visible live version page and a complete return log; recovery was subsequently observed. |

With dual-role MUSB in v6, an unspecified role can cause the MediaTek driver to return `-EINVAL` before registering the child. It explains a missing transport, **not** the sole cause of the unobserved boot. The v8 correction did not restore communication. Similarly, the absence of a display does not identify a specific driver stop. The v6 `drm_client_setup()` call compiled to an empty inline; do not assume automatic fbdev modesetting. Panel probe itself may still drive reset and backlight low. OVL and RDMA reset retry loops remain a teardown concern: freeing buffers or clocks while DMA might still be active is not a safe timeout fix.

### T160 physical observation

- Kernel `6.12.97-gf9211ef4472f-dirty`, `#145 SMP PREEMPT`, `aarch64`. `uname` reported the version; it was not embedded as a test string. The operator's photo showed `6.12.97`, `#145`, `AARCH64`, `555 MS` and the diagnostic-only label. The photo and raw logs are private.
- `simplefb`: 720 × 1600, 32 bpp, A8R8G8B8, pitch 2,944. Each of 1,600 writes covered only the first 2,880 bytes of its row. Read-back of 4,608,000 bytes matched, FNV-1a64 `2dbae872a8b212ad`. No page flipping was requested.
- The 783-byte journal had no dropped data; the 35,990-byte kernel log had 141 chunks and `crc32_le(~0) = 83cce105`. The 20 s kernel timer was armed before framebuffer access; timeout was logged at 21.471 s. `lk_crash` was reported both before and after this trial. That string is not proof of a kernel crash, watchdog rescue or a reliable recovery path.

## T161: reviewable software framebuffer prototype

The public C sources are the tested implementation. The build and QEMU entry points are repackaged for explicit external paths. Output hashes describe the original build, not a promise of bit-identical binaries under other host paths or toolchains.

- The legacy **gralloc 0.1** module allocates a linear buffer from `/dev/dma_heap/system` and exports one FD plus six fixed-width integers. Mapping addresses stay local. It checks the DMA-BUF filesystem, size, dimensions, stride and format, and rejects protected usage. CPU access is bracketed by `DMA_BUF_IOCTL_SYNC`. This is not a general-purpose allocator or a mapper 4 implementation.
- In the synthetic guest, a 64-bit process allocated the target. A 32-bit process imported it, wrote it and sent it back via `SCM_RIGHTS`. The 64-bit process re-imported it and issued `post`. BGRA8888, RGBX8888 and RGBA8888 all passed the guest checks. Source pitch was **3,072**, destination pitch **2,944**, visible width **2,880 bytes**. These values are not interchangeable.
- QMP independently confirmed 1,152,000 final pixels. Visible SHA-256: `d96eac1ce4e23d90d89d0c7f0462a0c6c03611cb0054691d5985a3f57b5cc8f2`. All 102,400 bytes of row padding and 11,739,136 bytes beyond the first frame retained their sentinels. Without the LK tag, the full 16,449,536-byte reservation remained untouched. Only the temporary embedded board slot was changed for the VM.
- This is a synchronous pixel copy. There is no hardware page flip, tear-free guarantee, working release fence or measured device frame rate. The 60.89 Hz value is a software timing input, not a measurement. The prototype is for offline review only.

### Offline inputs and commands

Use Python 3.10+, NDK r29 (API 33) and your own `android-13.0.0_r1` AOSP headers according to [the source and SHA-256 index](../scripts/display/headers.json). Pass `--headers` once per include root. Point `$NDK_BIN` at the NDK LLVM toolchain's `bin` directory. Set `$BUILD` and `$RUN` to paths that **do not exist yet**. The release check reproduced all five original ELF hashes locally, including the optional client. The result check below requires neither external headers nor a ROM or device. No script flashes a partition.

```sh
python3 -IB scripts/display/check.py
python3 -IB scripts/display/build.py --ndk-bin "$NDK_BIN" --headers "$HAL_INCLUDE" --out "$BUILD"
```

The historical QEMU run also required the private build 145 `Image.gz`, its matching embedded board DTB, kernel UAPI headers, Clang/LLD, QEMU system AArch64 and device-tree tools. The runner checks both kernel and DTB identities and will not accept an unrelated kernel. The test programs require the virtual-only device-tree marker. Use a fresh `$RUN` directory on Linux. This command is **not** a hardware test.

```sh
python3 -IB scripts/display/qemu.py --kernel "$IMAGE_GZ" --board "$BOARD_DTB" \
  --uapi "$UAPI" --programs "$BUILD" --out "$RUN"
```

T162 is a **link-only** review client, not a claim that vendor services run. Optionally add `--adapter "$BLISS_ADAPTER"` to the build command with the exact matching ARM64 library and the three additional indexed headers. Do not run the resulting PID 1 clients on a phone. No ROM, proprietary library, extracted root filesystem, raw log, device serial or experiment image is distributed.

## Android integration constraints

The locally reconstructed Android 13 vendor image matched the T144 composer service Build ID `7e5e4b15f95312676fa1bd296a56f845`. The [AOSP HWC loader](https://android.googlesource.com/platform/hardware/interfaces/+/refs/tags/android-13.0.0_r1/graphics/composer/2.1/utils/passthrough/include/composer-passthrough/2.1/HwcLoader.h) falls back to gralloc `fb0` only when the **module lookup fails**, not when the selected vendor module aborts in its constructor. The [fbdev adapter](https://android.googlesource.com/platform/hardware/interfaces/+/refs/tags/android-13.0.0_r1/graphics/composer/2.1/utils/hwc2onfbadapter/HWC2OnFbAdapter.cpp) expects a client-composited target. A successful `presentDisplay()` alone would not prove pixels were copied.

Bliss declares composer 2.1, allocator 4.0 and a 32/64-bit mapper 4.0. Its allocator/mapper use PVR. The Android 13 ARM64 [redroid](https://github.com/remote-android/redroid-doc) image inspected offline instead provides ANGLE, `vulkan.pastel`, allocator 2.0 and mapper 2.1 for guest rendering. The guest libraries are **not** a drop-in stack. The existing Bliss policy allows the allocator's system heap access and the composer's graphics device access in the static rule set examined. It does not grant `execmem` to SurfaceFlinger or bootanimation. Stock SwiftShader's CPU JIT is therefore a concern, not a measured denial on this phone. No security policy was changed. Advice on a supported non-JIT path is welcome.

## 中文摘要

红米 9A 通过 LK 留下的单帧缓冲，在真机上显示了从运行内核实时读取的 `6.12.97`。照片中的 `#145`、AArch64、555 毫秒与校验通过的回传一致。**这不是 Android 设置页**。真实 Android 初始化是另一组实验：临时 RAM 数据卷让 `init_user0` 通过，但厂商 HWC 在 `DispDevice` 静态构造时终止。早期原生显示尝试需人工恢复，不能以软件定时器保证早期挂死可恢复。

T161 只在无盘 ARM 虚拟板上验证了双位宽共享缓冲和行距转换。T162 已编译并链接到匹配的 Bliss 适配器，但运行验证未完成。希望协助核对两点：MT6765 从 LK 接管 OVL/RDMA 与 M4U 的安全顺序，以及在原有 SELinux 策略下无需即时编译的 Android 13 软件渲染路径。请提供代码引用、既有经验或脱敏记录，不需要刷机。
