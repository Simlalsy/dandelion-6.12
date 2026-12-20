# T61k 真机里程碑 · 真实 init 在 enforcing 下完成域转换与 reexec，bootstrap linkerconfig、apexd-bootstrap 成功退出 0（2026-12-20）

**T61k 是真实 Android init 在受控内层 PID namespace、真实策略已加载且全局 enforcing 下的重大实机里程碑。** 取消真实只读 `system` 根挂载上的 `MS_NOSUID` 后，真实 init 不再遇到 T61j 的 `nosuid_transition` / bounded transition / `execute_no_trans` 拒绝，成功正常转为 init 域并 reexec，约 4.921583 s 记录 `init init second stage started!`。随后在 enforcing 下实际执行到属性/挂载命名空间初始化，**真实 init 启动的 bootstrap linkerconfig 与 apexd-bootstrap 均以 status 0 退出**；apexd 识别当前 flattened APEX、建立绑定挂载，真实 ueventd 也实际启动并解析配置。**仍不是完整 Android 启动，也未接管全局 PID1，更非成功常驻 init。**

这次成功之后仍有新的失败边界：`logwrapper: Cannot create parent ptty` 与 `update_linker_config … failed to execute linkerconfig: No such file or directory` 出现，init 最后可见输出停在约 5.703942 s；之后没有 `InitFatalReboot`、没有新 AVC denied、没有新 Oops，父外层也因 enforcing 无法再写 kmsg。内核约 7.937642 s 仍报外层诊断 PID1 退出触发预期 panic。**真实 init 精确退出原因/状态未知，不能写成已证某单因失败，也不能写已成功常驻。**

> **重要更正：** 此前 T61k 结果“未知”只是取证窗口问题，不是设备故障或 T61k 失败。用户离开、手机关闭/复位窗口时没有抓到 ADB；用户回来表示“好了，继续”后，Windows PnP 已见手机，但旧 ADB daemon 未列出设备，刷新（root kill/start-server）后 recovery 立即恢复可访问。当前 `boot` 分区仍是 T61k 候选，当前看到 recovery 是用户手动恢复窗口后取证，**不是 T61k 自动回返，也没有 bootloop 证据**。

## 一、结论、里程碑与严格边界

