# T61s 真机报告 · 私有 by-name 补桥后真实 enforcing init 首次完成同步 `mount_all --early`（911 ms），metadata/cache 真实 ext4/rw/fsck 成功；随后 vold SIGABRT 触发重启链

**T61s 是受控真机诊断的重要里程碑：真实 enforcing Android init 在私有 inner PID/mount namespaces 中首次实际通过同步 `mount_all --early`，而不是等待约20秒后跳过。** 探针只在私有RAM `/dev` tmpfs预建4个目录及7条by-name符号链接，目标块节点仍由真实ueventd创建。日志逐项确认 `dirs_ok=4 links_ok=7 expected=7`；真实 `libfs_mgr`先后对 `/metadata`（md_udc→mmcblk0p13）与 `/cache`（cache→mmcblk0p40）完成读写挂载、`check_fs`、卸载、真实`e2fsck`、读写重挂并返回 `__mount(...)=0: Success`。约8.113933 s `Command 'mount_all /vendor/etc/fstab.mt6765 --early' action=fs ... took 911ms and succeeded`直接闭环T61r定位的同步等待。

**但这不是完整Android启动或稳定运行，且真实写盘已发生。** 其余protect1/protect2/nvdata/nvcfg/persist五项仍因私有环境target挂载点缺失而`check_fs`/最终mount ENOENT，未挂载成功；`mount_all`整体返回成功不等于七项全挂。metadata/cache真实rw挂载及日志/journal处理、persist等真实e2fsck `recovering journal`意味着对真实临时分区已有元数据/日志写入；报告透明披露，不写全盘无损、用户数据完整性或格式化成功保证。随后vold因DM/loop环境异常于8.115710收到signal6，其`reboot_on_failure`触发`reboot,vold-failed`与嵌套shutdown，nested PIDNS把reboot映射SIGHUP终止inner（outer panic `Comm:iS01`）。结束不是23 s窗口到期、不是mount_all崩溃，也不是整机真实重启或硬件致命损坏。

## 一、T61s 一页结论与严格边界

| 项目 | T61s 真机结论 | 必须保留的边界 |
|---|---|---|
| 根因修复是否生效 | **是。** T61r真实fs_mgr等待by-name `md_udc`约20秒后Skipping；T61s补私有by-name目录/链接后，mount_all --early实际完成、took911 ms且succeeded | 成功完成早期mount_all调用并真实挂了部分项；不是全部七项挂载成功、不是完整Android/zygote/UI成功 |
| 代码是否改真实分区/策略 | **否。** `T61_BYNAME_NODES`仅在私有RAM `/dev` tmpfs建目录与符号链接，不mknod mmc目标、不改真实system/vendor、不改策略或内核、不放宽enforcing、不绕过已有限制 | 私有namespace命名补桥让真实fs_mgr按设备名找到节点；挂载动作由真实init/fs_mgr/e2fsck/vold执行，不是假响应或只打印成功 |
| 哪些真实分区挂载成功 | **/metadata及/cache。** 两条均真实rw初挂→check_fs成功→卸载→真实e2fsck→rw重挂→__mount返回0 Success | cache先经历真实journal recovery并打印recovery complete；metadata/cache是当前真实临时实验分区，不保证其他分区数据可用或用户数据完整 |
| 哪些未挂成功 | protect1、protect2、nvdata、nvcfg、persist五项最终check_fs/mount ENOENT；e2fsck却已在对应真实块设备实际运行并给出inode/block计数 | mount_all整体succeeded不掩盖五项缺失；persist首次e2fsck recovering journal，不将这些项写成成功或数据无损 |
| 是否发生真实写盘 | **是。** metadata/cache真实rw挂载及journal处理，多项真实e2fsck运行；缓存日志有recovering journal/recovery complete，persist首次e2fsck recovering journal；切回recovery后设备仍正常可操作 | 报告明确这是真实临时数据分区的元数据/日志写入，不是纯只读观察；用户此前宽泛bold授权涵盖实验，本报告不保证用户数据/全盘无损，不发布UUID原文 |
| 后来为何结束 | vold约7.315起loop查询Permission denied非致命预警，DM_DEV_STATUS system ENXIO；8.115710 vold pid33 signal6→清理成功→reboot_on_failure shutdown `reboot,vold-failed`→EXT4卸载metadata/cache→inner结束→outer自身预期panic10.265566 `Comm:iS01` | 是vold缺失DM映射环境下SIGABRT导致重启链，不是mount_all崩溃/23s窗口到期/硬件致命损坏；nested reboot映射SIGHUP，不是整机真实复位。outer自身exit后预期panic不代表vold正常 |
| 里程碑如何表述 | 真实enforcing Android init首次实际通过同步mount_all --early并真实fsck/rw挂载部分当前分区，根因修复奏效 | 仍非完整Android启动/稳定常驻，无zygote/SurfaceFlinger/bootanim/UI成功证据；validator exit1缺HOLD因shutdown链，非PASS；T61t仅方向不预写 |

