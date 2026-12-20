# T60 · 当前手机 Android 入口只读审计：动态 AArch64 ELF64 init 与 Android 13 / SDK 33 环境（2026-12-20）

**T60 是对当前手机实际挂载系统的只读文件与 ELF 头审计，不是 Android 已启动。** 在 T59 已验证的 Linux 6.12 `#69` 内核上，T60 更换探针 ramdisk，由自写只读诊断 PID 1 读取当前手机挂载的 `system`、`vendor`，确认现有系统入口是动态 AArch64 ELF64，并定位到策略文件、厂商 init 配置和多个可直接读取的基础库。全过程没有执行 Android `init`、zygote 或厂商代码。

用户明确纠正：**“当前系统并不是原厂，请以当前系统为准。”** 本报告的事实全部取自该机当前实际挂载的 `system`、`vendor`；下载的旧官方固件不代表现系统，其私下提取曾仅作不可套用的旁证，因与实机 T60 不一致而全部舍弃，不参与本报告结论或后续建议。

## 结论与边界

| 主题 | 当前实机证据 | 能得出的结论 | 不能推断 |
|---|---|---|---|
| 现系统标识 | 当前挂载的 `system/build.prop` 只解析数值字段：`ro.build.version.sdk=33`、`release=13` | 当前手机是 Android 13 / SDK 33 环境 | 不把旧官方固件或旧提取结果当作现系统；除这两个数值字段外不对整份属性作结论 |
| Android 入口 | 当前 `system/bin/init` 为 2,483,928 B；ELF64 little-endian、`e_type=3`（ET_DYN）、`e_machine=183`（AArch64） | 实机入口是动态 AArch64 ELF64，需要动态链接环境 | 没有执行它；不判断 init 能否在自写 rootfs 中启动，旧的 32 位固件事实不再适用 |
| 动态链接信息 | `complete=1`；`PT_DYNAMIC` 含 45 个非零条目、22 个 `DT_NEEDED`，无 `RPATH/RUNPATH`，`DT_NULL` 完整 | 成功读到完整动态表，获得依赖定位的直接依据 | 未加载解释器或依赖库、未解析符号、未运行动态链接器 |
| 策略、配置与库 | `system`、`vendor` 下多项策略、入口配置与基础库在严格 `openat2` 下为可直接读取的常规文件 | 为后续真实 Android init 第二阶段、策略加载与动态链接依赖定位提供文件层依据 | 只检查文件/ELF 头与可读性；未解析或加载 SELinux 策略，未启动服务，未验证策略语义或完整 rootfs |
| 内核与受控取证 | `#69`；五分区只读挂载/卸载成功；T59 基础探针与 T60 审计均命中；受控退出触发预期 panic | 本轮在当前手机上实际执行并完成审计 | 未证明完整 Android 可启动；未写 `super`、`userdata`、`metadata`；不称自动回滚或稳定常驻 |

## 用户更新的测试约定（2026-12-20）

| 项目 | 记录 |
|---|---|
| 用户最新指示 | “我这台机子目前没有其他任何重要数据，可放心大胆的继续，且每次测试完不需要恢复boot。” |
| 对今后的含义 | 自 2026-12-20 此项明确更新起，在该测试机获授权后可继续更大胆的实验；测试完成后无需恢复 `boot`，今后可保留测试 `boot` 便于连续实验 |
| 仍然保留的边界 | 仍只写 `boot`，不把实验镜像写入其他分区；保留私有备份、SHA-256 核对与可操作的回滚路线；不将本机约定外推到其他设备，也不把一次授权视为对所有未来候选的无限授权 |
| 时间边界 | **T60 此次是在该指示之前完成的恢复与核对，不能写成 T60 后保留了测试 boot。** 更新仅指引今后的计划，不改写 T57–T60 的既成恢复记录 |

