# T61t 真机报告 · 私有 `/mnt/vendor` 挂载点就绪后七个真实 ext4 分区全部完成 rw 挂载与 fsck；vold 仍 SIGABRT 触发 `reboot,vold-failed`

**T61t 是受控早期挂载的又一重要实机进展：探针仅在私有 RAM `/mnt/vendor` 预建目录后，真实 enforcing Android init 的 `mount_all --early` 实际返回 `447ms and succeeded`，七个真实 eMMC ext4 分区全部完成真实读写挂载、卸载、e2fsck 与重挂，最终 `__mount(...)=0: Success`。** 这些是当前真实临时分区，不是只读探针或假返回；全部七项最终挂载成功是 **T61t** 成果，早先 **T61s 仅 metadata/cache 两项挂载成功**，不能回填为T61s已全挂。

**但仍不是完整 Android 启动、稳定运行或 vold 修复。** T61t只预建私有目录，未改fstab、policy、DM或vold。七个真实分区挂载后，vold约7.26仍有loop/getattr/DM status ENXIO环境问题，**7.676333 vold pid34收到signal6**，触发`reboot_on_failure`、`reboot,vold-failed`、嵌套shutdown/SIGHUP；EXT4随后卸载七个已挂分区，outer自身约9.852139预期panic `Comm:iS01`。结束不是23 s窗口到期、不是mount_all崩溃或整机真实硬件重启。真实临时数据分区已全面发生rw挂载/卸载/fsck元数据与日志写入，报告透明披露，不保证用户数据完整性或全盘无损。

## 一、T61t 一页结果与不可越界结论

| 项目 | T61t真机结果 | 严格边界 |
|---|---|---|
| 本轮新增什么 | 仅私有RAM `/mnt/vendor`及五个子目录预建：protect_f、protect_s、nvdata、nvcfg、persist；mode0755/0771，实际全部ret0/chmod0 | 只私有namespace目录补齐；不改真实fstab/policy/DM/vold、不改真实system/vendor、不关闭enforcing；不是vold修复或完整Android启动 |
| 目录是否真的到位 | `[4.775132] T61T: VENDOR_DIRS ok=6 expected=6`；fake及真机记录VENDOR_MKDIR及ret0/chmod0 | 实际硬件artifact标记是`VENDOR_MKDIR/VENDOR_DIRS`，不是后来误命名的`MNTDIR`；T61S by-name目录/链接仍成功 |
| 挂载是否全部成功 | **七个真实ext4分区全部rw挂载/check_fs/真实e2fsck/重挂/最终__mount0成功**：metadata、cache、protect_f、protect_s、nvdata、nvcfg、persist | 这是T61t实机结果，T61s仅metadata/cache；mount_all succeeded与七项实际成功相互印证，不再有T61s五项target missing |
| 耗时/同步等待 | 7.225005 fs action→7.674519 `mount_all /vendor/etc/fstab.mt6765 --early` took447 ms and succeeded | T61r约20秒md_udc等待已由T61s私有by-name链接解决，T61t继续完成其余挂载；447 ms为本轮真实命令日志，不是性能保证 |
| 是否发生真实写盘 | **是，范围扩至全部七分区。** T61t再次对七个真实eMMC ext4执行真实rw挂载、卸载、e2fsck与读写重挂；fsck输出clean及当前计数 | T61s已经写metadata/cache/persist日志；T61t全部七项真实元数据/日志写入透明披露。用户宽泛bold授权涵盖实验，不声称全盘无损或数据完整性证明，不发布UUID原文 |
| vold是否恢复 | **否。** T61t未修vold/DM；约7.26 loop警告/getattr拒绝、DM status ENXIO持续，7.676333 pid34 signal6仍在 | 七分区成功挂载不使vold自动就绪；vold SIGABRT是随后真实服务失败与结束原因，不是mount_all失败、不是23 s到期或硬件致命损坏 |
| 如何结束 | vold SIGABRT→7.677清组→7.679647 reboot_on_failure shutdown→7.694942 `reboot,vold-failed`→7.719877 Reboot ending→7.739..7.752 EXT4卸载七分区→outer自身约9.852139预期panic `Comm:iS01` | nested PIDNS reboot映射SIGHUP终止inner；outer自身exit后预期panic，不是实际硬件复位。validator exit1缺HOLD因真实shutdown非PASS；不是完整启动/zygote/UI/稳定运行 |
| 下一步T61u | 仅后续方向：fstab过滤/兼容隔离等尝试尚未验证，不预写成功；label兼容等边界须保留 | 本报告只发布T61t已读原始日志证实的事实，T61t全部七分区mount成功不推出框架启动/长期稳定 |

