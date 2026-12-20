# T61r 真机报告 · 23 秒诊断窗口直接定位早期挂载的同步等待：`fs_mgr` 等待 `/dev/.../by-name/md_udc` 约 20 秒后跳过

**T61r 真正成功执行，并用延长到约 23 秒的诊断窗口第一次直接看见早期挂载阻塞：真实 init 在约 7.112275 s 进入 `fs` action，约 27.149052 s `libfs_mgr` 明示正在 `mount_all` 中跳过 `/dev/block/platform/bootdevice/by-name/md_udc`，随后 `inotify_add_watch` 失败。** 从进入 `fs` 到该条日志约 **20.037 秒**，直接对上 AOSP13 `fs_mgr` 对 `fstab.mt6765` 的 `/metadata` 项执行 `WaitForFile(entry.blk_device, 20s)` 的同步等待；不是根据超时长度猜出来的。T61q 的 15 秒窗口在这条日志出现前已结束，延长约 23 秒正是为诊断取证。

**这是定位成功，不是挂载成功、更不是 Android 启动。** 该 by-name 路径在受控 inner `/dev` 中不可用/未就绪；更深的“为什么 ueventd 已创建 loop/普通设备节点，却没有提供该 by-name 路径”只列假设，未完全确定内部实现。路径等待后 `fs_mgr` 是跳过该项，并无证据真实 `mount_all`/post-fs 完成或格式化成功；窗口仍由外层超时、父 SIGKILL 被 enforcing 拒（`iK0d`）、outer 自身 exit0/预期 panic 收束。无 zygote/SurfaceFlinger/bootanim 成功证据，不是稳定常驻；T61s 私有 by-name 命名补桥仅待隔离验证，不预写结果。

## 一、T61r 一页结论与证据边界

| 项目 | T61r 实机结果 | 严格解释/不可外推 |
|---|---|---|
| 本轮是否真运行候选 | 首次重启为 factory-key 环境偶发，候选未被执行，取证无效；重新核对基座后仅重试一次，第二次 raw LK 大小与 T61r 独有 `wait_rounds=230 timeout_ms=23000` 等标记均实际出现 | 首次无效不等于 T61r 实机失败或成功；第二次才是实际诊断结果。报告同时如实保留两次记录 |
| 代码究竟改了什么 | `f7094e9…` 在 T61q 上仅 +7/-1 行，新宏 `T61_DIAG_WINDOW_23S` 将 `T61_INIT_WAIT_ROUNDS` 从150调为230；其余探测、mount flags、guard、超时回收等完全相同 | 纯观测窗口/等待轮数诊断调整，不是性能优化、不是放宽策略、不是新驱动/挂载修复 |
| 直接看到了什么阻塞 | 约7.112275 s `fs` action；约27.149052 s `[libfs_mgr]Skipping '…/by-name/md_udc' during mount_all`，随后 `inotify_add_watch` 失败 | 成功定位到 `fs_mgr` 对 `md_udc` by-name 路径约20秒的同步文件等待；这条日志是实际新原始证据，不是T61s后验推断 |
| 为什么能看见 | T61q 15秒窗口内没出现post-fs日志；T61r保持其余相同，只延长窗口到约23秒，27.149的等待超时因此落在观测内 | 23秒延长是为诊断可见性，非性能提升；T61q没看见不是没有等待，T61r看见也不表示等待已消除 |
| 是否越过了等待 | **否。** `fs_mgr`在20秒后明确Skipping `md_udc`并出现inotify watch失败；无证据真实挂载流程继续成功、post-fs完成或数据分区写入/格式化 | “跳过该项”不是“成功挂载”，更不是完整Android启动。实际fstab/rc原文未公开，不以此报告声称其他所有挂载项成功/失败 |
| 如何结束 | 约27.736119 s audit拒外层SIGKILL；父`iK0d`；outer最终exit_group0，约29.740811 s预期panic `Attempted to kill init exitcode0`/Comm iK0d，最终recovery | 比T61p/q约21.700 s的收束晚约8.04秒，来自更长窗口；仍非inner正常退出/稳定常驻/mount成功。validator exit1缺HOLD非PASS |

