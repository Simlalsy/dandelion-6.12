# T61g/T61h 真机进展 · 真实 Android init 越过属性服务并解析 rc、启动 ueventd（2026-12-20）

**真实 Android `init` 在受控诊断子进程中已越过属性服务 socket 和挂载命名空间设置，fork `vendor_init` 子上下文、解析实机大量 rc，并让真实 `ueventd` 启动完成冷启动；仍不是 Android 已启动。** 继承 [T61e/T61f 报告](35-real-init-child-stage-probe.md)的受控真实 init 路线，T61g 根据上一轮 ENOENT 在私有 `/dev` 新建目录，成功创建 `/dev/socket/property_service`；随后唯一 fatal 变为 `SetupMountNamespaces failed: Read-only file system`。T61h 仅增私有 `/mnt` tmpfs，真实 init 记录 `SetupMountNamespaces done`，继续解析当前系统 rc、启动 ueventd；最终由外层诊断 PID1 在 10 秒上限主动 `kill`/`reap`，不是 init 自行正常退出。

两轮真机活动控制台分别来自各自全新的 `expdb` 日志，证据独立，不拼接成一次运行。T61g 证明 socket 修复奏效但未证明测试后挂载命名空间完成；T61h 证明后者越过并继续到 rc/ueventd，但仍未到成功常驻 init、zygote/UI 或 Android 启动。

## 一、总览与最严格边界

| 问题 | T61g 真机结论 | T61h 真机结论 |
|---|---|---|
| 本轮改动 | `T61_INIT_DEV_DIRS`（+14 行）在私有 `/dev` tmpfs 创建 `socket`、`pts`、`shm`（0755）并逐项记录 | `T61_INIT_MNT_TMPFS`（+8 行）在子私有 mount namespace 内、chroot 和重挂 `/proc` 后、exec init 前，把私有 tmpfs 挂到 `/mnt`（64 MiB） |
| 直接推进 | 私有 `/dev` 不再缺 socket 目录，`property_service` socket 真实创建成功；随后暴露挂载命名空间 EROFS | 解决上一轮 EROFS，真实 init `SetupMountNamespaces done`；fork `vendor_init`、解析大量真实 rc、启动 `ueventd` 冷启动 |
| 最终状态 | 真实 init 因 `SetupMountNamespaces failed: Read-only file system` 致命退出；外层 `WAIT pid117 exited0 code0 signal1 waited_ms400` | 真实 init/ueventd 继续运行至外层 10 s 超时；父 `TIMEOUT → KILL ret0 → REAP signal9`，属诊断成功收束，不是 init 正常退出 |
| 不能声称 | 不能说已证明 `SetupMountNamespaces` 完成、成功常驻、整机实际重启到 bootloader；没有当轮实际 reboot syscall 重启整机的证据 | 不能说完整 Android 启动、zygote/UI 成功、SELinux 策略加载/enforce、apex bootstrap 成功、init 正常退出或稳定常驻；无真实分区写证据 |

**控制对象始终是真实 `/system/bin/init` 的受控 second_stage，不是自写程序打印假 init 日志。** 外层仍是自写静态诊断 PID1，子进程只在新 PID/mount namespace 内为 PID1；两轮与原进程同 root user namespace/caps，不等于面向恶意代码的强沙箱。真实 `super`/`userdata`/`metadata` 等分区仍只读挂载，未发现或声称对其写入；T61h 新增的是子环境私有 RAM tmpfs，不改真实 system 分区只读属性。

## 二、T61g：补 `/dev` 目录后属性 socket 成功，下一处是 `/mnt` EROFS

T61g 代码提交 `d38e8e6`，已在发布前合入主线 `676b40b…`；不是待推送或仅离线候选。它延续外层诊断 PID1、真实 init 子命名空间、私有 `/dev` 64 MiB tmpfs、五个最小设备节点与 kmsg stderr 捕获，只新增最小目录。

