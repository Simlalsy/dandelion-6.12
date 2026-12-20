# T61v 真机报告 · 私有 userdata by-name 链接使晚期真实 F2FS 被找到并执行 fsck，却在挂载时因缺 security xattr handler 失败；init 仍到 boot 并发起 SurfaceFlinger 等启动请求，最终由 lmkd critical 触发 SIGHUP

**T61v 使真实后期挂载向前多走了一大步，同时暴露了清楚的新内核配置缺口：新增私有 `userdata → mmcblk0p41` 链接后，init 已能到达 post-fs-data/boot 并真实请求拉起 SurfaceFlinger、多个 HAL、GPU、音频与框架原生服务；晚期真实找到 userdata，`fsck.f2fs` 实际多轮运行并写回元数据，两次 F2FS 内核都成功 `Mounted` 到真实 checkpoint，但只要 VFS/SELinux 进行安全 xattr 检查即报 `has no security xattr handler`，最终 `__mount(userdata→/data,f2fs)` 返回 `-1 EOPNOTSUPP`。** `/data` 仍未挂载，空配置 vold 仍不能 prepare user0，大量 `/data` 操作 EROFS/ENOENT；服务 starting 只是真实启动请求，不是 HAL 就绪、SurfaceFlinger 完成初始化、Zygote/bootanim 或 UI 成功。

**两项必须最醒目披露的事实：** ① **T61v 真实修改了 userdata 元数据。** 为让6.12能识别旧4.19 F2FS，真实 `fsck.f2fs` 多轮修复并写回 superblock/checkpoint/quota 等相关元数据，fs_mgr随后还强制修复并写回 checkpoint/nat_bits；这不是只读探针，可能改变加密/恢复相关元数据，配合此前真实ext4写盘，报告明确不作数据完整性或可恢复保证。② **`ro.boot.bootreason=lk_crash` 不能写成内核Oops证据。** 原始console给的是 lmkd作为critical进程提前退出4次→InitFatalReboot signal6→Reboot ending/nested PIDNS重启映射SIGHUP终止inner→outer自身exit0预期panic `Comm:iS01`；不是23 s窗口到期（约25.65 s）、不是整机真实硬件复位，也不是SELinux崩溃。

## 一、T61v 一页结论

