# T61i/T61j 真机证据 · 真实 Android SELinux 策略已加载并转入全局 enforcing，但内层 PID namespace reexec 被拒（2026-12-20）

**T61j 取得了新的权威实机证据：真实 `/system/bin/init selinux_setup` 已将本机策略送入内核并被接受，SELinux 从初始 permissive 转为全局 enforcing。随后内层子进程仍带 `u:r:kernel:s0`，内核策略/边界拒绝其向 `init` 域的转换及重执行 `/system/bin/init`，真实 init 因 `Permission denied` 致命退出。这不是完整 Android 启动，T61j 本身是保留测试 boot 的负实验。** T61i 先证实未挂 selinuxfs 时策略 load 返回 ENOENT；T61j 仅补该挂载后策略被接受并生效，两轮形成直接对照。实际 enforcing 只属于本次启动生命周期，设备复位到 recovery 后全局策略被清除；要再次进入 enforcing 须由新候选在本轮重新加载策略。

本文只记录 T61i/T61j 受控诊断事实，不修改旧报告。代码 `e8d674a`、`7f2d69f` 均已合入 `main=2ccf4a810a711c604f55bf817eba4db93d22ac01`。最远实机证据分为两个不同维度：**T61j 最远推进了真实策略加载/enforcing 证据；T61h 仍是服务定义解析/ueventd 冷启动进展；T61d 仍是前置动态程序正常退出 0 的成功历史。** 三者都不能写成 Android 已启动。

## 一、最重要结论与证据边界

| 结论 | 真机直接证据 | 能说明什么 | 不能说明什么 |
|---|---|---|---|
| T61j 已让当前系统真实策略被内核接受 | 私有 mount namespace 新增 selinuxfs 挂载成功；真实 init `Loading SELinux policy` 后 kernel audit type1403 `lsm=selinux res=1`，随后 `Loaded file_contexts` | 策略不再是仅文件存在/静态解析，而是已由真实 init 通过内核 SELinux 接口加载并接受 | 不表示所有策略规则/class 都适配本环境；内核同时警告部分新权限/class 未定义并会 denied，也不表示可完成 Android 启动 |
| 内核 SELinux 已由 permissive 转为全局 enforcing | audit type1404：`enforcing=1 old_enforcing=0 … enabled=1 old-enabled=1 lsm=selinux res=1`；后续 AVC 均 `permissive=0`，实际 exec 被拒 | 本次启动的策略加载与强制模式生效，不是仅自写程序打印开关或仅内核支持 SELinux | enforcing 只对本次启动状态成立；复位 recovery 即清除，不是持久化设置；不等于 zygote/UI/服务在策略下启动成功 |
| 内层 PID namespace 中真实 init 仍是 kernel SID，自动 reexec 被策略/边界拒绝 | AVC `scontext=u:r:kernel:s0 tcontext=u:r:init:s0`、`tclass=process2` 的 `nosuid_transition` denied；`security_bounded_transition … kernel → init … denied`；对 `/system/bin/init` `execute_no_trans` denied、target `init_exec`、`permissive=0`；init 自身 `execv("/system/bin/init") failed: Permission denied` | 仅让真实 init 在子 PIDNS 运行并在其中挂策略接口不足；从 kernel SID 自动转/重执行为 init 域被实际规则阻止，是 T61j 的直接失败机制 | 不能归因为内核缺 SELinux、没有策略、策略完全无法加载或“策略不匹配必然加载失败”；策略已经接受且 enforcing 生效。是否还有其他后续规则/服务问题尚未到达，不能预测 |
| T61j 结束证据与清理边界 | 策略生效后外层自写 PID1 也被审计为 `u:r:kernel:s0`，写 `/dev/kmsg` denied、`sys_admin` 等能力 denied；约 7.020 s 内核仍记录 `Attempted to kill init` panic | enforcing 对父诊断也生效，父后续控制台输出缺失；内核最终仍因外层 init 退出触发预期类型 panic，设备随后在 recovery，策略为易失 | **不得写 T61j cleanup 全0、HOLD 成功、validator PASS 或父子均完整清理。** 外层后续日志缺失/被拒，清理结果不可信；最终留存 T61j 是负实验镜像 |

