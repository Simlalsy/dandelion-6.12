# T61x / T61y 真机报告 · 裸 tmpfs 标签读回不等于最终 SELinux 标签；真实 DM CREATE 五项成功但硬编码源设备号错误使 LOAD 全 ENXIO；vold 此次不再拒读/abort，仍因关键服务失败由 lmkd critical 终结

**本轮两项受控诊断各有明确结论。T61x 是负结果：私有 tmpfs fstab 的裸 xattr 能设置并原值读回，但加载策略后的 tmpfs `fs_use_trans` 仍按创建者 SID 决定最终标签，vold 依旧 Permission denied→空配置→缺 `/data` 卷项→`enablefilecrypto` status25→fatal；不能把 `set_ret=0/get_ret=34/value_match=1` 写成获得 `vendor_configs_file` 最终类型。T61y 则证明真实 Device Mapper 控制接口与 `DM_DEV_CREATE` 可用：五个只读线性映射全部 CREATE 成功，但 TABLE_LOAD 全部返回 `-6 ENXIO`，因为探针硬编码源设备 `179:38` 错误；目标机 sysfs 中 `mmcblk0p38` 实际是 `259:6`。这是源设备号参数错误，不是 DM 内核不支持；T61z 拟运行时读取 sysfs 精确 major:minor，尚待构建/真机，不预写成功。**

**T61y 还有两项必须准确区分的实机观察：** ① 它未定义 T61U/LABEL，vold 本轮不再出现 Permission denied/SIGABRT，仅见未知 resize flag 警告与 `vdc: Waited 0ms for vold`；`/data` 再次真实内核实测挂载成功、fsck.f2fs 再次写盘，`cryptfs enablefilecrypto` 没有像 T61w 那样立即失败，但持续缺 keymaster/keystore，vold 似乎在等待它们，最终 lmkd critical exited4→InitFatalReboot/SIGHUP→outer panic29.328162。**vold 未崩溃不等于完全健康、加密成功或 Android ready。** ② 实际 boot 分区回读与预测不一致：候选正确覆盖前11,360,256字节，但上轮更长 T61x 候选遗留末尾2048字节，所以实际整分区SHA是 `ef21f530…9691`，不是预测 `ac3f…`；不隐瞒、不把actual写成predicted，恢复原厂可清残留。无zygote/SF实际starting证据，T61y只推进到关键服务等待/lmkd失败，不是完整启动/UI成功。

## 一、两项实验一句话对照

| 项目 | T61x：私有标签负结果 | T61y：只读 DM-linear 正/负诊断 |
|---|---|---|
| 源码基线 | `6d5e5a6…`基于内建F2FS安全xattr/XTS的`#70` | `ef708a1…`基于同一`#70`；两提交均已推main`c76680f…` |
| 本轮新增 | 尝试给私有过滤fstab设置标签并回读；未改变真实vendor/策略/根文件系统 | 外层探针建五个只读DM-linear映射；未打开inlinecrypt/quota等新配置，不改真实分区内容 |
| 最硬成功证据 | 真机`T61X set_ret=0 errno=0 set_nul=1 get_len=34 get_ret=34 value_match=1`；T61U过滤11972→10509/bind0保持 | 向真实`/dev/mapper/control`发ioctl：五项`DM_DEV_CREATE`全部ret0 errno0，dev64768..64772 flags0 |
| 关键失败 | vold仍`ReadFstabFromFile(...fstab.mt6765): Permission denied`→空配置；裸xattr未被tmpfs最终标签采用 | 五项目录项虽创建，`DM_TABLE_LOAD`全部ret-6 ENXIO flags1；内核linear Device lookup failed(-ENXIO)；DM_SUMMARY created5 loaded0 resumed0 active_ro0 expected5 |
| 直接原因 | tmpfs `fs_use_trans`加载后仍按创建者SID；裸xattr存储读回≠SELinux类型转换生效 | 硬编码源`179:38`错误；recovery sysfs实际mmcblk0p38=`259:6` size9437184 sectors；不是DM不支持或真实分区不存在 |
| 对Android实际阶段 | 仍回到T61w式vold空配置/缺卷项→cryptfs enablefilecrypto status25→fatal→outer panic10.922720 Comm:iS01 | `/data`再次真实内核挂载成功、F2FS checkpoint18a466ef、late3805ms succeeded；vold未SIGABRT/未立即cryptfs status25，但waited0ms后缺keymaster/keystore，最终lmkd critical27.131111→InitFatalReboot→outer panic29.328162 Comm:iS01#70 |
| 能/不能外推 | 只证裸xattr存储读回；不证最终标签、不证vold读到过滤fstab | 只证CREATE接口/设备号分配成功，不证loaded/resumed/active只读业务映射；vold行为改善仅是配置层不再Permission denied的方向证据，无明确解析logical成功行；非完整Android/加密成功 |
| 下一步 | 标签必须由实际SELinux/fs策略生效，不能再看裸xattr自检就宣称可读替换 | T61z拟从sysfs动态读真实major:minor重建，尚待独立构建/真机，不预写成功，也不保证修设备号就解决后续keymaster/keystore/加密/服务问题 |

