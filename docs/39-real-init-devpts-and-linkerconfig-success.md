# T61l 真机进展 · 私有 devpts/ptmx 成功，enforcing 下真实 ueventd 完成冷启动、普通 linkerconfig 生成并更新成功（2026-12-20）

**T61l 在同一受控内层 PID/mount namespace、真实策略加载且全局 enforcing 的实机路线取得新的直接成功证据。** 新增私有 `/dev/pts` devpts 与 `/dev/ptmx` 字符节点后：探针 `T61L: DEVPTY mount=0 ptmx=0 open=10` 证明挂载、节点与真实打开成功；T61k 的 `logwrapper: Cannot create parent ptty` 消失；真实 `ueventd` 启动并实际记录 `Coldboot took 0.336 seconds`；**真实 init 普通动态 linkerconfig 被实际执行，6.072918 s 生成 `/linkerconfig`（含 mounted APEX modules info），6.074089 s `update_linker_config` 126 ms succeeded。** 这补上了 T61k 该阶段的 PTY 阻塞，不能用“缺 runtime 库/二进制”解释旧 ENOENT。

**T61l 后来静默且自动复位至 recovery，仍不是完整 Android 启动，也未证成功常驻 init。** 最后 init 可见输出为约 6.088435 s 的 `/vendor/etc/init/hw/init.mt6765.rc:9` early-init processing action；之后无任何 init 输出、无 `InitFatalReboot`、无新 AVC、无 Oops；约 8.234252 s 内核仅见外层自写诊断 PID1 退出触发 `Attempted to kill init` panic。外层受 enforcing 限制无法记录 WAIT/cleanup/HOLD；推断内层真实 init 约 6.23 s 已先终止，但**其退出原因、是正常退出还是信号、退出状态均未知**。最后日志来自 vendor rc:9，不等于它导致退出。T61l 是重大服务/引擎成功，不是已证稳定常驻、zygote/UI 或 Android 已启动。

## 一、T61l 成功增量、限制与证据强度

| 结论 | 真机直接证据 | 能说明什么 | 不能说明什么 |
|---|---|---|---|
| 私有 devpts/ptmx 已正确提供，PTY 打开成功 | `T61L: DEVPTY mount=0 ptmx=0 open=10`；T61k 的 `Cannot create parent ptty` 不再出现 | `T61_INIT_DEVPTY` 的 devpts 挂载、ptmx mknodat、raw open/close 自检真机全成功，修复了 T61k 暴露的直接 PTY 不足 | `open=10` 是本进程自检 fd，不是持久 PTY 服务/终端功能验证；不能把 QEMU fake-open 的 fd10 当宿主或真机同一对象。未证 UI/输入等使用 PTY 正常 |
| 真实 ueventd 完成冷启动阶段 | `ueventd: ueventd started!`、读配置与 `ueventd: Coldboot took 0.336 seconds` | 真实 init 启动的 ueventd 实际完成本次 coldboot；比 T61k 只有 started/配置解析、无完成日志更进一步 | 不等于全部设备驱动/权限正常；同时有真实 AVC denied（见下），不写零拒绝，不等于 UI/外设全就绪，也不将耗时作性能比较 |
| enforcing 下普通动态 linkerconfig 真实执行成功并生成配置 | `init: linkerconfig generated /linkerconfig with mounted APEX modules info`（6.072918 s）；`init: Command 'update_linker_config' action=early-init (/system/etc/init/hw/init.rc:75) took 126ms and succeeded`（6.074089 s） | bionic `update_linker_config → GenerateLinkerConfiguration → logwrap_fork_execvp → posix_openpt("/dev/ptmx")` 的 PTY 前置满足，实际普通 linkerconfig 被运行并生成含 mounted APEX modules info 的配置，init 确认更新成功 | T61k 的 `failed to execute linkerconfig: No such file or directory` 不是缺真实二进制/动态库；但生成成功不保证之后全部服务/zygote/UI 能启动，更不证明 Android 已启动或稳定常驻 |
| T61k 的 enforcing 真实服务链在本轮再次成立 | 同轮日志重现 T61K 模式、策略审计/全局 enforcing、`init second stage started!`、真实 bootstrap linkerconfig pid4 status0、apexd-bootstrap pid6 status0/约25个 flattened APEX 绑定、大量 rc 解析等 | T61k 成功不是偶然旧日志；T61l 为新 boot、新重启、新控制台，真实执行策略/服务可重复 | 不把 T61l 自动复位写成 init 自行正常完成/稳定；未证所有 APEX 常驻、全部服务或 Android 框架可用 |
| T61l 后续静默退出原因未知 | 最后 init 输出 6.088435 s；之后无 init 输出/InitFatalReboot/新 AVC/Oops；8.234252 s 仅外层 panic；pstore 空 | 可确定它到过 linkerconfig 生成成功与后续两条 early-init action，之后观测中断；外层 panic 是已有有界诊断设计触发复位 | 不能定论 inner 正常退出、信号终止或某命令致命；不能把 vendor rc:9 当已证根因，不能写 T61m 预判结果、自动修复、常驻或完整 Android 启动 |