| 项目 | T61v 真机结果 | 严格边界 |
|---|---|---|
| 新增了什么 | 源码`61f118f…`仅新增宏`T61_BYNAME_USERDATA`，在T61s私有目录/链接基础上加一条`userdata → /dev/block/mmcblk0p41`；保留T61u过滤、T61t私有目录等路径。不改真实分区表/策略/内核/policy/DM | 只是私有RAM `/dev` by-name命名补桥，不创建/修复真实块设备、不写真实vendor；链接ret0不等于/data挂载成功 |
| 链接是否到位 | `[4.745988] T61V BYNAME SYMLINK ...userdata target=/dev/block/mmcblk0p41 ret=0`；`4.747398 links_ok=8 added=1 expected=8` | T61s七条+新增userdata一条=8；fake与真机均证新增链接到位；这只解决后期查找命名，后续暴露真实F2FS/安全能力缺口 |
| T61u过滤是否保持 | 过滤11972→10509 B、57行保留52丢5logical、bind0、readback match1仍保持；vold读tmpfs覆盖仍Permission denied→空配置继续；boot约23.332仍already running未SIGABRT | 同T61u是私有不可读覆盖/屏蔽诊断层，不是合法可读替换/DM修复；vold存活不证卷功能或prepare成功，本轮仍无法prepare user0 |
| 早期七真实分区是否还成功 | 是。真实enforcing init早期mount_all七真实ext4全部rw/fsck成功；`[7.879472] Command 'mount_all ...--early' ... took661ms and succeeded` | 本轮早期耗时661 ms；七项真实写盘披露继续有效；早期成功不外推late userdata成功 |
| userdata是否真的找到/读到 | 是，后期真实fsck.f2fs和F2FS内核均处理mmcblk0p41，两次Mounted checkpoint `18a466d0`/`18a466d2` | 证块路径命名/真实文件系统引擎走到了挂载步骤；内核F2FS Mounted不等于VFS最终__mount成功，更不等于/data可用 |
| 为什么最终没挂上 | `[8.467194] SELinux: (dev mmcblk0p41, type f2fs) has no security xattr handler`→`__mount(...userdata,target=/data,type=f2fs)=-1: Operation not supported on transport endpoint`；重试同失败EOPNOTSUPP；`[12.257003] --late took4018ms and failed: queue_fs_event() failed: Invalid code:-1` | 配置只读核对：F2FS_FS=y/XATTR=y/POSIX_ACL=y，但CONFIG_F2FS_FS_SECURITY未设置；FS_ENCRYPTION=y而CRYPTO_XTS=m。前者与直接安全xattr错误吻合；后者是后续加密风险，未观察到inlinecrypt/quotas致命先于SELinux，不保证修两项就必成功或足够 |
| 写盘披露 | **真实fsck.f2fs多轮修复并写回真实userdata的superblock/checkpoint/quota相关元数据，fs_mgr强制修复又写回checkpoint/nat_bits；多次真实写盘。** | 用户既有宽泛bold授权涵盖实验，但本报告绝不称纯只读/全盘无损/数据可恢复；可能已改变恢复/加密相关元数据，不作保证 |
| 是否完整Android/UI | **否。** init robustly继续到post-fs-data/boot，真实perform_apex_config/core class_start动作成功且大量服务starting，包括surfaceflinger/gralloc/hwcomposer/audio/GPU等；但无starting zygote/bootanim匹配，无HAL就绪或SF完成初始化/UI证据 | starting/请求只证init实际请求或拉起进程；诸多服务exit/重启，大量/data EROFS/ENOENT，lmkd critical失败最终shutdown，不是稳定完整Android |
| 实际终止 | lmkd pid多次exit0→`[23.422336] critical process 'lmkd' exited 4 times before boot completed`→`[23.427384] InitFatalReboot: signal 6`→Reboot ending/nested SIGHUP使inner退出→outer自身预期panic`[25.651325] ... exitcode0`、`[25.652322] CPU7 UID0 PID1 Comm:iS01 ...#69`，结束25.729330 | 是inner关键服务失败主动发起重启链后SIGHUP+outer自身panic，不是23 s外层窗口到期（约25.65<29.7）、不是vold-failed或整机硬件复位；bootreason为lk_crash不等于内核Oops |
| 下一步边界 | T61w拟启用`F2FS_FS_SECURITY=y`与`CRYPTO_XTS=y`重建内核，尚待独立验证，不预写成功；不保证只修这两项就足够 | 保留真实fsck/元数据写盘风险、label兼容/加密/inlinecrypt/quota/后续服务健康等边界；不写Android已启动/UI已显示 |

## 二、代码、产物、离线验证与真机取证

