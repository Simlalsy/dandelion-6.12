# T61w 真机报告 · 仅补内建 F2FS security xattr 与 XTS 后真实 `/data` 首次内核挂载成功；vold 空配置缺 `/data` 卷项使 `enablefilecrypto` 失败，init 恢复路径再失败而终止

**T61w 取得一个此前从未达到的真实内核里程碑：新 `#70` 仅把 `F2FS_FS_SECURITY` 改为内建、把 `CRYPTO_XTS` 改为内建后，真实后期 `fsck.f2fs` 完成，内核实际把 `mmcblk0p41` 挂到 `/data`，最终 `__mount(...userdata,target=/data,type=f2fs)=0: Success`，文件级加密被识别为 `/data is file encrypted`，`mount_all … --late` 真实返回 `took3857ms and succeeded`。** 这是真实 `/data` 内核实测挂载成功首次，不再是只到F2FS `Mounted` 后EOPNOTSUPP；T61v定位的 security xattr 直接挂载阻断已实证跨过。

**但内核层 `/data` 挂载成功不等于 Android ready、CE已解锁、应用数据可用或完整Android启动。** T61w 仍保留 quota/inline-encryption 警告，未验证应用数据可读写；更关键的新阻断是 **vold 读私有过滤 fstab 仍被 Permission denied，继续空配置，因此 `vold: No mount point entry for /data`，`vdc cryptfs enablefilecrypto` 失败 exit status25**。init随后尝试以`enablefilecrypto_failed`重启进recovery，但inner私有`/dev`缺`para` by-name命名导致设置bootloader message失败；随后InitFatalReboot signal6→nested SIGHUP→outer自身预期panic约14.506227 s。这不是内核没挂上/data，也不是旧vold-failed或23秒窗口到期；是内核已挂载、vold却缺卷配置导致加密启用失败、init恢复失败再fatal。下一步必须让vold真正读到兼容配置/具备正确卷与DM状态，或解决fstab可读SELinux标签/真实DM路径，而不是再补userdata命名。

**写盘透明披露继续加强：** 本轮真实`fsck.f2fs`再次运行并写回真实userdata元数据（Done约3.634480 s），随后`/data`已真实rw挂载，init后续真实操作该data。此前T61s/t/u真实ext4写盘、T61v真实fsck/f2fs元数据写回均已发生；T61w不是只读、不保证原厂加密状态/用户数据完整性/可恢复性或全盘无损。日志无Zygote或SurfaceFlinger实际starting；T61v曾请求SF是旧`#69`且在/data失败背景下的启动请求，绝不回填到`#70`/T61w。T61w只到late-fs，尚未到post-fs-data稳定执行或boot，不能写Android已启动/UI已显示。

## 一、T61w 一页结论