## 二、代码范围、产物与离线核验

| 项目 | 证据 |
|---|---|
| 提交/范围 | `f7094e90adcd186b71da264ac77331d288ef8159`，仅 `scripts/user-storage-init.c` +7/-1行；已合入 `main=73c351e00bc4783af3b8fa70f22506a38b8bae0c` |
| 唯一功能差异 | 独立宏 `T61_DIAG_WINDOW_23S` 基于T61q设置 `T61_INIT_WAIT_ROUNDS=230`（原150）；换算约23 s受控诊断窗口，其余行为完全相同：T61p五真实只读根去nosuid、T61q ueventd-owned zero、DEVPTY、私有RO printk guard、SELinuxFS enforcing、外层回收等 |
| 私有 ELF | 55,488 B；SHA-256 `5b38c15d6fc5226b3a27f52f741dded9dc85ec69eefa771dd595729698b4edc2` |
| 压缩 ramdisk | 20,762 B；SHA-256 `6c01b1ac58523660cf4295dc6874e4e698a16d0c05fd36fb8b2691bcf69071f7` |
| boot 候选 | 11,358,208 B（5546 blocks）；SHA-256 `765df4b01019cd7acb275b2bdede424782f10ac9cc1e9e27a416a2709df8b5e4` |
| 离线回归 | 通用boot verifier 11 PASS；QEMU官方四组+fake 23 s PASS；旧T61q ELF哈希`f4559ab3…`保持。离线测试只验证构建/模拟行为，真实结果取第二次原始console与LK读数 |
| 内核一致性 | 真实内核仍`#69`、T59 Image gzip 11,202,845 B一致；T61r只差分受控ramdisk/等待轮数，不改内核镜像、真实分区或策略 |

## 三、必须如实记录：首次重启为 factory-key 条件进入 recovery，候选内核没有运行

| 观察 | 首次记录（无效尝试） | 判定 |
|---|---|---|
| 时间/表面现象 | 19:26:51.036+08 `adb reboot`，约2.3 s断开；56.9 s后首次见recovery，uptime约10.96 s | 起初仅看“回到recovery”不足以证明新候选运行；需要核验唯一标记与加载镜像 |
| 新取证不含候选证据 | 私有新expdb没有T61r独有标记；所得console SHA-256竟与T61q完全相同`cbff0a53…` | 不能把旧候选console当T61r新日志，更不能据此写T61r失败/成功 |
| 原始LK按键/factory证据 | 新记录 `[1350] key 0 is pressed`、`[FACTORY] Detect cal key`、`[FACTORY] Enable recovery mode`、`boot mode select` | 设备启动器检测到物理按键/工厂校准备用路径，条件分支进入recovery；属环境偶发，不是T61r代码触发异常 |
| 实际加载了什么 | LK加载recovery内核`kernel_sz=0x00d4368d`、ramdisk大小32077307，而非T61r测试内核`aaf11d`、ramdisk20,762 B | 候选内核/ramdisk根本没启动；本轮为无效尝试，不计候选失败，也不计候选PASS |
| 私有取证 | 首次私有expdb快照SHA-256 `757ade76a685930128f30717e35e280ccb4be72affb5528e1aedbb10baac9baf` | 仅保留私有摘要/公开安全短字段，不发布raw日志、序列号、UUID或完整厂商rc/fstab |

## 四、只读核对后仅重试一次：第二次确证 T61r 实际运行

