<div align="center">
<h1>dandelion-6.12</h1>
<p><strong>Redmi 9A · MediaTek MT6762G · AArch64</strong></p>
<p>Bringing Android 13 on Redmi 9A from vendor Linux 4.19 to AOSP ACK Linux 6.12.</p>
<p>Real-device bring-up · Android userspace exploration · Reproducible experiments</p>
<p><strong>English (default)</strong> · <a href="#中文">简体中文</a></p>
</div>

---

## English

### Latest progress

> [!IMPORTANT]
> **Latest hardware result: T94 · Linux 6.12.97 `#90` reached `post-fs-data` on the Redmi 9A. Android 13 stopped at `init_user0` (exit 25).**<br>
> **Latest offline result: T96 `#92` registered a one-frame framebuffer in QEMU.** Physical display output, touch and a 6.12 Android home screen remain unverified. This is **not a daily-driver ROM**.

| Area | Hardware evidence · T94, 2026-12-21 |
|---|---|
| Storage | The probe mounted five read-only `dm-linear` devices and verified eight partition aliases. Android mounted seven ext4 partitions read-write and F2FS `/data` as file-encrypted. |
| Android init | The diagnostic PID 1 ran real second-stage init in a child namespace with SELinux enforcing. Both mount phases and `perform_apex_config` succeeded. |
| File services | `fsverity_init` exited 0, compared with 255 on [T67](docs/60-t67-teei-empty-memref-hardware.md). XTS used `blk-crypto-fallback`, not evidence of hardware acceleration. |
| Microtrust TEE | After `TEEI_BOOT_OK`, **16 driver requests and 5 TA requests** failed during `TEEC_OpenSession`. Request 22 reached the kernel list; this does not prove service readiness. |
| User storage | `enablefilecrypto` exited 0. Keystore2 exited 1 and `earlyBootEnded` reported −129. `vold` reported a version mismatch during `init_user0`, which triggered a recovery request. |

**Where loading stopped.** All 21 failures had `gp=0xffff0008` (`ITEM_NOT_FOUND`), `origin=3`, `source=reply`. In T92 the last failure returned at 8.728 s, before the IRQ 154 warning at 8.774 s during request 22. T67, T91 and T92 all logged a missing `wait_for_keymaster` service and two unmatched Keymaster interface starts before the kernel unlock marker. This sequence does not establish whether the HAL eventually registered or what caused the `vold` error.

**T92 · shared file-service activity.** The [VFS probe](patches/t92-teei-vfs-checkpoints.patch) recorded 23 checkpoints: **66 notifications, 66 reads, 66 writes and 0 interrupted reply waits** across the batch. The three activity counters each rose by 16 in window 11, by 10 in window 22 and by 2 in each remaining window. The longest request shifted from slot 15 (167 ms) in T91 to slot 11 (166 ms) in T92. Other clients can share this channel. The counts rule out complete inactivity, not a failed file lookup. They identify neither a file nor the caller. The probe records no payloads, filenames or identifiers.

**Hardware controls.** The original 4.19.127 kernel booted the same Android 13 installation to a user-confirmed interactive desktop. The T93 attempt left the T92 `#88` console, so execution of `#89` is unconfirmed. T94 disabled four display DMA consumers. Its full kernel banner and all 1,679 trace entries matched `#90`. The trace alone also matched `#89`; that is why the [verifier](scripts/decode-bringup-ladder.py) checks both. The T94 display domain powered on and unused clock/domain cleanup was skipped. Neither event proves that scanout survived.

**T96 · offline only.** The [LK handoff](patches/t96-dandelion-lkfb.patch) checks the packed Xinli tag, the dedicated `no-map` range and the kernel memory map. It exposes only 4,710,400 bytes (720 × 1600, stride 2944), not the entire reservation. In [31 QEMU cases](scripts/qemu-lkfb.py), two rate tags passed and 29 controls produced no `fb0`. Host readback checked all pixels, row padding and the untouched tail. After replacing `/dev`, the guest received a replayed `graphics` add event for `29:0`; it did not run Android `ueventd`. [F2FS tests](scripts/qemu-fscrypt.py) passed 27 synthetic boots and 12 checked copies. This does not establish the cause of the real `vold` error.

> [!WARNING]
> Real init mounts partitions read-write. T94 logged an `fsck.f2fs` superblock update. The last verified return to recovery retained T94 diagnostic boot; recovery, vbmeta and the first 4 MiB of super matched their pre-test hashes. A boot backup cannot restore user data. **This is not a flashing guide.**

