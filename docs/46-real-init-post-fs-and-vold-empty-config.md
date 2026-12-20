# T61u 真机报告 · 私有过滤 fstab 只是不可读的屏蔽诊断层：真实 init 走得更深并拉起大量服务，但 vold 读到空配置不等于 DM 修复，/data 仍未挂载

**T61u 是一次取得大量真实后续执行证据的诊断阶段：私有 fstab 文本过滤与回读自检成功，真实 enforcing init 完成七个真实分区的早期挂载后首次到达 post-fs、late-fs、post-fs-data、boot 阶段，并真实请求/拉起 surfaceflinger、多个 HAL 与核心服务。** 但必须把关键限定放在最前：**vold 没有实际读到过滤副本。** 覆盖源文件位于私有 tmpfs 而缺少 `vendor_configs_file` 标签，vold 的 `ReadFstabFromFile('/vendor/etc/fstab.mt6765')` 被 Permission denied；它记录读配置失败后继续，以空配置启动，因而没有像 T61t 那样因 logical/DM 配置触发 abort。这是**私有不可读 fstab 覆盖/屏蔽诊断层**，不是合法可读替换、不是 fstab 内容被 vold 接受、更不是真实 DM-linear/逻辑分区打通或 vold 全面恢复。

**T61u 仍非完整 Android 启动、稳定常驻或 UI 成功。** 后期 `mount_all --late` 等待缺失 `userdata` 约20秒后跳过，`/data` 实际未挂载，post-fs-data 大量 `/data` 写/建目录/复制报 EROFS/ENOENT；lmkd多次退出，最终 boot 阶段记录关键进程退出4次触发 InitFatalReboot/SIGHUP 链，modprobe KMI、fsverity_init、vendor.keymaster、tombstoned等也有真实失败/重启。约29.694444 outer自身预期panic `Comm:iK0d` 是23秒窗口下外层诊断收束，不是inner正常完成、vold-failed或稳定运行。surfaceflinger出现于真实init启动请求列表不等于初始化完成；无Zygote成功启动、SurfaceFlinger初始化完成、bootanim或UI证据。

## 一、T61u 一页结论与最关键的诚实限定

| 项目 | T61u 真机结果 | 严格边界 |
|---|---|---|
| 过滤实现是否跑成 | 真机 `FSTAB_FILTER in_bytes=11972 out_bytes=10509 lines=57 kept=52 dropped_logical=5 bind=0`；`FSTAB_VERIFY readback_bytes=10509 expected_bytes=10509 match=1` | 仅说明私有副本被正确生成、bind挂载、回读等于输出；不证明SELinux允许vold读它，更不证明vold采用其内容 |
| vold实际读到过滤后的fstab了吗 | **没有。** 约7.349208 `[libfs_mgr]ReadFstabFromFile(): failed to read file:'/vendor/etc/fstab.mt6765': Permission denied`；7.350697 `Failed to open default fstab: Permission denied`；7.352504 `Error reading configuration... continuing anyways: Permission denied` | 私有tmpfs inode无`vendor_configs_file`标签，vold实际读配置被拒；继续空配置绕过logical DM FATAL是屏蔽/绕过诊断，不是合法可读替换或真实DM/logical修复 |
| vold是否又SIGABRT | **没有观察到。** pid152先有backing mmcblk0p38 getattr审计拒/loop warnings如T61t非致命；本轮没有`Service 'vold' exited/received signal`；约8.159 `vdc: Waited 0ms for vold`，约23.332 boot阶段`service 'vold' requested start, but it is already running (flags:2052)` | vold至少存活到boot请求，不等于卷管理/加密/挂载全功能或永久稳定；不能回填成T61t的vold-failed已修复 |
| init走到哪里 | 7.148346 processing fs；早期七真实分区全部rw/fsck成功，early mount_all took581ms succeeded7.732571；首次到post-fs7.781232、late-fs8.002425、post-fs-data28.217049、boot约23.x（原始时间标记，不强行统一跨域时钟） | 真正比T61t更深执行；不等于post-fs/late-fs/post-fs-data所有动作成功，更不等于zygote/UI成功 |
| 哪些额外动作成功 | vdc markBootAttempt pid45 status0 .049s7.836628；prepareCheckpoint pid85 status0 .044s28.270640；tzdatacheck pid97 status0 18.445876；perform_apex_config post-fs-data took118ms succeeded17.954513；class_start core boot took132ms succeeded23.409717；大量服务真实starting/started | 成功命令/阶段动作真实，但期间大量/data EROFS与关键服务退出并存；tzdatacheck成功不证整个/data健康 |
| 晚期真正阻断 | mount_all --late等待userdata约20秒，28.169182 Skipping by-name userdata，28.171924 --late took20063ms and succeeded；/data仍未挂，大量post-fs-data EROFS/ENOENT，vold报prepare/data失败 | 与T61r早期md_udc等待同类但发生在更晚userdata；“late命令最终返回succeeded”不代表userdata/data已挂或所有晚期动作成功 |
| 是否完整Android/稳定 | **否。** Zygote成功启动/SF完成初始化/bootanim/UI均未证实；lmkd多次退出且critical exited 4次触发InitFatalReboot，其他KMI/fsverity/keymaster/tombstoned失败仍存在 | 真实服务启动请求/进程拉起不等于每个服务健康常驻；outer自身panic约29.694444，不是已证稳定启动或硬件重启 |

