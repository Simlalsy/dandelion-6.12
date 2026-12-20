# T61e/T61f 真机进展 · 真实 Android 13 init second_stage 在受控命名空间子进程中执行到属性服务边界（2026-12-20）

**真实 Android `init` 的第二阶段已在真机上执行，但尚未成为成功的常驻 init，更不是 Android 已启动。** 在 T61d 让真实动态 toybox 正常退出 0 后，T61e/f 扩展自写只读诊断 PID 1，由它建立一个带私有 PID/mount namespace 的子进程，执行本机当前 Android 13 的真实 `/system/bin/init`，参数为 `{"init", "second_stage"}`。两轮连续真机证据把边界推进得很清楚：

- **T61e：** 真实 init 已输出 `init second stage started!`，随后在属性区初始化路径 `PropertyInit → prop_area::map_prop_area_rw` 触发 SIGBUS/致命退出。私有 `/dev` 是仅 1 MiB 的 tmpfs，只含五个最小设备节点。
- **T61f：** 仅把该私有 `/dev` tmpfs 扩大到 64 MiB、其余探针不变后，前述 SIGBUS 未再出现。真实 init 继续加载 Android DT/property 文件、处理并设置属性、加载 `file_contexts`、进入 `Running restorecon...`，最终在 `StartPropertyService → bind("property_service")` 报 `ENOENT` 并 `InitFatalReboot`。**它未开始成功的属性服务，未继续到 zygote、UI 或完整 Android 启动。**

外层始终是自写诊断 PID 1，不是把真实 init 冒充为系统 PID 1 常驻。两轮真实 init 都自行退出；外层回收、记录等待结果并清理挂载，再按既有留证设计有界退出。设备最后保留 T61f 测试 `boot`，未恢复。

## 一、结论、证据强度与禁止外推

| 结论 | 真机直接证据 | 证据强度与边界 |
|---|---|---|
| 当前实机真实 `/system/bin/init` 已作为动态程序执行并进入 second_stage | T61e/f 均出现 `init second stage started!` 及后续 init 自身功能日志、调用栈；不是静态 ELF 解析或自写 stub 输出 | **真机执行已证实。** 是隔离下的受控诊断运行，不是正常开机 init 常驻 |
| T61e 在属性区初始化路径发生 SIGBUS 型致命失败 | 4.867711 左右 `InitFatalReboot: signal 7`；call trace 最内层 libc 为 `prop_area::map_prop_area_rw+248`，向上为 `ContextNode::Open`、`ContextsSerialized::Initialize`、`SystemProperties::AreaInit`、`__system_property_area_init`、init `PropertyInit`、`SecondStageMain`、`main` | 调用栈和 T61f 正向对照强支持“私有 `/dev` tmpfs 空间不足，属性区页写入时触发 SIGBUS”。**没有实测 `statfs` 填充率**，不把它写成已测得用量，也不是内核缺功能 |
| T61f 正向越过 T61e 失败点，进入真实属性处理与文件上下文路径 | 扩大私有 `/dev` 后 SIGBUS 未再出现；init 记录 Android DT 目录、读取/设置属性、加载 `file_contexts`、`Running restorecon...`；最终致命点改为属性服务 socket bind | 证实真实 init 比 T61e 多推进多个阶段；**未证明 restorecon 已完成，未证明 SELinux 策略加载/强制模式，也未证明属性服务 socket 创建成功** |
| T61f 最终直接致命点是 `start_property_service` 创建/绑定 socket 返回 ENOENT | `Failed to bind socket 'property_service': No such file or directory`；`InitFatalReboot: signal 6`；调用栈 `InitAborter/LogMessage → StartPropertyService(int*)+496 → SecondStageMain+1456` | 最可能直接原因是私有最小 `/dev` 未创建 `/dev/socket` 目录；这是基于失败点与环境的事实约束推断，**尚未测试 mkdir `/dev/socket` 修复，不写成已经通过 socket** |
| 外层探针可回收失败的真实 init 并完成清理 | T61e `WAIT pid=115 exited=0 code=0 signal=1 waited_ms=300`；T61f `WAIT pid=110 exited=0 code=0 signal=1 waited_ms=400`；随后清理返回 0、HOLD/EXIT 预期 panic，无新 kernel Oops | 真实 init 自行退出，两轮未触发 10 秒超时 kill 路径；外层 `signal=1` 与 init 自己日志的 `InitFatalReboot: signal 7/6` 是不同输出层，分别照录，不混为正常退出 0 |