### Scope and boundaries

This project advances step by step from a booting kernel toward a real Android userspace. Each item under “what already works” was observed at the stated layer on hardware.

#### What already works

- **Kernel and platform resources:** runtime FDT switching, pwrap/PMIC with 33 regulators, SWIOTLB, eMMC, four clock providers, SCPSYS, and SMI/LARB/M4U.
- **Storage discovery and mounting:** real eMMC partition enumeration; five read-only mappings for the super logical partitions; read-write mounts and filesystem checks on seven ext4 data partitions; F2FS `/data` mounted.
- **Real Android initialization:** independently loaded SELinux policy reaches enforcing mode; real init transitions domains, performs early and late mounts, configures APEX, and requests file-encryption setup.
- **Microtrust kernel-side startup:** the TEEI driver passes reserved shared memory, firmware Stage1, CQ/NQ, CAPI, and the driver-loading entry point.

#### What remains unresolved

- [ ] **User-storage initialization:** the `vold` version check and Keystore/Keymaster service state; `init_user0` has not succeeded.
- [ ] **TEE userspace completeness:** why 16 driver and 5 TA opens returned `ITEM_NOT_FOUND`, and whether IRQ 154 affects later calls.
- [ ] **Android framework:** Zygote, SystemServer, and SurfaceFlinger staying healthy, plus display and boot animation.
- [ ] **Daily usability:** stability, power, wireless connectivity, cameras/audio and other peripherals, and moving from the diagnostic init to the real boot chain.

> These problems were not solved together by one “TEE fix”. Neither `TEEI_BOOT_OK` nor a successful `/data` mount proves that Android has booted.

### Milestones

| Stage | Key result or boundary | Records |
|---|---|---|
| **T45–T56** | From an EL0 self-test to real peripherals: eight CPUs, pwrap/PMIC, eMMC HS200, clocks, SCPSYS, and SMI/LARB/M4U. | [Early report](docs/17-bringup-report.md) · [T56](docs/26-t56-hardware-result.md) |
| **T59–T61d** | Binder/binderfs, SELinux, and Device Mapper foundations; audit of the current ROM; dynamic toybox exits normally with status 0. | [T59](docs/30-t59-android-foundations.md) · [T61d](docs/34-real-dynamic-toybox.md) |
| **T61k–T61t** | Real init completes an enforcing domain transition; all seven real ext4 partitions pass read-write mounts, e2fsck, and remounts. | [Domain transition](docs/38-real-init-domain-transition-and-bootstrap.md) · [Seven mounts](docs/45-real-init-seven-partition-mounts-and-vold-signal6.md) |
| **T61w–T61z** | Built-in F2FS security xattrs and XTS allow the first successful `/data` mount; runtime sysfs device numbers activate all five real read-only DM mappings; the crypto path waits for Keymaster/Keystore. | [F2FS mount](docs/48-real-userdata-mount-and-vold-config-gap.md) · [Five DM mappings](docs/50-five-active-readonly-dm-maps-and-keymaster-gap.md) |
| **T63 · `#74`** | Real vendor libraries from this ROM establish that Keymaster depends on Microtrust TEE. TEEI platform DT enables `TEEI_BOOT_OK`, exposing client errors and the vold version mismatch. | [TEE dependency](docs/51-keymaster-beanpod-microtrust-tee-gap.md) · [T63 hardware](docs/56-teei-t63-hardware.md) |
| **T64–T66 · `#75`–`#78`** | Offline progress: typed kernel TEE client sessions and loader error accounting; synthetic F2FS quota controls; PSI and Android 13-compatible cgroups under diskless QEMU. | [T64/T64b](docs/57-teei-kernel-client-and-loader.md) · [T65](docs/58-f2fs-quota-qemu.md) · [T66](docs/59-pressure-cgroups-qemu.md) |
| **T67 · `#79`** | Fixes the internal offset for an empty end reference; hardware client initialization errors no longer recur. `/data` mounting and initial Android steps coexist with partial TEE loading and failed user-storage initialization. | [T67 hardware](docs/60-t67-teei-empty-memref-hardware.md) |
| **T68–T76** | Per-request loading stages and error source; signature support, software fallback and checked DM mounts. | [Stages](patches/t68-teei-load-stages.patch) · [Source](patches/t75-teei-load-source.patch) · [Mount tests](scripts/qemu-dm-linear.py) |
| **T77–T86 / T90** | Offline CMDQ, I²C, DSI, DMA heaps, DRM and BTF experiments. VKMS is for QEMU only. | [CMDQ](scripts/test-cmdq-power.py) · [DMA](scripts/qemu-gem-dma.py) · [VKMS](scripts/qemu-vkms.py) · [BTF](scripts/test-btf-image.py) |
| **T89–T91 · `#87`** | Shared-memory offset and bounds checks. T91 still stopped at `post-fs-data`. | [Offset](patches/t89-teei-shm-offset.patch) · [Bounds](patches/t91-teei-shm-guards.patch) · [Init evidence](scripts/android-init-evidence.py) |
| **T92 · `#88`** | On hardware, the shared VFS channel was active. All 22 loader outcomes matched T91. | [VFS checkpoints](patches/t92-teei-vfs-checkpoints.patch) · [Loader evidence](scripts/teei-load-evidence.py) |
| **T93–T94 · `#89`–`#90`** | Only `#90` confirmed on hardware. User storage still failed after the display DMA change. | [DMA control](patches/t94-dandelion-display-dma-control.patch) · [Binder](scripts/qemu-binder.py) · [PID 1](scripts/qemu-init-handoff.py) |
| **T95–T96 · `#91`–`#92`** | Synthetic panel bus and firmware framebuffer tested separately. Native DSI, panel and bias nodes remain disabled. | [Xinli panel](kernel/panel-xinli-nt36525b.c) · [Board](scripts/build-display-dtb.py) · [Frame evidence](scripts/lkfb-evidence.py) |