**最重要区分：T61i 是“未加载策略”的负结果；T61j 是“策略已成功加载/enforcing，但受控内层域转换与 reexec 被拒”的负实验。** 两者都不能当作 Android 启动，T61j 的 enforcing 证据也不能被拿去填补 T61h 未发生策略加载时的空白。

## 二、代码与探针改动：只把真实 init 带到 selinux_setup，并补 selinuxfs

| 提交/宏 | 实现 | 真机结果边界 |
|---|---|---|
| T61i `e8d674a03631f1a8572852606b22faa8824cbab0`；`T61_INIT_SELINUX_SETUP` | 保留外层自写静态诊断 PID1 与真实 init 子探针，仅把真实 init 的 argv 改为 `selinux_setup`；等待上限扩展为 150 轮、15 s；超时 kill 返回非 ESRCH 时记录 `T61I REAP_SKIP` | 真机进入真实 `selinux_setup` 路径并到达策略打开/加载；init 自行 fatal，外层 300 ms 即回收，未实际走到 15 s 超时或 `REAP_SKIP`。此轮子命名空间未挂 selinuxfs，load 报 ENOENT，未加载策略 |
| T61j `7f2d69f89afb0d8fbd58e19fd91df1ab4cfa3f49`；`T61_INIT_SELINUXFS`（+8 行） | 在子私有 mount namespace 内、`/mnt` tmpfs 之后且 `execve` 真实 init 之前，以 raw mount 将 `selinuxfs` 挂到 `/sys/fs/selinux`、flags 0；保留既有 `/dev`、`/proc`、`/mnt` 子环境与父诊断框架 | 真机 `T61J: MOUNT source=selinuxfs target=/sys/fs/selinux ret=0 errno=0`，随后真实 init 加载策略成功并 enforcing。T61j 不只改日志/标题，是真实内核文件系统挂载与策略状态推进；旧 ELF 哈希保持 |
| 仍保留的外层限制 | 真实 init 在新 PID/mount namespace 内运行，但与外层同 root user namespace/caps，非完整恶意代码沙箱；T61j 的 selinuxfs 在子 mount namespace，不把父诊断变成 Android first-stage | enforcing 后父自身也不再能自由写 kmsg/使用能力；这限制后续清理/日志可信度，不能称绝对隔离或成功常驻 |

## 三、T61i 前导根因对照：没有 selinuxfs，谈不上加载或 enforce

T61i 的完整背景与原始产品摘要已在前序 [docs/36 第十节](36-real-init-rc-and-ueventd-progress.md)；本节只保留与 T61j 对照必需的最小事实，旧报告不回改。

| 观察项 | T61i 真机事实 | 结论 |
|---|---|---|
| 受控运行 | 外层诊断继续，真实 init argv=`selinux_setup`；MODE、clone、内层 start、chroot、私有 `/dev`、`/mnt` 等成功；子环境**没有 selinuxfs 挂载** | 已真实进入 selinux_setup，不是静态分析；失败不是动态加载/入口问题 |
| 策略路径日志 | `Opening SELinux policy`；`.fs-verity keyring id` 缺失，回退 standard signature check；`Error: Apex SEPolicy failed signature check`；从可选 `/system/etc/selinux/apex/SEPolicy.zip` 加载得到 ENOENT；随后 `Loading SELinux policy` | fs-verity keyring 回退及可选 APEX 策略失败是告警，不是最终致命点；不能写成 APEX Sepolicy 通过，也不能把告警当成没有预编译策略 |
| 真正 fatal | `SELinux: Could not load policy: No such file or directory`；`InitFatalReboot: signal6`，trace `SetupSelinux+7456 ← main+284`；外层 `WAIT pid113 exited0 code0 signal1 waited_ms300`，清理全0，预期外层 panic，无新 kernel Oops | **未成功加载策略、没有 enforce。** 直接原因是 libselinux 打开 `/sys/fs/selinux/load` 时子挂载视图没有 selinuxfs；不是证明系统无策略、内核禁用 SELinux 或签名永久失败 |
| 独立产物/设备 | boot 11,354,112 B `aaef8dac…b577386f7a`；完整写入回读 `9927426335d1a2d922ec80da0f676eba9e5d312e6cee4670060f857585b70bf1`；重启 17:12:29.473+08，2.3 s 后断开、首次于 84.1 s recovery、约 8.96 s uptime、`reboot_longkey`、pstore 空，boot 保留 | 负结果独立留证；不把 T61i boot 摘要混入 T61j，也不以该轮证明 enforcing |