| 结论 | 真机直接证据 | 能说明什么 | 不能说明什么 |
|---|---|---|---|
| 取消 system 根 `MS_NOSUID` 后，真实 init 在 enforcing 下成功正常域转换/reexec | T61k 无 T61j 的 `nosuid_transition`、`security_bounded_transition`、`execute_no_trans` 拒绝，内核审计无任何 AVC denied 记录；真实 init `init second stage started!` 约 4.921583 s | T61j 的失败边界被单点挂载标志修改跨过；**根因指向只读 system 根上的 `MS_NOSUID` 阻止正常域转换，不是内层 PIDNS 永远无法运行真实后续 init，也不是内核缺 SELinux/策略无法加载** | 只读依旧，不能写 system 可写或策略被修改；无全局 PID1 接管、无完整 Android 启动 |
| enforcing 下真实 bootstrap linkerconfig 成功启动并正常退出 0 | 真实 init `starting service 'exec 1 (/system/bin/bootstrap/linkerconfig --target /linkerconfig/bootstrap)'`，SVC_EXEC pid4 uid/gid0 context default；`exited with status 0 waiting took 0.038000 seconds`，cgroup 清理成功 | enforcing 不只加载策略，真实 exec-type bootstrap 程序可实际运行并完成退出；显著超过 T61h `Could not get process context` 阻塞 | linkerconfig 仍有 VNDK APEX 缺失告警；status0 只证明该一次服务成功退出，不证明所有 linkerconfig 输出/后续挂载均就绪；后来 `update_linker_config` 仍失败 |
| enforcing 下真实 apexd-bootstrap 成功识别 flattened APEX、完成 bind mounts 并退出 0 | init 启动 apexd-bootstrap pid6 uid0/gid1000；apexd `Bootstrap subcommand detected`、`ActivateFlattenedApex`、`Scanning /system/apex`、逐项 `Bind mounting …`；`Service 'apexd-bootstrap' (pid6) exited with status 0 waiting took 0.186000 seconds`，清理成功 | 真实 Android APEX 管理程序在当前实机布局实际工作到 bootstrap 完成；不是仅解析文件、不是自写探针冒充，明显超过 T61h 的 `exec_start apexd-bootstrap` 失败 | 仅本次 bootstrap 模式成功退出；不表示全部 APEX 已激活、后续 apexd 常驻、zygote/UI 或 Android 完整启动。部分可选 overlay 路径 ENOENT 只是日志 |
| rc 解析广度与真实 ueventd 启动 | enforcing 下解析当前 init.rc 及 system/vendor/product 等大量配置；实际 `ueventd: ueventd started!`、Loaded file_contexts、解析 ueventd rcs/imports | 真实 init 的后续初始化链实际走到服务启动与配置解析；ueventd 确实启动 | zygote/bootanim/SurfaceFlinger 等仅出现在被解析定义中，不能写已运行；本次无明确 `Coldboot took` 日志，不补写冷启动完成；无 UI/framework 成功证据 |
| enforcing 的权限限制真实存在，但不再阻断域转换 | 无内核 AVC denied；仍有 `vendor/build.prop` 多项 `SELinux permission check failed`（vendor_init 写某些属性受限），cgroup/early-init EROFS/ENODEV 等环境限制 | 强制模式确实在约束属性设置等操作，不是禁用/假 enforcing；这些属性失败未立即阻止 init 到 bootstrap 服务 | 不写“运行过程零权限失败”或所有 android 属性已成功设置；策略未被修改，仍实际预置只读策略 |
| 后续 `ptty/linkerconfig` 失败与 init 输出停止，退出状态未知 | `Cannot create parent ptty`；`update_linker_config` early-init 失败 NX/ENOENT；随后两条正常 early-init processing action，最后 init 输出 5.703942 s；无 InitFatalReboot/新 AVC/Oops；约 7.937642 s 仅外层内核 panic | 到达新的未解决边界，需 T61l 定向诊断；父也受 enforcing 限制，不能观察到 WAIT/cleanup/HOLD | 不能定论真实 init 精确退出原因或状态；PTY节点/dev/ptmx/devpts、linkerconfig、vendor rc后续命令均是待查方向；不能写已证故障单因、常驻成功或自动回 recovery |

**范围纪律：** 运行的是真实 init `selinux_setup`，仍在自写静态诊断 PID1 所建的受控内层 PID/mount namespace 中；没有接管全局 PID1。真实 `system` 根仍只读，只取消 `MS_NOSUID`；真实 vendor/product 等仍 `MS_NOSUID`，私有 `/dev` 仍是 64 MiB tmpfs 与最小设备节点、`/mnt` 仍私有 RAM tmpfs、selinuxfs 在子命名空间内提供策略 load。未修改策略，只读实际预置策略；同 root user namespace/caps，非恶意代码完整沙箱。没有真实分区写证据，更非完整 Android 启动。

## 二、代码、专用宏与产物：只去掉 system 根只读挂载的 nosuid 标志

