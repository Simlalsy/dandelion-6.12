# T137 真机诊断：实际观测到两条 SIGABRT 与 70 条密钥元数据事件，原始上行不完整

**记录日期：** 2026-12-22（UTC+8）。**性质：** 独立授权的一次 T137 新身份真机纯 RAM 诊断及其离线只读取证；**不是修复、不是解锁、不是新授权、更不是到达桌面**。T137 沿用最终 T136 内核（实际日志 banner 仍为 `#136`，不是新编译的 `#137`），但使用新的硬件/主机身份、新线协议与新一次性耐久 marker。**结论：** 单次新握手与内核定时器回程闭环成立，回读及恢复记录确认只写 boot 前缀并自动回到 #118 基线；但主机原始 ASCII 上行**完整性失败**，不能称为完整原始帧或校验成功的帧。就未损坏完整行而言，首次在真实硬件上直接看到两条 `SIGABRT` 交付记录、约 1 ms 后的 `keystore2` 退出与 `linker64` 五帧，以及 70 条 `T135K` 事件；仍无 panic 文本，信号因果、线程身份、密钥材料新旧/映射与 TEEI 因果均未被证明。原始日志、串口全文、镜像、ELF、`vmlinux`、密钥/描述符与 marker 内容均保持私有，不随本报告提交。

## English abstract

T137 is a separately authorized, one-shot hardware diagnostic with a fresh USB gadget identity and one-time durable host marker, running the final T136 kernel (the device banner still reports `#136`). One `T137 READY`/`GO`/`ACCEPT` exchange occurred and the marker was consumed before `GO` was sent. Only a boot prefix was written; prefix readback matched the staged hash, the tail stayed equal to the backup, and the subsequent rollback record reports the #118 baseline restored with its backup hash and the staging removed. This is still not an FBE repair, user unlock, or desktop. The raw ASCII uplink is **not a complete original frame**: the frame declared 144417 payload bytes, 565 encoded lines and CRC register `33d01325`, while the 288947-byte capture holds 564 hex data lines, one odd 513-character line, and decodes to 143905 bytes from intact lines; even the best-effort repaired 144161-byte reconstruction misses 256 bytes and fails the declared CRC. Nevertheless, intact complete records directly show two delivered `SIGABRT` (`si_code=-1`, `SI_QUEUE`, sender field 51) events on tids 261 and 242 of tgid 225, followed about 1.02 ms later by the T117 probe's tid 263 exit with status 1 and five `linker64` offsets; and 70 `T135K` events, including two newly allocated boot-local master-key objects (tags 2 and 3; 64 bytes, `hwwrapped=0`) and 64 `use` records all on tag 2 exhausting that probe's budget. Those facts do not establish the original sender identity or thread roles, any panic text, that tag 3 was unused, key-material freshness/equality/mapping, or a TEEI cause. CTS and XTS-fallback implementation logs are present and vold still reports `Version mismatch`. Further diagnostics need separate authorization, a fresh identity and a new marker; old consumed markers must never be reused.

## 1. 新身份、新线协议与授权消耗