**不夸大隔离：** 新 PID namespace 与 mount namespace 提供约束，子进程在新建 PID namespace 内是 PID 1；但仍与原进程同属 root user namespace、保有 root 权限/能力，**不是针对恶意代码的完整安全沙箱**。没有写真实 `super`、`userdata`、`metadata`；`/sys` 继承而来，但没有证据显示 init 写它。不得称绝对隔离、完整 rootfs 可用、Android 已启动或真实 init 已常驻成功。

## 二、探针设计：真实 init 子进程与外层诊断 PID 1

T61e 提交 `acdae52b91237af8bc073930ab39908cc6f296c2`（+237 行，合入 `725bace…`）新增默认关闭的 `T61_INIT_CHILD_PROBE`。它保留先运行并已成功的 T61d 真实 toybox 子程序，再在受控只读规范根上运行真实 Android init。

| 层次 | 实现与真机结果 | 意义与限制 |
|---|---|---|
| 外层 PID 1 | 仍是自写静态诊断程序 `/init`，负责原只读挂载、T61d toybox 检查、随后 spawn 真实 init 子探针、回收、反向清理与有界退出 | 真机启动后系统视角的 PID 1 从未被替换为长期 Android init；成功/失败都能回收留证 |
| 新 PID/mount namespaces | 外层 `raw clone` 使用 `flags=SIGCHLD\|CLONE_NEWNS\|CLONE_NEWPID`；T61e 真机 `T61E: CLONE mode=newns_newpid pid=115`，内层 `getpid()=1`，`START pid=1 newpid=1 dup1=1 dup2=2` | 实现支持降级为仅 `CLONE_NEWNS`，但**两轮实机走的是全隔离 new PIDNS+newns 路径**。内层 PID 1 只在其新 namespace 有效；与宿主同 user namespace/caps |
| 进入规范根 | 子进程 `dup3` 将 kmsg 接到 fd1/fd2，随后 `chroot /newroot`、`chdir`，把挂载传播设为 `MS_REC\|MS_PRIVATE`；T61e 真机 `CHROOT pid1 ret0`、`PRIVATE ret0` | 真实 init 读取此前真机验证的只读规范根与 runtime；不是启动厂商旧 rootfs，也不把原始日志/ELF 发布 |
| 私有 `/dev` T61e | 对继承的 devtmpfs 做 `MNT_DETACH`，再挂私有 tmpfs（`MS_NOSUID\|MS_NOEXEC`、`mode=0755`、`size=1 MiB`）；`mknod` 最少五个节点 `null`、`zero`、`random`、`urandom`、`kmsg`。真机 `DEV umount0 mount0 null0 zero0 random0 urandom0 kmsg0` | libc、binder、log、设备节点都可打开到这五个最小节点，但**没有 `/dev/socket` 目录/Unix socket 节点基础设施**；T61e tmpfs 固定 1 MiB 对 bionic 多上下文属性区写时页不足 |
| 私有 `/dev` T61f | 独立宏 `T61_INIT_BIG_DEV_TMPFS`，提交 `9ae3147120bb95841a2b57657a0cbc5b773d059e`（+5 行，合入 `d7f17e1…`）只把该 tmpfs 的 `size` 从 1 MiB 改为 `67108864`（64 MiB），保留 `mode=0755`、`MS_NOSUID\|MS_NOEXEC`、五类节点和其余逻辑不变 | 正向对照表明 SIGBUS 并非不可绕过的内核/ABI 障碍；仍未提供 `/dev/socket`，也未证明其他服务节点充足 |
| `/proc` | 对继承 `/proc` 先 `MNT_DETACH`，再在新 PID namespace 内重新挂载属于子环境的新 `/proc`；T61e 真机 `PROC umount0 mount0` | 使真实 init 看到正确的 namespace 内 PID 视图；仍不代表所有 Android 伪文件系统都已就绪 |
| `execve` 真实 init | `argv={"init","second_stage"}`；补充环境 `ANDROID_ROOT=/system`、`ANDROID_DATA=/data`、`PATH`、`LD_LIBRARY_PATH`；T61e 真机 `EXEC name=init pid1`，之后无 `EXEC ret`，并回到真实 Android init 日志 | 直接执行实机 `/system/bin/init`，不是改名或自写伪装；未运行原厂 first-stage init，也没有真实 Android first-stage 的完整属性/service/挂载准备 |
| stdout/stderr 与等待 | 子进程沿用 `dup3(kmsg→fd1/fd2)`，使 linker/init stderr 可见；外层 `wait4(WNOHANG)` 每 100 ms 轮询、最多 100 次即 **10 s** 上限；退出记录 `WAIT waited_ms`，超时则 `kill` 后 `reap` | QEMU fake init 已验证 `TIMEOUT/KILL/REAP` 全链；真实两轮均在 300/400 ms 自行退出，未触发超时路径。数据长度/耗时仅说明实测，不代表性能 |