## 二、T61x：裸 xattr 回读自检成功，最终标签仍失败

| 项目 | T61x真机证据/边界 |
|---|---|
| 候选/取证 | `boot-t61x-labeled-fstab.img`11,362,304 B，SHA-256前缀`244ce4b7…`；gzip 24,681 B，前缀`eb484fdc…`；完整设备回读 `5ce21c6942694822dfeb25e77470ad8cbe6b0d8a8ea7f2d52989d92bd87cd58e`。私有expdb摘要前缀`8c645b1e…`；console125,957 B/1452行，前缀`c7ce3a5a…`；validator exit1缺`HOLD`非PASS。证据仅提供部分SHA前缀者按前缀如实记录，不补造其余字符 |
| 原始标签探针 | `T61X set_ret=0 errno=0 set_nul=1 get_len=34 get_ret=34 value_match=1`：用户态设置请求成功、读取长度34且值匹配；这是探针原始xattr存储/读回层面成功 |
| 过滤基座保持 | T61U私有过滤仍11972→10509、bind0；这只说明过滤写副本动作保持，不说明vold读到 |
| vold真实行为 | 仍`ReadFstabFromFile('/vendor/etc/fstab.mt6765'): Permission denied`；继续空配置，`vold: No mount point entry for /data`；`vdc cryptfs enablefilecrypto` status25；init Exec失败触发恢复/fatal；outer panic约10.922720，`Comm:iS01` |
| SELinux解释 | tmpfs加载策略后按`fs_use_trans`规则仍取任务/创建者SID上下文，裸`security.selinux` xattr可存可读不等于内核在inode安全查询中采用该值；vold仍拒读是直接实证。报告不发布安全标签原文以外的策略/原始日志，不把裸xattr值匹配写为最终类型转换或可读替换成功 |
| 结论 | T61x是有价值的负对照：仅设置裸xattr无法跨过vold可读配置阻断；仍未启用真实可读替换、未解锁加密、未到完整Android/UI；后续须让实际SELinux策略/标签/文件系统语义生效，而非只验getxattr |

## 三、T61y：真实 DM 控制接口与 CREATE 五项成功