| 项目 | T61k 真机版本事实 |
|---|---|
| 代码状态 | `main=04656c76df1014b4c3fe1562e79a48f0fde86336` 已合并实现提交 `506faf4328b09cbea1015eccef60a3c093687e79`（+111 行） |
| 同一提交的范围 | 同时含尚未上机的可选 T62 全局 handoff 代码；真机使用 `t61k-allow-suid` 构建，启用 `T61_INIT_ALLOW_SUID`，**未启用/未运行可选 T62 全局接管**。根代理独立核对 ELF：无 T62 `HANDOFF` 字符串，存在 `T61K`/`T61I`/`T61J`/`T61E TIMEOUT` 标记 |
| 唯一挂载权限改动 | 只取消 `system` 根只读挂载的 `MS_NOSUID`；仍保留 `MS_RDONLY\|MS_NODEV\|MS_NOATIME`。其他 vendor/product/system_ext/odm 等只读挂载仍 `MS_NOSUID`；不是把根挂载改为可写或移除全部安全标志 |
| 真机启动模式日志 | `T61K MODE allow_suid system_nosuid=0 ro=1 nodev=1`；`T61I MODE selinux_setup wait_rounds150 timeout15000`；`T61K: PR_GET_NO_NEW_PRIVS=0`；`T61K: MOUNTINFO root_opts=ro,nodev,noatime nosuid=0 ro=1 nodev=1 noexec=0` |
| 保留的探针控制 | 保留 toybox 前段、私有 `/dev` 64 MiB tmpfs 及五节点、`/mnt` 私有 tmpfs、mkdir socket/pts/shm、私有 `/proc`、selinuxfs 挂载、fork 子 PIDNS 内层 PID1、`selinux_setup` argv、150 轮/15 s 上限与 `REAP_SKIP` 记录路径；旧 ELF 哈希保持 |
| 诊断 ELF | 51,088 B；SHA-256 `c2d278971955834317d62876a38916e00a0ff4c5ca9f8e62adeba3567d8f66ac` |
| gzip ramdisk | 19,317 B；SHA-256 `08a7457de5c8ed61ebdb6bfd28cd7dd5488c0030e9b35e3d9dd3ce0910bbf1d3` |
| boot 候选 | 11,356,160 B；SHA-256 `2f5a16a09328e8afbd2abbfe78c3e7e2b04b395b08ab10a31aac36af19cf623d` |
| 离线验证 | 通用 boot 验证器 11 项 PASS；QEMU 四官方组与 fake-init 回归 PASS。离线回归不替代下述实机审计/服务结果 |

## 三、取证窗口更正、写入与设备真实状态

| 项目 | 真机实证或更正 |
|---|---|
| 此前为何未知 | T61k 完成后用户离开，手机关闭/复位窗口使 ADB 没抓到日志；此前约 460 s 无 ADB 是窗口/工具状态，不足以推断 T61k 故障、bootloop 或已自动恢复。不能把未知写进结论 |
| 如何恢复取证 | 用户回来说“好了，继续”后，Windows PnP 已见手机，但旧 ADB daemon 没有列出设备；root 执行 kill/restart ADB server 刷新后 recovery 立即可访问。恢复取证不是手机自动回返，也不是换机/重新刷入 |
| 当前运行环境 | 当前看到的是用户手动恢复的 recovery 窗口，可访问后立即只读抓取完整新日志；uptime 约 29 s 后约 50 s 的读数与 `reboot_longkey`、pstore 空相符。工具未连续观察中间重启次数，不能声称 T61k 自动 reboot 到 recovery |
| 写入与最终保留 | 完整写入预测=实际 **`ad874d11ea756e33ac91c971b0d162a57c9f451d1de3884caa54643dede7c11f`**；写入后完整回读相同，当前只读回读仍是 T61k boot 候选，未还原 `boot`，按约定保留供后续检视/恢复 |
| 保护分区 | 原 `recovery`=`4d39e59f…`、`vbmeta`=`0038b749…` 基线原样未改；只写 boot，无格式或其他分区写证据 |
| 失败现场 | pstore 空；能取回的是新活动控制台与 expdb，不能依赖 pstore 还原父/子最终状态。用户手动恢复窗口后方可取证，不能写自动恢复或稳定常驻 |
| 私有 `expdb` 快照 | 20,971,520 B；SHA-256 `6bc0d43ec6a500e87b9248e1b4e9b209307f947dc7070f3d2192f63b3efa0b95` |
| 私有活动控制台 | 72,624 B、912 行；SHA-256 `9d86a609eb1a29e60a4ff3d2f58136317fdf024139fec305d541a10d4d1c2ea8`；原始日志完整保留，根代理逐行实读，本文只摘录脱敏结果 |
| 验证器边界 | 通用 `t57-console.py` 对 T61k **exit1：missing/ambiguous `HOLD pid1`**，不能写 validator PASS，也不能据此写 cleanup 全0或 HOLD 成功。原因见后文外层 enforcing 限制；核心结论取多源内核/init/服务实据 |