## 二、代码范围、产物与离线核验

| 项目 | 证据 |
|---|---|
| 实现提交 | `49acd7533127c5210de5bdf1c5ad866bbd7a3e27`，仅`scripts/user-storage-init.c` +47行，新宏`T61_BYNAME_NODES`，基于T61r；已合入`main=255d8bf342f0b434c5d10b953e86fec325bae35c` |
| 唯一新增动作 | 仅在私有RAM `/dev` tmpfs创建4个必要目录及7条by-name符号链接；映射由真实设备recovery只读核对，目标mmc块节点仍完全由真实ueventd创建，探针不mknod mmc目标 |
| 七条真实映射 | `md_udc→mmcblk0p13`、`cache→mmcblk0p40`、`protect1→mmcblk0p15`、`protect2→mmcblk0p16`、`nvdata→mmcblk0p12`、`nvcfg→mmcblk0p11`、`persist→mmcblk0p18`；只写私有设备命名空间，不发布真实分区UUID或厂商fstab原文 |
| 保持的基座 | T61r 23 s窗口、T61q zero归ueventd、T61p五真实只读根去nosuid但保持RDONLY/NODEV/NOATIME、T61n私有RO printk guard、T61m comm/RC、DEVPTY、SELinuxFS真实策略/enforcing及外层回收全部保留；不改真实system/vendor/内核/策略 |
| 私有ELF | 57,512 B；SHA-256 `5dea6b6d56dcbd4f82f781884badd9b29de1b870cfbfa65df2fe45d71fee13d4` |
| 压缩ramdisk | 21,437 B；SHA-256 `e43fa50428509d130a3b688115d9025d92284e25ad1fcd892dc0c6bec8955874` |
| boot候选 | 11,358,208 B（5546 blocks）；SHA-256 `7403edb081fefbc0fef2559621e282ccf089d67aa18f282806c1b39c0b382dde` |
| 离线验证 | 通用boot verifier 11 PASS；QEMU官方四组+private fake实际验证4次mkdir、7次symlink全部ret0，23 s清理PASS；离线只证明构造/回归，真机结果取实际原始console/EXT4/audit |
| 真机写入 | 完整boot预测=实际回读`9b171fc87f2d085556b72bc227ab942d0149c484f1719b68437584a669dc7090`；仅受控boot诊断流程，最终保留T61s boot；`recovery`=`4d39…bd551`、`vbmeta`=`0038…a606`原基线不变 |
| 重启与取证 | 19:42:09.913+08重启，约2.3 s断开，首次80.4 s见recovery；随后暂停ADB用户接另一手机，恢复后仅只读目标机recovery uptime约457.82 s、boot仍`9b17…`、原基线、pstore空。私有expdb快照SHA-256 `a1c469e0d32327e018e27ad0fb995d33c053e6d14896fcb6367026a41f918153` |
| 原始控制台与validator | 新console 115,815 B、1358行；SHA-256 `531592e367fbed80161a19f1240fba265a6025d8fc2f7413a69dbcc68b23b4c0`。validator exit1缺`HOLD`（因真实shutdown链提前结束），**非PASS**；不做成功HOLD/cleanup全0声明，结论取原始console、EXT4/e2fsck/audit/panic实读，不发布raw原文 |