## 三、真机轮次、产物与设备状态

两轮都沿用先前真机 ACK Linux 6.12 `#69` 内核与既有只读规范根路线，只重建诊断 ELF、ramdisk 与 boot 候选。T61f 只改私有 `/dev` tmpfs size；旧默认/T61d ELF 同源回归哈希保持不变。通用 boot 验证器和 QEMU 均按同一套已完成离线回归，但以下真机证据才是结论依据。

| 项目 | T61e：真实 second_stage 进入 PropertyInit，SIGBUS 退出 | T61f：64 MiB 私有 `/dev`，越过属性区后止于 socket ENOENT |
|---|---|---|
| 代码提交 | `acdae52b91237af8bc073930ab39908cc6f296c2`（+237 行） | `9ae3147120bb95841a2b57657a0cbc5b773d059e`（+5 行） |
| 诊断 ELF | 47,208 B；SHA-256 `00fd98685342623c7102699a9c10df75b676fae9cd28b192dbfceca83535a681` | 47,232 B；SHA-256 `4b9424623b11f20a411c032dd91abdb6529763e55046bc2c84036d59dba7407e` |
| gzip ramdisk | 17,718 B；SHA-256 `2ee4759c8f5fdd3bee6b6e744996d01e14c5982a60b8365278b4b3b94ea81783` | 17,738 B；SHA-256 `362fbe32f04180ea3ab15bd21ba1dcd45e3dac346d170bb6b8832d406e5a7ced` |
| boot 候选 | 11,354,112 B；SHA-256 `4bad21f1e675978a419a8984eb74a093d6d7478279f2c966d74773b88c9f3e00` | 11,354,112 B；SHA-256 `a95c5cf4e90fc55e62be788e11e74bbeede5942b38c5ec33e2e7721af6c5f0a8` |
| 离线验证 | `verify-boot-ramdisk` 11 项 PASS；QEMU 四官方组及 fake init 全 PASS | `verify-boot-ramdisk` 11 项 PASS；QEMU 四官方组及 fake init 回归 PASS。fake init 还验证超时→kill→reap 全链 |
| 真机写入后完整 boot 回读 | 预测=实际 `7cdbcba235f8e9bbbecfbe5f790212de0c32568922c01a104540bb3d2d8d6087` | 预测=实际 `ba970fce343a2e10dfd1106a0b344c78faa2a6207940a1ddbc24f3592212c3a8` |
| 重启后重新观察到 | 16:47:32.123+08 重启，约 2.2 s 后断开；首次重新看到为启动后 82.3 s，停在 recovery，观察约 9 s uptime、`reboot_longkey`、pstore 空 | 16:54:12.839+08 重启，约 2.2 s 后断开；首次重新看到为启动后 80.2 s，停在 recovery，观察 9.64 s uptime、`reboot_longkey`、pstore 空 |
| 最终设备状态 | 保留 T61e 测试 boot，未恢复；之后覆盖为 T61f 测试镜像 | **最终保留 T61f 测试 boot，未恢复**；`recovery`、`vbmeta` 基线未改 |
| 私有活动控制台/取证 | 控制台 48,060 B、612 行；`t57` validator exit0；控制台 SHA-256 `445d89d58192ab0bcec0ee387296f8235df5c0376e44a18bf4060551ccfb9e54`；对应 `expdb` 快照 SHA-256 `f869e31adb4ddc861492e2718b670784c8373a21b631ad8e17225c1fa08dd292` | 控制台 49,378 B、627 行；validator exit0；控制台 SHA-256 `ce95866f7afa153ef42734f90a6e98fcc7c908e3aa2e58b849dceaf15535e1ec`；对应 `expdb` 快照 SHA-256 `f4167256b72f26e2e315971303097839d32bae0846f9450b02e87e3f9754937e` |

