# T61m/T61n 真机根因闭环 · SIGHUP 来自 vendor boringssl 自检失败触发嵌套 init shutdown，T61n 私有 printk guard 揭开完整日志（2026-12-20）

**T61m/T61n 把 T61k/T61l 后来的“静默退出”追到了可核对机制：不是 PTY/孤儿进程故障，也不是真实 init 正常完成或随机死亡。** T61m 通过外层 wait status 编码在 panic banner 读出 **`Comm: iS01`**，证明受控 inner 真实 init 最终被 `SIGHUP(signal 1)` 终止；其只读 vendor rc 预览又显示 line 9 只是 `on early-init` 头部、line 11 写 `/proc/sys/kernel/printk "3 3 1 3"` 降低了后续可见日志级别。T61n 用仅作用于子命名空间的私有只读 printk guard 保住 console 后，首次完整看到后续 vendor 服务路径：modprobe 与 boringssl vendor 自检因 `nosuid_transition` 被 enforcing 拒绝、以 127 失败；带 `reboot_on_failure` 的 boringssl 自检触发真实 init 的 shutdown 请求；Android common nested PIDNS 把 reboot syscall 映射为 SIGHUP，导致 inner init 被挂断终止。外层随后自身退出触发诊断 panic、自动复位 recovery。

**这仍是受控诊断阶段的重大信息/执行进展，不是完整 Android 启动。** 真实 init 在 enforcing 下实际走过更多 early-init vendor 动作，尝试启动 modprobe 与 boringssl vendor 服务，并成功启动 `prng_seeder`/创建其 socket；真实 ueventd 再次完成 Coldboot。但 vendor modprobe 与 boringssl 均未执行成功、vendor 模块未加载，无 zygote/SurfaceFlinger/bootanim/UI 成功证据。代码 `9b2cc96…`、`652e803…` 已合入 `main=09d078d7229be8a93f6e91b4ff0153971139abde`；下一 T61p 的去全部真实只读分区 `NOSUID` 只是计划，尚待独立验证，不预写成功。

## 一、根因与里程碑一页总览

| 问题 | T61m/T61n 的可核对答案 | 严格边界 |
|---|---|---|
| inner init 是正常退出、信号还是仍稳定运行？ | T61m panic banner `Comm: iS01`：`iS` 为诊断编码，`01`=SIG=1=SIGHUP，表示 wait4 原始 status 为被信号终止 | 这是外层可观察的最终终止状态；不表示 init 主动正常退出，也不表示 T61l 其间的“静默”等于已死 |
| 为什么 T61l/T61m 中后段几乎看不到 init 输出？ | T61m RC 预览：line 9 `on early-init`，line 10 `write /proc/bootprof "0"`，line 11 `write /proc/sys/kernel/printk "3 3 1 3"`；T61n guard 使 line 11 在该私有挂载点 EROFS/只读失败，完整后续日志立刻重现 | line 9/10/11 是 vendor rc 内容，line 11 降低 printk console 级别导致后续日志不可见；最后可见 rc:9 不是死亡原因。T61n guard 只覆盖子命名空间私有绑定文件，未改真实 kernel/proc 全局设置、未屏蔽信号 |
| 后续到底执行到哪些真实 vendor 路径？ | T61n：处理 `blossom.power.rc`、`mt6765.usb.rc`、`project.rc` 等 early-init；init 实际尝试启动 `modprobe…mt6357-accdet.ko` 与 `boringssl_self_test32_vendor`；`prng_seeder` 实际启动并创建 `/dev/socket/prng_seeder`；ueventd 再次 `Coldboot took 0.392 seconds` | 尝试/启动并非全成功：modprobe/boringssl status127，usb sysfs 写 permission denied、volte bind mount Permission denied，prng_seeder/ueventd 成功不等于全部 vendor 服务、驱动或 UI 正常 |
| 为什么 vendor modprobe/boringssl 失败？ | 两者均被内核 audit 拒绝 `nosuid_transition`：init 域→`vendor_modprobe`/`vendor_boringssl_self_test`，同 T61j 的 nosuid 域转语义；T61k 只移除了 system 根 `MS_NOSUID`，vendor 等真实只读挂载仍带 `MS_NOSUID` | 这是 enforcing 下真实策略/挂载边界，不是程序缺失或普通动态库启动失败；不能用 T61k system 域转成功推断所有 vendor 域转都自动允许 |
| SIGHUP 从哪里来？ | boringssl vendor 自检带 `reboot_on_failure`，status127 后 init 记录 shutting down、`reboot,boringssl-self-check-failed`、shutdown trigger/reboot monitor/`Reboot ending, jumping to kernel`。nested PIDNS 中 reboot syscall 映射 SIGHUP；init 默认不处理 SIGHUP，被信号终止，与 T61m `iS01` 完全吻合 | 不是实际硬件 reboot syscall 复位，也不是 PTY/孤儿进程直接杀 init；是真实 init 自己的 reboot_on_failure→受控嵌套 shutdown→SIGHUP 链。不能写 boringssl 自检通过或已有完整启动 |
| 之后设备如何回 recovery？ | T61m/T61n 均在 outer 回收后约 2 s HOLD/exit0 触发自身预期 kernel panic，watchdog/自动复位回 recovery 抓到新原始日志 | 自动复位由外层诊断 panic 导致，不是真 init 成功完成、稳定常驻、自动修复或完整 Android 启动 |