| 项目 | 证据/说明 |
|---|---|
| 源码/集成 | `61f118fdfb4c689aeee3af90fe381d07fc136433`，已推`origin/bringup/t61-rootfs`并合入`main=1cff52c…`；T61v仅新增`T61_BYNAME_USERDATA`，在T61s私有RAM `/dev` by-name目录树加一条userdata链接到`/dev/block/mmcblk0p41`，T61u过滤等保留 |
| ELF | 62,936 B；SHA-256 `0c41a8c6c85b7c240d59aec43d2864f086be300e3ac16d22c507e3b196989d89` |
| 压缩initramfs | cpio.gz 23,606 B；SHA-256 `7736e2dbd960e90ee2d8feefccd55ae4de09a9baea3fcbb30413e3e038599fd1` |
| boot候选 | 11,360,256 B（5547 blocks，2048 B逻辑块）；SHA-256 `78a4f7c3487dd83201d5eb7f8ea0273a25420ed1d42e1f0534698477c43aba58` |
| 完整回读 | 预测=实际设备boot `534c524d48cd2ef13a270a9147aaee950b67e5fcecfb10df871f0a19205dcfcd`；保留T61v候选，recovery/vbmeta原基线，pstore空 |
| 离线回归 | verify11 PASS；QEMU官方四组+fake PASS；fake实际`T61V SYMLINK` ret0、`links_ok=8 added=1 expected=8`，旧路径与23 s诊断保持。离线只证链接/产物/模拟，不替代真机F2FS/fsck/SELinux证据 |
| 真机时间/uptime | 20:12:01.404+08重启，约2.2 s断开，约80.3 s首次见recovery，最终recovery侧uptime约10.32 s；boot保持`534c…`、pstore空；不把outer原始25.65 s日志与recovery uptime混为同一计数器，也不写完整Android稳定运行或实际硬件复位 |
| 取证摘要 | 私有expdb 20,971,520 B，SHA-256 `22a6fad2588dc6df914c1100e3dd7b192abf45470d9af3703acaa055390eafdc`；console 195,070 B、2084行，SHA-256 `71268870a24aaa553f5365360814dc5070f33f164854b3e1eb9905f3659ce97a` |
| validator | exit1缺`HOLD`，**非PASS**；原始console逐项确认真实fsck/F2FS/security xattr错误/命令status/服务退出/InitFatalReboot/panic；不写HOLD成功或cleanup全0，只发布哈希/大小/脱敏短行，不发布UUID、raw日志、厂商rc/fstab原文或二进制 |
| bootreason限定 | 回读`ro.boot.bootreason=lk_crash`可如实记录，但原始终止是InitFatalReboot后init重启自己、nested SIGHUP终止inner及outer自身exit0预期panic；bootreason字符串不是内核Oops/BUG/WARNING直接证据，不得据此说硬件故障或内核崩溃根因，也不把预期panic隐去 |

## 三、私有 by-name 新增 userdata 链接与前序基座

| 基座 | T61v实际日志/状态 | 作用与边界 |
|---|---|---|
| T61V新增符号链接 | `[4.745988] T61V BYNAME SYMLINK ...userdata target=/dev/block/mmcblk0p41 ret=0`；`4.747398 links_ok=8 added=1 expected=8` | 在私有命名空间把userdata角色名桥到真实块设备编号；这是定位成功的原因之一，不改变实际eMMC内容/分区表，也不代写fstab或挂载 |
| T61t私有vendor目录 | `VENDOR_DIRS ok=6 expected=6`保持；early七个真实ext4 rw/fsck成功 | 前序真实rw/checkpoint/e2fsck写盘继续适用；T61v不把七ext4成功回填为T61s，也不把/data未挂隐去 |
| T61u过滤副本 | 过滤11972→10509 B/57行/留52丢5logical/bind0/readback match1；vold读tmpfs EACCES→空配置继续，约23.332 already running；无vold退出日志 | T61v只证vold仍没SIGABRT且活到boot请求；仍是不可读屏蔽诊断，不证fstab被接受或DM/卷管理成功；vold prepare user0仍失败 |
| SELinux/RO基座 | 仍真实enforcing；五RO等前序不因本轮改回可写真实system/vendor；不改policy/DM | F2FS no security xattr handler是内核F2FS未提供安全xattr处理能力，不是关闭SELinux就能算正确修复；报告不把绕过安全当合法成功 |
| 真实写盘总边界 | T61s/t/u真实ext4临时分区元数据/日志写入；**T61v再对真实userdata执行真实fsck.f2fs修复写回** | 范围更敏感，明确可能影响恢复/加密相关元数据；用户既有授权但绝不保证用户数据完整、可恢复、全盘无损或保留原厂加密状态 |