| 项目 | T61y真机证据/说明 |
|---|---|
| 源码与产物 | `ef708a1…`，未定义T61U/LABEL；`boot-t61y-dm-linear-readonly.img`11,360,256 B，SHA-256前缀`204cb076…`；完整actual设备回读见下 |
| 真实控制接口 | 打开`/dev/mapper/control`得到fd10；通过真实ioctl与内核DM通信，非仅编译链接符号或以文件冒充映射 |
| CREATE | 五个目标名`system`/`vendor`/`product`/`odm`/`system_ext`的`DM_DEV_CREATE`全部`ret=0 errno=0`；设备号范围64768..64772、flags0。真实DM已创建设备项并分配编号 |
| TABLE_LOAD | 五个`DM_TABLE_LOAD`全部`ret=-6`（ENXIO）、flags1；内核`device-mapper: table:253:0..4 linear: Device lookup failed(-ENXIO)`；没有一张表加载成功 |
| SUMMARY/业务状态 | `DM_SUMMARY created=5 loaded=0 resumed=0 active_ro=0 expected=5`；create-only名称存在即使inactive，不能把五个名字写成五张active只读映射；未达到resume/active/挂载logical业务功能，不证Android逻辑分区已可用 |
| 根因：硬编码源设备号错 | 探针参数硬编码`179:38`；recovery侧只读sysfs实证`/sys/class/block/mmcblk0p38/dev`为`259:6`，size9437184 sectors；userdata `mmcblk0p41`为`259:9`、size230778847 sectors。内核按给定旧/错误dev查找linear backing失败，返回ENXIO与设备号参数不匹配直接吻合 |
| 严格归因 | 这是用户态构造DM源设备参数错误，不是内核未启用DM、不支持linear或真实backing不存在；CREATE成功本身证DM控制路径真实工作，LOAD失败限制在表参数/dev解析阶段 |
| T61z边界 | 计划运行时读sysfs取得精确major:minor，避免硬编码；尚待构建、产物验证、真机独立证据，本报告不预写创建/加载/激活/挂载/加密成功，也不保证仅改dev号就足够 |

### 3.1 boot 回读不一致与残留清理事实

- **实际回读：** `ef21f53062e7a9702938f27d78bc26c96c9bbd44163ca4b62d00895d209d9691`，保留T61y实际boot；recovery/vbmeta原基线、pstore空。
- **不一致原因：** T61y候选11,360,256 B正确写入boot前缀；上一轮T61x候选较长（11,362,304 B），末尾多2048 B残留在boot尾部未被较短候选覆盖，所以完整分区摘要不是预期`ac3f…`，而是实际`ef21…`。报告明确记录预测与实际不一致，不把`ef21…`冒充预测、不隐瞒残留，也不写成boot损坏/候选前段错误。
- **可恢复性：** 恢复原厂boot镜像可清除这2048 B残留；本轮没有执行回滚或ADB操作。保留下来的实际boot是上述混合尾部状态，不影响从正确前11,360,256 B运行T61y内核探针的日志事实，但后续比较必须用实际哈希，不能假称整分区等于候选。

## 四、T61y 真机：/data再次真实挂载与 fsck写盘

| 项目 | T61y原始脱敏证据 | 边界 |
|---|---|---|
| 配置层行为变化 | T61y未定义T61U/LABEL；vold未再Permission denied、无SIGABRT；只见unknown flag resize等警告及`vdc: Waited 0ms for vold` | 方向性说明不再走T61x空配置拒读路径；0ms只证binder响应，不等于加密/卷管理完成 |
| 真实fsck及写盘 | 真实`fsck.f2fs`运行并写回真实userdata元数据，约3.584207 s完成；checkpoint推进到`18a466ef` | 再次确认不是只读探针；T61w已真实写盘，T61y又运行写盘，可能影响恢复/加密/配额元数据，不保证原厂加密/数据无损/可恢复 |
| 真实/data挂载 | F2FS checkpoint`18a466ef`；约12.034613 `__mount(userdata,target=/data,type=f2fs)=0: Success`；识别`/data is file encrypted` | 延续T61w新#70内核真实/data挂载成功，不是T61v EOPNOTSUPP；挂载成功≠CE已解锁、应用数据可读写验证或Android ready |
| late挂载结果 | `mount_all … --late`约3805 ms `succeeded` | 真实晚期文件系统动作成功；仍quota/inline-encrypt等前轮警告边界保留，不能写全部数据功能正常 |
| vold/加密观察 | `vdc cryptfs enablefilecrypto`没有像T61w立即返回status25失败；随后持续缺keymaster/keystore，vold似乎等待 | 没有明确加密启用成功日志；不把“未立即失败”写成enablefilecrypto成功、FBE端到端完成或vold全健康 |

## 五、T61y 后期等待关键服务、lmkd critical 与最终终止

