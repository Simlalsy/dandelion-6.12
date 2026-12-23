# T139 真机工程报告：1 GiB RAM COW 内真实格式化与加密初始化成功，显示/HAL/vold 出现新 SIGABRT，且上行仅部分可读

**记录日期：** 2026-12-22（UTC+8）。**性质：** 经记录为 `authorized_by_user=true` 的独立一轮 T139 真机诊断运行及只读离线核对。**结论：** 在隔离的临时 RAM COW `/data` 内，真机实际执行 `make_f2fs` 并成功退出 0；真实 Android init 随后挂载新 F2FS，`vdc ... init_user0` 退出 0，keystore2 存活到关机清理时的 SIGTERM，zygote、SurfaceFlinger、HWComposer 等进入启动阶段。这跨过了 T137/T138 的旧数据/旧密钥域阻断，是强硬件 A/B 证据，**但不等于修复了 FBE、解锁了设备、持久重建了 `/data` 或到达桌面**。系统随后出现 `vendor.media.omx`、`vendor.hwcomposer-2-1`、`vold` 三个 signal 6 报告；init 最后以 `reboot,vold-failed` 进入用户态关机。TEEI 的 22 次加载请求、21 次失败仍存在，但 Keymaster 底层调用实际返回成功、加密初始化实际通过，所以该计数不再是当前阻断。上行捕获**完整性失败**：声明 196526 B，只能得到启发式部分解码；旧 host 的退出 0 只代表握手与看到 `LOG_END`，绝不是 CRC 通过。内核定时器在 **68.581896 s** 触发返回；自动回到 recovery 后，另行回滚的回读与写前 `#118` 基线逐字节相同。原始捕获、镜像、ELF、ramdisk、marker 内容及私有主机记录均未发布。

## English abstract

T139 is an authorized one-shot hardware experiment that keeps the expanded-COW kernel and T139 supervisor in RAM, exposes a sparse 1 GiB `ram8` only through `dm-12`/`userdata`, and runs the real Android `make_f2fs` before starting the real init. The kernel-side records on surviving, intact decoded blocks show `FRESH_MKFS_BEGIN` at 6.631571 s, `FRESH_MKFS_DONE` with `exited=1 code=0 signal=0` at 9.480292 s, F2FS mounted at 13.051322 s, and `init_user0` exited with status 0 at 14.574255 s. keystore2 (pid 52) remained alive through crypto setup and received signal 15 only during orderly shutdown at 22.998749 s. These positive observations support the previous old-data/key state as the earlier blocker; they do not establish a permanent FBE repair or a desktop. Later, init reports signal 6 for `vendor.media.omx` (pid 218) at 21.604792 s, `vendor.hwcomposer-2-1` (pid 118) at 22.544448 s, and `vold` (pid 37) at 22.809486 s, followed by `reboot,vold-failed`. These are receiver-side init reports, not captured user-space panic text or proof of a particular sender, thread, or TEEI causal path; vold's signal 6 may be secondary to the concurrent `abort_fuse`/framework teardown and remains unresolved. The TEEI load count is still 22 requests/21 failures, while 24 observed T105 Keymaster replies returned `rc=0 ret=0x0` and the crypto initialization completed. The private ASCII uplink is not a verified full frame: its declared 196526 B is represented by 767 data lines, including one malformed 513-character line and a net shortage equivalent to one missing 256-byte chunk. Whole-frame hex decoding and CRC verification are impossible; the stored partial decode is a reproducible heuristic, not an original authenticated frame. The T133 kernel timer fired at 68.581896 s, the phone was independently observed in recovery, and rollback readback exactly matched the pre-write backup SHA-256 `a5b482…07cc2`. Further hardware work needs new authorization, a new identity and a new one-time marker.

## 1. 问题、实验变量与结论边界

- **此前的硬件事实。** [T137 报告](66-t137-hardware-sigabrt-and-key-events.md)在损坏上行的未损坏行中观测到 Keymaster/Keystore 侧的 SIGABRT；[T138 报告](67-t138-hardware-crashlog-and-devnull-fix.md)在已验证完整的上行中确认私有 `/dev/null` 权限修复生效，但 keystore2 仍早崩，vold 报明文 `Version mismatch, expected 1 got 0x91`，`init_user0` 退 25，没有到达可用的加密 user 0 或桌面。T137/T138 都保留了私有 RAM COW 隔离和只读 origin 路线。
- **T139 改变的关键变量。** 不再拿旧 userdata/旧密钥域直接做首次加密初始化，而是在已有八路快照隔离中，仅把 dm-12/userdata 的后端扩为独立的稀疏 `ram8` 名义 1 GiB；在启动真实 Android init 之前，由监督器 `fork/exec` 真实 `/system/bin/make_f2fs`，仅当 formatter 正常退出 0 才继续启动真实 `/system/bin/init`。所有写入仍落 RAM COW；不格式化物理 userdata，不改原盘密钥、fbe/version/enforcing，不改变 recovery/vbmeta。QEMU 的 formatter、挂载、写读和满容量实验是设计依据，不能代替下面的真机结果；真机结果也只是一次有限预算运行，不是桌面保证或容量充分性证明。
- **本报告回答什么。** ① 真实 formatter、新 `/data` 的 F2FS 与 file-based crypto 初始化能否在真机完成？② 若能，系统推进到哪、停在哪里？③ TEEI/Keymaster、keystore2、vold 的现象如何变化？④ 返回 recovery 与恢复 boot 是否实际发生？⑤ 哪些结论被取证损坏或观察边界限制？
- **不声称什么。** “加密初始化成功”不等于 FBE 已被修复或 keymaster 所有功能无错；“服务启动数秒”不等于界面可见、boot completed 或桌面；“init 收到 signal 6”不等于已取得该进程的 panic/FATAL 文本、具体发送者、线程或根因；“时间上先后相邻”不等于已证因果。所有未出现都只相对于**幸存解码文本**，不是相对于可能含丢失块的原始全帧。

