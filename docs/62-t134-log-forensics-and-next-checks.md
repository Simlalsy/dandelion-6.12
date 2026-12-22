# T134 日志取证复盘：版本文件内容不符是直接阻断，仍未解锁或到达桌面

**记录日期：** 2026-12-22（UTC+8）。**性质：** 基于 T134 真机新取得日志的首轮离线复盘，不是解锁、修复或新硬件试验。**结论：** 真实 Android init 已推进到 `init_user0` 并留下更早的 Keymaster/Keystore 异常，但用户 0 未解锁，仍无 Zygote、SystemUI、SurfaceFlinger、bootanim 或可操作桌面。直接致命错误是 vold 的 `Version mismatch, expected 1 got …`；它比较的是**明文版本文件内容**，不是 bootloader、固件或加密 footer。原始 140724 B 日志、密钥/描述符、设备标识和已消耗 marker 均继续私有，本页只保留公开安全的摘要与证据边界。

## English abstract

**Scope and status.** Sanitized offline review of the 140724 B, 1580-record T134 hardware log. Raw log text, keys, descriptors, device identifiers and the consumed marker remain private. T134 remains observability only: Android 13 is not unlocked and not at a desktop.

**Findings.** The #134 banner is dated 2026-12-22 19:05:35 CST. T119 establishes eight read-only-origin COW targets dm-5…dm-12 at 4.535–4.775 s; the 20 s timer arms at 5.944 s and REAL_INIT_START follows at 5.946 s. Real `/system/bin/init` loads the original SELinux policy, reaches enforcing at 6.274241 s and second stage at 6.332 s. ext4 mounts on dm-5…dm-11 and F2FS `/data` on dm-12 succeed, but Zygote, SystemUI, SurfaceFlinger and bootanim are absent. No direct physical write or COW/guard bypass is observed; without block-level write counters, zero physical writes is not proven. Of eight AVCs, parent-domain tty/kmsg denials are expected and the kernel uplink still succeeds.

**Blockers and limits.** About 9.25 s `wait_for_keymaster` targets a missing service; default Keymaster HIDL and Keystore AIDL are undiscoverable at about 9.61 s and 9.72 s. `keystore2` calls `exit_group(1)` at 10.0516 s and exits 1 at 10.0628 s; `earlyBootEnded -129` is a real parallel anomaly without an internal cause in this log. At 10.578306 s vold compares the DE version file with plaintext ASCII `"1"` and gets one non-ASCII byte (withheld): `vdc` reports `EX_SERVICE_SPECIFIC`, status 25, then `init_user0_failed`; missing `para` only affects the later message attempt. The kernel timer actually runs around 27.6143 s, about 1.67 s late; complete uplink and automatic recovery are host evidence. The FBE read succeeds with `v1-4k`, `encrypted=1`, `layer=block`, `ctx-noprofile-ok`, but unauthenticated XTS cannot distinguish wrong key material/data from a fallback defect; master-key corruption is not established. `TEEI_BOOT_OK` is only framework success: 21 of 22 TA requests return firmware `ITEM_NOT_FOUND`, while HAL open and six invokes succeed. Missing firmware TA inventory remains a hypothesis. All next checks are plans only, with no new hardware authorization.

## 1. 取证口径与命名

- **记录规模。** 本地私有解码日志 140724 B，按记录头切分共 **1580 条**。下文时间若写 0.443 s、6.274241 s 等，均为内核单调秒，不是手机墙钟；banner 中的 2026-12-22 19:05:35 CST 才是启动时的墙上日期时间。
- **如何确认是 #134。** 日志明确含 Linux 6.12.97 的 `#134` banner；源文件甚至没有 `T134` 文本标签，却大量保留 `T133:`、`/dev/t133_return`、`T133: KERNEL_RETURN`。这些是继承自 T133 的驱动/监督者命名遗留，不能把本轮观察误归到上一轮；身份由 `#134`、当轮实验产物和新的 gate→真实 init 运行共同确认。
- **只作离线取证。** 本页归纳真实日志、本地源码/反汇编与静态提取件，不是新的真机试验。上行是有限尾部快照，可能裁去最早或整段记录；看不到某事件或某拒绝，不能自动证明它从未发生。