| 项目 | T61y证据 | 解释 |
|---|---|---|
| keymaster缺失 | 日志持续`hwservicemanager: Could not find 'android.hardware.keymaster@4.0::IKeymasterDevice/default'`；vendor.keymaster pid49/74/87/101多次exit1 | 关键HAL未就绪/反复失败，与vold等待加密依赖一致；启动请求或重试不证服务健康 |
| keystore缺失 | `servicemanager`等日志缺`android.system.keystore2.IKeystoreService/default`等AIDL服务 | Keystore2未注册到可查询状态，不证密钥/文件加密功能可用；不发布key/策略/UUID原文 |
| vold状态 | 未SIGABRT，`vdc Waited0ms for vold`，似乎等待keystore/keymaster；没有完成enablefilecrypto的正向日志 | 可以写本轮vold未崩溃/未立即失败，不能写vold完全健康、加密成功或所有卷管理正常 |
| lmkd关键退出 | `[27.131111]`记录`critical process 'lmkd' exited 4 times before boot completed`；此前lmkd多次exit status0 | exit0不证健康；达到critical阈值触发后续初始化失败链，是实际终止起点 |
| 终止链 | lmkd critical→InitFatalReboot signal6→Reboot ending/nested PIDNS重启映射SIGHUP终止inner→outer自身exit0预期panic约`29.328162`，`Comm:iS01 Not tainted … #70` | 本轮不是vold SIGABRT、不是vold-failed旧链、不是T61x式cryptfs status25立即失败、也不是普通inner正常退出/稳定；SIGHUP与预期panic为诊断收束；非完整Android/zygote/SF/bootanim/UI证据 |
| 无框架成功 | 日志无zygote或SurfaceFlinger实际starting；T61y主要推进到加密依赖等待/lmkd失败 | T61v旧#69的SF请求绝不回填T61y；请求/拉起存在也不证HAL就绪、SF完成或UI显示 |
| 取证摘要 | 私有expdb-after-t61y SHA-256 `34e500738876091830e4cbe6ac96688e185012099988fe67429bb25d4070aed6`；console142,724 B/1634行，SHA前缀`b16ed7eb…`；validator exit1缺HOLD非PASS；boot retained actual`ef21…`，recovery/vbmeta基线，pstore空 | 仅哈希/大小/脱敏短行，不发布原始console/expdb/UUID/序列/raw或二进制 |

## 六、结论、证据索引与不预写事项

- **T61x：** 裸xattr设置/读回值自检成功，但tmpfs最终SELinux标签仍取创建者SID→vold Permission denied→空配置→缺/data卷项→cryptfs enablefilecrypto status25→fatal/outer panic10.922720 Comm:iS01。只证裸存储，不证最终标签，非可读替换成功。
- **T61y DM：** 真实control fd10；CREATE5/5 ret0 errno0 dev64768..64772 flags0；LOAD5/5 ret-6 ENXIO flags1；SUMMARY created5/loaded0/resumed0/active_ro0/expected5。根因硬编码179:38 vs sysfs真实mmcblk0p38=259:6；不是DM不支持；不夸大create inactive为业务映射成功。
- **T61y data/vold：** 实际boot回读`ef21…`与预测`ac3f…`不一致只因T61x更长候选残留2048 B，透明披露、原厂可清；/data再次真实F2FS挂载Success12.034613、fsck写盘3.584207 s、late3805ms succeeded，vold无Permission denied/无SIGABRT但等待缺keymaster/keystore，不写加密成功/全健康；最终lmkd critical27.131111→InitFatalReboot/SIGHUP→outer panic29.328162 Comm:iS01#70，无zygote/SF实际starting。
- **后续：** T61z动态sysfs精确dev号仅拟议待验证，不预写其构建/上机/映射/加密成功；真实fsck再次写盘与/data实际使用透明披露，无原厂加密/数据无损/可恢复保证；不发布raw/serial/UUID。

**总结：T61x证明“裸xattr能读回”远不等于“SELinux最终标签生效”；T61y证明“真实DM CREATE成功”也不等于“表已加载/激活”。两者把阻断精确缩小：一边仍须真实可被vold采纳的标签/策略语义，另一边LOAD ENXIO已定位为硬编码179:38而sysfs真实259:6的设备号参数错误，T61z动态读取待验证。T61y较早vold行为改善与/data真实挂载、加密依赖等待是实证，但LOAD全失败、keymaster/keystore缺失、lmkd critical与outer iS01预期panic29.328162同样真实；仍非完整Android/加密成功/UI/稳定。**