| 项目 | 第二次（有效结果）证据 | 解释/边界 |
|---|---|---|
| 重试前核对 | 只读确认recovery uptime约277.85 s、设备boot摘要仍为`9c4a…`、recovery/vbmeta为原基线；未在候选未运行时盲改分区 | 只读核验后重试，不把首次恢复窗口的旧状态误当新候选结果 |
| 时机与启动观察 | 19:32:15.745+08仅重试一次；约2.3 s断开，首次于117.8 s见recovery，uptime约10.89 s、ro.bootmode recovery、ro.bootreason reboot_longkey、pstore空；最终设备仍保留T61r boot、guard/recovery/vbmeta基线不变 | 重试一次后成功取到实际T61r日志；不推断观测间隔内具体过程或设备已恢复成Android |
| 实际加载候选 | raw LK记录 `kernel real kernel_sz=0x00aaf11d`（11,202,845 B T61r kernel gzip）及 `booting linux … ramdisk … (20762)`；与T61r ramdisk20,762 B一致，非首次recovery内核/大ramdisk | 与首次恢复内核大小/ramdisk明显不同，确证候选真实启动而非recovery旧日志 |
| T61r独有新标记 | 约4.705153 s `T61I: MODE selinux_setup wait_rounds=230 timeout_ms=23000`；约4.712596 s `T61Q: ZERO owner=ueventd mknod=skipped` | 前者直接证明挂载等待轮数/23 s新窗口，后者确认T61q基座；两标记在首次无效expdb缺失 |
| 私有expdb/控制台摘要 | 第二次私有expdb 20,971,520 B，SHA-256 `1a243c1531e184333464ed3c82177c69e8bb10a3e25eac281e2b2dfc5adaafa7`；原始控制台摘要101,608 B、1197行，SHA-256 `6c7671a191dab388136c93e0d4c7198a1e09e0103e2401a024ac49d409a62b94` | 只发布哈希、大小及脱敏短字段，不发布raw原文/私有路径或二进制 |
| 真机完整写入回读 | 完整boot预测=实际 `9c4a644dc406e8e5d7754e3e27a715f99edcdc6cb8b1a91c65a370ebc3ae9c76` | 设备最终保留T61r候选boot，recovery/vbmeta仍原基线；不把保留测试boot写成恢复成功或Android启动成功 |
| validator/等待期日志边界 | 通用validator exit1缺`HOLD pid1`，**非PASS**；等待期间父写kmsg被enforcing拒，因此没有`T61E timeout`行属预期 | 最终结果取可读原始console、audit及外层panic Comm编码；不写cleanup全0或成功HOLD，不把父不可写kmsg写成inner未等待 |

## 五、第二次 T61r 真机时间线：约20秒同步等待被23秒窗口直接捕获

| 时间 | 脱敏日志/审计摘要 | 解释 |
|---|---|---|
| 前期链 | T61q全链保持：`T61P ROOTS ro1 nodev1 nosuid0 noexec0 mounts5`、DEVPTY、guard active/enforcing、真实策略/第二stage/bootstrap/普通动态引擎正常；ueventd自行建zero、无T61p zero标签/chown AVC、Coldboot成功 | T61r只在T61q上延长时间，未破坏zero修复或主链；不把全部服务写成健康 |
| 自检与服务 | vendor/系统boringssl四项仍按日志实际status0；prng_seeder/logd/lmkd启动等保持，lmkd退出0不证就绪；modprobe/其他服务的既有边界不因延长窗口自动解决 | T61r新增信息是后续等待，不是新服务通过或驱动加载；无zygote/SF/UI成功 |
| 7.104837 | `processing early-fs` | 真实init进入early-fs |
| 7.106418 | `starting vold` | vold启动路径 |
| **7.112275** | `processing action (fs) from /vendor/etc/init/hw/init.mt6765.rc:98` | 真实init进入`fs` action，本报告以此时起算后续等待 |
| 7.115649 | `init: [libfs_mgr]Warning unknown flag resize` | 先前T61p/q已见的warning；不是本次新发现的md_udc同步等待本身 |
| 约7.118 | task profile/foreground tasks失败 | cgroup/任务配置环境缺口仍在；后续没有把这些warning误写成已恢复 |
| 约7.218/7.221 | audit拒vold `getattr`：devtmpfs backing `/dev/mmcblk0p38`、vold→device blk_file等脱敏字段；各loop `LOOP_GET_STATUS64` Permission denied | T61q新增vold/loop审计证据重现，属于vold启动扫描环境异常，非直接致本次外层窗口结束；不能写vold FATAL/DM错误已修 |
| 约7.233/7.234 | vold `DM_DEV_STATUS` system ENXIO；`could not find logical partition system`同类错误 | 无名为system的dm-linear映射环境持续；不等于真实system逻辑分区已经由T61r挂载成功 |
| **约7.112 → 27.149052** | init在fs动作后基本无新业务日志，等待约 **20.037 s**；随后 `init: [libfs_mgr]Skipping '/dev/block/platform/bootdevice/by-name/md_udc' during mount_all`，接着 `inotify_add_watch`失败 | **直接真机证据：** fs_mgr对`md_udc`路径的同步等待持续约20秒，超时后跳过监控/挂载该项；不是猜、不是把15s窗口的沉默当证明 |
| 等待期与27.736119 | 父等待期间kmsg写入被拒无timeout行属预期；约27.736119 audit `denied { sigkill } for pid=1 comm=init`、kernel→init、permissive0；父Comm `iK0d`（errno13），继续kmsg/sys_admin被拒 | 23s诊断窗口到期但enforcing拒父杀init；父负路径编码再次留证，非inner自行退出/清理成功 |
| **29.740811** | outer最终exit_group0；内核 `Kernel panic - not syncing: Attempted to kill init! exitcode=0x00000000`、`Comm: iK0d` | 比T61p/q约21.700 s的预期收束晚约8.04秒，来自23s诊断窗口；仍是外层自身panic、仍在watchdog前收束，非inner退出0、稳定常驻或完整Android启动 |

