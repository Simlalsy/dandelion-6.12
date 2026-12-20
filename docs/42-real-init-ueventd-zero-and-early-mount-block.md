# T61q 真机报告 · `/dev/zero` 交还 ueventd 冷启动创建后标签/chown AVC 消失，但真实 init 的早期挂载/`fs` 阻塞仍未解除

**T61q 是一次范围很窄、结论明确的信息性部分进展：不再由探针预造 `/dev/zero`，改由真实 ueventd 冷启动自行创建后，该节点携带正确 `zero_device` 标签，T61p 中 ueventd 对 `/dev/zero` 的 `relabelfrom`/`setattr` 与 chown 拒绝不再出现，真实 ueventd 完成 `Coldboot took 0.337 seconds`。** 这验证了“`/dev/zero` 应留给 ueventd 的设备模型”这一设计判断，只消除了一个真实标签/所有权缺口。

**它不是挂载阻塞突破，也不是完整 Android 启动。** vendor/系统 boringssl 四项仍 status0、Android 守护进程仍启动，但真实 init 到 `fs` action 后仍无 post-`fs` 后续日志；约 19.692 s 外层 15 s 窗口的 SIGKILL 仍被 enforcing 拒，父 comm `iK0d`，约 21.700 s outer 自身预期 panic/exit0 收束。不是 inner 正常退出、挂载成功或已证稳定常驻；T61r 延长观测窗口仅尚待实现/上机的分析方向，不预写结果。

## 一、T61q 一页结论与边界

| 项目 | T61q 实机结论 | 严格边界 |
|---|---|---|
| 唯一新增改动 | 独立宏 `T61_UEVENT_ZERO_OWN` 只跳过预造 `/dev/zero` 的 mknod（`n_zero=-1`），基于 T61p 全五只读根去 nosuid 的已验证基座 | 未改SELinux策略、未关闭enforcing、未放开全部权限、未修改真实分区或厂商rc/fstab；不是广泛设备模型重构 |
| 设备归属是否修复 | `T61E: DEV … zero=-1 …`、`T61Q: ZERO owner=ueventd mknod=skipped`；随后真实ueventd冷启动自行建zero，T61p的zero标签/chown拒绝不再出现 | 只证zero归属/标签/chown工作实证；不表示其他设备节点、cgroup/vold/挂载均无问题 |
| ueventd是否完成 | 完整日志无ueventd zero错误，`ueventd: Coldboot took 0.337 seconds`成功 | 这里是T61q本轮0.337 s；不与T61p 0.386 s作因果性能声明。完成Coldboot不等于完整Android或所有设备节点健康 |
| 服务链是否维持 | vendor boringssl32/64、系统boringssl32/64四项实际status0；vendor modprobe pid17因KMI/struct module不匹配status1非致命；prng_seeder/logd/lmkd实际启动、部分服务仍在starting | 仅重现此前局部进展；lmkd退出0未证就绪、servicemanager等starting未证成功注册、vold出现FATAL环境错误，模块未加载 |
| 挂载阻塞是否突破 | **否。** 约7.192 s init仍在 `fs` action，libfs_mgr报unknown flag resize后无post-fs后续日志；15 s窗口结束仍 kill被拒iK0d | 无证据真实`mount_all`/early mount完成、post-fs成功、zygote/UI启动或稳定常驻；zero修复只消除一个标签缺口 |
| 如何结束 | 约19.692 s外层窗口到期SIGKILL仍被audit拒；outer最终exit0，约21.700 s预期panic `Comm:iK0d`，复位/恢复recovery | 非inner退出0、非cleanup/HOLD成功、非新崩溃突破；validator exit1缺HOLD非PASS，pstore空，结论取原始console/audit实读 |

## 二、实现依据、代码范围与产物