| 项目 | T61w 真机结果 | 严格边界 |
|---|---|---|
| 代码/构建改了什么 | `34e38a5…`已合入main`e50d8d4…`；仅内核配置两行：`F2FS_FS_SECURITY=n→y`、`CRYPTO_XTS=m→y`，full build `#70` Sun Dec20 20:16:46 CST2026 | 不改fstab真实vendor/policy/vold/DM/userdata内容；ramdisk仍T61v同字节，不把T61v请求回填为T61w成功 |
| 新内核是否真运行 | 真机console起始`Linux version 6.12.97-… #70 SMP PREEMPT Sun Dec 20 20:16:46 CST 2026`；boot retained、完整预测=实际回读 | 新#70未QEMU但真实硬件运行；不写已QEMU验证#70，通用动态verify/真机日志为证据 |
| 前序基座 | T61V links_ok=8保持；T61U真实过滤11972→10509 B等保持但vold仍读覆盖tmpfs EACCES→空配置；T61V userdata私有链接使后期找到真实userdata | 不再补userdata命名；vold空配置是不可读屏蔽诊断，不是合法可读替换/DM或卷管理修复 |
| 早期七真实ext4 | 真实enforcing init `mount_all --early`本轮仍七分区rw/fsck成功，took534ms succeeded | 早期成果保持；真实ext4写盘披露继续有效，不外推late/data加密已全部正常 |
| 真实`/data`最终挂载是否成功 | **是，内核层首次实测成功。** `[12.097373]`F2FS挂mmcblk0p41 checkpoint`18a466d4`→`[12.098820] __mount(...userdata,target=/data,type=f2fs)=0: Success` | T61v仅内核Mounted后最终EOPNOTSUPP；T61w最终VFS挂载返回0，是真实新里程碑；不等于Android ready/CE解锁/app数据可读写 |
| 文件加密/晚期动作 | `[12.100766] /data is file encrypted`；`[12.102298] Userdata mounted using /vendor/etc/fstab.mt6765 result:5`；`[12.103339] Keyring created with id …`；`12.104475 mount_all …--late took3857ms and succeeded` | `/data`被识别file encrypted及keyring创建是真实日志，但quota/inline encryption警告仍在；尚未完成vold加密启用，不写FBE全功能/CE解锁/应用数据验证成功 |
| 真实写盘范围 | fsck.f2fs本轮Done3.634480 s再次写真实userdata元数据；/data真实rw挂载后init操作真实data | 不是只读、不作原厂加密/数据完整性/可恢复保证、不发布UUID/raw |
| 新阻断是什么 | vold读私有fstab仍Permission denied→空配置；`vold: No mount point entry for /data`→vdc `cryptfs enablefilecrypto`失败Status(-8,EX_SERVICE_SPECIFIC)`0: `→exec service status25→init想recovery原因enablefilecrypto_failed | 不是内核/data未挂；vold缺配置/卷项不能启用加密。需vold真正读到兼容配置/正确卷与DM状态/可读SELinux标签等，不能靠再补userdata或把空配置当成功 |
| 恢复失败与终止 | init尝试recovery但inner缺by-name`para`，设置bootloader message打开失败；InitFatalReboot signal6→Reboot ending→SIGHUP→outer`[14.506227]`预期panic Comm:iS01`#70`/end14.558666 | 不是实际成功写para/进入recovery；不是23 s外层窗口到期（约14.5<29.7）、不是旧vold-failed、不是硬件故障；无zygote/SF实际starting，非完整Android/UI/稳定 |

## 二、配置差异、构建产物与验证边界