| 项目 | T61g 实际证据与解释 |
|---|---|
| 探针改动 | `T61_INIT_DEV_DIRS` 新增 14 行：在子进程私有 `/dev` tmpfs 中创建 `/dev/socket`、`/dev/pts`、`/dev/shm`，mode 0755，逐项 log 返回值；不是写真实 devtmpfs，也不改变外层诊断 PID1 |
| 私有目录结果 | `T61G: MKDIR path=/dev/socket ret=0`、对应 `/dev/pts ret=0`、`/dev/shm ret=0`；三项全成功 |
| 属性服务修复生效 | 真实 init 继续完成前面已验证的 Android DT/属性处理、上下文路径后，记录 `init: Created socket '/dev/socket/property_service', mode 666, user 0, group 0`；上一轮 T61f 的 socket ENOENT 不再出现，**补目录的修复奏效，属性服务 socket 已真实创建**。不把此句扩展为 Binder 服务可用、属性全部可访问或以后不会失败 |
| 新致命点 | 随后唯一 fatal：`init: SetupMountNamespaces failed: Read-only file system`，`InitFatalReboot: signal 6`，trace 位于 `SecondStageMain+15352`。把上一轮成功创建的 socket 和本轮最终失败分开；根因指向受控挂载环境布局，而不是断言内核缺功能 |
| 外层等待 | `WAIT pid117 exited0 code0 signal1 waited_ms400`：不是正常退出 0；外层看到 signal1，init 自己的 fatal 日志 signal6 是不同层输出，分别照录，不混写 |
| 清理与留证 | 外层回收后清理全 0，`HOLD → EXIT` 预期 panic 属正常诊断收束；无新 kernel Oops。只可写 init 尝试 fatal reboot/外层继续，**无证据证明当轮实际 reboot syscall 重启整机** |
| 阶段边界 | T61g **未证明 `SetupMountNamespaces` 完成**，也非成功常驻 init；它定位并验证了 `/dev/socket` 修复，为 T61h 针对 `/mnt` 的单点改动提供依据 |

### T61g 产物与私有取证摘要

| 项目 | 值 |
|---|---|
| 诊断 ELF | 47,872 B；SHA-256 `4c4ba3b33ca61d2eefd32a98e6c580e83dc33c48700a55a4005a3f79f83f5d34` |
| gzip ramdisk | 17,878 B；SHA-256 `6cf2f27cdb9c01fefc0aaa5bfc24957990ccbbce197fc57f045c348e85771c5d` |
| boot 候选 | 11,354,112 B；SHA-256 `66a9d696e69789eb2176ed2782db9fbdc6f0461d0d3b7ec5987b65bd7f3d50f5` |
| 离线验证 | `verify-boot-ramdisk` 11 项 PASS |
| 写入后完整 boot 回读 | 实际=预测 `501dca8ba311b3f0fce994317fe3acea2ca91ceecfcdc21088be8441f5931a42`；`recovery`/`vbmeta` 原基线未改，boot 保留、未恢复 |
| 独立活动控制台 | 私有控制台 49,442 B、630 行；SHA-256 `be87a314…` 的完整值见下；validator exit0 |
| 私有取证快照 | `expdb` SHA-256 `5a132cd33ed889866bec6d4c30e7698bcacc708a36bf6fb457e7f78d805c2331` |

T61g 控制台完整 SHA-256：`be87a41db3142ddfa613a4d09a79f0998977545537e2f410e24f37c38eebba38`。T61h 是独立的新候选、新重启、新 `expdb`，下表不回填、不混用 T61g 摘要。

## 三、T61h：私有 `/mnt` tmpfs 使挂载命名空间阶段完成

T61h 代码提交 `7a973a0`，同样已合入主线 `676b40b…`。它保留 T61g 的 `/dev/socket`、`/dev/pts`、`/dev/shm` 以及 T61f 的 64 MiB 私有 `/dev` tmpfs，再对挂载环境做一处定向补充。