### Reproduce the checks offline

From the repository root, run the synthetic cases with Python 3.10+. Archive checks skip when private images are absent. No phone or firmware is needed.

```sh
python3 -IB scripts/test-android-init-evidence.py
python3 -IB scripts/test-teei-load-evidence.py
python3 -IB scripts/test-t57-fixture.py
python3 -IB scripts/test-boot-verifiers.py
python3 -IB scripts/test-bringup-ladder.py
python3 -IB scripts/test-lk-framebuffer.py
python3 -IB scripts/test-lkfb-evidence.py
```

For the kernel delta, start with the **T67 TEEI 300 port**, not pristine ACK. Apply the T68, T69, T73, T75, T89, T91 and T92 patches in that order, with the [T71](patches/t71-fs-verity-signatures.config) and [T74](patches/t74-fscrypt-inline.config) configuration fragments. The seven patches were reverse-applied and reapplied on a temporary copy: all 11 affected files matched the T92 build tree. For locally held consoles, `teei-load-evidence.py --strict` requires per-request results; add `--require-vfs` for T92. A passing parser validates the evidence, not Android startup.

**T96 display path.** On a disposable T92 tree apply `tc62`, `tc63`, `t77b`, `t78`, `t80`, `t81`, `t84`, `t85`, `t86`, `t95-xinli-lk-match`, `t96-dandelion-lkfb` from [patches](patches), in order. All 36 affected files matched after reversing and reapplying the series. Build the **separate** embedded DTB with `python3 -IB scripts/build-display-dtb.py --xinli "$T92" out/t63-teei-dandelion.dtb out/t95-xinli-disabled.dtb` from an unmodified T92 tree and its T63 DTB. This applies T94 then T95, not the T79 bias experiment. Generate only `drivers/misc/bringup_fdt_blob.h` using `c_array()` from [the T47 installer](scripts/install-t47-fdt-override.py); rerunning the installer would overwrite the patched C file.

Use the `tc63`, `t77`, `t82` config fragments, then set `FB_SIMPLE=y`, `FB_DEVICE=y`, `FRAMEBUFFER_CONSOLE=n`, `DRM_FBDEV_EMULATION=n`, `DRM_SIMPLEDRM=n`. Neither T83 nor T90 is required. With a trusted ARM64 build, exported UAPI headers, Clang/LLD, DTC tools and `qemu-system-aarch64`, run `python3 -IB scripts/qemu-lkfb.py --tree "$T96"`. The guest substitutes a synthetic embedded tree, not the phone's board. Kernel builds and generated DTBs are local inputs, not downloads.

### Verified capabilities