- **T137 是运行/身份代号，不是新内核版本号。** 完整行中的真实启动 banner 为 `Linux version 6.12.97-gf9211ef4472f-dirty ... #136 SMP PREEMPT Tue Dec 22 20:55:57 CST 2026`；T136 合成验证所用的信号探针（输出标签 `T136 sig`）已随该最终内核进入真机。T137 的新增实验面在身份/传输与运行授权，不应写成“内核 #137 已编译/启动”。
- **新 USB 身份。** 实际硬件 init 是独立静态 AArch64 ELF（SHA-256 `ac493efd26a309b59ee4969ec30cdc0b609cff0353f6c2fd78757e062df02383`），内置 configfs gadget `/sys/kernel/config/usb_gadget/t137`、`bcdDevice=0x0137`、serial `DAND137SIGKEY`、product `T137 Signal Key Probe` 与节点 `/dev/ttyGS0`。只读扫描确认旧 `DAND134OBSLOG`、`T134 Observed Android`、`usb_gadget/t134` 等身份字面量不在该 ELF 中；继承的 `T133_*`/`T134_*` 日志帧标签是历史命名，不能据此把本轮误记为旧身份。
- **新线协议。** 设备侧源码与实际 ELF 含 `T137 READY `、`T137 ACCEPT `、`T137 GO `、`T137 RECOVER ` 前缀，配 16 字节启动随机 nonce（主机显示为 32 个十六进制字符）。实际 ELF **不含** `T137 ACTIVE ` 字面量；它属于被编译器折叠的继承状态分支，主机也不等待该行。故只声称实际使用的 `READY`/`GO`/`ACCEPT`，不声称观察到 `ACTIVE` 或本轮使用过 `RECOVER`。内核日志帧首尾仍写 `T134 LOG_*`，同样是继承的帧格式标识。
- **授权与消耗顺序。** 本轮授权仅覆盖这一次新身份诊断；本报告不增加或延续任何真机许可。主机先确认新 T137 专用耐久 marker 不存在、枚举目标父设备精确匹配新 serial、收到并验证 `T137 READY <32hex>`，再重查同一设备/端口；随后以独占新建、写穿方式落盘消耗新 marker，**之后**才发送一条 `T137 GO <nonce>`，且只接受精确匹配的 `T137 ACCEPT <nonce>`。不含 marker 字节、摘要或原始跟踪全文。当前该新 marker 已存在，属于已消耗状态；它与此前所有已消耗 marker 均永久保留、永不复用。

| 主机墙钟（UTC+8，由跟踪 UTC+毫秒换算） | 事件 | 次数/结果 |
|---|---|---:|
| 21:52:39.768 | `session_start`，主机等待新设备 | 1 |
| 21:53:24 | 写入阶段记录开始（`flash-record.json`） | — |
| 21:53:43 | 单次启动至诊断映像（`reboot-trigger.json`: `single=true`） | 1 |
| 21:53:55.896 / .920 | 端口打开；收到合法 `T137 READY` 挑战 | 各 1 |
| 21:53:55.974 / .990 | 同身份复核通过；新 marker 已独占落盘 | 各 1 |
| 21:53:55.996 / 21:53:56.024 | 发送一次 `T137 GO`；收到匹配的 `T137 ACCEPT` | 各 1 |
| 21:54:17.644 / .646 | 主机读到帧尾并停止接收；`complete=True`、`elapsed_ms=21611`、`bytes=288947` | 各 1，仅指收帧过程结束 |

以上每个里程碑在 `host-trace.log` 中均仅出现一次，未见第二次 `GO` 或 `RECOVER` 请求；`complete=True`/`uplink_end_seen=True` 只说明主机看到了结束标记，不等于字节齐全或 CRC 通过（见第 3 节）。

## 2. 只写 boot 前缀、回读与自动回程

- **写入边界。** 仅写 boot 分区前缀，记录为 `remote_prefix_blocks=5734`，对应 11,743,232 字节；64 MiB（67,108,864 字节）分区的其余 55,365,632 字节应保持备份原样。写入阶段记录中运行前 marker 不存在，避免误用/重用旧授权。
- **回读独立复核（本次只读计算，未复制镜像）。** 写前备份、阶段映像与运行态回读的实际文件哈希如下。对运行态回读文件独立计算：整分区哈希等于记录中的运行哈希 `dbf72…ee1d`，其前 11,743,232 B 前缀哈希等于阶段映像 `34040b…54102`，剩余 55,365,632 B 尾段与写前备份逐字节相等。恢复后的 #118 状态由移交的 `rollback-record.json` 字段确认，其恢复哈希等于上表预存 #118 备份的实际哈希；未见另存的恢复后整分区回读文件，故不把记录字段写成额外独立回读。