## 二、T61m：wait status 编码与 vendor rc 只读预览

| 项目 | T61m 真机实现/证据 |
|---|---|
| 代码/宏 | `9b2cc9672337889a1ad4e398d13b8e15eda21d28`，+105 行；独立宏 `T61_DIAG_STATUS`，基础路径仍是已授权受控真实 init 探针，未改外层回收/策略/真实分区 |
| vendor rc 只读预览 | exec 前父进程以只读 open_ro 打开 `/newroot/vendor` 的 `etc/init/hw/init.mt6765.rc`，最多读取 4096 B，逐行 log 原始可打印字节；日志 `RCBEGIN size=33038 read=4096`，仅预览开头且在第117行 token 中间截断，不发布完整 rc 原文 |
| wait status 编码 | wait4 得 inner 原始 status 后 raw `prctl(PR_SET_NAME)` 改外层 comm：`iE<hex>` 正常退出码、`iS<sig>` 被信号、`iW..` wait 错误、`iK..` kill 错误、`iR..` reap 错误、`iC..` clone 错误。内核 panic banner 可读出 comm，不依赖被 enforcing 拒绝的父 kmsg |
| 诊断 ELF | 53,688 B；SHA-256 `60933d7ff1bb2c19c4e29c526b1067cfa9459731d9b9cb1d8ebc61f7fcaca351` |
| gzip ramdisk | 20,277 B；SHA-256 `78b237d199e6e62085f8c89154e61615339be4d6809184bf527de71e7594345f` |
| boot 候选 | 11,356,160 B（5545 blocks）；SHA-256 `5f41e93c1dd42f5768827e0426e845a76d9c1bdcaf216d31a41a764feefa37fc` |
| 离线验证 | 通用 boot 验证器 11 PASS；QEMU 官方四组及正常 exit、SIGSEGV、timeout 编码与 rc fixture PASS。只验证诊断编码/读预览，真机结论见下 |
| 真机写入与复位 | 完整写入预测=实际 `dc77e2cc50d75670d156efa6535a8b580cba30aa7d2f25a2b7a525e17844298b`；18:32:00.236+08 重启、约2.4 s 断开、首次108.6 s recovery、约10.29 s uptime；自动外层 panic 复位，保留 T61m boot，`recovery`/`vbmeta` 原基线 |
| 私有取证 | `expdb` SHA-256 `53fa576db4ecb5a2befd1c5b895aa0dfbf8c956c3c93db3dbdc5a1fd58d3437b`；控制台80,610 B、1035行；SHA-256 `2f8675895e93ff787ac6f23465ca9b7d854abea227a4b8e8a458f6628f1a9e24` |
| validator 边界 | 通用 validator exit1 缺 `HOLD pid1`，**非 PASS**；外层受 enforcing 拒写 kmsg/能力，不能写 cleanup全0或预期 HOLD 已完整 logging。根因结论改由可读内核 panic comm、原始控制台与后续 T61n 完整日志支撑 |