| 项目 | 实现或证据 |
|---|---|
| 代码提交 | `0d821e4ef5b09079061895625822aa63ea42e076`，仅 `scripts/user-storage-init.c` +6行，新宏 `T61_UEVENT_ZERO_OWN`；已合入 `main=0aead281c054e9ddc621c7471ff2e441100d5cf0` |
| 唯一行为变化 | 预造私有 `/dev/zero` 的 mknod 被跳过（`n_zero=-1`）；其余路径保留：AOSP13 first-stage会预造的 `/dev/null`、`/dev/random`、`/dev/urandom`、`/dev/kmsg`，以及 ptmx/devpts、私有放大的 `/dev` tmpfs、`/mnt` tmpfs、selinuxfs、printk guard、T61p全只读根去nosuid、外层15 s监控 |
| AOSP13 设计依据 | AOSP13 `first_stage_init.cpp` 实际只亲手 mknod `kmsg/random/urandom/ptmx/null`，不预造 `zero`；策略加载后 init 的 restorecon 列表也不含 `zero`。未预造的 `zero` 应由 ueventd 冷启动创建，天然带 `zero_device` 标签，避免探针预造tmpfs节点后再要求ueventd重标/改所有权的错位 |
| 为何是窄修复 | T61p已证Coldboot可完成，但ueventd重标预造zero被拒仍是真实缺陷；T61q仅对齐AOSP13设备创建责任，不声称提高权限或绕过策略。真机实证该归属路径确实让两条zero AVC消失 |
| 私有 ELF | 55,488 B；SHA-256 `f4559ab33855e210ddf949b0e83d4bc4bc413cb2da13888afbf0945927fac0a5`；旧T61p ELF哈希`166e1762…`保持 |
| 压缩ramdisk | 20,765 B；SHA-256 `ae7ee7d4743bf06739e398611c170a37e9b23b1b562ea6cb121de2be416b5fc0` |
| boot 候选 | 11,358,208 B（5546 blocks）；SHA-256 `1e310900acc2df2e05f187fcc724d7c0b5a5040f113c8587e3a7e8a77de17ef8` |
| 离线验证 | 通用boot verifier 11 PASS；QEMU官方四组+private fake PASS；旧T61p ELF/其他产物哈希保持。离线只验证产物与回归，不替代下列真机证据 |
| 真机写入 | 完整分区预测=实际回读 `eee16e7c464b0a9fbfc1569b40ededf4bd222d079da3f6d7c9d7adc45ef02440`；仅受控boot诊断流程，最终保留T61q boot；`recovery`/`vbmeta`原基线（`4d39…bd551`/`0038…a606`）不变 |
| 重启与恢复观察 | 19:17:13.730+08重启，约2.4 s断开；有界轮询首次于99.1 s见recovery，最终uptime约10.36 s、ro.bootmode recovery、ro.bootreason reboot_longkey、pstore空；不推断期间未观察时刻或人工动作 |
| 私有取证与控制台 | 私有expdb快照SHA-256 `1e581f5eacc5ad40b19482e1bd787eb1cf5a5860b5b21a2e3280509f258b969b`；新console 101,326 B、1194行；SHA-256 `cbff0a535447bd5c6f36e0ce01ac255672ae4840691080014afd7122ca625f13`；仅发布脱敏字段/摘要，不发布raw日志/二进制/序列/UUID/厂商rc或fstab全文 |
| validator边界 | 通用validator exit1缺`HOLD pid1`，**非PASS**；不写成功HOLD/cleanup全0。zero修复取原始完整日志中AVC缺失、ueventd成功日志与归属标记交叉核对；最终收束取audit/panic comm |

## 三、真机实证：零设备由 ueventd 接管，zero 标签/chown AVC 不再出现

### 3.1 设备归属与冷启动

- 基座设备读数：`T61E: DEV umount=0 mount=0 null=0 zero=-1 random=0 urandom=0 kmsg=0`。`zero=-1` 与本轮刻意跳过预造对应，不是设备最终缺失或mknod失败；其余first-stage节点仍按原路径准备好。
- 归属标记：`T61Q: ZERO owner=ueventd mknod=skipped`。探针明确不预造，让真实ueventd负责创建。
- 冷启动结果：`ueventd: Coldboot took 0.337 seconds`实际完成；完整后续日志无ueventd对zero的标签/所有权错误。
- T61q前（T61p历史对照）：真实ueventd对探针预造的 `/dev/zero` 无法relabel为`zero_device`，chown uid0/gid4294967295 Permission denied，audit1400拒`relabelfrom`/`setattr`，scontext `u:r:ueventd:s0`、tcontext `u:object_r:tmpfs:s0`、chr_file、permissive0。
- T61q实机：上述zero标签与chown两条AVC完全不再出现，也未观察到替代的zero相关ueventd错误。可归因为创建责任交给ueventd后，节点不再以error标签tmpfs由ueventd硬重标；这是真实日志前后对照而非仅离线推测。

### 3.2 基座与主链并未回退