| 项目 | 证据 |
|---|---|
| 源码/集成 | `34e38a587fcafcb9484b69f125ccff956f3fc844`在T61v基座，只改config两行；已合入`main=e50d8d42954590b90accc6c12b441bf1d6dadac6`（发布起点） |
| 配置差异 | `out/t59.config`基线SHA-256 `7d0ea1…`→`out/t61w.config` SHA-256 `4daf795f5bea44d46e4e18475c4a7c16eed9dc68b050e597bd94987fe147a937`；仅`CONFIG_F2FS_FS_SECURITY=n→y`与`CONFIG_CRYPTO_XTS=m→y`，其余配置保持。报告不称其他潜在quota/inlinecrypt/密钥/卷问题已解决 |
| 编译版本 | full build `#70`，banner `6.12.97-… #70 SMP PREEMPT Sun Dec 20 20:16:46 CST 2026`；真机已真实运行该新内核 |
| 压缩内核 | `Image-t61w-f2fs-security.gz`11,202,771 B；SHA-256 `1f858093ccb327b0c2c816475662eccfb9eb2c80ba29fb29e5c8582b67b16afe` |
| 原始Image | 31,432,712 B；SHA-256 `ec8db3efb50cd77447631912d2fce00f5b038aac8ed672f8e097d61d6691d598` |
| vmlinux/System.map | `vmlinux-t61w`324,607,400 B SHA-256 `4c7108d99b2eff077b4289fc73cf5eb0958afcac233a65880d175e5ba5ad37e1`；System.map SHA-256 `fa5d4642432a433fa3e5c4dee96f353f0420e557e533574153439c44e1e197c9` |
| boot候选 | 11,360,256 B；SHA-256 `73d18ebba68c75e57c86feddb00dfd13b65c16898002abf57f59c1162659b8d3`；真机完整预测=实际 `86eb3571269a2b13c681a7b7940c291035255410b7baac7205ad1ecdd22cda56` |
| ramdisk不变 | T61v ramdisk23,606 B、SHA-256 `7736e2…`，在offset11206656处逐字节保持；T61V私有userdata链接/T61U过滤等由同一ramdisk保留。新事物仅内核配置生成的Image/内建能力，不是新用户态探针 |
| DTB/通用验证 | kernel DTBs good32157 B，一份good/零bad；native/generic动态boot verifier11/11 PASS。旧stock验证器硬编码ramdisk5260 B的断言失败，是过期尺寸假设、不是产物损坏；T61w采用通用动态验证并最终以真机完整回读确认，不写旧stock verifier通过 |
| QEMU/真机 | 新`#70`未QEMU；真机已运行banner#70和完整启动日志，证据强于仅离线。不能写新内核QEMU PASS；generic verify/QEMU旧产物只作辅助，真实/data/加密失败链取本轮console |
| 取证摘要 | 私有expdb20,971,520 B SHA-256 `88ffc76d2de43172576bc622c0afc479cdc37f085de39436cf13b8e5ed090ea3`；console128,885 B、1471行 SHA-256 `14dedff443402cfc4bec0dfd0305c23857b12da4c9421e43dec65b87941cff0b`；validator exit1缺`HOLD`非PASS，不发布原始日志/UUID/二进制 |
| 真机时间/恢复 | 20:19:16.751+08重启，约2.3 s断开，约123.5 s首见recovery，recovery侧uptime约7.41 s；boot保留`86eb…`，recovery/vbmeta原基线，pstore空，`ro.boot.bootreason=reboot_longkey`；只读回读事实，不把`reboot_longkey`外推为硬件故障或数据安全证明，不写已确认Android正常启动 |

## 三、从 T61v 阻断到 T61w 内核首次真正挂上 `/data`

| 顺序 | T61w真机原始脱敏日志/事件 | 与T61v区别及边界 |
|---|---|---|
| 前序保留 | T61V `links_ok=8`、T61U过滤11972→10509 B等基座保持；早期七真实ext4 rw/fsck成功，early mount_all took534ms succeeded | userdata命名已在上轮加好；本轮没有再改用户态/真实vendor/policy/DM/vold，新内核配置使先前安全xattr缺口发生变化 |
| vold仍空配置 | T61U覆盖路径本轮仍被vold读Permission denied→空配置继续，无证据它读到副本或业务卷配置已加载 | 私有不可读fstab覆盖只是屏蔽诊断，不能把空配置当合法替换；后面vold缺/data卷项与这点因果一致 |
| 真实fsck再次运行 | 真实`fsck.f2fs`本轮再次执行至**Done约3.634480 s**，实际写回真实userdata元数据 | 非只读、非synthetic；可能改变恢复/加密/配额相关元数据，不作数据完整性/可恢复保证 |
| quota/inlinecrypt告警仍在 | `inline encryption not supported`、`Failed to enable quota tracking(type=0,err=-3)`、`Cannot turn on quotas:error -3`等保留 | F2FS能挂不等于所有功能无警告或quota可用；报告不写实现FBE硬件加解密/quota正常，也不声称这两项已致本轮无法挂载；它们是后续数据可用/加密能力边界 |
| 内核F2FS挂载 | **`[12.097373] F2FS-fs (mmcblk0p41): Mounted with checkpoint version = 18a466d4`** | T61v曾Mounted18a466d0/18a466d2却最终EOPNOTSUPP；本轮checkpoint为18a466d4，是fsck真实写回后的新状态。仍仅内核文件系统mount步骤，不等于最终VFS成功 |
| **最终`/data`挂载返回0** | **`[12.098820] init: [libfs_mgr]__mount(source=…by-name/userdata,target=/data,type=f2fs)=0: Success`** | T61w最重要新实证：F2FS_FS_SECURITY内建后不再出现T61v的no security xattr handler/EOPNOTSUPP，最终__mount真实返回0，`/data`内核层实测已挂。只证内核挂载成功，不代表Android框架/加密/应用数据已就绪 |
| 加密/卷识别日志 | **`[12.100766] init: [libfs_mgr]/data is file encrypted`**；`[12.102298] Userdata mounted using /vendor/etc/fstab.mt6765 result:5`；`[12.103339] Keyring created with id …` | 真实内核/用户态确认/data被识别为文件级加密、keyring创建；不公布key id/密钥。不写CE已解锁、凭据/应用数据可读、FBE端到端成功或原厂加密状态保持 |
| late命令成功 | **`[12.104475] Command mount_all …--late action=late-fs took3857ms and succeeded`** | 相比T61v late4018ms failed是进一步进展：晚期挂载动作返回成功。但须紧接着看vold enablefilecrypto失败；late succeeded不是Android boot completed/完整可用 |
| 写盘范围 | fsck.f2fs本轮再次写userdata元数据；真实`/data`已rw挂载，后续init真实操作该data | 与此前T61s/t/u ext4写盘、T61v fsck写盘累计透明披露；不发布UUID/密钥/raw、不保证原厂加密/数据无损 |