## 四、真机后期 F2FS：真实找到、真实修复写盘、两次内核 Mounted、两次最终 EOPNOTSUPP

| 阶段 | 脱敏原始证据 | 严格解释 |
|---|---|---|
| 早期成功 | `[7.879472] ... mount_all ... --early took661ms and succeeded`；七个真实分区rw/fsck成功 | T61v早期T61t基座保持；late是另一个真实新战场，不混写 |
| 晚期找userdata | T61v新增私有userdata链接后，真实late mount通过by-name找到并读取mmcblk0p41，真实fsck.f2fs/F2FS内核实际处理 | 相比T61u约20 s后Skipping userdata，本轮命名解析/块访问前进；不代表F2FS挂载最终完成 |
| 真实fsck首轮修复 | `fsck.f2fs`真实多轮：首次`Fix`报告corruption，工具/文件系统从MKFS4.19→FSCK6.12，superblock features `481`含`encrypt`/`verity`/`quota_ino`，更新superblock，最后`No error reported` | 是真实跨版本检查/修复行为，不是synthetic；修复写回superblock等元数据。特征位只作日志事实，不据此声称解密/hash验证/quota运行已全部成功 |
| quota告警 | 仍出现F2FS quota tracking type0 `err=-3`告警 | 应保留为风险/不充分信息；未见inlineencrypt/quota致命明确先于SELinux错误，但不保证修F2FS_FS_SECURITY与CRYPTO_XTS后就无须处理其他问题 |
| 首次内核Mounted | **`[8.466211] F2FS-fs (mmcblk0p41): Mounted with checkpoint version = 18a466d0`** | 内核F2FS驱动真的挂上了指定checkpoint；这不是最终VFS mount returned0，也不证安全xattr/加密全功能 |
| 首次SELinux失败 | **`[8.467194] SELinux: (dev mmcblk0p41, type f2fs) has no security xattr handler`**；`[8.479314] init: [libfs_mgr]__mount(...userdata,target=/data,type=f2fs)=-1: Operation not supported on transport endpoint` | F2FS挂载后SELinux设置/访问security xattr找不到F2FS handler；最终__mount返回-1 EOPNOTSUPP，因此/data未可用 |
| fs_mgr强制修复写回 | fs_mgr随后强制`fsck.f2fs`修复并写回checkpoint/nat_bits，约**3.598 s Done**和statistics计数（报告不复制大段原始统计） | 第二轮真实fsck不是只读；第二次修复写回真实userdata更多元数据，透明披露风险 |
| 第二次仍同失败 | `[12.233854]` F2FS `Mounted with checkpoint version = 18a466d2`；`12.234834` SELinux同`no security xattr handler`；`[12.247963] __mount...=-1 EOPNOTSUPP` | checkpoint版本从18a466d0变18a466d2是真实写回后的新状态；再次内核Mounted仍不能通过security xattr，不写第二次挂载成功/可试重试解决 |
| 最终late命令 | **`[12.257003] Command 'mount_all ...--late' took4018ms and failed: queue_fs_event() failed: Invalid code:-1`** | T61v晚期真实命令failed，不是T61u式跳过仍succeeded；错误归因于F2FS/SELinux挂载失败传播，不写late成功、/data已挂或加密成功 |

### 4.1 配置缺口与后续 T61w 待验证方向

| 配置/问题 | 证据 | 结论边界 |
|---|---|---|
| F2FS security xattr | 只读核对`out/t59.config`：`CONFIG_F2FS_FS=y`、`F2FS_FS_XATTR=y`、`POSIX_ACL=y`，但`CONFIG_F2FS_FS_SECURITY`未设置 | 与真机`SELinux ... has no security xattr handler`直接吻合；F2FS未提供安全xattr handler使最终挂载在安全标签步骤失败 |
| 文件加密能力 | `FS_ENCRYPTION=y`而`CRYPTO_XTS=m`；模块未加载风险 | 即使后续能通过security xattr，加密算法依赖可能是下一道阻断；不能保证修两项就通，也不声称加密已实际初始化成功或已失败为唯一根因 |
| 不声称已修 | T61w拟`F2FS_FS_SECURITY=y`、`CRYPTO_XTS=y`重建内核，尚待离线产物/后续真机独立验证 | 报告不预写T61w编译/上机成功、不写/data最终可用/zygote/UI；inlinecrypt/quota等潜在后续问题保留 |