| 类别 | T61q 真机读数/结果 | 解释 |
|---|---|---|
| 全根策略/guard/PTY | `T61P: ROOTS ro=1 nodev=1 nosuid=0 noexec=0 mounts=5`；`T61L: DEVPTY mount=0 ptmx=0 open=10`；`T61N: PRINTK_GUARD … active=1` | T61p全只读根去nosuid、DEVPTY、私有RO printk guard均保留；enforcing仍在 |
| 真实自检 | vendor boringssl32/64与系统boringssl32/64均status0；真实init继续处理后续动作 | 四项自检成功仍在；不写所有服务/驱动就绪，更不等于zygote/UI成功 |
| vendor modprobe | pid17（本轮编号），status1、非致命；内核仍报MTK厂商4.19模块与6.12 KMI/struct module不匹配，模块未加载 | modprobe实际执行能力保留，但驱动/模块兼容未由T61q修复；status1非本轮致命点 |
| Android守护启动 | prng_seeder、logd、lmkd实际启动；lmkd随后退出0不证就绪；servicemanager/hwservicemanager/vndservicemanager仍starting，不证成功注册；vold starting | T61p观察到的启动进展重现，但只是相应启动/部分socket证据，不外推所有服务健康/稳定 |
| 其他缺口 | vold FATAL/DM/loop环境错误仍在；T61p已知其他权限/cgroup缺口并未宣称解决 | T61q只覆盖zero归属，不是全绿或综合环境修复 |

## 四、早期挂载阻塞仍在：`fs` action 后无 post-fs 后续日志

- 约 **7.192 s** 真实init日志：`processing action (fs) from /vendor/etc/init/hw/init.mt6765.rc:98`。本条只摘录脱敏字段，不发布rc原文。
- 随后 init/libfs_mgr 报未知 flag `resize` warning；此后到窗口结束前没有post-fs后续业务日志，也没有证据表明真实`mount_all --early`或后续挂载链已完成。
- T61q仍受控走到`fs` action，说明zero归属修复没有使init在更早的ueventd阶段被阻断；但**不能把`fs` action出现写成挂载成功**。15 s外层窗口在约19.692 s结束，SIGKILL仍被audit拒，outer最终自身退出触发预期panic；因此无法用本轮窗口证明更晚时刻会发生什么，也不能定论唯一阻塞点。
- 真实`mount_all`/post-fs、zygote、SurfaceFlinger、bootanimation/UI均未有成功或稳定常驻证据；不是完整Android启动。

## 五、新增 vold/loop 审计与 earlymount 分析方向

| 顺序 | T61q 脱敏真机证据 | 保守解释 |
|---|---|---|
| 1 | 约7.296–7.300 s 两条audit1400：`denied { getattr } for pid=155 comm="vold" path="/dev/mmcblk0p38" dev="devtmpfs" ino=178 scontext=u:r:vold:s0 tcontext=u:object_r:device:s0 tclass=blk_file permissive=0` | vold实际尝试getattr raw eMMC分区的devtmpfs路径被enforcing拒；两条属同一类启动扫描审计，不是zero标签/chown复发，也不由zero修复解决 |
| 2 | 日志中loop设备状态查询失败：`LOOP_GET_STATUS64` Permission denied，涉及loop0/2/3/1/4；vold另有`FATAL`与`DM_DEV_STATUS` system `No such device or address`(ENXIO) | loop/DM环境仍异常，不能写vold初始化成功、loop映射健康或system逻辑分区已挂载 |
| 3 | earlymount只读分析（解释方向，不是新已证修复） | 外层把raw mmcblk backing挂到loop时，vold对backing的devtmpfs generic `device`路径getattr被拒，可使loop状态查询变EACCES；该拒绝属于启动扫描中的非直接致命项。`DM_DEV_STATUS` system ENXIO符合不存在名为system的dm-linear映射，vold对此记FATAL仍会发生 |
| 4 | T61q修复范围核对 | T61q只让zero由ueventd正确创建，消除了zero标签/chown缺口；未改变vold读sysfs/dm/loop权限、未创建dm-linear映射、未修改厂商早期挂载配置。不能写vold FATAL/DM ENXIO已解决或挂载阻塞已突破 |

**为什么只能写“分析方向”：** 新增两条getattr audit是直接真机证据；把它们联到loop查询EACCES、以及将`DM_DEV_STATUS system ENXIO`联系到缺dm-linear映射，是earlymount对日志/运行环境的机制分析，尚未由本轮修复实验或更长窗口最终确认主阻塞链。不发布私有rc/fstab原文，不把分析写成成功对策。

## 六、下一步 T61r：仅延长受控窗口以取证，尚待实现/上机