| 对象 | 大小（字节） | SHA-256 | 本次核验来源 |
|---|---:|---|---|
| 写前 boot 备份 / #118 纯 RAM 基线（`pre-t137-boot.img`） | 67,108,864 | `a5b48238063d570676eeaa254198e017f6e2966a625920b45e4f7b66d2907cc2` | 对实际备份文件计算；亦为回滚记录声明的恢复值 |
| 本轮阶段 boot 映像（仅前缀载荷） | 11,743,232 | `34040b346dd9fff85745718c586fed289ea64db52ed68031d33fa13747854102` | 写入记录；等于运行态回读的前缀哈希 |
| 运行态回读整分区（`post-return-t137-readback.img`，阶段前缀＋备份尾段） | 67,108,864 | `dbf72f4941fa29c749a2b8d4ebb2cdb237d5201953b51d01ce525f999bb7ee1d` | 对实际回读文件计算；等于预测文件与运行哈希 |
| 回滚恢复后的 boot（记录字段 `restored_boot_sha256`） | 本报告核对材料中未另附恢复后整分区文件 | `a5b48238063d570676eeaa254198e017f6e2966a625920b45e4f7b66d2907cc2` | `rollback-record.json` 字段；数值等于预存备份实际哈希，`exact_backup_match=true`、`staging_removed=true` |

- **设备侧回程时间线（内核单调秒，非墙钟）。** `6.070177`：`T133: KERNEL_RETURN armed timeout_ms=20000`；`6.070859`：`arm_ret=0 budget_ms=20000`；`6.071840`：`ARMED child=138 budget_ms=20000 grace_ms=1000`；`6.071899`：`REAL_INIT_START pid=1`。最终在 `27.622055` 打印最后一条 `T133: KERNEL_RETURN timeout_ms=20000`；距 armed 约 21.55 s，比名义 20 s 晚约 1.55 s，说明名义时限不是硬实时保证，回程和收帧窗口须留实测余量。**真实日志尾部到该行即止；其后的复位/恢复不靠猜日志尾部确认。**
- **回滚证据与限制。** 主机记录在读到 `LOG_END` 后结束，没有后续人工发 `GO`/`RECOVER`；本报告未连接、复位或重刷设备。移交的 `rollback-record.json`（文件时间约 21:59:58）报告：运行中 boot 哈希 `dbf72f…ee1d`、恢复后的 `restored_boot_sha256=a5b482…07cc2`、`exact_backup_match=true`、`staging_removed=true`，`state_before` 为 `recovery`、电量 93，`recovery` 与 `vbmeta` 摘要与写前记录相同。结合内核计时器到期日志与运行态回读前缀/尾段的实际校验，该记录支持“回程后自动恢复至 #118 基线并移除暂存阶段映像”；恢复后的设备状态属记录证据，不是本报告额外回读，也不证明设备进入 Android 用户空间。以上为对移交记录与只读文件的核对，未自行连接、复位或重刷设备。
- **没有修复 FBE，也没有到桌面。** 本轮设备仍出现 `vold: Version mismatch`、`init_user0_failed` 和恢复重启链（见第 5 节）；没有解锁或可操作桌面的证据。恢复 #118 是安全回滚，不是启动成功，更不是加密修复成功。

## 3. 原始上行完整性失败：声明的整帧≠手中的捕获

T137 原始私有 ASCII 捕获不是可直接引用的“完整校验帧”。`T134 LOG_BEGIN` 与 `T134 LOG_END` 头都声明同一整帧元数据：**144417 个原始载荷字节、565 个编码行、CRC 寄存器 `0x33d01325`**。按每 256 B 一块应为 564 个满块加 33 B 尾块，即 `564×256+33=144417`。

| 检查项 | 结果 |
|---|---|
| 主机保存的 ASCII 原始字节 | **288947 B**，纯 ASCII、仅 LF 分行；566 个非空记录 |
| 帧界与数据行 | 首行 `LOG_BEGIN`、末行 `LOG_END`（继承前缀）；中间 **564 条十六进制数据行** = 562 条×512 字符 + **1 条×513 字符** + 1 条×66 字符（33 B 尾块） |
| 可直接独立解码的未损坏数据行 | 563 条偶数长度行，512 字符者各 256 B，尾行 33 B，共 **143905 B** |
| 唯一损坏行 | 第 398 个非空记录（第 397 条数据行，元数据 `line_index=396`）；长度 513 为奇数，无法整体十六进制解码。离线元数据记在十六进制字符位置 499 去掉一个字符后为 256 B 可打印/空白数据；独立验证该删位确得 256 个可打印/空白字节，但**这是修复候选，不是已认证的原始字节，待离线复核** |
| 修复候选拼接 | 候选 256 B 插回缺口位置后得 **144161 B**；与私有恢复件长度及 SHA-256 `1942c4c557364c4d34521af3d81732ecdc8d63b8b8684e0e576809ec482ae48d` 一致。声明 144417−恢复 144161=**256 B**，恰少一满块；缺块之后的流相对原帧偏移 256 B，形成错位 |
| CRC 判定 | **失败（`original_crc_valid=false`）**。内核该上行用 `crc32_le(~0, buf, len)`；对候选恢复的 144161 B 独立重算未最终取反寄存器为 `0x5b847c95`（标准 `zlib.crc32` 最终值 `0xa47b836a`），不等于声明的 `0x33d01325`；只取未损坏偶数行 143905 B 的寄存器为 `0x8b0c2e61`，同样不符 |

