<div align="center">
<h1>dandelion-6.12</h1>
<p><strong>Redmi 9A · MediaTek MT6762G · AArch64</strong></p>
<p>把运行 Android 13 的 Redmi 9A，从厂商 Linux 4.19 带到 AOSP ACK Linux 6.12。</p>
<p>真实设备 Bring-up · Android 用户态探索 · 可复现实验记录</p>
<p><a href="#最新进展">最新进展</a> · <a href="#当前边界">当前边界</a> · <a href="#里程碑">里程碑</a> · <a href="#文档导航">文档导航</a> · <a href="#english">English</a></p>
</div>

---

## 最新进展

> [!IMPORTANT]
> **T67 · Linux 6.12 `#79`：真实初始化进入了 `post-fs-data`，`/data` 已成功挂载，但用户存储初始化仍失败。**<br>
> 尚未进入 Android 桌面或开机动画。这是一个持续推进的内核移植项目，**不是可日用的 ROM**。

| 领域 | 最新真机证据（T67） |
|---|---|
| **存储栈** | 5 个只读 `dm-linear` 映射激活；7 个真实 ext4 分区可读写挂载；F2FS `/data` 成功挂载并识别为文件加密。 |
| **真实 Android init** | SELinux enforcing 下进入 `init second stage`；完成 `--early`、`--late` 挂载并执行 `perform_apex_config`。 |
| **用户存储** | `enablefilecrypto` 退出 0；`vold` 随后报告 `Version mismatch (expected 1)`，`init_user0` 退出 25。 |
| **Microtrust TEE** | 固件启动链打印 `TEEI_BOOT_OK`；加载驱动 TA 的计数是 **22 个请求、21 个失败**，并出现一次 IRQ 154 警告。 |
| **界面** | 没有 Zygote、SurfaceFlinger 或开机动画已就绪的证据。 |

**这一轮改了什么？** `#79` 只修复 TEEC 客户端的一个边界：零长度的尾部共享内存引用，需要给 Soter 一个区间内的内部地址。此前 T63 的 22 次客户端初始化失败未再出现，但 TEE 加载仍不完整，版本检查也仍会阻断启动。[T67 实机记录](docs/60-t67-teei-empty-memref-hardware.md) · [增量补丁](patches/t67-teei-empty-memref.patch)

> [!WARNING]
> 启动不再是纯只读实验。真实 init 会对分区进行读写挂载与文件系统检查，`fsck.f2fs` 已更新真实 userdata 的元数据。测试只针对作者这台已解锁设备，**不提供通用刷机教程，也不保证数据完整或原厂加密状态**。测试后保留 T67 测试 boot；recovery、vbmeta 未改。[测试边界与归档](docs/60-t67-teei-empty-memref-hardware.md)

## 当前边界

项目从“内核能启动”逐层推进到真实 Android 用户态。每条“已打通”只表示对应环节在真机日志中得到验证。

### 已经打通的链条

- **内核与平台资源**：运行时 FDT 切换、pwrap/PMIC/33 个 regulator、SWIOTLB、eMMC、四个时钟提供者、SCPSYS、SMI/LARB/M4U。
- **存储发现与挂载**：真实 eMMC 分区枚举；super 五个逻辑分区只读映射；七个 ext4 数据分区的读写挂载与检查；F2FS `/data` 挂载。
- **真实 Android 初始化**：独立加载的 SELinux 策略进入 enforcing；真实 init 完成域转换，执行早期和后期挂载、APEX 配置与文件加密启用请求。
- **Microtrust 内核侧启动**：TEEI 驱动程序经过预留共享内存、固件 Stage1、CQ/NQ、CAPI 和驱动加载入口。

### 仍需解决

- [ ] **用户存储初始化**：`vold` 的版本检查与 Keystore/Keymaster 服务状态；`init_user0` 尚未成功。
- [ ] **TEE 用户态完整性**：21 个驱动 TA 加载失败的原因，以及 IRQ 154 警告是否会影响后续调用。
- [ ] **Android 系统框架**：Zygote、SystemServer、SurfaceFlinger 正常常驻，显示与开机动画。
- [ ] **日用质量**：稳定性、功耗、无线连接、相机/音频等完整外设，以及从诊断 init 过渡到真实启动链。

> 以上问题没有被同一个“TEE 修复”一并解决，也不能仅凭 `TEEI_BOOT_OK` 或 `/data 挂载成功` 推导 Android 已启动。

## 里程碑