因此，T60 收尾时设备已还原到测试前基线并停在 recovery；今后的连续实验计划见[本轮推进与下一步](#本轮推进与下一步)。

## 离线实现与产物摘要

T60 在自写只读 PID 1 中新增条件宏 `T60_LIVE_ANDROID_AUDIT`，旧有检查与退出路径保持可选。内核沿用 T59 的 `#69`，无需重新构建内核；新内容在诊断 ELF 与 ramdisk。原始日志、boot、ELF、cpio 等二进制仅留私有位置，不入库也不随报告发布。

| 产物或参数 | 大小 | SHA-256 或值 | 说明 |
|---|---:|---|---|
| 复用的 Linux 内核 `Image.gz` | 11,202,845 B | `e9409886be0d99c0fbbac7b4e8b1ec23a87b28c9720986e2fcaf9a799100f8cb` | T59 `#69`，`6.12.97-gf9211ef4472f-dirty … #69 SMP PREEMPT Sun Dec 20 13:29:31 CST 2026` |
| T60 诊断 ELF | 17,464 B | `fa8c7a7813e2ed135f0abbc5b472169cf0ac7600ad50d46ca2e1755e9abc862c` | 加入 `T60_LIVE_ANDROID_AUDIT` 后的新探针 ELF；不是 Android `init` |
| T60 确定性 gzip ramdisk | 7,364 B | `f7a9cc16a87d6bc1c9c2cf4d239053928cd040423f150ed9766e6afa122bc87a` | T59 为 4,939 B；长度变化是区分新一轮启动的线索之一 |
| T60 boot v2 候选 | 11,343,872 B（5,539 × 2,048 B） | `f55d3311d0ebba31414e89140718f4e6cda49ae03efd02d16b1e8c7c355daa05` | 内核沿用，新 ramdisk 装入；仅此候选经单独授权进入真机 |

构建沿用 clang 18、LLD 与既有预处理依赖，不改变构建方法。旧三个 ELF 在相同工具链下重新编译后，SHA-256 与各自已发布/已上机版本逐字节一致，说明新增条件分支没有改动旧路径：

| 回归重建对象 | 重建后 SHA-256 | 对照 |
|---|---|---|
| T57 默认路径 | `e1f9090636e4d7a5953ef7896ef153f7e79c56c883155ac0a9c405d2a385a922` | 与原 T57 ELF 完全一致 |
| T58 取证路径 | `382c5dc98e1ef52d01c9b946903160a61a5738564074a195adffb92211bfd266` | 与已上机 T58 ELF 完全一致 |
| T59 基础能力路径 | `dad3cd1b9ad94a9a53a1d2e117cfa53c5521e7e12e69e46aa273717139670c55` | 与已上机 T59 ELF 完全一致 |

通用 [`scripts/verify-boot-ramdisk.py`](../scripts/verify-boot-ramdisk.py) 对 T60 的同内核模板与候选、gzip 内核与 ramdisk 实际核验 **11 项全部 PASS**：Android boot v2/2,048 B 页、内核与 ramdisk 载荷大小及逐字节内容、模板 ramdisk 已替换、加载地址与 cmdline/头部字段保持不变、v2 ID 摘要匹配、尾部 DTB/data 未改。完整检查定义见 [T59 离线记录](30-t59-android-foundations.md)。

## 探针设计：在自有只读 PID 1 中审计，不执行 Android 代码

T60 在既有 `T58_CAPTURE_EXIT`、`T59_ANDROID_FOUNDATIONS` 检查基础上增加 `T60_LIVE_ANDROID_AUDIT`。公共存储探针仍只读挂载五个真实逻辑分区；在读取 `system`、`vendor` 期间，由 T60 分支审计这两个当前挂载点，然后按原逻辑卸载。所有解析和检查都发生在自写静态诊断程序内，不是 Android 程序输出的自述。

| 机制 | T60 做法 | 结果字段与严格语义 |
|---|---|---|
| 不越界、不跟符号链接 | 以 `openat2` 相对已打开的挂载根打开目标，`RESOLVE_BENEATH`、`RESOLVE_NO_SYMLINKS`、`RESOLVE_NO_XDEV`，并配合 `O_RDONLY`、`O_CLOEXEC`、`O_NONBLOCK` | 仅在成功打开且 `statx` 确认是常规文件时计为可直接读取；**不修改文件，不跨挂载逃逸，不跟随符号链接** |
| ELF 入口 | 读取当前 `system/bin/init` 的文件头、程序头与动态段 | 记录大小、ELF 类别、类型、机器、程序头数量、`PT_LOAD`、解释器类别/长度、动态信息与结构一致性；不映射执行，不保存或发布该 ELF |
| 属性字段 | 只读 `system/build.prop`，仅提取两个数值属性 | `bytes=` 为读取大小，`sdk=`、`release=` 为解析出的整数；不发布完整属性文本 |
| 策略与依赖文件 | 对 `system` 的 SELinux 策略、入口、基础库与 `vendor` 的策略/配置逐项调用同一个严格常规文件检查 | `1` 表示该路径在严格条件下可直接打开为常规文件；未解析策略、未加载库 |
| 完整性 | 动态审计只有结构自洽并走完才报告 `complete=1`，随后才正常进入 `DONE`/`HOLD` | 成功退出的动态审计可作“已读到完整动态表”的证据；缺失或结构错误不能计成功 |

相关实现均已在特性分支的代码提交中：[`scripts/user-storage-init.c`](../scripts/user-storage-init.c)、[`scripts/t57-console.py`](../scripts/t57-console.py)、[`scripts/qemu-t57.py`](../scripts/qemu-t57.py)、[`scripts/verify-boot-ramdisk.py`](../scripts/verify-boot-ramdisk.py)。本报告不把源码细节写成操作教程，也不发布任何镜像或探针二进制。

## 上机前 QEMU：四组正反例、旧路径回归与缺证拒绝

QEMU 使用临时的合成 `system`/`vendor` 夹具与合成 ext4，只验证探针分支和严格日志校验器的正反例，不产生任何关于当前手机内容的结论。T60 候选四组全部 PASS：

| 用例 | 挂载与初始化 | 退出链 | 必须命中的扩展证据 | 判定 |
|---|---|---|---|---|
| `clean` | `mounted=5 init=1` | `HOLD → EXIT → 预期 PANIC` | T59 `FOUNDATIONS` + T60 `LIVE_AUDIT` | PASS |
| `metadata` | 拒绝挂载，`mounted=0 init=0` | `HOLD → EXIT → 预期 PANIC` | T59 `FOUNDATIONS` + T60 `LIVE_AUDIT` | PASS |
| `ext4` | 拒绝挂载，`mounted=0 init=0` | `HOLD → EXIT → 预期 PANIC` | T59 `FOUNDATIONS` + T60 `LIVE_AUDIT` | PASS |
| `device` | 拒绝挂载，`mounted=0 init=0` | `HOLD → EXIT → 预期 PANIC` | T59 `FOUNDATIONS` + T60 `LIVE_AUDIT` | PASS |

反向灵敏度同样通过：以新脚本回归旧 T59 候选，四组仍全部 PASS，但只要求且只出现 `FOUNDATIONS`，没有 `LIVE_AUDIT`；对旧 T59 日志默认仍然 PASS，一旦要求 T60 `LIVE_AUDIT`，校验器因缺少 `AUDIT` 证据而正确拒绝。真机结论只采用随后取得的活动控制台与当前实机数据。

## 真机授权、写入与还原

用户在 T60 前单独授权本轮只读取证，并明确其在场可手动恢复。该次授权早于“今后无需每次恢复 boot”的最新指示，因此 T60 完成后仍按当时约定进行了还原与核验。

| 阶段 | 实际操作与核对 |
|---|---|
| 写入前备份 | 重新创建本次完整私有 boot 备份，SHA-256 `70b75d62ba2b10624f5bd57f6399a5a1dcebdf2fc7b84202c2fc0e3bbaa80721`；设备端暂存候选的哈希与本轮候选 `f55d3311d0ebba31414e89140718f4e6cda49ae03efd02d16b1e8c7c355daa05` 一致 |
| 唯一写入 | 仅写 `boot` 前缀：`dd bs=2048 count=5539 conv=fsync` 返回 0、随后 `sync`；覆盖 5,539 × 2,048 = 11,343,872 B。没有格式化，没有写其他分区 |
| 写后回读 | 完整 boot 分区 SHA-256 `a74c7e44275dce4a2d96c94f29e5491493c4270331593ee2b91b0ecf31b3f7b6`；`recovery`、`vbmeta` 摘要未变 |
| 启动与重新出现 | `adb reboot` 发起于 2026-12-20 15:25:36.668（UTC+08:00）；约 2.2 秒后工具看不到设备，首次重新看到为启动后 82.3 秒，已在 recovery；此时 `/proc/uptime=10.39` s、`ro.bootreason=reboot_longkey`、`/sys/fs/pstore` 为空 |
| 观察限制 | 工具未连续观察中间复位次数；只记录恢复环境的最终可观察状态，**不推断中间复位次数、自动回滚或自动恢复** |
| 取证后恢复 | 从 PC 将本次完整私有备份重新推回 recovery 暂存区，核对哈希后以 `dd bs=4M conv=fsync` 完整写回 64 MiB，返回 0，随后核验 |
| T60 收尾状态 | `boot`、`recovery`、`vbmeta` 全分区与 `super` 头部摘要恢复为测试前基线，设备为 recovery 模式，可操作；按当时约定完成还原，并非保留测试 boot |

| T60 取证与恢复摘要 | 大小或范围 | SHA-256 |
|---|---|---|
| 私有 `expdb` 新快照 | 20,971,520 B | `8c2ddc18ebd906caa368eaae09a426beb6b5d7bade7f79ff808ce58430daca53` |
| 私有 T60 活动控制台 | 37,362 B，465 行 | `4ee71173c5a6a32e9baf59f49d26d739fd0842fc318b9bdf3244d5d75917588d` |
| 写入后完整 boot 回读 | 完整 boot 分区 | `a74c7e44275dce4a2d96c94f29e5491493c4270331593ee2b91b0ecf31b3f7b6` |
| 最终 `boot` | 全分区 | `70b75d62ba2b10624f5bd57f6399a5a1dcebdf2fc7b84202c2fc0e3bbaa80721` |
| 最终 `recovery` | 全分区 | `4d39e59f4585e7bbfc846631ccb45b5bb116a2d551744c3e89f6560f484bd551` |
| 最终 `vbmeta` | 全分区 | `0038b749ffee172a32bdb03e52804ba4507ce072cac36f9a63d5adfa7c76a606` |
| 最终 `super` 头部 | 前 274,432 B | `bc28ab1303fc64b9356268c01dd9b195c7c35e26bd14b043689d8658c6ee7786` |

原始 `expdb`、活动控制台与二进制不发布。以 `scripts/t57-console.py --capture-exit --android-foundations --live-android-audit` 校验私有控制台，实际退出码 0、**全部校验门 PASS**；下面只列脱敏时间线、标记和摘要，不粘贴原始日志。

## 真机证据：本轮内核与基础能力回归

| 证据层 | T60 实际观察 | 说明 |
|---|---|---|
| LK 新加载记录 | `kernel real kernel_sz=0x00aaf11d`；ramdisk 7,364 B | 内核长度对应 T59 的 11,202,845 B gzip；新 ramdisk 为 7,364 B，不是 T59 的 4,939 B，确认本轮实际加载新候选 |
| 内核 banner | `#69 SMP PREEMPT Sun Dec 20 13:29:31 CST 2026` | 与复用的 T59 `#69` 一致，未换成其他内核 |
| 诊断入口 | `Run /init` 0.519565 s；`T57: ENTER pid1` 0.525218 s | 执行的是自写诊断 PID 1，不是 Android `init`；后续审计仅读取 Android 文件作为数据 |
| 产生的证据类型 | `FOUNDATION` 三条均命中，并出现 `AUDIT` 项、`LIVE_AUDIT` 严格校验 PASS | 仅 T60 ELF 具备新审计分支；旧 T59 日志不能满足 T60 校验要求 |

| 真机脱敏时间线（内核启动后秒数） | 实际标记或事件 | 含义 |
|---:|---|---|
| 0.781182 | `T57: LAYOUT confirmed=5` | 布局核对完成，开始真实分区的只读检查 |
| 0.859515 | `T57: DONE mounted=5 init=1` | 五个分区挂载、读取、审计后卸载的共用阶段完成 |
| 0.860192 | `T57: FOUNDATION binderfs=1 control=1 binder=1 hwbinder=1 vndbinder=1` | T59 Binderfs 检查回归通过 |
| 0.861388 | `T57: FOUNDATION selinuxfs=1 enforce=0` | SELinuxfs 可读，初始 permissive 状态回归通过 |
| 0.862034 | `T57: FOUNDATION dm_control=1` | DM 控制节点存在，回归通过 |
| 0.862542 | `T57: HOLD pid=1` | 所有检查完成，等待留证 |
| 2.862977 | `T57: EXIT pid1 reason=diagnostic-complete after_s=2` | PID 1 按设计主动退出，距 `HOLD` 约 2.000435 s |
| 2.863750 | `Attempted to kill init! exitcode=0x00000000` panic | 受控退出触发预期 panic，用于保留活动控制台，不是新回归 |
| 2.883120 | panic 结束 | 本轮证据链闭合；看门狗是否继续复位不作推断 |

本轮实际控制台的内核启动段仍包含 T59 已验证的初始化证据：`LSM: initializing lsm=capability,selinux`、`SELinux: Initializing.`、`device-mapper: ioctl: 4.48.0-ioctl (2023-03-01) initialised`、`Key type .fscrypt registered`、`Key type fscrypt-provisioning registered`。这些只说明相应内核基础已初始化并回归，不等于加载了 Android 策略或加密了数据。

本轮的 FATAL 校验未发现新的 Oops、BUG、WARNING 或 EXT4 错误。`socinfo` 的 `-ENOENT`、`sound` 的 `no of_node`、`musb dr_mode -22`、ramoops 已初始化后的第二 probe `-22`、pstore 后端写入 `-28` 等属于既有可选基线，与 T59 同类，不计作本次回归。

## 当前手机只读审计：Android 入口 ELF

以下数值全部来自 T60 在真机上对当前挂载 `system/bin/init` 的实际读取；不是从旧官方固件、下载包或仿真夹具推断。

| ELF 审计项 | 当前实机读数 | 解释与边界 |
|---|---|---|
| 文件大小 | 2,483,928 B | `system/bin/init` 经严格 `openat2` 打开为常规文件并 `statx` 确认 |
| ELF 标识 | 64 位、little-endian | 真实文件头为 ELF64；旧的 32 位官方固件提取与实机不符，已弃用 |
| 文件类型 | `e_type=3`（ET_DYN） | 动态共享对象形式的可执行入口，不是静态 ELF；未映射执行 |
| 机器架构 | `e_machine=183`（AArch64） | 与 arm64 用户态环境一致 |
| 程序头 | `phnum=12`，`PT_LOAD=4` | 成功解析完整入口结构，`phdr_ok=1` |
| 解释器 | `interp_kind=1`，`interp_bytes=31` | 归为 bootstrap linker 族，仅记录类别与长度；不断言确切解释器路径 |
| 动态与 TLS 信息 | 动态信息存在（`dyn=1`），`tls=1` | 需要动态链接环境与 TLS 支持；未运行动态链接器 |
| 动态表完成度 | `complete=1`；`PT_DYNAMIC` 有 45 个非零条目、`DT_NEEDED=22`，无 `RPATH/RUNPATH`，`DT_NULL` 完整 | 成功读完动态表，是审计完成的直接证据，并给出后续依赖范围；未实际加载这 22 个依赖 |

## 当前手机只读审计：系统属性、策略与依赖文件

当前挂载的 `system/build.prop` 为 7,052 B。探针只解析数值属性，读得 `ro.build.version.sdk=33`、`ro.build.version.release=13`，由此确认实机为 Android 13 / SDK 33 环境；未发布属性原文，也未把其他属性当作已审计结果。

下表所有 `1` 的共同含义是：在 T60 当前挂载根上使用 `openat2` 的 `BENEATH | NO_SYMLINKS | NO_XDEV` 严格解析并确认常规文件后成功只读打开。它证明文件可直接读取与定位，不证明其内容已被解析、加载、执行或用于启动。

| 挂载分区 | 实机路径 | T60 读数 | 证据用途 |
|---|---|---:|---|
| `system` | `system/etc/selinux/plat_sepolicy.cil` | 1 | 平台 SELinux 策略源文件可直接读取，为后续策略加载研究定位；本轮未加载 |
| `system` | `system/etc/selinux/plat_file_contexts`、`plat_property_contexts`、`plat_service_contexts` | 均为 1 | 文件、属性、服务上下文配置可直接读取；未验证匹配或强制模式 |
| `system` | `system/bin/bootstrap/linker` | 1 | bootstrap linker 族的入口文件可直接读取；未执行 |
| `system` | `system/lib64/libbase.so`、`system/lib64/libselinux.so`、`system/lib64/libfs_mgr.so`、`system/lib64/libc++.so` | 均为 1 | 多个基础库可直接读取，为动态链接依赖分析提供起点；未解析符号或运行 |
| `vendor` | `vendor/etc/selinux/vendor_sepolicy.cil`、`vendor/etc/selinux/vendor_file_contexts`、`vendor/etc/selinux/vendor_property_contexts` | 均为 1 | 厂商策略及上下文文件可直接读取；未加载、未合并策略 |
| `vendor` | `vendor/etc/init/hw/init.mt6765.rc`、`vendor/build.prop` | 均为 1 | 厂商 init 配置与属性文件可直接读取；本轮未执行配置或任何 init 阶段 |

### `0` 的严格含义：路径不可直接读取，不等于文件缺失

| 真机读数 | 准确含义 | 不能写成 |
|---|---|---|
| `system/bin/linker64=0`、`system/lib64/libc.so=0` | 仅在 T60 指定的 `system` 根与严格条件（`RESOLVE_BENEATH`、`RESOLVE_NO_SYMLINKS`、`RESOLVE_NO_XDEV`）下，这两个路径不是可直接打开的常规文件 | 不能说 linker64 或 libc 缺失，更不能说 Android init 不能启动；运行时可能是符号链接、经 APEX 或其他路径提供 |
| `product`、`system_ext`、`odm` 根路径 `build.prop=0` | 三个分区仍成功只读挂载、卸载；旧探针在各自所选直接根路径未读到 `build.prop` 首字节，边界与 T58/T59 相同 | 不代表文件不存在、分区损坏或整个分区不可用 |

| 分区 | T60 只读挂载并卸载 | 本轮审计范围 |
|---|---|---|
| `system` | 成功 | 读取并解析当前实机 init、系统环境数值、平台策略/入口/基础库可读性 |
| `vendor` | 成功 | 审阅厂商策略、init 配置与属性文件可读性 |
| `product` | 成功 | 仅共用挂载/卸载与旧首字节检查，未做额外内容审计 |
| `system_ext` | 成功 | 同上 |
| `odm` | 成功 | 同上 |

以上结果是文件存在性与格式/结构层证据。它们显著缩小了下一步要解决的动态依赖和策略准备范围，但**没有证明仅凭这些文件就能启动 Android**。

## 本轮推进与下一步

| 已完成的推进 | 仍待解决 |
|---|---|
| 从 T59 的内核基础探针推进到当前实机 Android 入口和依赖文件的只读审计；确认现有系统是 Android 13 / SDK 33，入口为 2,483,928 B 的动态 ELF64 AArch64（ET_DYN、bootstrap linker 族、22 个 `DT_NEEDED`），并定位到平台/厂商策略、上下文、init 配置与多个基础库 | T60 只是只读文件/头与可读性审计：未加载或执行 Android SELinux 策略，未启动 Android `init`、zygote、UI 或厂商代码，未向 `super`、`userdata`、`metadata` 写入，也未证明可启动完整 Android；`linker64`/`libc.so` 的严格路径零值不改变这一范围 |

下一步须在新的实现与授权下推进，重点为 **rootfs namespace 组织、受控启动真实 Android `init` 的边界、bootstrap linker 与动态依赖定位**，并继续验证策略加载/强制模式与真实分区使用。按用户 2026-12-20 最新测试约定，今后获授权的后续实验可更大胆、无需每次恢复 boot，并可保留测试 boot 便于连续实验；仍只写 `boot`、保留私有备份和恢复路线。该约定是后续计划，不回溯声称 T60 留存了测试镜像，也不把 T60 审计 PASS 写成 Android 已启动。