| 设计项 | T61h 实现与真机读数 |
|---|---|
| `T61_INIT_MNT_TMPFS` | 新增 8 行条件宏：仅在子的新 mount namespace、已 `chroot /newroot`、已重挂子 PIDNS `/proc` 后且 `execve` 真实 init 前，在子挂载视图挂 `tmpfs` 到 `/mnt` |
| 挂载参数 | flags `MS_NOEXEC\|MS_NOSUID\|MS_NODEV`；data `mode=0755,uid=0,gid=1000,size=67108864`（64 MiB）；日志标记 `T61H MNT`。只影响子 namespace 私有一处 RAM 挂载，不把真实 `/newroot` 或 system ext4 改为可写 |
| 真机实际日志 | `T61H MNT path=/mnt flags=nodev_noexec_nosuid size=67108864 ret=0`，在 DEV/PROC 准备之后、`EXEC name=init pid1` 之前 |
| 直接效果 | 上一轮 `SetupMountNamespaces failed: Read-only file system` 不再出现；约 4.966636 `init: SetupMountNamespaces done`，随后进入更多真实 second_stage 初始化动作。证明的是此受控环境下该设置阶段完成，不是所有 Android 挂载/AVB/分区策略均正确 |

### T61h 产物、写入回读与设备状态

| 项目 | T61h 实测值 |
|---|---|
| 诊断 ELF | 48,056 B；SHA-256 `d854a6291d2ca140a1f67938208e9dc029ba4f10b8b705a3881391caccfd8a44` |
| gzip ramdisk | 17,965 B；SHA-256 `5dc763362af301556fa2f0b7d9f277a18c60526db92fe3adff6db35c2fc9a601` |
| boot 候选 | 11,354,112 B；SHA-256 `3c8d0617c46c0a96277147871e2ec759673838fb0ad74d857f652afe671b01ac` |
| 离线验证 | 通用 boot 验证器 11 项 PASS；QEMU 四官方组与私有 fake init 全 PASS。fake init 合成验证超时/回收链，实际真机外层超时行为另见下节 |
| 真机完整写入回读 | 预测=实际 **`b6be0127392f77fef06f5e0d0f371ff7791fdd480a99cf1b4ef6f91f5c7f337d`** |
| 重启后重新观察 | 2026-12-20 17:05:38.845+08 重启，约 2.3 s 后断开，首次重新看到为启动后 115.2 s，停在 recovery；读数约 10.54 s uptime、`reboot_longkey`、pstore 空。未连续观察中间重启次数，不据此推断自动回滚或稳定常驻 |
| 最终设备 | **保留 T61h 测试 boot，不恢复**；原 `recovery`、`vbmeta` 未改。保留依据仍是测试完无需恢复 boot 的约定，不是失败恢复，也不是 Android 可启动证据 |
| 私有控制台 | 65,979 B、839 行；SHA-256 `4795e670c8783f9f8a995890503236c3fee803a062cf2f4a3733d0465f4a03f1`；validator exit0 |
| 独立私有 `expdb` 快照 | 20,971,520 B；SHA-256 `6d99f546f52046d56c2b923a9c0462b44f4e55006d2145563cf11dd000304acb` |

T61h 的 `expdb` 摘要与 T61g 不同，二者是两轮独立真机留证。完整原始控制台、私有二进制、备份与设备标识不进入仓库。

## 四、T61h 真机时间线：从真实 init 入口到 rc、进程动作与 ueventd

以下均为 T61h 当轮从活动控制台脱敏提取的顺序或功能日志，不断言未列出的阶段。时间来自设备日志，不用于性能比较；只说明相对先后。