## 三、私有 by-name 补桥实证：目录与链接先准备好，目标块节点仍归 ueventd

| 阶段 | 真机脱敏读数 | 意义 |
|---|---|---|
| 输出位置 | 原始console日志约678–689行逐项记录探针动作 | 可定位到补桥日志段，不以只出现最终计数替代逐项证据 |
| 目录 | 四次 `T61S: BYNAME MKDIR path=/dev/block... ret=0` | 私有RAM `/dev`下所需by-name父目录实际创建成功；只展示脱敏路径前缀 |
| 链接 | 七条 `T61S: BYNAME SYMLINK path=... target=... ret=0` | 七条映射全部创建成功，分别指向真实ueventd已提供的mmc命名目标；方向与T61t摘要一致，非真实分区表/策略改写 |
| 汇总 | `dirs_ok=4 links_ok=7 expected=7` | 数量严格匹配，非部分补桥碰巧通过；QEMU fake相同计数回归仅离线支持 |
| 保持项 | T61Q zero由ueventd冷启动、无旧zero标签/chown AVC；T61R 23 s设置、DEVPTY/guard/enforcing/五RO等基座日志保持 | T61s只新增私有设备命名补桥，前序成功不被撤销，也不把zero修复偷换成其他原因 |
| 因果边界 | 补桥后真实fs_mgr不再等待/Skipping `md_udc`，而完成mount_all --early 911 ms | 直接与此前T61r约20秒同步等待对照；不是先给结果再填充原因，更不能把私有namespace补桥写成真实init全局接管 |

## 四、真实 ext4 挂载、真实 e2fsck：/metadata 与 /cache 的逐项成功证据

| 时间 | 真机EXT4/fs_mgr/e2fsck摘要 | 可核实含义 |
|---|---|---|
| **7.200051** | `processing action (fs) from /vendor/etc/init/hw/init.mt6765.rc:98` | 真实init进入fs action，比T61r略早；随后主动工作并非静默等待 |
| 7.207 | fs_mgr读superblock，开始真实文件系统检查路径 | md_udc by-name此时可解析，再无20秒Skipping |
| **7.214719** | `EXT4-fs (mmcblk0p13): mounted filesystem … r/w with ordered data mode` | md_udc背后真实mmcblk0p13 ext4首次真实rw挂载成功；已有真实journal/元数据路径活动 |
| **7.216541** | `check_fs(): mount(md_udc,/metadata,ext4)=0: Success`，随后干净卸载供fsck | metadata最终目标/类型ext4 check_fs返回0，不是假打印挂载 |
| **7.222** | `Running /system/bin/e2fsck on mmcblk0p13` | 真实普通恢复工具e2fsck实际对md_udc底层的真实分区执行，不发布UUID |
| **7.282** | `e2fsck: … clean, 33/5792 files, 1779/5786 blocks` | metadata真实fsck输出clean及inode/block计数；报告只保留计数不公开完整设备标识/日志 |
| 7.291 | rw journalled data重挂路径 | fsck后真实读写重挂，不是仅只读检查或空目标tmpfs替代 |
| **7.293101** | `__mount(source=…md_udc,target=/metadata,type=ext4)=0: Success` | metadata最终真实rw挂载返回0；mount_all整体成功有实际结果支撑 |
| 7.297–7.316 | libfs_mgr记文件系统`/dev/.../cache` not cleanly shutdown，`stateflags=0x1,incompat=0x46`；随后7.316 rw挂载路径 | 真实cache并非干净关机状态，进入恢复处理；不写它原本clean |
| **7.345652** | `EXT4-fs (mmcblk0p40): recovery complete`，mounted `r/w with ordered data mode` | cache底层真实mmcblk0p40完成ext4 journal recovery并真实rw挂载；日志恢复是真实写盘/元数据变更 |
| 约7.33–7.43 | cache `check_fs`返回0、卸载、e2fsck `Pass 1…5` | cache真实check与fsck完成；不把flush日志混为纯只读检查 |
| **7.436** | `cache: 34/110592 files, … 42188/110592 blocks` | cache真实e2fsck后inode/block计数；保留为脱敏摘要，不发布分区UUID |
| 7.444 | rw重挂路径 | fsck后恢复真正读写挂载 |
| **7.446145** | `__mount(source=…cache,target=/cache,type=ext4)=0: Success` | cache最终真实rw挂载返回0；两项完整成功链互相独立佐证fs_mgr真实执行 |

