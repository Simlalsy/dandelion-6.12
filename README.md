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
> **T67 · Linux 6.12 `#79`: real Android init reached `post-fs-data`, and `/data` mounted successfully, but user-storage initialization still fails.**<br>
> No Android home screen or boot animation yet. This is an ongoing kernel port, **not a daily-driver ROM**.

| Area | Latest hardware evidence (T67) |
|---|---|
| **Storage stack** | Five read-only `dm-linear` mappings active; seven real ext4 partitions mounted read-write; F2FS `/data` mounted and recognized as file-encrypted. |
| **Real Android init** | Entered `init second stage` under enforcing SELinux; completed `--early` and `--late` mounts and executed `perform_apex_config`. |
| **User storage** | `enablefilecrypto` exited 0; `vold` then reported `Version mismatch (expected 1)`, and `init_user0` exited 25. |
| **Microtrust TEE** | The firmware boot path printed `TEEI_BOOT_OK`; driver TA loading counted **22 requests with 21 failures**, alongside one IRQ 154 warning. |
| **User interface** | No evidence that Zygote, SurfaceFlinger, or the boot animation is ready. |

**What changed in this round?** Kernel `#79` fixes one TEEC client boundary: a zero-length tail shared-memory reference needs an in-object internal address for Soter. The 22 client initialization failures seen in T63 did not recur, but TEE loading is still incomplete and the version check still blocks startup. Read the [T67 hardware record](docs/60-t67-teei-empty-memref-hardware.md) or the [incremental patch](patches/t67-teei-empty-memref.patch).

> [!WARNING]
> Booting is no longer a read-only experiment. Real init mounts partitions read-write and runs filesystem checks; `fsck.f2fs` has updated metadata on real userdata. Tests target only the author's unlocked device. **This is not a generic flashing guide, and data integrity or the original encryption state is not guaranteed.** The T67 test boot remains installed; recovery and vbmeta were not modified. See [test boundaries and archived evidence](docs/60-t67-teei-empty-memref-hardware.md).

### Scope and boundaries

This project advances step by step from a booting kernel toward a real Android userspace. Each item under “what already works” was observed at the stated layer on hardware.

#### What already works

- **Kernel and platform resources:** runtime FDT switching, pwrap/PMIC with 33 regulators, SWIOTLB, eMMC, four clock providers, SCPSYS, and SMI/LARB/M4U.
- **Storage discovery and mounting:** real eMMC partition enumeration; five read-only mappings for the super logical partitions; read-write mounts and filesystem checks on seven ext4 data partitions; F2FS `/data` mounted.
- **Real Android initialization:** independently loaded SELinux policy reaches enforcing mode; real init transitions domains, performs early and late mounts, configures APEX, and requests file-encryption setup.
- **Microtrust kernel-side startup:** the TEEI driver passes reserved shared memory, firmware Stage1, CQ/NQ, CAPI, and the driver-loading entry point.

#### What remains unresolved

- [ ] **User-storage initialization:** the `vold` version check and Keystore/Keymaster service state; `init_user0` has not succeeded.
- [ ] **TEE userspace completeness:** why 21 driver TA loads failed, and whether the IRQ 154 warning affects later calls.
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