## 2. 证据来源与可复现性

本报告只读取私有移交底稿及以下机器记录/产物；原始 ASCII 捕获、部分解码全文、镜像、ELF、ramdisk、串口跟踪全文、marker 内容及其哈希不进入 Git。

| 私有证据或产物 | 只读核对结果 | 用途 |
|---|---|---|
| `T139-HANDOFF.md` | 主代理移交底稿 | 实验设计、授权、记录解释；与下列原始记录交叉核对 |
| `t139-hardware/flash-record.json` | `round=T139`、`authorized_by_user=true`，含写入、配对、完整性摘要与回滚汇总 | 运行主记录 |
| `t139-hardware/rollback-record.json` | `exact_backup_match=true`、`staging_removed_on_phone=true`，设备在 recovery、电量 93 | 恢复结果 |
| `t139-hardware/capture-integrity.json` | `integrity_verified=false`、`end_marker_seen=true`、`host_old_parser_exit=0` | 捕获有限性 |
| `t139-hardware/uplink-ascii.txt` | 393368 B，SHA-256 `d2bbac3e4f54019c674f0222c7e8a77122ddf7d7808417073ada226a7e9181bf` | 私有原始 ASCII 捕获；本报告独立做字节/行长统计，不公开全文 |
| `t139-hardware/decoded-t139-partial.bin` | 196259 B，SHA-256 `0873c86be852788fa8dfd13e0b9ceba16b3e595cc23c10ff717b8ff99fe9defa` | 已由本报告独立复现的启发式部分文本；不是认证过的原始全帧 |
| `t139-device/{t139hw-init,t139hw-ramdisk.cpio.gz,freshdata.inc,pack_t139.py}` 与 `t139-fresh-data/*` | 只读核对身份/参数、打包清单和产物哈希 | 身份、构建与 hook 的静态佐证，不是另行上机 |
| `host-trace.log`、`reboot-trigger.json`、`host-pair-stdout.txt` | 只提取时间、次数与状态；主机跟踪 63830 B，SHA-256 `ede341d4266c79c6e42efcbedd63fba9f16f81d5213bce5f31aeb5a16387bbed` | 单次握手和捕获收尾；不复制全文 |
| `pre-t139-boot.img`、`post-write-t139-readback.img`、`rollback-readback.img` | 各 67,108,864 B；本报告重新计算整文件/前缀/尾段哈希并比较字节 | 写入范围、运行态回读、回滚（不提交镜像） |

本报告没有运行 ADB、串口、刷写、重启或任何设备输入；只读核对私有文件与仓库文档。下面“本次”如无特别说明，指本报告对已有证据的独立复算，而非再次上机。

## 3. 最终身份、内核与候选产物

- **这是新的 T139 身份。** `pack-verified.json` 记 `protocol=T139`、`serial=DAND139SIGKEY`；最终 init ELF 中实际存在 `DAND139SIGKEY`、`T139 Signal Key Probe`、`/usb_gadget/t139`、`T139 READY `、`T139 GO `、`T139 ACCEPT `、`T139 RECOVER ` 等标记，不含 `DAND137SIGKEY`/`DAND138SIGKEY`。它没有复用旧轮身份或已消耗 marker。探针/帧标签中仍可见继承的 `T136 sig`、`T135K`、`T134 LOG_BEGIN/END`；这些是代码或线协议命名，不代表身份未更换。
- **内核是单独的 expanded-COW 构建。** `pack_t139.py` 对解压内核检查 `Linux version 6.12.97`、`#138 SMP PREEMPT`，要求存在 T136 信号格式、T135K 等探针，并明确要求**不含 `T138W`**。所以 T139 与 T138 的 panic-probe 内核哈希不同；不能把本轮没有 `T138W` 输出解释成该探针在真机再次得到零条。幸存文本中 `CPU: 0 UID: 0 PID: 0 Comm: swapper/0 Not tainted 6.12.97-gf9211ef4472f-dirty #138` 与构建目标相符，但部分文本开头没有内核 banner，不据此声称看到了完整 banner。
- **实际只读重算的哈希（不上传二进制）：**

| 私有产物 | 字节数 | SHA-256 | 说明 |
|---|---:|---|---|
| T139 expanded-COW 内核 `cow-expand/kernel/Image.gz` | 11,577,030 | `1a7015e7e37d1c43e4b7183f2b9c468d635a87496b9b53b00bedeccfa12d5221` | `#138` 构建；不同于 T138 `eaef…` panic-probe |
| 最终 T139 硬件 init `t139-device/t139hw-init` | 82,152 | `5cdbe6123e00d62d9d4b90773716edc49caa63ca9d4c4ecaf62bb170d299f4bb` | 含新身份、devnull 修复与 fresh-data hook |
| 最终 T139 ramdisk `t139hw-ramdisk.cpio.gz` | 33,522 | `e7dcd9a4da8ebe137ac34a5e09465458838573c87d4302fdec9a6ef181cc334e` | 与打包清单一致 |
| 待写短候选 `out/t139-fresh-data/t139-fresh-data-boot.img` | 11,743,232 | `84bfd68e9dcffb257930cffca90f3ef12ad5f0bd40bd887db121d7b58bd55ae6` | 只占 boot 前缀；尾部取写前备份 |