## 二、代码范围、产物与过滤实现

| 项目 | 证据/说明 |
|---|---|
| 实现提交与集成 | `7e10dbb8606678fdeb9b7dd9ebdd3d50b02c16e9`，已在`origin/bringup/t61-rootfs`并合入`main=1cff52cc…`（该main含T61t/u/v代码）；T61u基于T61t可复现`c7698de…`，新增宏`T61_FSTAB_FILTER_LOGICAL` |
| 输入/输出范围 | 子进程已chroot、私有`/mnt` tmpfs与6目录建好后、exec真实init前，只读打开真实`/vendor/etc/fstab.mt6765`，仅过滤独立token `logical`行；向私有`/mnt/.t61u_fstab`写入过滤结果并fsync，再bind覆盖相同fstab路径仅当前namespace，回读核验；不写真实vendor、不嵌成品源码、不改内核/policy/DM/vold |
| 真机过滤结果 | `[4.707186] T61U: FSTAB_FILTER in_bytes=11972 out_bytes=10509 lines=57 kept=52 dropped_logical=5 bind=0`；`[4.708494] FSTAB_VERIFY readback_bytes=10509 expected_bytes=10509 match=1`。计数为57行保留52、丢5条独立logical行，回读一致；报告不发布真实fstab原文/UUID |
| 离线回归 | generic verify11 PASS；QEMU官方4组+fake PASS；synthetic文件过滤示例1293→969等仅离线fabric验证。真机实际字节/行数/权限结果以上述实读为准，不能用synthetic数字替代 |
| 私有ELF | 62,032 B；SHA-256 `725aff6df8a657e377c701e7ad408fe22a463f35ebcecfbf93e0a950a768b15e` |
| 压缩ramdisk | 23,262 B；SHA-256 `4a0455d05b52c1e9328b19d0ede69dc061de7f555bfcbf88351858e673534c75` |
| boot候选 | 11,360,256 B（5547 blocks，逻辑块2048）；SHA-256 `4856695fa89acda0ad82fd81330a4754e58952df7df539b8227208d871efcd94` |
| 真机回读 | 完整boot预测=实际 `ef3a62f6b8b4caecbd18894719fa4e4c6817c9cf17d5a8ca52b13e9e52c87b17`；最终保留T61u boot，recovery/vbmeta原基线，不改真实vendor/policy/DM/内核 |
| 安全定性 | 过滤+回读自检成功只证明用户态私有副本/挂载逻辑；vold读取被SELinux EACCES拒才是它的实际行为。报告将其定性为私有不可读fstab覆盖/屏蔽诊断层，不写成合法可读替换、真实DM/logical打通或vold功能恢复 |

## 三、真机启动、取证与基座保持