因此：**可以确认发生了采集/编码层面的净丢失 256 B 加一处异常增字符；不能把修复拼接件冒充原帧，也不能把主机 `complete=True` 写成端到端完整性通过。** 根因在设备输出、串口/主机接收或落盘的哪一环节，现有证据不能区分，待离线复核。原始捕获和私有恢复块不公开；下文只摘录位于错位点之后、由未损坏完整块直接解码得到的完整行，不用损坏块内容推断任何“全局未发生”。缺失的 256 B 里原有什么，以及候选修复是否完全正确，均未知；任何总数或“不存在某事件”的结论都受此限制。

## 4. 未损坏完整行的直接观测：两条 SIGABRT 与随后退出

以下为真实 T137 上行中完整记录的原文（时间仍是内核日志秒；均为解码后打印的明文行，非镜像或私有全文复制）：

```text
<5>[   10.146457] T136 sig id=191 tgid=225 tid=261 signo=6 code=-1 sender=51 handler=user
<5>[   10.146458] T136 sig id=190 tgid=225 tid=242 signo=6 code=-1 sender=51 handler=user
<5>[   10.147476] T117 exit id=3 pid=225 tid=263 group=1 status=1 locked=1 depth=5
<5>[   10.149372] T117 site id=3 slot=0 file=linker64 off=116304
<5>[   10.150132] T117 site id=3 slot=1 file=linker64 off=58090
<5>[   10.151906] T117 site id=3 slot=2 file=linker64 off=57a84
<5>[   10.153330] T117 site id=3 slot=3 file=linker64 off=58184
<5>[   10.154546] T117 site id=3 slot=4 file=linker64 off=fc620
```

- **两条记录的字段。** `T136` 是最终内核内的已交付信号元数据探针：两条均为 Linux `signo=6`（SIGABRT）、`code=-1`（`SI_QUEUE`，排队信号）、`sender=51`、`handler=user`，目标分别是同一 `tgid=225` 下的 `tid=261` 与 `tid=242`，探针开机内事件序号分别为 191、190。这是真机真实记录，不再只是 T136 的 QEMU 合成矩阵。
- **约 1 ms 后的退出与栈。** T117 在 `10.147476` 记录 `pid=225 tid=263 group=1 status=1 locked=1 depth=5`，距两条信号日志约 **1.02 ms**，但退出线程号是另一个 tid。其后是 `linker64` 的五个偏移（日志按十六进制打印，补 `0x`）：`0x116304`、`0x58090`、`0x57a84`、`0x58184`、`0xfc620`。之后原生日志还直接显示 `10.161835 vold: keystore2 Communication with Keystore earlyBootEnded failed error: -129`、`10.161967 init: Service 'keystore2' (pid 51) exited with status 1`。时间顺序明确：先看到两条交付记录，再见 T117 的 status 1，再见 init 收获服务退出。

| T117 槽 | 偏移 | [T134 高置信 Bliss v16.9.6 候选解释](64-t134-runtime-candidate-and-keystore-exit.md)（非新二进制认证） |
|---:|---:|---|
| 0 | `0x116304` | `__dl__exit`：`svc #0`，设置 `__NR_exit_group`（94） |
| 1 | `0x58090` | `__dl__fatalPKcz`：尾调用 `__dl__exit`，退出码 1 由紧前指令置入 |
| 2 | `0x57a84` | `__dl__fatal_errnoPKcz`：调用 `__dl__fatalPKcz` |
| 3 | `0x58184` | `debuggerd_dispatch_pseudothread`：调用 `fatal_errno`，位于 linker 打开 `/dev/null` 失败的错误路径 |
| 4 | `0xfc620` | `__dl___start_thread+0x40`：线程入口间接调用位置 |