## 二、代码与产物：独立 PTY 宏只补最小私有 devpts/ptmx

| 项目 | T61l 事实 |
|---|---|
| 代码提交 | 实现提交 `d8ab8af35a3427f77e435c7a4f822edbaaeeeae2`，`feat(t61l): mount private devpts and create dev ptmx`；仅改 `scripts/user-storage-init.c`，+18 行；本文仅发布对应已核实的脱敏实证，不另行改代码、ADB 或构建，也不声称本发布提交包含该代码变更 |
| 独立宏行为 | `T61_INIT_DEVPTY`：在既有私有 `/dev` tmpfs 内挂 `devpts` 到 `/dev/pts`，flags 0，data `mode=0620,ptmxmode=0666,gid=5`；`mknodat` 创建 `/dev/ptmx`，`S_IFCHR\|0666`，device `0x502`=（5<<8）\|2；随后 raw `open("/dev/ptmx")` 自检成功即 close |
| 保留的 T61k 基座 | 私有 `/dev` tmpfs 64 MiB 与最小节点、`/mnt` tmpfs、selinuxfs、子 PIDNS、`selinux_setup`、150轮/15 s、`REAP_SKIP` 逻辑不变；仍只去 system 根 `MS_NOSUID`，真实 `system` 保持只读；没有其他 runtime/策略/真实分区改动，旧 ELF 哈希保持 |
| 关于 open fd=10 | 真机日志 `open=10` 只是当前探针进程 raw open 返回 fd 并马上 close 的自检读数，不保证后续进程同 fd，也不表示已提供持久 PTY。QEMU fake-open 的 fd10 属宿主 QEMU 环境，只用于离线控制流回归，不等同真机证据 |
| 诊断 ELF | 51,656 B；SHA-256 `3b27f4594d5b4d2af33f2cbe20f979018d1b3566a70a9b0ca833498f64cc20e0` |
| gzip ramdisk | 19,517 B；SHA-256 `43eff5b6eacd3c166d101757bffffee9eaa2518acfbd7c51e9d1d38d7460ce57` |
| boot 候选 | 11,356,160 B（5545 blocks）；SHA-256 `cc6fa6f46a062164241a73fa830238c81c695f3e095e9135a5c6e0546062b1e6` |
| 离线验证 | `verify-boot-ramdisk` 11 项 PASS；QEMU 官方四组与私有 fake-open 等回归 PASS，T61k 旧哈希保持。离线结果只验证控制流，不替代本节真机挂载/打开与 init 成功日志 |
| ELF 范围核对 | 根代理独立检查无 T62 `HANDOFF` 字符串；含 `T61L DEVPTY`、`T61K MODE`、`T61J MOUNT`、`T61E TIMEOUT` 标记。T61l 是受控诊断构建，不是切到可选全局 handoff/全局 PID1 接管 |

## 三、写入、重启、最终 boot 与取证边界