## 二、代码来源、可复现性溯源与离线产物

| 项目 | 证据/说明 |
|---|---|
| 公开可复现修复提交 | `c7698de0d2bec7659ccb7bb85daa07390ab596bb`，`fix(t61t): restore hardware-tested vendor-only directory variant`，仅`scripts/user-storage-init.c` +5/-6行，恢复硬件测试的vendor-only目录变体 |
| 初提交溯源 | 初commit`47b4d54…`（+42行）命名/变体选择有误，按其重建与原测试ELF不等；不重写远端历史，保留并透明记录错误，再由`c7698de…`修复为可复现硬件实际测试变体。报告不把初提交误命名产物冒充最终实机产物 |
| 实机使用测试变体 | 真机使用宏`T61_VENDOR_MNT_DIRS`的测试变体；实际artifact标记为`T61T: VENDOR_MKDIR … ret=0`与`T61T: VENDOR_DIRS ok=6 expected=6`，chmod成功；不是后来误命名的`MNTDIR`。伪串口回归与真机console均按实际标记核对 |
| 目录范围 | 仅私有RAM `/mnt/vendor`及五个子目录`protect_f`、`protect_s`、`nvdata`、`nvcfg`、`persist`；父目录mode493（八进制0755）、子目录mode505（八进制0771），实际mkdir/chmod返回0。只补私有挂载点，不改fstab/policy/DM/vold、不改真实system/vendor/内核、不关enforcing |
| 保留基座 | T61s私有by-name四目录七链接仍ret0；T61q zero归ueventd；T61n RO printk guard；T61p五真实只读根去nosuid仍保持RO/NODEV/NOATIME；DEVPTY、SELinuxFS策略/enforcing、T61r 23 s窗口及外层回收保留。T61t结束由真实vold失败shutdown，不是23 s到期 |
| 最终重建ELF | 58,696 B；SHA-256 `3f5ce17fed71c5613dd787c46cd653926114bc21b2b829c8b8c5abc436313a9d` |
| 最终cpio.gz | 21,801 B；SHA-256 `065e872f595c0c239e0051fdd86cad727e8374dec888b8465d1caf9a8cb375f2` |
| boot候选 | 11,358,208 B（5546 blocks）；SHA-256 `ee348796ba7d872573690a2b90ab5ab23d99319813857910e4bd95bbf71b21e8` |
| 通用/QEMU验证 | generic boot verifier 11 PASS；QEMU官方clean/metadata/ext4/device四组PASS；fake串口实际逐项VENDOR_MKDIR `/mnt/vendor` mode493 ret0/chmod0、五个子目录mode505 ret0/chmod0、`ok=6 expected=6`；保留T61S dirs_ok4 links_ok7、T61Q、T61N、23 s清理及Comm iS09回归。离线只证明产物/模拟，不替代真机原始EXT4/e2fsck日志 |
| 真机完整回读 | boot预测=实际 `dcbd3edb2d2d2fa7cb1fa8f923a34856f98620f45b32df94b0c0f7cefebc683c`；实机boot已回读该摘要，device/root/code提交按T61t后状态记录。最终保留T61t boot，不改真实验证策略或回滚语义 |

## 三、真机运行、目录到位与取证完整性

| 项目 | 真机证据 | 解释 |
|---|---|---|
| 启动与恢复 | 19:59:52.655+08启动，约2.6 s断开，首次约78.6 s见recovery；最终uptime约7.19 s、ro.bootmode recovery、ro.bootreason reboot_longkey、pstore空 | T61t boot保留；recovery原厂可用、recovery/vbmeta原基线；不声称完整Android稳定启动或硬件重启 |
| 日志摘要 | 私有expdb快照20,971,520 B，SHA-256 `90478aea1948e5caef85f3dc62caef08aa2b3264e3478af7bee228bf3958ae11`；新console 110,627 B、1301行，SHA-256 `eb3b9f755e444a6070cff7dfd10c1618d5616e8eb0bc67adef5ecac2db13335a` | 仅发布大小、哈希、脱敏短字段；不发布UUID原文、raw日志、厂商rc/fstab原文或二进制 |
| validator | 通用validator exit1缺`HOLD`（真实shutdown链提前结束），**非PASS** | 不写cleanup全0/成功HOLD；原始console逐项EXT4/e2fsck/mount、vold signal/audit/panic是直接实据，外层自身panic不是inner正常退出 |
| 私有Vendor目录 | `[4.775132] T61T: VENDOR_DIRS ok=6 expected=6`；实际VENDOR_MKDIR/VENDOR_DIRS日志逐项ret0/chmod0 | 六个目录真实在私有RAM `/mnt/vendor`树到位，先前T61s缺失的protect_f/protect_s/nvdata/nvcfg/persist target已有；不改真实分区表或策略 |
| by-name补桥保持 | `T61S dirs_ok=4 links_ok=7`仍ret0，七条映射继续让真实fs_mgr定位md_udc/cache等块设备 | T61s修复没有回退；T61t只新增私有目录，不替换块设备目标、不假造文件系统 |
| 其他基座 | T61Q zero归ueventd、T61N guard、五RO根/enforcing等日志保持 | 挂载成功不是关闭SELinux或写真实system换来的；仍私有inner PIDNS/受控诊断，不是全局PID1 handoff |