`pack-verified.json` 的 `hardware_tested:false` 是打包时的预检状态，其 `devnull_fix:true`、`fresh_mkfs_hook:true`、`panic_probe:false`、`timer_ms:60000` 是候选配置。真正是否执行以第 7 节真机记录为准。监督器 `freshdata.inc` 中的实际参数为 `make_f2fs -f -g android -O project_quota,extra_attr /dev/block/platform/bootdevice/by-name/userdata 28847355`；它等待子进程，异常则 `exit_group(70)`，成功才继续 exec 真实 init。上文静态核对仅佐证二进制身份、参数和设计，不能替代运行记录。

## 4. 授权、新一次性 marker 与单次握手

- **授权与消费。** `flash-record.json` 记 `authorized_by_user=true`、`round=T139`。用户授权本轮刷写并要求自行回 recovery；授权针对该轮，不是对未来轮次、延长实验或复用旧 marker 的许可。新 T139 一次性 marker 在运行前不存在，主机脚本以独占 `CreateNew`／`WriteThrough` 新建，本地跟踪顺序为 `marker_committed` 后才有唯一一次 `go_sent_once`；运行后文件仍在私有主机目录，属于已消耗保留状态。**其字节内容、哈希及私有跟踪全文不在本报告或 Git 中出现；它永不复用。**
- **主机实际枚举与握手。** 主机解析到新 T139 复合设备实例 `USB\VID_1D6B&PID_0104\DAND139SIGKEY` 的接口路径并使用 **COM17**。同一会话校验 `T139 READY <32hex nonce>`、复核身份/端口，持久提交 marker 后仅发送一次 `T139 GO <nonce>`，收到匹配的 `T139 ACCEPT <nonce>`。stdout 为 `T139: accepted; consumed.`，配对退出码 0。这里不公开 nonce 或 marker。

| 主机本地时间（UTC+8，由自跟踪 UTC 换算） | 主机事件 | 结果/边界 |
|---|---|---|
| 23:27:27.533 | `session_start` | 开始等待新设备 |
| 23:27:42.382 | 单次重启触发（`reboot_sent_local`） | `single_reboot=true`、`marker_existed_before=false` |
| 23:27:55.596 / .612 | 解析到 COM17；打开端口 | 各一次 |
| 23:27:55.631 / .690 | `ready_valid`；`identity_rechecked` | 各一次 |
| 23:27:55.707 / .714 | `marker_committed`；`go_sent_once` | 各一次；顺序不可倒置 |
| 23:27:55.741 | `accept_valid` | 匹配的一次接受 |
| 23:28:57.825 / .828 | 旧 host 记 `uplink_capture bytes=393368 complete=True elapsed_ms=62076`；`uplink_end_seen=True` | 标志只说明旧解析器结束读取；**不认证长度、无丢块或 CRC** |

这是单次身份校验、单次 GO、单次 ACCEPT；跟踪未见重放或额外 `RECOVER` 输入。主机与设备计时器不是同一时钟，不能把主机 UTC 与内核秒数精确相减当传播时延。

## 5. 仅写 boot 前缀、回读与恢复

- **写入范围与保护。** `remote_prefix_blocks=5734`、`block_bytes=2048`，即只写候选的 11,743,232 B；64 MiB boot 的剩余 55,365,632 B 应保持写前备份。`recovery` 哈希 `4d39e59f4585e7bbfc846631ccb45b5bb116a2d551744c3e89f6560f484bd551` 与 `vbmeta` 哈希 `0038b749ffee172a32bdb03e52804ba4507ce072cac36f9a63d5adfa7c76a606` 在写前与恢复后记录一致；本报告未重刷或读取手机分区，只核对移交记录与镜像副本。
- **本报告独立读取三个 64 MiB 文件并复算：**

| 对象（私有副本） | 实际 SHA-256 | 独立比较结果 |
|---|---|---|
| 写前备份 `pre-t139-boot.img` | `a5b48238063d570676eeaa254198e017f6e2966a625920b45e4f7b66d2907cc2` | #118 基线 |
| 写后回读 `post-write-t139-readback.img` | `1b9319cead4054bc5c8546e4302d4f3e51992949abb829e73ba3598d35401dc9` | 前 11,743,232 B 的 SHA-256 为 `84bfd68e…55ae6`，与实际候选一致；后 55,365,632 B 与写前备份逐字节相同 |
| 恢复后回读 `rollback-readback.img` | `a5b48238063d570676eeaa254198e017f6e2966a625920b45e4f7b66d2907cc2` | 与写前备份逐字节相同，不只是同哈希记录 |