- **五帧如何解释。** 上述符号/角色来自 T134 对本地 Bliss 候选 `linker64` 的静态映射，与 T137 实际记录的五个偏移在数值序列上一致；但 T137 没有另行取得并哈希绑定真实 `dm-0/system` 的 `linker64`，故仍属**高置信候选解释**，不能升级为逐字节认证或“已从真机读到 fatal 错误文本”。在该候选前提下，这五帧对应 linker 致命信号处理伪线程的错误后备链，T117 的 `status=1` 是这条链最终 `exit_group(1)` 的结果，不是正常 Keystore 业务返回 1。

### 4.1 必须保留的证据边界

- **`sender=51` 只是探针记录的交付元数据字段。** 它是 `T136` 格式化输出的发送者 PID 字段（对应信号 `si_pid` 语义），不是目标 tid、线程号或信号来源的独立认证。它与 init 日志中的 `(pid 51)` 或 T117 的数值 225 是否属于同一 PID 命名空间/同一可迁移对象，单凭本日志不能确定，**待离线复核**。尤其不能由 `sender=51` 推断该信号必由某个具名线程（如退出线程 tid263）、Keystore 自身、vold、TEEI 或内核驱动发送，也不能推断发送者权限、调用栈或主观意图。
- **线程角色未被证明。** 可以确定的是：两条排队 SIGABRT 的交付目标为 tgid225 的 tid242、261，而 T117 记录的退出线程为 tid263；三者不应混写。现有日志没有说明 242/261 各自运行哪段代码、谁调用了 `abort()`/`sigqueue()`、哪条信导致最终退出、handler 是否返回或是否另有未观测信号。`handler=user` 只说明已选用户态 handler 的交付路径被探针看到；不等于已证明 handler 内部执行了某个终止动作。信号与约 1 ms 后退出高度值得追查，但“哪条信号直接导致 tid263 退出”**待离线复核**，不能写成单一已证根因。
- **未得到 panic 文本。** 真实日志没有捕获到 Rust panic/abort 的用户态栈或 panic message。本上行只是内核 printk 的有界尾部，logd 用户态缓冲不在其中；即便下行完整也不能从内核日志取得该文本。不要把稍后 `10.721994 init: InitFatalReboot: signal 6` 当作 keystore2 的 panic：它紧跟在 init 尝试重启却打不开 `para` 失败之后，是 init 自身随后触发 SIGABRT 的记录；它与 T136 在 10.146 s 记录的两条不是同一事件，也不能拿它补 panic 文本。T117 五帧和候选映射只是退出路径证据，不含 panic 文本。
- **TEEI 与信号仅时间相邻，非已证因果。** 日志有 `9.794557 TEEI_BOOT_OK`、`10.152652 TEEI load requests=22 failed=21` 等 TEEI 状态/计数，也在信号前后交错打印；这只能说明同一启动时段存在 TEEI 异常。没有发送者调用链、同步错误返回绑定或对照试验把某个 TEEI/HAL 失败连到这两条 SIGABRT，故不能写“TEEI 杀死 keystore2”或把 TEEI 计数当根因。相关归因**待离线复核**；先保留证据，不用未经授权的新探针在报告里冒充已执行。

## 5. T135K：可见 70 条事件、密钥元数据、实现与仍未消失的 vold 失败

以下 70 条均出现在缺口之后、未损坏完整块构成的连续流中；它们的时间范围为内核日志 `10.019558–10.287884 s`。由于缺失 256 B 的内容未知，70 是**可见完整记录计数**，不能据此断言原帧全局仅有 70 条或缺失块内没有更早事件。

