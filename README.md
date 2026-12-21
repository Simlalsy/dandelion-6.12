# dandelion-6.12

**Redmi 9A · MediaTek MT6762G · ARM64 · Android 13 on Linux 6.12**

[English](#english) · [简体中文](#中文) · [Offline checks](#reproduce-the-checks-offline) · [离线复现](#离线复现) · [Hardware safety / 实机安全](docs/15-flash-safety.md)

## English

### Latest progress

**The Redmi 9A reaches Android `post-fs-data` on Linux 6.12.97, but not the home screen.** The same Android 13 installation reached an interactive desktop with the original 4.19.127 kernel. This repository contains bring-up experiments, not a ROM.

| Evidence | Result | Still unverified |
|---|---|---|
| **Device · T94 `#90` · 2026-12-21** | Real second-stage init ran in a child PID namespace with SELinux enforcing. F2FS `/data` mounted. `vold` reported a version mismatch during `init_user0`, which exited 25. | Usable user storage, Keystore/Keymaster readiness and a complete Android boot. |
| **QEMU · T96 `#92`** | Two valid LK rate tags produced a single framebuffer. All 29 negative controls produced no `fb0`. | Physical scanout, touch, Android `ueventd`, SurfaceFlinger and the launcher. |

> [!WARNING]
> Real init mounts partitions read-write. T94 logged an `fsck.f2fs` superblock update. A boot backup cannot restore user data. Read the [safety record](docs/15-flash-safety.md) before any hardware work. The checks below do not flash a device.

<a name="scope-and-boundaries"></a><a name="verified-capabilities"></a><a name="what-already-works"></a><a name="what-remains-unresolved"></a>
<details>
<summary>Hardware evidence, negative controls and remaining risks</summary>

- **Platform.** Eight CPUs, runtime FDT switching, pwrap/PMIC with 33 regulators, SWIOTLB, eMMC HS200, four display clock providers, SCPSYS and SMI/LARB/M4U reached their recorded milestones. Microtrust entered Stage1, CQ/NQ, CAPI and driver loading. This is not evidence of long-term peripheral stability.
- **Build index.** T63 `#74` · T64–T66 `#75`–`#78` (offline) · T67 `#79` · T91 `#87` · T92 `#88` · T93 `#89` (unconfirmed) · T94 `#90` · T95–T96 `#91`–`#92` (offline).
- **Storage and init.** The probe verified eight partition aliases and five read-only `dm-linear` mappings. Android mounted seven ext4 partitions read-write, recognized file encryption on `/data` and completed both mount phases and `perform_apex_config`. `fsverity_init` improved from exit 255 in T67 to 0. XTS used `blk-crypto-fallback`, not proof of hardware acceleration.
- **Failure sequence.** `enablefilecrypto` exited 0, Keystore2 exited 1 and `earlyBootEnded` reported −129. The `init_user0` failure triggered a recovery request. Neither the mount nor `TEEI_BOOT_OK` proves unlock. The cause of the mismatch is unknown.
- **Microtrust.** 16 driver and 5 TA opens failed at `TEEC_OpenSession` with `gp=0xffff0008` (`ITEM_NOT_FOUND`), `origin=3`, `source=reply`. Request 22 reached the kernel list only. T67, T91 and T92 logged a missing `wait_for_keymaster` service and two unmatched interface starts before the kernel unlock marker. They do not establish final HAL registration.
- **T92 timing.** The last failed open returned at 8.728 s; the IRQ 154 warning came at 8.774 s during request 22. Across 23 [VFS checkpoints](patches/t92-teei-vfs-checkpoints.patch), 66 notifications, 66 reads, 66 writes and 0 interrupted waits show shared-channel activity, not successful lookups. Each activity counter rose by 16 in window 11, 10 in window 22 and 2 elsewhere. The longest request moved from slot 15 (167 ms, T91) to slot 11 (166 ms, T92).
- **Build identity.** T93 left a stale T92 `#88` console. All 1,679 trace entries matched both `#89` and `#90`; only the full banner confirmed `#90` on T94. With four DMA consumers disabled, T94 reached init. Display-domain power-on and skipped clock/domain cleanup do not prove scanout. On return to recovery, T94 diagnostic boot remained installed; recovery, vbmeta and the first 4 MiB of super matched pre-test hashes.
- **Offline controls.** T96 exposed only 4,710,400 bytes (720 × 1600, stride 2944) of the `no-map` reservation. Host readback verified pixels, row padding and the untouched tail. After `/dev` replacement, the guest received a replayed `graphics` add event for `29:0`. Native DSI, panel and bias nodes stayed disabled. Separately, 27 synthetic F2FS boots and 12 checked copies passed. None establishes a working device desktop.

</details>

<a name="milestones"></a>
### Documentation map

| Topic | Milestones and reports | Code and checks |
|---|---|---|
| Boot and platform | [T45 EL0](docs/17-bringup-report.md) · [T47 FDT](docs/18-runtime-fdt-t47.md) · [T52 eMMC](docs/21-t52-hardware-result.md) · [T56 SMI/M4U](docs/26-t56-hardware-result.md) | [Trace and banner](scripts/decode-bringup-ladder.py) · [Boot checks](scripts/test-boot-verifiers.py) |
| Android init | [T59 foundation](docs/30-t59-android-foundations.md) · [T60 ROM audit](docs/31-t60-live-android-audit.md) · [T61d toybox](docs/34-real-dynamic-toybox.md) · [SELinux](docs/38-real-init-domain-transition-and-bootstrap.md) · [Daemons](docs/41-real-init-vendor-services-and-android-daemons.md) | [PID 1](scripts/qemu-init-handoff.py) · [Binder](scripts/qemu-binder.py) · [Init evidence](scripts/android-init-evidence.py) |
| Storage | [Seven mounts](docs/45-real-init-seven-partition-mounts-and-vold-signal6.md) · [F2FS](docs/48-real-userdata-mount-and-vold-config-gap.md) · [DM](docs/50-five-active-readonly-dm-maps-and-keymaster-gap.md) · [T65 quota](docs/58-f2fs-quota-qemu.md) | [Mappings](scripts/qemu-dm-linear.py) · [Interoperability](scripts/qemu-fscrypt.py) · [Read boundaries](scripts/test-vold-version-read.py) |
| TEE and Keymaster | [Beanpod dependency](docs/51-keymaster-beanpod-microtrust-tee-gap.md) · [T63 device](docs/56-teei-t63-hardware.md) · [T64 client](docs/57-teei-kernel-client-and-loader.md) · [T67 device](docs/60-t67-teei-empty-memref-hardware.md) | [T68 stages](patches/t68-teei-load-stages.patch) · [T75 source](patches/t75-teei-load-source.patch) · [T89 offset](patches/t89-teei-shm-offset.patch) · [T91 bounds](patches/t91-teei-shm-guards.patch) · [Loader evidence](scripts/teei-load-evidence.py) |
| Display | [T54 clocks](docs/22-t54-hardware-result.md) · [T94 DMA control](patches/t94-dandelion-display-dma-control.patch) · [T95 Xinli](kernel/panel-xinli-nt36525b.c) · [T96 LK handoff](patches/t96-dandelion-lkfb.patch) | [Board builder](scripts/build-display-dtb.py) · [Panel bus](scripts/qemu-xinli.py) · [Framebuffer](scripts/qemu-lkfb.py) · [Frame evidence](scripts/lkfb-evidence.py) |
| Offline drivers | [T66 PSI and cgroups](docs/59-pressure-cgroups-qemu.md) · [Display foundation](patches/tc62-display-foundation.notes.md) · [DRM core](patches/tc63-drm-core.notes.md) | [CMDQ](scripts/test-cmdq-power.py) · [DMA](scripts/qemu-gem-dma.py) · [VKMS, QEMU only](scripts/qemu-vkms.py) · [BTF](scripts/test-btf-image.py) |

### Reproduce the checks offline

From the repository root, use Python 3.10+ on Linux. These synthetic checks need no phone or firmware. Additional archive comparisons skip when the private files are absent. Passing a parser means the evidence is consistent, not that Android booted.

```sh
python3 -IB scripts/test-android-init-evidence.py
python3 -IB scripts/test-teei-load-evidence.py
python3 -IB scripts/test-t57-fixture.py
python3 -IB scripts/test-boot-verifiers.py
python3 -IB scripts/test-bringup-ladder.py
python3 -IB scripts/test-lk-framebuffer.py
python3 -IB scripts/test-lkfb-evidence.py
```

<details>
<summary>Kernel patch order, board inputs and the T96 QEMU command</summary>

1. **T92 baseline.** Start from the T67 TEEI 300 port, not pristine ACK. Apply T68, T69, T73, T75, T89, T91 and T92 in order, with the [T71](patches/t71-fs-verity-signatures.config) and [T74](patches/t74-fscrypt-inline.config) fragments. The seven patches round-tripped across 11 files. For saved T92 consoles use `teei-load-evidence.py --strict --require-vfs`.
2. **T96 kernel.** On a separate T92 copy apply `tc62`, `tc63`, `t77b`, `t78`, `t80`, `t81`, `t84`, `t85`, `t86`, `t95-xinli-lk-match`, `t96-dandelion-lkfb` in order. All 36 affected files matched after reversing and reapplying. Merge `tc63`, `t77`, `t82` config fragments and set `FB_SIMPLE=y`, `FB_DEVICE=y`, `FRAMEBUFFER_CONSOLE=n`, `DRM_FBDEV_EMULATION=n`, `DRM_SIMPLEDRM=n`. T83 and T90 are separate experiments.
3. **Embedded board.** Set `T92` to the unmodified built tree. Use its local T63 DTB and a new output path. The builder applies T94 then T95, not T79. Generate only `drivers/misc/bringup_fdt_blob.h` with `c_array()` from the [T47 installer](scripts/install-t47-fdt-override.py). Running the full installer would overwrite the patched C file.

```sh
python3 -IB scripts/build-display-dtb.py --xinli "$T92" out/t63-teei-dandelion.dtb out/t95-xinli-disabled.dtb
```

4. **QEMU.** Set `T96` to the trusted ARM64 build with exported UAPI headers. Have Clang/LLD, DTC tools and `qemu-system-aarch64` available. The guest substitutes a synthetic board; builds and generated DTBs are local inputs.

```sh
python3 -IB scripts/qemu-lkfb.py --tree "$T96"
```

</details>

### Repository layout

[Reports by round](docs) · [Kernel sources](kernel) · [Patches and configs](patches) · [Tools and probes](scripts) · [Reference material](refs) · [Build notes](notes) · [Contributing](CONTRIBUTING.md)

Keep `out/`, raw logs, images, identifiers and user data private. Historical notes describe their own test rounds. Use [latest progress](#latest-progress) for current status.

---

## 中文

### 最新进展

**Redmi 9A 在 Linux 6.12.97 上已进入 Android 的 `post-fs-data` 阶段，尚未进入桌面。** 同一套 Android 13 使用原 4.19.127 内核可以进入可操作桌面。本仓库提供移植实验材料，不是可刷入日用的 ROM。

| 验证环境 | 观察结果 | 尚未验证 |
|---|---|---|
| **实机 · T94 `#90` · 2026-12-21** | 真实第二阶段 init 在子 PID 命名空间内运行，SELinux 处于 enforcing，F2FS `/data` 挂载成功。`vold` 在 `init_user0` 期间报告版本不匹配，命令退出 25。 | 用户存储可用、Keystore/Keymaster 就绪、Android 完整启动。 |
| **QEMU · T96 `#92`** | 两档有效 LK 刷新率标签均生成单帧缓冲，29 组反例均未生成 `fb0`。 | 实体屏幕输出、触控、Android `ueventd`、SurfaceFlinger 和桌面。 |

> [!WARNING]
> 真实 init 会以读写方式挂载分区。T94 记录了 `fsck.f2fs` 更新超级块，boot 备份不能恢复用户数据。任何实机操作前请先读[安全记录](docs/15-flash-safety.md)。下方检查不会刷写设备。

<a name="当前边界"></a><a name="已验证的能力"></a><a name="已经打通的链条"></a><a name="仍需解决"></a>
<details>
<summary>展开实机证据、对照结果与未解决的问题</summary>

- **平台。** 实机已验证 8 核、运行时 FDT 切换、pwrap/PMIC 与 33 个稳压器、SWIOTLB、eMMC HS200、四个显示时钟提供者、SCPSYS 和 SMI/LARB/M4U。Microtrust 已进入 Stage1、CQ/NQ、CAPI 和驱动加载阶段，不能据此推断外设长期稳定。
- **构建索引。** T63 `#74` · T64–T66 `#75`–`#78`（离线）· T67 `#79` · T91 `#87` · T92 `#88` · T93 `#89`（未确认）· T94 `#90` · T95–T96 `#91`–`#92`（离线）。
- **存储与 init。** 探针核验了 8 个分区别名和 5 张只读 `dm-linear` 映射。Android 读写挂载了 7 个 ext4 分区，识别出 `/data` 的文件加密，完成早晚两轮挂载及 `perform_apex_config`。`fsverity_init` 从 T67 的退出 255 变为 0。XTS 使用 `blk-crypto-fallback`，不代表硬件加速。
- **失败过程。** `enablefilecrypto` 退出 0，Keystore2 退出 1，`earlyBootEnded` 报 −129。`init_user0` 失败后触发恢复重启请求。挂载成功和 `TEEI_BOOT_OK` 都不能证明用户数据已解锁。版本不匹配的根因未定。
- **Microtrust。** 16 个驱动和 5 个 TA 的 `TEEC_OpenSession` 失败，均为 `gp=0xffff0008`（`ITEM_NOT_FOUND`）、`origin=3`、`source=reply`。第 22 项仅加入内核列表。T67、T91、T92 均记录 `wait_for_keymaster` 服务不存在，且内核解锁标记前有两次接口启动请求未匹配，不能据此判断 HAL 最终是否注册。
- **T92 时序。** 最后一次打开失败在 8.728 秒返回，IRQ 154 警告到 8.774 秒才在第 22 项期间出现。23 个 [VFS 检查点](patches/t92-teei-vfs-checkpoints.patch)共记录 66 次通知、66 次读、66 次写、0 次等待中断，说明共享通道有活动，不能证明文件查找成功。各活动计数在第 11 个窗口增加 16，第 22 个窗口增加 10，其余各增加 2。耗时最长项从 T91 第 15 项（167 毫秒）变为 T92 第 11 项（166 毫秒）。
- **构建归属。** T93 只留下 T92 `#88` 的旧控制台。1,679 项跟踪记录能同时匹配 `#89` 和 `#90`，只有结合完整版本横幅才能确认 T94 执行了 `#90`。禁用四个显示 DMA 消费者的对照到达 init，但电源域上电和跳过闲置时钟、电源域清理不能证明持续显示。返回 Recovery 时保留 T94 诊断 boot；recovery、vbmeta 和 super 前 4 MiB 摘要与测试前一致。
- **离线对照。** T96 仅开放 `no-map` 预留区中的 4,710,400 字节（720 × 1600，行距 2944）。主机回读核对了像素、行填充和未改动的尾部。替换 `/dev` 后，访客收到重放的 `graphics` 设备 `29:0` 添加事件。原生 DSI、面板与偏压节点仍禁用。另有 27 次合成 F2FS 启动和 12 份检查副本通过。以上均不能证明真机桌面可用。

</details>

<a name="里程碑"></a>
### 文档导航

| 主题 | 里程碑与报告 | 代码与验证 |
|---|---|---|
| 启动与平台 | [T45 EL0](docs/17-bringup-report.md) · [T47 FDT](docs/18-runtime-fdt-t47.md) · [T52 eMMC](docs/21-t52-hardware-result.md) · [T56 SMI/M4U](docs/26-t56-hardware-result.md) | [跟踪与版本横幅](scripts/decode-bringup-ladder.py) · [镜像校验](scripts/test-boot-verifiers.py) |
| Android init | [T59 基础](docs/30-t59-android-foundations.md) · [T60 系统审计](docs/31-t60-live-android-audit.md) · [T61d toybox](docs/34-real-dynamic-toybox.md) · [SELinux](docs/38-real-init-domain-transition-and-bootstrap.md) · [守护进程](docs/41-real-init-vendor-services-and-android-daemons.md) | [PID 1](scripts/qemu-init-handoff.py) · [Binder](scripts/qemu-binder.py) · [启动取证](scripts/android-init-evidence.py) |
| 存储 | [七分区挂载](docs/45-real-init-seven-partition-mounts-and-vold-signal6.md) · [F2FS](docs/48-real-userdata-mount-and-vold-config-gap.md) · [DM](docs/50-five-active-readonly-dm-maps-and-keymaster-gap.md) · [T65 配额](docs/58-f2fs-quota-qemu.md) | [映射](scripts/qemu-dm-linear.py) · [跨内核互读](scripts/qemu-fscrypt.py) · [读取边界](scripts/test-vold-version-read.py) |
| TEE 与 Keymaster | [Beanpod 依赖](docs/51-keymaster-beanpod-microtrust-tee-gap.md) · [T63 实机](docs/56-teei-t63-hardware.md) · [T64 客户端](docs/57-teei-kernel-client-and-loader.md) · [T67 实机](docs/60-t67-teei-empty-memref-hardware.md) | [T68 阶段](patches/t68-teei-load-stages.patch) · [T75 来源](patches/t75-teei-load-source.patch) · [T89 偏移](patches/t89-teei-shm-offset.patch) · [T91 边界](patches/t91-teei-shm-guards.patch) · [加载取证](scripts/teei-load-evidence.py) |
| 显示 | [T54 时钟](docs/22-t54-hardware-result.md) · [T94 DMA 对照](patches/t94-dandelion-display-dma-control.patch) · [T95 Xinli](kernel/panel-xinli-nt36525b.c) · [T96 LK 交接](patches/t96-dandelion-lkfb.patch) | [板树构建](scripts/build-display-dtb.py) · [面板总线](scripts/qemu-xinli.py) · [帧缓冲](scripts/qemu-lkfb.py) · [帧缓冲取证](scripts/lkfb-evidence.py) |
| 离线驱动 | [T66 PSI 与 cgroup](docs/59-pressure-cgroups-qemu.md) · [显示基础](patches/tc62-display-foundation.notes.md) · [DRM 核心](patches/tc63-drm-core.notes.md) | [CMDQ](scripts/test-cmdq-power.py) · [DMA](scripts/qemu-gem-dma.py) · [仅限 QEMU 的 VKMS](scripts/qemu-vkms.py) · [BTF](scripts/test-btf-image.py) |

### 离线复现

在 Linux 仓库根目录用 Python 3.10 或更新版本运行下列合成检查，无需手机或固件。没有私有文件时，附加的归档对照会跳过。解析通过只说明证据一致，不代表 Android 启动成功。

```sh
python3 -IB scripts/test-android-init-evidence.py
python3 -IB scripts/test-teei-load-evidence.py
python3 -IB scripts/test-t57-fixture.py
python3 -IB scripts/test-boot-verifiers.py
python3 -IB scripts/test-bringup-ladder.py
python3 -IB scripts/test-lk-framebuffer.py
python3 -IB scripts/test-lkfb-evidence.py
```

<details>
<summary>展开内核补丁顺序、设备树输入和 T96 QEMU 命令</summary>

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

</details>

### 工程结构

[历次报告](docs) · [内核源码](kernel) · [补丁与配置](patches) · [工具与探针](scripts) · [参考材料](refs) · [构建笔记](notes) · [贡献指南](CONTRIBUTING.md)

`out/`、原始日志、镜像、标识符和用户数据仅限本地。历史笔记反映当时的实验，当前状态以[最新进展](#最新进展)为准。