- **自动回程与另行回滚分开。** T133 内核定时器自动把运行带回了 recovery；移交记录与主代理的独立 ADB 核验显示其回到 `ro.bootmode=recovery`、设备仍为 dandelion、电量 93。之后另行恢复写前 boot，回读精确等于基线，记录 `exact_backup_match=true`、`staging_removed_on_phone=true`。`rollback-record.json` 本身不含时刻或命令全文，本报告不虚构这些细节；不把“内核自动回 recovery”写成“内核自动恢复了 boot”。RAM COW 是瞬态，重启后新 `/data` 不保留；回到 recovery 的 boot 是基线镜像，不是 T139 候选。

## 6. 上行完整性：失败，只得到启发式部分，不是完整原帧

### 6.1 独立字节/结构复算

| 检查项 | 观测 |
|---|---|
| 原始 ASCII 捕获 | **393,368 B**，纯 ASCII，仅 LF 分行；769 个非空记录（末尾另有空段），无 CR/NUL |
| 帧界 | 首条 `T134 LOG_BEGIN 196526 d1fd3305`；末条 `T134 LOG_END 196526 d1fd3305`；长度/CRC 字段首尾相同，但只是声明，标签是继承的 T134 |
| 数据行 | 共 **767 条**：765 条×512 字符、**1 条×513 字符**、1 条×348 字符；全部只含合法小写十六进制符号 |
| 应有数据行 | 声明 payload 196,526 B = 767×256 +174 B，本来应为 **768 条**（767×512 hex＋1×348 hex＝393,052 hex 字符） |
| 实捕 hex 字符 | 765×512＋513＋348＝**392,541**，比声明少 **511** 字符 |
| 缺陷定位 | 异常行为零基 hex 块索引 **196**（第 197 条数据行，含帧头的第 198 个非空记录），长度 513 为奇数；不能把该行当 256 B 完整块，也不能对全捕获可靠 `bytes.fromhex` |

长度账很清楚：相对正常布局，一条应有的 512 字符行缺失（−512），另一条 512 字符行异常变为 513 字符（+1），净少 511 个 hex 字符，**相当于少了一整个 256 B 块**。取证 JSON 将该异常块描述为尾部损坏；独立逐字符核对补充：它不是混入了非法非 hex 字符，而是块边界/奇偶性已坏，尾部多出的半字节使值不可信，不能直接还原为原 256 B。缺失块的具体位置与内容均未被证明，可能有若干设备日志行随之丢失。

### 6.2 partial 的精确来源与不能外推之处

- 主代理保存的 `decoded-t139-partial.bin` 是私有可读副本。本报告从原始捕获逐段独立重建，**精确得到同一 196,259 B 与 SHA-256 `0873c86b…9defa`**：先完整解码异常行前 196 条正常行（196×256＝50,176 B），异常行只取启发式前 **490 个 hex 字符→245 B**，再独立解码其后 570 条偶数长度行（569×256＋174＝145,838 B）。196,014 B 完整行解码＋245 B 试探前缀＝196,259 B。异常行剩余的 23 个 hex 字符不在 partial 中。
- 这证明 partial **如何被构造**，不证明该 245 B 前缀以及整体日志获得原始 CRC 认证。partial 的 2121 条按换行切分文本（含空行）可用于定位和摘录，**不是完整原始日志，不是全帧验证成功的产物**。本报告逐一定位了下面摘录的 T119、formatter、mount、init_user0、signal 6、SIGTERM、timer 等关键行：它们都在完整行的解码字节中，不依赖异常行的 245 B 试探前缀。启发式区域只覆盖部分约 11.597–11.601 s 的 init 自检清理相邻文本，本报告不据此判断缺失内容。
- **头尾声明的 CRC 未通过验证 ≠ 已证明设备算错 CRC。** 声明原始寄存器 `d1fd3305` 是对完整 196,526 B 的声明；实捕缺块且畸形，不能重构完整 payload，故无法对声明输入复算。仅对启发式 partial 计算会得到另外的值（原始寄存器 `dbb8a0f9`，标准 zlib 最终值 `24475f06`），这与原声明不同完全符合“partial 非原帧”，不能把该差当作设备发送了坏 CRC 的证据。正确结论是：**原始上行未通过独立完整性验证，CRC 未能验证。**
- **旧 host `exit0` 的真实含义。** 旧 `Receive` 只等到 `LOG_END` 就记 `complete=True`、`uplink_end_seen=True` 并退出 0；`T139: accepted; consumed.` 是配对消耗与结束标志，不是长度或 CRC 证书。T138 的旧解析器恰好收到了完整帧，不代表 T139 也一样；本轮 393 KB 级长上行再次暴露出旧帧脆弱性。设计中的较新上行版本未用于本轮固件。

## 7. 真机运行：从旧数据阻断到新阶段

以下均为 partial 中完整解码行的脱敏摘录，保留优先级、时间与关键字段。时间只是内核记录的 uptime；由于上行不完整，它们是幸存正证据，不构成全量事件计数。

### 7.1 COW 布局与 devnull 修复仍在

```text
<13>[    5.311646] T119: OK name=t119-userdata dm=12 sectors=230778847 ro_origin=1 table=259:9 1:8 N 8 usage=0/2097152 0
<13>[    5.312990] T119: READY snapshots=8 ram_mib=64 transient=1 userdata_ram=8 userdata_mib=1024
```

此前的 dm-5…dm-11 各路也分别有 `T119: OK ... ro_origin=1`，dm-12 单独为 1 GiB 名义容量（2,097,152 个 512 B 扇区），其他七路仍为 64 MiB。`usage=0/2097152` 是初始状态，幸存文本未给出大规模启动后 dm-12 实际 usage 的读数。