**应准确表述的因果：** T61w新内核让T61v的F2FS security xattr直接挂载阻断跨过，真实`/data`最终__mount0并识别file encrypted；**新暴露/继续存在的阻断已从“内核无法完成/data挂载”转为“vold空配置缺/data卷项，无法通过vold启用文件加密”。** 两项都真实，不互相抹去。

## 四、新阻断：内核已挂`/data`，vold空配置导致 `enablefilecrypto` 失败

| 时间/对象 | T61w原始脱敏证据 | 严格解释 |
|---|---|---|
| `/data`成功后启动lmkd | init启动lmkd并创建socket `/dev/socket/lmkd`（mode660、uid1000）；随后`lmkd pid67 exited status0` | 真实init已启动lmkd并建socket是正向事件，但随后exit0不证稳定/常驻或后续boot健康；不能写lmkd已正常工作到底 |
| keymaster查找失败 | `[12.138884等] hwservicemanager: Could not find 'android.hardware.keymaster@4.0::IKeymasterDevice/default'` | 真实服务缺失/未注册到查询时点，不写keymaster就绪/密钥全功能；与vold加密失败并存，本轮不证明修keymaster即可解决 |
| checkpoint仍响应 | `vdc checkpoint prepareCheckpoint`等status0 | 局部vold服务/命令响应成功，不等于卷管理/解密/加密完成；后续enablefilecrypto明确失败 |
| 启动加密启用 | **`[12.198855] starting service exec6(/system/bin/vdc --wait cryptfs enablefilecrypto)`**，pid70 | 真实init请求通过vdc让vold启用文件加密，是Android数据分区正常启动关键步骤 |
| vold被等待但有响应 | `[12.241109] vdc: Waited 0ms for vold` | binder等待时间0ms只证vold binder/服务响应，不证配置已读或卷项存在 |
| 根因：vold无/data卷项 | **`[12.244918] vold: No mount point entry for /data`** | vold仍用私有覆盖读取失败后的空配置，没有/data挂载点/卷项；不是内核没有把/data挂上（12.098820已成功），也不是userdata命名未到位，而是配置/标签/卷状态层面缺口 |
| vdc明确失败 | **`[12.245688] vdc Command cryptfs enablefilecrypto Failed Status(-8,EX_SERVICE_SPECIFIC):'0: '`**；pid70 `exited status25`12.248960 | 文件加密启用实际失败，不能写已成功启用FBE、已解锁CE或原厂加密能力保持；此前Keyring created/file encrypted仅识别/创建步骤，不等于cryptfs命令成功 |
| init选择恢复路径 | **`[12.254047] init: Exec service failed,status25: Rebooting into recovery,reason enablefilecrypto_failed.`**；12.255320 Rebooting into recovery | 真实init把加密启用失败升级为恢复重启；这是新阻断的直接后果，不是vold旧SIGABRT链或23s到期 |
| 恢复尝试实际也失败 | init重新读fstab仍有warning resize；**`[12.259575] Could not reboot into recovery: Failed to set bootloader message: failed to open /dev/block/platform/bootdevice/by-name/para: No such file or directory`** | inner私有/dev缺para by-name链接，连打开都失败；不能写成功写para/bootloader message或已真实重启进入recovery。恢复路径没有救回本轮启动 |
| InitFatalReboot/收束 | `12.264477 InitFatalReboot: signal 6`，栈含ExecVdcRebootOnFailure/ExecWithFunctionOnFailure/Service::Reap等；Reboot ending jumping kernel；约12.34..12.36卸载七个ext4；nested重启映射SIGHUP终止inner→outer `[14.506227] Kernel panic … Attempted to kill init exitcode0`、`[14.507233] CPU5 UID0 PID1 Comm:iS01 Not tainted…#70`，结束14.558666 | 是vold缺配置→enablefilecrypto失败→init恢复失败→InitFatalReboot/shutdown链；不是outer23秒窗口到期（约14.5<29.7）、不是旧vold-failed、不是硬件致命/整机真实复位。SIGHUP与预期panic为诊断收束 |