| 阶段 | 关键结果或边界 | 记录 |
|---|---|---|
| **T45–T56** | 从 EL0 自检到真实外设：8 核、pwrap/PMIC、eMMC HS200、时钟、SCPSYS、SMI/LARB/M4U。 | [早期报告](docs/17-bringup-report.md) · [T56](docs/26-t56-hardware-result.md) |
| **T59–T61d** | Binder/binderfs、SELinux、Device Mapper 基础能力；读取当前 ROM；动态 toybox 正常退出 0。 | [T59](docs/30-t59-android-foundations.md) · [T61d](docs/34-real-dynamic-toybox.md) |
| **T61k–T61t** | 真实 init 完成 enforcing 域转换；七个真实 ext4 分区全部读写挂载、e2fsck 和重挂成功。 | [域转换](docs/38-real-init-domain-transition-and-bootstrap.md) · [七分区挂载](docs/45-real-init-seven-partition-mounts-and-vold-signal6.md) |
| **T61w–T61z** | 内建 F2FS security xattr 与 XTS 后 `/data` 首次挂载成功；运行时 sysfs 设备号使五张真实只读 DM 映射全部激活；加密路径等待 Keymaster/Keystore。 | [F2FS 挂载](docs/48-real-userdata-mount-and-vold-config-gap.md) · [五张 DM 映射](docs/50-five-active-readonly-dm-maps-and-keymaster-gap.md) |
| **T63 · `#74`** | 首次从该 ROM 的真实 vendor 库确认 Keymaster 依赖 Microtrust TEE；接入 TEEI 平台 DT 后打印 `TEEI_BOOT_OK`，客户端错误和 vold 版本不匹配暴露。 | [TEE 依赖分析](docs/51-keymaster-beanpod-microtrust-tee-gap.md) · [T63 实机](docs/56-teei-t63-hardware.md) |
| **T64–T66 · `#75`–`#78`** | 离线推进：内核 TEE 客户端改为类型化会话、加载器错误计数；合成 F2FS 配额对照；无盘 QEMU 的 PSI 与 Android 13 兼容控制器验证。 | [T64/T64b](docs/57-teei-kernel-client-and-loader.md) · [T65](docs/58-f2fs-quota-qemu.md) · [T66](docs/59-pressure-cgroups-qemu.md) |
| **T67 · `#79`** | 修复空尾引用内部偏移；真机客户端初始化错误未重现。`/data` 挂载、F2FS 输出与部分 Android 初始化成功并存，但 TEE 加载计数 22/21 失败，用户存储初始化仍失败。 | [T67 实机](docs/60-t67-teei-empty-memref-hardware.md) |

