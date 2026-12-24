# T169 — Android 13 desktop on Redmi 9A with Linux 6.12.97 `#150`

**Date: 2026-12-24. Status: hardware-verified lab milestone, not a flashable ROM.**

A Redmi 9A (`dandelion`, MT6762G/MT6765) booted an ARM64 Android 13 Redroid userspace environment on the experimental Linux `6.12.97` kernel. The final `#150` build reached `sys.boot_completed=1`. A small rootfs helper presented real Android-rendered frames to the kernel framebuffer, and RFB pointer input opened Gallery. This is the first Android desktop milestone in this repository; it builds on, and does not replace, the earlier real-init, storage, TEE and display records.

The environment is a **Redroid 13 lab rootfs**, not a custom Android build for dandelion. VNC video output is still black. Calls, SIM/modem service, audio, camera, Bluetooth and other phone hardware are not working claims of this milestone. There is no custom ROM, boot installer or flashable ZIP in this work.

## 中文摘要

2026-12-24，Redmi 9A 真机以实验性 Linux 6.12.97 `#150` 启动了 ARM64 Redroid 13 用户空间，日志确认 `sys.boot_completed=1`。桌面和 Gallery 画面经 `screencap | cap2fb` 写入内核 framebuffer；对应的 `/dev/fb0` 回读与截图像素逐字节一致。RFB 触摸注入经 `redroid vinput` 打开了 Gallery。VNC 视频输出仍为黑屏，当前没有可刷入的定制 ROM，尚不支持通话、SIM、蓝牙等手机功能。本目录只发布文本、补丁和小截图；大型内核、rootfs、boot 镜像及第三方二进制均未提交。

## Observed results

| Claim | Evidence from the hardware runs | Boundary |
|---|---|---|
| Android 13 reached boot completion | The final-run console records `sys.boot_completed=1` and `dev.bootcomplete=1`; Android init processes the `sys.boot_completed=1` action. The Settings screenshot independently shows Android 13. | Does not establish phone, camera, audio or Bluetooth functionality. |
| Android is running on Linux 6.12.97 `#150` | Settings displays `6.12.97-gf9211ef4472f-dirty` and `#150 Thu Dec 24 16:38:32 CST 2026`. The `#150` build log finished with `BUILD_RC=0`; its gzip payload is the kernel embedded in the final boot artifact. | `dirty` is meaningful: the build tree inherited uncommitted lab work. It is not an upstream-clean kernel. |
| The desktop reached the framebuffer | `cap2fb` reports a validated XRGB8888 720x1600 stride-2944 fbdev, an accepted raw `RGBA_8888` frame, 4,608,000 visible bytes written, padding untouched and presentation done. The desktop readback matched the screenshot exactly. | Presentation here uses Android's `screencap` and the inherited simple framebuffer. It is not native DSI/DRM scanout or a working VNC video path. |
| Touch injection opened Gallery | `redroid vinput` recorded `BTN_TOUCH DOWN` at `(220,1165)`, the Gallery launcher icon. Logcat records Launcher starting `com.android.gallery3d/.app.GalleryActivity`; Gallery became visible and the Gallery screenshot/readback followed. | Confirms the touch path through Redroid's VNC input bridge. It does not make VNC video or arbitrary apps/hardware work. |

The Android wall clock in these images and logs shows 2024-05-27 (the rootfs/RTC baseline); the captures and builds are from 2026-12-24. Do not use the device clock as capture provenance.

## Screenshot evidence

The three original PNGs are in [assets/t169](assets/t169), with [SHA256SUMS](assets/t169/SHA256SUMS). They are small, unmodified deliverables with no device serial shown.