## 四、真机前半程：域转换正确、策略保持 enforcing、bootstrap 服务成功

| 顺序/时间 | 真机脱敏证据 | 解释与边界 |
|---|---|---|
| toybox 前段 | 真实动态 toybox 子探针仍正常退出 0（原日志约 line547） | T61k 保留并复验 T61d 历史成功；该退出 0 是 toybox，不是真实 init 退出或 Android 启动 |
| T61k 模式/入口准备 | `T61K MODE allow_suid system_nosuid=0 ro=1 nodev=1`；`T61I MODE selinux_setup wait_rounds150 timeout15000`；`CLONE newns_newpid pid116`；内层 `START pid1 newpid1 dup1/dup2`；chroot、PRIVATE、socket/pts/shm mkdir、DEV五节点、PROC、`/mnt` tmpfs、selinuxfs 全部成功；`EXEC` 真实 init | 保持此前已验证的受控内层命名空间与私有资源；外层是自写诊断 PID1，toybox/真实 init 均为其受控子进程。MOUNTINFO 实证只读 `ro=1`、`nosuid=0`、`nodev=1`、`noexec=0` |
| 真实策略加载/enforcing | init `Opening SELinux policy`；可选 fs-verity keyring/APEX Sepolicy 告警同前，未阻断接受；`Loading SELinux policy` 后内核输出 unknown class/permission 警告；audit type1403 `lsm=selinux res=1`、`Loaded file_contexts`、`stat /dev/selinux` ENOENT 告警；audit type1404 `enforcing=1 old_enforcing=0 … enabled=1` | 真实策略加载接受与全局 enforcing 再次实证，不是仅 T61j 偶然快照；实际预置策略未修改。部分未定义权限/可选路径告警未阻止正常域转，不写无任何告警 |
| 域转换与 reexec | **无 T61j 的 `nosuid_transition`、`security_bounded_transition`、`execute_no_trans` 拒绝；整份本次控制台无任何内核 AVC denied 记录。** 约 4.921583 s 真实 init 输出 `init: init second stage started!` | 取消 system 根 `MS_NOSUID` 后，受控内层 PIDNS 中的真实 init 成功正常域转/reexec 后续入口；这是 T61k 的核心突破。T61j 的负证据仍真实，但其阻塞根因指向挂载 nosuid 标志，不是内层 PIDNS 不可挽救或策略不能加载 |
| enforcing 下属性路径 | 使用 Android DT `/proc/device-tree/firmware/android/`；`ro.boot.hardware=mt6765` 已由 DT 导入的只读属性提示良性；缺 `/system_dlkm/etc/build.prop`、`/vendor/default.prop`、`/odm_dlkm/etc/build.prop` ENOENT；vendor props 多项权限检查失败；部分 product props 成功、`snet: Hiding sensitive props`；`/second_stage_resources` umount EINVAL 良性；`Loaded file_contexts`、`Running restorecon...`；stat `/dev/block`、`/dev/dm-user`、`/metadata` 等 ENOENT 告警 | enforcing 真正参与属性/上下文路径；私有最小 `/dev` 与无真实 data 挂载下的 stat 告警只描述该环境路径未读到，不证明这些路径在真实系统缺失。没有内核 AVC denied 不等于无权限失败：`vendor/build.prop` 的 `Do not have permissions to set … SELinux permission check failed` 是 vendor_init 属性限制，未立即阻止 init |
| 属性 socket/挂载命名空间 | `Created socket '/dev/socket/property_service' …`；`SetupMountNamespaces done`；`Forked subcontext for 'u:r:vendor_init:s0' with pid 3` | 继承 T61g/h 真实进展并在 enforcing/成功域转后继续成立；fork 日志证明进入子上下文路径，仍不表示已运行所有 vendor services |
| rc 解析广度 | 实际解析 `/system/etc/init/hw/init.rc`、system/system_ext/vendor/product 等大量配置，含 zygote、bootanim 等定义 | 仅证明真实 init 读到这些服务定义；无 zygote/bootanim/SurfaceFlinger/UI 启动成功证据，解析不等于运行 |

