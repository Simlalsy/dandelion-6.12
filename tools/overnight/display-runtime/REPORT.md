# T172 — Redroid raw gralloc handle normalization for host-visible VNC

## Result

Implemented and cross-compiled a deployable correction to the T170/T172 `LD_PRELOAD` candidate. Nothing was flashed, rebooted, injected, or changed on the phone or original/deliverable rootfs by this worker. The frozen diagnostic `.so` and its raw image are preserved. The corrected candidate is separate under `final/`.

## Confirmed failure and bounded fix

Live diagnostic output on r4/r5 (`F:\9a\work\t171-lead\r5-diag-run1.log`) reports:

`DMA-BUF rejected parsed: width=4612096 height=0 fourcc=0x34324241 fd=12 offset=0 pitch=88 seen=0x3f terminated=1`

Raw vendor attributes: width `0x466000`, height `0`, fourcc `0x34324241` (ABGR8888), plane fd `12`, offset `0`, pitch `0x58` (88), terminated with `EGL_NONE`.

Vendor disassembly shows the RFB path receives a 64-byte handle from HWC and passes that buffer directly to `eglCreateImageKHR`. Redroid's gralloc handle places the fd at `+0xc`, allocation size at `+0x18`, a zero word at `+0x1c`, and allocator PID at `+0x28`. The vendor code consumes those three words as width, height, and pitch. The measured tuple therefore means allocation=4,612,096 bytes, zero, allocator PID 88—not frame geometry.

The corrected shim keeps the same exported ABI. It accepts only the observed raw-handle signature: ABGR8888, valid fd/offset, generic dimensions invalid, height zero, nonzero pitch <= 1,048,576 bytes, and width beyond the 8,192-pixel maximum valid dimension. It reads `ro.boot.redroid_width` and `ro.boot.redroid_height` using `__system_property_get`, derives pixel stride `(width + 1) & ~1`, pitch `stride * 4` bytes, and rejects unless the derived rows plus offset fit within the raw width field (the allocation byte count). On that signature it normalizes to `720x1600`, pitch `2880`, stride `720` px. Missing boot properties, insufficient allocation, or zero/fake pitch are rejected and forwarded unchanged. Already-valid dmabuf geometry is still parsed by the original path.

Normalized frames enter the existing CPU readback path: CPU-readable Redroid memfd is mmap'd and copied into vendor's RFB framebuffer; fake EGLImage cookie, dummy GPU draw bypass, and `glReadPixels` CPU service remain unchanged. This is the T170 design with corrected geometry.

## Evidence before hardware activation

- Final target `.so`: 17,432 bytes, ELF64 AArch64 shared object, BIND_NOW, no text relocations, no SONAME conflict; imports only libc/libdl/liblog facilities. No AHardwareBuffer symbols are linked directly (optional backend loads libandroid lazily). No new dependency.
- Host preload mock tests: 2,254 checks, 0 failures. Added direct and AHB paths for exact captured raw tuple; verified normalized dimensions, source-row padding exclusion, and every AHB output pixel against source pattern. Added rejection regressions for missing width, missing height, too-small allocation, and zero pitch.
- Rootfs installation verified by debugfs readback in `final/evidence/`.

## Artifacts

See `final/manifest.json` for final hashes and paths.

- Final `.so`: `final/build/libvnc_ahb_shim.so`, 17,432 bytes, SHA256 `487de26aeb92efa77add225f28711fc1bb3eacc807308ab30c34b7d9da6cae54`.
- Corrected raw rootfs: `final/rootfs/t172-vnc-fix-root.img`, 3,444,244,480 bytes, SHA256 `de8232d8df16d0b13ea3ab1860a6100b1c82ad5da7c97c6a0825ee225c4f6ab6`; `e2fsck -fn` clean and debugfs readback matched installed `.so` and rc.
- Corrected gzip: `final/artifacts/t172-vnc-fix-root.img.gz`, 714,460,813 bytes, SHA256 `66da3df534c062daff3c69119f4358122c46f422dec478a8c3beeacc512dd9f5`; `gzip -t` passed.
- Frozen diagnostic `.so` still SHA256 `2a84e5e86057c9cb38ac21ab2b4ef5f14d4e148cdc60d03cd4492c0f29918ad7`; diagnostic raw/gzip are unchanged under the parent T172 directory.

## Hardware activation and test

Optional quick test without rootfs replacement: hot-inject `final/build/libvnc_ahb_shim.so` into existing vendor.vncserver context (as lead did for diagnostic). Expected vendor log:

`VncShim : normalized Redroid gralloc handle: raw width=4612096 (allocation bytes) height=0 pitch=88 (allocator pid) -> 720x1600 pitch=2880 stride=720 px from ro.boot.redroid_width/height`

Then `direct CPU backend selected...` and bounded copy logs. Vendor still listens on loopback 5900 and input is unchanged. Reconnect an RFB client through the existing raw bridge and verify actual desktop pixels, not merely absence of `0x300c`. Send a touch/key and check visual response; capture clean initial desktop and post-input frames.

For an already-remounted/fresh test environment, install the `.so` at `/vendor/lib64/libvnc_ahb_shim.so` and make `/vendor/etc/init/vncserver.rc` match `final/rootfs-stage/vncserver.rc`: `setenv LD_PRELOAD /vendor/lib64/libvnc_ahb_shim.so`, `setenv VNC_SHIM_MODE direct`, preserving vendor.vncserver service and boot triggers. Or boot only our private candidate raw `final/rootfs/t172-vnc-fix-root.img`.

## Unresolved risks

Runtime correctness of post-normalization pixel path, pitch/stride, row order, and color is not yet hardware-verified. Assumption: gralloc's returned stride equals even-aligned width in pixels and rows are tightly packed; supported by gralloc disassembly but not yet visually confirmed. CPU AHB backend remains optional and unverified on phone; direct mode avoids that dependency. A correct-sized VNC image may still need client-side pixel-format correction if colors appear swapped. No phone or deliverable rootfs was modified by this worker.