### 2.1 T61m RC 预览与 SIGHUP 实证

| RC 行号/类别 | 只读预览实际内容/摘要 | 解释 |
|---|---|---|
| 1–7 | 依次 import `power.rc`、`connectivity`、`mt6765.usb`、`project`、`sensor_1_0`、`init.${ro.hardware}.volte.rc`、`modem.rc` | 这是真实 vendor init 入口导入图；预览确认后续 T61n 能继续到这些 rc，不是文件缺失/未解析 |
| 8–11 | 8 空行；**9 `on early-init`；10 `write /proc/bootprof "0"`；11 `write /proc/sys/kernel/printk "3 3 1 3"`** | line 9 只是 action 头部；line 10 写 bootprof；line 11 试图把 kernel printk console 级别调低到 3 3 1 3，后续低级别日志因此在 console 中消失。此前把“最后可见日志 rc:9”当死亡线索被证明不成立 |
| 13–20 | 13 `on init`，14 起 mkdir `/mnt/vendor/protect_f`、`protect_s`、`nvcfg`、`persist`、`nvdata`；20 `on late-init` | 说明真实 vendor rc 还有 init/late-init 动作，不能将预览开头等价执行成功；私有最小环境只有部分动作到达 |
| 24–59 | 24 起 HBM props；45 `on charger`；59 `exec e2fsck cache` 等 | 仅只读预览；没有证据这些后续动作都已执行，尤其 charger/e2fsck 不是本轮成功清单 |
| 截断 | 读取上限 4096 B、总 size 33038 B；最后117行截到 `chown radio system /p` 中间 | 报告只摘录安全和诊断必要片段，不发布完整 rc；截断不代表文件损坏 |

**T61m 真机结果：** toybox/DEVPTY 前期链继续，真实 init 再次 `linkerconfig generated` 并 `update_linker_config succeeded`（157 ms），之后 console 看似静默。最终内核 panic banner 明确 **`Comm: iS01`**：编码 `iS01` → raw wait status 显示 signal1，即 SIGHUP。外层自身约2 s 后 exit0 触发预期 panic/自动复位，并非 inner 正常退出。但仅凭 T61m 不能解释 SIGHUP 发源；需要保住被 line11 压掉的后续日志，这是 T61n 的动机。

## 三、T61n：私有 printk guard 的设计、产物与实机生效

| 项目 | T61n 证据 |
|---|---|
| 代码/宏 | `652e80360514753accf974055bd99439dbbe3aac`，+34行独立 `T61_INIT_PRINTK_GUARD`，baseline 为 T61m+全部先前已验证路径；已合入 `main=09d078d…` |
| guard 机制 | 在真实 init 子私有 namespace 内创建私有 RAM 文件 `/dev/.t61n_printk`，写入 `7 4 1 7\n`；用 bind 将该文件覆盖 `/proc/sys/kernel/printk` 后再 remount bind 为只读。vendor rc line11 对私有覆盖点写会 EROFS，不能把全局 console level 降到3；真实 `/proc/sys/kernel/printk` 与内核全局级别未被修改，也不屏蔽/忽略任何信号 |
| 真实有效自证 | `T61N: PRINTK_GUARD open=10 write=8 bind=0 ro=0 probe=-30 active=1`：open/write/bind/remount只读调用成功，probe -30 与后续对私有 printk 写入 EROFS 对应，active=1。不是简单把日志复制到别处，而是在子 mount namespace 保护 sysctl 不让 vendor rc 降低 console |
| 诊断 ELF | 55,168 B；SHA-256 `28d020b232959243a605575a6ee95995ebb606240088e9e92c638b613caf697e` |
| gzip ramdisk | 20,555 B；SHA-256 `37058b08fedf3eeff25604262a71d8842acfc0a03824b236f27dd69481e065fd` |
| boot 候选 | 11,358,208 B（5546 blocks）；SHA-256 `2eb45109162f35d23deb7e5e8687d31b2f4b6c6000d428eb03684e120b17fb84` |
| 离线验证 | boot 验证器11 PASS；QEMU guard 回归 PASS；实际真机 guard 与完整后续日志如下，不用离线替代 |
| 真机写入/复位 | 完整写入预测=实际 `35edd688a49aeb7b7dd5b69cae9427d246323c3cd6ac79a4d38d205c9eb3fd28`；18:41:35.158+08重启、约2.4 s断开、首次66.8 s recovery、约9.82 s uptime；outer panic 自动复位，保留 T61n boot，recovery/vbmeta基线不变 |
| 私有取证 | `expdb` SHA-256 `ace95c385d06b1271dbf1a148f76a7da164b6ea7874eeb1fd4dd036ba79b99c1`；控制台86,239 B、1079行；SHA-256 `1faa94234b0ca2d61d69fe07f1c56f07c1080f2b3844b9ae1df78009b3fc1890` |
| validator | 仍 exit1 missing HOLD，非 PASS；enforcing 拒父 kmsg/能力，未观察到子 cleanup/HOLD，不能声称清理全0或 validator 通过。原始控制台逐行核对，日志可见性由 guard 保住而非父成功留证 |