| Kernel version `#150` | Desktop with Gallery icon | Gallery after injected touch |
|---|---|---|
| <img src="assets/t169/redmi9a-kernel-version.png" alt="Android 13 Settings showing kernel 6.12.97 #150" width="240"> | <img src="assets/t169/redmi9a-desktop.png" alt="Redroid Android 13 desktop with Gallery icon" width="240"> | <img src="assets/t169/redmi9a-gallery-after-touch.png" alt="Gallery crossed from launcher by touch" width="240"> |
| [PNG](assets/t169/redmi9a-kernel-version.png) · 104,486 B · `05cc0145b9b74bfd678931a8962cb8c96cb420a2249b9fbae4a7c7f8d8bf9553` | [PNG](assets/t169/redmi9a-desktop.png) · 749,514 B · `a06198d40e634a144aa6d40d36034c529a83644045543f44ee6348910bcd41ea` | [PNG](assets/t169/redmi9a-gallery-after-touch.png) · 27,802 B · `41019a7c6cdbb4fd7c001055a706b0833f696f5d9b12f56f99fed3205a3c7dfb` |

- **Kernel version:** Android version 13, security update August 5, 2023, and build `redroid_arm64-userdebug 13 TQ3A.230805.001.S1 eng.frank.20240527.132658 test-keys`. The displayed kernel is `6.12.97-gf9211ef4472f-dirty`, `#150 Thu Dec 24 16:38:32 CST 2026`. This is the exact Settings capture from the `t167-final-r1` hardware run.
- **Desktop:** 720x1600 home screen with Google search widget, Gallery icon, dock and navigation bar. The file is byte-identical to `screen-t360.png` captured by the `t168-int-r2` run.
- **Gallery:** 720x1600 Gallery Albums view with the Camera tile. The file is byte-identical to `screen-t105.png` from `t168-int-r2`; it is the visual result of the captured touch and Gallery launch below.

### Framebuffer readback check

The snapshot helper on the phone ran `dd if=/dev/fb0 of=... bs=4710400 count=1`, then saved a PNG with `screencap -p`. To compare them, the PNG is decoded to RGBA and converted to the framebuffer's little-endian `B,G,R,0` pixels. Each 2,880-byte visible row occupies the first 2,880 bytes of a 2,944-byte framebuffer stride; the remaining 64 bytes are padding. The comparison below was rerun against the retained local device dumps.

| Frame | Delivered PNG / capture PNG | Raw `/dev/fb0` dump | Visible BGRX comparison | Row padding |
|---|---|---|---|---|
| Desktop | `redmi9a-desktop.png` = `screen-t360.png`, SHA-256 `a06198d4…41ea` | `fb-t360.raw`, 4,710,400 B, SHA-256 `c72658cceda48cc7c945eebd4b5765b9b3679f6775cbc7df50cfe5038284ccef` | 4,608,000 B each; **0 differing bytes**; SHA-256 `f0577acd97d7be2cc9c148b5e21b55ee583ac9059365a9dc07b838394bd24b32` | 102,400 padding bytes, all zero; the full raw dump also equals the expected padded image. |
| Gallery | `redmi9a-gallery-after-touch.png` = `screen-t105.png`, SHA-256 `41019a7c…c7dfb` | `fb-t105.raw`, 4,710,400 B, SHA-256 `a663b1867e275d7b1b112e2d4b1c09eb5288fc8884b2bafce4ff19d3f7c04c56` | 4,608,000 B each; **0 differing bytes**; SHA-256 `aa32e6ca82b622c469cab3cfdc45012e9418107c1b281c9a1ae08bca114d640a` | 102,400 padding bytes, all zero; the full raw dump equals the expected padded image. |

The device-side `cap2fb.log` for the desktop/Gallery run reads:

```text
[cap2fb] fbdev validated XRGB8888 720x1600 stride=2944 smem_len=4710400
[cap2fb] raw header accepted: 720x1600 format=1 RGBA_8888 dataspace_code=1 sRGB bytes/px=4 payload_bytes=4608000 order=RGBA-in/BGRX-out (swap R/B, clear X)
[cap2fb] frame complete: rows=1600 visible_bytes=4608000 stride=2944 padding untouched
[cap2fb] presentation done
```

**Kernel screenshot qualification.** The kernel-version PNG is from the separate `t167-final-r1` Settings capture. Among the retained dumps from that run, the closest `fb-t105.raw` differs in 582 visible bytes from the PNG conversion (padding is zero). That screenshot is therefore published as a visual Settings capture and kernel/boot evidence, not as a byte-exact framebuffer match. The exact-match claim above is limited to the desktop and Gallery frames explicitly listed. Raw framebuffer dumps and full logs are local evidence and are not committed.