## 五、其余五项：真实 e2fsck 已执行，但挂载点缺失导致未挂成功

| by-name/块设备 | 真实e2fsck输出摘要（按原始给定计数保留，不补造未给出的总block/UUID） | 日志状态与挂载结果 |
|---|---|---|
| `protect1→mmcblk0p15` | clean；计数`26/2048` | fs_mgr `check_fs(): mount(...target...,ext4)=-1: No such file or directory`；最终未挂载成功 |
| `protect2→mmcblk0p16` | clean；计数`25/2784` | 同上，真实e2fsck能读该块设备，但target缺失导致检查挂载返回-1，最终未挂 |
| `nvdata→mmcblk0p12` | clean；计数`368/16384` | target私有挂载点不存在，check_fs/最终mount ENOENT；不将fsck运行等同可用 |
| `nvcfg→mmcblk0p11` | clean；计数`15/8192` | 同上；未挂载成功，不能写nvcfg数据可用 |
| `persist→mmcblk0p18` | 首次e2fsck `recovering journal`；计数`35/12288` | 真实日志恢复写入迹象；最终仍因target ENOENT未挂，不写persist挂载成功 |
| 总计边界 | e2fsck实际执行于这些真实分区，日志能给计数/clean或恢复状态 | target日志样例`/mnt/vendor/protect_f(missing)`等，五项均未挂成功；不据fsck输出推定所有分区健康/数据无损 |

- 报告对五项仅保留给定计数：protect1 `26/2048`、protect2 `25/2784`、nvdata `368/16384`、nvcfg `15/8192`、persist `35/12288`；不把未提供的总block、UUID或完整设备序列补造为事实。T61s实际执行e2fsck两次各相关分区。
- fs_mgr随后明确 `Failed to mount an un-encryptable or wiped partition … No such file or directory`：这是私有环境target挂载点缺失/挂载失败证据，不是已证明真实分区被擦除/损坏。
- init的`mkdir /mnt/vendor/...`命令只见action rc13被processing处理，之后target仍missing；报告不写mkdir成功、不将rc13解释成目录已存在，不隐瞒五项未挂。
- **整体结论仍成立：** 约**8.113933** `Command 'mount_all /vendor/etc/fstab.mt6765 --early' action=fs ... took 911ms and succeeded`。succeeded是真实命令返回，背后是metadata/cache实际成功与五项target缺失并存的真实结果；不能写七项全绿或mount_all崩溃。

## 六、透明披露：真实临时分区写盘、日志恢复与数据完整性边界

