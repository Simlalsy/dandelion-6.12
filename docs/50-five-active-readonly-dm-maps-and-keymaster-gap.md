# T61z 真机报告 · 运行时 sysfs 取代硬编码源设备号后，五个只读 DM-linear 全部 CREATE / LOAD / RESUME / STATUS 成功激活；vold/加密路径转为等待 keymaster/keystore，仍无解锁或完整 Android 证据

**T61z 是真实 Device Mapper 的重要硬件里程碑：运行时读取 sysfs 得到 `mmcblk0p38` 的 `259:6`，替代 T61y 硬编码的 `179:38`，真实内核随后接受五张只读 dm-linear 表并全部激活。** `system`、`vendor`、`product`、`odm`、`system_ext` 五项逐一 CREATE→LOAD→RESUME→STATUS 均 `ret=0 errno=0`，最终 `DM_SUMMARY created=5 loaded=5 resumed=5 active_ro=5 expected=5`；T61y `LOAD` 全 ENXIO 的参数错误已由本轮实际修过，真实 DM 日志无该错误。这是从“真实控制接口能 CREATE 但无法加载”推进到五张只读映射真实加载、恢复、活跃的实证。

**严格边界必须与成功并列：** 这些映射由**外层探针在 exec 真实 init 前预建**，是私有诊断环境中的兼容桥，不是 Android first-stage/原生 `dm-linear` 初始化流程成功。没有证据 vold/fs_mgr 实际打开或挂载任一 dm 设备，不能写成完整 DM 业务打通、逻辑分区已被 Android 采用、解密完成或 `/data` 用户可用。`/data` 再次真实内核挂载并识别 file encrypted、fsck.f2fs 再次真实写盘；vold 本轮无 Permission denied/无 SIGABRT，加密路径不再像 T61w 立即 status25，而是持续等待/缺失 keymaster、keystore 等依赖，至约29.432 s 由 critical lmkd 触发 InitFatalReboot/SIGHUP 与 outer 自身预期 panic。**没有成功解锁、CE 可用、zygote/SurfaceFlinger/bootanim 实际启动或稳定 Android 证据。**

## 一、T61z 一页结论

| 项目 | T61z 真机结果 | 严格边界 |
|---|---|---|
| 源码改动 | `cce98f6af0914e41342340f1c0be561a614f27e4`仅运行时读sysfs替换硬编码源dev，其余T61y探针不变；已并入`main=b9774e4…` | 不是内核新驱动或Android原生first-stage；不预写下一轮 |
| sysfs取源成功 | `[4.687345] T61Z: DM_SOURCE path=/sys/class/block/mmcblk0p38/dev open_ret=10 read_ret=6 accepted=1`；`4.688531 source_dev=259:6 source=sysfs`；`4.689248 DM control /dev/mapper/control fd10` | 运行时读得259:6并采用，修复T61y硬编码179:38；设备号参数来自真实sysfs而非再硬编码 |
| 五张只读线性映射 | system/vendor/product/odm/system_ext逐一CREATE→LOAD→RESUME→STATUS全ret0 errno0；最终`[4.715350] DM_SUMMARY created=5 loaded=5 resumed=5 active_ro=5 expected=5` | 真实内核DM接收只读dm-linear表到raw super mmcblk0p38并激活五张只读映射；不是只CREATE名字存在，亦不等于Android业务层已使用 |
| 状态语义 | LOAD flags64；RESUME flags8225；STATUS flags33→`DM VERIFY ... active_ro=1 ... flags=33`；设备号system64768/vendor64769/product64770/odm64771/system_ext64772 | 五张均active且读only；报告不推断扇区内容、不验证上层挂载/文件可读、不证明vold/fs_mgr打开过DM设备 |
| 前置/内核基座 | `#70`内核；T61V links8保持；T61U不定义故读取原厂配置路径；早期七真实ext4仍rw/fsck成功 | T61x裸xattr负结果不回填为标签成功；DM探针为pre-exec兼容桥，非正常Android first-stage流程 |
| vold/加密行为 | vold只见resize/loop等warning，无Permission denied、无SIGABRT；`vdc --wait cryptfs enablefilecrypto` pid70启动、`Waited0ms for vold`，未立即status25也未见成功；持续缺keymaster/keystore | 可谨慎描述加密路径不再立即缺挂载点失败而是等待关键服务；不能确定vold内部精确等待点，更不能称加密成功/解锁/全健康或DM映射已供vold使用 |
| 关键服务失败 | keystore2/vendor.keymaster-4-0-beanpod真实启动请求；beanpod pid49 exit status1约12.164555，pid74/87/101等反复exit1；hwservicemanager找不到keymaster4.0 default；servicemanager等待keystore2 AIDL/default、keystore2未注册 | 启动请求≠就绪；具体beanpod退出根因/TEE依赖待查，不能写HAL健康/KeyMint/文件加密启用成功 |
| /data与真实写盘 | 真实fsck.f2fs再次写盘Done约3.596904 s；F2FS checkpoint`18a466f2`→`[12.148832] __mount(userdata→/data,f2fs)=0: Success`→`/data is file encrypted`→late succeeded | 再次真实修改userdata元数据并实际使用/data；inline encryption not supported/quota err-3警告持续，不保证原厂加密、数据完整/可恢复/全盘无损，非只读 |
| 实际终止 | critical process `lmkd` exited4 before boot completed→InitFatalReboot signal6→Reboot ending→nested SIGHUP→outer自身预期panic约29.432103 `Comm:iS01 Not tainted #70`/end29.495257 | 仍为受控诊断init/outer实验，非稳定Android；无zygote/SF/bootanim实际starting；非硬件故障或完整启动，不把预期panic隐去 |
| 下一步边界 | 方向：排查vendor.keymaster-4-0-beanpod退出原因/TEE依赖，或评估更长等待窗口；须注意约31 s级watchdog风险 | 仅分析/待验证方向，不预写延长窗口安全或成功、不保证只修keymaster/TEE就解锁/到框架/UI；不把DM探针成功冒充Android first-stage闭环 |