### 4.1 为什么下一步不能再只补 userdata 或继续把空配置当成功

- **已做到：** T61V真实私有userdata链接ret0/links_ok8使F2FS/fsck可到达；T61w内建F2FS_FS_SECURITY与XTS后最终内核`__mount /data=0 Success`。因此“没补链接/内核完全挂不上/data”不再是当前T61w的最后阻断。
- **当前缺：** vold仍读私有覆盖fstab被Permission denied，继续空配置；`No mount point entry for /data`说明它没有/data卷配置/挂载点，cryptfs enablefilecrypto因此失败。必须让**vold真正可读且兼容的配置/正确SELinux标签/真实DM及卷状态**形成闭环，不是再补一条userdata命名或写“vold存活/waited0ms”即可。
- **未验证方向：** 具体标签授权或真实DM/卷配置如何实现、是否需其他fstab处理/加密依赖/quota/密钥服务，须后续独立源码审查与真机证据；本报告只给问题定位，不预写下一实验成功，不输出真实fstab原文/厂商策略/密钥/UUID。

## 五、停止位置与不能回填的边界

| 项目 | T61w结论 |
|---|---|
| 实际到达阶段 | 早期七ext4成功→后期F2FS最终挂载/data成功→late-fs命令3857ms succeeded→vold cryptfs失败→init尝试recovery失败→立即fatal。**只到late-fs，刚进入更晚数据/加密步骤就fatal，未达到post-fs-data稳定执行或boot completed** |
| 没有zygote/SF实际starting | T61w `#70`日志没有Zygote或SurfaceFlinger实际starting记录；T61v旧`#69`曾见surfaceflinger starting，是/data未挂背景下的请求且不等于初始化完成，绝不回填到T61w。更不写HAL就绪、Zygote成功、SF初始化完成、bootanim或UI显示 |
| 不称Android ready | 内核/data挂载成功、file encrypted识别/keyring创建、late命令succeeded是真实进展；但quota/inline encryption告警仍在，CE未解锁/应用数据可读写未验证，vold配置缺失使enablefilecrypto失败，完整Android/稳定仍否 |
| 写盘/恢复保证 | fsck.f2fs本轮再次写userdata元数据、/data实际rw挂载后真实init操作data；不保证原厂加密/数据完整性/可恢复/全盘无损。尝试恢复失败未写para；最终boot保留#70，recovery/vbmeta原基线，pstore空，实际整机未成功恢复重启 |
| validator | exit1缺HOLD非PASS；结论取原始console的__mount0 Success、file encrypted、late succeeded、vold No mount point entry、vdc status25、para ENOENT、InitFatalReboot、Comm:iS01#70和end时间。只发布脱敏短字段/大小/哈希，不发布raw/UUID/密钥/二进制 |

## 六、脱敏证据索引