| 项目 | T61l 实测 |
|---|---|
| 完整写入回读 | 预测=实际 **`4e54d984755bbc9199fe7008eee27374b1702ee97509ae408a386b6d2d5261d0`**；完整 boot 回读核验一致 |
| 复位后首次重新看到 | 2026-12-20 18:20:20.869+08 重启，约 2.5 s 后断开；首次重新看到为启动后 105 s，停在 recovery，读数约 7.38 s uptime、`reboot_longkey`、pstore 空 |
| 自动复位性质 | T61l 启动后保留自身 boot；后续外层诊断 PID1 退出触发内核 panic，设备因此自动复位回 recovery，原始活动日志得以抓取。**这是外层 panic 后复位，不是真实 init 正常完成/主动恢复，也不是系统稳定常驻或 Android 已启动。** 与 T61k 用户手动恢复窗口的情况不同 |
| 当前 boot/保护分区 | **当前仍保留 T61l 测试 boot，未恢复**；`recovery`、`vbmeta` 回读保持原基线未改。原 recovery=`4d39e59f4585e7bbfc846631ccb45b5bb116a2d551744c3e89f6560f484bd551`、vbmeta=`0038b749ffee172a32bdb03e52804ba4507ce072cac36f9a63d5adfa7c76a606`；只写 boot，无其他分区或真实 system 写证据 |
| 私有取证快照 | `expdb` 20,971,520 B；SHA-256 `be0efda8f8cb90613df2dc69526bdc180100ee432d16fc2c399541e76eb4fc21` |
| 私有活动控制台 | 73,310 B、917 行；SHA-256 `75768f4bceb8f925b6a5ee7de5819341bf9c3f58a790ebaf706c340fdf01bc6f`；原文件保留，本文只发布脱敏读数/标记 |
| 通用 validator | **exit1：missing/ambiguous `HOLD pid1`，不是 PASS。** enforcing 后外层自写 PID1 为 kernel 域，后续 `/dev/kmsg` 写/能力被拒，T61E WAIT、REAP、cleanup、HOLD 日志缺失；不能写 cleanup全0、HOLD 成功或预期清理已完成。结论改由内核审计、init/服务输出、内核 panic 与根代理逐行核对原控制台支撑 |
| 易失状态与边界 | 全局 enforcing 仅本次启动，复位 recovery 后清除，重试须新候选重新加载真实预置策略；未修改策略。真实 system 仍只读、仅去 `MS_NOSUID`；私有 RAM mounts 同 root userns/caps，非恶意代码沙箱；pstore 空，失败现场靠活动控制台保留 |

## 四、真机成功链复现：T61l 在 enforcing 下走到真实服务与引擎

以下均为 T61l 新 boot 当轮日志；T61k 的旧证据只作对照，不把旧轮行回填成 T61l。

| 阶段 | T61l 当轮实际读数/结果 | 意义 |
|---|---|---|
| 真实只读挂载标志 | `T61K MODE allow_suid system_nosuid=0 ro=1 nodev=1`；`PR_GET_NO_NEW_PRIVS=0`；ROOT opts `ro,nodev,noatime`、`nosuid=0 ro=1 nodev=1 noexec=0` | 保持 T61k 只去 system 根 `MS_NOSUID` 的只读策略，无新的策略/权限放宽宏 |
| 真实策略/转换 | real `selinux_setup` 接受实际预置策略，audit enforcing `1 enabled1`；`init second stage started!`；无 T61j 的转换拒绝重演 | 真实全局 enforcing 与正常域转/reexec 在 T61l 复现；T61j 历史根因仍由 T61k 的 system 根 nosuid 标志更正 |
| enforcing 真实权限边界 | `vendor/build.prop` 多项 SELinux 权限限制 warning 仍出现；随后 Created property_service socket、`SetupMountNamespaces done`、fork `vendor_init` | 没有写零权限告警；属性限制未阻断到服务初始化；socket/挂载命名空间/子上下文在 enforcing 下再次成立 |
| rc 与 bootstrap linkerconfig | 解析大量真实 init.rc/system_ext/vendor/product 配置；真实 init 启动 bootstrap linkerconfig pid4，exited status0 | T61k 成功服务链重现；解析 zygote/bootanim 等定义不证明其运行 |
| 真实 apexd-bootstrap | pid6 实际启动/退出 status0，bootstrap 模式激活 flattened APEX，日志列出约25个 `com.android.*` 目录及 vndk.current 专门映射绑定到 `/apex`，含 runtime/vndk.v33 | T61k 的 APEX bootstrap 成功在 T61l 再次成立；不写全部 APEX 常驻或框架启动 |
| 新增 PTY/ueventd/linkerconfig | 见下两节：DEVPTY 全成功、ueventd Coldboot0.336 s、普通 linkerconfig generated/update succeeded | T61l 新增核心突破在于解决 T61k 实际 ptmx/devpts 阻塞，使真实引擎成功执行；仍受上表记录范围约束 |