## 四、七个真实 eMMC ext4 分区逐项成功证据（全部为 T61t 当轮新日志）

| by-name/块设备（脱敏编号） | 最终target | check_fs与真实e2fsck/读写重挂证据 | 最终挂载成功时间/日志 |
|---|---|---|---|
| `md_udc→mmcblk0p13` | `/metadata` | **7.237292** EXT4 rw ordered；**7.239269** check_fs=0→卸载；**7.291038** e2fsck1.46.2；**7.298129** `md_udc: clean, 33/5792 files, 1779/5786 blocks`；**7.308250** rw journalled重挂 | **7.310149** `__mount(...md_udc,/metadata)=0: Success` |
| `cache→mmcblk0p40` | `/cache` | **7.317799** rw ordered/check_fs=0→卸载；e2fsck **7.364031** clean `34/110592 files, 42017/110592 blocks`；**7.374938** rw重挂 | **7.376794** `__mount(...cache,/cache)=0 Success` |
| `protect1→mmcblk0p15` | `/mnt/vendor/protect_f` | **7.387814** check_fs=0；**7.428077** e2fsck clean `26/2048 files, 1124/2048 blocks`；**7.433930** rw重挂 | **7.436313** `__mount(...protect_f)=0 Success` |
| `protect2→mmcblk0p16` | `/mnt/vendor/protect_s` | **7.447717** check_fs=0；**7.496509** e2fsck clean `25/2784 files, 1145/2782 blocks`；**7.501932** rw重挂 | **7.504879** `__mount(...protect_s)=0 Success` |
| `nvdata→mmcblk0p12` | `/mnt/vendor/nvdata` | **7.517755** check_fs=0；**7.553533** e2fsck clean `368/16384 files, 3518/16384 blocks`；**7.560578** rw重挂 | **7.562485** `__mount(...nvdata)=0 Success` |
| `nvcfg→mmcblk0p11` | `/mnt/vendor/nvcfg` | **7.572182** check_fs=0；**7.609384** e2fsck clean `15/8192 files, 1297/8192 blocks`；**7.614361** rw重挂 | **7.616591** `__mount(...nvcfg)=0 Success` |
| `persist→mmcblk0p18` | `/mnt/vendor/persist` | **7.626487** check_fs=0；**7.664141** e2fsck clean `35/12288 files, 1464/12288 blocks`；**7.669362** rw重挂 | **7.671633** `__mount(...persist)=0 Success` |

- **真实工具链：** e2fsck为真实运行的工具，报告保留版本`1.46.2`、clean状态、当轮inode/block计数与成功目标；只写脱敏分区编号/角色名，不发布任何原始ext4 UUID或完整raw日志。
- **时间顺序完整：** 约**7.225005** `processing action (fs) from /vendor/etc/init/hw/init.mt6765.rc:98`；七项按metadata、cache、protect_f、protect_s、nvdata、nvcfg、persist顺序逐一check_fs/真实e2fsck/rw重挂/最终`__mount0`，最后**7.674519** `init: Command 'mount_all /vendor/etc/fstab.mt6765 --early' action=fs (/vendor/etc/init/hw/init.mt6765.rc:101) took 447ms and succeeded`。
- **全部成功而非部分：** 七个最终__mount0 Success均为真实T61t新一轮日志；cache计数42017与T61s先前42188不同，反映真实文件系统状态随journal/fsck运行变化，不把旧计数回填；persist本轮已显示clean及计数，不再只停在先前recovering journal。
- **T61s对比要准确：** T61s仅metadata/cache最终挂载成功，其余五项当时target missing而未挂；T61t私有目录补齐后七项全挂。T61s的by-name链接贡献保留，但最终七项全成功的里程碑是T61t，不是T61s或早期probe回填。

## 五、透明披露：真实数据分区 rw/挂载/卸载/e2fsck 写盘与无损边界