**T61n 重现成功链与新增证据：** 本轮再次真实加载策略/全局 enforcing，进入 `init second stage started!`，真实 bootstrap linkerconfig pid4 status0、apexd-bootstrap pid6 status0/flattened APEX 绑定、`ueventd started!`、DEVPTY 成功、`Coldboot took 0.392 seconds`、普通 linkerconfig `generated` 与 `update_linker_config succeeded`（144 ms）。这些是 T61n 当轮独立新日志，不是拼接旧 T61l；下面则首次揭开此前被 line11 掩盖的后续真实 init 动作与失败来源。

## 四、T61n 完整后续日志：guard 预期失败、真实 vendor 动作与服务结果

| 顺序 | 真机脱敏日志/读数 | 严格解释 |
|---|---|---|
| guard 导致 rc line11 失败 | `Command 'write /proc/sys/kernel/printk 3 3 1 3' action=early-init (/vendor/etc/init/hw/init.mt6765.rc:11) took 1ms and failed: Unable to write … open() failed: Read-only file system` | 这是 T61n 私有只读 guard 的预期效果，只有子 namespace 的私有覆盖挂载点失败；真实全局 printk 未改，init 未因此终止并继续吐出后续低级别日志。正好解释 T61m 为何此前静默 |
| power/usb/project early-init | processing early-init from `/vendor/etc/init/hw/init.blossom.power.rc:1`、`/vendor/etc/init/hw/init.mt6765.usb.rc:1`；后者写 `/sys/module/musb_hdrc/parameters/kernel_init_done 1` permission denied；随后 processing `project.rc:1` | 真实 init 到更多 vendor early-init 动作。usb sysfs 写因权限/真实内核模块未就绪等环境限制失败，非本轮直接致命点；不写这些动作全部成功 |
| 启动 vendor modprobe | `starting service 'exec 2 (/vendor/bin/modprobe -a -d /vendor/lib/modules mt6357-accdet.ko)'...`；`init: cannot execv('/vendor/bin/modprobe') … Permission denied`；audit1400 denied `nosuid_transition` pid134 comm=init scontext=`u:r:init:s0` tcontext=`u:r:vendor_modprobe:s0` tclass=`process2` `permissive=0`；audit1401 `security_bounded_transition init→vendor_modprobe` denied；`Service 'exec 2 (...modprobe...)' (pid16) exited with status 127 oneshot service took 0.044s in background`，进程组清理成功 | enforcing 真实拒绝 init→vendor_modprobe 域转，vendor modprobe 没执行成功、模块未加载，不能写 mt6357-accdet.ko 已加载或声卡正常。失败是策略/挂载 nosuid 语义，不是普通缺少文件输出。耗时/清理仅 init 日志事实 |
| volte bind 覆盖失败 | processing `/vendor/etc/init/hw/init.mt6765.volte.rc:1`；三条 `mount none /vendor/bin/volte_imcb.mt6765 /vendor/bin/volte_imcb bind`、volte_stack、volte_ua 均0 ms failed `mount() failed: Permission denied`；audit1400 denied `mounton` pid117 comm=init，path 对应 volte_*_exec、dev=loop1、scontext=init、`permissive=0` | enforcing 实际拒绝这些 bind 覆盖尝试，非致命；**不能写这些 mount 成功或 volte 服务可用。** 报告只摘录日志路径角色，不发布真实镜像/内容 |
| modem 与真实 prng_seeder 成功 | processing `/vendor/etc/init/hw/init.modem.rc:7`；`prng_seeder.rc:5`：`init: starting service 'prng_seeder'...`；`init: Created socket '/dev/socket/prng_seeder', mode 666, user 1092, group 1092` 成功；同时 `ueventd: Coldboot took 0.392 seconds` | 不只是失败：真实 init 在 enforcing 下实际启动 `prng_seeder` 并创建其 socket，ueventd实际完成coldboot。仍需保留 ueventd `/dev/zero` zero_device label/chown Permission denied/AVC relabelfrom/setattr 的非致命真实缺陷；这些成功不等于全部 vendor 守护/设备就绪 |
| boringssl vendor 自检服务启动失败 | processing action `(ro.product.cpu.abilist32=* && early-init)` from `/vendor/etc/init/boringssl_self_test.rc:2`；`starting service 'boringssl_self_test32_vendor'...`；audit1400 denied `nosuid_transition` pid138 comm=init scontext=`u:r:init:s0` tcontext=`u:r:vendor_boringssl_self_test:s0` tclass=`process2` `permissive=0`；`init: cannot execv('/vendor/bin/boringssl_self_test32') … Permission denied`；SVC_EXEC pid19 context default waiting；service exited status127 waiting0.011s，清理成功 | vendor boringssl 自检同样被 vendor mount/nosuid 域转拒绝，未成功执行；它不像 modprobe 只是失败退出，而是带 `reboot_on_failure` 的真实关键服务，直接触发下节 shutdown。不能写 boringssl 自检通过或绕过 |
| 直接导致 SIGHUP 的 fatal/shutdown 链 | `init: Service with 'reboot_on_failure' option failed, shutting down system.`；`Got shutdown_command 'reboot,boringssl-self-check-failed' Calling HandlePowerctlMessage()`；`Clear action queue and start shutdown trigger`、`Entering shutdown mode`、processing `shutdown_done`；`Reboot start, reason: reboot,boringssl-self-check-failed, reboot_target: boringssl-self-check-failed`；`Shutdown timeout 6000ms`、创建 reboot monitor thread；`Could not open '/metadata/bootstat/persist.sys.boot.reason' … ENOENT`；`Reboot ending, jumping to kernel` | 真实 init 因带 `reboot_on_failure` 的 boringssl vendor 自检失败而自行启动完整 shutdown 请求链。metadata bootstat 缺失仅日志/非直接致命；导致失败的是 reboot_on_failure触发。随后 outer kernel panic显示 `Comm: iS01` at8.318362，outer约HOLD2s后exit0触发其自身预期panic，自动复位；与 T61m 编码和SIGHUP吻合 |