```text
<13>[    6.607246] T138: DEVSTAT null=/dev/null chmod=0 stat=0 mode=020666 uid=0 gid=0 rdev=1:3 ok=1
<13>[    6.608387] T138: DEVSTAT random=/dev/random chmod=0 stat=0 mode=020666 uid=0 gid=0 rdev=1:8 ok=1
<13>[    6.609567] T138: DEVSTAT urandom=/dev/urandom chmod=0 stat=0 mode=020666 uid=0 gid=0 rdev=1:9 ok=1
<13>[    6.610798] T138: DEVSTAT kmsg=/dev/kmsg chmod=0 stat=0 mode=020666 uid=0 gid=0 rdev=1:11 ok=1
<13>[    6.613774] T138: DEVSTAT ptmx=/dev/ptmx chmod=0 stat=0 mode=020666 uid=0 gid=0 rdev=5:2 ok=1
```

T138 的私有 `/dev` 权限修复在 T139 基础监督器中仍生效；这不是本轮新突破，也不意味着后续给这些进程的 debuggerd/tombstone 行为必然成功。T139 内核没有 T138W，后文不把 fd2 探针缺失当证据。

### 7.2 真机实际运行真实 formatter，成功后才启动真实 init

```text
<13>[    6.631571] T139: FRESH_MKFS_BEGIN target=userdata blocks=28847355 flags=-f -g android -O project_quota,extra_attr
<13>[    9.480292] T139: FRESH_MKFS_DONE pid=2 wait_ret=2 status=0 exited=1 code=0 signal=0
<13>[    9.481491] T139: FRESH_MKFS_OK starting_real_android_init_after_success
```

- 这是 T139 的硬件里程碑。监督器在 `wait4` 之后发出的 DONE 记录显示：子进程 pid 2 正常退出，解码状态 `status=0`（`exited=1 code=0 signal=0`），不是超时、信号死或仅构建成功。`BEGIN→DONE` 为 **2.848721 s**；再经约 1 ms，监督器记录 OK 并继续真实 init，随后 `<13>[    9.482583] T61E: EXEC name=init pid=1`。实际 hook 源码和最终 ELF 交叉佐证目标为系统自带 formatter、参数与上列 blocks；它只在 RAM COW 的 dm-12 快照上做新文件系统，不把期望的 28,847,355 个 4 KiB 块写成物理 userdata 重建。
- **意义与限度。** 这证明“在已有 Android 系统文件与 COW 隔离下，真机可实际执行真实 `make_f2fs` 并拿到正常退出，然后启动真实 init”，不只是 QEMU 外推。成功记录本身不提供到桌面所需的全部 COW 容量证明；1 GiB 是已选预算，是否接近写满、是否 OOM、谁是后续首因不能由此推出。

### 7.3 fsck 异常非致命，fresh F2FS 随后成功挂载

```text
<14>[   12.942673] init: [libfs_mgr]Running /system/bin/fsck.f2fs -a -c 10000 --debug-cache /dev/block/dm-12
<14>[   12.975674] fsck.f2fs: 	Error: Failed to get the device stat!
<14>[   12.976818] fsck.f2fs: fsck.f2fs terminated by exit(8)
<5>[   13.051322] F2FS-fs (dm-12): Mounted with checkpoint version = 11560ebd
<14>[   13.052514] init: [libfs_mgr]__mount(source=/dev/block/platform/bootdevice/by-name/userdata,target=/data,type=f2fs)=0: Success
<14>[   13.057996] init: Command 'mount_all /vendor/etc/fstab.mt6765 --late' action=late-fs (/vendor/etc/init/hw/init.mt6765.rc:139) took 311ms and succeeded
```

早期 fsck.f2fs 在 `Failed to get the device stat` 后退 8，是本轮真机的一个异常，根因未深挖；但系统紧接着实际挂载成功并继续 `--late` 与加密初始化，不能写成“fsck 全部通过”，也不能把这次非致命异常直接指定为后文崩溃的根因。幸存记录还见初始化期间大量正常的数据目录加密策略、创建目录等日志。

### 7.4 TEEI 仍是 22 请求/21 失败，但 Keymaster 通道与 init_user0 实际成功

```text
<6>[   13.210103] TEEI_BOOT_OK
<6>[   13.418220] T105 fw-invoke-reply comm=keymaster@4.0-s rc=0 ret=0x0 origin=4
<6>[   13.566649] TEEI load slot=22 kind=drv stage=linked rc=0 gp=0x00000000 origin=0 source=reply err=none
<6>[   13.566674] TEEI load requests=22 failed=21
<11>[   13.422381] vold: keystore2 Keystore generateKey returned service specific error: -67
<12>[   13.423487] vold: Failed to generate rollback-resistant key.  This is expected if keystore doesn't support rollback resistance.  Falling back to non-rollback-resistant key.
<11>[   13.653536] vold: keystore2 Keystore earlyBootEnded returned service specific error: -68
<14>[   13.657777] init: Service 'exec 7 (/system/bin/vdc keymaster earlyBootEnded)' (pid 79) exited with status 0 waiting took 0.121000 seconds
```