## 六、直接证明的等待、AOSP13 依据与仍属假设的更深原因

| 层次 | 结论 | 证据/边界 |
|---|---|---|
| 已验证的同步等待 | 真实init `fs` action后`libfs_mgr`约20秒同步等待 `/dev/block/platform/bootdevice/by-name/md_udc`，随后Skipping并inotify watch失败 | 第二次T61r实际独有窗口日志+时间差20.037 s；T61p/q在15秒窗口无法看到27.149的超时输出 |
| AOSP13机制核对 | 与AOSP13 `libfs_mgr` `WaitForFile(entry.blk_device, 20s)`等待fstab.mt6765的`/metadata`项相符：block device为`md_udc`by-name路径，等待超时后跳过监控/挂载并报inotify失败 | 只读私有fstab分析，公开报告不贴原文；把机制匹配与真机日志分开写，不伪称看到所有内部变量 |
| 等待直接原因限定 | 该`md_udc` by-name路径在受控inner `/dev`下不可用或未就绪，20秒内未被提供 | 日志直指路径等待；不证明真实硬件没有该设备、不证明真实分区损坏或镜像缺失，也不证明任何写入成功 |
| 更深原因仅假设 | 为什么ueventd已可创建loop块节点/普通设备，却没有提供此by-name路径，需调查ueventd目录创建/链接补偿/命名空间差异等 | 尚未完全确定内部实现，报告不以任一假设作最终根因，更不写已修复或必然格式化 |
| 与之前问题关系 | T61q zero归属已修，T61r仍保留；vold getattr/loop/DM环境错误与fs_mgr md_udc等待分别存在 | T61r新发现的是本次20秒同步等待；没有把vold非直接致命警告或zero旧问题说成这次超时根因 |

## 七、下一步 T61s：仅私有命名空间 by-name 命名补桥，待隔离验证

- **定位性质：** T61s目前仅计划/在实现，基于T61r保持23 s窗口与全部真实只读/策略/guard/外层回收限制，不预写成功；目标是检验补齐inner设备命名后真实`mount_all`能否越过上述等待。
- **仅私有RAM `/dev`补桥：** 由探针预建必要`by-name`目录及7条符号链接，只读恢复当前真实设备映射：`md_udc → mmcblk0p13`、`cache → mmcblk0p40`、`protect1 → mmcblk0p15`、`protect2 → mmcblk0p16`、`nvdata → mmcblk0p12`、`nvcfg → mmcblk0p11`、`persist → mmcblk0p18`；目标块节点本身仍由真实ueventd创建，不在报告发布任何分区内容或厂商原文。
- **严格边界：** 这是受控inner命名空间的设备命名补桥，不是改真实分区表、绕过SELinux或已证明挂载成功；可能使真实`fs_mgr`继续检查/挂载甚至触发临时数据分区格式化，属于用户已有bold实验授权范围内的待隔离验证事项，报告只写即将验证的方向，不把可能性写成已发生结果。
- **成功判据仍待实际日志：** 是否越过`md_udc`20秒等待、后续fs_mgr/vold/DM行为、是否格式化为临时数据分区后果、能否到post-fs或更远zygote/UI，都需独立真机授权与原始脱敏证据；本报告不预言，也不将T61r的Skipping写成最终mount成功。