## 五、根因闭环：从 nosuid 域转拒绝到 SIGHUP 终止

1. **T61j/T61k 的挂载边界解释延续。** T61j 策略加载/enforcing 已成功，但真实 system 根仍带 `MS_NOSUID` 时 init 从 kernel SID 的域转被拒；T61k 只去 system 根 `MS_NOSUID` 后成功进入 second stage、bootstrap linkerconfig/apexd 服务 status0。**vendor/product/system_ext/odm 等真实只读分区当时仍保留 `MS_NOSUID`**，所以不能从 system 域转成功推定所有 vendor 服务域转自动允许。
2. **T61n enforcing 审计直接显示 vendor 域转受阻。** 真实 init 已在 `u:r:init:s0`，试图启动 `/vendor/bin/modprobe` 与 `/vendor/bin/boringssl_self_test32`；内核分别拒 `nosuid_transition`（目标 `u:r:vendor_modprobe:s0` / `u:r:vendor_boringssl_self_test:s0`，`tclass=process2`、`permissive=0`）及 bounded transition，init 自身报 `cannot execv … Permission denied`。modprobe 和 boringssl 自检各自 status127，vendor 模块未加载、自检未执行成功。
3. **boringssl 失败被 init 的真实服务策略升级成系统级 shutdown。** `boringssl_self_test32_vendor` 带 `reboot_on_failure`；服务失败后 init 明示 shutting down system、下发 `reboot,boringssl-self-check-failed`、清理 action queue/进入 shutdown、启动 reboot monitor、最终 `Reboot ending, jumping to kernel`。因此这不是 PTY 或孤儿进程直接害死 init，也不是普通 linkerconfig/ueventd 标签错误造成直接退出。
4. **nested PIDNS 把真正的 reboot 请求映射为 SIGHUP。** Android common nested PID namespace 语义中，容器/嵌套 init 的 reboot syscall 被映射为 SIGHUP、poweroff 映射 SIGINT，不会由该 syscall 真正复位硬件。真实 init 默认不处理/不忽略 SIGHUP，故被内核以 signal1 终止。T61m 的 `Comm: iS01` 正是 WIFSIGNALED、SIG=1 的原始 wait status 证据，二者完全吻合。
5. **外层诊断再完成复位取证。** inner 终止后外层 wait4/编码；outer 之后约2 s HOLD/exit0，自身触发预期 kernel panic；watchdog/设备自动复位 recovery，保留 T61n/T61m 候选 boot、抓到原始 console、恢复/vbmeta原基线不变。自动复位来自外层诊断，不等于 boringssl 被修复或 Android 成功启动。**T61n guard 保住了日志，但没有屏蔽或忽略 SIGHUP；它只让 root cause 可见，未改变失败触发条件。**