> This is a compact view of the current main line, not every experiment. Complete history, negative controls, rollback records, and per-artifact hashes live in the [documentation map](#documentation-map) and [patch directory](patches).

### Verified capabilities

| Layer | Observed on hardware or in reproducible tests | Still unproven |
|---|---|---|
| Kernel and drivers | `#79` boots on the real device; platform clocks, power domains, storage, and TEEI enter the boot chain. | All vendor drivers running reliably long-term; complete peripherals. |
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
| **Latest hardware status** | [T67: empty-end memory-reference fix and remaining TEE load failures](docs/60-t67-teei-empty-memref-hardware.md) |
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
> **T67 · Linux 6.12 `#79`：真实 Android init 已进入 `post-fs-data`，`/data` 成功挂载，但用户存储初始化仍失败。**<br>
> 尚未进入 Android 桌面或开机动画。这是一个持续推进的内核移植项目，**不是可日用的 ROM**。

| 领域 | 最新真机证据（T67） |
|---|---|
| **存储栈** | 5 个只读 `dm-linear` 映射激活；7 个真实 ext4 分区可读写挂载；F2FS `/data` 成功挂载并识别为文件加密。 |
| **真实 Android init** | SELinux enforcing 下进入 `init second stage`；完成 `--early`、`--late` 挂载并执行 `perform_apex_config`。 |
| **用户存储** | `enablefilecrypto` 退出 0；`vold` 随后报告 `Version mismatch (expected 1)`，`init_user0` 退出 25。 |
| **Microtrust TEE** | 固件启动链打印 `TEEI_BOOT_OK`；加载驱动 TA 的计数是 **22 个请求、21 个失败**，并出现一次 IRQ 154 警告。 |
| **用户界面** | 没有 Zygote、SurfaceFlinger 或开机动画已就绪的证据。 |

**这一轮改了什么？** 内核 `#79` 只修复 TEEC 客户端的一个边界：零长度的尾部共享内存引用，需要给 Soter 一个区间内的内部地址。此前 T63 的 22 次客户端初始化失败未再出现，但 TEE 加载仍不完整，版本检查也仍会阻断启动。阅读 [T67 真机记录](docs/60-t67-teei-empty-memref-hardware.md) 或 [增量补丁](patches/t67-teei-empty-memref.patch)。

> [!WARNING]
> 启动不再是纯只读实验。真实 init 会对分区进行读写挂载与文件系统检查，`fsck.f2fs` 已更新真实 userdata 的元数据。测试只针对作者这台已解锁设备。**本仓不提供通用刷机教程，也不保证数据完整或原厂加密状态。** 测试后保留 T67 测试 boot；recovery 和 vbmeta 未修改。参见 [测试边界与证据归档](docs/60-t67-teei-empty-memref-hardware.md)。

### 当前边界

项目从“内核能启动”逐层推进到真实 Android 用户态。“已经打通”中的每一项，都只表示对应环节在所列层次上得到了真机验证。

#### 已经打通的链条

- **内核与平台资源**：运行时 FDT 切换、pwrap/PMIC 与 33 个 regulator、SWIOTLB、eMMC、四个时钟提供者、SCPSYS、SMI/LARB/M4U。
- **存储发现与挂载**：真实 eMMC 分区枚举；super 五个逻辑分区的只读映射；七个 ext4 数据分区的读写挂载与文件系统检查；F2FS `/data` 挂载。
- **真实 Android 初始化**：独立加载的 SELinux 策略进入 enforcing；真实 init 完成域转换，执行早期和后期挂载、APEX 配置与文件加密启用请求。
- **Microtrust 内核侧启动**：TEEI 驱动程序经过预留共享内存、固件 Stage1、CQ/NQ、CAPI 和驱动加载入口。

#### 仍需解决

- [ ] **用户存储初始化**：`vold` 的版本检查与 Keystore/Keymaster 服务状态；`init_user0` 尚未成功。
- [ ] **TEE 用户态完整性**：21 个驱动 TA 加载失败的原因，以及 IRQ 154 警告是否会影响后续调用。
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

> 表中是当前主线的压缩视图，不是全部实验。完整历史、阴性对照、回滚记录和逐条哈希都在 [文档导航](#文档导航) 与 [补丁目录](patches) 中。

### 已验证的能力

| 层次 | 真机或可复现测试中观察到的结果 | 尚未证明 |
|---|---|---|
| 内核与驱动 | `#79` 在真实设备启动；平台时钟、电源域、存储和 TEEI 进入启动链。 | 所有 vendor 驱动可长期稳定运行；外设完整。 |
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
| **最新实机状态** | [T67：空尾内存引用修复与剩余 TEE 加载失败](docs/60-t67-teei-empty-memref-hardware.md) |
| **TEE 与 Keymaster 为什么相关** | [Keymaster Beanpod 对 Microtrust TEE 的依赖](docs/51-keymaster-beanpod-microtrust-tee-gap.md) · [T63 TEEI 真机报告](docs/56-teei-t63-hardware.md) |
| **Android init 如何走到今天** | [T61p 守护进程与服务](docs/41-real-init-vendor-services-and-android-daemons.md) · [T61t 七分区挂载](docs/45-real-init-seven-partition-mounts-and-vold-signal6.md) · [T61z 五张只读 DM 映射](docs/50-five-active-readonly-dm-maps-and-keymaster-gap.md) |
| **离线测试与驱动方法** | [T64/T64b TEE 内核客户端与加载器](docs/57-teei-kernel-client-and-loader.md) · [T65 F2FS 配额 QEMU 对照](docs/58-f2fs-quota-qemu.md) · [T66 PSI 与旧版 cgroup](docs/59-pressure-cgroups-qemu.md) |
| **从 4.19 到 6.12 的底层 bring-up** | [T45–T52 运行期 FDT 与驱动](docs/18-runtime-fdt-t47.md) · [T52 SWIOTLB 与 eMMC](docs/21-t52-hardware-result.md) · [T56 SCPSYS/SMI/M4U](docs/26-t56-hardware-result.md) · [T59 Android 内核基石](docs/30-t59-android-foundations.md) |
| **完整档案与交接** | [全部文档](docs) · [补丁](patches) · [工具与探针](scripts) · [测试系统与版本事实](docs/31-t60-live-android-audit.md) |

维护约定：新实验先记录原始观察，再写结论；被后续真机推翻的假设保留更正说明。当前状态以本页和最新专题报告为准，早期备忘中的阶段性表述不回填。

---

<div align="center"><sub>Evidence first: record what the device actually did. · 以可复核的真机证据推进，而不是用里程碑名称代替启动成功。</sub></div>