## 二、构建、取证与基线

| 项目 | 证据 |
|---|---|
| 源码/集成 | `cce98f6af0914e41342340f1c0be561a614f27e4`，仅运行时sysfs取源替代硬编码，其余沿用T61y；已合并`main=b9774e4fbd0e369f0593e8f7e1682c3e5f6bb441`（本发布起点） |
| boot候选 | `boot-t61z-dm-sysfs-dev.img`11,362,304 B；SHA-256 `3f928d71e4b789c234d3511813e0989e10ab0f4bf52590b0ebfb097442e3d51d` |
| 压缩ramfs/ELF | gzip24,650 B SHA-256 `de803589c90a4025b2b8719ba33ab52a3f9cccd511f9325d645760b2304a07d4`；ELF66,744 B SHA-256 `34f98f6221869bbadad48c55f0b1798d10f6e1c2c50d6b6eb667b6770daa2a98`；报告只发布哈希/大小，不附二进制 |
| 真机回读 | 完整boot预测=实际设备回读 `c5341668cde62a5b385fd555d676d20cae7aeefe2b701ac24cd6d9e774602951`；boot保留该T61z候选，恢复/守卫基线保持，pstore空 |
| 真机启动/恢复 | 20:43:54.878+08启动，约2.2 s断开，约92.6 s首次见recovery；recovery/`reboot_longkey`，pstore空，boot仍`c534…`。最终uptime下发读数存在6.57/7.41两值，本报告不将其写成确定结论，也不以uptime替代原始console时间；不写完整Android稳定启动、实际硬件复位或自动修复，保留T61z诊断boot |
| 私有日志摘要 | expdb-after-t61z20,971,520 B SHA-256 `c7264350be52e7656de2457f4157da8a2c4c302ae64a1c77f3ce46a23bcb50c2`；console143,328 B/1641行 SHA-256 `ddc497aec892419ea8831890cc59d2654e2247cd943844680b8238bbbba92a2d`；只发布大小/哈希/脱敏短行，不发布raw日志、UUID、序列、密钥或厂商原文 |
| validator | exit1缺`HOLD`，**非PASS**；真实后期fatal/预期panic收束，不写HOLD成功/cleanup全0，结论来自原始console的DM ioctl返回、F2FS挂载返回及fatal链 |

## 三、真实 DM 五张只读映射激活：逐项与严格限定