## Boot, kernel and final artifact

The final offline-repacked boot artifact is **not committed** (64 MiB binary). Its identity was recomputed from the local deliverable:

| Artifact | Bytes | SHA-256 |
|---|---:|---|
| Full padded final boot image (`redmi9a-t169-boot.img`, also `t169-final-fuse150-full.img`) | 67,108,864 | `bbe8da3efa2f4b2f2cc9fdb187997fad82c6b5ea762f9bbc5fa7afaf8afc57db` |
| Boot-v2 `Image.gz` kernel payload inside it | 12,725,918 | `0c030f53999f1c8d38ae4855d5ed23575150c826ed4894878ee80c8109bf5043` |
| Final integrated PID 1 ELF inside its gzip ramdisk | 28,664 | `0b9356be2179fa0b091869121610b11f116c3bd6bdec5e1b4cd5a52ac947294a` |
| Ramdisk gzip inside the final boot image | 14,056 | `d4a74ce11353731a34c641cbef5279cda6bdb43e44f601f3ac6400dc9b699120` |

The ramdisk is a newc archive containing `/init` (that exact ELF) and `/dev`. The gzip payload is the `#150` build output. The final loader source in [tools/t169/loader](../tools/t169/loader) rebuilds to the same 28,664-byte ELF hash. The phone-side run recorded for this final round (`t169-final-r1`, local raw log only) reaches Android userspace and reports `sys.boot_completed=1`. A short, manually selected excerpt retains only boot facts:

```text
<5>T164: BLOCK_RO rc=2 value=0
<5>T164: MOUNT ext4 rc=0
<5>T164: ANDROID_TIMER_SKIPPED soft_watchdog_ms=900000
<5>T164: INIT_CLONE pid=114
init: processing action (sys.boot_completed=1) from (/system/etc/init/hw/init.rc:1193)
T164: SNAP t105 prop sys.boot_completed=1
```

The boot path is deliberately a lab loader, not a general Android boot chain. The freestanding static AArch64 `/init` runs as PID 1, sets up its CDC-ACM gadget, makes the user data partition writable under the T166 gate, mounts the supplied ext4 Redroid rootfs, creates a child PID namespace and starts Redroid's `/system/bin/init` in the chroot. It shares its network namespace with the Android child and relays kernel/log records over the first ACM interface. See the retained source and historical reports for the earlier T164/T165 loader details.

### Kernel source and reviewable deltas

The actual `#150` build tree is `/root/src/t166-kernel-rw150` in the maintainer's WSL. Its git `HEAD` is upstream Android common `f9211ef4472fbebd7b5676947356400b4bc39f0c` (`android16-6.12`, shallow/grafted), but the working tree is substantially dirty from inherited bring-up work. **The whole dirty tree is not published, and the inherited changes are not all newly authored here.** The full kernel is not committed or rebuilt for this publication.

New source work in T166 is the 53-line, three-file cmdline-gated MMC write patch [kernel/t169/t166-mmc-rw-gate.patch](../kernel/t169/t166-mmc-rw-gate.patch) (SHA-256 `aee23a9b10165e3a…`). It was authored against the earlier T119 lab state where `mmc_blk_readonly()` returned `1`; that state existed in `/root/src/ack-6.12-t145-lkfb`. For a boot whose saved command line contains the literal `androidboot.hardware=redroid`, it restores normal capability-based read-only evaluation in `block.c`, skips the T119 request rejection in `core.c`, and skips the non-read rejection in `queue.c`. Without that marker the T119 restrictions remain. This is a deliberately broad lab bypass for all MMC block disks on the marked boot; it is unsuitable for production or untrusted user data.

The actual `#150` worktree contains both inherited and new code. Therefore [kernel/t169/150-mmc-gating-vs-f9211ef.patch](../kernel/t169/150-mmc-gating-vs-f9211ef.patch) is an additional, exact `git diff` of only `drivers/mmc/core/{block,core,queue}.c` against `f9211ef4472f` (3 files, 75 insertions). It shows the reviewable net state: the T119 rejection helpers in `core.c` and queue check in `queue.c` are inherited lab code; the new T166 branches are the `androidboot.hardware=redroid` checks and accompanying comments in those files. In `block.c`, the net diff against upstream is only the T166 insertion because the T166 edit replaced the inherited hard-coded `return 1` with the gated normal capability check. Other dirty drivers, DTS, fscrypt/F2FS and TEEI changes are inherited prior-round state and are outside this PR's authorship claim.