## 六、阶段意义、边界与下一 T61p 计划

| 维度 | 当前真机可发布的结论 |
|---|---|
| 最远、最有信息一步 | 受控真实 init 在 enforcing 下实际执行到多个 vendor early-init 动作、尝试 modprobe 与 boringssl vendor 服务、成功启动 prng_seeder/创建 socket、ueventd 完成冷启动，并首次完整记录失败链至 boringssl 自检 status127→reboot_on_failure shutdown→SIGHUP。T61m/T61n 完成 T61k/T61l 后续静默的根因闭环，强于仅猜 PTY/孤儿进程/缺 runtime。 |
| 不得夸大 | vendor modprobe/boringssl **没有执行成功**，vendor 模块未证加载、自检失败；prng_seeder/ueventd成功只是局部服务，ueventd `/dev/zero` AVC 标签/所有权缺陷仍真实非致命。无 zygote/SurfaceFlinger/bootanim/UI/framework 成功证据；无完整 Android 启动、稳定常驻、全局 PID1 接管或硬件 reboot 成功。T61n 的 `Reboot ending` 是 nested init shutdown请求映射 SIGHUP，不是 Android 已成功重启。 |
| 真实安全/隔离 | 策略仍实际预置只读未改；enforcing 仅本次启动、复位清除。真实分区仍只读，T61n之前仅system根去NOSUID、其他仍保留；私有 RAM tmpfs/devpts/selinuxfs/printk绑定仅子命名空间，同 root userns/caps 非恶意代码沙箱；未发布完整策略/rc、原始日志、序列/UUID、私有路径或二进制。validator exit1 missing HOLD 非PASS，不写 cleanup全0/HOLD成功。 |
| 下一 T61p（仅计划，未验证） | 拟将五个真实只读分区全部去掉 nosuid（保持 ro/nodev/noatime），以允许 vendor/product等域转并避免 boringssl `reboot_on_failure`；尚待实现/独立真机验证，不预写成功，不改本轮事实，不以计划替代结果。之后仍需检查更多 vendor服务、模块、ueventd标签、zygote/UI及真实常驻。 |

**一句话结论：T61m 的 `iS01` 证明 SIGHUP 终止；T61n 的局部 printk guard 把被 vendor rc line11 降低 console 级别蒙住的日志恢复，完整揭示 T61k 仅放行 system 域转后，vendor 只读挂载 `MS_NOSUID` 仍使 modprobe/boringssl 域转被拒；boringssl 自检 status127 触发真实 init 的 reboot_on_failure shutdown，嵌套 PIDNS 将其 reboot syscall 映射为 SIGHUP，最终造成静默退出与外层复位。这是受控真实 init 在 enforcing 下最有信息、服务执行最远的实机诊断阶段，但失败服务未通过、无框架/UI成功，仍不是完整 Android 启动。**