| 顺序/字段 | T61z原始证据 | 解释 |
|---|---|---|
| 取sysfs源号 | `[4.687345] T61Z: DM_SOURCE path=/sys/class/block/mmcblk0p38/dev open_ret=10 read_ret=6 accepted=1` | 真实打开/读取sysfs设备号文件，open返回fd10、read6字节、解析接受；不同于T61y硬编码179:38 |
| 采用的源 | `4.688531 source_dev=259:6 source=sysfs`；`4.689248 DM control /dev/mapper/control fd10` | 真实目标mmcblk0p38为259:6；真实DM控制fd10。与T61y recovery sysfs读数一致，说明ENXIO根因修在用户态参数而非伪装日志 |
| 五项目标 | 按序`system`→`vendor`→`product`→`odm`→`system_ext`，对应DM设备号64768、64769、64770、64771、64772 | 目标名/分配dev号逐一对应；CREATE成功只起点，本轮继续验证后续每步 |
| CREATE | 五项`DM_DEV_CREATE`全部`ret=0 errno=0` | 真实内核已建立五个设备项；不再只created5而后续全失败 |
| LOAD | 五项`DM_TABLE_LOAD`全部`ret=0 errno=0`，flags64；目标为只读dm-linear到raw super mmcblk0p38 | T61y五项目录项存在但LOAD全ret-6 ENXIO；T61z真实表已加载，修复实证成立；不据此推断上层文件系统内容或可挂载性 |
| RESUME | 五项`DM_DEV_SUSPEND`（resume路径）全部`ret=0 errno=0`，flags8225 | 表从加载推进到恢复/激活；描述flags原始读数，不将其误写系统挂起失败 |
| STATUS/VERIFY | 五项`DM_DEV_STATUS`全部`ret=0 errno=0`，flags33→`DM VERIFY ... active_ro=1 ... flags=33` | 真实查询确认active只读；日志无DM错误 |
| SUMMARY | **`[4.715350] DM_SUMMARY created=5 loaded=5 resumed=5 active_ro=5 expected=5`** | 最强摘要：T61y为created5 loaded0 resumed0 active_ro0 expected5；T61z五张全部成功激活为只读映射 |
| 是什么 | 真实内核device-mapper接受运行时sysfs源号生成five read-only dm-linear、均active_ro；是实机DM/tables/activation层面的硬进展 | 仍只是只读底层映射；没有写权限、不声称解密/文件系统校验/AVB/dm-verity/FBE成功，也不声称所有逻辑分区业务可用 |
| 不是什么 | outer探针在exec真实Android init前预建；是私有兼容桥，不是Android first-stage原生流程；无证据vold/fs_mgr打开/挂载任一dm设备 | 不能写“完整DM业务打通”“Android已通过DM挂载logical”“vold已消费这些映射”“完整Android启动”；后续需要独立上层消费者证据 |

### 3.1 与 T61y / T61x 的连续关系

- **T61y：** 真实CREATE5成功、LOAD全ENXIO，定位硬编码`179:38`与sysfs真实`259:6`不一致；vold本轮未再拒读/abort，`/data`也可挂载，但关键服务与lmkd仍终结。
- **T61z：** 只改源号来源，DEV_CREATE/LOAD/RESUME/STATUS全走通，五张active_ro；证明T61y ENXIO确实是可修的设备号参数问题，DM控制/linear内核能力真实可用。只读映射存在≠Android业务层实际使用；报告不将T61z恢复为T61w的vold空配置直接status25故事。
- **T61x：** 裸tmpfs xattr回读未使最终标签生效，T61z沿用T61y未定义T61U/LABEL，不将T61x改写成成功，也不在T61z本轮额外宣称完成标签修复。

## 四、vold、真实 `/data` 与再次写盘披露