观察到的 recovery uptime 仅作当时读数；工具没有连续观察中间重启次数，不推断复位次数、自动回滚或稳定常驻。最终保留 T61f 是用户测试完无需恢复 boot 的约定，不是恢复失败；外层主动诊断退出触发的预期 panic 仍不是自动回滚证据。

## 四、T61e 真机证据：进入 second_stage，但 PropertyInit 深处 SIGBUS

T61e 保留并先跑完 T61d 真实动态 toybox 子程序（该前段仍正常退出 0），随后独立运行新的真实 init 子探针。

| 时间/顺序 | 真机脱敏证据 | 可得到的结论 |
|---|---|---|
| toybox 前段之后 | `T61E: CLONE mode=newns_newpid pid=115`；内层 `START pid=1 newpid=1 dup1=1 dup2=2` | raw clone 使用 new PID+mount namespace；子进程在新 PIDNS 内为 1，fd 重定向成功；未走仅 NEWNS 降级 |
| 进入并私有化 | `CHROOT pid1 ret0`、`PRIVATE ret0`；DEV 各项 `umount0 mount0 null0 zero0 random0 urandom0 kmsg0`；PROC `umount0 mount0`；`EXEC name=init pid1` 后无 `EXEC ret` | 真实实机 `/system/bin/init` 已替换子进程映像；私有 1 MiB `/dev` tmpfs 与子 PIDNS `/proc` 到位，真实 init 开始执行 |
| 约 4.785 s | `init: init second stage started!` | **真实 Android init 自身输出第二阶段已开始，不是静态读取或模拟消息** |
| 随后 | `Failed to umount /debug_ramdisk: Invalid argument` | `/debug_ramdisk` 当时未挂载，是良性清理告警，不是后续 SIGBUS 的原因；与更早 T61d 类似的非致命系统消息不改变动态运行结论 |
| 约 4.867711 s，约开始后 80 ms | `init: InitFatalReboot: signal 7`；最内层 libc `prop_area::map_prop_area_rw+248`；回溯 `ContextNode::Open+368 ← ContextsSerialized::Initialize+140 ← SystemProperties::AreaInit+128 ← __system_property_area_init+52 ← init PropertyInit+88 ← SecondStageMain+616 ← main+300 ← __libc_init`；`Reboot ending, jumping to kernel` | 致命点在 Android 属性区初始化，而非程序找不到、linker 启动失败或锁死。调用栈落在 bionic 属性区域映射/访问内部；T61e 未完成 PropertyInit 后续 |
| 外层回收 | `WAIT pid115 exited0 code0 signal1 waited_ms300`（`exited=0` 不是正常退出；外层观测 signal=1） | 真实 init 约 0.3 s 自行终止并被外层回收，未触发 10 s 超时；不复写为正常退出 0，也不以内部 fatal 日志的 signal 7 冒充外层 wait 原始枚举 |
| 外层收尾 | 清理 `apex`、`apex_tmpfs`、诊断文件系统与五个规范分区均返回 0；`HOLD` 后约 2 s `EXIT` 并出现预期 panic；无新 kernel Oops | 真实 init 失败被作为受控诊断结果保留，外层清理完成；bionic SIGBUS 未产生新内核 Oops 与此一致 |

**T61e 根因判断与证据限制：** AOSP 13 bionic 将属性区固定为 `PA_SIZE=128 KiB`；`map_prop_area_rw` 路径涉及 open/setxattr/ftruncate、`mmap` 为 `PROT_READ|PROT_WRITE`、`MAP_SHARED`，并通过 placement new 写属性区元数据；多个上下文初始化会触及写时页。在 tmpfs 承载这些文件且仅 1 MiB 空间的前提下，后备页写入遇到 ENOSPC 可表现为 **SIGBUS**。backtrace 正落在 `map_prop_area_rw`，且 T61f 只把 tmpfs 扩大到 64 MiB 后同类 SIGBUS 不再出现，构成强证据支持的正向验证。**没有实际 `statfs`/用量采样，所以不声称测得 tmpfs 已用满或精确到哪个页；也不把 SIGBUS 写成内核缺少必要功能。**

## 五、T61f 真机证据：越过属性区，真实 init 推进到属性服务启动

T61f 是近似单变量的正向对照：只改 `T61_INIT_BIG_DEV_TMPFS` 控制的私有 `/dev` tmpfs size（1 MiB → 64 MiB）。真实 init 自行打印的日志显著多于 T61e，以下仅摘录已脱敏的功能性事实，不发布完整控制台。