The original T166 patch passes `git apply --check` against the T119 baseline and `git apply --check --reverse` against the `#150` worktree. The actual-tree patch passes a cached apply check against upstream `HEAD` and a reverse check against the worktree. These were dry checks only; the kernel was not modified or rebuilt.

The `#147`–`#150` build trees share the same inherited tracked diff; their recorded changes in this batch are configuration only. Exact snapshots and deltas are in [kernel/t169](../kernel/t169):

| Config snapshot | Bytes | SHA-256 | Change from predecessor |
|---|---:|---|---|
| [config-147](../kernel/t169/config-147) | 243,153 | `5982b35cfeafbb5a3b64c55fc3685e0b81ed094dbd6d316fa5cfb068fc00f091` | T166 MMC gate plus optional `CONFIG_INPUT_UINPUT=y` (`#147`). |
| [config-148](../kernel/t169/config-148) | 244,875 | `9423877a8c74c9d46569033509e496bba49a6fd3b8a549f976d198f36236a0f3` | [Unified diff +362/−246 lines](../kernel/t169/config-147-to-148.diff): 362 CONFIG symbol values change, enabling IPv6/routing, XFRM/IPsec, netfilter/conntrack/NFLOG, legacy iptables/ip6tables, xtables, traffic control/BPF and related diagnostics as built-in. No symbol is disabled. |
| [config-149](../kernel/t169/config-149) | 244,864 | `fc6b845db1d68591db971ff081719820c8a59a51b7704db459a6bb80cb0503e3` | [One line](../kernel/t169/config-148-to-149.diff): `CONFIG_NETFILTER_XT_MATCH_QUOTA2_LOG` changes from unset to `=y`. |
| [config-150](../kernel/t169/config-150) | 244,864 | `dbea9cdcfcbe5d8bfd41eeaf6d60ddda29860ccfb30f48e4d8c654ebf38c874b` | [One line](../kernel/t169/config-149-to-150.diff): `CONFIG_FUSE_FS=m` becomes `CONFIG_FUSE_FS=y`, providing the built-in FUSE connection sysfs expected by vold. |

The retained `#150` build command, run from `/root/src/t166-kernel-rw150` on 2026-12-24, was:

```sh
make ARCH=arm64 LLVM=1 KBUILD_BUILD_VERSION=150 -j16 Image.gz
```

[build-150.log](../kernel/t169/build-150.log) records start at `2026-12-24T16:38:15+08:00`, compiled built-in FUSE objects, the final link and `BUILD_RC=0`. See [kernel/t169/README.md](../kernel/t169/README.md) for provenance details and exact apply-check scope.

## Userspace presentation and input path

- **Image source:** Android `screencap` asks SurfaceFlinger for the rendered UI and emits a 16-byte raw header plus tightly packed RGBA pixels. `cap2fb` validates that header and framebuffer geometry, optionally swaps red/blue for the XRGB8888 memory order, and writes only each row's 2,880 visible bytes with `pwrite64`. It does not mmap a full frame, allocate a server-sized buffer, or write the 64 stride padding bytes. The rootfs wrapper repeats `screencap | cap2fb` in a root lab service started after `sys.boot_completed=1`. The presentation log and exact readback comparisons are above.
- **RFB input:** Redroid's VNC server accepted an RFB client and connected touch input to `uinputd`. Logcat from the desktop/Gallery run records `RfbServer: onNewClient`, `uinputd : main, new client`, and `RfbServer: ClientData, touch fd: 14`. The kernel input node is `redroid vinput`, and the `EV_ABS`/`BTN_TOUCH` events below opened Gallery. The raw ACM bridge and host helper are the transport work for carrying that stream over the second USB CDC-ACM port; the `rfb_*` Python files are small loopback RFB test clients, not production remote-control software.
- **Why video is still black:** the same logcat repeatedly reports `RfbServer: error creating EGLImage: 0x300c`. RFB input/activity is real, but VNC pixel delivery is not a working display route. `cap2fb` bypasses the broken vendor VNC presentation path by reading Android-rendered pixels through `screencap` and presenting them on `/dev/fb0`. The screenshots are therefore true Android frame captures backed by matching fbdev readbacks, not VNC output or camera photographs of the panel.