| 事件类别 | 条数 | 观测到的字段（全部记录） |
|---|---:|---|
| `key_add_call` | 2 | `caller=other spec_type=1 hwwrapped=0 size=64 from_keyring=0` |
| `key_new` | 2 | `tag=2` 与 `tag=3`；均 `caller=other spec_type=1 hwwrapped=0 size=64` |
| `key_add_rc` | 2 | `caller=other rc=0` |
| `use` | 64 | **全部 `tag=2`**；均 `hwwrapped=0 size=64 policy_v=0`；`caller=init` 54 条、`caller=other` 10 条 |
| **合计** | **70** | 除上述四类外未见 `key_reuse`、`key_write` 等其它 `T135K` 记录；受缺失块/预算/视野限制，不能推断全局缺席 |

关键原文（其余 `use` 行仅时间戳及 `init`/`other` 白名单字面量变化，字段完全相同）：

```text
<6>[   10.019558] T135K key_add_call caller=other spec_type=1 hwwrapped=0 size=64 from_keyring=0
<6>[   10.020619] T135K key_new tag=2 caller=other spec_type=1 hwwrapped=0 size=64
<6>[   10.022657] T135K key_add_rc caller=other rc=0
<6>[   10.025339] T135K key_add_call caller=other spec_type=1 hwwrapped=0 size=64 from_keyring=0
<6>[   10.026433] T135K key_new tag=3 caller=other spec_type=1 hwwrapped=0 size=64
<6>[   10.027264] T135K use caller=other tag=2 hwwrapped=0 size=64 policy_v=0
<6>[   10.028146] T135K key_add_rc caller=other rc=0
<6>[   10.042234] T135K use caller=init tag=2 hwwrapped=0 size=64 policy_v=0
...
<6>[   10.287884] T135K use caller=init tag=2 hwwrapped=0 size=64 policy_v=0
```

- **两条 `key_new` 是什么。** 它们记录本次开机内核新发布/分配了**两个 master-key 内核对象**，分得开机内小整数序号 `tag=2`、`tag=3`；两者伴随的添加调用为 `spec_type=1`、`size=64`、`hwwrapped=0`、`from_keyring=0`，随后 `rc=0` 表示添加返回成功。`tag` 只是本轮观测序号，不是从密钥材料派生，也不携密钥字节。**不能由 tag 新推出材料新**：重新加载同一持久密钥也会新建内核对象并取得新 tag；同样不能确定两个对象材料是否相同、来自哪把持久密钥、属于哪个 keyring/文件/分区，或与历史启动的材料关系。`hwwrapped=0` 只报告该字段值，不能外推真实硬件包装、密钥真实来源或安全性。以上材料新旧/等价/映射问题**待离线复核**，不能靠暴露或比较真实密钥来补。
- **64 条 `use` 全指向 tag2，且计数达到预算上限。** `use` 是“某 inode 成功建立 per-inode 密钥”时的观测，不是每次文件读取，也不直接绑定读取的 `version` 字段；其独立预算仅 64 条。本次可见 `use` 恰好 64 条（首条 `10.027264`，末条 `10.287884`），已耗尽全部预算，之后即使有建钥也不再记录。因此**没有任何 `use tag=3` 只说明预算内可见记录未出现 tag3，不能推断 tag3 从未被使用**；也不能把 tag2 的 use 归为 keystore2 业务直接读了多少文件。并且可见 64 条中有 48 条时间戳晚于两条 T136 信号（16 条在前），这可能包含其它进程/后续阶段的成功建钥，不能把全部 `use` 当作存活 keystore2 进程的活动或故障原因。调用者只有白名单类别 `init`/`other`，原始 comm/进程名不输出；“other”不可进一步猜成特定守护进程。未观测到 `key_write` 同样受缺失块及 512 条路径／时间窗口等视野限制，不能据此断言 vold 未写 version。
- **fscrypt 实现选择直接可见，但仍不等于算法致错证明。** 实际日志：`10.026099 fscrypt: AES-256-CBC-CTS using implementation "cts-cbc-aes-ce"`；`10.045928 fscrypt: AES-256-XTS using blk-crypto-fallback`。它们证明 CTS 的 CE 实现与 XTS 的 `blk-crypto-fallback` 实现路径在该次启动中被 fscrypt 选用/可工作到注册选择阶段；不证明这两个实现出错，也不证明某次失败读取一定走了 fallback、更不证明某种子/硬件 keyslot 状态。XTS 无认证，仅凭日志无法把错字节归因于错误密钥材料、nonce/tweak 还是软件实现，需另行检验。
- **vold 版本不符仍然发生。** `10.701649` 的 T97 记录 `de-read size=one result=one encrypted=1 first=address layer=block format=v1-4k pre=absent io=ctx-noprofile-ok`；`10.703276` 的 vold 记录为 `vold: Version mismatch, expected 1 got <非 ASCII 字节>`（该处原始字节不可打印，报告不猜写其值，精确字节及比较细节待离线复核），随即 `vdc` 报 `EX_SERVICE_SPECIFIC`、`init_user0_failed`，`10.721994` 后为 init 恢复尝试。也就是说：看到两条 SIGABRT、T135K 对象事件及 XTS/CTS 实现选择之后，vold 的明文版本文件比较仍失败；没有证据表明 T135 观测或 T137 回程修复了 FBE。