| 顺序/时间 | 真实日志或实测事实 | 严格解释 |
|---|---|---|
| `EXEC` 前 | `T61E: CLONE newns_newpid pid117`；内层 `START pid=1 newpid=1 dup1=1 dup2=2`；`CHROOT ret=0`、`PRIVATE ret=0` | 外层自写诊断仍运行；真实 init 子进程在新 PID/mount namespace，内层为 PID1、fd 捕获到位 |
| 子环境准备 | T61G 三目录 `MKDIR socket/pts/shm ret=0`；DEV 挂载与五节点全0；PROC umount/mount 0；`T61H MNT path=/mnt flags=nodev_noexec_nosuid size=67108864 ret=0`；`EXEC name=init pid1` 无 `EXEC ret` | 子私有 `/dev`、新 `/proc`、私有 `/mnt` tmpfs 均成功；真实动态 `/system/bin/init` 已替换子映像 |
| 约 4.769 s | `init: init second stage started!` | 真实 init 自身进入 second_stage，沿用 T61e/f 已核实入口 |
| 4.769–4.966 s | 继续 T61f 已见的 Android DT、属性读取/设置等真实路径；随后 `init: Created socket '/dev/socket/property_service', mode 666, user 0, group 0` | T61g 修复继续生效，属性服务 socket 创建成功；不从这一条单独推断属性服务已对外可用、Binder 服务或全功能 property service 已验证 |
| 约 4.966636 s | `init: SetupMountNamespaces done` | T61h 的私有 `/mnt` 改动后，挂载命名空间设置完成；上一轮 EROFS stop point 已越过 |
| 约 4.969963 s | `init: Forked subcontext for 'u:r:vendor_init:s0' with pid 3` | init 实际 fork 出带该 SELinux 上下文名的子进程，说明进入子上下文创建路径；**不等于已加载 Android 策略、得到有效 SELinux 标签或 enforce**。仅记录日志字符串，不推断策略内容 |
| 约 4.971 s 起 | `Parsing file /system/etc/init/hw/init.rc`，随后 Added/parse 多个真实配置；详见下节 | 已从单点初始化推进到解析当前实机 rc 图；解析文件不等于其中所有服务已成功启动 |
| 约 5.209 s | `processing action (SetupCgroups)`；随后 process actions 继续 | 实际执行到 builtin action 调度；有不致命环境限制，详见下节 |
| 约 5.270 s | `Got shutdown_command 'reboot,bootloader,bootstrap-apexd-failed' Calling HandlePowerctlMessage()` | init 因 bootstrap apexd 失败请求重启到 bootloader；这是 shutdown 请求/处理函数日志，**不能证明实际 reboot syscall 已重启整机、已到达 bootloader 或主机立即重启**。外层时序也独立证明诊断继续运行到 10 s 超时 |
| 约 5.313 s | `ueventd: ueventd started!` | 真实 ueventd 已启动，不是自写程序模拟；仍有 SELinux label 等错误，不能宣称无缺陷运行 |
| 约 5.585 s | `ueventd: Coldboot took 0.242 seconds` | 冷启动路径运行完成并自报耗时；仅说明该 ueventd 冷启动阶段，zygote/UI 等尚无成功证据 |
| 14.643221–14.659391 s | 外层超时 kill/reap 全过程，随后卸载清理、HOLD/EXIT/预期 panic | 父诊断达到 10 s 上限主动结束仍运行的子环境，是诊断成功收束；不是 init 正常退出或系统稳定常驻证据 |

## 五、T61h 解析的 rc 与早期 action：真实广度及限制

### 5.1 解析文件范围

| 类别 | 本轮日志真实涉及的路径/导入 | 说明与边界 |
|---|---|---|
| 核心入口 | `/system/etc/init/hw/init.rc` | 真实 init 开始 Parsing 当前系统主配置；仅解析动作证据，不称每个命令成功 |
| 顶层/硬件/环境 | `/init.environ.rc`；`/system/etc/init/hw/init.usb.rc`；`/init.mt6765.rc`（根下不存在，ENOENT，非致命）；`/vendor/etc/init/hw/init.mt6765.rc`；`init.usb.configfs.rc`；`init.zygote64_32.rc` | 日志计入 Added/parse 的当前真实路径及缺失告警；解析 zygote rc **不表示 zygote 已运行成功**。不发布原始配置内容或私有镜像 |
| vendor imports | `power`、`connectivity`、`usb`、`project`、`sensor`、`volte`、`modem` 等 vendor 配置 | 说明解析跨多个真实硬件/服务定义；名称出现不是驱动或服务成功启动证明 |
| system/etc/init | 解析该目录数十个 rc，含定义 `apexd`、`audioserver`、`bootanim`、`bpfloader`、`surfaceflinger`、`servicemanager`、`zygote` 等服务的配置 | 仅证明大范围当前 rc 图被 init 读取；**没有 bootanim/SurfaceFlinger/zygote/audioserver 等成功启动或 UI 证据**，不要列成已运行服务清单 |
| 分区扩展 | `system_ext`、`vendor/etc/init`、`product/etc/init` 的配置也进入解析 | 越多真实配置可解析只说明初始化推进；部分无关 vendor rc duplicate / 不存在 odm 路径仅告警，不引发最终失败，不列作硬件成功证据 |