- TEEI 驱动加载仍有 21 条 `stage=open rc=-5 gp=0xffff0008 origin=3 source=reply`，最终明确 `requests=22 failed=21`；这个数**没有被修复或消失**。同一幸存文本中，也有 GIC `Unexpected interrupt`/`WARNING` 邻近日志；本报告不据相邻时间把它们指定为任何进程 abort 的原因。
- 与“TEEI 计数仍差”并存的是可工作的 Keymaster 路径：幸存完整行共有 **24 次** `T105 call-invoke ... comm=keymaster@4.0-s pid=224`，对应 24 次 `fw-invoke-reply ... rc=0 ret=0x0 origin=4`、24 次 `done-invoke ... rc=0 ret=0x0 origin=4`。这证明通道实际回来了成功结果，不是仅凭固件启动标志。另一方面，某些功能调用仍可能返回错误：`generateKey` 的 `-67` 在 13.42、14.35、14.40 s 附近出现，vold 明确按预期降级到 non-rollback-resistant key；`earlyBootEnded` 返回 `-68` 但对应 service 退 0，后续加密继续。不能把“通道有成功返回且最终初始化通过”夸大成所有 Keymaster 功能全部正确。
- `vdc --wait cryptfs enablefilecrypto` 在 13.132440 s 启动、13.469367 s 以 status 0 退出。随后真正决定首次用户加密初始化的是：

```text
<5>[   14.442357] T97: de-read size=one result=one encrypted=1 first=address layer=block format=v1-4k pre=ready io=none
<14>[   14.574255] init: Service 'exec 10 (/system/bin/vdc --wait cryptfs init_user0)' (pid 88) exited with status 0 waiting took 0.274000 seconds
```

- 正向证据是 `init_user0` 真实退出 0，且 `T97 de-read` 显示加密文件系统读取路径已 ready。幸存文本中 `Version mismatch` 为 0 条；由于单块缺失不能把“0 条”本身当完整全帧统计，但退出 0 与随后正常加密策略、服务启动是正证据，证明 T137/T138 的版本错/`init_user0` 退 25 阻断在本轮没有重演。存活文本还见 `<6>[   14.440459] T135K key_new tag=5 caller=other spec_type=1 hwwrapped=0 size=64` 及 `key_add_rc ... rc=0`、随后一次 `key_reuse tag=5`；这些只是新 `/data` 密钥初始化过程的定性观测，本轮上行不完整，不能当全量 `T135K` 事件数或材料来源证明。

### 7.5 keystore2 存活到有序关机；框架/显示服务确实启动

- 本轮可见 `<14>[12.645199] init: starting service 'keystore2'...`，之后有 Keystore 的实际 crypto 调用；本次幸存文本没有 keystore2 收到 signal 6 的行。更强的正证据是它在关机清理阶段才被 init 以 SIGTERM 停止：`<14>[22.966458] init: Sending signal 15 to service 'keystore2' (pid 52) process group...`、`<14>[   22.998749] init: Service 'keystore2' (pid 52) received signal 15`，随后才发 SIGKILL 清 cgroup。它没有像 T137/T138 的 keystore2 pid 51 那样在启动 10–12 s 前后早崩。这是“旧 `/data`/旧密钥状态是此前阻断”的强硬件 A/B 支持：改变的是 fresh RAM 数据域和 COW 容量，不是把 TEEI/TEE 固件修好，也不是关闭 enforcing。
- 在同一轮，初始化完成后可见真实服务启动链：zygote（pid 102，19.547556 s）、zygote_secondary（pid 103，19.558442 s）、vendor.gralloc-4-0（19.764573 s）、vendor.hwcomposer-2-1（pid 118，19.772185 s）、surfaceflinger（pid 139，19.910182 s）、vendor.media.omx（pid 218，20.842367 s）；20.733448 s 还记录 zygote 已运行。它们不是在日志里只被解析了 rc 文件，而是 init 实际 `starting service` 并进入后续 21–22 s 的运行阶段；其中 zygote、HWComposer、SurfaceFlinger 从 19 s 余持续数秒，较晚启动的 vendor.media.omx 则较早被报告 signal 6。系统已越过此前 keystore2/vold 双重硬阻断，进入 Zygote/显示 HAL/合成器的后段启动。**没有本轮 boot completed、Launcher/UI 画面或用户解锁的证据，不能写“到达桌面”。**

### 7.6 新观测到的三个 signal 6 与 `reboot,vold-failed`

| 内核/init 时间 | 直接观测（init 原文或对应记录） | 能说到哪里、不能说到哪里 |
|---|---|---|
| 21.604792 s | `<14>[   21.604792] init: Service 'vendor.media.omx' (pid 218) received signal 6` | 较早观测到的媒体 OMX 服务 SIGABRT 信号报告。其后系统仍继续运行到后续 22 s 阶段；它是否独立根因、是否必为致命主因未证，也不能凭时间先后断言它导致后续 HWC abort |
| 22.544448 s | `<14>[   22.544448] init: Service 'vendor.hwcomposer-2-1' (pid 118) received signal 6` | 显示合成 HAL 被 init 报告 signal 6，是新的关键崩溃；尚无其用户态 FATAL/tombstone、信号发送者/线程或具体 abort 条件 |
| 22.544→22.720 s | init 对 SurfaceFlinger pid 139、zygote pid 102、zygote_secondary pid 103 等发送 signal 9；它们收到的是 init 的 SIGKILL 清理 | 紧接 HWC 报告后发生，表明显示合成与框架核心被拆解，这与前段“服务已启动数秒”不同；不能把 signal 9 当成这些进程自身 SIGABRT 或崩溃根因 |
| 22.809486 s | `<14>[   22.809486] init: Service 'vold' (pid 37) received signal 6` | vold 也被 init 报告相同信号；可能是并发次因，也可能与 `abort_fuse`/框架重启链相关，现有证据未排他 |
| 22.814874→22.824288 s | `<11>[   22.814874] init: Service with 'reboot_on_failure' option failed, shutting down system.`；`<14>[   22.824288] init: Got shutdown_command 'reboot,vold-failed' Calling HandlePowerctlMessage()` | vold 失败触发 init 的系统关机策略 `reboot,vold-failed`；随后并未由 init 成功完成复位，最终由内核计时器回程 |