| 事实 | T61t证据 | 必须保留的说明 |
|---|---|---|
| 七项均真实rw | 每项有真实EXT4 rw/check_fs/真实e2fsck/重挂/最终__mount0 Success | 非只读挂载、非tmpfs复制、非假成功；七项均为当前真实eMMC ext4临时实验分区 |
| 真实日志/元数据变更 | T61s已真实写metadata/cache/persist日志；T61t再次对全部七分区执行真实rw挂载、卸载、e2fsck、读写重挂 | fsck可能调整元数据、journal重放与挂载日志真实发生；报告不称“纯只读”“零写盘”或“没动真实数据” |
| 数据完整性 | 用户此前宽泛bold授权覆盖本次真实挂载/检查；最终保留T61t boot、recovery原厂可操作、pstore空 | 不保证用户数据完整性、不保证全盘无损、不保证fsck clean等于所有用户数据可恢复；不做超出实据的安全承诺 |
| 隐私脱敏 | 报告只保留设备角色/主要mmc编号、文件系统类型/计数、时间和脱敏短字段 | 绝不发布原始ext4 UUID、设备序列、完整厂商rc/fstab原文、raw日志或二进制 |
| 与vold共存 | metadata/cache/其他五真实挂载成功与vold signal6同时成立 | 挂载成功不消除vold环境问题；vold失败也不反推mount_all失败或真实分区损坏 |

## 六、vold在七分区挂载成功后仍 SIGABRT：重启级联与精确结束

| 时间/对象 | T61t原始脱敏证据 | 解释 |
|---|---|---|
| 约7.26起 | vold pid34 loop警告、getattr拒绝、`DM_DEV_STATUS` system ENXIO等持续（完整T61t console可查） | T61t只预建目录、不改vold/DM；这些环境问题在七个真实挂载进行/成功同时仍存在，不是target missing旧问题 |
| **7.676333** | `init: Service 'vold' (pid 34) received signal 6` | SIGABRT真实杀死vold；不是23 s诊断窗口超时，更不是mount_all崩溃 |
| 7.677 | init杀vold进程组成功 | vold服务失败被回收；不写vold就绪、全部cleanup成功或SIGABRT已修 |
| **7.679647** | `Service with 'reboot_on_failure' option failed, shutting down system.` | vold服务带reboot_on_failure，失败被真实init升级为系统shutdown；与T61n boringssl链同构但本次触发者vold |
| **7.694942** | `Got shutdown_command 'reboot,vold-failed'` | shutdown原因明确vold-failed，不是挂载失败/窗口到期/看门狗/硬件panic先发 |
| 7.698914 | `Reboot start, reason: reboot,vold-failed` | inner真实init进入reboot处理，nested PIDNS映射SIGHUP而非实际复位硬件 |
| **7.719877** | `Reboot ending, jumping to kernel` | nested init shutdown收束；不等于完整Android已启动或整机真实reboot成功 |
| 约7.739..7.752 | EXT4卸载七个已挂真实分区 | 七个成功挂载的ext4在shutdown中走真实卸载；不再使用或声明仍挂载/数据完整保证 |
| inner结束后 | outer诊断回收/自身退出；约**9.852139** `Kernel panic … Attempted to kill init exitcode0`，约**9.853153** CPU记录`Comm:iS01 Not tainted … #69`；总console到约9.889166 | `iS01`=SIGHUP(signal1)终止inner，与nested reboot映射吻合；outer自身exit0后预期panic是诊断收束，不是vold正常、inner正常退出或硬件损坏 |

### 6.1 vold SIGABRT的AOSP13机制分析与严格边界

- **直接观测：** 七个真实ext4挂载全部成功、mount_all --early返回447 ms succeeded后，vold pid34仍signal6；随后reboot,vold-failed、EXT4卸载七项、outer panic iS01。不是23 s窗口到期（远未到），不是mount_all崩溃，不是整机真实硬件复位。
- **只读代码分析：** outer以loop0..4直接提供super的ext4视图，未建立正常first-stage的DM-linear映射；vold `process_config`查询缺名为system等映射，DM status ENXIO触发`PLOG(FATAL)`并abort，与signal6/reboot_on_failure吻合。这是机制分析，不是T61t已修复或硬件致命损坏结论。
- **修复范围：** T61t仅预建私有目录，未改fstab、policy、DM、vold，不能创建DM-linear映射或替代vold正常first-stage环境；所以T61t里程碑是七个真实ext4挂载全成功，不是vold恢复、post-fs/zygote/SF/bootanim/UI成功或稳定常驻。

## 七、T61u 仅待验证方向与本报告最终定性