## 八、脱敏读数索引：区分无效首轮、有效第二次与后续计划

- 首次19:26:51.036+08重启，LK按键/factory记录触发恢复分支；加载recovery内核`0x00d4368d`/大ramdisk，无T61r独有标记，console哈希同T61q。
- 首次无效expdb仅私有摘要`757ade76…baac9baf`，不计T61r候选失败或成功；厂商/factory原文不发布。
- 重试前recovery uptime约277.85 s、boot摘要`9c4a…`、recovery/vbmeta基线只读确认；19:32:15.745+08仅重试一次。
- 第二次LK实际加载`kernel_sz=0x00aaf11d`与ramdisk`(20762)`；与私有ELF/ramdisk构建摘要链对应。
- `T61I: MODE selinux_setup wait_rounds=230 timeout_ms=23000`@4.705153：T61r宏/23s窗口真实生效。
- `T61Q: ZERO owner=ueventd mknod=skipped`@4.712596：T61q基座保持。
- `T61P ROOTS ro=1 nodev=1 nosuid=0 noexec=0 mounts=5`、DEVPTY、guard active、enforcing：受控前置链保持。
- zero由ueventd冷启动创建、无旧标签/chown AVC；T61r并未重启该缺口，也不以延长窗口替代其已证结果。
- vendor/系统boringssl四项status0保持；Android守护启动等只按实际局部证据，lmkd退出0未证就绪、starting服务未证成功注册。
- 7.104837 processing early-fs；7.106418 starting vold；7.112275 processing action fs（vendor rc:98）。
- 7.115649 `[libfs_mgr]Warning unknown flag resize`；这是已见warning，不是新的md_udc等待证据本身。
- 约7.218/7.221 vold getattr审计拒绝/loop0、2、3、1、4 LOOP_GET_STATUS64 Permission denied；T61q环境问题仍在。
- 约7.233/7.234 vold DM_DEV_STATUS system ENXIO/could not find system；不等于真实system逻辑分区已挂载成功。
- 27.149052 `[libfs_mgr]Skipping '/dev/block/platform/bootdevice/by-name/md_udc' during mount_all`；从fs action约20.037s，AOSP13 WaitForFile20s核对只是机制支持。
- 随后`inotify_add_watch`失败：跳过设备监控/挂载项，不是成功挂载或post-fs完成。
- 更深by-name提供缺口原因仅列ueventd目录/链接补偿/命名空间等假设，未完全确定内部实现，不预写修复。
- 27.736119 audit拒sigkill pid1 init（kernel→init、permissive0）；父Comm`iK0d`（errno13），等待期无kmsg timeout行属父写权限被拒的预期。
- 29.740811 outer exit_group0/预期panic`Attempted to kill init exitcode0`/Comm iK0d；比T61p/q晚约8.04s来自23s窗口，不是inner退出/稳定常驻。
- validator exit1缺HOLD非PASS、pstore空；最终boot保留T61r、recovery/vbmeta原基线，guard/enforcing易失状态复位清除。
- T61s仅拟在私有RAM `/dev`补by-name目录与七条映射链接，目标节点仍由ueventd创建；是否越过等待/是否触发挂载或临时数据分区格式化只待隔离验证，不预写成功。

**结论：T61r第二次实际运行 `f7094e9…` 候选，23秒诊断窗口在27.149052 s直接捕获`fs_mgr`等待by-name `md_udc`约20秒后Skipping与inotify失败，首次把早期挂载阻塞从推测变成可定位的同步等待；首次factory-key进recovery是候选未运行的无效尝试，已如实保留。延长窗口是诊断而非性能/修复，T61r没有越过mount、没有启动post-fs/zygote/UI或证明稳定常驻；T61s私有by-name补桥仅待验证，不预写结果。**