围绕 vold 报告的精确相邻原文还应保留以下限定：

```text
<14>[   22.613757] init: starting service 'exec 18 (/system/bin/vdc volume abort_fuse)'...
<14>[   22.809486] init: Service 'vold' (pid 37) received signal 6
<14>[   22.810528] init: Sending signal 9 to service 'vold' (pid 37) process group...
<11>[   22.811598] vdc: Command: volume abort_fuse Failed: Status(-129, EX_TRANSACTION_FAILED): 'DEAD_OBJECT: '
<11>[   22.814874] init: Service with 'reboot_on_failure' option failed, shutting down system.
<14>[   22.824288] init: Got shutdown_command 'reboot,vold-failed' Calling HandlePowerctlMessage()
```

`vdc ... abort_fuse` 的启动在 vold 的 init 报告之前，而它的 `DEAD_OBJECT` 失败在报告之后；运行中何时、由谁向 vold 发出了哪个致命信号，不能仅由打印先后确定。尤其 `received signal 6` 是 init 对服务终止状态的报告时间，不是 T136 探针记录的精确送达时间/`sender`/`tid`。本轮幸存文本没有这三个进程的 `T136 sig ... sender/tid` 原始行，也没有它们的 Rust/Keystore/原生 FATAL 或 tombstone 文本。因一个 256 B 等效块缺失，不能把“未观察到”写为“设备绝未发生”；因 T139 内核未装 T138W，也不能根据其缺失推断 panic 写路径失败。此处只确认 init 报告的 signal 6 与随后确定的 shutdown 行为。

**本轮不再把 TEEI 22/21 说成当前首阻断。** Keymaster 调用成功、旧 vold version mismatch 未重演、fresh data 到达 zygote/显示 HAL；新的硬事实是显示/HAL/vold 运行期 signal 6，而真正 FATAL 根因、是否与 GPU/DRM/ION/dmabuf、tee/hwcomposer 交互、`abort_fuse` 链或内存预算有关均未证。也不能把幸存记录没有 OOM/COW 满当绝对结论：未见启动后 dm-12 usage 实测，也没有直接的耗尽记录；1 GiB 可能够到该阶段，但“够到桌面”与“已因满而失败”两边都未证。

## 8. 自动回程、恢复后状态与时间线

- **用户态关机。** `reboot,vold-failed` 后，init 进入 shutdown mode 并向大量服务发 SIGTERM/SIGKILL；23.228178 s、23.401737 s 又见 `vdc volume abort_fuse` 因 `DEAD_OBJECT` 失败，23.405288 s `vdc terminated by exit(25)`，23.406418 s 调 `vdc volume shutdown`。这些是已进入关机后的次生清理失败，不能再当启动期第二轮独立首因。移交底稿记载 init 的软重启未能写 para；幸存部分在关机尾段之后直接见 31.7 s 的 regulator 与 68.58 s 的 timer 行，未出现可引用的具体 para 报错，本报告不补写该原文。
- **自动返回是内核定时器。** `<6>[    6.602407] T133: KERNEL_RETURN armed timeout_ms=60000` 后，经历启动、崩溃与用户态关机，最终幸存末行为 `<0>[   68.581896] T133: KERNEL_RETURN timeout_ms=60000`。由 armed 到返回约 61.979489 s（名义 60 s 加调度延迟）；此前还见 `<4>[   31.717935] regulator: Not disabling unused regulators`，说明用户态关机动作后内核仍运行。`flash-record.json` 的 `automatic_recovery` 记 `adb_seen_in_recovery_after_run=true`、`bootmode=recovery`、电量 93，主机捕获在本地约 23:28:57.825 收尾、`elapsed_ms=62076`。自动回程使实验没有无限停在候选系统里；它是独立计时器安全网，不是对崩溃根因的修复。
- **随后的真实恢复。** ADB 看到 recovery 后，另行回滚恢复 boot；`rollback-readback.img` 与写前备份的整文件、独立重算哈希及记录 `a5b482…07cc2` 一致，暂存已从手机移除。新 `/data` 属 RAM COW 瞬态，未写物理 userdata、未留作持久系统；回到 recovery 使用的是基线 boot。T139 的新 marker 已永久消耗，不能用来再次 GO。

## 9. 下一步：最小可证伪诊断与授权门