**解析 ≠ 启动成功。** 本轮可确认的是 init 发出了对真实 rc 文件的解析动作并走到后续 actions/ueventd；未逐一证明各 rc 所有命令成功，更没有 zygote、boot animation、SurfaceFlinger、servicemanager、audioserver 或应用框架成功证据。某些 rc 的 ENOENT/duplicate 只是日志中非致命项目，不能掩盖最终失败与边界。

### 5.2 Early actions、cgroup 与进程上下文限制

| 观察 | T61h 真机日志/结果 | 解读 |
|---|---|---|
| SetupCgroups | 约 5.209 s `processing action (SetupCgroups)`；libprocessgroup 对 cpuset cgroup 尝试挂载报 `No such device`，memory optional 未挂，schedtune 报 `Invalid argument` | 实际进入 cgroup 配置动作，但受当前内核配置/受控环境限制，若干挂载未成立。是环境限制事实，未立即致命；不能写全部 cgroups 已正确配置或所有后续服务可用 |
| 其他 process actions | 日志继续出现 `SetKptrRestrict`、`TestPerfEventSelinux`、`ConnectEarlyStageSnapuserd`、`early-init` 等 | 说明 action 调度继续推进。只照录出现项，不推断每项执行结果或内核安全设置完全生效 |
| 早期挂载写 | early-init 中 `/acct/uid` `mkdir` 返回 EROFS | 反映真实挂载视图仍有只读区域，不能写 rootfs 全可写或完整 Android 挂载已通过 |
| bootstrap linkerconfig | `exec -- /system/bin/bootstrap/linkerconfig --target /linkerconfig/bootstrap` took 0 ms，failed：**Could not start exec service: Could not get process context** | 真实 init 尝试通过 exec service 启动 bootstrap linkerconfig，但进程上下文获取失败，服务没有成功执行；不是自写程序生成的假日志 |
| 后续复制 | 复制 `/linkerconfig/bootstrap/ld.config.txt` 返回 ENOENT | 前项 exec 未成功生成/提供目标文件的结果。之前 T61d toybox 成功仍有效，但不能因此称所有运行时服务配置已齐 |
| ueventd 启动与 apexd-bootstrap | `init: starting service 'ueventd'...`；`exec_start apexd-bootstrap` 同样报 `Could not start exec service: Could not get process context` | ueventd 后面确有 started 日志；apexd-bootstrap 启动失败，并关联随后 shutdown 请求。不要反过来说 ueventd 未启动或 apexd 已成功 |
| shutdown 请求 | 约 5.270 s `Got shutdown_command 'reboot,bootloader,bootstrap-apexd-failed' Calling HandlePowerctlMessage()` | init 因 bootstrap apexd 失败请求 bootloader reboot；只是请求/处理证据，不证明实际 reboot syscall 或整机到达 bootloader，更不能写成 Android 正常启动 |
| libfs_mgr 警告 | `libfs_mgr Warning unknown flag resize` | 相关 A/B/protected fstab 条目非当前探针目标，仅是日志事实；不推断影响立即失败，也不声称全部 fstab 正确 |

**SELinux 边界：** 本轮失败信息是 `Could not get process context`，没有证据证明已加载完整 Android SELinux policy、设置 enforcing 或正确给 exec service 分类。T61e/f/h 出现 `file_contexts` 加载/恢复上下文路径或 vendor_init 日志字符串，均不能替代策略加载证据。`selinux_setup` 后续方向尚未实测，不写结果、不预判成功。

## 六、ueventd 的实际启动与仍有缺陷