## 2. 真实启动进展：从内核计时器到 Android 二阶段

| 单调时间 | 真实日志中可公开的诊断摘要 | 能支持的结论 |
|---|---|---|
| 0.443 s | `/dev/t133_return` ready | 继承命名的单次内核回程计时器已 probe；不是到期。 |
| 4.535–4.775 s | T119 八路 `ro_origin` COW 建立，目标为 dm-5…dm-12 | 隔离快照先就绪，随后才进入当轮 gate 和真实 init。 |
| 5.944 s | `KERNEL_RETURN armed timeout_ms=20000`，预算 20000 ms | 名义 20 s 的一次性内核授权定时器已布防。 |
| 5.946 s | `REAL_INIT_START` | 开始执行真实 Android init，而非仅回程的 stub。 |
| 6.274241 s | SELinux 审计 `enforcing=1 old_enforcing=0` | 原厂策略已加载并切到强制模式；此前加载窗口结束后无 `setenforce 0`、停用或回退记录。 |
| 6.332 s | `init: init second stage started!` | 真实 `/system/bin/init` 从 first stage 进入 second stage。 |

- **真实用户态持续前进。** 随后 `apexd-bootstrap`、`linkerconfig`、`ueventd`、`logd`、`lmkd`、`servicemanager`/`hwservicemanager`/`vndservicemanager`、`vold` 等启动；`linkerconfig` 生成配置，`apexd-bootstrap` 激活平台 APEX 后退 0。日志中的可选 APEX 策略 zip 缺失、旧策略未知 class/permission、schedtune/task profile、部分 APEX 目录缺失等告警没有阻断这些步骤。
- **存储与用户态初始化确有推进。** 七个 ext4 分区由真实 init 以读写方式挂到 `/metadata`、`/cache` 和 `/mnt/vendor` 下五个目录，目标为 **dm-5…dm-11**；F2FS `/data` 随后成功挂到 **dm-12（COW）**，日志标识文件加密。`vold` 的 `markBootAttempt`、`prepareCheckpoint`、`enablefilecrypto` 等返回成功。`fsck.f2fs` 退出 8、部分 `e2fsck`/`restorecon` 告警真实存在，但挂载继续成功，属于非阻断告警，不是介质损坏或最终失败的证明。
- **仍未到达 Android 框架/桌面。** 整份日志没有 Zygote、SystemUI、SurfaceFlinger、bootanim 的实际启动证据。“挂载成功”“文件加密使能返回 0”“`TEEI_BOOT_OK`”均不能替代用户 0 解锁或桌面验证。

## 3. 隔离、SELinux 与写盘边界

- **COW 与挂载落点。** 早期五个规范根映射 dm-0…dm-4 是只读基线。T119 的八路 `ro_origin` COW 映射与真实 init 的 ext4/F2FS 读写挂载均在 **dm-5…dm-12**；未见对物理 mmc/system/userdata 的直接写入，也未见绕过 COW 或 T119 guard 的记录。但日志没有块级写计数，且有界尾部不能还原所有早期事件，故**不能证明物理写为零**或量化 COW 占用。
- **父监督者失声是预期的隔离边界。** enforcing 后，父域被拒读 `/dev/ttyGS0`、被拒写 `/dev/kmsg`；这使依赖父用户态实时代理的方案失声，不等于内核上行失败。最终是独立的内核定时器与内核 tty 上行交付完整帧，主机随后确认设备自动回 recovery；没有靠关闭 SELinux、改策略或父进程突破来取得日志。
- **AVC 全量对账。** 全部 8 条均为 `type=1400 denied`。其中 2 条在策略加载的 `permissive=1` 窗口内，仅记录父域读 `ttyGS0` 的告警；enforcing 后只有父域 3 条（1 条读 `ttyGS0`、2 条写 `/dev/kmsg`）及 3 条 init 对 vendor VoLTE 的 `volte_imcb_exec`、`volte_stack_exec`、`volte_ua_exec` 的 `file mounton`。后三条各阻断一次可选 bind mount，init 随后仍启动 vold 并走到 `init_user0`，日志不支持它们是失败原因。
- **策略证据限界。** 日志直接证明原策略加载并进入 enforcing，无 `setenforce 0` 或二次加载。静态提取的 vendor 策略件只作旁证，其已启用 capability 与日志内核对得上；日志没有实际加载策略文件的路径或哈希，不能据此断言加载的是哪个具体二进制字节，更不能把后续业务失败笼统归为“SELinux 拒绝”。