## 四、T61j 权威真机轮：产物、写入回读与设备状态

| 项目 | T61j 实测值 |
|---|---|
| 代码状态 | `7f2d69f89afb0d8fbd58e19fd91df1ab4cfa3f49` 已合入 `main=2ccf4a8…`；不是待合或未上机候选 |
| 诊断 ELF | 48,624 B；SHA-256 `2993848c00375b3415017cb98214fb71edb159843ba3de66d33694ba82a95641` |
| gzip ramdisk | 18,194 B；SHA-256 `7be4a369b0fa1a1e53e46d25cba83b411cc2e2e6b5c0bac0abb21b44789a4abf` |
| boot 候选 | 11,354,112 B；SHA-256 `9c678c949e9bbe3ce897d6638668fa7715f49357cdbac19b0e8c7be24e73530a` |
| 离线验证 | 通用 boot 验证器 11 项 PASS；QEMU 四官方组与 fake init 回归 PASS。离线通过不替代以下真实策略/AVC 证据 |
| 真机完整写入回读 | 预测=实际 **`ce082552062845eefb212018d5f91c3917afbabf0724a75cdbd756086adc00ea`**；只写 boot，最终保留 T61j 测试 boot、未恢复。它是保留的负实验镜像，不是成功常驻或 Android 可启动证据 |
| 保护基线 | 原 `recovery`=`4d39e59f4585e7bbfc846631ccb45b5bb116a2d551744c3e89f6560f484bd551`、`vbmeta`=`0038b749ffee172a32bdb03e52804ba4507ce072cac36f9a63d5adfa7c76a606` 回读不变 |
| 重启观察 | 17:19:46.726+08 重启，约 2.3 s 后断开；首次重新看到为启动后 150 s，停在 recovery，读数约 10.38 s uptime、`reboot_longkey`、pstore 空。未连续观察中间重启次数，不推断自动回滚或稳定常驻 |
| 私有 `expdb` 快照 | 20,971,520 B；SHA-256 `714ec8dfe7276a51cd2efbcd41b25c7ac917e45a2b1b745accf854744bcce833`；与 T61i 独立，全新日志不回填 |
| 私有活动控制台 | 50,330 B、635 行；SHA-256 `6a988590d827a7e6069ba25f0d5c2431ee14f3b4ecdde4bac66cf707e5df0f1e`；原控制台仍保存，结论取根代理对原日志逐行核对后的脱敏摘要 |
| 验证器特别说明 | 通用 `t57-console.py` 对 T61j 返回 **exit1：missing/ambiguous `HOLD pid1`**，因为 enforcing 后父输出缺失，不能写 validator PASS，也不能据缺失断言预期 cleanup/HOLD 成功。T61j 的核心结论来自内核 audit/AVC、init stderr 与最终 panic，不来自通用清理校验通过 |

## 五、T61j 真机时间线：从受控入口到策略接受与 enforcing