1. **先修取证，再解读阴性。** 旧帧在长上行下会坏块/缺块，单靠旧 host `exit0` 会把部分日志误认完整。下一轮应先用能独立校验长度、块边界和 CRC 的传输/解析版本（移交建议采用已验证设计的上行 v2；其真机集成仍需新轮验证），控制大启动阶段的日志预算与环形覆盖。只有完整帧才可把“未见某 FATAL”用于排除；当前 partial 的阴性一律降级为“幸存文本未观察到”。
2. **最小证伪问题 A：谁、以何文本让新服务 abort？** 优先针对 `vendor.hwcomposer-2-1`、`vendor.media.omx`、`vold` 获取真实用户态 FATAL/tombstone 或 logd 原始缓冲，纯观测记录其时间、进程、线程、调用栈/错误文本；不再重复只测旧 fd2 keystore 路径的探针。要区分“HWC 自身显示/图形初始化错误”“公开可见的普通 abort 原因”还是被其他进程/服务管理动作触发。若拿到 HWC 的精确 FATAL，再针对其条件设计单变量修复或另轮试验；不能从本次三个 signal 6 直接跳到修 TEEI。
3. **最小证伪问题 B：vold 的 SIGABRT 是独立还是次生？** 需要同一时基下 vold 自身崩溃文本/送达元数据与 `vdc ... abort_fuse`、zygote onrestart 的完整顺序，检验 vold 是否在 `abort_fuse` 触发之前已自行异常，或它只是框架/HWC 崩溃后的连带。当前 `received signal 6` 报告时间和调用开始时间不足以判定。
4. **容量/超时是另立的假设，不是本轮结论。** 若未来要测 1 GiB 预算或更长 timer，应先确保能读到 dm-12 实际 usage、COW 满错误、OOM/watchdog 等观察通路完整，并保留独立自动回程。不得在缺乏 watchdog 证据时盲延长，也不应把名义 1 GiB 宣传为已证足够到桌面。每轮 fresh 都须在该轮瞬态 COW 内重新格式化。
5. **新的硬件轮必须重新获授权。** 下一轮应是新身份与线协议（如 T140+）及新的独占一次性 marker，不复用 T139 的 `DAND139SIGKEY`、nonce、已消耗 marker 或本轮日志。仍只写获准 boot 前缀、保留写前备份/回读/精确回滚，保护 recovery/vbmeta 与物理数据，并让自动回程独立于被诊断的用户态。本报告本身及 T139 的旧授权都不构成新轮授权。

## 10. 一页验收表

| 断言 | 证据等级 | 结论 |
|---|---|---|
| 真机在隔离 1 GiB RAM COW 内执行真实 make_f2fs 并正常退出 | 幸存完整行＋最终 ELF/源码静态核对 | **成立**：6.631571→9.480292，code 0/signal 0，真实 init 继续 |
| 新 F2FS 挂载、enablefilecrypto 与 init_user0 成功 | 幸存完整行正证据 | **成立**：mount成功、13.469367/14.574255均exit 0；fsck早期exit8异常非致命但未深挖 |
| 旧 data/keys 是此前阻断 | 同基础监督器的硬件 A/B 与正/负结果 | **强支持**：fresh可过、keystore2存活到关机；不等于已定位旧数据每一处密码学细节 |
| TEEI 计数仍为 22/21、且仍是当前首阻断 | 幸存行直接计数；Keymaster实际返回 | 计数**仍在**且未修；实际调用和初始化可过，故**不是当前首阻断**；不能称全部 Keymaster功能无错 |
| 系统到达桌面 | 无 boot completed/Launcher/交互正证据，框架服务数秒后被拆 | **不成立/未证**；只到达 zygote/显示HAL启动后段 |
| media.omx/HWC/vold 确被报告 signal 6 | init 幸存原文 | **成立**；是 init 接收/终止报告，非原始 panic，具体发送者线程根因未证 |
| vold death 与 abort_fuse/zygote重启或独立并发有确定因果 | 只有相邻时间与后续DEAD_OBJECT | **未证**；是下一轮优先区分的问题 |
| 新阻断由 TEEI 引起 | 无直接因果链，TEEI计数不能代替实际Keymaster结果 | **未证/不可如此表述**；HWC/vold原始FATAL优先 |
| 上行是完整可验证帧、CRC通过 | 393368B捕获；767行/513异常/少511 hex；无法全解码 | **不成立**；只可用可复现partial，所有阴性仅幸存文本，原CRC未验 |
| 主机exit0证明CRC通过 | host日志 | **不成立**；只配对消费/LOG_END/旧解析器退出码 |
| 内核定时器实际自动回程 | 6.602407 armed、68.581896 RETURN；主机/ADB记录 | **成立**：名义60s，实际约61.979s后；自动部分是回recovery |
| 回滚是内核自动完成、物理userdata被重格式化 | 恢复记录/镜像哈希 vs COW设计 | 自动仅回recovery；恢复是另行记录的回滚且精确等于基线；未物理格式化，部分证据非完整帧也不改回读正证据 |

**最终状态：** 手机由主代理经独立 ADB 核验回 recovery，电量 93；回滚回读精确等于写前 `#118` boot，T139 新一次性 marker 已消耗保留。T139 的真实增量是**隔离 fresh `/data` 内完成 formatter 与加密用户初始化，并推进到显示/框架服务启动**；未完成的是稳定启动、到达桌面与根因闭合。下一步以新的授权、身份、marker 和可靠完整上行，先取得新崩溃的原始用户态证据，再讨论针对性修复。