## 4. 真实用户态阻断顺序：先有并行异常，后有直接致命错

| 单调时间 | 脱敏后的事实 | 解释边界 |
|---|---|---|
| 约 9.25 s | init 执行 `exec_start wait_for_keymaster`，报 `Service not found` | 旧 vendor rc 的配置/衔接断点：所等 service 名不存在。是较早的可操作线索，不等于已证明唯一根因。 |
| 约 9.61 s | `hwservicemanager` 找不到默认 Keymaster 4.0 HIDL 接口 | Beanpod 进程已 start 不等于其已注册正确的 default HAL；此阶段默认接口尚不可用。 |
| 约 9.72 s | `servicemanager` 找不到默认 Keystore AIDL 接口 | `keystore2` 曾收到启动请求，但服务尚未成功发布/存活；随后还会主动退出。 |
| 10.0516 s | T117 捕获名为 `keystore2` 的可执行映像调用 `exit_group(1)` | 是进程主动以 1 退出，不是日志记录到 OOM、SIGKILL 或内核崩；轨迹只解出 linker 帧，缺少 Keystore 自身错误文本。 |
| 10.0628 s | init 记录 `keystore2` 以 status 1 退出；vold 报 `earlyBootEnded ... -129` | Keystore 提前退出是真实并行异常；-129 是 vold 观察到的通信失败，日志没有 Keystore 内部首因，不能反推断言其自身根因。 |
| 10.5366 s | init 启动 `vdc --wait cryptfs init_user0` | 进入直接决定本次 recovery 的加密用户 0 初始化链；此前 vold 仍能正常响应。 |
| 10.578306 s | vold：`Version mismatch, expected 1 got …`；`vdc` 报 `EX_SERVICE_SPECIFIC`，子命令退出 status 25 | `got` 是单个非 ASCII 字节，值不公开。25 是子进程退出状态，不是 errno；init 随即记录 `init_user0_failed` 并请求回 recovery。这是直接致命链。 |
| 失败之后 | 内层 init 写 bootloader message 时打不开 `/dev/block/platform/bootdevice/by-name/para`，随后 abort | `by-name/para` 在隔离命名空间缺失只使失败后的恢复消息路径再失败，不是 `init_user0` 起因，也不表示成功写入或消息已送达 bootloader。 |
| 约 27.6143 s | 最后记录：内核回程 work 真正开始执行 | 从布防到执行约 21.67 s，比名义 +20 s 晚约 1.67 s，证明该计时不是硬实时。日志到此为止；完整收帧与真机自动回 recovery 由主机侧证据确认，日志尾部之后的 dump、复位或 expdb 行为不从本日志外推。 |

## 5. 关键修正：`Version mismatch` 是版本文件内容不符