## 五、T61l 直接成功一：私有 PTY 修复与 ueventd 完成 Coldboot

| 观察 | T61l 真机证据 | 解释与边界 |
|---|---|---|
| DEVPTY 自检 | `T61L: DEVPTY mount=0 ptmx=0 open=10` | devpts 挂到私有 `/dev/pts`、ptmx 字符节点创建、raw open/close 都成功；`mount=0/ptmx=0` 是调用返回成功，不是名称或返回值数值错误 |
| T61k 的 PTY 告警消失 | T61l 中不再出现 T61k `logwrapper: Cannot create parent ptty`，随后真实 linkerconfig 路径成功 | 从故障对照到修复后真实服务成功，强证据表明私有 devpts/ptmx 是针对该阻塞的有效补充；不是声称所有潜在 PTY 使用均验证完成 |
| ueventd 实际冷启动 | `ueventd: ueventd started!` 后明确 `Coldboot took 0.336 seconds` | 与 T61k 没有该完成日志不同，T61l ueventd 真正完成本次冷启动阶段并自报耗时。仍不能写所有设备/驱动就绪或 UI 可用 |
| 真实 AVC denied/标签失败 | `ueventd Cannot set u:object_r:zero_device:s0 SELinux label on /dev/zero: Permission denied`；chown `/dev/zero` uid0 gid4294967295 Permission denied；audit1400 denied `relabelfrom` 与 `setattr`，pid132 comm=`ueventd`，name=`zero`，dev=`devtmpfs` ino3，scontext=`u:r:ueventd:s0`，tcontext=`u:object_r:tmpfs:s0`，tclass=`chr_file`，`permissive=0` | enforcing 下确有真实拒绝，不写零 AVC。手工/私有 `/dev` 最小节点标签/所有权不完整是后续改进点；具体 available policy/device node 建模仍需调查，不在此定权限修复方案。实际 ueventd 仍走到 Coldboot 完成且未立即因此终止 |

**为何仍标题为原生引擎成功而非无障碍运行：** DEVPTY 自检、冷启动完成、真实 linkerconfig 成功是直接成果；同时 ueventd 的 AVC 拒绝是实际缺陷证据。两者并列如实记录，不能以成果掩盖 AVC，也不能把该 AVC 单独说成后续静默退出的已证原因。

## 六、T61l 直接成功二：普通动态 linkerconfig 真正执行、生成、更新成功

| 时间/阶段 | T61l 真实 init 日志 | 技术含义 |
|---|---|---|
| 约 6.072918 s | `init: linkerconfig generated /linkerconfig with mounted APEX modules info` | init 确认普通 linkerconfig 已生成配置，内容包含已挂载 APEX modules info；这是引擎实际运行输出，不是探针伪报或仅离线 ELF 证据 |
| 约 6.074089 s | `init: Command 'update_linker_config' action=early-init (/system/etc/init/hw/init.rc:75) took 126ms and succeeded` | T61k 同一 action 曾 2 ms failed `failed to execute linkerconfig: No such file or directory`；本轮真实耗时126 ms并 succeeded。耗时只作日志事实，不作性能比较 |
| 机制解释 | bionic `update_linker_config → GenerateLinkerConfiguration → logwrap_fork_execvp(LOG_KLOG) → posix_openpt("/dev/ptmx")`；T61k 子环境只有最小 `/dev`、没有 `/dev/ptmx`/devpts，包装层先返回 ENOENT，被 init 记成无法执行 linkerconfig | **T61k 当时还没 fork/exec 到真正的普通 linkerconfig，不是缺 linkerconfig 二进制或动态 runtime 库。** T61l 提供 PTY 后 logwrapper 可创建通道，真实引擎实际执行并生成成功 |
| 与 bootstrap linkerconfig 区分 | T61l 同时重现真实 init 启动 bootstrap linkerconfig pid4 status0，以及后来 early-init `update_linker_config` 成功 | 两个不同阶段/调用路径都实际成功；不互相替代，不把 T61k bootstrap status0 当作后来 update 已成功，也不把 T61l 普通 engine 成功无限外推全部后续配置/服务均正确 |