### Touch evidence excerpt

From the on-device `getevent` capture for `t168-int-r2` (no raw full log committed):

```text
add device 1: /dev/input/event0
  name:     "redroid vinput"
[     103.306004] /dev/input/event0: EV_KEY       BTN_TOUCH            DOWN
[     103.306004] /dev/input/event0: EV_ABS       ABS_MT_POSITION_X    000000dc
[     103.306004] /dev/input/event0: EV_ABS       ABS_MT_POSITION_Y    0000048d
[     103.417879] /dev/input/event0: EV_KEY       BTN_TOUCH            UP
```

`0xdc` is 220 and `0x48d` is 1165. Android logcat in the same run records the Launcher selecting Gallery:

```text
05-27 13:29:48.627   270  1180 I ActivityTaskManager: START u0 {act=android.intent.action.MAIN cat=[android.intent.category.LAUNCHER] flg=0x10200000 pkg=com.android.gallery3d cmp=com.android.gallery3d/.app.GalleryActivity bnds=[155,1074][292,1325]} ...
05-27 13:29:48.707   270   322 I am_proc_start: [0,2308,10054,com.android.gallery3d,next-top-activity,{com.android.gallery3d/com.android.gallery3d.app.GalleryActivity}]
05-27 13:29:52.801   270   308 I ActivityTaskManager: Displayed com.android.gallery3d/.app.GalleryActivity: +47s716ms
```

The Gallery capture shows the resulting Albums UI. Later events in the same getevent log include `KEY_ESC` and `KEY_HOME`; they are not needed for the launch claim.

## Publishable sources and how they were checked

All new tools live under [tools/t169](../tools/t169), with usage and constraints in [tools/t169/README.md](../tools/t169/README.md). They are isolated from historical scripts. No rootfs, private firmware, large kernel/rootfs archive, compiled target binary, browser state, credential or raw log is included.

| Component | Published material | Provenance and boundary |
|---|---|---|
| Final lab loader | [loader/src](../tools/t169/loader/src) (`init.c`, `acm.c`, `acm.h`), [guest bridge](../tools/t169/loader/guest), bundled [qemu-probe.h](../tools/t169/loader/include/qemu-probe.h), [build.sh](../tools/t169/loader/build.sh) | Final `t169-final/src` plus its T168 guest bridge. The build script was made path-relative/environment-overridable for publication; C logic is unchanged. |
| Host bridge and RFB clients | [t168_vnc_host.py](../tools/t169/host/t168_vnc_host.py), [test_posix_bridge.py](../tools/t169/host/test_posix_bridge.py), [rfb_session.py](../tools/t169/host/rfb_session.py), [rfb_control.py](../tools/t169/host/rfb_control.py) | Raw second-ACM/TCP helper defaults to loopback `127.0.0.1:5901`; RFB scripts speak unauthenticated RFB 3.x None-security and are lab clients. |
| `cap2fb` | [src/cap2fb.c](../tools/t169/cap2fb/src/cap2fb.c), [tests/test_cap2fb.py](../tools/t169/cap2fb/tests/test_cap2fb.py), [build.sh](../tools/t169/cap2fb/build.sh) | Freestanding AArch64 target and host-test build. No binary is committed; `build/` outputs created during checks were removed. |
| Rootfs staging helpers | [t164-cap2fb.sh](../tools/t169/rootfs/t164-cap2fb.sh), [t164cap2fb.rc](../tools/t169/rootfs/t164cap2fb.rc), [t164-demo-kernel.sh](../tools/t169/rootfs/t164-demo-kernel.sh), [t164-snap-v4.sh](../tools/t169/rootfs/t164-snap-v4.sh) | The first two are the actual text files listed in the local final-rootfs hash manifest; the others are the demo/readback helpers used on the lab image. They are Android-side text only; applying them to an ext4 image is left to the operator on a disposable copy. |
| Kernel review material | [kernel/t169](../kernel/t169) | Authored T166 patch, actual `#150` diff, four config snapshots, three deltas, `#150` build log. No kernel source tree or binary. |