- **它比较的是什么。** Android `KeyStorage::retrieveKey` 读取 DE 用户密钥目录下的 `version` 文件；正常由 `storeKey` 写入的明文是单字节 ASCII `"1"`。日志显示 vold 实际读到 1 字节且长度正确，但内容不等于 `"1"`，于是报 expected 1。它不是 bootloader/固件版本检查，不是加密 footer 校验，也不是 Keystore 返回“版本号不对”。版本检查发生在读取其他密钥材料并调用 Keystore 解包/解密 key blob **之前**。
- **源码与反汇编核实。** `retrieveKey` 先整文件读入字符串；读失败有独立的 “Failed to read …” 分支，只有读取成功后才比较长度与 `"1"`。本次日志有 mismatch、没有读失败：排除了简单的“文件没读到/权限 EACCES 导致读失败”，直接问题是经内核 FBE 返回的明文内容错。SELinux 日志也无 vold/keystore2/fscrypt 相关 AVC；但不能由此排除隐藏的间接影响。
- **T97/T104 是读路径观测，不是修复。** 它们没有改密钥、IV 或磁盘数据；T97 只观测真实 vold 对一字节版本文件的加密读取。日志字段 `format=v1-4k`、`encrypted=1`、`layer=block`，以及 `io=ctx-noprofile-ok`：读取时已有 fscrypt context，块队列无原生 inline-crypto/ICE profile，走 `blk-crypto-fallback` 且正常完成回收，返回一字节给 vold。`layer=block` 只说明块层 inline-crypt 软件路径，不能证明物理硬件加密。
- **为何不能直接说“主密钥坏了”。** 内容使用 AES-256-XTS；XTS 不提供认证标签，解密“成功”不等于明文正确。错误密钥材料或派生、错误 nonce/tweak、旧状态/密文不配、错误密文块，或候选的软件回退/ARM64 实现缺陷，都可能无报错地返回随机样字节。现有日志只能确定“真实 V1-4k XTS 内容读取返回了错误明文”，**不能唯一归因错误密钥、旧数据或 ARM64 回退缺陷，也不能声称主密钥已损坏或 TEE 已证根因**。
- **配置与日志能说明到哪。** 配置中有 `CONFIG_FS_ENCRYPTION`、`CONFIG_FS_ENCRYPTION_INLINE_CRYPT`、`CONFIG_BLK_INLINE_ENCRYPTION_FALLBACK`、`CONFIG_CRYPTO_XTS`、`CONFIG_CRYPTO_AES_ARM64_CE_BLK`；日志存在 `blk-crypto-fallback` 相关提示，但没有记录最终选中的 XTS tfm driver，也没有该路径的目标 ARM64 已知答案结果。主机上的通用 XTS 合成测试通过，不等于目标 ARM64 CE/回退实跑正确。没有 `test_dummy` 等证据也不等于密钥来源已经查清。
- **与 Keystore 的关系。** `keystore2` 提前退出及 `earlyBootEnded -129` 是真实的并行异常，不能写成“不存在”。但本日志未给出它的内部错误，TEEI/Keymaster 异常与 vold 错字节的因果也未建立。即使版本文件比较通过，`retrieveKey` 后续仍需 Keystore 解密 key blob；Keystore 退出或其服务不可用可能成为第二道阻塞，越过版本检查不等于 `init_user0` 会成功。

## 6. TEEI 与 Keymaster：独立核对，不把“调用失败”泛化成通信全坏

- **`TEEI_BOOT_OK` 的语义。** 它只是主机侧 TEEI 框架/固件装载握手成功、初始化函数返回 0 的标记，随后才进入驱动 TA 加载循环。它不代表全部 TA 已加载，更不代表 Keymaster/Keystore 或 FBE 可用。
- **22 次请求如何组成。** 其中 21 项来自实际安装的 vendor `microtrust.rc`：16 个 `-r` 加 5 个 `-t`；`teei_daemon` ELF 在选项循环后又无条件追加内置的第 22 项，即 SPI 驱动 TA，最终为 17 个 `drv` 加 5 个 `ta`。不能把第 22 项误算成 rc 漏传或用户态清单凭空的错误。
- **前 21 项的回复是什么。** 全部为固件回复 `TEEC_ERROR_ITEM_NOT_FOUND`（`0xffff0008`，`origin=3`，来自真实 reply）。内核加载器把非零 OpenSession 结果统一折算成 `ret=-EIO`，日志才显示 `rc=-5`；`-5` 不是固件原始错误码，也不是主机 transport/解包失败。它表示固件 TEE 层按“项目未找到”拒绝，但不能仅凭此细分是 TA 清单缺失、版本/UUID 不匹配，还是固件查找依赖的资源不可得。
- **唯一成功槽的范围。** slot 22 的 `linked rc=0` 只说明该驱动 TA 的 OpenSession 与 driver-id 查询成功并登记到内核链表；不证明其业务功能健康，不能外推到前 21 个或用户态 Keymaster 服务。
- **HAL 实际有成功通信。** 与 Java/HIDL 默认服务“不可发现”并行的是，T105 观察到同一 Keymaster HAL 进程打开成功，并完成 6 次 invoke，回复均为 `rc=0 ret=0 origin=4`。`teei_daemon` 与 Beanpod 在捕获窗口内未见退出、重启或收信号记录。因此“TEE/Keymaster 通信全坏”不成立；这些成功也不证明 TA 全部正常、HIDL 已注册或密钥材料正确。
- **本地库存不是现机固件清单。** 提取的 vendor `thh/ta` 目录有 11 个 TA，但 rc 请求的 21 项不直接匹配这些文件名；daemon 内置的第 22 项 SPI 请求恰好匹配库存中的 1 个，另 10 个未被本轮 rc 请求。实际安全 OS/TEE 固件不在本地，vendor 目录不能代表固件内置清单。因此“固件缺 TA 或版本清单不匹配”只是应优先验证的假设，不能断言缺少某个具体文件或固件版本错配。
- **IRQ 154 不能当 TEE 通知。** GIC 警告出现在 `keystore2` 退出之后，属于中断域内无映射描述符的 WARNING，不执行对应业务 handler。TEEI `utos` 的原始中断号是 281/282，不是 154；日志没有证据把 154 归给 TEE。它与 slot 22 完成时间接近不足以建立因果，TEEI 异常与 vold 错字节的因果同样未建立。