**边界：** 日志足以证明真实普通 linkerconfig 运行与 init 更新成功；不发布私有生成配置内容，不声称每个 linker path 可解析、zygote 可启动或 UI 成功，也不能据此判断随后 exit 是 linkerconfig 引起。生成成功后仍静默退出，原因见下节，保持未知。

## 七、后续静默、外层自动复位与 T61m 待验证方向

| 时间/观察 | T61l 实际日志/状态 | 严格可写结论 |
|---|---|---|
| linkerconfig 成功后 | normal `processing action (early-init)` 来自 `/init.environ.rc:2`；最后 normal `processing action (early-init)` 来自 `/vendor/etc/init/hw/init.mt6765.rc:9`，约6.088435 s | init 在成功生成/更新配置后仍继续走正常 early-init 处理，不只停在 linkerconfig 一行；最后可见来源是 vendor rc:9，但最后日志≠根因 |
| 随后 | 再无任何 init 输出、无 `InitFatalReboot`、无新 AVC、无新 kernel Oops | 没有真实 init 的 fatal/信号/退出码直接记录；不能断言它正常完成、稳定常驻、挂死或被某条命令杀死 |
| 内核最终事件 | 约8.234252 s `Kernel panic - not syncing: Attempted to kill init! exitcode=0x00000000`，PID1 Comm=`init` | 这是外层自写诊断 PID1 退出触发内核 panic 导致设备自动复位，不能写成真实 inner init fatal 或 Android 启动完成；外层设计15 s但约3.6 s即 panic |
| 合理推断（非直接观测） | inner 约6.23 s 已先终止，外层随后退出触发自身预期 panic | 只能标为推断。**inner 精确退出原因、正常退出还是信号、退出状态未知。** enforcing 下父无法写 kmsg，未观察到 T61E WAIT/REAP/cleanup/HOLD；不能写 validator PASS、cleanup全0、HOLD成功或观察到 child status |
| 为什么难定因 | 最后日志来自 vendor rc:9，之后既无 InitFatalReboot 也无新 AVC；ueventd 标签 AVC 未立即阻止 coldboot，linkerconfig 已成功；pstore空，仅活动控制台保留 | 不能锁定为 vendor rc:9、ueventd AVC、linkerconfig、SELinux 或其它单因；后续可能仍存在未打印输出/退出路径，需要专门遥测 |
| 下一 T61m（待验证，不计成果） | 计划只读 dump 该 vendor rc 前几行，并用 `prctl` 将 inner wait status 编码进 panic Comm 以诊断真实终止/退出状态；尚待实现/验证 | 仅列待查方向与预期观测手段，不预写 T61m 成功或根因。外层日后可再检视/恢复；当前保留 T61l boot供检视，恢复以用户授权为准 |

**最终判断：** T61l 在 enforcing、受控内层 PIDNS、真实只读根/预置只读策略上，成功使真实 init 进入 second stage、bootstrap linkerconfig/apexd-bootstrap 正常 status0、真实 ueventd 完成 Coldboot、真实普通动态 linkerconfig 生成配置且 update succeeded；这解决了 T61k 的 PTY 阻塞，是真实 Android 初始化引擎执行的重大实据。但真实 ueventd 的 AVC 标签问题、随后无日志退出原因未知、外层自动 panic 复位与缺失父清理证据，都决定它仍非完整 Android 启动、非已证稳定常驻/全局 PID1接管，也非后台已成功启动 UI。