| 阶段 | T61f 真机脱敏证据 | 说明 |
|---|---|---|
| 子进程准备 | `CLONE mode=newns_newpid pid=110`，子 PIDNS `pid=1`；`START`、dup、`CHROOT`、`PRIVATE`、私有 DEV 与 PROC、`EXEC name=init pid1` 全成功 | 与 T61e 同类全隔离准备成功；外层新子进程为 PID 110，真实 init 在新 PIDNS 内为 1 |
| 约 4.791 s | `init: init second stage started!` | 再次由真实 init 进入第二阶段 |
| 约 4.792 s | `Failed to umount /debug_ramdisk: Invalid argument` | 同 T61e 良性告警，不是致命错误 |
| 约 4.912 s | `Using Android DT directory /proc/device-tree/firmware/android/` | 真实 init 已继续到读取 Android DT 配置的阶段；随后 `Init cannot set 'ro.boot.hardware' to 'mt6765': Read-only property was already set` 表示 DT 导入的只读属性已存在，重设为良性告警，不是致命失败 |
| 属性文件加载 | `Couldn't load property file '/system_dlkm/etc/build.prop': … No such file`、`'/vendor/default.prop'`、`'/odm_dlkm/etc/build.prop'` 缺失日志 | 这些可选路径当时返回 ENOENT，真实 init 记录后继续；不是最终致命点，不把它们写成 rootfs 整体缺失。未发布完整属性/序列等原始内容 |
| 真实属性处理 | 更新 `persist.traced.enable` 等；读取 product props，设置 `ro.config.ringtone` 等；`Setting product property ro.product.manufacturer to 'Xiaomi'`、设置 abi list `arm64-v8a` 等；`snet: Hiding sensitive props` | **T61e 未到达的属性处理路径在 T61f 已运行**；证明 bionic 属性区映射/写入推进成功，不仅是跳过 PropertyInit。具体属性全量值不发布 |
| 继续初始化 | `Failed to umount /second_stage_resources: Invalid argument`；`selinux: SELinux: Loaded file_contexts`；`init: Running restorecon...` | 清理告警非致命；已加载文件上下文并进入 restorecon 调用路径。只能写到这一观察边界：**不证明 restorecon 完成，不证明已加载/执行 Android SELinux 策略或进入 enforcing** |
| 唯一致命失败 | `init: start_property_service socket creation failed: Failed to bind socket 'property_service': No such file or directory`；随后 `init: InitFatalReboot: signal 6`；call trace `InitAborter/LogMessage → StartPropertyService(int*)+496 → SecondStageMain+1456 → main+300 → libc`；`Reboot ending, jumping to kernel` | **最终停止于属性服务 socket 创建/绑定阶段。** 此处 `signal 6` 是 init 自身 fatal/abort 路径日志；此前 T61e 的 SIGBUS 现象不再出现，也没有证据表明属性服务已经成功启动 |
| 外层回收与清理 | `WAIT pid110 exited0 code0 signal1 waited_ms400`；清理全 0；`HOLD → EXIT` 再按设计触发预期 panic，无新 kernel Oops | 真实 init 约 0.4 s 自行终止并被回收，未触发超时 kill；不是正常退出 0、不是常驻成功，外层留证与清理完成 |

**T61f 最终失败的直接原因与边界：** 两轮私有 `/dev` 都只由 tmpfs 与五个最小 mknod 节点构成，没有创建 `/dev/socket` 目录或相应套接字基础设施。`StartPropertyService` 尝试绑定名为 `property_service` 的 Unix socket 时返回 ENOENT（`No such file or directory`）；结合调用栈与最小私有 `/dev` 环境，私有 `/dev/socket` 目录缺失是最可能的直接原因。**这是待验证判断，尚未在真机测试 `mkdir /dev/socket` 或其他 socket 修复，不能写成已经通过 socket、属性服务已启动或 binder 服务可用。** 其他未记录的服务节点、权限与后续 init 阶段仍可能暴露新问题；目前只证明走到这里。

## 六、两轮对照与阶段结论