- T61w源码`34e38a5…`只改`F2FS_FS_SECURITY=n→y`与`CRYPTO_XTS=m→y`，config SHA`4daf795f…8fe147a937`；build `#70 Sun Dec20 20:16:46 CST2026`真机实际运行。Image.gz11,202,771 B SHA`1f858093…7b16afe`、vmlinux324,607,400 B SHA`4c7108d9…5ad37e1`、System.map SHA`fa5d4642…4e1e197c9`、rawImage31,432,712 B SHA`ec8db3ef…6691d598`、boot11,360,256 B SHA`73d18ebb…659b8d3`，真机预测=实际回读`86eb3571…dd22cda56`。
- T61v ramdisk23,606 B SHA`7736e2…`offset11206656不变；DTB32157 B一good零bad；动态generic verify11/11 PASS；旧stock ramdisk5260硬编码断言失败非损坏；新#70未QEMU但真机实跑。
- 20:19:16.751+08 reboot/约2.3s断开/约123.5s首见recovery/uptime约7.41s，boot retained、recovery/vbmeta基线、pstore空、reason reboot_longkey；expdb SHA`88ffc76d…5ed090ea3`；console128,885 B/1471行 SHA`14dedff4…941cff0b`；validator exit1缺HOLD非PASS。
- T61V links_ok8/T61U filter11972→10509等保持，vold仍读tmpfs覆盖Permission denied→空配置；early七ext4 rw/fsck成功took534ms succeeded。
- fsck.f2fs再次Done约3.634480 s真实写回userdata元数据；quota/inline encryption警告保留；`[12.097373] Mounted checkpoint18a466d4`→`[12.098820] __mount(...userdata,target=/data,type=f2fs)=0: Success`→`[12.100766] /data is file encrypted`→`[12.103339] Keyring created`→`[12.104475] mount_all …--late took3857ms and succeeded`。首次真实/data内核挂载成功，不等于Android ready/CE解锁/应用数据可读写。
- lmkd socket `/dev/socket/lmkd`660 uid1000创建但pid67退出status0不证稳定；`[12.138884等]`hwservicemanager找不到keymaster4.0 default；vdc prepareCheckpoint status0仅局部。`[12.198855] starting exec6(/system/bin/vdc --wait cryptfs enablefilecrypto)`→`[12.241109] Waited0ms for vold`→**`[12.244918] vold: No mount point entry for /data`**→`[12.245688] cryptfs enablefilecrypto Failed Status(-8,EX_SERVICE_SPECIFIC):'0: '`→pid70 exit25 12.248960。
- `[12.254047] Exec service failed,status25: Rebooting into recovery,reason enablefilecrypto_failed`→12.255320 Trying recovery→`[12.259575] Could not reboot into recovery: Failed to set bootloader message: …para: No such file or directory`（inner缺para命名，未写成功）→12.264477 InitFatalReboot signal6/ExecVdcRebootOnFailure等/Reboot ending→约12.34..12.36卸载七ext4→SIGHUP→outer14.506227预期panic/14.507233 CPU5 UID0 PID1 Comm:iS01 Not tainted#70/end14.558666。不是23s到期、不是旧vold-failed、不是硬件故障；只到late-fs，无zygote/SF实际starting，不回填T61v旧#69请求，不预写后续实验成功。

**结论：T61w仅内建F2FS_FS_SECURITY与CRYPTO_XTS后，真实内核首次成功把`/data`最终挂载返回0并识别file encrypted，晚期mount_all --late3857 ms succeeded，是从T61v EOPNOTSUPP跨出的真实重要一步；但quota/inlinecrypt警告、真实fsck再次写元数据与/data实际rw使用必须透明披露，且内核挂载≠Android ready/CE解锁/应用可用。当前新阻断是vold仍空配置缺/data卷项，cryptfs enablefilecrypto失败status25，init恢复又因inner缺para而失败，最终InitFatalReboot/SIGHUP与outer自身预期panic Comm:iS01#70约14.506227收束，非23 s窗口到期或旧vold-failed。完整Android/zygote/SF/UI/稳定未证，下一步须真正解决vold可读兼容配置/标签与卷/DM状态，不能仅再补userdata，不预写后续成功。**
