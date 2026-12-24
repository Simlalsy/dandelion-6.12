# dandelion-6.12 — historical bring-up notes

> **Archived homepage snapshot · 2026-12-24.** This was the long-form project README before the homepage refresh. It is preserved for its detailed bilingual notes, historical milestones and offline-check instructions. Start with the new [project homepage](README.md) for the current overview; use the [T169 hardware report](docs/81-t169-android13-redroid-desktop.md) for the latest verified results.

**Redmi 9A · MediaTek MT6762G · ARM64 · Android 13 on Linux 6.12**

[English](#english) · [简体中文](#中文) · [Offline checks](#reproduce-the-checks-offline) · [离线复现](#离线复现) · [Hardware safety / 实机安全](docs/15-flash-safety.md)

## English

### Latest progress

**2026-12-24 · T169 — first Android 13 desktop on the phone.** A real Redmi 9A booted a **Redroid 13 ARM64 lab userspace with Linux `6.12.97` `#150`** and reached `sys.boot_completed=1`. Android Settings shows `6.12.97-gf9211ef4472f-dirty #150 Thu Dec 24 16:38:32 CST 2026`. Android-rendered frames were written to the kernel framebuffer through `screencap | cap2fb`; the retained `/dev/fb0` dumps match the published desktop and Gallery screenshots in all 4,608,000 visible bytes. RFB touch injection through `redroid vinput` opened Gallery.

**Lab boundary:** this is a Redroid-based environment requiring a separately prepared userdata rootfs, **not a custom ROM or flashable ZIP**. VNC video output is still black. Bluetooth HAL remains crash-looping; calls, SIM/modem, audio, camera and other phone hardware are not working claims. The read-write MMC gate is for this disposable lab boot only.

[T169 report, evidence and limitations](docs/81-t169-android13-redroid-desktop.md) · [Sources and offline checks](tools/t169/) · [Kernel delta and configs](kernel/t169/) · [Screenshots and SHA-256](docs/assets/t169/SHA256SUMS)

| Evidence | Result | Still unverified |
|---|---|---|
| **Phone · T169 `#150` · 2026-12-24** | A Redroid 13 ARM64 userspace booted to `sys.boot_completed=1`; Settings shows Android 13, the `6.12.97` `#150` kernel version above and build `redroid_arm64-userdebug 13 TQ3A.230805.001.S1`. | Phone hardware/features, production security and long-term stability. The kernel tree is dirty and the rootfs is lab-provisioned. |
| **Phone · T169 framebuffer and input** | `cap2fb` presented 720x1600 Android frames to `/dev/fb0`; desktop and Gallery readbacks had zero differing visible bytes. A captured `BTN_TOUCH` on `redroid vinput` opened Gallery. | VNC video remains black (`RfbServer` EGLImage error). No native DSI takeover. The Settings kernel screenshot is not claimed as an exact fb readback match. |
| **Previous milestone · T160 · 2026-12-23** | The photo and `uname` agree on `6.12.97`, build `#145`, AArch64 and 555 ms. The kernel registered one 720 × 1600 `simplefb`. At that point Android 13 Settings was still blocked; a diskless PID 1 drew the diagnostic, not Android. | Native DSI takeover, Android windows and touch. |
| **QEMU · T161** | A 32-bit producer and a 64-bit consumer shared DMA-BUFs. All 1,152,000 final pixels matched; no padding or tail changed. | Binder, HIDL mapper/allocator, EGL and SurfaceFlinger. T162 linked but did not complete a runtime test. |
| **Phone · T139 / T144** | [Temporary RAM `/data`](docs/68-t139-hardware-fresh-data-and-sigabrt-blockers.md) got past `init_user0`. [The vendor HWC aborted](docs/70-t144-hardware-hwc-tombstone-and-constructor-root.md) in `DispDevice` during construction. | Existing encrypted data, a working graphics stack, and the other OMX and `vold` failures. |
| **Device · T116 `#95` · 2026-12-22** | All six observed Keymaster replies had `error_code=0`. `keystore2` still exited 1, and `vold` reported a version mismatch before `init_user0` exited 25. | Who requested the exit, user 0 storage and a complete Android boot. |
| **Device · T104b `#102` / T105 HIE v3 `#98`** | A cold, encrypted one-byte read completed without an I/O error. A separate vendor-format check matched the expected marker and padding across all eight 512-byte units of page 0. | Later pages, writes on the phone and compatibility with the original kernel. The check did not change what `vold` read. |
| **Device · T105 FB `#103`** | The tester saw color bars. The early framebuffer probe read back the 720 × 1600 pattern with zero pixel mismatches. | Continuous scanout, native DSI, touch, SurfaceFlinger and the launcher. |
| **QEMU · T103 `#99` / T106** | Separate guests exercised single-frame `simpledrm` presentation and vendor-format F2FS writes followed by cold reads on a disposable disk. | Android graphics and safe writes to an installed `/data` volume. |

> [!WARNING]
> Real init mounts partitions read-write. T94 logged an `fsck.f2fs` superblock update. A boot backup cannot restore user data. Read the [safety record](docs/15-flash-safety.md) before any hardware work. The checks below do not flash a device.

<a name="scope-and-boundaries"></a><a name="verified-capabilities"></a><a name="what-already-works"></a><a name="what-remains-unresolved"></a>
<details>
<summary>Hardware evidence, negative controls and remaining risks</summary>

- **Platform.** Eight CPUs, runtime FDT switching, pwrap/PMIC with 33 regulators, SWIOTLB, eMMC HS200, four display clock providers, SCPSYS and SMI/LARB/M4U reached their recorded milestones. Microtrust entered Stage1, CQ/NQ, CAPI and driver loading. This is not evidence of long-term peripheral stability.
- **Build identity.** T63 `#74` · T64–T66 `#75`–`#78` (offline) · T67 `#79` · T91 `#87` · T92 `#88` · T93 `#89` (unconfirmed) · T94 `#90` · T95–T96 `#91`–`#92` (offline). Later experiments used separate build trees. A build number alone is not a unique identifier: T104b matched its full banner and all 1,679 trace entries. T115 `#93` and T116 `#95` are different builds from T97 `#93` and T99 `#95`.
- **Storage and init.** The diagnostic parent set up eight aliases and five read-only `dm-linear` mappings. Real second-stage init ran in a child PID namespace with SELinux enforcing, not as a normal first-stage handoff. Seven ext4 partitions mounted read-write, then F2FS `/data` mounted. `fsverity_init` and `enablefilecrypto` exited 0. Neither a mount nor `TEEI_BOOT_OK` proves user unlock.
- **Version check.** T104b recorded `v1-4k`, `pre=absent` and `io=ctx-noprofile-ok`: a block encryption context was present, the queue had no native crypto profile and F2FS reported no I/O error. The marker still failed. T105 HIE v3 matched the expected first page in a separate check, not in the normal read path. This points to a file-content format mismatch for that sample, not evidence of a damaged key. T106 matched 8,311, 12,277, 9,000 and 12,288 bytes in buffered, mixed-offset, direct-attempt (buffered) and shared `mmap` QEMU fixtures respectively. The key-handling probe and experimental writer remain private.
- **Keymaster.** T114 joined the intended mount namespace, but SELinux denied the watcher's request for `logd` socket metadata (`getattr`); no user log was captured. T115 recorded six outer successes (`ret=0`, `origin=4`), five available `p0.a=0` values and no status slot for `0x4c`. T116 checked only the first four bytes of the validated output for the embedded status. In command order `0x48`, `0x4c`, `0x04`, `0x50`, `0x08`, `0x0c`, lengths were 4, 40, 24, 40, 88, 20 bytes. Zero status rules out direct rejection at those checks, not a later parse or service failure.
- **T116 timing.** The last reply was at 8.699349 s. `keystore2` exited 1 at 8.826200 s; `vold` reported `earlyBootEnded` communication error −129 at 8.827712 s, even though `vdc` exited 0 at 8.832423 s. The version mismatch followed at 9.356075 s, then `init_user0_failed` at 9.365247 s. These are separate observations, not a proven causal chain. The device returned to recovery with the diagnostic boot retained; recovery and vbmeta hashes were unchanged.
- **Earlier Microtrust results.** At T92, 16 driver and 5 TA opens failed at `TEEC_OpenSession` with `gp=0xffff0008` (`ITEM_NOT_FOUND`), `origin=3`, `source=reply`. Request 22 reached the kernel list. T67, T91 and T92 logged a missing `wait_for_keymaster` service and two unmatched interface starts before the kernel unlock marker. These observations do not establish final HAL registration.
- **T92 timing.** The last failed open returned at 8.728 s; the IRQ 154 warning came at 8.774 s during request 22. Across 23 [VFS checkpoints](patches/t92-teei-vfs-checkpoints.patch), 66 notifications, 66 reads, 66 writes and 0 interrupted waits show shared-channel activity, not successful lookups. Each activity counter rose by 16 in window 11, 10 in window 22 and 2 elsewhere. The longest request moved from slot 15 (167 ms, T91) to slot 11 (166 ms, T92).
- **T93–T94 controls.** T93 left a stale T92 `#88` console. All 1,679 trace entries matched both `#89` and `#90`; only the full banner confirmed `#90` on T94. With four DMA consumers disabled, T94 reached init. Display-domain power-on and skipped clock/domain cleanup do not prove scanout. On return to recovery, T94 diagnostic boot remained installed; recovery, vbmeta and the first 4 MiB of super matched pre-test hashes.
- **Offline controls.** T96 exposed one `fb0` at both valid LK rates. None of the 29 negative controls exposed `fb0`. Only 4,710,400 bytes (720 × 1600, stride 2944) of the `no-map` reservation were exposed. Host readback verified pixels, row padding and the untouched tail. After `/dev` replacement, the guest received a replayed `graphics` add event for `29:0`. Native DSI, panel and bias nodes stayed disabled. Separately, 27 synthetic F2FS boots and 12 checked copies passed. None establishes a working device desktop.

</details>

<a name="milestones"></a>
### Documentation map

| Topic | Milestones and reports | Code and checks |
|---|---|---|
| Boot and platform | [T45 EL0](docs/17-bringup-report.md) · [T47 FDT](docs/18-runtime-fdt-t47.md) · [T52 eMMC](docs/21-t52-hardware-result.md) · [T56 SMI/M4U](docs/26-t56-hardware-result.md) | [Trace and banner](scripts/decode-bringup-ladder.py) · [Boot checks](scripts/test-boot-verifiers.py) |
| Android init | [T59 foundation](docs/30-t59-android-foundations.md) · [T60 ROM audit](docs/31-t60-live-android-audit.md) · [T61d toybox](docs/34-real-dynamic-toybox.md) · [SELinux](docs/38-real-init-domain-transition-and-bootstrap.md) · [Daemons](docs/41-real-init-vendor-services-and-android-daemons.md) | [PID 1](scripts/qemu-init-handoff.py) · [Binder](scripts/qemu-binder.py) · [Init evidence](scripts/android-init-evidence.py) |
| Storage | [Seven mounts](docs/45-real-init-seven-partition-mounts-and-vold-signal6.md) · [F2FS](docs/48-real-userdata-mount-and-vold-config-gap.md) · [DM](docs/50-five-active-readonly-dm-maps-and-keymaster-gap.md) · [T65 quota](docs/58-f2fs-quota-qemu.md) | [Mappings](scripts/qemu-dm-linear.py) · [Interoperability](scripts/qemu-fscrypt.py) · [Read boundaries](scripts/test-vold-version-read.py) |
| Device-encrypted storage | [T97 reader](patches/t97-f2fs-de-read.patch) · [T100 mount path](patches/t100-f2fs-mounted-read.patch) · [T101 executable](patches/t101-f2fs-vold-exe.patch) · [T102 mapping](patches/t102-f2fs-de-mapping.patch) · [T104 I/O](patches/t104-f2fs-de-io.patch) · [T104b size](patches/t104b-f2fs-size.patch) | [Read evidence](scripts/de-read-evidence.py) · [Read controls](scripts/qemu-de-read.py) · [Mount controls](scripts/qemu-de-mount.py) · [vold guard](scripts/qemu-vold-guard.py) |
| TEE and Keymaster | [Beanpod dependency](docs/51-keymaster-beanpod-microtrust-tee-gap.md) · [T63 device](docs/56-teei-t63-hardware.md) · [T64 client](docs/57-teei-kernel-client-and-loader.md) · [T67 device](docs/60-t67-teei-empty-memref-hardware.md) | [T68 stages](patches/t68-teei-load-stages.patch) · [T75 source](patches/t75-teei-load-source.patch) · [T89 offset](patches/t89-teei-shm-offset.patch) · [T91 bounds](patches/t91-teei-shm-guards.patch) · [Loader evidence](scripts/teei-load-evidence.py) |
| Binder and Keymaster replies | [T98 opener hints](patches/t98-binder-opener-hints.patch) · [T105 Soter](patches/t105-teei-replies.patch) · [T115 typed metadata](patches/t115-teei-reply-meta.patch) · [T116 status](patches/t116-teei-reply-status.patch) | [Binder controls](scripts/qemu-binder.py) · [VFS round trip](scripts/test-teei-vfs-roundtrip.py) |
| Android 13 desktop | [T169 Redroid desktop on `#150`](docs/81-t169-android13-redroid-desktop.md) | [Loader and VNC tunnel](tools/t169/) · [`cap2fb`](tools/t169/cap2fb/) · [T166/`#150` kernel delta and configs](kernel/t169/) · [Screenshots](docs/assets/t169/SHA256SUMS) |
| Display | [T54 clocks](docs/22-t54-hardware-result.md) · [T94 DMA control](patches/t94-dandelion-display-dma-control.patch) · [T95 Xinli](kernel/panel-xinli-nt36525b.c) · [T96 LK handoff](patches/t96-dandelion-lkfb.patch) · [T103 KMS](patches/t103-dandelion-lkdrm.patch) | [Board builder](scripts/build-display-dtb.py) · [Panel bus](scripts/qemu-xinli.py) · [Framebuffer](scripts/qemu-lkfb.py) · [Frame evidence](scripts/lkfb-evidence.py) · [DRM / PRIME](scripts/qemu-lkdrm.py) · [T105 color bars](scripts/t105-fb-init.c) |
| Offline drivers | [T66 PSI and cgroups](docs/59-pressure-cgroups-qemu.md) · [Display foundation](patches/tc62-display-foundation.notes.md) · [DRM core](patches/tc63-drm-core.notes.md) | [CMDQ](scripts/test-cmdq-power.py) · [DMA](scripts/qemu-gem-dma.py) · [VKMS, QEMU only](scripts/qemu-vkms.py) · [BTF](scripts/test-btf-image.py) |

### Reproduce the checks offline

From the repository root, use Python 3.10+ on Linux. These synthetic checks need no phone or firmware. Additional archive comparisons skip when the private files are absent. Passing a parser means the evidence is consistent, not that Android booted.

```sh
python3 -IB scripts/test-android-init-evidence.py
python3 -IB scripts/test-de-read-evidence.py
python3 -IB scripts/test-teei-load-evidence.py
python3 -IB scripts/test-t57-fixture.py
python3 -IB scripts/test-boot-verifiers.py
python3 -IB scripts/test-bringup-ladder.py
python3 -IB scripts/test-lk-framebuffer.py
python3 -IB scripts/test-lkfb-evidence.py
```

<details>
<summary>Kernel patch order, board inputs and optional offline checks</summary>

1. **T92 baseline.** Start from the T67 TEEI 300 port, not pristine ACK. Apply T68, T69, T73, T75, T89, T91 and T92 in order, with the [T71](patches/t71-fs-verity-signatures.config) and [T74](patches/t74-fscrypt-inline.config) fragments. The seven patches round-tripped across 11 files. For saved T92 consoles use `teei-load-evidence.py --strict --require-vfs`.
2. **T96 kernel.** On a separate T92 copy apply `tc62`, `tc63`, `t77b`, `t78`, `t80`, `t81`, `t84`, `t85`, `t86`, `t95-xinli-lk-match`, `t96-dandelion-lkfb` in order. All 36 affected files matched after reversing and reapplying. Merge `tc63`, `t77`, `t82` config fragments and set `FB_SIMPLE=y`, `FB_DEVICE=y`, `FRAMEBUFFER_CONSOLE=n`, `DRM_FBDEV_EMULATION=n`, `DRM_SIMPLEDRM=n`. T83 and T90 are separate experiments.
3. **Embedded board.** Set `T92` to the unmodified built tree. Use its local T63 DTB and a new output path. The builder applies T94 then T95, not T79. Use `c_array()` from the [T47 installer](scripts/install-t47-fdt-override.py) to generate only `drivers/misc/bringup_fdt_blob.h`. Running the full installer would overwrite the patched C file.

```sh
python3 -IB scripts/build-display-dtb.py --xinli "$T92" out/t63-teei-dandelion.dtb out/t95-xinli-disabled.dtb
```

4. **QEMU.** Set `T96` to the trusted ARM64 build with exported UAPI headers. Have Clang/LLD, DTC tools and `qemu-system-aarch64` available. The guest substitutes a synthetic board; builds and generated DTBs are local inputs.

```sh
python3 -IB scripts/qemu-lkfb.py --tree "$T96"
```

5. **Independent experiments.** Do not apply every numbered patch to one tree. T97 on T96 followed by T98 is the Binder control with opener hints. T103 instead adds KMS to T96 with `DRM_SIMPLEDRM=y`, `FB_SIMPLE=n`. For the storage series, apply T97 on T94 (T99), then T100, T101, T102, T104 and T104b. T104b builds the whole `fs/f2fs/file.o` object with `-Oz`. It does not include T98.
6. **Reply probes.** On a T104b copy, apply the T105 Soter reply patch, T115, then T116. T116 replaces the T115 metadata probe; each limits the new observations to six calls. A skipped read is not a zero status. This is the reply path only, not the private test image. The independent T105 framebuffer wrapper expects the original diagnostic init at `/init.t104b`.
7. **Optional offline inputs.** `T103` is the reviewed `#99` build with exported headers and the T95 board above. `ACK` and `BLOSSOM` are the reviewed ACK and Blossom 4.19 source trees; the VFS test uses GCC with ASan/UBSan, Clang and `llvm-objcopy` for 32/64-bit fixtures. No private logs are required.

```sh
python3 -IB scripts/qemu-lkdrm.py --tree "$T103" --prime
python3 -IB scripts/test-teei-vfs-roundtrip.py "$ACK" "$BLOSSOM"
```

</details>

### Repository layout

[Reports by round](docs) · [Kernel sources](kernel) · [Patches and configs](patches) · [Tools and probes](scripts) · [Reference material](refs) · [Build notes](notes) · [Contributing](CONTRIBUTING.md)

Keep `out/`, raw logs, images, identifiers and user data private. Historical notes describe their own test rounds. Use [latest progress](#latest-progress) for current status.

---

## 中文

### 最新进展

**2026-12-24 · T169 — Redmi 9A 真机首次进入 Android 13 桌面。** 真机以 **Linux `6.12.97` `#150`** 启动了 **Redroid 13 ARM64 实验用户空间**，达到 `sys.boot_completed=1`。Android 设置页显示 `6.12.97-gf9211ef4472f-dirty #150 Thu Dec 24 16:38:32 CST 2026`。Android 渲染帧经 `screencap | cap2fb` 写入内核 framebuffer；保留的 `/dev/fb0` 回读与已发布的桌面、Gallery 截图在全部 4,608,000 个可见字节上完全一致。RFB 触摸注入经 `redroid vinput` 打开了 Gallery。

**实验边界：**这是依赖另外准备的 userdata rootfs 的 Redroid 实验环境，**不是定制 ROM，也不是可刷入 ZIP**。VNC 视频输出仍为黑屏，蓝牙 HAL 仍循环崩溃；不声称通话、SIM/基带、音频、相机等手机硬件已工作。可写 MMC 放行仅适用于该一次性实验启动。

[T169 报告、证据与限制](docs/81-t169-android13-redroid-desktop.md) · [源码与离线检查](tools/t169/) · [内核增量与配置](kernel/t169/) · [截图及 SHA-256](docs/assets/t169/SHA256SUMS)

| 验证环境 | 观察结果 | 尚未验证 |
|---|---|---|
| **实机 · T169 `#150` · 2026-12-24** | Redroid 13 ARM64 用户空间启动并达到 `sys.boot_completed=1`；设置页显示 Android 13、上述 `6.12.97` `#150` 内核版本及 `redroid_arm64-userdebug 13 TQ3A.230805.001.S1`。 | 手机硬件功能、生产级安全性和长期稳定性。内核树有未提交改动，rootfs 为实验准备。 |
| **实机 · T169 framebuffer 与输入** | `cap2fb` 将 720x1600 Android 画面呈现在 `/dev/fb0`；桌面与 Gallery 回读的可见字节差异均为 0。捕获到 `redroid vinput` 上的 `BTN_TOUCH` 后 Gallery 被打开。 | VNC 视频仍为黑屏（`RfbServer` 的 EGLImage 错误）；未接管原生 DSI。不声称 Settings 内核版本截屏与 fb 回读逐字节一致。 |
| **上一里程碑 · T160 · 2026-12-23** | 照片与 `uname` 回传的 `6.12.97`、`#145`、AArch64 和 555 ms 吻合。内核注册了一个 720 × 1600 的 `simplefb`。当时尚未进入 Android 13 设置页，屏幕由无盘 PID 1 诊断程序绘制，不是 Android 界面。 | 原生 DSI 接管、Android 窗口及触控。 |
| **QEMU · T161** | 32 位生产端与 64 位消费端共享 DMA-BUF，最终帧 1,152,000 个像素全匹配，行尾、保留尾区均未变。 | Binder、HIDL 映射及分配服务、EGL 与 SurfaceFlinger。T162 仅链接成功，运行未通过验收。 |
| **实机 · T139 / T144** | [RAM 临时数据卷](docs/68-t139-hardware-fresh-data-and-sigabrt-blockers.md)让 `init_user0` 成功。[厂商 HWC](docs/70-t144-hardware-hwc-tombstone-and-constructor-root.md) 在 `DispDevice` 构造时终止。 | 原有加密数据、完整图形栈，以及另外发生的 OMX、`vold` 异常。 |
| **实机 · T116 `#95` · 2026-12-22** | 观测到的 6 条 Keymaster 回复均为 `error_code=0`。`keystore2` 仍以状态 1 退出，`vold` 报版本不匹配，随后 `init_user0` 退出 25。 | 谁发起了退出、用户 0 的存储是否可用，以及 Android 能否完整启动。 |
| **实机 · T104b `#102` / T105 HIE v3 `#98`** | 加密文件的单字节冷读未报 I/O 错误。独立的厂商格式探针核对了第 0 页全部 8 个 512 字节单元，版本标记和填充均符合预期。 | 后续页、实机写入及与原内核的互读。探针未改变 `vold` 读到的内容。 |
| **实机 · T105 FB `#103`** | 测试者在屏幕上看到彩条。早期帧缓冲探针回读 720 × 1600 图案，像素不匹配数为 0。 | 持续扫描输出、原生 DSI、触控、SurfaceFlinger 和桌面。 |
| **QEMU · T103 `#99` / T106** | 两组独立实验分别验证了 `simpledrm` 单帧显示，以及在一次性 F2FS 磁盘上按厂商格式写入后冷读。 | Android 图形栈和已安装系统 `/data` 的安全写入。 |

> [!WARNING]
> 真实 init 会以读写方式挂载分区。T94 记录了 `fsck.f2fs` 更新超级块，boot 备份不能恢复用户数据。任何实机操作前请先读[安全记录](docs/15-flash-safety.md)。下方检查不会刷写设备。

<a name="当前边界"></a><a name="已验证的能力"></a><a name="已经打通的链条"></a><a name="仍需解决"></a>
<details>
<summary>展开实机证据、对照结果与未解决的问题</summary>

- **平台。** 实机已验证 8 核、运行时 FDT 切换、pwrap/PMIC 与 33 个稳压器、SWIOTLB、eMMC HS200、四个显示时钟提供者、SCPSYS 和 SMI/LARB/M4U。Microtrust 已进入 Stage1、CQ/NQ、CAPI 和驱动加载阶段，不能据此推断外设长期稳定。
- **构建归属。** T63 `#74` · T64–T66 `#75`–`#78`（离线）· T67 `#79` · T91 `#87` · T92 `#88` · T93 `#89`（未确认）· T94 `#90` · T95–T96 `#91`–`#92`（离线）。后续实验使用不同构建树，不能只凭构建号区分。T104b 的完整版本横幅与 1,679 项跟踪记录均匹配。T115 `#93`、T116 `#95` 和同号的 T97 `#93`、T99 `#95` 不是同一构建。
- **存储与 init。** 外层诊断进程建立了 8 个分区别名和 5 张只读 `dm-linear` 映射。真实第二阶段 init 在子 PID 命名空间内运行，SELinux 处于 enforcing，并非正常的第一阶段接管。7 个 ext4 分区以读写方式挂载，随后 F2FS `/data` 挂载成功。`fsverity_init` 和 `enablefilecrypto` 均退出 0。挂载成功和 `TEEI_BOOT_OK` 都不能证明用户数据已解锁。
- **版本检查。** T104b 记录到 `v1-4k`、`pre=absent` 和 `io=ctx-noprofile-ok`：块请求带加密上下文，队列没有原生加密配置，F2FS 未报 I/O 错误，但版本标记仍不匹配。T105 HIE v3 的独立检查显示第 0 页内容符合预期，未改变正常读取路径。这支持该样本存在文件内容格式差异，不能据此断言密钥损坏。T106 在 QEMU 的缓冲写、混合偏移、尝试直接 I/O（实际走缓冲）和共享 `mmap` 用例中分别比对了 8,311、12,277、9,000、12,288 字节，均一致。涉及密钥的探针和实验性写入代码仅保留在本地。
- **Keymaster。** T114 已进入目标挂载命名空间，但 SELinux 拒绝了中继对 `logd` 套接字的 `getattr`，未取得用户态日志。T115 的 6 次外层调用均为 `ret=0`、`origin=4`，5 个可用状态槽均为 `p0.a=0`，`0x4c` 没有该状态槽。T116 只检查经校验的输出区前 4 字节内嵌状态。按命令顺序 `0x48`、`0x4c`、`0x04`、`0x50`、`0x08`、`0x0c`，返回长度为 4、40、24、40、88、20 字节。状态为零只排除这些检查点的直接拒绝，不排除后续解析或服务失败。
- **T116 时序。** 最后一条回复出现在 8.699349 秒。`keystore2` 在 8.826200 秒退出 1；`vold` 在 8.827712 秒报告 `earlyBootEnded` 通信错误 −129，尽管 `vdc` 在 8.832423 秒退出 0。随后在 9.356075 秒出现版本不匹配，9.365247 秒出现 `init_user0_failed`。这是事件顺序，尚不能证明因果关系。设备回到 recovery 后保留诊断 boot，recovery 与 vbmeta 哈希未变。
- **早期 Microtrust 结果。** T92 的 16 个驱动和 5 个 TA 在 `TEEC_OpenSession` 失败，均为 `gp=0xffff0008`（`ITEM_NOT_FOUND`）、`origin=3`、`source=reply`。第 22 项进入内核列表。T67、T91、T92 均记录 `wait_for_keymaster` 服务不存在，且内核解锁标记前有两次接口启动请求未匹配，不能据此判断 HAL 最终是否注册。
- **T92 时序。** 最后一次打开失败在 8.728 秒返回，IRQ 154 警告到 8.774 秒才在第 22 项期间出现。23 个 [VFS 检查点](patches/t92-teei-vfs-checkpoints.patch)共记录 66 次通知、66 次读、66 次写、0 次等待中断，说明共享通道有活动，不能证明文件查找成功。各活动计数在第 11 个窗口增加 16，第 22 个窗口增加 10，其余各增加 2。耗时最长项从 T91 第 15 项（167 毫秒）变为 T92 第 11 项（166 毫秒）。
- **T93–T94 对照。** T93 只留下 T92 `#88` 的旧控制台。1,679 项跟踪记录能同时匹配 `#89` 和 `#90`，只有结合完整版本横幅才能确认 T94 执行了 `#90`。禁用四个显示 DMA 消费者的对照到达 init，但电源域上电和跳过闲置时钟、电源域清理不能证明持续显示。返回 Recovery 时保留 T94 诊断 boot；recovery、vbmeta 和 super 前 4 MiB 摘要与测试前一致。
- **离线对照。** T96 的两档有效 LK 刷新率均产生一个 `fb0`，29 组反例均无 `fb0`。仅开放 `no-map` 预留区中的 4,710,400 字节（720 × 1600，行距 2944）。主机回读核对了像素、行填充和未改动的尾部。替换 `/dev` 后，访客收到重放的 `graphics` 设备 `29:0` 添加事件。原生 DSI、面板与偏压节点仍禁用。另有 27 次合成 F2FS 启动和 12 份检查副本通过。以上均不能证明真机桌面可用。

</details>

<a name="里程碑"></a>
### 文档导航

| 主题 | 里程碑与报告 | 代码与验证 |
|---|---|---|
| 启动与平台 | [T45 EL0](docs/17-bringup-report.md) · [T47 FDT](docs/18-runtime-fdt-t47.md) · [T52 eMMC](docs/21-t52-hardware-result.md) · [T56 SMI/M4U](docs/26-t56-hardware-result.md) | [跟踪与版本横幅](scripts/decode-bringup-ladder.py) · [镜像校验](scripts/test-boot-verifiers.py) |
| Android init | [T59 基础](docs/30-t59-android-foundations.md) · [T60 系统审计](docs/31-t60-live-android-audit.md) · [T61d toybox](docs/34-real-dynamic-toybox.md) · [SELinux](docs/38-real-init-domain-transition-and-bootstrap.md) · [守护进程](docs/41-real-init-vendor-services-and-android-daemons.md) | [PID 1](scripts/qemu-init-handoff.py) · [Binder](scripts/qemu-binder.py) · [启动取证](scripts/android-init-evidence.py) |
| 存储 | [七分区挂载](docs/45-real-init-seven-partition-mounts-and-vold-signal6.md) · [F2FS](docs/48-real-userdata-mount-and-vold-config-gap.md) · [DM](docs/50-five-active-readonly-dm-maps-and-keymaster-gap.md) · [T65 配额](docs/58-f2fs-quota-qemu.md) | [映射](scripts/qemu-dm-linear.py) · [跨内核互读](scripts/qemu-fscrypt.py) · [读取边界](scripts/test-vold-version-read.py) |
| 设备加密存储 | [T97 读取](patches/t97-f2fs-de-read.patch) · [T100 挂载路径](patches/t100-f2fs-mounted-read.patch) · [T101 可执行文件](patches/t101-f2fs-vold-exe.patch) · [T102 映射](patches/t102-f2fs-de-mapping.patch) · [T104 I/O](patches/t104-f2fs-de-io.patch) · [T104b 体积控制](patches/t104b-f2fs-size.patch) | [读取取证](scripts/de-read-evidence.py) · [读取对照](scripts/qemu-de-read.py) · [挂载对照](scripts/qemu-de-mount.py) · [vold 检查](scripts/qemu-vold-guard.py) |
| TEE 与 Keymaster | [Beanpod 依赖](docs/51-keymaster-beanpod-microtrust-tee-gap.md) · [T63 实机](docs/56-teei-t63-hardware.md) · [T64 客户端](docs/57-teei-kernel-client-and-loader.md) · [T67 实机](docs/60-t67-teei-empty-memref-hardware.md) | [T68 阶段](patches/t68-teei-load-stages.patch) · [T75 来源](patches/t75-teei-load-source.patch) · [T89 偏移](patches/t89-teei-shm-offset.patch) · [T91 边界](patches/t91-teei-shm-guards.patch) · [加载取证](scripts/teei-load-evidence.py) |
| Binder 与 Keymaster 回复 | [T98 打开者提示](patches/t98-binder-opener-hints.patch) · [T105 Soter](patches/t105-teei-replies.patch) · [T115 参数元数据](patches/t115-teei-reply-meta.patch) · [T116 状态](patches/t116-teei-reply-status.patch) | [Binder 对照](scripts/qemu-binder.py) · [VFS 往返](scripts/test-teei-vfs-roundtrip.py) |
| Android 13 桌面 | [T169 在 `#150` 上启动 Redroid 桌面](docs/81-t169-android13-redroid-desktop.md) | [加载器与 VNC 隧道](tools/t169/) · [`cap2fb`](tools/t169/cap2fb/) · [T166/`#150` 内核增量与配置](kernel/t169/) · [截图](docs/assets/t169/SHA256SUMS) |
| 显示 | [T54 时钟](docs/22-t54-hardware-result.md) · [T94 DMA 对照](patches/t94-dandelion-display-dma-control.patch) · [T95 Xinli](kernel/panel-xinli-nt36525b.c) · [T96 LK 交接](patches/t96-dandelion-lkfb.patch) · [T103 KMS](patches/t103-dandelion-lkdrm.patch) | [板树构建](scripts/build-display-dtb.py) · [面板总线](scripts/qemu-xinli.py) · [帧缓冲](scripts/qemu-lkfb.py) · [帧缓冲取证](scripts/lkfb-evidence.py) · [DRM / PRIME](scripts/qemu-lkdrm.py) · [T105 彩条](scripts/t105-fb-init.c) |
| 离线驱动 | [T66 PSI 与 cgroup](docs/59-pressure-cgroups-qemu.md) · [显示基础](patches/tc62-display-foundation.notes.md) · [DRM 核心](patches/tc63-drm-core.notes.md) | [CMDQ](scripts/test-cmdq-power.py) · [DMA](scripts/qemu-gem-dma.py) · [仅限 QEMU 的 VKMS](scripts/qemu-vkms.py) · [BTF](scripts/test-btf-image.py) |

### 离线复现

在 Linux 仓库根目录用 Python 3.10 或更新版本运行下列合成检查，无需手机或固件。没有私有文件时，附加的归档对照会跳过。解析通过只说明证据一致，不代表 Android 启动成功。

```sh
python3 -IB scripts/test-android-init-evidence.py
python3 -IB scripts/test-de-read-evidence.py
python3 -IB scripts/test-teei-load-evidence.py
python3 -IB scripts/test-t57-fixture.py
python3 -IB scripts/test-boot-verifiers.py
python3 -IB scripts/test-bringup-ladder.py
python3 -IB scripts/test-lk-framebuffer.py
python3 -IB scripts/test-lkfb-evidence.py
```

<details>
<summary>展开内核补丁顺序、设备树输入和可选离线检查</summary>

1. **T92 基线。** 以 T67 已移植的 TEEI 300 树为起点，不能直接套用原始 ACK。依次应用 T68、T69、T73、T75、T89、T91、T92，合入 [T71](patches/t71-fs-verity-signatures.config) 与 [T74](patches/t74-fscrypt-inline.config) 配置。7 个补丁反向撤销再应用后，11 个文件一致。T92 本地控制台用 `teei-load-evidence.py --strict --require-vfs` 检查。
2. **T96 内核。** 在独立 T92 副本中依序应用 `tc62`、`tc63`、`t77b`、`t78`、`t80`、`t81`、`t84`、`t85`、`t86`、`t95-xinli-lk-match`、`t96-dandelion-lkfb`。反向撤销再应用后，36 个文件逐字节一致。合入 `tc63`、`t77`、`t82` 配置片段，再设 `FB_SIMPLE=y`、`FB_DEVICE=y`、`FRAMEBUFFER_CONSOLE=n`、`DRM_FBDEV_EMULATION=n`、`DRM_SIMPLEDRM=n`。T83 和 T90 是独立实验。
3. **内嵌板树。** 将 `T92` 指向未改动的已构建树。使用它的本地 T63 DTB，输出文件必须是新路径。构建器按顺序应用 T94 和 T95，不用 T79。用 [T47 安装脚本](scripts/install-t47-fdt-override.py)的 `c_array()` 只生成 `drivers/misc/bringup_fdt_blob.h`，完整执行安装脚本会覆盖已打补丁的 C 文件。

```sh
python3 -IB scripts/build-display-dtb.py --xinli "$T92" out/t63-teei-dandelion.dtb out/t95-xinli-disabled.dtb
```

4. **QEMU。** 将 `T96` 指向已导出 UAPI 头文件的可信 ARM64 构建树，准备 Clang/LLD、DTC 工具和 `qemu-system-aarch64`。访客使用合成板树，内核和生成的 DTB 均为本地输入。

```sh
python3 -IB scripts/qemu-lkfb.py --tree "$T96"
```

5. **独立实验。** 不要把所有补丁按编号叠到一棵树上。T96 上依次应用 T97 和 T98，得到带打开者提示的 Binder 对照。T103 则在 T96 上增加 KMS，使用 `DRM_SIMPLEDRM=y`、`FB_SIMPLE=n`。存储实验从 T94 应用 T97（即 T99）开始，再依序应用 T100、T101、T102、T104、T104b。T104b 对整个 `fs/f2fs/file.o` 使用 `-Oz`，不含 T98。
6. **回复探针。** 在 T104b 副本上依次应用 T105 Soter 回复补丁、T115、T116。T116 替换 T115 元数据探针，两版新增观测均限 6 次。跳过读取不等于状态为零。公开补丁只包含回复路径，不是私有测试镜像。独立的 T105 帧缓冲包装程序要求原诊断 init 位于 `/init.t104b`。
7. **可选的离线输入。** `T103` 是已核验的 `#99` 构建，需导出头文件并准备上文的 T95 板树。`ACK`、`BLOSSOM` 分别指向已核验的 ACK 和 Blossom 4.19 源码树。VFS 测试使用带 ASan/UBSan 的 GCC、Clang 和 `llvm-objcopy` 检查 32/64 位样本，无需私人日志。

```sh
python3 -IB scripts/qemu-lkdrm.py --tree "$T103" --prime
python3 -IB scripts/test-teei-vfs-roundtrip.py "$ACK" "$BLOSSOM"
```

</details>

### 工程结构

[历次报告](docs) · [内核源码](kernel) · [补丁与配置](patches) · [工具与探针](scripts) · [参考材料](refs) · [构建笔记](notes) · [贡献指南](CONTRIBUTING.md)

`out/`、原始日志、镜像、标识符和用户数据仅限本地。历史笔记反映当时的实验，当前状态以[最新进展](#最新进展)为准。
