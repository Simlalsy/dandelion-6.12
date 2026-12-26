# T203 PowerVR bring-up archive

This directory contains the authored source and version-specific patch scripts behind the 2026-12-26 Linux 7.3.8 / Redroid 13 milestone on the Redmi 9A (`dandelion`, MediaTek MT6765). The engineering record is [docs/83-linux738-powervr-gles-vulkan-milestone.md](../../docs/83-linux738-powervr-gles-vulkan-milestone.md).

## What is, and is not, here

Included: original C interposers/probes, an authored benchmark helper, and five maintained helper/patch scripts. Not included: kernel images, DTBs, `boot.img`, rootfs images, vendor `.so` files, firmware, signed/stripped `.ko` modules, device logs, serial numbers, deployment credentials or a turnkey flasher. The vendor GPU libraries and Silex kernel module remain under their own terms; only their identities and sizes are documented.

These are reproducible records of the build used for the measurements, not a portable installer. The scripts under `kernel/` and `gpu/` are archival and contain the lab build paths they were written for. Review and adapt them to your own source checkout before use. In particular, `patch_silex_noswiotlb.py` encodes exact AArch64 instructions and byte offsets for the DDK 1.13@5776728 module used in this experiment; it refuses to patch if the original instruction words do not match. Never apply it to another binary.

## Display readback

- `display/vnc_ahb_shim.c` (51,073 bytes, SHA-256 `4a4670cf306b96934dfdebffbd28c7c0fc77d6db86c5f3bdc1041e01579bd1e7`) is the final LD_PRELOAD shim for Redroid's `vncserver`. It maps vendor gralloc DMA-BUF handles, copies RGBA directly into the vendor RfbServer pixel buffer, optionally mirrors to `/dev/fb0` as opaque BGRA, and exposes the timing/statistics switches used for the measurements. The built ARM64 library had SHA-256 `83ab3c0ae1a457eb6be28886358d4ab9f228b302245730e78dc07ac83fd445e8` and is not committed.
- `display/t205-perf.sh` (SHA-256 `d2a91038163166b904e5378d1e35c941c61edee0b57dd3174c46a28822c3893c`) is the optional guest-side swipe/benchmark harness. It is not started in the final daily configuration.
- The final environment variables and ownership/mode requirements are in section "Final software configuration" of the report. `T203_SKIP_NO_CLIENT=1` is an optimization assuming libvncserver only consumes framebuffer pixels when a client exists; it rechecks the client iterator on each frame and restores the full copy when a client appears. Applications other than this Redroid VNC server must not inherit this shim.

## GPU interposition and vendor module compatibility

- `gpu/gedfdx.c` (SHA-256 `9ede8d5cd51bc366f75477c220ed9864f89b98da78abf3a54c71f4529f9487b4`) is a libc-free AArch64 interposer exporting `ge_alloc` and `ged_ge_alloc`. On mainline there is no `/proc/ged`; gralloc.rogue writes the GED return descriptor into `handle+12`, which Redroid HWC/VNC later reads. The shim duplicates an existing valid DMA-BUF descriptor from the vendor handle instead of returning `/dev/null`. It logs the first 24 calls' descriptor slots to `/data/local/tmp/t202-ge-dx.log`; remove that diagnostic block for quieter deployments. Built with Clang `--target=aarch64-linux-gnu -shared -fPIC -nostdlib -fno-stack-protector -O2 -fuse-ld=lld`; no libc NEEDED entries.
- `gpu/pad_silex_this_module.py` pads the older Silex module's `.gnu.linkonce.this_module` ELF section from 0x500 to the lockdep kernel's 0x540-byte `struct module`. Offsets in the common prefix were checked with pahole. This is an ABI experiment, not generally safe module porting.
- `gpu/patch_silex_noswiotlb.py` patches `MTKRGXDeviceInit` in that specific module to clear `dev->dma_io_tlb_mem` after setting the DMA masks. The LK boot chain forces `swiotlb=force`; without the bypass, gralloc DMA-BUF imports fail with `swiotlb buffer is full`. Only the GPU device is affected.

## Kernel changes

The Linux 7.3.8 lab tree also carries the earlier FDT override, reboot-mode, Novatek SPI touch and CPU identity bring-up. The GPU milestone adds:

- `kernel/patch_kernel_dmabuf_asserts.py` (SHA-256 `7e06868af0daa5ce3b7a8a9f8544ba9bc6b7dbe23f0a6b19fd23403992fbf1e8`): removes four `dma_resv_assert_held` debug assertions in `drivers/dma-buf/dma-buf.c` that the older DDK's locked import path trips in a lockdep build. This does not add locking; it only drops assertions on this experimental kernel.
- `kernel/patch_ion_cached_readback.py` (SHA-256 `de36cde4157a61f98ad0497066897842c6244fd6dbdcfc3f9a19e7eb24115ead`): in the mtk-ion compatibility layer, maps a **read-only**, 4,710,400-byte `vncserver` alias write-back instead of write-combining, and lets the explicit `DMA_BUF_IOCTL_SYNC` read path invalidate the GPU-written cache lines. Writable and unrelated mappings keep their prior attributes. This narrow cache-attribute exception is performance-critical and experimental.

## Vulkan hardware probe

`vulkan/t206-vk-probe.c` (SHA-256 `fb4f627aa862ff711542f6a35b3014b37a68683d7afa5672734f3878e77f34a8`) is the final v3 native Android probe. It links only public NDK `libvulkan` and `liblog`, enumerates the vendor HAL's physical device, creates a logical device and queue, allocates two 1 MiB device-local host-visible coherent buffers, writes a deterministic pattern to A, records `vkCmdCopyBuffer(A, B, 1 MiB)`, submits it, waits up to two seconds on a fence, invalidates B and checks all 262,144 output words. A zero error count verifies one real hardware transfer; it is not a graphics/game conformance suite.

```sh
# Example with Android NDK r29; output binary is not committed.
CC=$ANDROID_NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android33-clang
$CC -O2 -fPIE -pie -o t206-vk-probe vulkan/t206-vk-probe.c -lvulkan -llog
CC32=$ANDROID_NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/armv7a-linux-androideabi33-clang
$CC32 -O2 -fPIE -pie -o t206-vk-probe32 vulkan/t206-vk-probe.c -lvulkan -llog
```

On this device the 64-bit executable had SHA-256 `0ee3c11d57c26e0be330bacb162c97bc5cac8b31359dd46d86d8911e1ce53408` (17,400 bytes); the 32-bit executable had SHA-256 `8b2a54da1a7b5843ec31a1881eaf3d57742a38d1645e362ca1b369cdb1806d6a` (15,980 bytes). Expected stdout is logged with tag `T206VK`.

## Static publication checks

The Python sources parse with `python -m py_compile`; the benchmark shell script parses with `bash -n`. The three C files were compiled for ARM64 Android in the lab as described above, and the Vulkan probe was also built for ARMv7a. Offline syntax checks do not replace the device evidence. No private serial, bootstrap nonce, device provisioning identifier or raw device log is included in this directory.
