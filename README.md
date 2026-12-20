# dandelion-6.12

**将 Redmi 9A（`dandelion`，MediaTek MT6762G）的内核从厂商 Linux 4.19 移植到 AOSP ACK Linux 6.12。**

这是面向贡献者与交接者的开源移植工程。目标是以 ACK `android16-6.12` 为骨架按需移植 dandelion 的 vendor 驱动，尽可能推进到 Android 可启动、可交互：4.19 的 vendor `.ko` 不能直接复用于 6.12，因此要逐层补齐运行时 FDT、pwrap/PMIC、时钟、电源域、IOMMU 与存储。仓库持续记录改动、可复现实验、真机证据和未解决问题，以真机可核对的证据为准，不把驱动绑定或离线通过等同于 Android 已启动。参见[移植计划](docs/00-plan.md)。

简体中文（主文档） · [English](#english)

## 当前状态

> **T61d 真机里程碑（2026-12-20）：真实 Android 13 动态 toybox 已加载并正常退出 0。** 在 `#69` 内核上，自写只读 PID 1 建立五个规范只读根，经只读 bind 暴露当前实机 exploded runtime APEX，再由子进程执行真实 `/system/bin/toybox true`。运行时 linker 被实际调用并仅报告缺少生成的 linkerconfig、随后回退；父进程实测 **`T61: WAIT pid=114 exited=1 code=0 signal=0`**（正常退出、成功码 0）。详见 **[T61d 真实动态 toybox 报告](docs/34-real-dynamic-toybox.md)**。
>
> **严格边界：这是真实动态用户态程序里程碑，不是完整 Android 启动。** 未运行 Android `init`、zygote、UI、服务或 SELinux 策略，未加载策略/验证 enforce，未做 AVB/dm-verity 验证，未写 `super`、`userdata`、`metadata` 或其他真实分区。`toybox true` 无应用输出；设备按约定保留 T61d 测试 `boot`、未恢复。

| 项目 | 现状（2026-12-20） |
|---|---|
| 最新真机进展 | **T61d：真实动态链接 toybox 经 Android runtime linker 完成执行并正常退出 0**；T61b 已真机发现实际 exploded APEX 布局，T61c 越过 exec 但 SIGABRT，T61d 最终组合成功且仅一条 linkerconfig 警告 |
| 真机内核 | ACK `android16-6.12`，`6.12.97-gf9211ef4472f-dirty`；T59/T60/T61 及 T61b/c/d 均沿用 `#69`，T56/T58 为 `#68`；T61b/c/d 只更新诊断 ELF/ramdisk/boot |
| 设备状态 | 最终保留 T61d 测试 `boot`：整分区回读 `d99bf25a2d2832b73bd26b883594d376b540b90f199e3ef4d962253f0f79eea0`；`recovery`、`vbmeta` 保持原基线、未恢复。保留 boot 不等于能启动 Android，也不是自动恢复证据 |
| 下一步 | 先理解/完善 linkerconfig 生成与回退边界，再向真实 Android `init`、属性/服务、SELinux 策略加载、显示等分阶段推进；T62 仍仅离线编译链接，未点亮。后续真机操作仍以用户指示与授权为准 |
| 并行离线进展 | T62 MT6765 显示基础对象/模块编译链接与补丁已入库，未进运行内核、未刷写、未点亮。T61b 的早期“仅离线”报告保留为[历史记录](docs/33-offline-t61b-and-t62-display-foundation.md)，已被真机 T61b/c/d 更新 |

> **测试约定与真机窗口：** 用户此前明确表示“我这台机子目前没有其他任何重要数据，可放心大胆的继续，且每次测试完不需要恢复boot”；仍只改 `boot`、保留私有备份/摘要与回滚路线，不外推其他设备。用户之后曾因另一台手机排查要求完全不要碰 ADB；**其后用户说“好了”，恢复真机操作，T61b、T61c、T61d 依次经真机验证并连续保留测试 boot**。T61d 是最终证据；本次文档发布本身没有运行 ADB。T62 仍只有离线结果，不得写成已上机或已点亮。

### 已验证能力与未完成项

下表按层面列出实际证据边界；某一层的驱动绑定不等于整机 Android 功能可用。

| 层面 | 已验证（离线或真机） | 尚待完成 / 未证实 |
|---|---|---|
| 内核与用户态入口 | T45：全部 initcall 完成，initramfs 解包，静态 ELF 在 EL0 执行 `svc` 系统调用并退出。 | 厂商 Android first-stage `init`、zygote、SurfaceFlinger/UI 和 Android framework 均未运行。 |
| 平台驱动 | pwrap 与 PMIC regulator（T50b/T51）、SWIOTLB 与 eMMC（T52）、四个时钟提供者（T54）、SCPSYS 与 SMI/LARB/M4U（T56）。 | 显示仍无可用 DRM/背光控制；T56 运行时关断显示域与用户观察到的“黑屏但背光仍亮”之间只是合理假设，未经显示测量证实。 |
| Android 存储 | T57/T58 共用检查代码；T58 在真机只读读取五个真实 ext4 分区，T59、T60 与 T61 既有检查复验成功；T61 另将五个分区经独立只读 loop 同时挂入 `/newroot` 规范目录。T57/T58 两组四类 QEMU 回归均通过。 | 尚未用这些分区完成完整根文件系统或 Android 启动；AVB 哈希树验证、dm-verity 实际映射、FBE 加密与 Android 策略下的强制访问控制未证实。T57 常驻模式与 35 秒存活仍无直接真机证据。 |
| Android 所需内核基础能力 | T59：新 `#69` 在真机执行。binderfs 挂载后 `statx` 确认 `binder-control`、`binder`、`hwbinder`、`vndbinder` 四个节点；selinuxfs 的 `enforce` 读到 `0`，与 LSM 初始化日志共同确认初始 permissive；Device Mapper ioctl 已初始化，`/dev/mapper/control` 存在。启动日志另报告 `.fscrypt` 与 `fscrypt-provisioning` 密钥类型注册。T60 真机回归仍命中全部三条基础探针。 | 仅内核能力探针：未运行 Android `init`、zygote、UI 或 Binder 服务；未加载 Android SELinux 策略、未验证 enforce；未发 DM ioctl、未创建映射或验证 dm-verity/AVB；`dm_verity_init` 只有离线链接符号证据；未做 FBE 加密、fs-verity 文件验证或外置存储写入。 |
| 当前手机 Android 入口 | T60 只读审计实机挂载的 `system`、`vendor`：入口是 2,483,928 B 的动态 ELF64 AArch64（ET_DYN、bootstrap linker 族），动态表完整、22 个 `DT_NEEDED`、无 `RPATH/RUNPATH`；属性仅解析两个数值字段即得 Android 13 / SDK 33；平台/厂商策略与上下文、厂商 `init` 配置、bootstrap linker 与多个基础库可直接读取。T61 真机复现同值。 | 仅文件、ELF 头/动态表与可读性审计，未解析或加载策略、未验证 enforce、未加载依赖库或运行动态链接器、未启动真实 Android `init`/zygote；严格路径下 `linker64`、`libc.so` 的 `0` 不表示缺失或不可启动，完整 rootfs namespace 与启动仍待解决。 |
| **T61d 真实动态用户态（最新真机里程碑）** | T61b 真机发现实际是 exploded APEX；T61c 只读 bind runtime 后越过 exec 但被 SIGABRT 终止；T61d 最终组合捕获 kmsg stdout/stderr 并准备 proc/sysfs/devtmpfs 诊断环境，无 `EXEC ret`，真实 Android runtime linker 仅警告缺生成 linkerconfig 后回退，父进程 `WAIT pid=114 exited=1 code=0 signal=0`，**动态 toybox 正常退出成功码0**；清理全0后受控退出，无新 Oops/BUG/EXT4 错误 | 证明当前实机 Android 13 的真实动态程序能由 runtime linker 加载并完成执行；不是 Android 已启动：未运行真实 Android `init`、zygote、UI、服务或 SELinux 策略，未加载策略/验证 enforce，未做 AVB/dm-verity，未写真实分区。T61c 同时差异不止一项且未捕获 stderr，不唯一归因其 SIGABRT；保留 T61d boot，后续 linkerconfig、init/服务/策略/显示仍待解决 |
| T62 显示基础（仅离线） | 选择性回移 MT6765 MMSYS/MUTEX/时钟子平台/D-PHY 基础；五个对象、三个模块与增量 `vmlinux` 链接离线成功，代理报告 0 errors/0 warnings/modpost clean，根代理核实产物符号，补丁与脱敏笔记入库。 | **仅编译链接**：未进当前真机 `#69` 运行内核、未刷写；所有路由、复位、时钟、D-PHY、DSI、面板、背光及 suspend 行为均未硬件验证；不等于点亮或 Android UI 进展。 |
| T61 早期规范根实验（历史阶段） | 五个独立 loop0..4 经只读/几何校验后同时挂载成功，`/newroot` 层次五挂载点齐全；子进程 PID 115 `CHROOT ret=0`、父进程等待；反向卸载 tmpfs 与五分区全部 `ret=0`。 | **当时仅部分成功，现为历史**：预期 runtime APEX `apex_open err=-2`、toybox `EXEC ret=-2`/退出127，动态加载未完成；如实保留见 [T61 报告](docs/32-t61-canonical-root.md)。其后 T61b 已真机验证布局，T61c/d 推进到 T61d 正常退出0，不能把旧阶段写成成功退出或 Android 启动。 |

## 硬件与版本基线

| 项目 | 基线 |
|---|---|
| 设备 | Redmi 9A（`dandelion`），MediaTek MT6762G，arm64；真机结果仅来自维护者这台特定的已解锁测试机 |
| 内核 | 厂商 Linux 4.19 → AOSP ACK `android16-6.12`；最新真机内核仍 `6.12.97-gf9211ef4472f-dirty`、构建 `#69`（T59 起的同一内核；T56/T58 为 `#68`）。T61b/c/d 只更换诊断 ELF/ramdisk/boot，内核载荷与 DTB 未改 |
| 用户态探针 | `scripts/user-storage-init.c` 编译为静态 AArch64 ELF，装入自写最小 initramfs；诊断 PID 1 不是 Android `init`，工具链为 Ubuntu clang/LLD 18.1.3；T60 条件宏增加只读审计，T61 新增默认关闭的 `T61_CANONICAL_ROOT` 才编入规范根与受控 chroot 探针；T61_ROOT_DISCOVERY、T61_EXPLODED_APEX、T61_EXEC_DIAGNOSTICS 在真机迭代中分别增加发现、exploded runtime 只读 bind、以及 stdout/stderr 捕获与诊断伪文件系统准备。真机诊断 PID 1 仍是自写静态程序，不是 Android `init` |
| 当前审计对象 | T60/T61 只以当前手机实际挂载的系统为准；用户纠正“当前系统并不是原厂，请以当前系统为准”，旧官方固件提取与实机不符，已舍弃为结论依据 |
| 存储布局 | 非 A/B；只使用 slot 0 的 4.5 GiB `super`，主备元数据一致，五个目标分区均为单段 ext4；slot 1 内容不同，探针不使用 |

## T61b → T61c → T61d：真实 Android 13 动态 toybox 真机正常退出

**这是真机动态用户态里程碑，不是完整 Android 启动。** 用户恢复 ADB（“好了”）后，T61b/c/d 依次在真机运行并保留测试 boot。最终 T61d 让真实动态链接 `/system/bin/toybox true` 在 ACK 6.12 上由 Android runtime linker 加载，完成执行并正常退出成功码 0；运行时 linker 只警告缺少生成的 linkerconfig 并回退。完整时间线、读数、对照表、清理与归因边界见 **[T61d 真实动态 toybox 报告](docs/34-real-dynamic-toybox.md)**；[docs/33 离线报告](docs/33-offline-t61b-and-t62-display-foundation.md) 已标历史，只描述其后被真机验证前的状态。

| 真机轮次 | 实际发现、执行与结果 | 诚实判定 |
|---|---|---|
| **T61b 发现** | 重启 16:18:42.514+08，boot `13ee464d…` 保留；`/system/apex` 的 26 项全部无 `.apex` 后缀，`match=none total=26 shown=26`，实际是 exploded APEX 目录；`linker64`/`libc.so` 等链接指向 `/apex/com.android.runtime/...`，`toybox` 501,744 B、`init` 2,483,928 B、`bootstrap/linker64` 1,831,744 B 等可读；symlink 在严格探测下返回 `-ELOOP(-40)` | 离线发现候选已在真机验证并解释真实布局；runtime 未挂，toybox exec 仍 ENOENT/退出127，不是动态成功 |
| **T61c 越过 exec** | 重启 16:25:53.485+08，boot `7de590b6…` 保留；真实 exploded runtime 顶层含 `bin/linker64`（1,831,112 B）、`lib64/bionic/libc.so` 1,386,440 B、`apex_manifest.pb` 49 B；无 `apex_payload.img`；只读 bind 成功 `STAGE t61_apex mounted=1 source=exploded_bind ro=1 mounts=5`；`CHROOT pid=113 ret=0`、`EXEC name=toybox pid=113` 后无 `EXEC ret` | **exec 已替换成功，但 `WAIT pid=113 exited=0 code=0 signal=6`：SIGABRT 异常终止，非正常退出。** 未捕获 stderr，原因未定位，不写成功 |
| **T61d 正常退出 0** | 重启 16:32:50.094+08，最终保留 boot `95866aa5…`；新增 `dup3(kmsg→fd1/fd2)`、proc/sys/devtmpfs 诊断均成功、仍只读 bind runtime；`DUP kmsg=3 fd1=1 fd2=2`、`CHROOT pid=114 ret=0`、`EXEC name=toybox pid=114`、无 `EXEC ret`；捕获 linker 警告缺 `/linkerconfig/ld.config.txt` 并回退；最终 **`WAIT pid=114 exited=1 code=0 signal=0`** | **真实动态 toybox 正常退出成功码0。** `exited=1` 表示正常退出，`code=0` 成功、`signal=0` 未被信号杀死；与 T61c 的 signal6 明确区分。只捕获这一条 linker warning，无应用输出 |

| T61b/c/d 产物摘要 | ELF 大小与 SHA-256 | gzip ramdisk 大小与 SHA-256 | boot 大小与 SHA-256 |
|---|---|---|---|
| T61b | 34,848 B；`418d9e7d74c4021642d0189f65d23adc27d591b185cff641cadd7f0124a07941` | 14,242 B；`060463c76c3514ae1ee07dc6639ea2ebda7cc2a4b936d8eeb43526d38de3c550` | 11,350,016 B；`13ee464d56178ac2b7e7d182269ea3dab9e8da15995649eab246dbd85db8d8cd` |
| T61c | 39,432 B；`07d951baaab47a3529f2df2160ce6ae7e29499df1ab2232f62067bbc500b4ca8` | 15,366 B；`0f18a27bd65e62fb15cd96843ebdf1e744cef7a5f25d69673b95b77f1834356e` | 11,352,064 B；`7de590b67da2880c45f55af36712446a01d1a3e017171585e74ed4a61c1bc805` |
| T61d | 41,544 B；`c593b2c19c7f47b5bfe461689e010f4a55baae12f9b5541795c3d5ebb67daf13` | 16,088 B；`4ba75f946c5bc469af0e845bfadb8e3ea9666f21c1282106cb4b1eee358aff9e` | 11,352,064 B；`95866aa5020eeb842d999d36fc14c4d35ed820c97fa3ae69bcb0283f72957af8` |

**T61d 证据与归因边界**：T61d 完整回读预测/实际 `d99bf25a2d2832b73bd26b883594d376b540b90f199e3ef4d962253f0f79eea0`，T61b/c 回读分别 `b65c8664…`、`f07bbcd8…`；内核始终同一份 `#69` gzip（11,202,845 B），T61d `verify-boot-ramdisk` 11 项 PASS。清理 `apex`、`apex_tmpfs`、诊断 dev/sys/proc 与五分区全 `ret=0`；`HOLD` 后 3.009 s 主动退出触发预期 panic，无新 Oops/BUG/EXT4 error。T61d 同时增加 stderr 捕获与三个诊断伪文件系统，不能把 T61c 的 SIGABRT 唯一归因或声称单独隔离某修复；最终组合事实是正常退出 0。T62 仍只是离线显示基础编译/链接，未刷写、未点亮，详见 [离线历史报告](docs/33-offline-t61b-and-t62-display-foundation.md) 的 T62 部分。

**下一步**：linkerconfig 的生成/回退边界、真实 Android `init`、属性与服务、SELinux 策略加载/强制模式、显示仍待推进；T61d 未运行 Android `init`、zygote、UI、服务或策略，未做 AVB/dm-verity，未写 `super`/`userdata`/`metadata` 或其他真实分区。保留测试 boot 不等于完整 Android 可启动。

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
| T61b（真机已验证） | 用户恢复操作后，受限发现候选在真机确认 `/system/apex` 是 26 项无 `.apex` 后缀的 exploded 目录，实际链接指向 `/apex/com.android.runtime/...`；toybox 仍 ENOENT/退出127，runtime 未挂。 | [T61d 报告含 T61b/c/d 对照](docs/34-real-dynamic-toybox.md) · [历史离线记录](docs/33-offline-t61b-and-t62-display-foundation.md) |
| T61c（真机越过 exec） | `T61_EXPLODED_APEX` 只读 bind 真实 runtime 成功，子进程越过 exec，但 `WAIT pid=113 exited=0 code=0 signal=6` 被 SIGABRT 终止，非正常退出，原因未定位。 | [T61d 报告](docs/34-real-dynamic-toybox.md) |
| **T61d（最新真机里程碑）** | `T61_EXEC_DIAGNOSTICS` 加上 stderr 捕获与诊断伪文件系统后，真实动态 toybox 经 runtime linker 加载并正常退出 0，仅 linkerconfig 警告；清理完成。**不是 Android 已启动。** | [T61d 真实动态 toybox 报告](docs/34-real-dynamic-toybox.md) |
| T62（仅离线） | 选择性回移 MT6765 显示基础补丁并适配 ACK 6.12；五个对象、三个模块与增量 `vmlinux` 链接离线成功，未进真机内核、未刷写、未点亮。 | [T61b/T62 历史离线报告（T62 仍适用）](docs/33-offline-t61b-and-t62-display-foundation.md) |

## 工具与复现

- **[`scripts/user-storage-init.c`](scripts/user-storage-init.c)**：静态诊断 PID 1，复核板型、容量、元数据与 ext4 超级块，为五个分区建立只读、限长、自动释放的 loop 映射，读取限定文件后卸载。默认仍为 T57 常驻路径；`T58_CAPTURE_EXIT` 独立控制留证退出，`T59_ANDROID_FOUNDATIONS` 增加伪文件系统基础探针；再加 `T60_LIVE_ANDROID_AUDIT` 才对当前挂载的 `system`、`vendor` 做严格 `openat2` 只读 ELF/属性/文件可读性审计。`T61_CANONICAL_ROOT` 默认关闭，启用时才编入五个独立只读 loop 的 `/newroot` 挂载、预期 runtime APEX 检查、受控 chroot 子进程与反向清理；`T61_ROOT_DISCOVERY` 须与它同开，才增加受限目录/链接/严格常规文件发现；`T61_EXPLODED_APEX` 增加对真实 exploded runtime 目录的只读 bind；`T61_EXEC_DIAGNOSTICS` 增加子进程 kmsg stdout/stderr 捕获及 proc/sysfs/devtmpfs 诊断挂载。三个增强宏均已在 T61b/c/d 真机验证，不改变旧候选哈希。
- **[`scripts/t57_layout.py`](scripts/t57_layout.py)**：核验 `super` 的 LP 10.0 布局、校验和、分区名、只读属性与边界；实机快照通过，15 个异常输入被拒绝。
- **[`scripts/t57-console.py`](scripts/t57-console.py)**：从 `expdb` 只读提取 6.12 活动控制台。`--capture-exit` 严格检查挂载/卸载、ELF、退出标记与唯一预期 panic；`--android-foundations` 追加三条 T59 成功标记；T60 再加 `--live-android-audit`，要求 `AUDIT` 与 `complete=1` 等扩展证据，缺证时拒绝。T61 的 `STAGE t61_*` 使用 `T57:` 前缀，子进程行使用 `T61:`；旧解析器只打印 T57 前缀，完整原始控制台同时保留原生 T61 行，不能把旧显示范围当作全部证据。
- **[`scripts/qemu-t57.py`](scripts/qemu-t57.py)**：使用临时 QEMU 镜像、合成 ext4 与合成 `system`/`vendor` 夹具，不触碰真机。T57 默认驻留、T58 取证、T59 `--android-foundations` 与 T60 `--capture-exit --android-foundations --live-android-audit` 各四组均通过；T60 的 `clean` 正常完成、三类拒绝组零挂载并仍有界退出。T61 叠加四组及旧 T58/T59/T60 各四组也 PASS；T61 合成 `clean` 预期只挂 `system` 并在缺真实挂载点/APEX/toybox 时按阶段失败、clone/chroot 与清理走到后预期 panic，离线 PASS 不冒充真机五挂载或动态加载。T61b 候选官方四组与旧回归也 PASS；其未跟踪私有增强夹具仅离线验证真实五挂载点布局、版本化 stored APEX ZIP 回退、合成 loop5 挂载与清理，夹具数据不代表当前手机。QEMU 夹具只测探针与校验器，不代表当前手机数据。
- **[`scripts/verify-boot-ramdisk.py`](scripts/verify-boot-ramdisk.py)**：通用 boot v2 候选验证器，对同内核中间模板、候选与 gzip 载荷核对内核、ramdisk、加载地址、命令行、v2 ID 与尾部；T59、T60、T61、T61b 候选与最终 T61d 均实际 11 项全部 PASS；T61b 离线核验的候选其后已在真机运行。T61 内核仍是同一份 `#69` gzip，T61 ramdisk 11,331 B、T61b 14,242 B、T61c 15,366 B、T61d 16,088 B；内核载荷与 DTB 始终未改。

按 [T59 离线设计与真机结果](docs/30-t59-android-foundations.md) 在本地准备私有构建产物后，可离线复现新增基础能力探针：

```sh
python3 -B scripts/qemu-t57.py --capture-exit --android-foundations out/boot-t59-android-foundations.img out/t57-lp-head.bin
```

更多入口见 [`scripts/`](scripts)、[`patches/`](patches) 与 [`kernel/`](kernel)；T31–T45 的构建与真机取证方法见[早期技术报告](docs/17-bringup-report.md)。原始日志、私有快照与二进制不入库，保留在本地被 [`.gitignore`](.gitignore) 忽略的 `out/`。

## 安全边界

**本项目不是通用刷机教程，不提供通用刷机命令，也不构成新的真机测试授权。** 所有真机结果仅来自维护者这台特定的已解锁测试机；其他设备不要照搬。

- 任何写机前先读 **[刷写安全记录](docs/15-flash-safety.md)**。绝不要把实验内核刷入 `recovery`；仍只改 `boot`，没有私有备份、摘要核对和可操作的现场恢复方案，不要写任何分区。
- 2026-12-20 用户更新约定前，每次真机测试都需单独、明确的授权并由用户在场配合手动恢复；历史授权只覆盖当次的特定 `boot` 候选。**最新约定是：在这台测试机上获授权后可更大胆实验，测试完无需恢复 `boot`，保留测试 `boot` 便于连续实验。** 该约定仍以只写 `boot`、保留私有备份与哈希/回滚路线为前提，不外推其他设备；T61 及后续 T61b/c/d 连续真机轮次均按此约定保留测试镜像。
- 看门狗可能在 panic 后反复启动仍留在 `boot` 中的候选，本项目没有自动回滚或稳定自动恢复保证。T58、T59 与更新约定前的 T60 均已完成还原与核验；T61 及 T61b/c/d 按新约定保留测试 boot，**最终保留的是 T61d 测试镜像，不是自动恢复，也不是 Android 已启动或完整 rootfs 稳定运行**。主动受控退出的 panic 仍不是自动回滚证据。
- **真机窗口曾暂停，其后已恢复：** 用户此前因另一台手机排查要求完全不要碰 ADB；后来用户说“好了”，恢复操作，T61b/c/d 据此完成真机验证。本次文档发布没有运行 ADB；T62 仍只有离线编译/链接证据，未刷写、未点亮，不能把后续真机窗口写成 T62 已上机。

## 文档地图与贡献

| 主题 | 入口 |
|---|---|
| 最新真机结果 | **[T61d 真实动态 toybox 正常退出 0](docs/34-real-dynamic-toybox.md)** · [T61 早期规范根真机部分成功](docs/32-t61-canonical-root.md) · [T60 当前手机只读审计](docs/31-t60-live-android-audit.md) · [T59 离线设计与真机结果](docs/30-t59-android-foundations.md) · [T58 真机结果](docs/29-t58-hardware-result.md) |
| 历史离线报告（T62 仍适用） | [T61b/T62 离线阶段记录](docs/33-offline-t61b-and-t62-display-foundation.md)（T61b 部分已被真机更新；T62 仍仅离线） · [T62 回移补丁](patches/tc62-display-foundation.patch) · [配置片段](patches/tc62-display-foundation.config) · [构建与边界笔记](patches/tc62-display-foundation.notes.md) |
| 驱动 bring-up（T46–T56） | [T56 真机结果](docs/26-t56-hardware-result.md) · [T55 真机结果](docs/24-t55-hardware-result.md) · [T54 真机结果](docs/22-t54-hardware-result.md) · [T52 真机结果](docs/21-t52-hardware-result.md) · [T46–T52 总记录](docs/18-runtime-fdt-t47.md) |
| 离线设计、候选与交接 | [T56 候选](docs/25-t56-scpsys-infracfg-candidate.md) · [T55 候选](docs/23-t55-scpsys-probe-candidate.md) · [T52–T54 离线日志](docs/19-offline-progress.md) · [测试顺序与交接](docs/20-offline-handoff.md) |
| 早期内核与 EL0 | [T31–T45 双语技术报告](docs/17-bringup-report.md) · [原始实验编年](docs/16-t32-ladder-fdt-fix.md) · [T45 自检程序](scripts/user-selftest-init.c) · [早期 QEMU 回归](scripts/qemu-t39.py) |
| 安全、历史与全部档案 | [刷写安全记录](docs/15-flash-safety.md) · [早期状态](docs/11-current-status.md) · [后续更正](docs/14-round7-observation-solved.md) · [`docs/` 全部文档](docs) |
| 参与贡献与接手 | [贡献指南 CONTRIBUTING.md](CONTRIBUTING.md)（流程与证据规范；其中较早的状态段落以本页和 docs/34 为准） · [测试/回滚交接单](docs/20-offline-handoff.md) |

较早的阶段文档保留原文与时效声明，不覆盖历史结论；当前状态以本页和最新真机报告为准。欢迎补充可复现的驱动修复、失败证据和交接文档，请遵循[贡献指南](CONTRIBUTING.md)的证据与双语规范。

## 许可

文档与脚本：MIT。移植自 vendor 树的驱动代码及内核补丁遵循其原始 GPL-2.0（`patches/bringup_ladder.c` 已带 SPDX 标记）。第三方参考材料不属于本仓库，需按其各自许可获取。

---

## English

**Porting the Redmi 9A (`dandelion`, MediaTek MT6762G) kernel from vendor Linux 4.19 to AOSP ACK Linux 6.12.**

This repository is a reproducible engineering record of kernel and driver work, hardware evidence, negative results, and handoff notes. The goal is to use ACK `android16-6.12` as the kernel skeleton, port dandelion's vendor drivers as needed, and push bring-up as far as a bootable, usable Android. Vendor 4.19 `.ko` modules cannot be reused directly on 6.12, so the port rebuilds the required pieces layer by layer; driver binding or an offline pass is not treated as proof that Android boots. See the [initial port plan](docs/00-plan.md).

### Current status

**T61d hardware milestone on 2026-12-20: a real Android 13 dynamically linked toybox binary loaded and exited normally with status 0.** On the ACK Linux 6.12 `#69` kernel, our own read-only diagnostic PID 1 built the five canonical read-only roots, exposed the live phone's exploded runtime APEX through a read-only bind, and executed real `/system/bin/toybox true` in a child. The Android runtime linker actually ran and emitted only a warning that generated linker configuration was missing, then fell back. The parent recorded **`T61: WAIT pid=114 exited=1 code=0 signal=0`**: normal exit, success code 0, no terminating signal. See the **[T61d real dynamic toybox report](docs/34-real-dynamic-toybox.md)**.

**This is a real dynamic-userspace milestone, not a full Android boot.** Android `init`, zygote, the UI, Android services, and SELinux policy execution did not run; no policy was loaded or enforcing mode verified, no AVB/dm-verity validation was performed, and nothing was written to `super`, `userdata`, `metadata`, or other real partitions. `toybox true` had no application output. The device retains the T61d test `boot` under the user's convention.

**T61b → T61c → T61d history:** the earlier T61b offline candidate was subsequently verified on hardware after the user reopened access. T61b showed the system uses an exploded APEX directory (`26` entries without `.apex`, `match=none`), with runtime symlinks and readable toybox/init/linker files; toybox still failed with ENOENT because runtime was not mounted. T61c added read-only bind mounting of the exploded runtime and passed `exec`, but the child was killed by SIGABRT (`exited=0 … signal=6`), not a normal exit. T61d added stderr/stdout capture plus proc/sysfs/devtmpfs diagnostics and achieved normal exit 0. These are not single-variable attribution experiments: T61d changed more than one condition and T61c did not capture stderr, so the SIGABRT cause is not uniquely assigned. **T62 remains compile/link-only**, not flashed or lit; earlier "T61b never hardware-tested" statements are historical only.

| Area | Verified or proven | Pending or unproven |
|---|---|---|
| Kernel and EL0 | T45 completed all initcalls, unpacked initramfs, executed a static ELF in EL0, issued `svc` syscalls, and exited. | Vendor first-stage Android `init`, zygote, SurfaceFlinger/UI, and the Android framework. |
| Platform drivers | pwrap and PMIC regulators (T50b/T51), SWIOTLB and eMMC enumeration (T52), four clock providers (T54), SCPSYS and SMI/LARB/M4U (T56). | Working display/DRM and backlight control. The possible link between display-domain power-off and the observed black screen with backlight on remains unproven. |
| Android storage | T58 read five real ext4 partitions read-only on hardware; T59, T60, and T61's existing checks revalidated them; T61 additionally mounted all five together through independent read-only loops into the canonical `/newroot` hierarchy. Two sets of four QEMU cases passed for T57/T58. | Full root-filesystem or Android boot, actual AVB hash-tree verification or dm-verity mappings, FBE encryption, and enforcing access control under an Android policy. T57 resident mode and its 35-second heartbeat remain unproven on hardware. |
| Android kernel foundations | T59 booted `#69` on hardware. A mounted binderfs exposed `binder-control`, `binder`, `hwbinder`, and `vndbinder` to `statx`; the `enforce` byte read from selinuxfs was `0`, matching the LSM initialization log; Device Mapper ioctl 4.48.0 initialized and `/dev/mapper/control` existed. Boot logs also reported `.fscrypt` and `fscrypt-provisioning` key types registered. T60 revalidated all three probes on hardware. | This is a kernel probe only: no Android Binder service, policy load or enforcement, DM ioctl/mapping, or verified dm-verity/AVB. The `dm_verity_init` symbol is offline evidence only; FBE encryption, fs-verity file verification, and writes to external storage were not tested. |
| Live Android entry | T60 read the currently mounted `system`/`vendor` only. `system/bin/init` is a 2,483,928-byte dynamic ELF64 AArch64 `ET_DYN` with a bootstrap-linker-family interpreter, a complete dynamic table, 22 `DT_NEEDED` entries, and no `RPATH/RUNPATH`. Two numeric properties identify Android 13 / SDK 33. Policies and contexts, `init.mt6765.rc`, the bootstrap linker, and several foundational libraries were directly readable. T61 reproduced the same values. | File/header/readability evidence only: no policy parsing/loading or enforcement, no library loading or dynamic-linker execution, and no real Android `init`/zygote launch. A `0` for `linker64` or `libc.so` means only that the strict path was not a directly readable regular file; it does not mean missing or unbootable. Rootfs namespace and boot remain open. |
| **T61d real dynamic userspace (latest hardware milestone)** | T61b hardware discovery showed exploded APEX with 26 non-`.apex` entries and runtime symlinks; T61c bound exploded runtime read-only and passed exec but was killed by SIGABRT; T61d's final combination captured stderr, prepared proc/sysfs/devtmpfs diagnostics, invoked the real Android linker, received only the missing-generated-linkerconfig warning with fallback, and recorded `WAIT pid=114 exited=1 code=0 signal=0`. Cleanup returned 0; no new Oops/BUG/EXT4 error. | Proves a real dynamic Android 13 binary loads through its runtime linker and completes on this phone. **Not an Android boot:** no real Android `init`, zygote, UI, services or SELinux policy, no enforcement/AVB/dm-verity validation, no writes to real partitions. T61c's SIGABRT is not attributed to one isolated change. Linkerconfig preparation, init/services/policy/display remain open. |
| T62 display foundation (offline only) | Selective MT6765 MMSYS/MUTEX/clock-child/D-PHY backport compiled and linked offline; five objects, three modules and incremental `vmlinux` relink, with agent-reported zero errors/warnings and lead verification of artifacts/symbols. | Compile/link evidence only: not in the running `#69` kernel or flashed; routing, resets, clocks, D-PHY, DSI, panel, backlight, and suspend are unverified. Not display lighting. |
| T61 early canonical root (historical stage) | Five independent read-only loops mounted together, a child entered with `chroot`, parent waited, and cleanup succeeded. | **Only partial success at that time:** runtime APEX open failed and toybox returned `-2`/127, so dynamic loading was unproven. Preserved as history in the [T61 report](docs/32-t61-canonical-root.md); later T61b/c/d reached normal exit 0. Not an Android boot. |

**Latest testing convention (2026-12-20):** The user explicitly stated that this device currently holds no other important data, that bolder experiments may continue, and that each test no longer needs to restore `boot`; future runs retain the test boot for continuous experiments. Future work still writes only `boot` and retains private backups, hash checks, and a rollback route. T60 was restored before this update. **T61 was the first run executed under the no-restore convention, and T61b/c/d continued to retain the test boot; the final device state is the T61d candidate with full-partition readback SHA-256 `d99bf25a2d2832b73bd26b883594d376b540b90f199e3ef4d962253f0f79eea0`.** This is intentional retention, not automatic recovery, proof of stability, or an Android boot. The user had temporarily paused ADB while another phone was under troubleshooting; **the user later said it was OK to resume, and T61b/c/d then ran on hardware.** This publication itself did not invoke ADB. T62 remains offline compile/link-only, not flashed or lit.

Baseline: Redmi 9A (`dandelion`, MT6762G, arm64), vendor Linux 4.19 to AOSP ACK `android16-6.12`; the latest hardware kernel is `6.12.97-gf9211ef4472f-dirty`, T59/T60/T61 build `#69` (T56/T58 used `#68`). The device is non-A/B; the probe uses only slot 0 on a 4.5 GiB `super`. The diagnostic userspace is a custom static AArch64 ELF and minimal initramfs, not Android `init`.

### T61b → T61c → T61d hardware progression (supersedes earlier offline status)

- **T61b on hardware:** after access resumed, the bounded discovery candidate ran read-only on the actual phone. `/system/apex` contained 26 entries, all without `.apex` suffix (`match=none total=26 shown=26`), showing an **exploded APEX** layout rather than compressed APEX files. Runtime paths such as `/system/bin/linker64` and `libc.so` resolved as symlinks into `/apex/com.android.runtime/…`; bootstrap linker, libbase, libc++, toybox (501,744 bytes), init (2,483,928 bytes) and other entries were readable regular files. Strict probes on those symlinks returned `-ELOOP(-40)`, not proof of absence. Runtime was not mounted yet, so toybox still returned ENOENT/exit127. Earlier offline report [docs/33](docs/33-offline-t61b-and-t62-display-foundation.md) is retained as a historical snapshot.
- **T61c on hardware:** commit `2d26809…` added `T61_EXPLODED_APEX`. The real `/system/apex/com.android.runtime` exploded directory exposed `bin/linker64` (1,831,112 bytes), `bin/linker` (1,309,680), `lib64/bionic/libc.so` (1,386,440), `apex_manifest.pb` (49), while `apex_payload.img` and `apex_info.pb` were absent. A **read-only bind** into `/newroot/apex/com.android.runtime` succeeded (`source=exploded_bind ro=1 mounts=5`). The child logged `CHROOT pid=113 ret=0`, `EXEC name=toybox pid=113`, and no `EXEC ret`, proving exec replacement; however `WAIT pid=113 exited=0 code=0 signal=6` means it was terminated by **SIGABRT**, not a normal exit. Stderr was not captured, so the abort cause was not localized.
- **T61d on hardware — final normal exit:** commit `b9d5e31…` added `T61_EXEC_DIAGNOSTICS`: redirect stdout/stderr to the kmsg channel and mount proc/sysfs/devtmpfs diagnostics inside the new root, while retaining the read-only exploded-runtime bind and canonical roots. Logs show `DUP kmsg=3 fd1=1 fd2=2`, `CHROOT pid=114 ret=0`, `EXEC name=toybox pid=114` with no `EXEC ret`; on stderr the runtime linker emitted only `linker: Warning: failed to find generated linker configuration from "/linkerconfig/ld.config.txt"` and fell back. The parent recorded **`[4.560390] T61: WAIT pid=114 exited=1 code=0 signal=0`**. `exited=1` is the normal-exit flag, `code=0` is success, and `signal=0` means no signal termination. The real dynamically linked Android 13 toybox therefore ran to completion and exited successfully. Cleanup of runtime/tmpfs/diagnostic mounts and all five roots returned 0; the intentional PID 1 exit panic followed `HOLD` by 3.009 s, with no new Oops/BUG/EXT4 error.
- **Attribution and scope:** T61d changed multiple conditions at once (stderr capture plus proc/sys/devtmpfs diagnostics, among other final-combination details), and T61c lacked stderr capture. Do not attribute T61c's SIGABRT to one isolated cause or claim one specific fix was isolated. The proved result is the T61d combination: real dynamic toybox **normal exit 0**, only the linkerconfig warning, with no application output. This proves real dynamic Android userspace code can execute on ACK 6.12 from this controlled read-only root. It does **not** start Android `init`, zygote, UI, services, or SELinux policy, does not validate AVB/dm-verity, and does not write real partitions. Linkerconfig preparation, init/services/enforcement, display, and full Android boot remain future work; T62 remains offline-only.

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
- **T61b (hardware verified after access resumed):** bounded discovery confirmed an exploded APEX directory with 26 non-`.apex` entries, runtime symlinks, and readable toybox/init/linker files; toybox still ENOENT/127 because runtime was not mounted. The earlier offline candidate description at [docs/33](docs/33-offline-t61b-and-t62-display-foundation.md) is historical. See **[T61d report](docs/34-real-dynamic-toybox.md)**.
- **T61c (hardware exec but abnormal termination):** read-only bind of exploded runtime succeeded and `execve` succeeded (no `EXEC ret`), but `WAIT pid=113 exited=0 code=0 signal=6` was SIGABRT, not success; stderr was not captured and the cause was not isolated.
- **T61d (latest hardware milestone):** captured stderr/stdout via kmsg plus proc/sysfs/devtmpfs diagnostics; real Android linker warned only about missing generated linkerconfig and fell back; `WAIT pid=114 exited=1 code=0 signal=0` proved the real dynamic toybox normally exited with success code 0. Not Android `init`, zygote, UI, policy, or full boot. See **[T61d real dynamic toybox report](docs/34-real-dynamic-toybox.md)**.
- **T62 (offline only):** selective MT6765 MMSYS/MUTEX/clock/D-PHY foundation backport compiled and linked in a disposable ACK tree; not in the running kernel, not flashed, and not a display-lighting result. See **[T61b/T62 historical offline report](docs/33-offline-t61b-and-t62-display-foundation.md)** for its still-current T62 portion.

### Tools and safety

The probe lives in [`scripts/user-storage-init.c`](scripts/user-storage-init.c), with layout validation in [`scripts/t57_layout.py`](scripts/t57_layout.py), strict active-console extraction in [`scripts/t57-console.py`](scripts/t57-console.py), synthetic-disk QEMU cases in [`scripts/qemu-t57.py`](scripts/qemu-t57.py), and boot v2 payload verification in [`scripts/verify-boot-ramdisk.py`](scripts/verify-boot-ramdisk.py). `T59_ANDROID_FOUNDATIONS` gates the post-`DONE` kernel probes; `T60_LIVE_ANDROID_AUDIT` adds the strict live-entry audit; default-off `T61_CANONICAL_ROOT` compiles the canonical-root loops, expected APEX preparation, chroot child, and cleanup; `T61_ROOT_DISCOVERY`, compiled only with it, adds bounded discovery (hardware-verified in T61b); `T61_EXPLODED_APEX` adds read-only bind of the exploded runtime (T61c/d); `T61_EXEC_DIAGNOSTICS` adds kmsg stdout/stderr capture and proc/sysfs/devtmpfs diagnostic mounts (T61d). `--android-foundations` requires the three T59 tokens, and `--live-android-audit` additionally requires T60 `AUDIT` evidence; QEMU uses synthetic fixtures and its pass says nothing about the phone's contents. T61's `STAGE t61_*` records use the `T57:` prefix while child records use `T61:`; the old console printer only displays T57 lines, so check the full private console for native T61 lines. The boot verifier passed all 11 checks for T59, T60, T61, the T61b candidate (later run on hardware), and final T61d. T61's synthetic `clean` deliberately reaches staged failures for absent real mount points/APEX/toybox and an expected panic; that offline pass does not establish hardware canonical mounts or dynamic loading. T61b's official QEMU cases and old regressions passed; private untracked enhanced fixtures exercise discovery/fallback and a synthetic loop5 mount only and are not live-phone results. From a Linux checkout with the private artifacts prepared as described in the [T59 record](docs/30-t59-android-foundations.md), reproduce the T59 foundation cases offline:

```sh
python3 -B scripts/qemu-t57.py --capture-exit --android-foundations out/boot-t59-android-foundations.img out/t57-lp-head.bin
```

Raw logs, snapshots, and binaries stay in local `out/`, ignored by [`.gitignore`](.gitignore).

**This is not a generic flashing guide, and no flashing command is provided here.** Results apply only to the maintainer's specific unlocked test device. Read the **[flash-safety record](docs/15-flash-safety.md)** before any device write. Never flash an experimental kernel to `recovery`. Before the user's 2026-12-20 update, every hardware test required separate explicit authorization and an attended manual recovery plan; T60 completed restoration and verification under that earlier convention. **Under the updated convention, authorized experiments on this device may be bolder and need not restore `boot` after each test; the test boot may be retained for continuous experiments. **T61 and subsequent T61b/c/d runs retained the test boot. The final retained image is T61d (`d99bf25a…`); this is neither an Android boot nor evidence of automatic recovery. T61c ended in SIGABRT (`signal=6`); T61d's final changed combination normally exited 0 (`exited=1 code=0 signal=0`), and its SIGABRT cause is not assigned to one isolated change. The earlier ADB pause was lifted by the user saying it was OK to resume; T61b/c/d then ran on hardware. This publication did not invoke ADB. T62 remains offline compile/link-only, not flashed or lit.**

### Read next

- **[Contributing guide](CONTRIBUTING.md)** for workflow and evidence conventions; its older status paragraphs are superseded by this page and the T61d/T61b/T62 reports.
- **[T61d real dynamic toybox report](docs/34-real-dynamic-toybox.md)** for T61b discovery, T61c SIGABRT, and T61d normal exit 0 evidence and limits. **[T61b/T62 offline report](docs/33-offline-t61b-and-t62-display-foundation.md)** is historical for T61b and still current for T62 compile/link-only status, which is not hardware-validated.
- **[T46–T52 notes](docs/18-runtime-fdt-t47.md)**, **[offline log](docs/19-offline-progress.md)**, and **[handoff notes](docs/20-offline-handoff.md)** for driver design, candidates, and test order.
- [`scripts/`](scripts), [`patches/`](patches), [`kernel/`](kernel), and [`docs/`](docs) for code, instrumentation, and the complete archive, including earlier notes that retain their freshness banners.
- **License:** documentation and scripts are MIT-licensed. Driver code adapted from vendor trees and kernel patches retain their original GPL-2.0 terms (`patches/bringup_ladder.c` carries an SPDX identifier). Third-party reference material is not redistributed here.