| 维度 | 报告结论 |
|---|---|
| T61t已实证 | 私有`/mnt/vendor`六目录到位；T61s by-name四目录七链接保持；真实enforcing init `mount_all --early`447 ms succeeded；七个真实eMMC ext4分区全部真实rw挂载/check_fs/真实e2fsck clean/重挂/最终__mount0成功。较T61s仅metadata/cache两项是进一步实机进展。 |
| T61t未实证/不能外推 | vold仍SIGABRT并引发reboot,vold-failed/shutdown/outer iS01预期panic；不是完整Android启动、zygote/SF/bootanim/UI成功、稳定常驻、vold修复、所有数据无损或全盘安全保证。私有目录补齐是受控诊断手段，不是真实策略/分区表正常化的证明。 |
| 写盘透明边界 | 七个真实临时数据分区均已实际rw挂载/卸载/fsck，元数据/日志写入真实发生；T61s旧写盘不回退，T61t新增全部七项真实运行经历。不发布UUID原文，不作用户数据完整性或全盘无损保证；授权为用户既有宽泛bold实验授权。 |
| T61u仅方向 | fstab过滤/兼容隔离等后续方案尚未验证，不能预写能解决vold、能进入post-fs/zygote/UI或稳定；label兼容、DM映射、vold process_config等环境边界需后续独立真机证据。task21不预写T61u结果，不把实验目标写成已实现。 |

## 八、脱敏读数索引与常见误读澄清

- 可复现：`c7698de…`修复初`47b4d54…`误命名，不重写远端历史；硬件实际artifact标记`T61T: VENDOR_MKDIR`/`T61T: VENDOR_DIRS ok=6 expected=6`，不是误命名MNTDIR。
- 目录：父`/mnt/vendor`、子protect_f/protect_s/nvdata/nvcfg/persist，mode0755/0771实际ret0/chmod0；只私有RAM，不改fstab/policy/DM/vold。
- 真机boot摘要`dcbd3edb…febc683c`，启动19:59:52.655+08，断开约2.6 s，首次约78.6 s recovery，uptime约7.19 s，pstore空，exit1缺HOLD非PASS。
- 运行链：[4.775132]目录全部到位；7.225005 fs action；7.237292 metadata rw；7.298129 e2fsck clean；7.310149 metadata最终Success。
- cache 7.317799 rw/check_fs0；7.364031 clean `34/110592 files,42017/110592 blocks`；7.376794最终Success。
- protect_f 7.387814 check0；7.428077 clean `26/2048 files,1124/2048 blocks`；7.436313最终Success。
- protect_s 7.447717 check0；7.496509 clean `25/2784 files,1145/2782 blocks`；7.504879最终Success。
- nvdata 7.517755 check0；7.553533 clean `368/16384 files,3518/16384 blocks`；7.562485最终Success。
- nvcfg 7.572182 check0；7.609384 clean `15/8192 files,1297/8192 blocks`；7.616591最终Success。
- persist 7.626487 check0；7.664141 clean `35/12288 files,1464/12288 blocks`；7.671633最终Success。
- 7.674519 mount_all --early took447 ms and succeeded：七项全部最终成功不是仅T61s两项，不发布UUID。
- 7.676333 vold pid34 signal6→7.677清组→7.679647 shutdown→7.694942 reboot,vold-failed→7.719877 Reboot ending→7.739..7.752七EXT4卸载→9.852139 outer panic/9.853153 Comm iS01/9.889166日志结束。
- 不是23 s到期，不是mount_all崩溃，不是整机真实重启/硬件致命损坏；SIGABRT根因是缺正常first-stage DM映射的AOSP13分析，未修复。
- 七个真实临时分区均已rw/fsck/写盘，透明披露、不保证数据完整性或全盘无损；仍受控诊断，无完整Android/zygote/UI/稳定证据，T61u仅待验证方向不预写。

**结论：T61t仅补私有`/mnt/vendor`目录，便让真实enforcing init的早期挂载从T61s仅metadata/cache成功推进到七个真实eMMC ext4分区全部rw挂载、真实e2fsck clean、重挂与最终__mount0成功，`mount_all --early`447 ms succeeded；是重大实机早期挂载进展。但全部七项都已真实写盘/日志处理，报告透明披露且不保证全盘无损；vold仍因缺正常DM映射于7.676333 SIGABRT，触发reboot,vold-failed、卸载七分区并经outer自身预期panic iS01于9.852139收束，非23 s超时/非mount_all崩溃/非硬件复位。仍不是完整Android启动或稳定运行，T61u仅待验证方向，不预写结果。**