| 项目 | T61u证据 | 意义/边界 |
|---|---|---|
| 启动/恢复 | 20:07:23.957+08重启，约2.5 s断开，首次约95.4 s见recovery；最终pstore空，boot仍`ef3a…`，recovery/vbmeta原基线 | 保留T61u测试boot；不是已成功启动Android或整机自动修复；recovery原厂可操作 |
| 原始取证摘要 | 私有expdb 20,971,520 B，SHA-256 `6ca43767736d5544e663ca60073f13732f7fb001fa75299ad1eb7f213e8a974e`；console 127,895 B、1432行，SHA-256 `b59c0bb8edcf0314dd4557be91b9496d0125a056ef4974ee4144ebe4255b9816` | 仅发布大小/哈希/脱敏短字段，不发布UUID、厂商rc/fstab原文、raw日志或二进制 |
| validator | exit1缺`HOLD`，**非PASS** | 真实后期shutdown/外层窗口收束，不能写成功HOLD/cleanup全0；结论取console中实际EXT4、fsck、命令status、服务日志、audit/panic |
| 私有设备基座 | `T61S dirs_ok=4 links_ok=7`；`T61T: VENDOR_DIRS ok=6 expected=6`；zero由ueventd等前序保持 | 本轮没有回退by-name或vendor目录补桥；T61u只新增fstab私有过滤/覆盖诊断，不改真实分区表或策略 |
| 早期挂载延续 | `[7.148346] processing action (fs)`；真实早期mount_all七分区全部rw/fsck成功，约`7.732571` took581ms succeeded | 七个真实ext4成功再次实证；T61u比T61t走得更深，但从T61s仅两项成功不可回填；真实写盘披露继续适用 |

## 四、真实 init 首次到达的后续阶段与成功动作

| 时间/阶段 | 原始脱敏日志摘要 | 严格解释 |
|---|---|---|
| 约7.148346→7.732571 | processing fs；七个真实eMMC ext4全部完成rw/check_fs/e2fsck clean/重挂/最终__mount0；`mount_all /vendor/etc/fstab.mt6765 --early` took581ms and succeeded | 早期七个真实分区成功，T61t成果保持；耗时为本轮当次值，不写性能提升或所有后续挂载成功 |
| **7.781232** | 首次到`post-fs` | 比T61t仅早期挂载更深的真实init阶段日志；不自动等于其所有命令成功 |
| **8.002425** | 到`late-fs` | 说明init继续跨阶段；须结合20秒userdata等待、大量失败与最终超时判断 |
| **28.217049** | 到`post-fs-data` | 真正进入更晚阶段；多数/data操作仍EROFS/ENOENT，未稳定完成启动 |
| 约23.x起boot阶段 | core class等真实启动请求出现（见下服务表） | 有真实boot期服务拉起/启动请求证据，不等于框架/UI完成或boot completed稳定 |
| **7.836628** | `exec 3 vdc checkpoint markBootAttempt` pid45；status0、耗时0.049s | 真实vold binder命令实际成功，可作vold当时存活/响应的局部证据；不等于卷管理/解密/挂载全功能 |
| 18.445876 | `exec 11 tzdatacheck` pid97；status0 | 该命令真实成功；同时许多/data路径EROFS，不能写整个/data健康 |
| **17.954513** | `perform_apex_config` post-fs-data took118ms succeeded | 后续阶段真实动作成功；不证明所有APEX/后续服务初始化完成 |
| **23.409717** | `class_start core` boot took132ms succeeded | core类启动请求动作成功返回；不等于其中每个服务健康常驻，lmkd等的多次退出已实际发生 |
| **28.270640** | `exec 5 vdc checkpoint prepareCheckpoint` pid85；status0、耗时0.044s | 更晚阶段vold命令仍实际成功响应；不将vold从未退出日志扩大成全功能/所有卷成功 |
| 时间标记说明 | 以上原始日志来自不同域/阶段，时间数值有交错；报告保留原样，不强行重算或推断未直接给出的因果时间 | 同时成立的是init确实走到更深阶段、大量成功命令/服务请求与/data未挂/关键失败并存 |

**阶段结论：** T61u是迄今业务阶段最深的受控实机进展之一：首次记录post-fs、late-fs、post-fs-data、boot阶段并实际成功调用vdc checkpoints、tzdatacheck、apex配置与core类启动。但越深不等于完整成功；/data未挂及关键进程失败是同一轮真实证据，必须并列披露。

## 五、真实启动请求/拉起的服务：只证明请求或进程出现，不证明全部就绪