| 观察项 | T61d（前置真机成功，保留历史） | T61e | T61f |
|---|---|---|---|
| 运行对象 | 真实动态 `/system/bin/toybox true` | T61d 后另起真实 Android `/system/bin/init second_stage` | 同 T61e，仅私有 `/dev` tmpfs 扩至 64 MiB |
| 控制方式 | 自写外层 PID 1、受控 chroot、kmsg capture/diagnostics | 外层诊断 PID1；真实 init 在 new PIDNS+newns 内为 PID1；子 `/dev` 1 MiB | 同 T61e；子 `/dev` 64 MiB、其余逻辑不变 |
| 到达的真实 Android 路径 | runtime linker 动态加载依赖并完成 toybox `true`；仅缺生成 linkerconfig 回退警告 | `init second stage started!` → 属性区初始化 `PropertyInit/map_prop_area_rw` 触发 SIGBUS | second_stage → Android DT、属性文件/写入、加载 `file_contexts`、进入 restorecon → `StartPropertyService` bind |
| 最终结果 | 外层 `WAIT pid=114 exited=1 code=0 signal=0`：**正常退出，成功码0** | 外层 `WAIT pid=115 exited=0 code=0 signal=1 waited_ms=300`：init 致命退出，非成功 | 外层 `WAIT pid=110 exited=0 code=0 signal=1 waited_ms=400`：init 致命退出，非成功 |
| 严格结论 | 动态用户态程序可执行成功；T61d 自身未启动 Android init | 真实 init 第二阶段可执行并越过动态加载/入口，但私有资源不足止于 PropertyInit；不称 init 成功 | 有界资源与 socket 前提仍不完整；真实 init 推进更深后在服务启动失败，仍不是常驻 init 或 Android 启动 |

**阶段增量：** T61d 已证明真实 Android 13 动态程序能在受控只读根上完成执行；T61e/f 进一步证明真实 Android init 本身能被加载、进入 second_stage、读取 Android DT 和属性相关配置并走到 `StartPropertyService`。但 T61d 的正常退出 0 是 toybox 的历史成功，不能移花接木到 init；T61e/f 的 `signal=1` 与非零/非正常终态也不能写成成功启动。所有结论由两轮独立 boot 候选的完整回读、活动控制台及外层 WAIT/清理共同支持。

## 七、后续与并行编译状态

| 方向 | 当前只可报告为计划/待验证 |
|---|---|
| T61g（尚未实施/未上机验证） | 下一步拟在子私有 `/dev` 中创建 `/dev/socket` 目录后再真机验证真实 init；目标只是测试该直接失败点与继续推进到哪些真实初始化路径，**不预判一定成功、不预写属性服务可用或常驻 init 成功**。之后仍可能缺其他设备节点、SELinux 策略/enforce、属性权限、服务依赖或图形显示条件 |
| 隔离与写入安全 | 子进程仅在新建 PID/mount namespace 内为 PID1，同 root user namespace/caps，不能宣称强沙箱或绝对隔离。两轮未写真实 `super`/`userdata`/`metadata`、未格式化或写其他真实分区；`/sys` 继承但无证据其被写。仅写 boot，最终按约定保留 T61f 测试镜像 |
| T63 与 T62 显示基础（仅编译/链接） | T63 已合入 `main`（`d9f4119…`）：Rabbit DRM core 与 T62 MT6765 foundation 作为 builtin 进行离线编译/链接，报告零 warnings；**没有真机运行、刷写、点亮、显示/DSI/panel/backlight 或 suspend 验证证据**，不属于本报告的 T61e/f 真机结论，详细状态留给相应专门文档/记录 |

## 八、私有取证摘要（原文与二进制不发布）

| 真机轮次 | 产物/控制台完整性 | 私有取证摘要 |
|---|---|---|
| T61e | ELF 47,208 B `00fd9868…35a681`；gzip 17,718 B `2ee4759c…a81783`；boot 11,354,112 B `4bad21f1…8c9f3e00`；回读 `7cdbcba2…2d8d6087`；控制台 48,060 B/612 行 `445d89d5…fb9e54` | 对应 `expdb` 20,971,520 B SHA-256 `f869e31adb4ddc861492e2718b670784c8373a21b631ad8e17225c1fa08dd292` |
| T61f | ELF 47,232 B `4b942462…dba7407e`；gzip 17,738 B `362fbe32…e5a7ced`；boot 11,354,112 B `a95c5cf4…6c5f0a8`；回读 `ba970fce…212c3a8`；控制台 49,378 B/627 行 `ce95866f…15535e1ec` | 对应 `expdb` 20,971,520 B SHA-256 `f4167256b72f26e2e315971303097839d32bae0846f9450b02e87e3f9754937e` |

本文仅含脱敏后的功能标记、必要错误/调用栈与摘要；未附原始日志、完整属性转储、设备序列、UUID、私有备份路径或二进制。详细原始文件与生产/回滚工具留在私有环境。