| Layer | Observed on hardware or in reproducible tests | Still unproven |
|---|---|---|
| Kernel and drivers | `#90` reached Android init on the device; platform clocks, power domains, storage, and TEEI enter the boot chain. | All vendor drivers running reliably long-term; complete peripherals. |
| Storage | Real eMMC HS200; GUID partitions; five read-only DM mappings for super; seven ext4 read-write mounts and fsck; F2FS `/data` mounted. | Unlocked user data or a usable user volume; original encryption and data integrity. |
| SELinux and init | Real policy accepted and enforcing; actual init second stage, vendor self-tests, numerous service start requests, bootstrap/linkerconfig. | Every service healthy and resident; full Android `boot completed`. |
| TEE and keys | TEEI firmware startup completes; the Keymaster 4.0 Beanpod dependency on TEE is identified; offline client and loader improvements pass regression. | All 22 load requests succeeding; working Keystore/Keymaster; usable CE keys. |
| Graphics and framework | T54's four display-related clock providers bind on hardware; Rabbit DRM and the display foundation build and link offline. | Real DRM/KMS output, completed SurfaceFlinger initialization, boot animation, or a touch-driven home screen. |

### Repository layout

```text
dandelion-6.12/
├─ docs/       Hardware logs, negative controls, boundaries, and handoff notes by round
├─ patches/    Reviewable driver patches, config fragments, and experiment branches
├─ scripts/    QEMU regression, boot-image packing, log validators, and diagnostic probes
├─ kernel/     Kernel-side bring-up material
└─ out/        Local private images and raw logs; ignored by Git
```

- **Reproducibility first:** every key conclusion should map to a visible log marker, exit status, or control test. Offline passes, successful driver probes, and a ready Android userspace are recorded separately.
- **Raw evidence stays private:** full boot images, user-partition contents, key identifiers, UUIDs, and raw logs stay local.
- **Before contributing:** read the [contributing conventions](CONTRIBUTING.md) and the [flashing safety record](docs/15-flash-safety.md). This project is not a universal flashing guide.

### Documentation map