| 范围 | 真机日志确认的名称/证据 | 报告口径 |
|---|---|---|
| 早中期已见启动 | prng_seeder、logd、lmkd、servicemanager、hwservicemanager、vndservicemanager、volte_md_status、vold、teei_daemon、system_suspend、keystore2、vendor.keymaster-4-0-beanpod、wmt_loader、wmt_launcher、vendor.power-hal-aidl、tombstoned、apexd、odsign、derive_sdk、derive_classpath、vendor.audio-hal | 真实init启动请求/部分进程启动证据；lmkd/tombstoned/keymaster等同时有退出/重启，其他服务也未证全部初始化或常驻 |
| boot阶段约23.09起starting：框架/原生与HAL | hidl_memory、vendor.audio-hal、bluetooth-1-0、vendor.cas-hal-1-2、vendor.drm-widevine-hal-1-4、vendor.gatekeeper-1-0、gnss_service、vendor.gralloc-4-0、vendor.hwcomposer-2-1、health-hal-2-1、vendor.light-default、vendor.memtrack-hal-1-0、vendor.thermal-hal-2-0.mtk、vendor.usb-hal-1-0、vtservice_hidl、lbs_hidl_service、gpu-1-0、power-hal-1-2、nvram-hidl-1-1、vendor.vibrator-mediatek、vendor.keymaster、audioserver、credstore、gpu、lmkd、**surfaceflinger**、fuelgauged | 真实init收到/执行启动请求或拉起进程；**surfaceflinger出现starting仅证明启动请求，不证明SurfaceFlinger初始化完成、合成/显示/UI可用**。未确认的服务不因外部期待列入 |
| boot阶段约23.x：vendor/CCCI等 | vendor.ccci_fsd、vendor.ccci3_fsd、ccci_mdinit、ccci3_mdinit、vendor.ccci_rpcd、wfca、nvram_daemon；实际日志有创建`/dev/socket/wfca`等socket证据 | 说明后期真实服务路径比T61t更广；socket创建/进程启动不等于modem/射频/WiFi/相机等硬件功能已经工作，不写完整Android启动 |
| 不列入猜测 | 未在已确认日志清单中明确核实的服务名（例如带疑问的camera项）不写成成功启动 | 只发布确认的日志事实，不根据HAL期待补全服务成功清单 |

- **真实意义：** 这些不是回填T61t服务清单；boot阶段的大量新starting与`socket /dev/socket/wfca`创建发生在T61u本轮更深init阶段，说明空配置vold继续与大量服务请求真实推进。
- **最大限制：** 请求/拉起数量多不等于每个服务通过初始化或长期存活；同一轮已明确lmkd多次退出达到critical阈值，vendor.keymaster重启，SurfaceFlinger没有完成初始化或UI成功证据，不能写“SurfaceFlinger已启动成功”或“完整Android已启动”。

## 六、真实失败/重启同样必须列出：不是全绿，更不是稳定

| 失败/不充分项 | T61u原始脱敏证据 | 解释 |
|---|---|---|
| vendor modprobe/KMI | vendor modprobe仍status1；MTK 4.19模块与6.12 KMI/struct module不兼容边界未由T61u解决 | 二进制执行不等于模块加载，vendor驱动/硬件功能未因更深init自动可用 |
| fsverity_init | `fsverity_init --load-verified-keys` pid52，status255、耗时约0.039s | 真实失败退出；不能写文件系统验证/密钥加载全成功 |
| vendor.keymaster | pid49等exit status1，多次重启 | 启动请求/重试≠健康就绪；与keystore2/system_suspend等另有启动并存，不混写为所有keymaster成功 |
| lmkd关键失败 | lmkd pid22/82/142多次exit status0；最终boot阶段`critical process 'lmkd' exited 4 times before boot completed` | exit0不代表守护健康；多次死后达到临界会触发框架重启链，是真实后续终止重要证据，不写lmkd已就绪/稳定 |
| InitFatalReboot链 | boot期critical lmkd退出4次→InitFatalReboot signal6→nested reboot映射SIGHUP→outer panic | 是inner关键服务失败触发重启，不是完整启动；外层自身预期panic也不是整机真实硬件复位或稳定运行 |
| tombstoned | pid89 exit status1 | crash dump守护启动不等于初始化成功；真实失败重启需保留 |
| /data动作失败 | `chattr /data/media` status1；tzdatacheck虽status0，许多`/data`路径仍EROFS/ENOENT | 个别命令成功不能掩盖/data未挂/只读；不写全盘可写、用户数据可用或解密成功 |
| 其它Vold/卷管理 | vold进程未退出、vdc部分命令status0；但`/data`未挂、prepare /data失败，读取空fstab且loop/getattr警告仍在 | 仅证存活到boot请求/有限命令响应，不证全功能/解密/卷管理成功，更不能写vold-failed已修 |

## 七、最关键的不可读覆盖：vold绕过 logical/DM FATAL 的真正机制