| 写盘/恢复事实 | T61s真机证据 | 报告口径 |
|---|---|---|
| metadata真实rw | mmcblk0p13真实EXT4 mounted r/w，check_fs/fsck/重挂，最终__mount0 | 实际读写挂载/元数据与文件系统路径可能变化；不是只读观察，不称临时数据分区无损 |
| cache真实journal recovery | mmcblk0p40初态not cleanly shutdown、EXT4 `recovery complete`、mounted rw、e2fsck/重挂、最终__mount0 | 真实journal回放即真实写盘；不保证已有cache数据完好、不保证其他用户数据完整 |
| persist等e2fsck | persist首次输出`recovering journal`，其他列出clean/inode/block；真实e2fsck对多个底层块设备执行 | fsck/recovering journal有日志/元数据写入可能；ENOENT最终未挂不等于未运行fsck或块设备完全没变化 |
| 回退与授权 | 用户此前宽泛bold实验授权涵盖真实挂载/检查；测试后设备回原厂recovery仍正常可操作、boot保留T61s；恢复/vbmeta原基线；pstore空 | 报告明确披露真实临时分区元数据/日志写入，不宣称已备份/恢复用户数据或全盘无损保证；不把回recovery写成自动修复或数据完整性证明 |
| 隐私 | 仅发布脱敏分区别名、mmc主要编号、文件系统计数、时间和日志短字段 | 不发布分区UUID原文、完整raw日志/二进制/用户数据/厂商rc或fstab全文 |

## 七、随后真正阻断：vold对DM/loop环境SIGABRT，触发reboot_on_failure级联

| 时间 | 原始脱敏证据 | 解释 |
|---|---|---|
| 约7.315起 | `vold: Failed to LOOP_GET_STATUS64 /dev/block/loop...: Permission denied` | vold启动扫描loop权限预警，此时挂载仍继续，属非直接致命警告；不写loop正常或vold已就绪 |
| 7.330094 | `vold: DM_DEV_STATUS failed for system: No such device or address` | vold查名为system的DM映射返回ENXIO/设备地址不存在；真实日志直接证据 |
| 7.331215 | `could not find logical partition system: No such device or address` | 同样不是已建立system逻辑分区映射；挂载metadata/cache不补足vold期望的DM布局 |
| **8.115710** | `init: Service 'vold' (pid 33) received signal 6` | vold实际收到SIGABRT；不是外层23 s超时杀，也不是mount_all失败导致init直接被23 s窗口回收 |
| 约8.116 | init杀vold进程组成功 | 失败回收动作有日志；不据此写vold成功初始化或所有服务cleanup全0 |
| **8.118815** | `Service with 'reboot_on_failure' option failed, shutting down system.` | vold服务带reboot_on_failure，失败被init升级为系统shutdown；与T61n boringssl链同构但本次触发者是vold |
| **8.127965** | `Got shutdown_command 'reboot,vold-failed'` | shutdown原因明确vold-failed，而非mount_all崩溃、看门狗或测试窗口到期 |
| 8.13–8.152 | shutdown actions/Reboot start reason `reboot,vold-failed` → **8.152252** `Reboot ending, jumping to kernel` | 真实init启动reboot处理；nested PIDNS把reboot syscall映射SIGHUP，不会实际复位整机 |
| 约8.178/8.182 | EXT4 unmount metadata/cache | 两条已挂载真实ext4正常走卸载路径；随后关闭仍不能写完整Android启动或全盘数据无损 |
| **10.265566** | inner结束后outer诊断自身最终exit0，内核panic `Attempted to kill init exitcode0`、`Comm:iS01` | `iS01`=被signal1 SIGHUP终止，与nested reboot映射相符；outer自身预期panic收束，非23 s窗口到期或整机真实重启。T61s console总日志到约10.304 |
| 证据边界 | validator exit1缺HOLD，因真实shutdown链结束；非PASS；最终recovery原厂正常操作 | vold SIGABRT是真实服务失败/后续阻断，不是硬件致命损坏，也不证明已稳定常驻；不能把vold失败写成挂载失败或已修复 |

### 7.1 vold abort的AOSP13只读分析：不是硬件损坏，而是私有启动环境缺DM映射