### 4.1 真实 init 日志中的权限/环境限制（不掩盖）

| 观察 | T61k 实际日志/结果 | 边界 |
|---|---|---|
| vendor_init 属性权限 | `vendor/build.prop` 中多项 `Do not have permissions to set … SELinux permission check failed`，例子包括 `persist.device_config.activity_manager.use_compaction`、`ro.mtk_cam_stereo_camera_support`、`ro.telephony.sim.count`、`persist.traced.enable`、`ro.adb.nonblocking_ffs`、`persist.vendor.recovery_update`、`ro.com.android.mobiledata` | 这些是真实策略/属性权限限制的 init 日志，不是内核 AVC denied 行；不应写“完全没有权限拒绝”或所有 vendor 属性生效。未立即致命，真实 init 继续到 bootstrap 服务成功 |
| SetupCgroups/early-init | 同 T61h 类的 libprocessgroup 限制：cpuset cgroup 挂载 `No such device`、memory optional 未挂、schedtune `Invalid argument`；early-init 对 `/acct/uid` mkdir 返回 EROFS | cgroup 配置与只读挂载环境仍不完整；这些限制当时未立即阻止后续 linkerconfig/apexd 服务，但不能写全部 cgroups/挂载正确或后续不会受影响 |
| SELinux 告警 | 策略加载时 unknown new classes/permissions 警告、策略能力列表同前；`stat /dev/selinux` ENOENT；vendor属性检查失败 | 策略被接受并 enforcing 已由 audit/AVC-free成功转域和服务执行验证；告警仍是兼容性/权限边界事实，不推断根本无害或全部规则适配 |

## 五、重大成功一：enforcing 下真实 bootstrap linkerconfig 服务 status0

| 顺序 | T61k 脱敏实据 | 严格结论 |
|---|---|---|
| init 发起服务 | `init: starting service 'exec 1 (/system/bin/bootstrap/linkerconfig --target /linkerconfig/bootstrap)'...` | 这不是外层自写程序手动调用；是真实 init 在 enforcing、已进入 second-stage 后解析/执行其 service/action 结果 |
| SVC_EXEC 等待 | SVC_EXEC pid4（uid0/gid0+0、context default）started/waiting | 真实子服务确实启动；此成功不同于 T61h `Could not get process context`，说明正常域转后 exec-type 服务上下文可用 |
| linkerconfig 告警 | `Unable to access VNDK APEX at path: /apex/com.android.vndk.v33: No such file or directory` | 程序实际打印告警，不写无警告或所有 APEX 已可用；但告警未阻止本次服务退出成功 |
| 成功退出 | `Service 'exec 1 (/system/bin/bootstrap/linkerconfig --target /linkerconfig/bootstrap)' (pid4) exited with status 0 waiting took 0.038000 seconds`；init 发 SIG9 进程组时已退出，cgroup 成功清理 pid4 | **真实 Android bootstrap linkerconfig 程序在 enforcing 下实际启动并正常退出成功码0。** status0/耗时是 init 的观察，不表示永久常驻或后续 `update_linker_config` 必成功；耗时仅实测不用于性能比较 |

## 六、重大成功二：真实 apexd-bootstrap 建立 flattened APEX 绑定并 status0