| 环节 | T61h 实际日志 | 边界 |
|---|---|---|
| 启动 | `init: starting service 'ueventd'...` 后约 5.313 s `ueventd: ueventd started!` | 真实 init 的 ueventd 服务已被拉起并运行，是相对 T61e/f 的明确新进展；不等于所有设备探测、节点权限或后续服务成功 |
| 上下文与配置 | `ueventd` Loaded `file_contexts`；解析 system/vendor `ueventd.rc`、`/odm` 或 `/vendor/ueventd.rc` 及 `/ueventd.mt6765.rc` 缺失 ENOENT | 已实际走配置解析路径；列出缺失项仅事实，不推断所有硬件节点失败或全部成功 |
| 设备标签错误 | 对 `/dev/null`、`kmsg`、`random`、`urandom`、`zero` 等报告 `Cannot get SELinux label ... No data available` | 这是 ueventd 仍有环境缺陷的直接证据；不把 started/coldboot 写成无错误或 Android 策略已生效 |
| 冷启动 | 约 5.585 s `ueventd: Coldboot took 0.242 seconds` | ueventd 实际完成本次冷启动阶段并自报耗时；仅此而已，不性能比较、不推断完整 Android 外设可用或 UI 启动 |
| 后续存续 | ueventd 启动后真实 init 子环境继续运行至外层 10 s 超时 | 说明并非启动后立即因 ueventd fatal 全退出；也不证明 init/ueventd 能无限稳定常驻或重启后保持 |

## 七、外层超时 kill/reap：诊断成功收束而非 init 正常退出

| 时间 | T61h 外层或收尾日志 | 含义 |
|---|---|---|
| 14.643221 s | `T61E: TIMEOUT pid=117 waited_ms=10000 action=kill` | 外层 `wait4(WNOHANG)` 轮询达到设计 10 s 上限，决定 kill 尚在运行的真实 init 子环境。这是 T61e/f 已设计并由 QEMU fake init 预演、本轮真机首次实际走到的有界回收路径 |
| 14.644027 s | `KILL ret=0` | 外层发送终止成功；不是 init 自己请求正常结束 |
| 14.659391 s | `REAP pid117 exited0 code0 signal=9 waited_ms=10000` | 外层回收被 SIGKILL(signal9) 终止的子进程。`exited=0` 不是正常退出；外层 `code=0` 与该子进程非零退出是不同层记录，不能写成 init 正常退出 0 |
| 14.660–14.686 s | 清理 `apex`、`apex_tmpfs`、诊断 dev/sys/proc 与五个规范分区，全部 ret=0 | 真实 init 被父探针有界终止后，外层完整撤销子环境伪文件系统、私有挂载和只读规范根；不是 init 服务自行清理成功的证据 |
| 约 16.697 s | `HOLD` 后外层诊断 PID1 `EXIT` | 既有留证退出设计，触发预期 kernel panic；是父诊断收束，非真实 Android init 崩溃导致整机故障 |
| 约 16.698 s | 预期 `Kernel panic - not syncing: Attempted to kill init!`；未观察到新 Oops/BUG/WARNING/ext4 error | 预期外层自我退出留证，非新故障；本轮不能写成稳定常驻或 Android 自动启动成功。保留 boot 供后续受控实验 |

**解释纪律：** 真机日志出现 init 下发 `reboot,bootloader,...` 请求，只能写 init 请求/调用处理；外层在同一轮继续运行、最终 10 s 后 kill/reap 和清理的证据独立存在。不得将 shutdown 日志升级成“实际重启到 bootloader”或“设备立即重启”。T61h 的结束方式由外层超时终止决定，是诊断成功留证，而不是 init 正常完成启动后退出。

## 八、阶段增量、缺失证据与后续边界