- **观测事实：** vold查询loop状态Permission denied为早期警告；7.330094 DM_DEV_STATUS system明确ENXIO、7.331215找不到system逻辑分区；随后8.115710真实signal6。metadata/cache两条真实mount成功与vold崩溃在同一轮同时存在，不能互相抹去。
- **AOSP13代码机制分析：** 本次outer为真实init准备的是loop0..4直接挂载super区块设备的ext4视图，没有正常first-stage建立的名为system等DM-linear映射。vold初始化查询这些映射的DM status得到ENXIO，按AOSP13 vold行为触发`PLOG(FATAL)`并abort，与随后SIGABRT及reboot_on_failure shutdown一致。
- **边界：** 这是基于AOSP13只读行为与当轮DM/loop日志的机制分析，不发布厂商原文或用户分区信息；它解释vold为何失败，不是新修复已通过。T61s只补by-name符号链接，不可能创建DM-linear映射，也没有改真实分区表/硬件，因此不写成NAND/eMMC硬件致命损坏或mount_all引起全局数据崩溃。

## 八、阶段意义、证据分级与 T61t 仅待验证的方向

| 维度 | 结论 |
|---|---|
| 真实达成 | enforcing真实init第一次完成同步`mount_all --early`并返回911 ms succeeded；metadata与cache实际ext4 rw初挂/check_fs/真实e2fsck/rw重挂/最终__mount0；私有by-name补齐直接解决T61r的20秒md_udc等待。T61q zero修复/T61p自检等基座保留。 |
| 真实未达/失败 | protect1/protect2/nvdata/nvcfg/persist五项因target挂载点missing未成功；vold因无效DM/loop环境SIGABRT，带reboot_on_failure的服务失败触发reboot,vold-failed；无post-fs后续/zygote/SurfaceFlinger/bootanim/UI成功证据，不写完整Android启动/稳定常驻/所有fs_mgr项成功。 |
| 安全与回退 | 用户宽泛bold授权涵盖本次真实rw挂载/写盘；只私有namespace注入命名，不改真实system/vendor/策略/内核。真实metadata/cache/journal/persist等元数据/日志写入已披露，不保证用户数据或全盘无损；最终recovery原厂可操作、boot保留T61s、recovery/vbmeta基线与pstore已读；validator exit1缺HOLD非PASS。 |
| **T61t仅计划/分析中** | 拟给真实init预建私有`/mnt/vendor`挂载点，让剩余五项有机会挂载；同时必须解决vold缺DM映射/兼容问题，优先评估建立真实DM-linear映射或明确标注为诊断注入的fstab兼容隔离。尚未实现/上机，不预写结果；若继续真实挂载/写盘需保持透明风险/授权口径，不能把私有namespace绕道描述成正常Android启动。 |

## 九、脱敏证据快速索引

- `T61S: BYNAME MKDIR … ret=0`×4、`SYMLINK … target=… ret=0`×7、`dirs_ok=4 links_ok=7 expected=7`：私有只读命名补桥全成功，目标mmc节点仍由ueventd建。
- T61Q zero归ueventd、T61n guard、T61p ROOTS ro1/nodev1/nosuid0/noexec0/mounts5、T61l DEVPTY、T61r wait rounds230/enforcing：基座保持；未因补桥关闭安全策略。
- 7.200051 fs action→7.207 superblock→7.214719 EXT4 mmcblk0p13 rw→7.216541 check_fs md_udc→7.222 e2fsck→7.282 clean33/5792、1779/5786→7.291 rw→7.293101 __mount metadata0。
- cache not cleanly shutdown/stateflags0x1/incompat0x46→7.316rw→7.345652 EXT4 mmcblk0p40 recovery complete→check_fs0→unmount→e2fsckPass1..5→7.436计数34/110592、42188/110592→7.444rw→7.446145 __mount cache0。
- protect1 clean26/2048、protect2 clean25/2784、nvdata clean368/16384、nvcfg clean15/8192、persist首次recovering journal计数35/12288；均继续check_fs mount=-1 ENOENT/target(missing)，最终未挂。
- 8.113933 mount_all --early took911ms and succeeded：真实同步完成；succeeded不抹去五项未挂或真实写盘风险。
- vold约7.315 LOOP_GET_STATUS64 Permission denied非直接致命预警；7.330094 DM_DEV_STATUS system ENXIO、7.331215 could not find system；AOSP13只读分析缺正常first-stage DM-linear映射触发PLOG(FATAL)。
- 8.115710 vold pid33 signal6→8.116清组→8.118815 reboot_on_failure shutting down→8.127965 reboot,vold-failed→8.152252 Reboot ending→约8.178/8.182 unmount metadata/cache→10.265566 outer panic Comm iS01/exitcode0。
- 19:42:09.913+08重启/2.3s断开/first recovery80.4s；暂停ADB恢复后recovery uptime457.82/boot9b17…/recovery-vbmeta原基线/pstore空。validator exit1缺HOLD因shutdown链非PASS。T61t仅方向，不预写。