| 顺序/时间 | 脱敏后的实际日志或状态 | 严格解释 |
|---|---|---|
| 前段 | 真实动态 toybox 前段仍正常退出 0；随后 `T61I MODE` 进入本轮扩展等待的真实 init `selinux_setup` 路径 | T61j 没破坏 T61d 的前置 toybox 成功；这不是 init 成功退出。MODE 前缀沿用 T61i 扩展标记，不自称另有独立新版 |
| Clone 与新 PIDNS | `CLONE newpid pid116`；内层 `START pid1`；私有目录 mkdir 成功、`/mnt` tmpfs `ret0` | 外层仍是自写静态诊断；真实 init 运行在新 PID/mount namespace 内层 PID1；不是系统全局 PID1 |
| 新增挂载 | **`T61J: MOUNT source=selinuxfs target=/sys/fs/selinux ret=0 errno=0`** | 新增 `T61_INIT_SELINUXFS` 已真机生效，内核 SELinux 文件系统只在子 mount ns 内出现，提供策略 load 接口 |
| 执行真实 init | `EXEC` 真实 `/system/bin/init`，argv=`selinux_setup`，随后出现 init 自身 `Opening SELinux policy` | 策略加载由真实 init 发起；不是自写探针伪造 audit 或直接写 enforcing 文件作为成功证据 |
| 策略选择/告警 | 可选 APEX Sepolicy 等失败警告与 T61i 同类；随后 `Loading SELinux policy`；内核输出若干新权限/class 未定义将 denied 告警，并列出策略 capabilities（`network_peer_controls`、`open_perms`、`extended_socket_class`、`nnp_nosuid_transition=1` 等） | 告警是真实策略与本内核 class/permission 兼容性的观察；它们未阻止策略接受/enforcing。不能将告警夸成致命不匹配，也不能忽略其潜在后续影响 |
| 内核接受策略 | audit type1403 `lsm=selinux res=1`；`selinux: SELinux: Loaded file_contexts`；另有 `Could not stat /dev/selinux` ENOENT 告警 | `res=1` 与真实加载路径、后续 AVC 共同证明策略送入内核并被接受。`/dev/selinux` stat 告警不是 load 失败；未到完整 Android 所有节点就绪 |
| 切为全局 enforcing | audit type1404：`enforcing=1 old_enforcing=0 … enabled=1 old-enabled=1 lsm=selinux res=1` | 本次启动由初始 permissive 切到 enforcing；不是 T59 的初始 permissive 状态仍有效，也不是仅编译配置。父进程随后也受约束 |
| 内层 reexec 被拒 | 审计先见 `nosuid_transition` 与 bounded transition 拒绝，再出现对 init 文件的 exec 拒绝；init stderr 报 `execv("/system/bin/init") failed: Permission denied`，随后 fatal；详见下节 | enforcing 真实生效的第一组决定性后果：子 PIDNS 中仍为 kernel SID 的真实 init 无法自动重执行到 init 域，启动链在此终止 |
| 父诊断受 enforcing 影响 | 外层自写 PID1 同样被审计为 kernel SID；写 `/dev/kmsg` denied，`sys_admin` 等能力 denied | 父后续日志缺失、清理结果不可信/被拒；通用 validator exit1 与缺失 HOLD 相吻合，不得把它写成清理成功或预期 HOLD 正常完成 |
| 最终内核事件与复位 | 约 7.020 s 内核仍报 `Kernel panic - not syncing: Attempted to kill init! exitcode=0x00000000`；之后设备回到 recovery，全局策略随本次启动清除 | 外层诊断退出仍触发内核 panic，不能据此写父清理成功。recovery 中无本次加载的全局策略；再次 enforcing 必须本轮重新加载，属于易失运行状态 |

## 六、T61j 的决定性负结果：kernel SID 无法自动转为 init 域