### 4.2 真实写盘透明披露：为什么不能称只读或保证可恢复

- **确切发生：** T61v真实执行`fsck.f2fs`并修复/写回真实userdata的superblock、checkpoint、quota相关元数据（多轮，可能包括强制修复的checkpoint/nat_bits写回）；checkpoint版本实际变化、两次内核Mounted记录反映真实状态推进。fs_mgr强制修复约3.598 s Done及statistics计数是原始console证据，报告只摘脱敏事实。
- **风险范围：** 可能已改变与恢复、加密相关的元数据；真实userdata不是tmpfs实验副本。用户既有宽泛bold授权涵盖本次实验，但报告不作“未改真实数据”“纯只读”“全盘无损”“用户数据完整/可恢复”“原厂加密状态保持”等保证，也不建议其他设备/有其他重要数据设备照做。
- **隐私：** 不发布任何原始ext4/F2FS UUID、密钥、raw fsck统计全文、厂商rc/fstab原文、raw console、二进制或设备序列；仅大小/哈希/角色和脱敏短行。

## 五、userdata 挂载失败后真实 init 仍推进到 boot：动作成功与启动请求并存

| 证据 | 原始日志/状态 | 严格解释 |
|---|---|---|
| init对/data失败仍继续 | /data最终挂载失败后，真实init仍从post-fs-data推进到boot（robust继续） | 更深阶段与启动请求真实，不证/data已挂或完整性/服务健康 |
| APEX配置动作 | **`[17.954513] perform_apex_config ... took118ms and succeeded`**（post-fs-data） | T61v当轮真实成功动作，与T61u同类证据但本轮原始时间为17.954513；不等于全部APEX/目录/加密功能正常 |
| core类启动 | **`[23.409717] Command 'class_start core' ... took132ms and succeeded`**（boot） | core类init请求动作成功返回；其中服务可有退出/重启，不等于Zygote或系统服务器健康 |
| vold空配置保持 | T61u过滤仍跑，vold读副本EACCES→空配置，T61v约23.332仍already running，无signal退出；但`Failed prepare/data/system/users/0 ENOENT`继续 | 仅证未再SIGABRT、存活到启动请求；无法准备user0证明服务功能不完整，与前序屏蔽定位一致 |

### 5.1 T61v 已确认的真实 init starting/启动请求（只列日志确认，不写全部就绪）