| 观测顺序 | 真机日志/安全字段 | 准确解释 |
|---|---|---|
| 过滤回读自检成功 | 4.707186 FSTAB_FILTER 11972→10509 B、57行保留52、dropped_logical5、bind0；4.708494 readback=expected10509 match1 | 探针侧正确写出并覆盖当前私有ns的路径；这是它自己的自检，不是vold读取成功 |
| vold读取被拒 | **7.349208** `[libfs_mgr]ReadFstabFromFile(): failed to read file:'/vendor/etc/fstab.mt6765': Permission denied` | 真实vold调用libfs_mgr读同路径被SELinux/标签边界拒绝；错误路径是实际挂载的私有tmpfs文件 |
| vold无法打开默认fstab | **7.350697** `Failed to open default fstab: Permission denied` | vold没有得到独立logical过滤后的10509 B可读内容；覆盖源tmpfs inode未带`vendor_configs_file`标签 |
| vold继续但空配置 | **7.352504** `Error reading configuration... continuing anyways: Permission denied` | 真实行为是读配置失败后继续，以空/无有效fstab配置运行；不是因为“过滤后的fstab合法可读且被接受” |
| 为什么没再SIGABRT | T61t因正常读到配置后尝试logical/DM且system映射ENXIO触发vold PLOG(FATAL)；T61u vold没读到副本，没有对应logical项触发路径 | 绕过logical项DM FATAL是屏蔽诊断效果；并未创建DM-linear映射、未修复process_config/ENXIO/vold，不能写成真实DM/logical打通或fstab替换被接受 |
| vold实际存活证据 | pid152早期backing `/dev/mmcblk0p38` getattr审计拒/loop warnings如T61t非致命；本轮无`Service 'vold' exited/received signal`；约8.159 `vdc: Waited 0ms for vold`；约23.332 boot阶段`service 'vold' requested start, but it is already running (flags:2052)` | vold至少持续存活到boot请求，表明本轮不是T61t的vold-failed收束；不等于服务全功能、卷管理/加密成功或永不再崩溃 |
| 定位 | **私有不可读fstab覆盖/屏蔽诊断层。** 不是合法可读替换，不是真实DM/logical打通，不是已给tmpfs正确vendor_configs_file标签，不是vold修复已验收 | 报告明示限制；若后续要合法替代需正确策略标签/授权或真实DM映射等独立验证，本报告不预写 |

**本节是全文最重要的防止夸大点：** 过滤与回读match1是真的；vold Permission denied、continuing anyways、未读到副本也是真的。两者并不矛盾，前者是探针私有覆盖自检，后者是vold真实访问结果。没有读到配置不能当配置生效；没有vold-failed不能当vold功能恢复。

## 八、晚期 userdata 缺失与数据分区边界

| 时间/对象 | T61u真机证据 | 解释 |
|---|---|---|
| 约8.1 | vendor rc line139开始`mount_all --late`，等待userdata约20秒 | 早期七分区都已真实rw/fsck成功；晚期另遇userdata by-name/设备等待，不把早期成功外推全部late项 |
| **28.169182** | `Skipping '/dev/block/platform/bootdevice/by-name/userdata' during mount_all` | 约20秒等待后真实fs_mgr跳过userdata；不是已挂载/data或解密成功，与T61r missing设备等待类似但阶段/路径不同 |
| **28.171924** | `Command 'mount_all ... --late' took20063ms and succeeded` | late命令整体返回成功但userdata被跳过，/data仍未挂；不写late全绿或性能改进 |
| post-fs-data期间 | 大量`/data` chown/chmod/mkdir/copy失败Read-only/ENOENT；vold报`Failed prepare/data system/users/0` ENOENT等；chattr /data/media status1 | /data未可用导致真实后期服务/框架所需目录与权限失败；tzdatacheck成功、部分vdc命令成功不等于/data健康 |
| 写盘边界 | T61s已写metadata/cache/persist日志，T61t已对七个真实临时ext4完成rw/卸载/fsck/重挂；T61u再次早期挂载七项并继续更深阶段 | 真实分区写盘/元数据风险仍然真实，不保证数据完整性或全盘无损；T61u没有成功挂载userdata/data的证据，不发布UUID/密钥/raw原文 |
| 外推禁止 | T61u后期关键失败与userdata缺失并存，不等于/证完整Android启动、/data加密解锁、用户数据可用或所有分区正常 | 报告只写本轮实际日志；后续userdata/兼容方案由另案验证，本报告不预写 |