| 顺序 | T61j audit/init 原始关键字段（脱敏摘录） | 含义 |
|---|---|---|
| 1 | audit type1400：`avc: denied { nosuid_transition } for pid=116 comm="init" scontext=u:r:kernel:s0 tcontext=u:r:init:s0 tclass=process2 permissive=0` | 真实 init 进程在此子 PIDNS 中仍被标为 `u:r:kernel:s0`，不是 `u:r:init:s0`；策略拒绝经此类转换到 init 域，且已经是 enforcing（permissive=0），不是仅记录警告 |
| 2 | init 自身日志：`execv("/system/bin/init") failed: Permission denied` | 真实 init 尝试自动 reexec 自身进入后续阶段时实际被操作系统拒绝；不是文件缺失、动态 linker 失败或设置程序未调用 |
| 3 | audit type1401：`op=security_bounded_transition seresult=denied oldcontext=u:r:kernel:s0 newcontext=u:r:init:s0` | 内核 LSM 的 bounded transition 检查也拒绝从 kernel SID 到 init domain；与 AVC 相互印证域转换/边界不成立 |
| 4 | audit type1400：`denied { execute_no_trans } … path="/system/bin/init" dev="loop0" ino=1385 scontext=kernel tcontext=init_exec tclass=file permissive=0` | 对真实 init 文件的执行也因缺少允许转换/执行规则被拒；不是凭字符串推断，而是内核审计记录对实际 exec 的拒绝 |
| 5 | `InitFatalReboot: signal 6`，trace `SetupSelinux+6816 ← main+284 ← libc init`；随后 `Reboot ending, jumping to kernel` | init 在 selinux_setup 的 reexec 失败路径 fatal；不能继续到 second-stage init.rc/服务启动。与 T61i `SetupSelinux+7456` 的 load ENOENT 是不同失败点、不同偏移，不混写 |

**机制结论：** T61j 的策略加载与 enforcing 已获审计强证据支持；失败在于**正在执行 selinux_setup 的真实 init 是内层 PID namespace 中的受控子进程，仍处于 kernel SID，内核策略/边界不允许它自动转为 init 域并 reexec 后续 init**。这既不是“内核没有 SELinux/策略仍 permissive”，也不是“没有预编译策略”或“策略不兼容导致根本无法加载”。它说明仅提供命名空间和 selinuxfs 还不足以把真实 init 的域转换完成；不应写 T61j 成功常驻或完整 Android 启动。

**为什么 T61h 无策略时的报错不同：** T61h/T61g 在未走本次策略加载前，early actions 的 exec 型服务已报 `Could not get process context`，阻止 bootstrap linkerconfig/apexd 等启动；T61h 仍到达 rc 解析、早期 actions 与真实 ueventd 冷启动。T61j 则针对 selinux_setup 补 selinuxfs，让真实策略被接受并 enforcing，随即在 kernel→init reexec 被执行策略/边界卡住。两者是不同阶段的不同证据：**T61h 服务解析推进最远；T61j 策略加载/enforcing 推进最远，但触发新的 reexec 边界。** 不把 T61j 写成 T61h 所有服务成功，也不把 T61h 写成曾加载策略。

## 七、enforcing 的父进程后果、日志缺失与无法声称清理成功

| 观察 | 事实 | 发布纪律 |
|---|---|---|
| 父进程也受强制策略约束 | enforcing 生效后，外层自写诊断 PID1 的审计 sID 是 `u:r:kernel:s0`；其写 `/dev/kmsg` 被 denied，`sys_admin` 等能力被 denied | enforcing 是内核全局模式，不只约束真实 init 文件路径；父探针不能假设有 root/caps 就绕过 SELinux |
| 后续父日志缺失 | 根代理逐行检查保存的原控制台，确认后续外层输出不再完整；通用 `t57-console.py` exit1 报 missing/ambiguous `HOLD pid1` | exit1 是缺失/歧义检查结果，不能写成 validator PASS；也不能把“缺失输出”推断成父成功完成未打印的 HOLD/cleanup |
| 清理结果不可信 | 在 enforcing 下父的写日志及部分操作被拒，无法确知各层卸载/私有 tmpfs 清理是否全部执行成功 | **不写 cleanup 全0、不写预期 HOLD 成功、不写所有资源已按计划撤销。** 可确认的是内核最终仍有 panic、设备复位 recovery 清除全局策略；不可把复位当成父清理证据 |
| 日志仍足以支持结论 | 内核 audit AVC/1400/1401/1403/1404、init stderr 与 fatal/回溯在父失去写 kmsg 之前已可见，且原始控制台保留供根代理核对 | 结论依赖多层独立证据，不依赖通用 validator pass；承认日志可信范围/缺失，不编造 outer WAIT 或清理成功行 |

## 八、T61i → T61j 对照与证据定位