| 类别 | T61v日志确认的starting/请求名称 | 口径 |
|---|---|---|
| 早中期守护/HAL/框架原生 | teei_daemon、system_suspend、keystore2、wmt_loader、launcher、apexd、odsign、derive_sdk、derive_classpath、vendor.audio-hal、vendor.gatekeeper-1-0、vendor.power-hal-aidl、prng_seeder、logd、servicemanagers等已见启动 | 仅真实init请求/部分进程出现；keymaster/tombstoned/lmkd等实际退出重启另列，不能写全部healthy |
| boot阶段核心/HAL/图形/音频/GPU | gnss_service、vendor.gralloc-4-0、vendor.hwcomposer-2-1、vendor.light-default、vendor.thermal-hal-2-0.mtk、vendor.usb-hal-1-0、lbs_hidl_service、gpu-1-0、power-hal-1-2、nvram-hidl-1-1、vendor.vibrator-mediatek、audioserver、credstore、gpu、lmkd、**surfaceflinger（约23.317235只有starting日志）**、fuelgauged、bluetooth-1-0、cas/drm/gatekeeper/hidl_memory等 | gralloc4/HWC/audio/GPU/SurfaceFlinger等出现于真实starting请求是比T61t/T61u更广的进度证据，不是初始化完成/服务可用。surfaceflinger仅starting，pid/初始化结果未证实，不写SF已启动完成 |
| CCCI/无线/其他vendor | ccci_daemons（vendor.ccci_fsd/ccci3_fsd/ccci_mdinit/ccci3_mdinit/vendor.ccci_rpcd）、wfca、nvram_daemon等 | 真实请求/进程拉起与socket等需原始日志核实，不证明modem/WiFi/相机/射频/硬件功能已工作 |
| 未出现/未证实的成功 | 日志无`starting zygote`或`starting bootanim`匹配；zygote只出现在rc parse导入，不证ForkZygote/服务成功；无SurfaceFlinger初始化完成、开机动画或UI显示证据 | 不把rc导入、可执行文件存在、服务名starting写成Android已启动；不将T62/T63离线结果写成上机成功 |

### 5.2 同一轮真实失败/不健康，不能省略

| 失败/不充分证据 | 原始脱敏摘要 | 解释 |
|---|---|---|
| /data与vold prepare | 大量`/data`目录mkdir/chmod/copy失败EROFS/ENOENT；vold空配置`Failed prepare/data/system/users/0 ENOENT` | F2FS最终挂载失败直接使数据区不可用，APEX/core动作成功无法消除这些错误；不写post-fs-data全成功/用户可用 |
| lmkd critical多次退出 | pid多次exit status0；`[23.422336] init: critical process 'lmkd' exited 4 times before boot completed` | exit0不是健康；critical阈值触发后续重启链，是实际终止起点 |
| keymaster等 | keymaster多轮exit status1/重启 | 启动请求不证HAL健康/密钥功能 |
| tombstoned/fsverity/其它 | tombstoned exit1；fsverity_init status255；chattr/data/media exit1及vendor KMI等前序失败 | 保留真实失败，不写服务全绿、不写加密/验证/KeyMint正常或稳定常驻 |

## 六、实际终止链与 `lk_crash` 的正确解释

| 步骤 | T61v证据 | 解释 |
|---|---|---|
| 关键进程阈值 | **`[23.422336] init: critical process 'lmkd' exited 4 times before boot completed`** | lmkd在boot completed前反复早退达到critical次数；不是因为/data成功/系统稳定；exit status0不等于正常常驻 |
| init发起致命重启 | **`[23.427384] InitFatalReboot: signal 6`**；随后栈含InitFatalReboot/InitAborter/Service::Reap等；Reboot ending jumping kernel | 真实init因关键服务失败发起重启；这是inner主动shutdown链，不是硬件看门狗或随机硬件崩溃 |
| nested映射SIGHUP | nested PIDNS reboot映射使inner收到SIGHUP(signal1)终止；outer自身之后exit0 | signal6在inner InitFatalReboot路径，不等于vold SIGABRT，也不等于内核Oops；outer自身预期panic是诊断收束机制 |
| outer自身panic | **`[25.651325] Kernel panic ... Attempted to kill init! exitcode=0x00000000`**；**`[25.652322] CPU7 UID0 PID1 Comm:iS01 ... #69`**；console结束约**25.729330** | outer自身exit0触发预期panic；Comm:iS01为SIGHUP编码，非SELinux崩溃或硬件致命故障。约25.65 s小于29.7 s级23 s outer窗口，不是窗口到期先杀；与T61t/u不同，本轮因果起点是lmkd critical失败 |
| bootreason `lk_crash` | 最终只读回读`ro.boot.bootreason=lk_crash` | 只记录LK提供字符串，不能据此称内核Oops/BUG/WARNING；console起始/panic通信与bootreason是不同来源，报告不推断硬件真实复位或重启次数稳定 |
| 设备结束状态 | boot保留T61v `534c…`，recovery/vbmeta原基线，pstore空，最终recovery侧uptime约10.32 s | 不写已完整启动、inner正常退出、稳定运行、自动回滚/恢复或硬件损坏；保留诊断boot与后续受控实验授权边界 |