| I want to understand… | Start here |
|---|---|
| **Latest hardware status** | [T94 hardware vs. T96 offline](#latest-progress) · [Reproduce the checks](#reproduce-the-checks-offline) |
| **How TEE relates to Keymaster** | [Keymaster Beanpod's dependency on Microtrust TEE](docs/51-keymaster-beanpod-microtrust-tee-gap.md) · [T63 TEEI hardware report](docs/56-teei-t63-hardware.md) |
| **How real Android init got here** | [T61p vendor services and daemons](docs/41-real-init-vendor-services-and-android-daemons.md) · [T61t seven mounts](docs/45-real-init-seven-partition-mounts-and-vold-signal6.md) · [T61z five read-only DM mappings](docs/50-five-active-readonly-dm-maps-and-keymaster-gap.md) |
| **Offline tests and driver methods** | [T64/T64b TEE kernel client and loader](docs/57-teei-kernel-client-and-loader.md) · [T65 F2FS quota QEMU controls](docs/58-f2fs-quota-qemu.md) · [T66 PSI and legacy cgroups](docs/59-pressure-cgroups-qemu.md) |
| **Low-level bring-up from 4.19 to 6.12** | [T45–T52 runtime FDT and drivers](docs/18-runtime-fdt-t47.md) · [T52 SWIOTLB and eMMC](docs/21-t52-hardware-result.md) · [T56 SCPSYS/SMI/M4U](docs/26-t56-hardware-result.md) · [T59 Android foundations](docs/30-t59-android-foundations.md) |
| **Full archive and handoff** | [All reports](docs) · [Patches](patches) · [Tools and probes](scripts) · [Test system and version facts](docs/31-t60-live-android-audit.md) |

Editorial rule: record raw observations before conclusions, and preserve correction notes when later hardware evidence overturns a hypothesis. This page and the latest dedicated report define current status; older memos are never updated retroactively to claim later progress.

---

## 中文

### 最新进展

> [!IMPORTANT]
> **最新实机结果：Redmi 9A 的 T94 · Linux 6.12.97 `#90` 到达 `post-fs-data`，Android 13 仍因 `init_user0` 退出 25 而停止。**<br>
> **最新离线结果：T96 `#92` 已在 QEMU 注册单帧缓冲。** 尚未验证实体屏幕输出、触控或 6.12 下的 Android 桌面，**不是可日用的 ROM**。

| 领域 | 真机证据 · T94，2026-12-21 |
|---|---|
| 存储 | 探针挂载了 5 个只读 `dm-linear` 设备，核验了 8 个分区别名。Android 以读写方式挂载 7 个 ext4 分区，挂载 F2FS `/data` 并识别出文件加密。 |
| Android init | 诊断 PID 1 在子命名空间运行真实的第二阶段 init，SELinux 处于 enforcing。早、晚两轮挂载和 `perform_apex_config` 均成功。 |
| 文件服务 | `fsverity_init` 退出码从 [T67](docs/60-t67-teei-empty-memref-hardware.md) 的 255 变为 0。XTS 使用 `blk-crypto-fallback`，不代表硬件加速已生效。 |
| Microtrust TEE | `TEEI_BOOT_OK` 后，**16 个驱动请求和 5 个 TA 请求**在 `TEEC_OpenSession` 失败。第 22 项加入了内核列表，不代表服务已就绪。 |
| 用户存储 | `enablefilecrypto` 退出 0。Keystore2 退出 1，`earlyBootEnded` 报 −129。`vold` 在 `init_user0` 期间报告版本不匹配，随后触发恢复重启请求。 |

**加载停在哪里。** 21 次失败均为 `gp=0xffff0008`（`ITEM_NOT_FOUND`）、`origin=3`、`source=reply`。T92 最后一次失败在 8.728 秒返回，IRQ 154 警告到 8.774 秒才在第 22 项期间出现。T67、T91、T92 都记录了 `wait_for_keymaster` 服务不存在，且在内核解锁标记前有两次 Keymaster 接口启动请求未匹配。这些时序不足以判定 HAL 最终是否注册，也不能解释 `vold` 版本不匹配的根因。

**T92 · 共享文件服务通道。** [VFS 探针](patches/t92-teei-vfs-checkpoints.patch) 记录了 23 个检查点，整批共 **66 次通知、66 次读、66 次写，等待回复时被中断 0 次**。前三个计数在第 11 个窗口各增加 16 次，第 22 个窗口各增加 10 次，其余每个窗口各增加 2 次。耗时最长的请求从 T91 的第 15 项（167 毫秒）变为 T92 的第 11 项（166 毫秒）。其他客户端也能使用这个通道。计数排除了全程没有活动的情况，但不能证明文件查找成功，也不能确定具体文件或调用者。探针不记录载荷、文件名或标识符。

**实机对照。** 同一套 Android 13 使用原 4.19.127 内核时，用户确认能进入桌面并操作。T93 测试留下的是 T92 `#88` 的旧控制台，不能确认 `#89` 执行过。T94 禁用了四个显示 DMA 消费者，完整内核版本横幅和 1,679 个跟踪项全部与 `#90` 匹配。单看跟踪项也能匹配 `#89`，因此[核验工具](scripts/decode-bringup-ladder.py)会同时比对两者。T94 的显示电源域完成上电，内核跳过闲置时钟和电源域清理；两者都不能证明画面持续输出。

**T96 · 仅离线。** [LK 交接补丁](patches/t96-dandelion-lkfb.patch)核对 Xinli 打包标签、独占的 `no-map` 预留区和内核内存映射，仅开放 4,710,400 字节（720 × 1600，行距 2944），不开放整块预留区。[31 组 QEMU 测试](scripts/qemu-lkfb.py)中，两档刷新率标签通过，29 组对照均未生成 `fb0`。主机回读核对了全部像素、每行填充和未改动的尾部。替换 `/dev` 后，访客收到了重放的 `graphics` 设备 `29:0` 添加事件，但没有运行 Android `ueventd`。[F2FS 测试](scripts/qemu-fscrypt.py)的 27 次合成启动和 12 份检查副本均通过，不能据此确定实机 `vold` 报错的根因。

> [!WARNING]
> 真实 init 以读写方式挂载分区。T94 记录了 `fsck.f2fs` 更新超级块。最后一次回到 Recovery 核验时保留 T94 诊断 boot，recovery、vbmeta 和 super 前 4 MiB 的摘要与测试前一致。boot 备份不能还原用户数据。**这里不提供刷机教程。**

### 当前边界

项目从“内核能启动”逐层推进到真实 Android 用户态。“已经打通”中的每一项，都只表示对应环节在所列层次上得到了真机验证。

#### 已经打通的链条

- **内核与平台资源**：运行时 FDT 切换、pwrap/PMIC 与 33 个 regulator、SWIOTLB、eMMC、四个时钟提供者、SCPSYS、SMI/LARB/M4U。
- **存储发现与挂载**：真实 eMMC 分区枚举；super 五个逻辑分区的只读映射；七个 ext4 数据分区的读写挂载与文件系统检查；F2FS `/data` 挂载。
- **真实 Android 初始化**：独立加载的 SELinux 策略进入 enforcing；真实 init 完成域转换，执行早期和后期挂载、APEX 配置与文件加密启用请求。
- **Microtrust 内核侧启动**：TEEI 驱动程序经过预留共享内存、固件 Stage1、CQ/NQ、CAPI 和驱动加载入口。

#### 仍需解决

- [ ] **用户存储初始化**：`vold` 的版本检查与 Keystore/Keymaster 服务状态；`init_user0` 尚未成功。
- [ ] **TEE 用户态完整性**：16 个驱动和 5 个 TA 打开会话时返回 `ITEM_NOT_FOUND` 的原因，以及 IRQ 154 是否影响后续调用。
- [ ] **Android 系统框架**：Zygote、SystemServer、SurfaceFlinger 正常常驻，显示与开机动画。
- [ ] **日用质量**：稳定性、功耗、无线连接、相机/音频等完整外设，以及从诊断 init 过渡到真实启动链。

> 以上问题没有被同一个“TEE 修复”一并解决，也不能仅凭 `TEEI_BOOT_OK` 或 `/data` 挂载成功推导 Android 已启动。

### 里程碑

| 阶段 | 关键结果或边界 | 记录 |
|---|---|---|
| **T45–T56** | 从 EL0 自检到真实外设：8 核、pwrap/PMIC、eMMC HS200、时钟、SCPSYS、SMI/LARB/M4U。 | [早期报告](docs/17-bringup-report.md) · [T56](docs/26-t56-hardware-result.md) |
| **T59–T61d** | Binder/binderfs、SELinux、Device Mapper 基础能力；读取当前 ROM；动态 toybox 正常退出 0。 | [T59](docs/30-t59-android-foundations.md) · [T61d](docs/34-real-dynamic-toybox.md) |
| **T61k–T61t** | 真实 init 完成 enforcing 域转换；七个真实 ext4 分区全部读写挂载、e2fsck 和重挂成功。 | [域转换](docs/38-real-init-domain-transition-and-bootstrap.md) · [七分区挂载](docs/45-real-init-seven-partition-mounts-and-vold-signal6.md) |
| **T61w–T61z** | 内建 F2FS security xattr 与 XTS 后 `/data` 首次挂载成功；运行时 sysfs 设备号使五张真实只读 DM 映射全部激活；加密路径等待 Keymaster/Keystore。 | [F2FS 挂载](docs/48-real-userdata-mount-and-vold-config-gap.md) · [五张 DM 映射](docs/50-five-active-readonly-dm-maps-and-keymaster-gap.md) |
| **T63 · `#74`** | 首次从该 ROM 的真实 vendor 库确认 Keymaster 依赖 Microtrust TEE；接入 TEEI 平台 DT 后打印 `TEEI_BOOT_OK`，客户端错误和 vold 版本不匹配暴露。 | [TEE 依赖分析](docs/51-keymaster-beanpod-microtrust-tee-gap.md) · [T63 实机](docs/56-teei-t63-hardware.md) |
| **T64–T66 · `#75`–`#78`** | 离线推进：内核 TEE 客户端改为类型化会话、加载器错误计数；合成 F2FS 配额对照；无盘 QEMU 的 PSI 与 Android 13 兼容控制器验证。 | [T64/T64b](docs/57-teei-kernel-client-and-loader.md) · [T65](docs/58-f2fs-quota-qemu.md) · [T66](docs/59-pressure-cgroups-qemu.md) |
| **T67 · `#79`** | 修复空尾引用内部偏移；真机客户端初始化错误未重现。`/data` 挂载与部分 Android 初始化成功，但 TEE 加载不完整，用户存储初始化仍失败。 | [T67 实机](docs/60-t67-teei-empty-memref-hardware.md) |
| **T68–T76** | 分项记录加载阶段和错误来源，启用签名支持、软件回退和经核验的 DM 挂载。 | [阶段](patches/t68-teei-load-stages.patch) · [来源](patches/t75-teei-load-source.patch) · [挂载测试](scripts/qemu-dm-linear.py) |
| **T77–T86 / T90** | 离线 CMDQ、I²C、DSI、DMA 堆、DRM 与 BTF 实验。VKMS 仅供 QEMU 使用。 | [CMDQ](scripts/test-cmdq-power.py) · [DMA](scripts/qemu-gem-dma.py) · [VKMS](scripts/qemu-vkms.py) · [BTF](scripts/test-btf-image.py) |
| **T89–T91 · `#87`** | 修复共享内存偏移和范围检查。T91 实机仍停在 `post-fs-data`。 | [偏移](patches/t89-teei-shm-offset.patch) · [边界](patches/t91-teei-shm-guards.patch) · [启动取证](scripts/android-init-evidence.py) |
| **T92 · `#88`** | 实机确认共享 VFS 通道有活动，22 项加载结果与 T91 逐项一致。 | [VFS 检查点](patches/t92-teei-vfs-checkpoints.patch) · [加载取证](scripts/teei-load-evidence.py) |
| **T93–T94 · `#89`–`#90`** | 两者中只有 `#90` 确认真机执行；改变显示 DMA 配置后，用户存储初始化仍失败。 | [DMA 对照](patches/t94-dandelion-display-dma-control.patch) · [Binder](scripts/qemu-binder.py) · [PID 1](scripts/qemu-init-handoff.py) |
| **T95–T96 · `#91`–`#92`** | 分别验证模拟面板总线与固件帧缓冲。原生 DSI、面板和偏压节点仍禁用。 | [Xinli 面板](kernel/panel-xinli-nt36525b.c) · [板树](scripts/build-display-dtb.py) · [帧缓冲取证](scripts/lkfb-evidence.py) |

### 离线复现

在仓库根目录用 Python 3.10 或更新版本运行合成测试。无需手机或固件；没有私有镜像时额外的归档对照会标为跳过。

```sh
python3 -IB scripts/test-android-init-evidence.py
python3 -IB scripts/test-teei-load-evidence.py
python3 -IB scripts/test-t57-fixture.py
python3 -IB scripts/test-boot-verifiers.py
python3 -IB scripts/test-bringup-ladder.py
python3 -IB scripts/test-lk-framebuffer.py
python3 -IB scripts/test-lkfb-evidence.py
```

内核增量以 **T67 已移植的 TEEI 300 树**为起点，不能直接套在原始 ACK 上。依次应用 T68、T69、T73、T75、T89、T91、T92 补丁，并合入 [T71](patches/t71-fs-verity-signatures.config) 和 [T74](patches/t74-fscrypt-inline.config) 配置片段。已在临时副本中反向撤销再依序应用 7 个补丁，涉及的 11 个文件与 T92 构建树逐字节一致。分析本地控制台时，`teei-load-evidence.py --strict` 要求逐项结果；T92 再加 `--require-vfs`。解析通过只表明证据完整，不代表 Android 启动成功。

**T96 显示路径。** 在独立的 T92 副本中，按顺序应用[补丁目录](patches)中的 `tc62`、`tc63`、`t77b`、`t78`、`t80`、`t81`、`t84`、`t85`、`t86`、`t95-xinli-lk-match`、`t96-dandelion-lkfb`。反向撤销后再应用，涉及的 36 个文件逐字节一致。**单独**生成内嵌 DTB：使用未改动的 T92 树及其 T63 板树执行 `python3 -IB scripts/build-display-dtb.py --xinli "$T92" out/t63-teei-dandelion.dtb out/t95-xinli-disabled.dtb`。它按顺序应用 T94 和 T95，不使用 T79 偏压实验板树。用 [T47 安装脚本](scripts/install-t47-fdt-override.py)中的 `c_array()` 只生成 `drivers/misc/bringup_fdt_blob.h`；重新执行完整安装脚本会覆盖已打补丁的 C 文件。

使用 `tc63`、`t77`、`t82` 配置片段，再设 `FB_SIMPLE=y`、`FB_DEVICE=y`、`FRAMEBUFFER_CONSOLE=n`、`DRM_FBDEV_EMULATION=n`、`DRM_SIMPLEDRM=n`。无需 T83 或 T90。准备可信的 ARM64 构建树、导出的 UAPI 头文件、Clang/LLD、DTC 工具和 `qemu-system-aarch64` 后，执行 `python3 -IB scripts/qemu-lkfb.py --tree "$T96"`。访客用合成板树替换内嵌板树，不在虚拟机上驱动真机硬件。内核和生成的 DTB 是本地输入，不提供下载。

### 已验证的能力

| 层次 | 真机或可复现测试中观察到的结果 | 尚未证明 |
|---|---|---|
| 内核与驱动 | `#90` 在真实设备到达 Android init；平台时钟、电源域、存储和 TEEI 进入启动链。 | 所有 vendor 驱动可长期稳定运行；外设完整。 |
| 存储 | 真实 eMMC HS200；GUID 分区；super 五分区只读 DM；七个 ext4 读写挂载与 fsck；F2FS `/data` 挂载。 | 用户数据已解锁或可正常使用；原厂加密与数据完整。 |
| SELinux 与 init | 真实策略被接受并 enforcing；真实 init 第二阶段、vendor 自检、多个服务启动请求、bootstrap/linkerconfig。 | 所有服务健康常驻；完整 Android `boot completed`。 |
| TEE 与密钥 | TEEI 固件启动完成；Keymaster 4.0 Beanpod 对 TEE 的依赖已定位；离线客户端和加载器增强通过回归。 | 22 个加载请求全部成功；Keystore/Keymaster 正常工作；CE 密钥可用。 |
| 图形与框架 | T54 的四个显示相关时钟提供者已在真机绑定；Rabbit DRM 与显示基础已离线编译、链接。 | DRM/KMS 实机显示、SurfaceFlinger 完成初始化、开机动画或触控桌面。 |

### 工程结构

```text
dandelion-6.12/
├─ docs/       按轮次记录实机日志、阴性对照、边界和交接
├─ patches/    可独立审阅的驱动补丁、配置片段与实验分支
├─ scripts/    QEMU 回归、启动镜像打包、日志验证与诊断探针
├─ kernel/     内核侧 bring-up 相关材料
└─ out/        本地私有镜像与原始日志，被 Git 忽略，不入库
```

- **可复现优先**：每个关键结论尽量对应一条可查看的日志标记、退出状态或对照测试；离线通过、驱动 probe 成功、真实 Android 用户态就绪分开记录。
- **原始证据不公开**：完整启动镜像、用户分区内容、密钥标识、UUID 和原始日志留在本地。
- **开始贡献之前**：先读 [贡献约定](CONTRIBUTING.md) 与 [刷写安全记录](docs/15-flash-safety.md)。本项目不是通用刷机指南。

### 文档导航

| 想了解 | 推荐入口 |
|---|---|
| **最新实机状态** | [T94 实机与 T96 离线进度](#最新进展) · [离线复现](#离线复现) |
| **TEE 与 Keymaster 为什么相关** | [Keymaster Beanpod 对 Microtrust TEE 的依赖](docs/51-keymaster-beanpod-microtrust-tee-gap.md) · [T63 TEEI 真机报告](docs/56-teei-t63-hardware.md) |
| **Android init 如何走到今天** | [T61p 守护进程与服务](docs/41-real-init-vendor-services-and-android-daemons.md) · [T61t 七分区挂载](docs/45-real-init-seven-partition-mounts-and-vold-signal6.md) · [T61z 五张只读 DM 映射](docs/50-five-active-readonly-dm-maps-and-keymaster-gap.md) |
| **离线测试与驱动方法** | [T64/T64b TEE 内核客户端与加载器](docs/57-teei-kernel-client-and-loader.md) · [T65 F2FS 配额 QEMU 对照](docs/58-f2fs-quota-qemu.md) · [T66 PSI 与旧版 cgroup](docs/59-pressure-cgroups-qemu.md) |
| **从 4.19 到 6.12 的底层 bring-up** | [T45–T52 运行期 FDT 与驱动](docs/18-runtime-fdt-t47.md) · [T52 SWIOTLB 与 eMMC](docs/21-t52-hardware-result.md) · [T56 SCPSYS/SMI/M4U](docs/26-t56-hardware-result.md) · [T59 Android 内核基石](docs/30-t59-android-foundations.md) |
| **完整档案与交接** | [全部文档](docs) · [补丁](patches) · [工具与探针](scripts) · [测试系统与版本事实](docs/31-t60-live-android-audit.md) |

维护约定：新实验先记录原始观察，再写结论；被后续真机推翻的假设保留更正说明。当前状态以本页和最新专题报告为准，早期备忘中的阶段性表述不回填。

---

<div align="center"><sub>Evidence first: record what the device actually did. · 以可复核的真机证据推进，而不是用里程碑名称代替启动成功。</sub></div>