> 表中是当前主线的压缩视图，不是全部实验。完整历史、失败对照、回滚记录和逐条哈希都在 [文档地图](#文档导航) 与 [补丁目录](patches) 中。

## 已验证的能力

| 层次 | 已观察到的结果 | 尚未证明 |
|---|---|---|
| 内核与驱动 | `#79` 在真实设备启动；平台时钟、电源域、存储和 TEEI 进入启动链。 | 所有 vendor 驱动可长期稳定运行；外设完整。 |
| 存储 | 真实 eMMC HS200；GUID 分区；super 五分区只读 DM；七个 ext4 rw 与 fsck；`/data` F2FS 挂载。 | 用户数据已解锁或可正常使用；原厂加密与数据完整。 |
| SELinux 与 init | 真实策略被接受并 enforcing；真实 init 第二阶段、vendor 自检、多个服务启动请求、bootstrap/linkerconfig。 | 所有服务健康常驻；完整 Android boot completed。 |
| TEE / 密钥 | TEEI 固件启动完成；Keymaster 4.0 Beanpod 与 TEE 的依赖已定位；离线客户端与加载器增强。 | 22 个加载请求全部成功；Keystore/Keymaster 正常工作；CE 密钥可用。 |
| 图形与框架 | T54 的四个显示相关时钟提供者已在真机绑定；Rabbit DRM 与显示基础曾离线编译、链接。 | DRM/KMS 实机显示、SurfaceFlinger 完成初始化、开机动画或触控桌面。 |

## 工程结构

```text
dandelion-6.12/
├─ docs/       按轮次记录实机日志、阴性对照、边界和交接
├─ patches/    可独立审阅的驱动补丁、配置片段与实验分支
├─ scripts/    QEMU 回归、启动镜像打包、日志验证与诊断探针
├─ kernel/     内核侧 bring-up 相关材料
└─ out/        本地私有镜像与原始日志，已忽略，不入库
```

- **可复现优先**：每个关键结论尽量配一条可查看的日志标记、退出码或对照测试；离线通过、驱动 probe 成功、真实 Android 就绪分开记录。
- **原始数据不公开**：完整启动镜像、用户分区内容、密钥标识、UUID 和原始日志留在本地。
- **开始贡献之前**：先读 [贡献约定](CONTRIBUTING.md) 与 [刷写安全记录](docs/15-flash-safety.md)。本项目不是通用刷机指南。

## 文档导航

| 想了解 | 推荐入口 |
|---|---|
| **最新实机状态** | [T67：空尾内存引用修复与剩余 TEE 加载失败](docs/60-t67-teei-empty-memref-hardware.md) |
| **TEE 与 Keymaster 为什么相关** | [Keymaster Beanpod 对 Microtrust TEE 的依赖](docs/51-keymaster-beanpod-microtrust-tee-gap.md) · [T63 TEEI 真机报告](docs/56-teei-t63-hardware.md) |
| **Android init 如何走到今天** | [T61p 守护进程与服务](docs/41-real-init-vendor-services-and-android-daemons.md) · [T61t 七分区挂载](docs/45-real-init-seven-partition-mounts-and-vold-signal6.md) · [T61z 五张只读 DM 映射](docs/50-five-active-readonly-dm-maps-and-keymaster-gap.md) |
| **离线测试与驱动方法** | [T64/T64b TEE 内核客户端与加载器](docs/57-teei-kernel-client-and-loader.md) · [T65 F2FS 配额 QEMU 对照](docs/58-f2fs-quota-qemu.md) · [T66 PSI 与旧版 cgroup](docs/59-pressure-cgroups-qemu.md) |
| **从 4.19 到 6.12 的底层 bring-up** | [T45–T52 运行期 FDT 与驱动](docs/18-runtime-fdt-t47.md) · [T52 SWIOTLB 与 eMMC](docs/21-t52-hardware-result.md) · [T56 SCPSYS/SMI/M4U](docs/26-t56-hardware-result.md) · [T59 Android 内核基石](docs/30-t59-android-foundations.md) |
| **完整档案与交接** | [全部文档](docs) · [补丁](patches) · [工具与探针](scripts) · [测试系统与版本事实](docs/31-t60-live-android-audit.md) |

维护约定：新实验先记录原始观察，再写结论；被后续真机推翻的假设保留更正说明。当前状态以本页和最新专题报告为准，早期备忘中的阶段性表述不回填。

## English

**Porting Redmi 9A (`dandelion`, MediaTek MT6762G, AArch64) from vendor Linux 4.19 to AOSP ACK Linux 6.12.** This repository is an evidence-first bring-up log: hardware logs, reproducible probes, patches, and an explicit account of what remains unproven. It is **not a daily-driver ROM or a generic flashing guide**.

### Latest hardware result — T67, kernel `#79`

The real device runs an ACK 6.12 kernel with a Microtrust TEEI driver. In the latest controlled boot:

- Five read-only `dm-linear` mappings were active; seven real ext4 partitions mounted read-write and passed filesystem checks; `/data` mounted as F2FS and was recognized as file-encrypted.
- Real Android init under enforcing SELinux reached `post-fs-data` and completed `perform_apex_config`.
- The TEE firmware boot path printed `TEEI_BOOT_OK`, but driver TA loading reported **22 requests with 21 failures**, alongside an unexpected IRQ 154 warning.
- `enablefilecrypto` exited 0, yet `vold` reported a version mismatch (`expected 1`), `init_user0` exited 25, and the recovery request failed. The diagnostic init then terminated as expected.

The T67 change is small and local: empty end references now use an in-object internal offset while preserving zero length. The earlier client initialization failures seen in T63 did not recur. TEE completeness, user-storage initialization, Zygote/UI, and real display output remain unresolved. **No Android home screen or boot animation has been verified.**

### Start reading

- [T67 hardware result: what improved and what still fails](docs/60-t67-teei-empty-memref-hardware.md)
- [T63: TEEI boot and user-storage initialization failure](docs/56-teei-t63-hardware.md) · [Why Keymaster depends on Microtrust TEE](docs/51-keymaster-beanpod-microtrust-tee-gap.md)
- [Offline TEE client/loader work](docs/57-teei-kernel-client-and-loader.md) · [F2FS quota controls](docs/58-f2fs-quota-qemu.md) · [PSI and legacy cgroup checks](docs/59-pressure-cgroups-qemu.md)
- [Contributing conventions](CONTRIBUTING.md) · [Flash-safety record](docs/15-flash-safety.md) · [All reports](docs) · [Patches](patches) · [Tools](scripts)

---

<div align="center"><sub>以可复核的真机证据推进，而不是用里程碑名称代替启动成功。</sub></div>
