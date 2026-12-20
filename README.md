# dandelion-6.12

**将 Redmi 9A（`dandelion`，MediaTek MT6762G）的内核从厂商 Linux 4.19 移植到 AOSP ACK Linux 6.12。**

这是面向贡献者与交接者的开源移植工程。目标是以 ACK `android16-6.12` 为骨架按需移植 dandelion 的 vendor 驱动，尽可能推进到 Android 可启动、可交互：4.19 的 vendor `.ko` 不能直接复用于 6.12，因此要逐层补齐运行时 FDT、pwrap/PMIC、时钟、电源域、IOMMU 与存储。仓库持续记录改动、可复现实验、真机证据和未解决问题，以真机可核对的证据为准，不把驱动绑定或离线通过等同于 Android 已启动。参见[移植计划](docs/00-plan.md)。

简体中文（主文档） · [English](#english)

## 当前状态

> **T59 真机探针通过（2026-12-20）：** 在 T56/T58 已验证的 Linux 6.12 基础上启用基础内核能力，新构建的 `#69` 内核在真机确认 **Binder/binderfs 可用、SELinux 默认活动且处于初始 permissive、内建 Device Mapper 控制接口存在**，并以与 T58 相同的受控退出策略留证。详见 **[T59 离线设计与真机结果](docs/30-t59-android-foundations.md)**。
>
> **这是 Android 用户态所需基础内核能力的探针 PASS，不是 Android 已启动。** Android `init`、zygote 与 UI 均未运行；未加载 Android SELinux 策略或启用 enforce，未创建 dm-verity 映射或验证 AVB 哈希树，未做 FBE 加密或写外置存储。

| 项目 | 现状（2026-12-20） |
|---|---|
| 最新真机进展 | T59：`#69` 真机验证 Binder/binderfs、SELinux 初始 permissive 与 Device Mapper 控制节点；受控留证后已还原并核验原厂 `boot`，保护分区摘要符合基线 |
| 真机内核 | ACK `android16-6.12`，`6.12.97-gf9211ef4472f-dirty`；最新为 T59 的 `#69`，T56/T58 为 `#68` |
| 设备状态 | 已还原并核验原厂 `boot`，停留 recovery；`recovery`、`vbmeta` 与 `super` 头部摘要符合原厂基线 |
| 下一步 | 在探针边界之外继续研究 Android first-stage `init` 的根文件系统与 SELinux 策略加载、实际 dm-verity/AVB 验证，以及显示和 Android 用户态 bring-up；后续真机测试需另行授权 |

### 已验证能力与未完成项

下表按层面列出实际证据边界；某一层的驱动绑定不等于整机 Android 功能可用。

| 层面 | 已验证（离线或真机） | 尚待完成 / 未证实 |
|---|---|---|
| 内核与用户态入口 | T45：全部 initcall 完成，initramfs 解包，静态 ELF 在 EL0 执行 `svc` 系统调用并退出。 | 厂商 Android first-stage `init`、zygote、SurfaceFlinger/UI 和 Android framework 均未运行。 |
| 平台驱动 | pwrap 与 PMIC regulator（T50b/T51）、SWIOTLB 与 eMMC（T52）、四个时钟提供者（T54）、SCPSYS 与 SMI/LARB/M4U（T56）。 | 显示仍无可用 DRM/背光控制；T56 运行时关断显示域与用户观察到的“黑屏但背光仍亮”之间只是合理假设，未经显示测量证实。 |
| Android 存储 | T57/T58 共用检查代码；T58 在真机只读读取五个真实 ext4 分区，T59 复验仍全部只读挂载并卸载成功。T57/T58 两组四类 QEMU 回归均通过。 | 尚未用这些分区完成完整根文件系统或 Android 启动；AVB 哈希树验证、dm-verity 实际映射、FBE 加密与 Android 策略下的强制访问控制未证实。T57 常驻模式与 35 秒存活仍无直接真机证据。 |
| Android 所需内核基础能力 | T59：新 `#69` 在真机执行。binderfs 挂载后 `statx` 确认 `binder-control`、`binder`、`hwbinder`、`vndbinder` 四个节点；selinuxfs 的 `enforce` 读到 `0`，与 LSM 初始化日志共同确认初始 permissive；Device Mapper ioctl 已初始化，`/dev/mapper/control` 存在。启动日志另报告 `.fscrypt` 与 `fscrypt-provisioning` 密钥类型注册。 | 仅内核能力探针：未运行 Android `init`、zygote、UI 或 Binder 服务；未加载 Android SELinux 策略或验证 enforce；未发 DM ioctl、未创建映射或验证 dm-verity/AVB；`dm_verity_init` 只有离线链接符号证据；未做 FBE 加密、fs-verity 文件验证或外置存储写入。 |

## 硬件与版本基线

| 项目 | 基线 |
|---|---|
| 设备 | Redmi 9A（`dandelion`），MediaTek MT6762G，arm64；真机结果仅来自维护者这台特定的已解锁测试机 |
| 内核 | 厂商 Linux 4.19 → AOSP ACK `android16-6.12`；最新真机内核 `6.12.97-gf9211ef4472f-dirty`，T59 构建 `#69`（T56/T58 为 `#68`） |
| 用户态探针 | `scripts/user-storage-init.c` 编译为静态 AArch64 ELF，装入自写最小 initramfs；诊断 PID 1 不是 Android `init`，工具链为 Ubuntu clang/LLD 18.1.3 |
| 存储布局 | 非 A/B；只使用 slot 0 的 4.5 GiB `super`，主备元数据一致，五个目标分区均为单段 ext4；slot 1 内容不同，探针不使用 |

## T59：Android 用户态所需基础内核能力的真机探针通过

T59 在 T56/T58 `#68` 的已验证成果上启用基础内核能力，以新构建 `#69` 在真机执行，并用与 T58 相同的受控退出策略留下活动控制台证据。**这是内核基础能力的探针 PASS，不是 Android 已启动。** 完整配置、离线回归、脱敏时间线与恢复记录见 **[T59 离线设计与真机结果](docs/30-t59-android-foundations.md)**。

| 真机探针 | 脱敏结果 | 证实范围与边界 |
|---|---|---|
| Binder / binderfs | `T57: FOUNDATION binderfs=1 control=1 binder=1 hwbinder=1 vndbinder=1` | 内核 Binder 已初始化；binderfs 挂载成功，`binder-control`、`binder`、`hwbinder`、`vndbinder` 四个默认节点经 `statx` 确认存在并卸载。未运行 Android Binder 服务或事务。 |
| SELinux | `T57: FOUNDATION selinuxfs=1 enforce=0`；内核日志含 `LSM: initializing lsm=capability,selinux` 与 `SELinux: Initializing.` | SELinux 已编入、初始化并默认活动；只读 `enforce` 首字节得到 `0`，证明处于初始 permissive。未加载 Android SELinux 策略，未验证 enforce。 |
| Device Mapper | `T57: FOUNDATION dm_control=1`；内核日志报告 `device-mapper: ioctl: 4.48.0-ioctl` 已初始化 | 内建 DM 已初始化，`/dev/mapper/control` 存在（仅 `statx`）。未发 DM ioctl、未创建映射；dm-verity 仅离线符号证据，未验证 AVB 哈希树。 |

**证据要点**

- **新内核、新探针**：LK 记录内核长度 `0x00aaf11d`（即 `#69` 的 11,202,845 B gzip）与 ramdisk `4,939` B（T58 为 4,242 B）；控制台 banner 为 `#69 … Sun Dec 20 13:29:31 CST 2026`，并出现旧 T58 不会输出的三条 `FOUNDATION` 行。
- **真机执行与受控退出**：共用存储检查仍输出 `DONE mounted=5 init=1`，五个真实分区只读挂载并卸载成功。随后三条探针标记全部命中，`HOLD pid=1` 后约 2 秒，诊断 PID 1 按设计退出并触发预期 panic；原始日志与二进制不公开。
- **只证内核基础能力**：探针仅挂载/读取内存伪文件系统并检查控制节点，不写块设备、不执行原厂 `init`。启动日志另报告 `.fscrypt` 与 `fscrypt-provisioning` 密钥类型注册，但未做 FBE 加密、fs-verity 文件验证或外置存储写入。Android `init`、zygote 与 UI 均未运行；除预期退出 panic 外，未观察到新的 T59 错误。受控退出后由用户现场恢复，最终 `boot`、`recovery`、`vbmeta` 全分区及 `super` 头部摘要均回到原厂基线，停在原厂 recovery。

## T58：真机只读挂载五个 Android 分区

T58 是与 T57 共用的只读存储探针（[`scripts/user-storage-init.c`](scripts/user-storage-init.c)）的**强制取证变体**，沿用 T56 `#68` 内核。编译期宏 `T58_CAPTURE_EXIT` 只改变检查结束后的行为：所有检查完成后打印 `DONE` 与 `HOLD`，等待 2 秒，再由 PID 1 主动 `exit_group(0)`，触发预期的 `Attempted to kill init` panic，以迫使新一轮活动控制台进入 `expdb`。探针代码沿用 `T57:` 标记前缀；本轮的新鲜度由新的 ramdisk 长度、退出标记和预期 panic 共同确认。构建开关、镜像与四组 QEMU 验收见[取证变体记录](docs/28-t58-evidence-capture.md)，完整真机时间线与表格见[真机结果](docs/29-t58-hardware-result.md)。

| 分区 | 只读挂载并卸载 | `build.prop` 首字节检查 |
|---|---|---|
| `system` | 成功，`UMOUNT ret=0` | 1 |
| `vendor` | 成功，`UMOUNT ret=0` | 1 |
| `product` | 成功，`UMOUNT ret=0` | 0 |
| `system_ext` | 成功，`UMOUNT ret=0` | 0 |
| `odm` | 成功，`UMOUNT ret=0` | 0 |

**证据要点**

- **布局与挂载**：`LAYOUT confirmed=5`；探针核对 `super` 容量、几何、主备元数据和五个 ext4 超级块。五次挂载均记录 `ro=1`，ext4 报告 `ro without journal`，五次卸载均返回 `ret=0`。
- **文件读取**：`INIT elf64=1` 表示 `system/bin/init` 的 ELF 魔数、位宽、字节序、架构和类型检查通过；`INIT rc=1` 表示读到了 `system/etc/init/hw/init.rc` 的首字节。这些都只是数据检查，没有执行 Android 代码。
- **新鲜且完整的退出证据**：LK 记录匹配内核长度 `0x00a72537` 与新的 4,242 B ramdisk（T56 为 5,260 B，T57 为 4,217 B）。从本轮 `expdb` 的 `SYS_PSTORE_RAW` 取出的活动控制台包含 `DONE mounted=5 init=1`、`HOLD pid=1`，约 2 秒后出现 `EXIT pid1 reason=diagnostic-complete after_s=2` 和预期 panic。本轮未见 Oops、BUG 或 ext4 错误；panic 尾部仍有 ramoops 写入 `-28`，但探针结果完整保留在活动控制台中。
- **`build.prop` 的 `1` 与 `0`**：`1` 表示读到普通文件首字节；`0` 仅表示该项检查未通过。探针在 `system` 挂载点下检查 `system/build.prop`，对其余分区检查各自根目录的 `build.prop`，且禁止跟随符号链接。路径布局或符号链接都可能影响结果，不能仅凭 `0` 判定文件不存在或分区损坏。
- **边界与恢复**：Android `init`、zygote 和 UI 未运行；未验证 AVB、dm-verity、显示或完整根文件系统启动；未写入 `userdata`、`metadata` 或 `cache`。主动退出会使内核 panic，看门狗可能重复启动候选；用户在场手动恢复后，工具取回证据并立即还原完整原厂 `boot`，最终核对 `boot`、`recovery`、`vbmeta` 全分区及 `super` 头部摘要。没有自动回滚或稳定自动恢复的证据，本轮也没有单独的屏幕反馈。任何后续真机测试都需重新获得单独授权。

### T57 常驻版本：离线通过，真机未证实

T57 的常驻探针已通过布局校验、静态验收和四组 QEMU 回归。唯一一次获单独授权的真机尝试完成了写入与回读，随后工具在 recovery 重新看到设备并取回 `expdb`，最终原厂 `boot` 已完整恢复并复核；但取回的控制台与 T56 旧日志**逐字节相同**，没有任何 T57 标记。

因此无法判断 T57 是在手机上执行后驻留但日志未被保留，还是更早停止或未正常启动；**不能宣称 T57 驻留模式、五个分区的真机挂载或 35 秒存活已成功**。T58 用同一段检查代码证明了探针能在真机执行，这是受控退出带来的取证进展，不是常驻模式的替代证据。详见 **[T57 真机尝试](docs/27-t57-hardware-attempt.md)** 与 **[T58 取证变体](docs/28-t58-evidence-capture.md)**。

## 里程碑

| 轮次 | 关键进展与边界 | 证据 |
|---|---|---|
| T45 | 完成全部 initcall、解包 initramfs，在 EL0 执行最小自检程序并用 `svc` 写内核日志；1644 条 trace 全部解析，PID 1 退出触发预期 panic。 | [技术报告](docs/17-bringup-report.md) |
| T46–T47 | T46 直接替换 boot DTB 真机失败并重启循环（负结果）；T47 保留原厂 DTB、在运行时切到内嵌 mainline FDT，启动 8 个 CPU 后停在 SCPSYS 初始化。 | [T46–T52 记录](docs/18-runtime-fdt-t47.md) |
| T49–T50b | T49 定位 pwrap 第二路时钟缺口；T50b 用正确重建的内嵌 DTB 在真机验证 pwrap 时钟 gate 修复，随后暴露 PMIC IRQ 注册失败。 | [T46–T52 记录](docs/18-runtime-fdt-t47.md) |
| T51 | 补入 MT6765 EINT-only 虚拟 GPIO 后，IRQ 160 注册成功，`mt6357-regulator` 绑定并枚举 33 个 regulator；eMMC 卡在 32 位 DMA 高地址溢出 `-28`。 | [T46–T52 记录](docs/18-runtime-fdt-t47.md) |
| T52 | `swiotlb=force` 启用 64 MiB SWIOTLB，DMA 溢出消失；eMMC 以 HS200、`S0J39D 116 GiB` 枚举，出现 `mmcblk0`、43 个分区、`mmcblk0boot0/1` 与 RPMB。 | [T52 真机结果](docs/21-t52-hardware-result.md) |
| T53–T54 | T53 的 SMI 支持仅离线编译，未单独刷入。T54 真机绑定四个显示相关时钟提供者，已绑定平台设备 18→22；SMI common/LARB 因 SCPSYS genpd 未就绪而 deferred，M4U 仍未绑定。 | [离线日志](docs/19-offline-progress.md) · [T54 真机结果](docs/22-t54-hardware-result.md) |
| T55 | 启用带探针的 SCPSYS genpd 后多个域完成上电；随后 `mfg` 释放总线保护时因 `pd->infracfg == NULL` 触发 Oops，定位到 MD1/CONN/MFG 缺少 `mediatek,infracfg`。 | [离线候选](docs/23-t55-scpsys-probe-candidate.md) · [T55 真机结果](docs/24-t55-hardware-result.md) |
| T56 | `#68` 只补三处 DTB 引用；真机输出 `scpsys provider added`，SMI common、四个 LARB、四个时钟与 M4U 全部绑定，`devices_deferred` 为 0 行，643 条诊断记录。诊断 PID 1 随后按设计退出并触发 panic，由用户手动恢复；无自动回滚证据。 | [离线候选](docs/25-t56-scpsys-infracfg-candidate.md) · [T56 真机结果](docs/26-t56-hardware-result.md) |
| T57 | 只读存储探针离线验收通过；唯一授权真机尝试取回的控制台与 T56 逐字节相同，无 T57 标记，驻留执行未证实。 | [T57 真机尝试](docs/27-t57-hardware-attempt.md) |
| T58 | 强制取证变体在真机验证共用检查代码：五个真实 Android 分区只读挂载并卸载，留证后有界退出；原厂 boot 已恢复并核验。 | [取证变体](docs/28-t58-evidence-capture.md) · [T58 真机结果](docs/29-t58-hardware-result.md) |
| T59 | 在 `#68` 基础上启用基础内核能力；新 `#69` 真机验证 Binder/binderfs、SELinux 初始 permissive 与 Device Mapper 控制接口，受控留证后还原原厂 `boot` 并核验保护分区摘要。是内核探针通过，不是 Android 已启动。 | [离线设计与真机结果](docs/30-t59-android-foundations.md) |

## 工具与复现

- **[`scripts/user-storage-init.c`](scripts/user-storage-init.c)**：静态诊断 PID 1，复核板型、容量、元数据与 ext4 超级块，为五个分区建立只读、限长、自动释放的 loop 映射，读取限定文件后卸载。默认仍为 T57 常驻路径；`T58_CAPTURE_EXIT` 独立控制留证退出，另加 `T59_ANDROID_FOUNDATIONS` 才在 `DONE` 后、`HOLD` 前执行 binderfs、selinuxfs 与 DM 控制节点的伪文件系统探针。
- **[`scripts/t57_layout.py`](scripts/t57_layout.py)**：核验 `super` 的 LP 10.0 布局、校验和、分区名、只读属性与边界；实机快照通过，15 个异常输入被拒绝。
- **[`scripts/t57-console.py`](scripts/t57-console.py)**：从 `expdb` 只读提取 6.12 活动控制台。`--capture-exit` 严格检查挂载/卸载、ELF、退出标记与唯一预期 panic；再加 `--android-foundations` 还要求三条 T59 成功标记，缺失时拒绝。
- **[`scripts/qemu-t57.py`](scripts/qemu-t57.py)**：使用临时 QEMU 镜像和合成 ext4，不触碰真机。T57 默认驻留四组、T58 取证四组及 T59 `--capture-exit --android-foundations` 四组（`clean` 加三类拒绝用例）均通过。
- **[`scripts/verify-boot-ramdisk.py`](scripts/verify-boot-ramdisk.py)**：通用 boot v2 候选验证器，对同内核中间模板、候选与 gzip 载荷核对内核、ramdisk、加载地址、命令行、v2 ID 与尾部；T59 实际 11 项全部 PASS。

按 [T59 离线设计与真机结果](docs/30-t59-android-foundations.md) 在本地准备私有构建产物后，可离线复现新增基础能力探针：

```sh
python3 -B scripts/qemu-t57.py --capture-exit --android-foundations out/boot-t59-android-foundations.img out/t57-lp-head.bin
```

更多入口见 [`scripts/`](scripts)、[`patches/`](patches) 与 [`kernel/`](kernel)；T31–T45 的构建与真机取证方法见[早期技术报告](docs/17-bringup-report.md)。原始日志、私有快照与二进制不入库，保留在本地被 [`.gitignore`](.gitignore) 忽略的 `out/`。

## 安全边界

**本项目不是通用刷机教程，不提供通用刷机命令，也不构成新的真机测试授权。** 所有真机结果仅来自维护者这台特定的已解锁测试机；其他设备不要照搬。

- 任何写机前先读 **[刷写安全记录](docs/15-flash-safety.md)**。绝不要把实验内核刷入 `recovery`；没有经验证的完整备份和明确的现场恢复方案，不要写任何分区。
- 每次真机测试都需要单独、明确的授权并由用户在场配合手动恢复；历史授权只覆盖当次的特定 `boot` 候选。看门狗可能在 panic 后反复启动仍留在 `boot` 中的候选，本项目没有自动回滚或稳定自动恢复保证。
- 取得证据后立即还原原厂 `boot`，并重新核对 `boot`、`recovery`、`vbmeta` 等保护分区摘要。T59 结束后的“原厂 boot + recovery”是已恢复状态，不代表可以跳过下一次的备份、授权与现场恢复步骤；本轮主动退出后的 panic 也不是自动回滚证据。

## 文档地图与贡献

| 主题 | 入口 |
|---|---|
| 最新真机结果 | [T59 离线设计与真机结果](docs/30-t59-android-foundations.md) · [T58 真机结果](docs/29-t58-hardware-result.md) · [T58 取证变体与离线验收](docs/28-t58-evidence-capture.md) · [T57 真机尝试](docs/27-t57-hardware-attempt.md) |
| 驱动 bring-up（T46–T56） | [T56 真机结果](docs/26-t56-hardware-result.md) · [T55 真机结果](docs/24-t55-hardware-result.md) · [T54 真机结果](docs/22-t54-hardware-result.md) · [T52 真机结果](docs/21-t52-hardware-result.md) · [T46–T52 总记录](docs/18-runtime-fdt-t47.md) |
| 离线设计、候选与交接 | [T56 候选](docs/25-t56-scpsys-infracfg-candidate.md) · [T55 候选](docs/23-t55-scpsys-probe-candidate.md) · [T52–T54 离线日志](docs/19-offline-progress.md) · [测试顺序与交接](docs/20-offline-handoff.md) |
| 早期内核与 EL0 | [T31–T45 双语技术报告](docs/17-bringup-report.md) · [原始实验编年](docs/16-t32-ladder-fdt-fix.md) · [T45 自检程序](scripts/user-selftest-init.c) · [早期 QEMU 回归](scripts/qemu-t39.py) |
| 安全、历史与全部档案 | [刷写安全记录](docs/15-flash-safety.md) · [早期状态](docs/11-current-status.md) · [后续更正](docs/14-round7-observation-solved.md) · [`docs/` 全部文档](docs) |
| 参与贡献与接手 | [贡献指南 CONTRIBUTING.md](CONTRIBUTING.md)（流程与证据规范；其中较早的状态段落以本页和 docs/30 为准） · [测试/回滚交接单](docs/20-offline-handoff.md) |

较早的阶段文档保留原文与时效声明，不覆盖历史结论；当前状态以本页和最新真机报告为准。欢迎补充可复现的驱动修复、失败证据和交接文档，请遵循[贡献指南](CONTRIBUTING.md)的证据与双语规范。

## 许可

文档与脚本：MIT。移植自 vendor 树的驱动代码及内核补丁遵循其原始 GPL-2.0（`patches/bringup_ladder.c` 已带 SPDX 标记）。第三方参考材料不属于本仓库，需按其各自许可获取。

---

## English

**Porting the Redmi 9A (`dandelion`, MediaTek MT6762G) kernel from vendor Linux 4.19 to AOSP ACK Linux 6.12.**

This repository is a reproducible engineering record of kernel and driver work, hardware evidence, negative results, and handoff notes. The goal is to use ACK `android16-6.12` as the kernel skeleton, port dandelion's vendor drivers as needed, and push bring-up as far as a bootable, usable Android. Vendor 4.19 `.ko` modules cannot be reused directly on 6.12, so the port rebuilds the required pieces layer by layer; driver binding or an offline pass is not treated as proof that Android boots. See the [initial port plan](docs/00-plan.md).

### Current status

**T59 passed its hardware probe of the foundational kernel capabilities required by Android userspace on 2026-12-20.** Building on the verified T56/T58 `#68` kernel, the new `#69` build confirmed Binder/binderfs, SELinux active by default in initial permissive mode, and the built-in Device Mapper control interface on hardware, using the same bounded evidence-capture exit as T58. See the **[T59 offline design and hardware results](docs/30-t59-android-foundations.md)**.

**This is a kernel-capability probe PASS, not an Android boot.** Android `init`, zygote, and the UI did not run. No Android SELinux policy was loaded and enforcing mode was not tested. No Device Mapper ioctl or dm-verity mapping was exercised and no AVB hash tree was verified; the compiled/linked dm-verity symbols are offline evidence only. No FBE encryption, fs-verity file check, or external-storage write was performed.

| Area | Verified or proven | Pending or unproven |
|---|---|---|
| Kernel and EL0 | T45 completed all initcalls, unpacked initramfs, executed a static ELF in EL0, issued `svc` syscalls, and exited. | Vendor first-stage Android `init`, zygote, SurfaceFlinger/UI, and the Android framework. |
| Platform drivers | pwrap and PMIC regulators (T50b/T51), SWIOTLB and eMMC enumeration (T52), four clock providers (T54), SCPSYS and SMI/LARB/M4U (T56). | Working display/DRM and backlight control. The possible link between display-domain power-off and the observed black screen with backlight on remains unproven. |
| Android storage | T58 read five real ext4 partitions read-only on hardware; T59 rechecked all five read-only mounts and unmounts. Two sets of four QEMU cases passed for T57/T58. | Full root-filesystem or Android boot, actual AVB hash-tree verification or dm-verity mappings, FBE encryption, and enforcing access control under an Android policy. T57 resident mode and its 35-second heartbeat remain unproven on hardware. |
| Android kernel foundations | T59 booted `#69` on hardware. A mounted binderfs exposed `binder-control`, `binder`, `hwbinder`, and `vndbinder` to `statx`; the `enforce` byte read from selinuxfs was `0`, matching the LSM initialization log; Device Mapper ioctl 4.48.0 initialized and `/dev/mapper/control` existed. Boot logs also reported `.fscrypt` and `fscrypt-provisioning` key types registered. | This is a kernel probe only: no Android Binder service, policy load or enforcement, DM ioctl/mapping, or verified dm-verity/AVB. The `dm_verity_init` symbol is offline evidence only; FBE encryption, fs-verity file verification, and writes to external storage were not tested. |

Baseline: Redmi 9A (`dandelion`, MT6762G, arm64), vendor Linux 4.19 to AOSP ACK `android16-6.12`; the latest hardware kernel is `6.12.97-gf9211ef4472f-dirty`, T59 build `#69` (T56/T58 used `#68`). The device is non-A/B; the probe uses only slot 0 on a 4.5 GiB `super`. The diagnostic userspace is a custom static AArch64 ELF and minimal initramfs, not Android `init`.

### T59 evidence and limits

T59 adds `T59_ANDROID_FOUNDATIONS` to the shared T58 capture probe; `T58_CAPTURE_EXIT` still independently controls the bounded exit. After `DONE`, the diagnostic PID 1 mounts binderfs, checks its four default nodes with `statx`, unmounts it, reads one byte from selinuxfs `enforce` and unmounts it, then checks `/dev/mapper/control` with `statx`. It performs no Device Mapper ioctl or mapping and writes no block device; the vendor `init` was not run after a static fstab audit identified formattable `/data` and `/metadata` and multiple writable mounts.

- LK recorded `kernel real kernel_sz=0x00aaf11d` (11,202,845 bytes, matching the `#69` gzip) and a 4,939-byte ramdisk (T58 used 4,242). The `#69` banner and the new markers prove this was not an old snapshot. The strict console validator with `--capture-exit --android-foundations` passed; raw logs and binaries remain private.
- The probe printed `T57: FOUNDATION binderfs=1 control=1 binder=1 hwbinder=1 vndbinder=1`, `T57: FOUNDATION selinuxfs=1 enforce=0`, and `T57: FOUNDATION dm_control=1`. These confirm kernel interfaces and the initial permissive state, not Android services using them. Kernel boot logs independently recorded SELinux/LSM initialization, Device Mapper ioctl initialization, and fscrypt key-type registration.
- All five real partitions again mounted and unmounted read-only. After `HOLD pid=1`, PID 1 deliberately exited about 2 seconds later, triggering the expected `Attempted to kill init` panic for evidence capture. This is not a new fault and is not proof of automatic rollback. The original `boot` was restored; final hashes of `boot`, `recovery`, `vbmeta`, and the `super` header matched their pre-test baseline. The device remains in stock recovery, and Android boot was not confirmed after restoration.

### T58 evidence and limits

`T58_CAPTURE_EXIT` changes only how the shared T57 read-only probe finishes. After every check, diagnostic PID 1 prints `DONE mounted=5 init=1`, then `HOLD pid=1`, waits two seconds, and deliberately exits. The resulting `Attempted to kill init` panic is the expected bounded exit path that preserves a fresh active console in `expdb`; markers retain the `T57:` prefix because the checking code is shared.

- Five partitions reported `ro=1` and `UMOUNT ret=0`; ext4 reported `ro without journal`. The probe verified `system/bin/init` as ELF64 (`INIT elf64=1`) and read the first byte of `system/etc/init/hw/init.rc` (`INIT rc=1`) without executing either.
- The `build.prop` first-byte check returned `1` for `system` and `vendor`, and `0` for `product`, `system_ext`, and `odm`. Zero means only that this check did not pass: the probe checks `system/build.prop` under the `system` mount and the root `build.prop` on other partitions without following symlinks. A zero does not prove the file is absent or the partition is damaged.
- LK records matched the kernel size `0x00a72537` and a new 4,242-byte ramdisk (T56 used 5,260 bytes; T57 used 4,217). The active console from this round's `expdb` `SYS_PSTORE_RAW` contained the mount/unmount results, `DONE mounted=5 init=1`, `HOLD pid=1`, `EXIT pid1 reason=diagnostic-complete after_s=2`, and the expected panic. No Oops, BUG, or ext4 error appeared in this round. The panic tail still reported ramoops write error `-28`, but the active console retained the full probe result.
- Android `init`, zygote, and the UI never ran; AVB, dm-verity, display, and a full root-filesystem boot remain untested. The probe wrote none of `userdata`, `metadata`, or `cache`. The watchdog may rerun the candidate after the intentional panic. The user was present for manual recovery, and the complete original `boot` was restored and verified together with `recovery`, `vbmeta`, and the `super` header. There is no evidence of automatic rollback, and T58 had no separate screen observation.

**T57 resident probe:** its layout checks, static ELF, and four QEMU cases passed. A single separately authorized hardware attempt verified writes and restored the original boot, but the recovered console was byte-identical to T56 and contained no T57 markers. T57 execution, resident operation, hardware mounts, and the 35-second heartbeat are therefore unproven. T58 proves that the shared inspection code executes on hardware through forced evidence capture; it does not prove T57 resident success. See the **[T57 attempt](docs/27-t57-hardware-attempt.md)** and **[T58 capture variant](docs/28-t58-evidence-capture.md)**.

### Milestones

- **T45:** completed initcalls, unpacked initramfs, ran EL0 syscalls from the minimal self-test, and resolved all 1644 trace entries. Not Android userspace. See the **[T31–T45 report](docs/17-bringup-report.md)**.
- **T46–T51:** direct boot-DTB replacement failed in T46; T47 switched to an embedded mainline FDT at runtime and brought up eight CPUs before stopping in SCPSYS. T49–T50b fixed pwrap clock gating; T51 registered the PMIC IRQ, bound `mt6357-regulator` with 33 regulators, and exposed the 32-bit eMMC DMA overflow. See **[T46–T52 notes](docs/18-runtime-fdt-t47.md)**.
- **T52–T54:** `swiotlb=force` fixed the DMA overflow and enumerated eMMC as HS200 `S0J39D 116 GiB` with 43 partitions. T54 bound four clock providers (bound platform devices 18 to 22); SMI common/LARB deferred on SCPSYS genpd, and M4U remained unbound. See **[T52 result](docs/21-t52-hardware-result.md)** and **[T54 result](docs/22-t54-hardware-result.md)**.
- **T55–T56:** T55 powered several SCPSYS domains but hit a NULL `pd->infracfg` dereference in `mfg`; three missing `mediatek,infracfg` references were the identified defect. T56 added them, registered `scpsys provider added`, bound SMI common, four LARBs, clocks, and M4U, left `devices_deferred` empty, and completed 643 diagnostic records. Its intentional PID 1 exit required manual recovery. See **[T55 result](docs/24-t55-hardware-result.md)** and **[T56 result](docs/26-t56-hardware-result.md)**.
- **T57–T58:** offline read-only probe verification passed; T57 on hardware remained unproven; T58 proved the shared read path and bounded evidence capture on hardware. See **[T57 attempt](docs/27-t57-hardware-attempt.md)** and **[T58 result](docs/29-t58-hardware-result.md)**.
- **T59:** enabled foundational kernel capabilities on the verified `#68` base; the new `#69` build passed the hardware probe for Binder/binderfs, initial permissive SELinux, and the Device Mapper control interface. This is not an Android boot. See **[T59 design and results](docs/30-t59-android-foundations.md)**.

### Tools and safety

The probe lives in [`scripts/user-storage-init.c`](scripts/user-storage-init.c), with layout validation in [`scripts/t57_layout.py`](scripts/t57_layout.py), strict active-console extraction in [`scripts/t57-console.py`](scripts/t57-console.py), synthetic-disk QEMU cases in [`scripts/qemu-t57.py`](scripts/qemu-t57.py), and boot v2 payload verification in [`scripts/verify-boot-ramdisk.py`](scripts/verify-boot-ramdisk.py). `T59_ANDROID_FOUNDATIONS` gates only the new post-`DONE` checks; `--android-foundations` makes the console and QEMU validators require their three success tokens. The boot verifier passed all 11 checks for T59. From a Linux checkout with the private artifacts prepared as described in the [T59 record](docs/30-t59-android-foundations.md), reproduce the new probe cases offline:

```sh
python3 -B scripts/qemu-t57.py --capture-exit --android-foundations out/boot-t59-android-foundations.img out/t57-lp-head.bin
```

Raw logs, snapshots, and binaries stay in local `out/`, ignored by [`.gitignore`](.gitignore).

**This is not a generic flashing guide, and no flashing command is provided here.** Results apply only to the maintainer's specific unlocked test device. Read the **[flash-safety record](docs/15-flash-safety.md)** before any device write. Never flash an experimental kernel to `recovery`. Every hardware run needs separate explicit authorization, a verified full backup, an attended manual recovery plan, and prompt restoration and hash verification of the original partitions. Historical authorizations cover only their specific `boot` candidates. Watchdog restarts can repeat the diagnostic; no automatic rollback is assumed.

### Read next

- **[Contributing guide](CONTRIBUTING.md)** for workflow and evidence conventions; its older status paragraphs are superseded by this page and the T59 report.
- **[T46–T52 notes](docs/18-runtime-fdt-t47.md)**, **[offline log](docs/19-offline-progress.md)**, and **[handoff notes](docs/20-offline-handoff.md)** for driver design, candidates, and test order.
- [`scripts/`](scripts), [`patches/`](patches), [`kernel/`](kernel), and [`docs/`](docs) for code, instrumentation, and the complete archive, including earlier notes that retain their freshness banners.
- **License:** documentation and scripts are MIT-licensed. Driver code adapted from vendor trees and kernel patches retain their original GPL-2.0 terms (`patches/bringup_ladder.c` carries an SPDX identifier). Third-party reference material is not redistributed here.
