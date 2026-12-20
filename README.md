# dandelion-6.12

**将 Redmi 9A（`dandelion`，MediaTek MT6762G）的内核从厂商 Linux 4.19 移植到 AOSP ACK Linux 6.12。**

这是面向贡献者与交接者的开源移植工程。目标是以 ACK `android16-6.12` 为骨架按需移植 dandelion 的 vendor 驱动，尽可能推进到 Android 可启动、可交互：4.19 的 vendor `.ko` 不能直接复用于 6.12，因此要逐层补齐运行时 FDT、pwrap/PMIC、时钟、电源域、IOMMU 与存储。仓库持续记录改动、可复现实验、真机证据和未解决问题，以真机可核对的证据为准，不把驱动绑定或离线通过等同于 Android 已启动。参见[移植计划](docs/00-plan.md)。

简体中文（主文档） · [English](#english)

## 当前状态

> **T61 真机部分成功（2026-12-20）：** 在 `#69` 内核上，自写只读 PID 1 用五个独立只读 loop 把当前手机的真实分区同时挂到 `/newroot`、`/newroot/vendor`、`/newroot/product`、`/newroot/system_ext`、`/newroot/odm`，五条 `t61_mount … ok=1 err=0` 均成功并经 `chroot` 启动自有子进程、最终全部反向清理。详见 **[T61 五个规范只读根真机结果](docs/32-t61-canonical-root.md)**。
>
> **这不是动态加载成功，更不是 Android 已启动。** runtime APEX 在预期路径严格打开时明确失败：`t61_apex mounted=0 stage=apex_open err=-2`；随后 `/system/bin/toybox true` 的执行尝试返回 `-2`（ENOENT），子进程以 127 退出。APEX 未挂载、动态 toybox 未加载成功；未运行真实 Android `init`、zygote 或策略，未写 `super`、`userdata`、`metadata`。T61b 下一步只读发现当前实机实际 runtime APEX/toybox 位置。

| 项目 | 现状（2026-12-20） |
|---|---|
| 最新真机进展 | T61 部分成功：五个规范只读根同时挂载、子进程 clone/chroot/wait 与反向清理通过；APEX 打开与动态 toybox 执行未成功 |
| 真机内核 | ACK `android16-6.12`，`6.12.97-gf9211ef4472f-dirty`；T59/T60/T61 均用 `#69`，T56/T58 为 `#68` |
| 设备状态 | **按最新约定未恢复：** T61 取证后最终 `adb` 整分区回读仍为候选 `a35b8661…f01667`；`recovery`、`vbmeta` 未写。boot 保留 T61 测试镜像不等于能启动 Android，也不是自动恢复证据 |
| 下一步 | **真机暂停：当前完全不要碰 ADB**（另一台手机正用于排查）。用户恢复真机窗口后先做 T61b 只读发现实际 runtime APEX/toybox 位置；T62 继续离线 DRM/CMDQ/面板集成。仍只写 boot、保留私有备份/回滚路线，离线 PASS 不写成真机结果 |
| 离线进展（未上机） | T61b 发现/版本化 APEX 回退候选已构建，等待恢复 ADB 后先只读验证；T62 MT6765 显示基础已编译并链接三个模块、增量重链 `vmlinux`，补丁已合入 `main`，未进运行内核、未刷写、显示未点亮。详见 **[T61b/T62 离线进展](docs/33-offline-t61b-and-t62-display-foundation.md)** |

> **最新测试约定（2026-12-20）：** 用户明确表示“我这台机子目前没有其他任何重要数据，可放心大胆的继续，且每次测试完不需要恢复boot”。在本测试机获授权后可继续更大胆实验，**测试完无需恢复 `boot`，保留测试 `boot` 便于连续实验**；仍只改 `boot`，保留私有备份、哈希核对与回滚路线。T60 在约定更新前已还原；**T61 是更新后首轮遵照“不恢复”的执行**，最终保留测试镜像。该约定不外推到其他设备。
>
> **最新真机暂停指示：** 用户现在要求**完全不要碰 ADB**，另一台手机正用于排查，最终真机测试暂停。T61b 与 T62 均未上机：T61b 只是待验证离线候选，T62 只是显示基础编译/链接成果。优先遵守暂停指示，等待用户恢复真机窗口。

### 已验证能力与未完成项

下表按层面列出实际证据边界；某一层的驱动绑定不等于整机 Android 功能可用。

| 层面 | 已验证（离线或真机） | 尚待完成 / 未证实 |
|---|---|---|
| 内核与用户态入口 | T45：全部 initcall 完成，initramfs 解包，静态 ELF 在 EL0 执行 `svc` 系统调用并退出。 | 厂商 Android first-stage `init`、zygote、SurfaceFlinger/UI 和 Android framework 均未运行。 |
| 平台驱动 | pwrap 与 PMIC regulator（T50b/T51）、SWIOTLB 与 eMMC（T52）、四个时钟提供者（T54）、SCPSYS 与 SMI/LARB/M4U（T56）。 | 显示仍无可用 DRM/背光控制；T56 运行时关断显示域与用户观察到的“黑屏但背光仍亮”之间只是合理假设，未经显示测量证实。 |
| Android 存储 | T57/T58 共用检查代码；T58 在真机只读读取五个真实 ext4 分区，T59、T60 与 T61 既有检查复验成功；T61 另将五个分区经独立只读 loop 同时挂入 `/newroot` 规范目录。T57/T58 两组四类 QEMU 回归均通过。 | 尚未用这些分区完成完整根文件系统或 Android 启动；AVB 哈希树验证、dm-verity 实际映射、FBE 加密与 Android 策略下的强制访问控制未证实。T57 常驻模式与 35 秒存活仍无直接真机证据。 |
| Android 所需内核基础能力 | T59：新 `#69` 在真机执行。binderfs 挂载后 `statx` 确认 `binder-control`、`binder`、`hwbinder`、`vndbinder` 四个节点；selinuxfs 的 `enforce` 读到 `0`，与 LSM 初始化日志共同确认初始 permissive；Device Mapper ioctl 已初始化，`/dev/mapper/control` 存在。启动日志另报告 `.fscrypt` 与 `fscrypt-provisioning` 密钥类型注册。T60 真机回归仍命中全部三条基础探针。 | 仅内核能力探针：未运行 Android `init`、zygote、UI 或 Binder 服务；未加载 Android SELinux 策略、未验证 enforce；未发 DM ioctl、未创建映射或验证 dm-verity/AVB；`dm_verity_init` 只有离线链接符号证据；未做 FBE 加密、fs-verity 文件验证或外置存储写入。 |
| 当前手机 Android 入口 | T60 只读审计实机挂载的 `system`、`vendor`：入口是 2,483,928 B 的动态 ELF64 AArch64（ET_DYN、bootstrap linker 族），动态表完整、22 个 `DT_NEEDED`、无 `RPATH/RUNPATH`；属性仅解析两个数值字段即得 Android 13 / SDK 33；平台/厂商策略与上下文、厂商 `init` 配置、bootstrap linker 与多个基础库可直接读取。T61 真机复现同值。 | 仅文件、ELF 头/动态表与可读性审计，未解析或加载策略、未验证 enforce、未加载依赖库或运行动态链接器、未启动真实 Android `init`/zygote；严格路径下 `linker64`、`libc.so` 的 `0` 不表示缺失或不可启动，完整 rootfs namespace 与启动仍待解决。 |
| T61b / T62 离线候选（非真机） | T61b：受限只读目录/链接/严格常规文件发现与版本化 `com.android.runtime*.apex` 回退已离线构建；QEMU 回归及私有合成夹具观察到发现、回退及合成 `loop5` 挂载成功，清理全0。T62：显示基础对象与模块离线编译链接成功，`vmlinux` 增量重链，补丁与脱敏笔记入库。 | T61b **从未真机写入/验证**，夹具中的版本名、大小与成功日志全是合成数据，不证明当前手机实际路径或动态 toybox 可执行；T62 **仅编译链接**，未进真机 `#69` 运行内核、未刷写，MMSYS/MUTEX/D-PHY/DSI/面板/背光均未验证，不等于点亮。用户要求完全不要碰 ADB，二者等待后续窗口。 |
| T61 规范根与受控子进程 | 五个独立 loop0..4 经只读/几何校验后同时挂载成功，`/newroot` 层级五挂载点齐全；自有子进程 PID 115 `CHROOT ret=0`，父进程成功 `wait4`；反向卸载 tmpfs 与五分区全部 `ret=0`。 | **仅部分成功**：预期 runtime APEX 在 `apex_open err=-2` 失败、未挂载，ZIP/loop5 等未获真机成功证据；`execve toybox` 返回 `-2`、子进程退出127，动态 toybox 未加载/执行成功；ENOENT 只描述本次路径，不推断永久缺失或损坏，真实运行时位置待 T61b 只读发现。 |

## 硬件与版本基线

| 项目 | 基线 |
|---|---|
| 设备 | Redmi 9A（`dandelion`），MediaTek MT6762G，arm64；真机结果仅来自维护者这台特定的已解锁测试机 |
| 内核 | 厂商 Linux 4.19 → AOSP ACK `android16-6.12`；最新真机内核 `6.12.97-gf9211ef4472f-dirty`，T59/T60/T61 均用构建 `#69`（T56/T58 为 `#68`） |
| 用户态探针 | `scripts/user-storage-init.c` 编译为静态 AArch64 ELF，装入自写最小 initramfs；诊断 PID 1 不是 Android `init`，工具链为 Ubuntu clang/LLD 18.1.3；T60 条件宏增加只读审计，T61 新增默认关闭的 `T61_CANONICAL_ROOT` 才编入规范根与受控 chroot 探针 |
| 当前审计对象 | T60/T61 只以当前手机实际挂载的系统为准；用户纠正“当前系统并不是原厂，请以当前系统为准”，旧官方固件提取与实机不符，已舍弃为结论依据 |
| 存储布局 | 非 A/B；只使用 slot 0 的 4.5 GiB `super`，主备元数据一致，五个目标分区均为单段 ext4；slot 1 内容不同，探针不使用 |

## 离线进展：T61b 受限发现/版本化 APEX 回退与 T62 显示基础（均未上机）

**这两条线都是离线成果，不是真机结果，也未点亮显示。** 用户最新要求**完全不要碰 ADB**（另一台手机排查中），真机暂停；以下内容来自已合并的代码、补丁与离线构建，不代表 T61b/T62 已在当前手机运行。完整边界、数据与后续见 **[T61b/T62 离线进展](docs/33-offline-t61b-and-t62-display-foundation.md)**。

| 离线工作线 | 已完成与证据 | 明确未完成 / 不得夸大 |
|---|---|---|
| **T61b 根目录发现增强** | 提交 `9b6dc88…` 合入 `main`；`T61_ROOT_DISCOVERY` 需与 `T61_CANONICAL_ROOT` 同开，默认/旧 T57–T61 ELF 哈希不变。五根挂载后、APEX 前只读 `getdents64` 观察 `/newroot/system/apex`（安全名、有界）、筛选 `/newroot/system/lib64`，对 12 个目标 `readlinkat`、13 个预设路径做严格常规文件探测；精确 `com.android.runtime.apex` 打不开时尝试目录发现的首个安全 `com.android.runtime*.apex`，成功后才继续原 ZIP stored `apex_payload.img`/ext4/`loop5` 流程。ENOENT 附 `file_or_interpreter_unreachable`，不推断缺失。 | **仅离线候选，未真机写入、未验证。** 私有增强夹具中版本名 `com.android.runtime@1.apex`（2,097,333 B）、2 MiB ext4 payload、符号链接与 `t61_apex mounted=1 … off=181 bytes=2097152 method=0 magic=ef53` 全是合成数据，只证明分支可走通；不证明实机有该版本名/链接、真实 APEX 能挂载或 toybox 动态加载成功。合成夹具中的 toybox 仍 exec `ret=-2`、退出127，未伪报成功。 |
| **T62 MT6765 显示基础** | 代码 `18beb9d` 与脱敏笔记 `16c0737` 已合入 `main`；从 Rabbit R1 Linux 7.3.8 源选择性回移并适配 ACK 6.12，入库 [9 文件补丁](patches/tc62-display-foundation.patch)、[配置片段](patches/tc62-display-foundation.config)与[脱敏笔记](patches/tc62-display-foundation.notes.md)。覆盖 MMSYS 路由/OF、MUTEX MOD/SOF/reset、MMSYS 子平台时钟探测、MT6765 D-PHY 与通用 optional hooks；未整目录覆盖，也未搬无关 `mt8196`/MOD1 重构。 | **仅离线编译/链接，未刷写、未启动、未点亮。** 私有 ACK 副本以 Ubuntu 24.04/Clang18/`WERROR=y` 生成五个对象（`mtk-mmsys.o`、`mtk-mutex.o`、`clk-mt6765-mm.o`、`phy-mtk-mipi-dsi.o`、`phy-mtk-mipi-dsi-mt6765.o`），链接 `mtk-mmsys.ko`、`mtk-mutex.ko`、`phy-mtk-mipi-dsi-drv.ko` 并增量重链 `vmlinux`；代理报告 0 errors/0 warnings/modpost clean，根代理以 `stat`/`llvm-nm` 核实产物与关键符号。未进入真机 `#69` 运行内核；所有硬件时序、DSI/面板/背光均未验证。 |

**T61b 离线摘要**：诊断 ELF 34,848 B，SHA-256 `418d9e7d74c4021642d0189f65d23adc27d591b185cff641cadd7f0124a07941`；newc cpio 35,204 B，`e524e295ed015a8f177250a4374134a67e83a82c95ad56e75e21ad24a0c8f42a`；gzip ramdisk 14,242 B，`060463c76c3514ae1ee07dc6639ea2ebda7cc2a4b936d8eeb43526d38de3c550`；boot 候选 11,350,016 B，`13ee464d56178ac2b7e7d182269ea3dab9e8da15995649eab246dbd85db8d8cd`。内核仍是同一份 `#69` gzip；独立 `verify-boot-ramdisk` 11 项 PASS，QEMU 既有四组及旧回归 PASS，私有增强夹具只见证合成控制流，不发布夹具/原始日志。

**后续顺序**：现在继续**不碰 ADB**。待用户重新开放真机后，先做 T61b 的只读发现以确定当前手机实际 runtime APEX/toybox 位置并验证回退，不能把预期路径 ENOENT 当作永久缺失。T62 之后仍需选择性移植 Rabbit DRM 核心（DSI/OVL/RDMA/CRTC/plane）、补 CMDQ 接口及面板/背光板级；vendor GPIO/I2C 线索只是待核实方向，实装面板型号未确认，显示仍无点亮证据。

## T61：五个规范只读根同时挂载与 chroot 控制流真机通过；APEX 与动态 toybox 尚未完成

T61 在既有自写只读 PID 1 上新增默认关闭的 `T61_CANONICAL_ROOT`，在复用的 `#69` 内核上使用新 ramdisk 上机。**本轮是真机部分成功：挂载规范根、自有子进程进入新根与清理通过；runtime APEX 未挂载、动态 toybox 未加载成功，不是 Android 已启动。** 完整实现、QEMU、真实读数、失败语义与后续方向见 **[T61 五个规范只读根真机结果](docs/32-t61-canonical-root.md)**。

| T61 真机项 | 实际脱敏证据 | 结论与边界 |
|---|---|---|
| 五个规范只读根 | `t61_begin mounts=0 apex=0 legacy=5` 后，五条 `t61_mount … ok=1 err=0`：`system`→`loop0`→`/newroot`、`vendor`→`loop1`→`/newroot/vendor`、`product`→`loop2`→`/newroot/product`、`system_ext`→`loop3`→`/newroot/system_ext`、`odm`→`loop4`→`/newroot/odm`；`mounts=1..5`，`bytes` 同 T57 | **PASS**：五个独立只读 loop 与只读挂载可同时在位，挂载标志允许执行；不等于完整 Android rootfs 语义或启动成功 |
| runtime APEX | `T57: STAGE t61_apex mounted=0 stage=apex_open err=-2 mounts=5` | **明确失败**：预期 `/newroot/system/apex/com.android.runtime.apex` 严格打开得到 ENOENT；tmpfs 父挂载已准备，APEX 未挂载，ZIP/stored payload/ext4/loop5 成功路径未在真机执行，绝不伪报 |
| 子进程与 chroot | `T61: CHROOT pid=115 ret=0`；`T61: EXEC name=toybox pid=115`；`T61: EXEC ret=-2`；`T61: WAIT pid=115 exited=1 code=127 signal=0` | **控制流 PASS、动态加载未成功**：子进程确实进入新根并被父进程回收；`execve` 尝试返回 ENOENT，未执行 toybox 或证明解释器/动态库加载成功。ENOENT 只说明本次路径，不推断永久缺失或损坏 |
| 清理与退出 | `t61_umount`：`apex_tmpfs`、`odm`、`system_ext`、`product`、`vendor`、`system` 全 `ret=0`，计数由 5 递减至 0；约 2.929 s 主动退出触发预期 panic，无新 Oops | **清理 PASS**：失败路径不漏清理；panic 是留证设计，不是新故障或自动回滚。设备仍保留 T61 测试 boot |

**证据要点**

- **离线与产物**：T61 ELF 27,864 B（`1b56ce4b…`），newc cpio 28,220 B（`f0b0649a…`），gzip ramdisk 11,331 B（`8965e69b…`），boot 候选 11,347,968 B（5,541 × 2,048 B，`c24be9099478336a2692237813fe35800540ef4013a0802211279d0153899017`）；内核仍是 11,202,845 B 的 `#69` gzip，通用验证器 11 项 PASS。旧默认/T58/T59/T60 ELF 同源重编哈希逐字节不变。
- **QEMU 是控制流的正反例，不是真机内容**：T61 合成叠加四组与旧 T58/T59/T60 各四组 PASS。合成 `clean` 仅 `system` 挂 1，其余缺目录 `err=-30`、APEX `tmpfs_mkdir -30`，但 clone/chroot 走到、toybox `ret=-2`、wait `code=127 signal=0`、清理 `ret=0` 后预期 panic；离线 PASS 包含预期失败，不冒充五挂载或真实动态加载成功。
- **写机与保留**：仅写 `boot` 前缀 `bs=2048 count=5541 conv=fsync`，`recovery`、`vbmeta` 未写。整 64 MiB 回读 SHA-256 `a35b8661d56ae207197b766405b3e24900718982923670a5f02693e479f01667`，逐字节确认候选前缀零差异、尾部同原备份。**按最新约定不恢复，最终 `adb` 回读仍为该 T61 测试镜像。**
- **下一步 T61b**：先只读发现当前实机 Android 13 的目录、符号链接与真实 runtime APEX/toybox 位置，解释本次预期路径 ENOENT，再推进受控 APEX、动态链接与真实 init。未运行 Android `init`、zygote、UI 或策略，未写真实逻辑分区、`super`、`userdata`、`metadata`。

## T60：当前手机 Android 入口只读审计（真机通过）

T60 沿用 T59 `#69` 内核，以新 ramdisk 和自写只读 PID 1 对**当前手机实际挂载的 `system`、`vendor`** 做文件与 ELF 头审计，不执行 Android 或厂商代码。用户明确纠正“当前系统并不是原厂，请以当前系统为准”；旧官方固件的私下提取与实机 T60 不一致（旧提取为 ELF32、实机为 ELF64），已舍弃为结论依据。完整证据、约束和新测试约定见 **[T60 当前手机只读审计](docs/31-t60-live-android-audit.md)**。

| 实机审计项 | T60 真机读数 | 含义与边界 |
|---|---|---|
| Android 环境 | 当前 `system/build.prop` 为 7,052 B；仅解析数值字段 `ro.build.version.sdk=33`、`release=13` | 当前实机是 Android 13 / SDK 33 环境；不发布属性全文，也不由旧固件推断现系统 |
| 入口 ELF 与动态表 | `system/bin/init` 为 2,483,928 B；ELF64 little-endian、`ET_DYN`、AArch64；`phnum=12`、`PT_LOAD=4`；解释器属 bootstrap linker 族、长度 31 B；`PT_DYNAMIC` 45 个非零条目、`DT_NEEDED=22`、无 `RPATH/RUNPATH`、`DT_NULL` 完整、`complete=1` | 当前入口是动态 AArch64 ELF64，成功读到完整动态表；未映射执行 init、未运行动态链接器或加载库；不断言确切解释器路径 |
| 策略、配置与基础库 | 在严格 `openat2`（`BENEATH`、`NO_SYMLINKS`、`NO_XDEV`）下，`plat_sepolicy.cil`、平台文件/属性/服务上下文、bootstrap linker、`libbase.so`、`libselinux.so`、`libfs_mgr.so`、`libc++.so`，以及 `vendor_sepolicy.cil`、厂商文件/属性上下文、`init.mt6765.rc`、`vendor/build.prop` 均为可直接读取的常规文件（`1`） | 为真实 init 第二阶段、策略与动态依赖定位提供依据；未解析/加载策略或库、未验证 enforce，更不等于已启动 |
| 严格路径的 `0` | `system/bin/linker64=0`、`system/lib64/libc.so=0`；`product`、`system_ext`、`odm` 的所选根 `build.prop=0` | 只表示上述严格路径下不是可直接打开的常规文件，可能由运行时符号链接、APEX 或其他路径提供；绝不表示缺失、损坏或 init 不能启动。后三个分区仍成功只读挂载并卸载 |

**证据要点**

- **离线到真机的新鲜度**：旧 T57/T58/T59 ELF 重编 SHA-256 完全一致；T60 ELF 为 17,464 B（`fa8c7a78…`），新 gzip ramdisk 为 7,364 B（`f7a9cc16…`），boot 候选 11,343,872 B（5,539 × 2,048 B，`f55d3311…`），通用验证器 11 项 PASS。QEMU 四组正反例通过，旧 T59 路径仅认 `FOUNDATIONS`，缺 `AUDIT` 时新要求正确拒绝。
- **实际运行的是 T60**：LK 记录内核 `0x00aaf11d`（仍是 11,202,845 B 的 `#69`）与 ramdisk 7,364 B；真机输出 `DONE mounted=5 init=1`、三条 T59 `FOUNDATION` 与 T60 `AUDIT`，距 `HOLD` 约 2 秒主动退出并触发预期 panic。未见新 Oops/BUG/WARNING/EXT4 错误，既有可选基线提示不等于本次回归。
- **只证当前系统文件层**：五分区只读挂载/卸载成功；未运行 Android `init`、zygote、UI 或厂商代码，未加载/执行 SELinux 策略，未写 `super`、`userdata`、`metadata`，未证明完整 Android 可启动。后续重点是 rootfs namespace、受控 init 边界和动态链接依赖。
- **T60 完成时仍按当时授权还原**：单独授权写入后完整 boot 回读为 `a74c7e44…`，随后由 PC 推回备份完整还原；最终 `boot`、`recovery`、`vbmeta`、`super` 头部摘要均回到测试前基线。之后用户才更新约定：今后可更大胆、无需每次恢复 `boot`，保留测试 boot 连续实验；该约定只指引未来，不表示 T60 留存了测试镜像。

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
| T60 | 在当前实机挂载的系统上完成只读 ELF64/Android 13 入口审计，定位策略、init 配置与基础库；旧路径 ELF 字节不变，QEMU 与真机通过。完成后按当时授权还原，之后用户更新“今后无需每次恢复 boot”的约定。 | [当前手机只读审计](docs/31-t60-live-android-audit.md) |
| T61 | 约 0.870 s 进入规范根分支：五个独立只读 loop 同时挂载成功；预期 APEX 打开返回 `-2`，子进程 chroot 成功而 toybox exec 返回 `-2`、退出127，清理全0。真机部分成功，动态加载未完成；按新约定未恢复，保留 T61 测试 boot。 | [五个规范只读根真机结果](docs/32-t61-canonical-root.md) |
| T61b（仅离线） | 合入受限只读发现与版本化 APEX 回退增强、候选产物与 QEMU/私有合成夹具验证；**从未真机写入或验证**，用户要求不碰 ADB，等待后续只读发现。 | [T61b/T62 离线进展](docs/33-offline-t61b-and-t62-display-foundation.md) |
| T62（仅离线） | 选择性回移 MT6765 显示基础补丁并适配 ACK 6.12；五个对象、三个模块与增量 `vmlinux` 链接离线成功，未进真机内核、未刷写、未点亮。 | [T61b/T62 离线进展](docs/33-offline-t61b-and-t62-display-foundation.md) |

## 工具与复现

- **[`scripts/user-storage-init.c`](scripts/user-storage-init.c)**：静态诊断 PID 1，复核板型、容量、元数据与 ext4 超级块，为五个分区建立只读、限长、自动释放的 loop 映射，读取限定文件后卸载。默认仍为 T57 常驻路径；`T58_CAPTURE_EXIT` 独立控制留证退出，`T59_ANDROID_FOUNDATIONS` 增加伪文件系统基础探针；再加 `T60_LIVE_ANDROID_AUDIT` 才对当前挂载的 `system`、`vendor` 做严格 `openat2` 只读 ELF/属性/文件可读性审计。`T61_CANONICAL_ROOT` 默认关闭，启用时才编入五个独立只读 loop 的 `/newroot` 挂载、预期 runtime APEX 检查、受控 chroot 子进程与反向清理；`T61_ROOT_DISCOVERY` 须与它同开，才增加受限目录/链接/严格常规文件发现和版本化 APEX 回退（当前仅离线，未上机）。
- **[`scripts/t57_layout.py`](scripts/t57_layout.py)**：核验 `super` 的 LP 10.0 布局、校验和、分区名、只读属性与边界；实机快照通过，15 个异常输入被拒绝。
- **[`scripts/t57-console.py`](scripts/t57-console.py)**：从 `expdb` 只读提取 6.12 活动控制台。`--capture-exit` 严格检查挂载/卸载、ELF、退出标记与唯一预期 panic；`--android-foundations` 追加三条 T59 成功标记；T60 再加 `--live-android-audit`，要求 `AUDIT` 与 `complete=1` 等扩展证据，缺证时拒绝。T61 的 `STAGE t61_*` 使用 `T57:` 前缀，子进程行使用 `T61:`；旧解析器只打印 T57 前缀，完整原始控制台同时保留原生 T61 行，不能把旧显示范围当作全部证据。
- **[`scripts/qemu-t57.py`](scripts/qemu-t57.py)**：使用临时 QEMU 镜像、合成 ext4 与合成 `system`/`vendor` 夹具，不触碰真机。T57 默认驻留、T58 取证、T59 `--android-foundations` 与 T60 `--capture-exit --android-foundations --live-android-audit` 各四组均通过；T60 的 `clean` 正常完成、三类拒绝组零挂载并仍有界退出。T61 叠加四组及旧 T58/T59/T60 各四组也 PASS；T61 合成 `clean` 预期只挂 `system` 并在缺真实挂载点/APEX/toybox 时按阶段失败、clone/chroot 与清理走到后预期 panic，离线 PASS 不冒充真机五挂载或动态加载。T61b 候选官方四组与旧回归也 PASS；其未跟踪私有增强夹具仅离线验证真实五挂载点布局、版本化 stored APEX ZIP 回退、合成 loop5 挂载与清理，夹具数据不代表当前手机。QEMU 夹具只测探针与校验器，不代表当前手机数据。
- **[`scripts/verify-boot-ramdisk.py`](scripts/verify-boot-ramdisk.py)**：通用 boot v2 候选验证器，对同内核中间模板、候选与 gzip 载荷核对内核、ramdisk、加载地址、命令行、v2 ID 与尾部；T59、T60、T61 与 T61b 离线候选均实际 11 项全部 PASS；T61 内核仍是同一份 `#69` gzip，仅 ramdisk 更新为 11,331 B；T61b 离线候选仍用同一内核，ramdisk 更新为 14,242 B，未上机。

按 [T59 离线设计与真机结果](docs/30-t59-android-foundations.md) 在本地准备私有构建产物后，可离线复现新增基础能力探针：

```sh
python3 -B scripts/qemu-t57.py --capture-exit --android-foundations out/boot-t59-android-foundations.img out/t57-lp-head.bin
```

更多入口见 [`scripts/`](scripts)、[`patches/`](patches) 与 [`kernel/`](kernel)；T31–T45 的构建与真机取证方法见[早期技术报告](docs/17-bringup-report.md)。原始日志、私有快照与二进制不入库，保留在本地被 [`.gitignore`](.gitignore) 忽略的 `out/`。

## 安全边界

**本项目不是通用刷机教程，不提供通用刷机命令，也不构成新的真机测试授权。** 所有真机结果仅来自维护者这台特定的已解锁测试机；其他设备不要照搬。

- 任何写机前先读 **[刷写安全记录](docs/15-flash-safety.md)**。绝不要把实验内核刷入 `recovery`；仍只改 `boot`，没有私有备份、摘要核对和可操作的现场恢复方案，不要写任何分区。
- 2026-12-20 用户更新约定前，每次真机测试都需单独、明确的授权并由用户在场配合手动恢复；历史授权只覆盖当次的特定 `boot` 候选。**最新约定是：在这台测试机上获授权后可更大胆实验，测试完无需恢复 `boot`，保留测试 `boot` 便于连续实验。** 该约定仍以只写 `boot`、保留私有备份与哈希/回滚路线为前提，不外推其他设备；T61 是按此约定保留测试镜像的首轮。
- 看门狗可能在 panic 后反复启动仍留在 `boot` 中的候选，本项目没有自动回滚或稳定自动恢复保证。T58、T59 与更新约定前的 T60 均已完成还原与核验；**T61 按新约定未恢复，最终回读仍是测试候选，不是自动恢复，也不是 Android 可启动**。今后保留测试 `boot` 时仍应如实区分主动留存与失败恢复，不把主动退出的 panic 当作自动回滚证据。
- **当前真机暂停：完全不要碰 ADB。** 另一台手机正用于排查，T61b 的发现候选与 T62 的显示基础均只在离线完成，未上机、未刷写、未点亮。待用户重新开放真机窗口后才先做 T61b 只读发现；不将离线测试夹具结果或模块编译链接写成硬件成功。

## 文档地图与贡献

| 主题 | 入口 |
|---|---|
| 最新真机结果 | [T61 五个规范只读根真机结果](docs/32-t61-canonical-root.md) · [T60 当前手机只读审计](docs/31-t60-live-android-audit.md) · [T59 离线设计与真机结果](docs/30-t59-android-foundations.md) · [T58 真机结果](docs/29-t58-hardware-result.md) · [T58 取证变体与离线验收](docs/28-t58-evidence-capture.md) · [T57 真机尝试](docs/27-t57-hardware-attempt.md) |
| 最新离线进展（未上机） | [T61b 受限发现/APEX 回退与 T62 MT6765 显示基础编译链接](docs/33-offline-t61b-and-t62-display-foundation.md) · [T62 回移补丁](patches/tc62-display-foundation.patch) · [配置片段](patches/tc62-display-foundation.config) · [构建与边界笔记](patches/tc62-display-foundation.notes.md) |
| 驱动 bring-up（T46–T56） | [T56 真机结果](docs/26-t56-hardware-result.md) · [T55 真机结果](docs/24-t55-hardware-result.md) · [T54 真机结果](docs/22-t54-hardware-result.md) · [T52 真机结果](docs/21-t52-hardware-result.md) · [T46–T52 总记录](docs/18-runtime-fdt-t47.md) |
| 离线设计、候选与交接 | [T56 候选](docs/25-t56-scpsys-infracfg-candidate.md) · [T55 候选](docs/23-t55-scpsys-probe-candidate.md) · [T52–T54 离线日志](docs/19-offline-progress.md) · [测试顺序与交接](docs/20-offline-handoff.md) |
| 早期内核与 EL0 | [T31–T45 双语技术报告](docs/17-bringup-report.md) · [原始实验编年](docs/16-t32-ladder-fdt-fix.md) · [T45 自检程序](scripts/user-selftest-init.c) · [早期 QEMU 回归](scripts/qemu-t39.py) |
| 安全、历史与全部档案 | [刷写安全记录](docs/15-flash-safety.md) · [早期状态](docs/11-current-status.md) · [后续更正](docs/14-round7-observation-solved.md) · [`docs/` 全部文档](docs) |
| 参与贡献与接手 | [贡献指南 CONTRIBUTING.md](CONTRIBUTING.md)（流程与证据规范；其中较早的状态段落以本页和 docs/33 为准） · [测试/回滚交接单](docs/20-offline-handoff.md) |

较早的阶段文档保留原文与时效声明，不覆盖历史结论；当前状态以本页和最新真机报告为准。欢迎补充可复现的驱动修复、失败证据和交接文档，请遵循[贡献指南](CONTRIBUTING.md)的证据与双语规范。

## 许可

文档与脚本：MIT。移植自 vendor 树的驱动代码及内核补丁遵循其原始 GPL-2.0（`patches/bringup_ladder.c` 已带 SPDX 标记）。第三方参考材料不属于本仓库，需按其各自许可获取。

---

## English

**Porting the Redmi 9A (`dandelion`, MediaTek MT6762G) kernel from vendor Linux 4.19 to AOSP ACK Linux 6.12.**

This repository is a reproducible engineering record of kernel and driver work, hardware evidence, negative results, and handoff notes. The goal is to use ACK `android16-6.12` as the kernel skeleton, port dandelion's vendor drivers as needed, and push bring-up as far as a bootable, usable Android. Vendor 4.19 `.ko` modules cannot be reused directly on 6.12, so the port rebuilds the required pieces layer by layer; driver binding or an offline pass is not treated as proof that Android boots. See the [initial port plan](docs/00-plan.md).

### Current status

**T61 partially succeeded on hardware on 2026-12-20.** On the reused `#69` kernel, our own read-only PID 1 used five independent read-only loops to mount the live phone's real partitions together at `/newroot`, `/newroot/vendor`, `/newroot/product`, `/newroot/system_ext`, and `/newroot/odm`. All five `t61_mount … ok=1 err=0` records appeared; a child process entered the canonical root with `chroot` and was reaped, and all cleanup succeeded. See the **[T61 canonical-root result](docs/32-t61-canonical-root.md)**.

**This is neither successful dynamic loading nor an Android boot.** Runtime APEX stopped explicitly at `t61_apex mounted=0 stage=apex_open err=-2`; the later `execve("/system/bin/toybox", ["toybox","true"])` attempt returned `-2` (ENOENT), and the child exited with code 127. No runtime APEX was mounted and dynamic toybox was not loaded or executed successfully. Real Android `init`, zygote, the UI, and SELinux policy execution did not run; nothing was written to `super`, `userdata`, or `metadata`.

**Offline progress only; real-device work is paused.** The user now requires **no ADB access at all** because another phone is being used for troubleshooting. T61 is still the latest partial hardware success and its test boot was retained. T61b is an offline discovery/versioned-APEX-fallback candidate that has never been written or verified on hardware. T62 is a compile-and-link-only MT6765 display-foundation backport: it was not added to the running `#69` kernel, not flashed, and did not light the display. See the **[T61b/T62 offline report](docs/33-offline-t61b-and-t62-display-foundation.md)**. After the user reopens a hardware window, read-only T61b discovery comes first.

| Area | Verified or proven | Pending or unproven |
|---|---|---|
| Kernel and EL0 | T45 completed all initcalls, unpacked initramfs, executed a static ELF in EL0, issued `svc` syscalls, and exited. | Vendor first-stage Android `init`, zygote, SurfaceFlinger/UI, and the Android framework. |
| Platform drivers | pwrap and PMIC regulators (T50b/T51), SWIOTLB and eMMC enumeration (T52), four clock providers (T54), SCPSYS and SMI/LARB/M4U (T56). | Working display/DRM and backlight control. The possible link between display-domain power-off and the observed black screen with backlight on remains unproven. |
| Android storage | T58 read five real ext4 partitions read-only on hardware; T59, T60, and T61's existing checks revalidated them; T61 additionally mounted all five together through independent read-only loops into the canonical `/newroot` hierarchy. Two sets of four QEMU cases passed for T57/T58. | Full root-filesystem or Android boot, actual AVB hash-tree verification or dm-verity mappings, FBE encryption, and enforcing access control under an Android policy. T57 resident mode and its 35-second heartbeat remain unproven on hardware. |
| Android kernel foundations | T59 booted `#69` on hardware. A mounted binderfs exposed `binder-control`, `binder`, `hwbinder`, and `vndbinder` to `statx`; the `enforce` byte read from selinuxfs was `0`, matching the LSM initialization log; Device Mapper ioctl 4.48.0 initialized and `/dev/mapper/control` existed. Boot logs also reported `.fscrypt` and `fscrypt-provisioning` key types registered. T60 revalidated all three probes on hardware. | This is a kernel probe only: no Android Binder service, policy load or enforcement, DM ioctl/mapping, or verified dm-verity/AVB. The `dm_verity_init` symbol is offline evidence only; FBE encryption, fs-verity file verification, and writes to external storage were not tested. |
| Live Android entry | T60 read the currently mounted `system`/`vendor` only. `system/bin/init` is a 2,483,928-byte dynamic ELF64 AArch64 `ET_DYN` with a bootstrap-linker-family interpreter, a complete dynamic table, 22 `DT_NEEDED` entries, and no `RPATH/RUNPATH`. Two numeric properties identify Android 13 / SDK 33. Policies and contexts, `init.mt6765.rc`, the bootstrap linker, and several foundational libraries were directly readable. T61 reproduced the same values. | File/header/readability evidence only: no policy parsing/loading or enforcement, no library loading or dynamic-linker execution, and no real Android `init`/zygote launch. A `0` for `linker64` or `libc.so` means only that the strict path was not a directly readable regular file; it does not mean missing or unbootable. Rootfs namespace and boot remain open. |
| T61b/T62 offline candidates (not hardware) | T61b performs bounded read-only discovery of APEX/lib64 entries, links, and strict regular paths, with versioned `com.android.runtime*.apex` fallback to the existing stored-ZIP/ext4/loop5 flow. Offline artifacts, QEMU regressions, and synthetic-fixture discovery/fallback mounts passed. T62 selectively backports MT6765 MMSYS, MUTEX, clock-child probing, and D-PHY foundations; objects/modules compiled and linked and `vmlinux` incrementally relinked. | **T61b was never written or verified on hardware.** Fixture names/sizes/success output are synthetic and do not prove a live version name, actual APEX mount, or dynamic toybox execution. **T62 is compile/link evidence only:** not integrated into the running `#69` kernel or flashed; MMSYS/MUTEX/D-PHY/DSI/panel/backlight/suspend behavior and display lighting are unverified. ADB is paused by user request; neither line is a hardware result. |
| T61 canonical root and child | Five independent read-only loops passed read-only/geometry checks and mounted successfully at `/newroot` and its four subdirectories; a real child PID 115 returned `CHROOT ret=0` and its parent reaped exit code 127; reverse cleanup of the APEX tmpfs parent and five roots returned 0. | **Partial success only:** expected runtime APEX was not opened (`apex_open err=-2`), never mounted, and ZIP/payload/loop5 success paths were not exercised on hardware. The toybox exec attempt returned `-2`; dynamic loading/execution was not achieved. ENOENT describes this attempt only, not permanent absence or corruption. Actual runtime locations await T61b read-only discovery. |

**Latest testing convention (2026-12-20):** The user explicitly stated that this device currently holds no other important data, that bolder experiments may continue, and that each test no longer needs to restore `boot`; future runs retain the test boot for continuous experiments. Future work still writes only `boot` and retains private backups, hash checks, and a rollback route. T60 was restored before this update. **T61 is the first run executed under the no-restore convention: it was intentionally not restored and its final readback still contains the test candidate.** This applies only to this device and is not proof of Android boot or automatic recovery. **The user now requires no ADB access at all while another phone is being used for troubleshooting; final hardware work is paused.** This newer instruction takes precedence. T61b and T62 are offline-only and must not be reported as hardware-tested or as a display bring-up.

Baseline: Redmi 9A (`dandelion`, MT6762G, arm64), vendor Linux 4.19 to AOSP ACK `android16-6.12`; the latest hardware kernel is `6.12.97-gf9211ef4472f-dirty`, T59/T60/T61 build `#69` (T56/T58 used `#68`). The device is non-A/B; the probe uses only slot 0 on a 4.5 GiB `super`. The diagnostic userspace is a custom static AArch64 ELF and minimal initramfs, not Android `init`.

### T61b and T62 offline progress (never hardware-tested)

- **T61b:** commit `9b6dc88…` merged into `main`. Default-off `T61_ROOT_DISCOVERY`, compiled only together with `T61_CANONICAL_ROOT`, adds bounded `getdents64` views of `/newroot/system/apex` and filtered `/newroot/system/lib64`, `readlinkat` observations for 12 targets, strict regular-file probes for 13 paths, and a fallback to the first safe `com.android.runtime*.apex` name found in the directory. Only if that strict read-only open succeeds does the existing stored-ZIP `apex_payload.img`/ext4/loop5 flow continue. ENOENT is annotated `file_or_interpreter_unreachable`; it does not prove permanent absence or corruption.
- The T61b ELF is 34,848 bytes, cpio 35,204 bytes, gzip ramdisk 14,242 bytes, and boot candidate 11,350,016 bytes; kernel payload remains the same `#69` gzip and the independent boot verifier passed all 11 checks. Old default/T57–T61 ELF hashes stayed unchanged. QEMU four-case regressions passed. A private untracked synthetic fixture (five real mount-point directories, stored ZIP member `com.android.runtime@1.apex` of 2,097,333 bytes, 2 MiB ext4 payload, valid symlinks) produced discovery output and a synthetic `t61_apex mounted=1 … off=181 bytes=2097152 method=0 magic=ef53`; cleanup returned 0. That is a code-path test only: **no T61b hardware log exists**, its fixture data does not describe the actual phone, and toybox in that fixture still failed exec with `-2`/exit 127.
- **T62:** commits `18beb9d` and path-sanitized notes `16c0737` merged into `main`. The tracked [TC62 display-foundation patch](patches/tc62-display-foundation.patch), [config fragment](patches/tc62-display-foundation.config), and [notes](patches/tc62-display-foundation.notes.md) selectively adapt Rabbit R1 MT6765 MMSYS routing/OF, MUTEX MOD/SOF and reset, MMSYS-created clock child probing, and a new MT6765 D-PHY with minimal generic PHY hooks. It is not a whole-directory overlay and omits unrelated newer-SoC refactors.
- In a disposable ACK copy with Ubuntu 24.04, Clang 18, `ARCH=arm64 LLVM=1`, `CONFIG_WERROR=y`, five objects compiled and three modules linked; `vmlinux` was incrementally relinked. The build agent reported zero errors/warnings and clean modpost; the lead verified objects/modules and symbols with `stat`/`llvm-nm`, without independently rebuilding the whole flow. **This is compile/link evidence only:** no running-kernel integration, flash, register access, DSI/panel/backlight timing, or display lighting was verified. Remaining work includes Rabbit DRM core (DSI/OVL/RDMA/CRTC/plane), CMDQ API gaps, and panel/backlight board data; vendor GPIO/I2C clues suggest possible panel control paths but the installed panel model is unconfirmed.

### T61 evidence and limits

T61 adds the default-off `T61_CANONICAL_ROOT` build branch to the existing read-only diagnostic PID 1. It configures five independent loops with read-only/autoclear behavior, verifies them, mounts the live ext4 partitions read-only with execute allowed, prepares a tmpfs parent for the expected runtime APEX, then attempts a raw-clone child that chroots into `/newroot` and executes toybox. It always cleans up mounted objects on the failure path. Private artifacts stay unpublished.

- The T61 ELF is 27,864 bytes, newc cpio 28,220 bytes, gzip ramdisk 11,331 bytes, and the 11,347,968-byte boot candidate uses the unchanged `#69` kernel payload. The generic boot verifier passed all 11 checks. Rebuilt default/T58/T59/T60 ELFs remained byte-identical. QEMU passed the T61 overlay and old regressions, but synthetic `clean` deliberately lacks real mount points/APEX/toybox: only `system` mounted, later stages reported errors, clone/chroot and cleanup ran, exec returned `-2`, wait recorded code 127, then the expected panic. Offline PASS includes expected staged failures and is not hardware success.
- The live console first showed the previous T60 audit values, then at about 0.870 s `t61_begin mounts=0 apex=0 legacy=5`. Five `t61_mount` records reported `ok=1 err=0` and `mounts` from 1 to 5 for `system`/`vendor`/`product`/`system_ext`/`odm` on `loop0` through `loop4` at the canonical targets. Each loop passed read-only and geometry validation; the logged byte lengths match T57.
- APEX stopped at `stage=apex_open err=-2` with five roots mounted. That is ENOENT for the expected strict lookup of `/newroot/system/apex/com.android.runtime.apex`; the later payload/loop5 mount path was never reached. The tmpfs parent was removed during cleanup, but no runtime APEX ext4 was mounted.
- The child log recorded `CHROOT pid=115 ret=0`, then `EXEC name=toybox pid=115`, `EXEC ret=-2`, and `WAIT pid=115 exited=1 code=127 signal=0`. The child really ran inside the new root; toybox/dynamic loading did not succeed. ENOENT can reflect unresolved program, interpreter, runtime, or dependency paths and does not prove permanent absence or corruption. Reverse cleanup returned 0 for `apex_tmpfs`, `odm`, `system_ext`, `product`, `vendor`, and `system`; the PID 1 exit panic at about 2.929 s was intentional and no new Oops appeared.
- Only the `boot` prefix was written (`bs=2048 count=5541 conv=fsync`); `recovery` and `vbmeta` were untouched. Full 64 MiB readback SHA-256 is `a35b8661d56ae207197b766405b3e24900718982923670a5f02693e479f01667`; byte checks confirmed zero diff against the candidate prefix and an unchanged original tail. Final `adb` readback still had that hash because T61 was deliberately not restored. Android was not started, and T61b read-only discovery of actual runtime APEX/toybox locations comes next.

### T60 evidence and limits

T60 adds `T60_LIVE_ANDROID_AUDIT` to the existing read-only diagnostic PID 1. Under `openat2` with `RESOLVE_BENEATH`, `RESOLVE_NO_SYMLINKS`, and `RESOLVE_NO_XDEV`, it opens the live mounted `system`/`vendor` files read-only and checks for regular files. It parses ELF headers/program headers/dynamic entries and only two numeric properties; it never maps or executes Android code or publishes the audited binaries.

- Rebuilt T57, T58, and T59 ELFs are byte-identical to their published/on-device versions. The T60 ELF is 17,464 bytes; the new ramdisk is 7,364 bytes; the 11,343,872-byte boot candidate passed all 11 payload checks. QEMU passed all four T60 cases, old T59 logs still pass by default, and requiring T60 evidence rejects logs missing `AUDIT`.
- LK loaded the same `#69` kernel and the new 7,364-byte ramdisk. The live console shows five read-only mounts/unmounts, all three T59 `FOUNDATION` markers, T60 `AUDIT` fields with `complete=1`, then the intentional PID 1 exit about two seconds after `HOLD` and the expected panic. No new Oops, BUG, WARNING, or EXT4 errors were observed.
- Zero readings for `system/bin/linker64` and `system/lib64/libc.so` mean only that these exact paths were not directly readable regular files under the strict constraints; runtime symlinks, APEX, or other paths are possibilities. Do not report them as missing or claim `init` cannot boot. `product`, `system_ext`, and `odm` still mounted/unmounted read-only; their `build.prop=0` carries the same non-inference.
- The old downloaded official firmware extraction disagreed with the live phone (ELF32 versus the live ELF64) and was discarded as evidence. All reported findings come from the currently mounted phone. T60 was restored to its pre-test boot baseline before the new no-restore convention; it did not leave a test boot behind.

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
- **T60:** reused `#69` and audited the live mounted Android entry read-only, identifying a dynamic AArch64 ELF64 init and an Android 13 / SDK 33 environment and locating policies, init configuration, and foundational libraries. Old ELF paths stayed byte-identical; QEMU and hardware passed. It was restored before the user updated the convention to retain future test boots. See **[T60 live audit](docs/31-t60-live-android-audit.md)**.
- **T61:** partially succeeded on hardware. Five independent read-only loops mounted all real partitions into `/newroot` and its subdirectories, and a child chroot/wait/cleanup control flow passed. Expected runtime APEX failed at `apex_open err=-2`; toybox exec also returned `-2` with child exit 127, so dynamic loading remains unproven. T61 was intentionally not restored under the new convention. See **[T61 canonical-root result](docs/32-t61-canonical-root.md)**.
- **T61b (offline only):** bounded root discovery and versioned APEX fallback compiled into a new candidate, with QEMU and synthetic-fixture evidence; never written or tested on hardware because ADB is paused. See **[T61b/T62 offline report](docs/33-offline-t61b-and-t62-display-foundation.md)**.
- **T62 (offline only):** selective MT6765 MMSYS/MUTEX/clock/D-PHY foundation backport compiled and linked in a disposable ACK tree; not in the running kernel, not flashed, and not a display-lighting result. See **[T61b/T62 offline report](docs/33-offline-t61b-and-t62-display-foundation.md)**.

### Tools and safety

The probe lives in [`scripts/user-storage-init.c`](scripts/user-storage-init.c), with layout validation in [`scripts/t57_layout.py`](scripts/t57_layout.py), strict active-console extraction in [`scripts/t57-console.py`](scripts/t57-console.py), synthetic-disk QEMU cases in [`scripts/qemu-t57.py`](scripts/qemu-t57.py), and boot v2 payload verification in [`scripts/verify-boot-ramdisk.py`](scripts/verify-boot-ramdisk.py). `T59_ANDROID_FOUNDATIONS` gates the post-`DONE` kernel probes; `T60_LIVE_ANDROID_AUDIT` adds the strict live-entry audit; default-off `T61_CANONICAL_ROOT` compiles the canonical-root loops, expected APEX preparation, chroot child, and cleanup; `T61_ROOT_DISCOVERY`, compiled only with it, adds bounded discovery and versioned APEX fallback (offline-only, never hardware-tested). `--android-foundations` requires the three T59 tokens, and `--live-android-audit` additionally requires T60 `AUDIT` evidence; QEMU uses synthetic fixtures and its pass says nothing about the phone's contents. T61's `STAGE t61_*` records use the `T57:` prefix while child records use `T61:`; the old console printer only displays T57 lines, so check the full private console for native T61 lines. The boot verifier passed all 11 checks for T59, T60, T61, and the offline T61b candidate. T61's synthetic `clean` deliberately reaches staged failures for absent real mount points/APEX/toybox and an expected panic; that offline pass does not establish hardware canonical mounts or dynamic loading. T61b's official QEMU cases and old regressions passed; private untracked enhanced fixtures exercise discovery/fallback and a synthetic loop5 mount only and are not live-phone results. From a Linux checkout with the private artifacts prepared as described in the [T59 record](docs/30-t59-android-foundations.md), reproduce the T59 foundation cases offline:

```sh
python3 -B scripts/qemu-t57.py --capture-exit --android-foundations out/boot-t59-android-foundations.img out/t57-lp-head.bin
```

Raw logs, snapshots, and binaries stay in local `out/`, ignored by [`.gitignore`](.gitignore).

**This is not a generic flashing guide, and no flashing command is provided here.** Results apply only to the maintainer's specific unlocked test device. Read the **[flash-safety record](docs/15-flash-safety.md)** before any device write. Never flash an experimental kernel to `recovery`. Before the user's 2026-12-20 update, every hardware test required separate explicit authorization and an attended manual recovery plan; T60 completed restoration and verification under that earlier convention. **Under the updated convention, authorized experiments on this device may be bolder and need not restore `boot` after each test; the test boot may be retained for continuous experiments. T61 is the first run executed under this convention and was intentionally left unrestored.** Future work still writes only `boot` and retains private backups, hash checks, and a rollback route. Historical authorizations cover only their specific candidates. Watchdog restarts can repeat a diagnostic; no automatic rollback is assumed, and a retained test boot is neither an Android boot nor evidence of automatic recovery. **Current instruction: do not touch ADB at all; the other phone is being used for troubleshooting and final hardware testing is paused.** T61b and T62 are offline-only, not flashed, and not evidence of display bring-up. Wait for the user to reopen hardware access; T61b read-only discovery comes first.

### Read next

- **[Contributing guide](CONTRIBUTING.md)** for workflow and evidence conventions; its older status paragraphs are superseded by this page and the T61/T61b/T62 reports.
- **[T61b/T62 offline report](docs/33-offline-t61b-and-t62-display-foundation.md)** for bounded discovery, the versioned-APEX fallback fixture, and MT6765 display-foundation compile/link evidence; neither line is hardware-validated.
- **[T46–T52 notes](docs/18-runtime-fdt-t47.md)**, **[offline log](docs/19-offline-progress.md)**, and **[handoff notes](docs/20-offline-handoff.md)** for driver design, candidates, and test order.
- [`scripts/`](scripts), [`patches/`](patches), [`kernel/`](kernel), and [`docs/`](docs) for code, instrumentation, and the complete archive, including earlier notes that retain their freshness banners.
- **License:** documentation and scripts are MIT-licensed. Driver code adapted from vendor trees and kernel patches retain their original GPL-2.0 terms (`patches/bringup_ladder.c` carries an SPDX identifier). Third-party reference material is not redistributed here.