| 项目 | T61z真机证据 | 边界 |
|---|---|---|
| 内核/用户态基座 | `#70`仍真实运行；T61V私有userdata链接8项保持；T61U不定义所以读取原厂fstab路径；早期七真实ext4全部rw/fsck成功 | T61y/T61z vold不再空配置立即No mount point失败；不证明vold实际读到了哪张dm映射，也不证明它与T61z探针有直接因果，只记录同轮行为 |
| vold状态 | 仅resize/loop等warnings；本轮无Permission denied、无SIGABRT；`vdc --wait cryptfs enablefilecrypto`启动pid70，`vdc: Waited 0ms for vold`，没有立即status25，也未见成功 | 0ms只证binder响应；不能写vold完全健康、卷管理/加密成功或vold已消费dm设备 |
| 真实fsck与写盘 | 真实`fsck.f2fs`再次运行并写回userdata元数据，Done约**3.596904 s**；随后F2FS `Mounted with checkpoint version = 18a466f2` | 确认不是只读实验；T61w/v/y已真实写盘，T61z再次写盘，可能改变恢复/加密/配额相关元数据；用户既有宽泛授权但绝不保证原厂加密/数据完整性/可恢复/全盘无损 |
| 告警仍存在 | F2FS `inline encryption not supported`、quota tracking类型0 `err=-3`等前序警告持续 | F2FS挂载成功不等于文件加密硬件能力/quota全部正常；不推断这些告警是当前唯一或精确阻断，也不写FBE全功能 |
| 真实/data最终挂载 | **`[12.148832] __mount(userdata→/data,f2fs)=0: Success`**；真实日志`/data is file encrypted`；late挂载成功 | 再次真机/data内核挂载成功并识别file encrypted；不等于CE已解锁、应用数据可读写验证、Android ready或稳定 |
| 写盘结论 | fsck真实写回元数据、/data真实使用，整轮非只读 | 不发布UUID/密钥/raw；不作全盘无损/数据恢复/原厂加密保持保证 |

## 五、关键新阻断：加密路径等待 keymaster/keystore，仍无解锁

| 时间/对象 | T61z原始脱敏证据 | 严格解释 |
|---|---|---|
| 加密启用服务 | `vdc --wait cryptfs enablefilecrypto` pid70真实启动，随后`Waited0ms for vold` | 没有T61w式立即status25，也未见加密成功/解锁完成；`0ms`不证明业务完成，内部精确等待点未由日志直接证明 |
| keystore2/beanpod真实启动 | `init: starting service 'keystore2'`、`vendor.keymaster-4-0-beanpod`真实启动请求 | 比只写“缺服务”更准确：init确实尝试启动，但启动请求/可执行存在不等于服务注册/初始化/常驻健康 |
| beanpod反复失败 | `vendor.keymaster-4-0-beanpod` pid49 exit status1约**12.164555**，之后pid74/87/101等反复exit1 | keymaster HAL未稳定提供；具体退出原因、TEE/trusty/驱动依赖待查，不写keymaster就绪或已修 |
| keymaster不可查询 | `hwservicemanager: Could not find 'android.hardware.keymaster@4.0::IKeymasterDevice/default'`反复出现 | Keymaster4.0默认实例未注册到可查询状态；不能完成密钥/文件加密启用闭环 |
| keystore2未注册 | `servicemanager`等待约1秒：`aidl/android.system.keystore2.IKeystoreService/default`，keystore2未注册 | Keystore2服务缺位；不证密钥生成、auth/加密解密或用户数据可用 |
| 既有非致命失败 | 初期`init: exec_start wait_for_keymaster ... Service not found` nonfatal；apex SEPolicy signature check失败等仍见 | 不将其单独写成致命根因或已修；保留真实失败/不充分信息，不宣称全绿 |
| 与vold关系 | vold未崩/无SIGABRT，cryptfs未立即失败，关键依赖持续缺位；vold似等待keymaster/keystore | **谨慎口径：** 可写加密路径不再立即No mount point失败而是等待关键服务；不可确定内部精确等待点、不可写加密启用成功/解锁/CE可用，也不可把DM active直接宣称为其唯一原因 |
| 后期终止 | `[临界] critical process 'lmkd' exited 4 times before boot completed`→InitFatalReboot signal6→Reboot ending→nested PIDNS映射SIGHUP终止inner→outer自身预期panic约**29.432103**`Comm:iS01 Not tainted … #70`，结束**29.495257** | lmkd关键失败是实际终止起点；不是vold SIGABRT、不是T61w enablefilecrypto立即status25、不是外层23 s窗口单纯到期（outer panic约29.432103仍早于T61w报告所述29.7量级截止，且此前真实critical lmkd失败→关机链已出现）；也不是稳定/成功解锁/硬件故障 |