## 七、脱敏证据索引与最终定性

- T61v代码`61f118f…`仅加`userdata → /dev/block/mmcblk0p41`私有链接；硬件`[4.745988] T61V BYNAME SYMLINK ...ret=0`、`links_ok=8 added=1 expected=8`；ELF62,936 B SHA`0c41a8c6…96989d89`、gzip23,606 B SHA`7736e2db…38599fd1`、boot11,360,256 B/5547blocks SHA`78a4f7c3…43aba58`，实际回读`534c524d…205dcfcd`；verify11/QEMU4+fake PASS。
- T61u过滤仍11972→10509 B/57行/留52丢5/bind0/match1；vold读覆盖tmpfs仍Permission denied→空配置继续，未SIGABRT且约23.332 running；是屏蔽诊断，不是合法替换/DM修复，不证卷管理；prepare user0仍失败。
- 早期七真实ext4全部rw/fsck成功，`--early took661ms and succeeded`；REAL LATE真实找到userdata并fsck.f2fs，Mounted checkpoint18a466d0→no security xattr handler→__mount -1 Operation not supported on transport endpoint→fs_mgr强制修复写回checkpoint/nat_bits约3.598 s Done→Mounted18a466d2→同失败EOPNOTSUPP→`--late took4018ms and failed: queue_fs_event() failed: Invalid code:-1`。
- **F2FS_FS_SECURITY未设置与no security xattr handler直接相关；FS_ENCRYPTION=y而CRYPTO_XTS=m是加密依赖风险；quota type0 err=-3告警保留。T61w拟启用两项重建仅计划待验证，不保证足够/不预写成功。**
- **真实fsck.f2fs多轮修复/写回userdata元数据已透明披露，可能改变恢复/加密相关元数据；用户既有授权但不保证数据完整性/可恢复/全盘无损，非只读，不发布UUID/raw。**
- init robust到post-fs-data/boot：perform_apex_config118 ms succeeded、class_start core132 ms succeeded；真实starting包含surfaceflinger/gralloc4/HWC/audio/GPU/HALs/CCCI/wfca等，但仅启动请求/进程拉起，无HAL全就绪/SF初始化完成/Zygote成功/bootanim/UI证据。
- lmkd critical exited4次→InitFatalReboot signal6→SIGHUP终止inner→outer自身预期panic25.651325/25.652322 Comm:iS01#69/end25.729330；不是23 s窗口到期、vold-failed、硬件故障或SELinux崩溃；`lk_crash`不是内核Oops证据。20:12:01.404+08重启/断开2.2s/80.3s recovery/最终uptime约10.32s,pstore空,validator exit1缺HOLD非PASS；expdb SHA`22a6fad2…390eafdc`、console195,070 B/2084行 SHA`71268870…f3659ce97a`。

**结论：T61v的私有userdata链接真实有效，晚期首次实际驱动真实userdata的fsck.f2fs与F2FS内核挂载，但最终因F2FS缺少SELinux security xattr handler返回EOPNOTSUPP，/data仍未挂；真实fsck多轮写回元数据已透明披露且不作无损/可恢复保证。init在不完整/data环境下仍推进到boot并真实请求surfaceflinger等更多服务，但这只是启动请求，关键服务退出和大量EROFS并存；lmkd critical exited4次触发InitFatalReboot/SIGHUP，outer自身预期panic Comm:iS01约25.651325收束，不是23 s窗口到期、硬件Oops或完整Android/UI/稳定成功。T61w仅待验证方向，不预写结果。**