| 阶段 | T61k 脱敏实据 | 解释与边界 |
|---|---|---|
| 启动 apexd-bootstrap | 真实 init `starting service 'apexd-bootstrap'...`；SVC_EXEC pid6（uid0/gid1000、context default） | 成功越过 T61h 的 process context 阻塞，在 enforcing 下真实启动 Android APEX 守护程序 bootstrap 模式 |
| 识别布局/扫描 | `apexd: Bootstrap subcommand detected`；`ActivateFlattenedApex`；`Scanning /system/apex` | 当前实机是 flattened/exploded APEX；apexd 实际进入相应激活路径，不仅是从前只读发现或自写绑定 |
| 实际绑定 | 日志逐项 `Bind mounting /system/apex/com.android.* onto /apex/com.android.*`，包括下节全部条目；另有 vndk.current→`/apex/com.android.vndk.v33` 专门映射 | 真实 apexd 在子 mount namespace 建立 APEX 绑定，是实际服务执行的内核挂载结果；不写真实 system 可写，不改真实分区，不是外层手工替 apexd 完成 |
| 可选目录缺失 | `/system_ext/apex`、`/product/apex`、`/vendor/apex` 不存在 ENOENT 仅日志 | 仅说明这些可选路径本次未读到，不能推断系统损坏或全部 APEX 缺失；不阻止 bootstrap 服务退出0 |
| 成功退出 | `Service 'apexd-bootstrap' (pid6) exited with status 0 waiting took 0.186000 seconds`，成功清理 | **真实 apexd-bootstrap 完成 bootstrap 激活并正常退出成功码0，重大超越 T61h。** 仅本次 bootstrap 成功，不等于全部 Android APEX 服务/zygote/UI启动完成 |

### 6.1 本轮日志逐项绑定条目（按 init/apexd 脱敏日志）

| 组别 | 实际日志列出的 APEX 名称/目标 |
|---|---|
| 框架/系统服务等 | `com.android.adbd`、`com.android.adservices`、`com.android.appsearch`、`com.android.art`、`com.android.btservices`、`com.android.cellbroadcast`、`com.android.conscrypt`、`com.android.extservices`、`com.android.i18n`、`com.android.ipsec` |
| 媒体/网络/统计等 | `com.android.media`、`com.android.media.swcodec`、`com.android.mediaprovider`、`com.android.neuralnetworks`、`com.android.ondevicepersonalization`、`com.android.os.statsd`、`com.android.permission`、`com.android.resolv`、`com.android.runtime`、`com.android.scheduling` |
| 其余及专门映射 | `com.android.sdkext`、`com.android.tethering`、`com.android.tzdata`、`com.android.uwb`、`com.android.wifi`；以及 `vndk.current` 绑定映射到 `/apex/com.android.vndk.v33`。以上名称是强制程序实际打印的成功绑定记录，不扩展为对应 APK 内所有服务已启动，也不把列表外未列项写成成功 |

## 七、ueventd 实际启动与证据缺口

| 实际证据 | 能得到的结论 |
|---|---|
| `init: starting service 'ueventd'...`；`ueventd: ueventd started!`；Loaded `file_contexts`；解析 system/vendor ueventd rc 与 imports | 真实 ueventd 服务在 enforcing、成功域转后被实际启动并读配置；不是自写模拟、不是仅 rc 文本出现 |
| `/odm` 或 vendor ueventd 路径、`/ueventd.mt6765.rc` 缺失 ENOENT 等仅日志 | 仅描述部分可选路径未读到；不推断全部设备节点/驱动成功，也不夸成致命失败 |
| 本次控制台到结束没有 T61h 的 `Cannot get SELinux label … /dev/null No data available` 项；也**没有明确 `Coldboot took` 日志** | 不写旧标签错误必然重现，也不补写“冷启动完成”或编造耗时；只能如实陈述 `ueventd started` 与配置解析证据。设备/驱动/显示/网络就绪未验证 |

## 八、最后可见阶段：ptty 与 update_linker_config 失败，随后输出中断