## 6. 下一步：最小可证伪诊断，而非把假说写成结论

1. **先离线闭环取证。** 以原始 288947 B ASCII、头尾声明与缺失位置为对象，独立复核 513 字符行是发送端重复字符、串口插入还是主机采集异常，以及缺 256 B 发生在哪一阶段；保留原文件不动、不外传。确认 `T136 sig` 字段定义、`sender` 的 PID 命名空间与 T117/T135K 字段语义，并核对 T117 五帧在候选 linker 的指令边界；这些不需要新设备操作。若以后另行获准诊断，必须重新取得授权、新一次性身份与新耐久 marker，并用逐行长度/字符集校验和整帧长度/CRC 验收；可证伪预测是：传输修复后新的完整帧应满足声明字节数=独立解码字节数且 CRC 相符，否则应定位到内核组帧/写入边界而不是继续解释缺口。
2. **区分“两个线程收到排队 SIGABRT”与“谁导致 tid263 退出”。** 最小诊断先问发送侧而非扩大内存读取：若要继续真机，仅可在新授权下记录生成/发送 SIGABRT 的任务 tgid/tid、凭据类别、调用路径类别以及目标线程后续 handler 是否进入/正常返回，配合 T117 退出线程。若信号确为同一 tgid 内自触发并导致 fatal 链，发送侧应落在对应任务/调用点且退出因果可复现；若 sender 字段解析到另一进程或 handler 正常返回后 tid263 仍因独立原因退出，则“这两条 SIGABRT 是退出充分原因”的假说被否证。当前不得预写答案。
3. **panic 文本只能从其实际所在层取。** 若问题仍指向 Rust/Keystore 的 panic，下一步应评估在**另行授权**下只读提取 logd 用户态崩溃缓冲/tombstone 类元数据，或构造不含真实密钥的离线复现；继续只读 printk 尾部不会突然产生 panic 文本。对 TEEI 因果，先离线对齐线程/时间线并检查是否有具体调用返回；任何真机内部跟踪、额外钩子或扩大读取范围都是新诊断，不是本报告已获批事项。
4. **T135K 的剩余问题需有界计数而非更多同额度日志。** 可在离线审阅后、另行授权下评估按对象分别统计预算外 `use`（例如只回传每 tag 的成功建钥计数而非内容），以直接否证/支持“tag3 是否曾被使用”；同时记录对象与 keyring/持久密钥的非秘密关联才能区分重新装载与新材料。不能通过延长运行、暴露真实 key bytes、改写 version 或刷机来“验证”；任何修改内核/增加探针的真机运行都必须新授权、新身份、新 marker，并保留原策略/enforcing、COW 与物理存储只读边界。旧的 T120/T131/T132/T133/T134/… 以及本次 T137 marker 均永久保留、绝不重用。
5. **状态口径不变。** 本次只是离线取证报告：没有修改实现代码、没有新增修复承诺、没有新硬件授权；T137 原始捕获不公开且不完整，后续文档不得把它描述为“完整 CRC 通过的原帧”，也不得从已缺失块或耗尽预算推断全局未发生。据移交的恢复记录，设备已恢复至 #118 纯 RAM 显示安全基线，但仍未修复 FBE、未解锁、未到桌面。