Checks executed on 2026-12-24 from the clean publication clone (Windows host, WSL Ubuntu 24.04, Clang 18.1.3, GCC 13.3.0, Python 3.12):

- **Loader rebuild:** `bash tools/t169/loader/build.sh` compiled both freestanding variants. Target `/init` is 28,664 bytes, SHA-256 `0b9356be2179fa0b091869121610b11f116c3bd6bdec5e1b4cd5a52ac947294a`, byte-identical to the ELF extracted from the final boot image and to the original final build. QEMU/no-op-stub variant is 21,008 bytes, SHA-256 `bd5d54496ebe16c3e1e12c38ff60e0178f9ee02e16f06c0f1818547f5b439bb5`; `llvm-nm -u` reported no undefined symbols for either. No kernel was rebuilt.
- **`cap2fb`:** clean-clone build produced the 13,624-byte target with expected delivered SHA-256 `c6dc15803450970e483588bee77e75f930397ed4bd57ee181f99488760be7236`. Its six host tests all passed (normal RGBA/RGBX/BGRA conversion and alpha clearing; malformed-header rejection without writes; partial-row EOF and untouched bytes; live streaming before EOF; CLI/fbdev guards). This reran the normal host binary, not the separately recorded ASAN build, and used no phone.
- **Host bridge:** `python3 tools/t169/host/test_posix_bridge.py` passed with helper exit 0. A POSIX pty stood in for the second COM port. The helper sent the exact 9-byte `T168VNC1\n` preamble and forwarded the full 524,304-byte viewer-to-guest and 524,303-byte guest-to-viewer binary payloads byte-exactly (including NUL/CR/LF and all byte values). This is an offline pty test, **not** a Windows `CreateFileW`/`ReadFile`/`WriteFile` hardware test or a phone test.
- **Static/source checks:** Python AST and `bash -n` checks passed for published scripts; `git diff --check` passed; asset and artifact hashes were recomputed. The optional full QEMU fixture from the maintainer worktree depends on local rootfs/kernel/guest-harness files and absolute paths and was not published or rerun. RFB clients received syntax checks only; no additional automated RFB test suite was recorded. The flash/boot/image-build steps were not rerun during publication.

## Known limitations and safety

- **Lab environment only.** This is Redroid 13 ARM64 userspace running on top of a supplied, locally prepared userdata ext4 rootfs. It is neither an AOSP device port nor a custom ROM. The ~775 MB compressed rootfs blob(s), modified Redroid binaries and any mixed-license contents are not part of this repository. Without that userdata rootfs the loader cannot reproduce a desktop.
- **No phone features.** No phone calls, SIM/modem, mobile data, SMS, audio, camera, Bluetooth, Wi-Fi or sensor support is claimed. The Bluetooth HAL remained crash-looping in the lab. Seeing telephony-named framework processes is not working hardware.
- **Display is a workaround.** VNC/RFB pixel output is still black because the vendor VNC path reports `error creating EGLImage: 0x300c`. Android frames reach the kernel simple framebuffer through `screencap | cap2fb`; this is not native DSI/panel takeover, GPU acceleration validation, video playback testing or evidence of long-term scanout stability.
- **Writes are dangerous and deliberately enabled.** The T166 gate removes read-only protections for every MMC block disk when the marked Redroid cmdline is present. The rootfs is raw/unencrypted and SELinux permissive in this lab boot. Never boot it against personal data. Boot backup cannot undo userdata writes; see [the historical safety record](15-flash-safety.md) before hardware work.
- **Input transport is not hardened.** RFB uses None security, the host helper binds loopback only by default, and the ACM bridge is an unauthenticated serial transport. Keep it on a trusted local host. It is not a remote administration or security boundary.
- **Not every retained frame matched.** Exact byte matches are reported only for the desktop and Gallery frames with their listed raw hashes. Other snapshots (including the kernel Settings screenshot) were not all captured at the same instant as a readback; no blanket claim is made for them. The raw logs are retained privately and only curated excerpts are published.