| 项目 | 当前状态/报告口径 |
|---|---|
| 计划目的 | T61r拟仅把受控观测窗口延长约23 s，观察更晚时刻init/fs_mgr是否报告等待设备超时，尝试定位阻塞的挂载设备；属于诊断观测方向，不是功能修复已成功 |
| 预计思路 | 目标是看`fs_mgr`的`WaitForFile`类20 s超时是否会暴露具体等待设备/路径；仅是待验证观测假设，本报告不预写其日志、结果或根因结论 |
| 当前验证状态 | 尚在实现、未上机；T61q文档发布没有运行ADB/QEMU/构建，也不预写T61r成功/失败。之后须独立真机授权与证据，不能把计划写成本轮事实 |
| 仍需解决的问题 | 真实early mount/post-fs、vold loop/DM、权限与cgroup环境、vendor模块KMI兼容等均未由T61q解决；即使未来越过更早阻塞，仍需另行证明zygote/UI/稳定常驻，不能从zero成功外推完整Android |

## 七、脱敏读数索引：逐项核对而不发布原始日志

- `T61E: DEV umount=0 mount=0 null=0 zero=-1 random=0 urandom=0 kmsg=0`：探针预造阶段，zero明确跳过。
- `T61Q: ZERO owner=ueventd mknod=skipped`：zero创建责任交给真实ueventd。
- `T61P: ROOTS ro=1 nodev=1 nosuid=0 noexec=0 mounts=5`：五真实只读根去nosuid基座保持。
- `T61L: DEVPTY mount=0 ptmx=0 open=10`：私有PTY基座保持。
- `T61N: PRINTK_GUARD … active=1`：私有只读printk guard仍生效，后续日志可见。
- `ueventd: Coldboot took 0.337 seconds`：ueventd自行创建设备后冷启动成功。
- T61p两条zero相关AVC：`relabelfrom`/`setattr`、chown拒绝；T61q完整日志中已不再出现，无替代zero错误。
- vendor boringssl32/64与系统boringssl32/64：四项实际status0，旧失败链未重现。
- vendor modprobe：pid17、status1非致命、KMI/struct module不匹配、模块未加载；非本轮挂载修复。
- prng_seeder/logd/lmkd实际启动；lmkd退出0不证就绪，socket创建不等于所有负责人服务稳定。
- servicemanager/hwservicemanager/vndservicemanager仅starting，不证注册成功；vold starting并仍报FATAL/DM/loop环境错误。
- 约7.192 s：`processing action (fs) from /vendor/etc/init/hw/init.mt6765.rc:98`，随后libfs_mgr unknown flag `resize`；之后无post-fs业务日志。
- 约7.296–7.300 s两条audit1400 getattr拒绝：pid155 comm vold，path `/dev/mmcblk0p38`、devtmpfs、ino178、scontext `u:r:vold:s0`→tcontext `u:object_r:device:s0`、blk_file、permissive0。
- loop状态查询：`LOOP_GET_STATUS64` Permission denied，涉及loop0/2/3/1/4；earlymount只读分析认为与backing devtmpfs getattr拒绝有关，不是已由T61q解决的缺陷。
- vold `DM_DEV_STATUS` system `No such device or address` ENXIO/FATAL仍在；分析指不存在名为system的dm-linear映射，未创建映射或被T61q修复。
- 约19.692 s：外层15 s窗口SIGKILL仍被audit拒，kernel→init、permissive0；父comm `iK0d`，非成功cleanup。
- 约21.700 s：outer exit0/`Attempted to kill init exitcode0`/`Comm:iK0d`为其自身预期panic；空pstore、validator exit1缺HOLD，非PASS。
- T61q boot保留、recovery/vbmeta原基线；未证inner正常退出、稳定常驻、post-fs/mount成功或zygote/UI启动。
- T61r拟延长窗口约23 s，仅待实现/上机验证；等待设备超时能否定位阻塞是观测目的，不预写结果。

**结论：T61q用最小责任对齐让ueventd冷启动自行创建 `/dev/zero`，真机实证zero_device标签/chown两条AVC完全消失、Coldboot 0.337 s成功，主链四项boringssl自检status0及Android守护启动仍在；这是信息性部分进展。真实init的`fs`早期挂载阻塞、vold getattr/loop/DM环境问题及最终外层15 s超时iK0d预期panic仍在，**没有突破挂载阻塞，未启动post-fs/zygote/UI或证明稳定常驻；T61r延长窗口仅待验证方向，不预写结果。**