| 维度 | T61i | T61j |
|---|---|---|
| 目标 argv | 真实 init `selinux_setup` | 同 T61i；另子私有 mount ns 生挂 selinuxfs |
| 子 selinuxfs | **无**，只有 `/dev/proc/mnt` | **有**：`/sys/fs/selinux`，`T61J MOUNT … ret=0 errno=0` |
| 策略结果 | `Could not load policy: No such file or directory`，未加载、未 enforce；根因 `/sys/fs/selinux/load` 不可打开 | audit `res=1` accepted，`Loaded file_contexts`，`enforcing=1 old_enforcing=0 … enabled=1`；强制模式真实生效 |
| 失败/结束 | init fatal `SetupSelinux+7456`；外层仍能回收记录 `WAIT pid113 … signal1 waited300ms`、cleanup全0、预期panic | init 在 `SetupSelinux+6816` 附近 reexec `Permission denied` fatal；父 kernel SID 也受 enforcing 拒绝写 kmsg/能力，后续输出缺失；最终内核 panic 后复位清策略，**不声称父 cleanup/HOLD 成功** |
| 验证器/控制台 | validator exit0；console 48,254 B、619 行 `2ec1312b…`；expdb `83833fab…` | validator **exit1 missing/ambiguous HOLD pid1**；console 50,330 B、635 行 `6a988590…`；expdb `714ec8df…`；原日志仍保留并根代理逐行核对 |
| 历史意义 | 把策略加载阻塞定位为环境缺挂载，为 T61j 单点改动提供对照 | 证明真实策略加载/enforcing，同时证明仅内层 PIDNS 不足以完成初始化交接；是保留的负实验，不是 Android 启动 |

**证据分层摘要：** 加载成功有内核 audit type1403 `res=1`、真实 init/libselinux 日志与实际后续 AVC；enforcing 生效有 type1404 `enforcing=1 old_enforcing=0` 与实际 `Permission denied`/AVC `permissive=0`；失败机制有 kernel→init 的 `nosuid_transition`、bounded transition、init 文件 `execute_no_trans` 拒绝及 init fatal 回溯。没有任何一条仅依赖自写程序自称成功。T61j 产品全哈希、回读、保护分区、控制台/取证摘要见第四节；T61i 见第三节与 docs/36，互不混用。

## 九、后续方向与发布边界

| 方向 | 仅可报告的当前状态 |
|---|---|
| 让真实 init 接管全局 PID1 | 后续计划是让真实 init 接管全局 PID1 执行 `selinux_setup`，以具备正常的域转换/初始化交接条件；**尚待实现与真机验证，不预写结果。** T61j 仅证内层 PIDNS reexec 被拒，非该方案已成功 |
| 策略兼容/后续服务 | T61j 的内核 class/permission 未定义告警、`/dev/selinux` stat 告警等仅记录为事实；即使域转换解决，仍可能有后续 policy 规则、挂载、服务依赖、apex、zygote/UI 等问题，均未验证。无 Android 启动成功或稳定常驻证据 |
| 易失状态与设备 | enforcing=1 仅本次启动，recovery 清除全局策略；最后保留 boot 是 T61j 负实验 `9c678c94…`，不是持续 enforcing 或自动恢复。`recovery`/`vbmeta` 原基线未改，仍只写 boot、保留私有备份/摘要与回滚路线；后续真机以用户授权为准 |
| 脱敏与范围 | 本文仅发布大小、摘要、脱敏内核/init 关键日志与结论；未附原始控制台、完整策略内容、二进制、设备序列/UUID、私有路径或备份。代码合并事实以 `main=2ccf4a8…` 为准；本次发布未运行 ADB、QEMU 或构建 |

**一句话收束：T61i 证明缺 selinuxfs 时策略打不开；T61j 证明真实策略确实被接受并从 permissive 转入全局 enforcing，但内层 PIDNS 中仍是 kernel SID 的 init 被策略/边界拒绝自动转为 init 域并 reexec，故仍在启动前失败。T61j 是策略与强制模式证据的最远进展，不是成功常驻 init 或完整 Android 启动；T61h 仍是 rc/ueventd 服务解析进展，T61d 仍保留动态程序正常退出 0 的前置成功历史。**