| 时间/顺序 | T61k 真机脱敏日志 | 可确定性 |
|---|---|---|
| bootstrap 服务成功之后 | `logwrapper: Cannot create parent ptty` | 实际出现 PTY 创建失败告警；可能是缺少 `/dev/ptmx`/devpts 未挂或最小私有 `/dev` 不足，但未定论，不写已定位单因 |
| early-init 命令 | `init: Command 'update_linker_config' action=early-init (/system/etc/init/hw/init.rc:75) took 2ms and failed: failed to execute linkerconfig: No such file or directory` | 这是 init 自身记录该 action 失败及耗时 2 ms；bootstrap linkerconfig 前一个服务已成功退出0，不把两者混为一次程序失败。精确原因/是否其他命令连锁尚未知 |
| 后续仍有输出 | `processing action (early-init) from (/init.environ.rc:2)`；`processing action (early-init) from (/vendor/etc/init/hw/init.mt6765.rc:9)` | early-init action 并未在两条命令后立刻全部消失；init 继续处理到至少该处，不能写它在前一个失败点已明确 fatal |
| 最后 init 日志 | 约 5.703942 s 是本控制台最后 init 输出 | 这是观测到最后输出的时间，不等于已证 init 在此刻退出；之后无任何 init 输出 |
| 失败现场缺口 | 之后无 `InitFatalReboot`、无新 AVC、无新 kernel Oops；pstore 空 | 没有真实 init 自杀日志、退出码或子进程 WAIT；不能把未知退出写成已证某命令直接导致 fatal，也无法确认它是否进入稳定挂起 |
| 外层内核事件 | 约 7.937642 s `Kernel panic - not syncing: Attempted to kill init! exitcode=0x00000000`，PID1 Comm init、内核 `#69` | 这是外层自写诊断 PID1 的退出触发预期 panic，不是真实 init 在 SetupSelinux fatal 的旧模式。外层设计等待15 s，但约3.4 s即panic；合理推断真实 init 约5.9 s先退出，外层随后退出触发该 panic；**真实 init 精确退出原因/状态未知，不能当作已观察 WAIT/子状态** |
| 为何父日志缺失 | enforcing 下外层自写 PID1 也是 kernel SID，后续写 `/dev/kmsg` 被拒/能力受限 | 不能看到 T61E WAIT、REAP、cleanup、HOLD；不能写 cleanup全0、HOLD成功或 validator PASS。已确认的是内核 panic、当前 boot 分区仍候选、用户手动恢复 recovery 后抓到新日志 |

**T61l 可检验方向（计划，不预写结果）：** 针对 `Cannot create parent ptty` 检查子环境 PTY 设备/文件系统（如 `/dev/ptmx`、devpts），理解 `update_linker_config` 为何在 bootstrap linkerconfig status0 后仍找不到可执行路径，以及 `/vendor/etc/init/hw/init.mt6765.rc` early-init 后续命令。以上均为候选原因/调查方向，尚无单因定位或 T61l 成功结果；先保留并检视 T61k 原文，不编造未知退出状态。

## 九、T61j → T61k 直接对照：为何这次真实 init 跨过 T61j 负边界

| 维度 | T61j（历史负对照） | T61k（本次重大成功） |
|---|---|---|
| system 根只读挂载 | 仍有 `MS_NOSUID`；真实策略对 kernel→init 返回 `nosuid_transition`、bounded transition 与 `execute_no_trans` 拒绝 | 仅取消 system 根 `MS_NOSUID`；仍 `MS_RDONLY\|MS_NODEV\|MS_NOATIME`，MOUNTINFO `ro=1,nodev=1,nosuid=0` |
| 其他环境 | 私有 `/dev`、`/mnt`、selinuxfs、内层 PIDNS、selinux_setup | 保留同类私有 dev/proc/mnt/selinuxfs、内层 PIDNS、selinux_setup、150轮/15s；未启用同一提交可选 T62 handoff |
| 策略接受/enforcing | 已加载接受，audit res=1、enforcing=1 old0 | 同样真实接受且 enforcing；仍为实际预置只读策略，无修改 |
| 域转换/reexec | AVC 拒 `nosuid_transition`、bounded transition、`execute_no_trans`；init `execv("/system/bin/init") failed: Permission denied`、SetupSelinux fatal | 无这些拒绝、无任何内核 AVC denied；真实 init 正常进入 `init second stage started!`，随后 enforcing 下属性/挂载路径继续 |
| 后续真实服务 | 未到 second-stage rc/服务，策略生效后父也受限，最终 panic | 已实际启动 bootstrap linkerconfig/apexd-bootstrap 并 status0，解析大量 rc、启动 ueventd；随后另有 ptty/linkerconfig 失败、输出停止，父同样受限所以未知退出与清理不可声称 |
| 历史定位 | 策略加载/enforcing 的强证据，但为内层 SID/转换拒绝的负实验；旧报告的“仅 PIDNS 无法正常转换”理解需由 T61k 更正为 system 根 `MS_NOSUID` 是关键挂载边界 | **受控真实 init 在 enforcing 下域转换、reexec 与 bootstrap 服务的重大成功里程碑；仍非完整 Android 启动、未接管全局 PID1、非成功常驻。** |