| 维度 | T61g 已实证 | T61h 已实证 | 仍不能外推 |
|---|---|---|---|
| `/dev/socket` 与 property socket | 三目录 mkdir 成功；真实 init 创建 `/dev/socket/property_service` socket mode666 user0 group0 | 同一修复继续奏效，并继续到后段初始化 | 完整属性协议、全部权限、Binder 服务可用或外部客户端已连接 |
| Namespace/挂载 | 暴露 `SetupMountNamespaces failed: Read-only file system`，未证明完成 | 私有 `/mnt` tmpfs 后 `SetupMountNamespaces done`；早期 action 与 cgroups 有环境限制 | 所有挂载/cgroup/安全策略正确；真实分区可写或 `/acct/uid` mkdir 成功 |
| 真实 init 控制流 | 到属性服务 socket 创建，随后 fatal；外层成功回收 | fork `vendor_init` 日志、解析大量真实 rc、执行早期 actions，启动 ueventd | 所有解析服务已运行；zygote/bootanim/SurfaceFlinger/UI/框架成功；完整 Android 启动 |
| ueventd | 未到该阶段 | `ueventd started!`、读取配置、Coldboot 0.242 s；同时有 SELinux label No data available | 无错误、所有设备节点可用、驱动显示/输入/网络就绪或策略 enforce |
| 进程终态 | init fatal，外层 signal1 waited400ms | 外层达 10s TIMEOUT→KILL0→REAP signal9，清理全0 | init 自行正常退出、稳定常驻、整机实际重启到 bootloader、自动回滚 |

**后续工作仅列方向，不预写结果：** SELinux 策略装载/服务进程上下文设置（如 selinux_setup）尚未在本报告实测；bootstrap linkerconfig、apexd-bootstrap 等 exec-type 服务仍需有效进程上下文与环境。cgroup 配置/挂载限制、只读早期挂载、外来 vendor 配置及缺失项仍待逐项核实。IO/设备、图形 DRM/DSI/面板/背光、zygote、servicemanager、SurfaceFlinger、boot animation 与 UI 成功尚无本轮证据。T62/T63 的离线 builtin 编译/链接与零 warnings 不代表这些硬件路径已点亮或真机通过，本报告不扩写其细节。

**结论一句话：T61g 证明缺失 `/dev/socket` 是 T61f 的直接阻塞，并新定位 `/mnt` EROFS；T61h 用最小私有 tmpfs 越过该点，让当前实机真实 init 实际解析 rc、fork 上下文并启动 ueventd 冷启动。两轮仍是受控诊断进展，SELinux 策略/apex bootstrap 等未过，外层超时有界结束，不是 Android 启动或成功常驻 init。**

## 九、证据索引与发布边界

| 轮次 | 代码状态 | 独立证据链 | 发布脱敏 |
|---|---|---|---|
| T61e/T61f | `acdae52`、`9ae3147` 已合入 | 前序 [docs/35](35-real-init-child-stage-probe.md)记录真实 init 到 PropertyInit SIGBUS 与属性处理/socket ENOENT | 仅摘要，原文不回填 |
| T61g | `d38e8e6` 已合入 `676b40b…` | 新 ELF/gzip/boot `4c4ba3b3…/6cf2f27c…/66a9d696…`；完整回读 `501dca8b…`；独立控制台 `be87a41d…`（630 行）与 `expdb` `5a132cd3…` | `/dev/socket` 创建/`Created socket` 成功、SetupMountNamespaces EROFS、外层 WAIT/清理 |
| T61h | `7a973a0` 已合入 `676b40b…` | 新 ELF/gzip/boot `d854a629…/5dc76336…/3c8d0617…`；完整回读 `b6be0127…`；独立控制台 `4795e670…`（839 行）与 `expdb` `6d99f546…` | T61H `/mnt` 成功、SetupMountNamespaces done、rc/actions/ueventd、TIMEOUT/KILL/REAP/清理 |

仓库只保存中文脱敏报告、符号/大小/哈希与必要日志摘录；不发布原始控制台、完整属性转储、rc 原文、私有路径/备份、二进制、设备序列或 UUID。两轮真机工作由主实验执行者完成，本次仅文档发布，未运行 ADB、QEMU 或构建。

## 十、后续 T61i 负结果与根因：到达策略 load，但未加载成功