## 九、外层23秒窗口收束、与 T61t 的区分及下一步边界

| 项目 | T61u结论 |
|---|---|
| 外层超时 | 约27.688 s outer尝试SIGKILL，仍被audit拒，外层Comm编码`iK0d`；inner业务日志仍可延到其约23.7 s局部时间。不能因outer已到期限就写inner立即正常退出或服务稳定 |
| 最终收束 | 约**29.694444** `Kernel panic … Attempted to kill init exitcode0`；约**29.695473** CPU4记录`Comm:iK0d Not tainted … #69`；总console到约29.752122。outer自身最终exit0触发预期panic，是23秒诊断窗口到期/自身预期收束；不是vold-failed，也不是已证inner稳定常驻或整机真实硬件复位 |
| 与T61t差异 | T61t在早期七分区挂载全部成功后立即vold SIGABRT→reboot,vold-failed，outer panic9.852139；T61u让vold读配置被拒后空配置继续、无vold退出日志，init走更深至post-fs/late-fs/post-fs-data/boot、出现更多真实服务请求与vdc成功；但/data未挂、lmkd关键失败和outer iK0d panic仍在。不是vold修复或Android完整启动 |
| 后续边界 | T61v/其他userdata或兼容方案不在本报告预写结果，尚未由本报告验证。下一步只能针对不可读掩蔽与userdata缺失等独立取证/设计，不把诊断屏蔽写成正常状态，不预写Zygote/SF/bootanim/UI成功；真实写盘透明、SELinux边界与用户授权继续保留 |

## 十、脱敏证据快速索引

- 运行真机T61u boot `ef3a62f6…e52c87b17`；产物ELF62,032 B、gzip23,262 B、boot11,360,256 B/5547blocks，verify11/QEMU4+fake PASS；实际过滤11972→10509 B/57行/留52/丢5 logical/bind0/readback match1仅探针侧证据。
- vold实际`ReadFstabFromFile ... Permission denied`→`Failed to open default fstab`→`Error reading configuration... continuing anyways: Permission denied`；没读过滤副本，空配置绕过DM FATAL，不是合法可读替换/真实DM修复。
- vold pid152存活到boot请求；vdc Waited0ms、markBootAttempt pid45 status0 .049s、prepareCheckpoint pid85 status0 .044s；无vold退出日志≠全功能。
- init early七真实分区rw/fsck成功581 ms；到post-fs7.781232、late-fs8.002425、post-fs-data28.217049、boot约23.x；tzdatacheck pid97 status0；perform_apex_config118 ms成功；class_start core132 ms成功。
- 多服务真实启动请求，包括surfaceflinger starting、多个HAL/wfca socket等；不代表每个初始化成功或常驻，无Zygote成功/SF初始化完成/bootanim/UI证据。
- modprobe vendor KMI仍status1；fsverity_init pid52 status255；vendor.keymaster pid49等status1重启；tombstoned pid89 exit1；lmkd pid22/82/142多次exit0，critical exited 4次→InitFatalReboot/SIGHUP链。
- late mount_all约8.1等待userdata20 s，28.169182 Skipping userdata，28.171924 took20063ms and succeeded；但/data未挂，大量EROFS/ENOENT，vold prepare/data失败。
- outer27.688 kill被拒iK0d，最终29.694444 panic/29.695473 Comm iK0d Not tainted#69/结束29.752122；outer窗口自身预期panic，不是vold-failed或已证稳定；validator exit1缺HOLD非PASS，pstore空。
- 实机写盘透明、不保证全盘无损/数据完整、不发布UUID/raw；T61v等另案不预写。

**结论：T61u在T61t七真实分区挂载成功之上，首次让真实init执行到post-fs、late-fs、post-fs-data、boot并真实拉起更多服务、成功执行vdc checkpoint/tzdatacheck/apex配置/core类启动，业务深度显著增加；但vold读取过滤副本被Permission denied，继续空配置只是私有不可读fstab屏蔽诊断层，绕过DM FATAL不等于修复或合法替换。晚期userdata缺失、/data EROFS/ENOENT、lmkd等关键失败与大量真实服务请求并存，outer自身iK0d预期panic于29.694444收束。仍非完整Android启动、UI或稳定常驻，后续仅独立验证方向，不预写T61v结果。**