### 9.1 常见误读澄清与证据边界

- `mount_all --early`返回succeeded/911 ms是真事实，但仅metadata/cache实际最终挂载成功；不能简化为七项全挂或全部顺利。
- 五项确实运行了e2fsck并输出计数，但最终仍ENOENT未挂；“检查过真实块设备”与“挂载可用/数据无损”必须分开。
- metadata/cache真实rw挂载、journal recovery与fsck已发生写盘；不能写成本实验完全只读、没有碰真实数据，也不能无证据保证格式化已发生或未发生。
- metadata/cache两条__mount0是真实成功；它们与vold SIGABRT并存，不能把vold失败反推成mount_all失败，也不能用mount_all成功掩盖vold未就绪。
- 本轮结束直接原因是vold失败后的reboot_on_failure shutdown和nested SIGHUP；不是23 s窗口到期直接杀inner，不是mount_all命令崩溃，更不是NAND/eMMC硬件致命损坏结论。
- `Comm:iS01`是SIGHUP终止inner的证据，映射来自nested reboot syscall；outer最终自身exit0/预期panic是诊断收束，不是vold被修好、inner正常退出或整机真实reboot成功。
- 最终recovery原厂正常可操作、boot保留T61s及recovery/vbmeta基线，属于设备回退状态事实；不证明用户数据完整、所有分区一致或全盘无损保证。
- validator exit1缺HOLD源于真实shutdown提前结束，**非PASS**；既不能写成功cleanup全0，也不能只凭缺HOLD否认已实际观察的EXT4/fsck/mount_all成功。
- 本轮是私有inner PID/mount namespace中的真实init/真实分区挂载完成，不是全局PID1接管、不是正常Android first-stage或完整框架就绪。
- 无zygote/SurfaceFlinger/bootanim/UI成功证据；vold崩溃前部分daemon启动或starting不等于它们稳定，更不能写完整Android启动。
- 五项给定计数只按原文保留，不推断未给出总block、完整UUID或全盘健康；报告没有发布任何分区UUID原文。
- vold缺DM-linear映射触发ENXIO/PLOG(FATAL)是AOSP13只读机制分析，不是T61s已修复项；T61s只补私有by-name命名。
- T61t预建`/mnt/vendor`挂载点、评估真实DM映射或诊断注入兼容隔离均尚未实现/上机，只列方向，不预测剩余五项一定挂载、不预测vold一定恢复，也不预写更多写盘结果。

**结论：T61s通过只读私有by-name补桥，让真实enforcing init首次实际完成同步`mount_all --early`并返回911 ms succeeded；metadata/cache真实ext4 rw挂载、check_fs、e2fsck与重挂成功，是早期挂载根因修复的重大实机里程碑。其余五项target缺失未挂，真实临时分区已发生无保留披露的rw/journal/fsck写盘；vold因DM映射环境ENXIO于8.115710 SIGABRT，触发reboot,vold-failed级联并经nested SIGHUP在10.265566 outer自身预期panic收束，非23秒到期或整机真实复位。仍非完整Android启动或稳定运行；T61t仅待验证方向，不预写结果。**