**解释更正：** T61j 报告条目仍作为当时真实原始证据保留，不改旧报告；但 T61k 在同一类内层 PIDNS 与真实策略下，仅去 system 根 `MS_NOSUID` 即不再出现转换 AVC 且成功进入 second stage。因此不能由 T61j 推断“内层 PIDNS 本质上永远无法域转”或“必须等全局 PID1 才能过”；更准确根因是 **system 根挂载的 `MS_NOSUID` 阻止正常 nosuid-related domain transition/reexec**，T61k 单点修改已获实机正证。后续真实 init 接管全局 PID1 是否另有收益属独立计划，未由 T61k 验证/启用。

## 十、发布结论与仓库边界

| 项目 | 当前可发布结论 |
|---|---|
| 真正成功 | 在 enforcing、受控内层 PIDNS 下真实 init 完成正常域转换/reexec 到 second stage；真实 bootstrap linkerconfig status0；真实 apexd-bootstrap 完成 flattened APEX 绑定并 status0；实际启动 ueventd、解析大量真实 rc。相对 T61h 的 process-context/apex bootstrap 失败是重大突破 |
| 严格未完成 | 无 zygote/SurfaceFlinger/bootanim/UI/framework 成功证据；无完整 Android 启动，无全局 PID1 接管；真实 init 后续输出停止且精确退出原因/状态未知，未能证明成功常驻；bootstrap linkerconfig status0 不等于后续 update_linker_config 成功；ueventd started 不等于 Coldboot完成/所有设备正常 |
| 安全与易失性 | 只读真实策略未修改；system 根仅去 NOSUID 仍只读 NODEV NOATIME；其他真实挂载仍读只且 NOSUID。全局 enforcing 仅本次启动，复位 recovery 清除，重启需重载；私有 RAM mounts、同 userns/caps 非恶意代码沙箱，无真实分区写证据 |
| 取证诚实性 | T61k 未知历史是窗口/旧ADB daemon，不是故障/失败/自动回返；当前 boot 仍 T61k，用户手动恢复recovery后只读抓日志。validator exit1 missing/ambiguous HOLD pid1，非PASS；父后续日志/cleanup不可声称，pstore空，仅新console保留 |
| 脱敏范围 | 本文不含原始日志、完整策略/rc 内容、设备序列/UUID、私有路径/备份或二进制；仅大小、摘要、脱敏标记与真实结果。本次文档发布不运行 ADB/QEMU/构建，不修改代码或旧报告；保留 T61k boot供后续检视，T61l另测未预写成功 |

**最终一句话：T61k 真正确立了受控内层命名空间、真实策略 enforcing 下 Android init 的正常域转换/reexec 与服务执行里程碑——bootstrap linkerconfig 与 apexd-bootstrap 都实际退出 0，这不是模拟、不是仅离线。它也通过单点去 system 根 `MS_NOSUID` 更正了 T61j 对根因的理解。但随后 ptty/update_linker_config 失败、init 输出停止与未知退出状态、父日志缺失都清楚保留了边界：T61k 仍不是完整 Android 启动、不是成功常驻 init，也不能写自动恢复或已验证 T61l。**