## 六、仍非完整 Android：停止位置、方向与脱敏索引

| 项目 | 结论 |
|---|---|
| 实际进展 | 运行时sysfs `259:6`修复T61y参数错误；真实DM五张只读linear CREATE/LOAD/RESUME/STATUS全0，active_ro5；/data再次真实F2FS挂载Success且识别file encrypted、late成功；vold无拒读/无SIGABRT，cryptfs不再立即失败而是缺关键加密依赖等待 |
| 仍非成功 | 五张映射是pre-exec外层兼容桥，未证vold/fs_mgr打开/挂载任一DM设备、完整DM业务未打通；无解锁/CE可用/应用数据验证；beanpod/keystore2未注册、lmkd critical，outer预期panic；无zygote/SurfaceFlinger/bootanim实际starting证据，非稳定Android/UI |
| 下一步仅方向 | 排查vendor.keymaster-4-0-beanpod exit1根因、TEE/trusty等依赖，或评估更长等待窗口；**约31 s级watchdog风险需先验证**，不预写延长窗口就成功、不保证只解beanpod/TEE即可解锁/进框架/亮UI。任何后续真实测试仍受用户授权、透明写盘和脱敏边界约束 |
| 索引：构建 | `cce98f6…`→main`b9774e4…`；boot11362304 B SHA`3f928d71…e3d51d`；gzip24650 B SHA`de803589…804a07d4`；ELF66744 B SHA`34f98f62…daa2a98`；真机预测=实际回读`c5341668…74602951`；未发布二进制/raw |
| 索引：取证 | 20:43:54.878+08启动/断开约2.2 s/首见recovery约92.6 s，recovery/reboot_longkey,pstore空,boot保留c534…,恢复/守卫基线保持；expdb SHA`c7264350…a23bcb50c2`；console143,328 B/1641行SHA`ddc497ae…bbba92a2d`；validator exit1缺HOLD非PASS；最终uptime读数材料为7.41/6.57两值，报告不将其作为确定结论 |
| 索引：DM | `[4.687345]`open_ret10/read_ret6/accepted1→`4.688531`source_dev259:6/sysfs→`4.689248`control fd10；system64768/vendor64769/product64770/odm64771/system_ext64772；CREATE/LOAD/RESUME/STATUS全ret0 errno0；LOAD flags64,RESUME flags8225,STATUS flags33,active_ro1；`[4.715350]`created5 loaded5 resumed5 active_ro5 expected5。真实只读映射激活，非Android原生first-stage或上层已消费 |
| 索引：FS/终止 | `#70`,links8,T61U未定义；七ext4 rw/fsck保持；fsck.f2fs真实写回3.596904 s/checkpoint18a466f2；inlinecrypt/quota告警保留；`[12.148832]`__mount userdata→/data f2fs=0 Success/file encrypted/late succeeded；fsck再写真实userdata元数据、/data真实使用，不保原厂加密/完整性/可恢复；vold无拒读/无abort，cryptfs等待缺keystore2/keymaster4.0 beanpod反复exit1；lmkd critical→InitFatalReboot/SIGHUP→outer自身预期panic29.432103 Comm:iS01#70/end29.495257；无zygote/SF/bootanim实际starting |

**结论：T61z只把硬编码源dev改为运行时sysfs读取，就使真实内核接受五张只读dm-linear到raw super mmcblk0p38并全部CREATE/LOAD/RESUME/STATUS成功、active_ro=5，T61y ENXIO参数错误已实证跨过，是真实device-mapper层面的重要里程碑；但探针是outer在exec init前预建的兼容桥，不是Android first-stage原生流程，未证vold/fs_mgr实际打开或挂载任一DM设备，不能写完整DM业务打通。vold/加密路径不再立即缺挂载点失败，而是在keymaster4.0 beanpod反复exit1、keystore2未注册等依赖缺位中未完成解锁；/data再次真实F2FS挂载并再次fsck写盘已透明披露，不保证原厂加密/无损。最终lmkd critical→InitFatalReboot/SIGHUP→outer自身预期panic约29.432103 Comm:iS01#70，仍无zygote/SF/bootanim/UI或稳定Android证据。后续beanpod/TEE排查或更长窗口/31 s watchdog风险仅待验证方向，不预写成功。**