## 7. 后续离线与诊断建议：只计划，尚未执行，也未获新授权

1. **先固定边界。** 后续无论离线分析还是另行授权的真机诊断，都以保留原策略/enforcing、COW 与物理存储只读边界为前提；不改删真实密钥或 version，不伪造 version，不绕过加密校验，不把 `init_user0` 改成成功。本报告不构成新的硬件写入或探测授权；此前已消耗 marker 继续私有、永久保留且不复用。
2. **先补隐私安全的 key 来源/新建访问只读元数据差分。** 目标是用脱敏枚举区分解包/取回的既有真实密钥与新生成或 dummy/test 路径、成功失败与必要长度，不导出 key、描述符、哈希或明文；真实 userdata 只读，需要写入的已知明文实验只在纯 RAM/丢弃式镜像或经另行授权的副本中做。先确定是否走了错误密钥代次，再谈其他分支。
3. **做目标 ARM64 的 XTS KAT 与纯 RAM F2FS 已知向量。** 用丢弃式密钥/合成镜像验证 V1-4k 在目标 CPU、实际软件算法路径的已知答案，或比较 inline-crypt fallback 与 fs-layer 对已知向量/已知密文的结果。主机通用测试或仅 QEMU TCG 通过不能代替目标 ARM64 CE 指令路径；这类实验不接触真实密钥数据。
4. **只有排除密钥来源后才做单变量定位 A/B。** 候选测试内核只设 `CONFIG_FS_ENCRYPTION_INLINE_CRYPT=n`，或在另行授权的只读 COW 路径测试不使用 inlinecrypt 挂载，保留软件 fscrypt、原策略、匹配的真实钥匙来源、enforcing、dm-12 与 COW，不改原始密文。它只用于区分软件回退/CE 路径，属于定位实验，**不是正式修复**；不得夸大为改一个 config 就能修好，更不能用禁用加密或伪造 version 取代修复根因。
5. **并行处理 Keystore 与 Keymaster 注册链。** 明面上先查旧 vendor rc 的 `wait_for_keymaster` 指向、默认 Keymaster HIDL 与 Keystore AIDL 的实例注册/启动时序，并取得 `keystore2` 自身退出原因；TEEI 方面只能在另行授权下核对现机实际安全 OS 固件的只读 TA 清单/版本，或做无敏感标识的差分。即使版本检查通过，仍需 Keystore 解密 key blob，可能还有第二阻塞。
6. **为真实回程留足余量。** 若另行授权继续真机诊断，必须按实测约 27.6 s 的延时与约 1.67 s 抖动预留主机接收/回程窗口，不能把名义 20 s 计时器当作硬实时保证，也不能仅凭日志尾部推断设备已经复位；本次完整收帧与自动回 recovery 的主机侧证据仍须与设备日志分开记账。