**T61i 不计入成功；T61h 仍是到达最远的真机进展。** T61i 在已发布证据之后另行进行，提交 `e8d674a03631f1a8572852606b22faa8824cbab0` 已推送 `bringup/t61-rootfs`，本报告发布时待合 `main`；不写已合入主线、不写策略加载或 enforce 成功。其独立 boot 与日志不回填 T61g/h。

| 项目 | T61i 实际证据与解释 |
|---|---|
| 定向负实验 | 新宏 `T61_INIT_SELINUX_SETUP` 仅将真实 init 的 argv 换为 `selinux_setup`；外层等待上限为 150 轮/15 s，并对 kill 失败有 `REAP_SKIP` 记录。实际 init 仍自行退出，外层 `WAIT pid113 signal1 waited300ms`，未等到 15 s 上限；不能写成超时路径成功验证 |
| 真机运行与产物 | boot 11,354,112 B，SHA-256 `aaef8dac09c39520da254295e0cea1ddf5a7cf7eacabc5ef0be6fbc577386f7a`；完整写入预测=实际回读 `9927426335d1a2d922ec80da0f676eba9e5d312e6cee4670060f857585b70bf1`；重启 17:12:29.473+08，约 2.3 s 后断开、首次重新看到为启动后 84.1 s，停在 recovery，读数约 8.96 s uptime、`reboot_longkey`、pstore 空；boot 保留、未恢复 |
| 独立取证 | 私有控制台 48,254 B、619 行，SHA-256 `2ec1312b7644c29076e2606912f49b6f4daa9dc43b7ec3538fccdeb115b8318a`，validator exit0；独立 `expdb` 快照 SHA-256 `83833faba7473caaaff4bafd67faee43a32874f6f8d534d0fceddff98b70d709`（与 T61g/h 不同） |
| 已经到达的阶段 | 外层控制与子环境准备成功（MODE、clone、内层 start、chroot、私有 dev、私有 `/mnt` 等实测成功），真实 `/system/bin/init selinux_setup` 已 exec 并运行到策略相关路径，出现 `Opening SELinux policy`、`Loading SELinux policy` 等真实 init/libselinux 日志。T61i 子环境沿用 `/dev`、`/proc`、`/mnt`，**没有挂载 selinuxfs** |
| 非致命告警 | 策略尝试中记录 `Failed to find .fs-verity keyring id`、`Falling back to standard signature check. TODO implementent support for fsverity SEPolicy.`；随后 `Error: Apex SEPolicy failed signature check`。从 `/system/etc/selinux/apex/SEPolicy.zip` 加载可选 APEX Sepolicy 得到 ENOENT，该可选路径失败非本次致命点；fs-verity keyring 告警有标准签名检查回退。不能写 APEX 策略成功或这些告警直接等于无策略 |
| 真正致命错误 | `SELinux: Could not load policy: No such file or directory`，随后 `InitFatalReboot: signal6`，调用栈 `SetupSelinux+7456 ← main+284`；外层 `WAIT pid113 exited0 code0 signal1 waited300ms`，清理全 0，随后预期外层 panic，无新 kernel Oops。**未成功加载策略，更没有 enforce；不是 init 正常退出或常驻成功** |
| 根因与后续 | 预编译策略选择/读取已推进到实际 load 阶段；ENOENT 来自 libselinux 试图打开 `/sys/fs/selinux/load`，而 T61i 子 mount namespace 仅有 `/dev`、`/proc`、`/mnt`，没有挂载 selinuxfs。**这不是证明系统没有预编译策略或内核禁用 SELinux。** 下一代 T61j 拟只增加标准 selinuxfs 挂载，尚待独立真机验证，不预判加载/enforce 成功，也不计入本报告成果 |

T61i 的价值是把上轮“需要有效 SELinux 进程上下文/策略”进一步定位为明确负结果与可复现阻塞点：策略文件选择/签名回退路径已有日志，真正 load 失败的直接环境原因是子命名空间缺 selinuxfs。它没有推翻 T61h 的 rc/ueventd 进展，也没有把真实 init 带到成功常驻或 Android 启动。
